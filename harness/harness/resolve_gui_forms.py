#!/usr/bin/env python3
"""Resolve the devkit's GUI.Forms pin to one green build and unpack its SDK at the fixed path.

devkit.toml pins GUI.Forms by major with two floors ([gui_forms] major,
minimum, minimum_revision, channel, platforms). This turns that into one
revision:

    python3 -B harness/harness/resolve_gui_forms.py resolve [--devkit FILE] [--workspace DIR]
            [--channel main|stable] [--revision SHA | --before SHA | --floor | --cached]
            [--ignore-revision-floor] [--or-run] [--devkit-repository R] [--dry-run]
    python3 -B harness/harness/resolve_gui_forms.py fetch --platform P [--workspace DIR] [--dry-run]
    python3 -B harness/harness/resolve_gui_forms.py ref --ref REF [--devkit FILE]

resolve
    Lists the repository's releases and takes the first candidate:

    - channel main: `build-<full sha>` pre-releases, newest published first;
      channel stable: `v<major>.*` releases, highest version first;
    - a candidate carries `gui-forms-sdk-<platform>.tar.gz` and
      `gui-forms-cache-<platform>.tar.gz` for every platform devkit.toml
      names (a platform publishes only when its native job passed, so all
      present means green) and `gui-forms-sdk-manifest.json`;
    - its SDK manifest's version has the pinned major and is at least
      `minimum`;
    - when devkit.toml names `minimum_revision`, its commit is that commit
      or has it as an ancestor (GitHub's compare of the two: ahead or
      identical). GUI.Forms gains API without a version bump, so the
      version floor alone can admit a build that lacks what the devkit uses;
    - each platform's recorded compiler is the LLVM this harness's toolchain
      pins (windows_toolchain.json's "llvm": every platform builds with the
      same LLVM release).

    --revision SHA takes that commit's build exactly (the lockstep and the
    cache proof); --floor takes the newest build whose version is exactly
    `minimum` (the pull-request floor row); --before SHA takes the newest
    candidate older than that commit's build (the cache proof's previous
    row, R-1); --cached prefers the newest candidate the devkit's lockstep
    has published its own cache for (a `gf-<sha>` pre-release of
    --devkit-repository carrying gui-forms-devkit-cache-<platform>.tar.gz
    for every platform), so a pull request or main build compiles against
    the GUI.Forms its restored cache was filled on and the build guard's
    hit rate holds. Taking the newest green build there instead would
    test a GUI.Forms advance, which is the lockstep's job, against a cache
    of the previous one. Without such a candidate --cached falls back to
    the newest green build (the first lockstep run, or a cached build since
    pruned or refused) and says so. Every selection honours both floors;
    --ignore-revision-floor drops `minimum_revision` (the cache proof's
    GUI.Forms rows, which build GUI.Forms itself and use none of the
    devkit's API). When no candidate qualifies the command exits 3, so a
    caller can tell "nothing at or above the floors" from a failure (exit
    1). The result is written to
    <workspace>/.ci/gui_forms-resolved.json: the repository, tag, commit,
    version, the SDK manifest, and each platform's asset names and SHA-256.
    Every devkit artifact copies it into its own manifest, so a devkit build
    always says which GUI.Forms it was built on.

    --or-run (with --revision, a full commit): when that commit has no green
    build, which is so for a pull request's head (GUI.Forms publishes
    `build-<sha>` only from main), take each platform's SDK from the CI run
    of that head instead: the newest run whose head is the commit and which
    still holds the artifact gui-forms-test-cache-<platform> (native-platform.yml
    uploads it, 30 days). The record then has "source": "runs" and, per
    platform, the run, the artifact id and the artifact's SHA-256; its version
    is filled by fetch from the test cache's manifest. A pull request run
    builds the pull request merged into its base, so that SDK is the merge,
    not the bare head; the head names it. No floor is checked: the devkit's
    gui-forms-head.yml builds this for comparisons, never for a release.

ref
    Prints the full commit a GUI.Forms ref names: a pull request (`504` or
    `#504`, its head), a branch, a tag, or a commit (gui-forms-head.yml's
    input).

fetch
    Restores the resolved build's C++ runtime for the platform when it
    publishes one (gui-forms-runtime-<platform>.tar.gz, extracted into the
    workspace as restore_local.py extracts it; `restore_local.py runtime`
    then verifies it, and builds a runtime only when none verifies), and
    downloads the resolved build's SDK for one platform, checks it against
    the SHA-256 the record holds, and unpacks it at
    <workspace>/.sdk/gui-forms-sdk/, whatever the revision. ccache keys
    include include paths, so a per-revision path would make every devkit
    object miss on every advance; at a fixed path an object misses only when
    a header it reads changed. The revision lives in
    .sdk/gui-forms-sdk/devkit-sdk.json (the build guard reads it), not in
    the path. An SDK already unpacked from the same archive is kept.
    For a record of "source": "runs" it downloads the run's artifact (through
    gh, which the runners have), checks it against the listed SHA-256 and
    the archive's .sha256 beside it, and unpacks only the test cache's
    prefix/ (the SDK installed from that tree) at the same fixed path.

The SDK manifest asset (published by GUI.Forms beside the SDK archives):

    {"schema": 1, "version": "1.0.4", "revision": "<40 hex>",
     "platforms": {"<platform>": {"compiler_version": "23.1.7",
                                  "compiler_sha256": "<hex>",
                                  "environment": {"CCACHE_COMPILERCHECK": ..., "LANG": ...},
                                  "sdk_version": "<macOS SDK, macOS only>"}}}

Each platform's record is the producer's cache-manifest.json fields of the
same names, so a consumer can match its compiler and environment before it
builds. Every GitHub call goes through gh when it can authenticate (GH_TOKEN or
GITHUB_TOKEN set, or `gh auth status` succeeds) and the public endpoints
otherwise, so a gh that is installed but signed out is not used; tests replace `list_releases`, `read_json_asset`,
`download_asset` and `descends_from`.
"""
from __future__ import annotations

import argparse
import functools
from dataclasses import dataclass
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import re
import shutil
import subprocess
import sys
import tarfile
import tomllib
import urllib.request
import zipfile
from typing import IO, Any, BinaryIO, Callable

HARNESS: Path = Path(__file__).resolve().parent
DEVKIT_ROOT: Path = HARNESS.parent.parent
DEVKIT_FILE: Path = DEVKIT_ROOT / 'devkit.toml'
TOOLCHAIN_SPEC: Path = HARNESS / 'windows_toolchain.json'
RESOLVED_RECORD: str = '.ci/gui_forms-resolved.json'
SDK_DIRECTORY: str = '.sdk/gui-forms-sdk'
SDK_RECORD: str = 'devkit-sdk.json'
DOWNLOAD_DIRECTORY: str = '.sdk/downloads'
RUNTIME_RECORD: str = '.ci/gui_forms-runtime.json'
SDK_ASSET: str = 'gui-forms-sdk-{platform}.tar.gz'
CACHE_ASSET: str = 'gui-forms-cache-{platform}.tar.gz'
MANIFEST_ASSET: str = 'gui-forms-sdk-manifest.json'
# A GUI.Forms CI run's test cache (gui_forms tools/test_cache.py, uploaded by
# native-platform.yml): the zip holds the archive and its .sha256; the archive
# holds TEST_CACHE_ROOT/manifest.json and TEST_CACHE_ROOT/prefix/, the SDK.
TEST_CACHE_ARTIFACT: str = 'gui-forms-test-cache-{platform}'
TEST_CACHE_ARCHIVE: str = 'gui_forms_test_cache-{platform}.tar.gz'
TEST_CACHE_ROOT: str = 'gui_forms_test_cache'
RUNS_SOURCE: str = 'runs'
RUNS_LISTED: int = 30
PULL_REF: re.Pattern[str] = re.compile(r'#?([0-9]+)')
REF_TEXT: re.Pattern[str] = re.compile(r'[A-Za-z0-9._/-]+')
# Optional: the C++ runtime the build linked (macOS and Linux), restored so a
# consumer need not build it (restore_local.py runtime verifies it, and builds
# one only when none verifies).
RUNTIME_ASSET: str = 'gui-forms-runtime-{platform}.tar.gz'
CHANNELS: tuple[str, ...] = ('main', 'stable')
# windows-arm64 (owner, 2026-12-05): fetched when a build publishes it; until its jobs are green
# no devkit.toml lists it, so no resolve requires it. A resolved record carries an entry for every
# platform the build publishes, required (devkit.toml) or not, and names the optional ones it lacks.
PLATFORMS: tuple[str, ...] = ('linux-x64', 'linux-arm64', 'macos-arm64', 'windows-x64', 'windows-arm64')
RELEASES_PER_PAGE: int = 100
RELEASE_PAGES: int = 3
GITHUB_API: str = 'https://api.github.com/'
GITHUB_DOWNLOADS: str = 'https://github.com/'
BUILD_TAG: re.Pattern[str] = re.compile(r'build-([0-9a-f]{40})')
# The devkit's own lockstep publications (devkit_cache.py, lockstep.yml).
DEVKIT_REPOSITORY: str = 'malkuth-software/gui_forms_devkit'
DEVKIT_TAG: re.Pattern[str] = re.compile(r'gf-([0-9a-f]{40})')
DEVKIT_CACHE_ASSET: str = 'gui-forms-devkit-cache-{platform}.tar.gz'
VERSION_TEXT: re.Pattern[str] = re.compile(r'v?([0-9]+)\.([0-9]+)\.([0-9]+)')
FULL_SHA: re.Pattern[str] = re.compile(r'[0-9a-f]{40}')
# GitHub's compare statuses under which base is head or an ancestor of it.
DESCENDANT_STATUSES: frozenset[str] = frozenset({'ahead', 'identical'})
# Exit status when no candidate satisfies the pin (NothingQualifies).
NOTHING_QUALIFIES_EXIT: int = 3

Version = tuple[int, int, int]


class ResolveError(Exception):
    """An expected refusal; the command prints it and exits 1."""


class NothingQualifies(ResolveError):
    """No candidate satisfies the pin and the floors; the command exits NOTHING_QUALIFIES_EXIT."""


@dataclass(frozen=True)
class Pin:
    repository: str
    major: int
    minimum: Version
    channel: str
    platforms: tuple[str, ...]
    # The first GUI.Forms commit whose API the devkit uses (40 hex), or '' for none.
    minimum_revision: str = ''


@dataclass(frozen=True)
class Candidate:
    tag: str
    revision: str
    published: str
    assets: dict[str, dict[str, Any]]


def parse_version(text: str) -> Version | None:
    """(major, minor, patch) of a version or tag such as 1.0.4 or v1.0.4; None when it is not one."""
    match: re.Match[str] | None = VERSION_TEXT.fullmatch(text.strip())
    if match is None:
        return None
    version: Version = (int(match.group(1)), int(match.group(2)), int(match.group(3)))
    return version


def version_text(version: Version) -> str:
    return '.'.join(str(part) for part in version)


def load_pin(path: Path) -> Pin:
    """devkit.toml's [gui_forms] table; raises ResolveError when it is malformed."""
    stream: BinaryIO
    with path.open('rb') as stream:
        document: dict[str, Any] = tomllib.load(stream)
    table: Any = document.get('gui_forms')
    if not isinstance(table, dict):
        raise ResolveError(str(path) + ' has no [gui_forms] table')
    minimum: Version | None = parse_version(str(table.get('minimum', '')))
    major: Any = table.get('major')
    if not isinstance(major, int) or minimum is None or minimum[0] != major:
        raise ResolveError(str(path) + ': [gui_forms] needs an integer major and a minimum x.y.z within it')
    channel: str = str(table.get('channel', 'main'))
    if channel not in CHANNELS:
        raise ResolveError(str(path) + ': channel must be main or stable, not ' + channel)
    platforms: tuple[str, ...] = tuple(str(name) for name in table.get('platforms', PLATFORMS))
    unknown: list[str] = sorted(set(platforms) - set(PLATFORMS))
    if unknown or not platforms:
        raise ResolveError(str(path) + ': unknown or no platforms: ' + ', '.join(unknown))
    repository: str = str(table.get('repository', ''))
    if repository.count('/') != 1:
        raise ResolveError(str(path) + ': repository must be owner/name')
    minimum_revision: str = str(table.get('minimum_revision', ''))
    if minimum_revision and FULL_SHA.fullmatch(minimum_revision) is None:
        raise ResolveError(str(path) + ': minimum_revision must be a full commit (40 lowercase hexadecimal '
                           'characters), not ' + minimum_revision)
    pin: Pin = Pin(repository, major, minimum, channel, platforms, minimum_revision)
    return pin


def harness_llvm() -> str:
    """The LLVM release this harness's toolchain pins (windows_toolchain.json "llvm")."""
    spec: dict[str, Any] = json.loads(TOOLCHAIN_SPEC.read_text(encoding='utf-8'))
    llvm: str = str(spec.get('llvm', ''))
    return llvm


def github_request(url: str) -> urllib.request.Request:
    request: urllib.request.Request = urllib.request.Request(url, headers={'User-Agent': 'gui-forms-devkit-resolve'})
    token: str = os.environ.get('GH_TOKEN', '') or os.environ.get('GITHUB_TOKEN', '')
    if token:
        request.add_header('Authorization', 'Bearer ' + token)
    return request


def gh_usable() -> bool:
    """Whether GitHub calls can go through gh: it is installed and can authenticate, by a token in the
    environment or a signed-in account. A signed-out gh fails every call, so the public API is used instead."""
    return gh_usable_for(shutil.which('gh') is not None,
                         bool(os.environ.get('GH_TOKEN', '') or os.environ.get('GITHUB_TOKEN', '')),
                         gh_signed_in)


def gh_usable_for(installed: bool, token: bool, signed_in: Callable[[], bool]) -> bool:
    """gh_usable's rule over its facts; signed_in is asked only when installed and no token is set."""
    if not installed:
        return False
    if token:
        return True
    return signed_in()


@functools.cache
def gh_signed_in() -> bool:
    """Whether `gh auth status` reports a signed-in github.com account (asked once per run)."""
    try:
        completed: subprocess.CompletedProcess[str] = subprocess.run(
            ['gh', 'auth', 'status', '--hostname', 'github.com'], capture_output=True, text=True, check=False,
            timeout=30)
    except (OSError, subprocess.TimeoutExpired):
        return False
    return completed.returncode == 0


def gh_json(path: str) -> Any:
    """GET a GitHub API path through gh when it can authenticate, else from the public API."""
    if not gh_usable():
        try:
            with urllib.request.urlopen(github_request(GITHUB_API + path), timeout=60) as response:
                value: Any = json.loads(response.read().decode('utf-8'))
        except OSError as error:
            raise ResolveError('GET ' + GITHUB_API + path + ' failed: ' + str(error)) from error
        return value
    # gh writes UTF-8; text=True alone decodes with the locale's code page (cp1252 on Windows).
    completed: subprocess.CompletedProcess[str] = subprocess.run(['gh', 'api', path], capture_output=True,
                                                                 text=True, encoding='utf-8', check=False)
    if completed.returncode != 0:
        raise ResolveError('gh api ' + path + ' failed: ' + completed.stderr.strip())
    listed: Any = json.loads(completed.stdout)
    return listed


def list_releases(repository: str) -> list[dict[str, Any]]:
    """The newest releases of repository, up to RELEASE_PAGES pages."""
    releases: list[dict[str, Any]] = []
    page: int
    for page in range(1, RELEASE_PAGES + 1):
        listed: list[dict[str, Any]] = gh_json('repos/' + repository + '/releases?per_page=' + str(RELEASES_PER_PAGE)
                                               + '&page=' + str(page))
        releases.extend(listed)
        if len(listed) < RELEASES_PER_PAGE:
            break
    return releases


def descends_from(repository: str, ancestor: str, revision: str) -> bool:
    """Whether revision is ancestor or has it as an ancestor, by GitHub's compare of the two."""
    compared: Any = gh_json('repos/' + repository + '/compare/' + ancestor + '...' + revision + '?per_page=1')
    status: str = str(compared.get('status', '')) if isinstance(compared, dict) else ''
    if not status:
        raise ResolveError('comparing ' + ancestor[:12] + '...' + revision[:12] + ' in ' + repository
                           + ' gave no status')
    return status in DESCENDANT_STATUSES


def download_asset(repository: str, tag: str, name: str, directory: Path) -> Path:
    """Downloads one release asset into directory; returns its path."""
    directory.mkdir(parents=True, exist_ok=True)
    path: Path = directory / name
    if not gh_usable():
        url: str = GITHUB_DOWNLOADS + repository + '/releases/download/' + tag + '/' + name
        try:
            stream: BinaryIO
            with urllib.request.urlopen(github_request(url), timeout=600) as response, path.open('wb') as stream:
                shutil.copyfileobj(response, stream)
        except OSError as error:
            raise ResolveError('downloading ' + url + ' failed: ' + str(error)) from error
        return path
    subprocess.run(['gh', 'release', 'download', tag, '--repo', repository, '--pattern', name, '--dir',
                    str(directory), '--clobber'], check=True)
    return path


def read_json_asset(repository: str, tag: str, name: str, directory: Path) -> dict[str, Any]:
    """A small JSON release asset, downloaded and parsed."""
    path: Path = download_asset(repository, tag, name, directory)
    value: Any = json.loads(path.read_text(encoding='utf-8'))
    record: dict[str, Any] = value if isinstance(value, dict) else {}
    return record


def resolve_ref(repository: str, ref: str, api: Callable[[str], Any] = gh_json) -> str:
    """The full commit ref names: a pull request number (its head), a full commit, or a branch, tag or short
    commit (GitHub's commit of that name)."""
    text: str = ref.strip()
    pull: re.Match[str] | None = PULL_REF.fullmatch(text)
    head: Any
    if pull is not None:
        value: Any = api('repos/' + repository + '/pulls/' + pull.group(1))
        head = value.get('head', {}).get('sha', '') if isinstance(value, dict) else ''
    elif FULL_SHA.fullmatch(text.lower()):
        head = text.lower()
    elif REF_TEXT.fullmatch(text) and '..' not in text and not text.startswith('/'):
        named: Any = api('repos/' + repository + '/commits/' + text)
        head = named.get('sha', '') if isinstance(named, dict) else ''
    else:
        raise ResolveError('Not a GUI.Forms pull request, branch, tag or commit: ' + repr(ref))
    if not isinstance(head, str) or not FULL_SHA.fullmatch(head):
        raise ResolveError(repr(ref) + ' names no commit in ' + repository)
    return head


def list_runs(repository: str, revision: str) -> list[dict[str, Any]]:
    """The newest workflow runs of repository whose head is revision."""
    listed: Any = gh_json('repos/' + repository + '/actions/runs?head_sha=' + revision + '&per_page='
                          + str(RUNS_LISTED))
    runs: Any = listed.get('workflow_runs', []) if isinstance(listed, dict) else []
    return [run for run in runs if isinstance(run, dict)]


def list_artifacts(repository: str, run: str) -> list[dict[str, Any]]:
    listed: Any = gh_json('repos/' + repository + '/actions/runs/' + run + '/artifacts?per_page=100')
    artifacts: Any = listed.get('artifacts', []) if isinstance(listed, dict) else []
    return [artifact for artifact in artifacts if isinstance(artifact, dict)]


def download_artifact(repository: str, artifact: str, name: str, directory: Path) -> Path:
    """Downloads one workflow artifact's zip into directory through gh (the artifact endpoint needs a token and
    redirects to storage that refuses one); returns its path."""
    if not gh_usable():
        raise ResolveError('Downloading the artifact ' + name + ' needs gh, signed in or with GH_TOKEN set')
    directory.mkdir(parents=True, exist_ok=True)
    path: Path = directory / (name + '.zip')
    stream: BinaryIO
    with path.open('wb') as stream:
        completed: subprocess.CompletedProcess[bytes] = subprocess.run(
            ['gh', 'api', 'repos/' + repository + '/actions/artifacts/' + artifact + '/zip'], stdout=stream,
            stderr=subprocess.PIPE, check=False)
    if completed.returncode != 0:
        raise ResolveError('downloading the artifact ' + name + ' (' + artifact + ') of ' + repository + ' failed: '
                           + completed.stderr.decode('utf-8', 'replace').strip())
    return path


def resolve_run(pin: Pin, revision: str, runs: Callable[[str, str], list[dict[str, Any]]] = list_runs,
                artifacts: Callable[[str, str], list[dict[str, Any]]] = list_artifacts) -> dict[str, Any]:
    """The record of revision's SDKs from its CI runs' test caches: per platform, the newest run whose head is
    revision and which still holds that platform's artifact; raises NothingQualifies when no run holds one."""
    listed: list[dict[str, Any]] = [run for run in runs(pin.repository, revision)
                                    if run.get('head_sha') == revision and str(run.get('id', '')).isdigit()]
    listed.sort(key=lambda run: int(run['id']), reverse=True)
    assets: dict[str, dict[str, dict[str, str]]] = {}
    run: dict[str, Any]
    # Optional platforms are taken from the runs listed for the required ones, never searched for further.
    wanted: tuple[str, ...] = pin.platforms + optional_platforms(pin)
    for run in listed:
        if all(platform in assets for platform in pin.platforms):
            break
        missing: list[str] = [platform for platform in wanted if platform not in assets]
        held: dict[str, dict[str, Any]] = {str(artifact.get('name', '')): artifact
                                            for artifact in artifacts(pin.repository, str(run['id']))
                                            if not artifact.get('expired')}
        platform: str
        for platform in missing:
            artifact: dict[str, Any] | None = held.get(TEST_CACHE_ARTIFACT.format(platform=platform))
            if artifact is not None:
                assets[platform] = {'sdk': {'name': str(artifact['name']), 'sha256': asset_digest(artifact),
                                            'run': str(run['id']), 'artifact': str(artifact.get('id', ''))}}
    if not assets:
        raise NothingQualifies('No CI run of ' + revision[:12] + ' in ' + pin.repository + ' holds a test cache ('
                               + TEST_CACHE_ARTIFACT.format(platform='<platform>') + ')')
    absent: list[str] = [platform for platform in pin.platforms if platform not in assets]
    if absent:
        print('No CI run of ' + revision[:12] + ' holds the test cache of ' + ', '.join(absent)
              + '; those platforms cannot build it', flush=True)
    record: dict[str, Any] = {'schema': 1, 'repository': pin.repository, 'channel': pin.channel,
                              'source': RUNS_SOURCE, 'tag': 'runs-' + revision[:12], 'revision': revision,
                              'version': '', 'major': pin.major, 'minimum': version_text(pin.minimum),
                              'minimum_revision': pin.minimum_revision,
                              'manifest': {'revision': revision, 'platforms': {}}, 'assets': assets,
                              'optional_absent': [platform for platform in optional_platforms(pin)
                                                  if platform not in assets]}
    return record


def optional_platforms(pin: Pin) -> tuple[str, ...]:
    """The known platforms devkit.toml does not require: recorded when a build publishes them."""
    return tuple(platform for platform in PLATFORMS if platform not in pin.platforms)


def required_assets(platforms: tuple[str, ...]) -> list[str]:
    names: list[str] = [MANIFEST_ASSET]
    platform: str
    for platform in platforms:
        names.append(SDK_ASSET.format(platform=platform))
        names.append(CACHE_ASSET.format(platform=platform))
    return names


def candidates(releases: list[dict[str, Any]], pin: Pin, channel: str) -> list[Candidate]:
    """The releases of the channel that carry every required asset, in the order they are tried."""
    wanted: list[str] = required_assets(pin.platforms)
    found: list[Candidate] = []
    release: dict[str, Any]
    for release in releases:
        tag: str = str(release.get('tag_name', ''))
        build: re.Match[str] | None = BUILD_TAG.fullmatch(tag)
        if channel == 'main':
            if build is None or not release.get('prerelease'):
                continue
            revision: str = build.group(1)
        else:
            tagged: Version | None = parse_version(tag)
            if build is not None or release.get('prerelease') or tagged is None or tagged[0] != pin.major:
                continue
            revision = str(release.get('target_commitish', ''))
        assets: dict[str, dict[str, Any]] = {str(asset.get('name', '')): asset for asset in release.get('assets', [])}
        if any(name not in assets for name in wanted):
            continue
        found.append(Candidate(tag, revision, str(release.get('published_at', '')), assets))
    if channel == 'main':
        found.sort(key=lambda candidate: candidate.published, reverse=True)
    else:
        found.sort(key=lambda candidate: parse_version(candidate.tag) or (0, 0, 0), reverse=True)
    return found


def cached_revisions(releases: list[dict[str, Any]], platforms: tuple[str, ...]) -> frozenset[str]:
    """The GUI.Forms commits whose devkit `gf-<sha>` pre-release carries every platform's devkit cache."""
    wanted: list[str] = [DEVKIT_CACHE_ASSET.format(platform=platform) for platform in platforms]
    revisions: set[str] = set()
    release: dict[str, Any]
    for release in releases:
        tagged: re.Match[str] | None = DEVKIT_TAG.fullmatch(str(release.get('tag_name', '')))
        if tagged is None or not release.get('prerelease'):
            continue
        names: set[str] = {str(asset.get('name', '')) for asset in release.get('assets', [])}
        if all(name in names for name in wanted):
            revisions.add(tagged.group(1))
    return frozenset(revisions)


def refusal(manifest: dict[str, Any], pin: Pin, llvm: str, exact: Version | None) -> str:
    """Why this SDK manifest does not satisfy the pin; empty when it does."""
    version: Version | None = parse_version(str(manifest.get('version', '')))
    if version is None:
        return 'its SDK manifest names no version'
    if version[0] != pin.major:
        return 'version ' + version_text(version) + ' is outside major ' + str(pin.major)
    if version < pin.minimum:
        return 'version ' + version_text(version) + ' is below the floor ' + version_text(pin.minimum)
    if exact is not None and version != exact:
        return 'version ' + version_text(version) + ' is not the floor ' + version_text(exact)
    records: Any = manifest.get('platforms')
    platform: str
    for platform in pin.platforms:
        record: Any = records.get(platform) if isinstance(records, dict) else None
        if not isinstance(record, dict):
            return 'its SDK manifest has no record for ' + platform
        compiler: str = str(record.get('compiler_version', ''))
        if compiler != llvm:
            return platform + ' was built with LLVM ' + (compiler or '(unrecorded)') + ', this harness pins ' + llvm
    return ''


def asset_digest(asset: dict[str, Any]) -> str:
    digest: str = str(asset.get('digest', ''))
    return digest[len('sha256:'):] if digest.startswith('sha256:') else ''


def resolved_record(pin: Pin, channel: str, candidate: Candidate, manifest: dict[str, Any]) -> dict[str, Any]:
    assets: dict[str, dict[str, dict[str, str]]] = {}
    platform: str
    for platform in pin.platforms:
        entry: dict[str, dict[str, str]] = {}
        kind: str
        pattern: str
        for kind, pattern in (('sdk', SDK_ASSET), ('cache', CACHE_ASSET)):
            name: str = pattern.format(platform=platform)
            entry[kind] = {'name': name, 'sha256': asset_digest(candidate.assets[name])}
        runtime: str = RUNTIME_ASSET.format(platform=platform)
        if runtime in candidate.assets:
            entry['runtime'] = {'name': runtime, 'sha256': asset_digest(candidate.assets[runtime])}
        assets[platform] = entry
    absent: list[str] = []
    for platform in optional_platforms(pin):
        sdk_name: str = SDK_ASSET.format(platform=platform)
        if sdk_name not in candidate.assets:
            absent.append(platform)
            continue
        optional: dict[str, dict[str, str]] = {'sdk': {'name': sdk_name,
                                                       'sha256': asset_digest(candidate.assets[sdk_name])}}
        for kind, pattern in (('cache', CACHE_ASSET), ('runtime', RUNTIME_ASSET)):
            name = pattern.format(platform=platform)
            if name in candidate.assets:
                optional[kind] = {'name': name, 'sha256': asset_digest(candidate.assets[name])}
        assets[platform] = optional
    revision: str = str(manifest.get('revision', '')) or candidate.revision
    record: dict[str, Any] = {'schema': 1, 'repository': pin.repository, 'channel': channel, 'tag': candidate.tag,
                              'revision': revision, 'version': str(manifest.get('version', '')),
                              'major': pin.major, 'minimum': version_text(pin.minimum),
                              'minimum_revision': pin.minimum_revision, 'manifest': manifest, 'assets': assets,
                              'optional_absent': absent}
    return record


def resolve(pin: Pin, workspace: Path, channel: str, revision: str = '', floor: bool = False, before: str = '',
            releases: Callable[[str], list[dict[str, Any]]] = list_releases,
            manifest_reader: Callable[[str, str, str, Path], dict[str, Any]] = read_json_asset,
            cached: frozenset[str] | None = None, revision_floor: bool = True,
            ancestry: Callable[[str, str, str], bool] = descends_from) -> dict[str, Any]:
    """The record of the first candidate satisfying the pin and its floors; raises NothingQualifies naming why
    each was refused.

    With `cached` (cached_revisions), candidates whose commit is in it are
    tried first, newest first, and the rest after them. With revision_floor
    (the default) and a pin naming minimum_revision, a candidate must be
    that commit or descend from it (`ancestry`); a candidate is compared
    only once its manifest has passed.
    """
    llvm: str = harness_llvm()
    floor_revision: str = pin.minimum_revision if revision_floor else ''
    exact: Version | None = pin.minimum if floor else None
    listed: list[Candidate] = candidates(releases(pin.repository), pin, channel)
    if cached is not None:
        preferred: list[Candidate] = [candidate for candidate in listed if candidate.revision in cached]
        if not preferred:
            print('No green GUI.Forms build has a published devkit cache; taking the newest green build, whose '
                  'compiles the restored cache may not hold', flush=True)
        listed = preferred + [candidate for candidate in listed if candidate.revision not in cached]
    if revision:
        listed = [candidate for candidate in listed if candidate.revision.startswith(revision.lower())]
    if before:
        later: list[int] = [index for index, candidate in enumerate(listed)
                            if candidate.revision.startswith(before.lower())]
        if not later:
            raise ResolveError('No ' + channel + ' build of ' + before + ' in ' + pin.repository
                               + ' to take the one before')
        listed = listed[later[0] + 1:]
    refusals: list[str] = []
    candidate: Candidate
    for candidate in listed:
        manifest: dict[str, Any] = manifest_reader(pin.repository, candidate.tag, MANIFEST_ASSET,
                                                   workspace / DOWNLOAD_DIRECTORY / candidate.tag)
        why: str = refusal(manifest, pin, llvm, exact)
        if not why and floor_revision:
            commit: str = str(manifest.get('revision', '')) or candidate.revision
            if not ancestry(pin.repository, floor_revision, commit):
                why = 'commit ' + commit[:12] + ' predates the revision floor ' + floor_revision[:12]
        if not why:
            return resolved_record(pin, channel, candidate, manifest)
        refusals.append(candidate.tag + ': ' + why)
    wanted: str = ('revision ' + revision if revision else 'a build before ' + before if before else 'the floor ' + version_text(pin.minimum) if floor
                   else 'major ' + str(pin.major) + ' at least ' + version_text(pin.minimum))
    if floor_revision:
        wanted += ' at or after ' + floor_revision[:12]
    detail: str = ('; '.join(refusals[:5]) if refusals else 'no ' + channel + ' release carries every platform\'s '
                   'SDK and cache (' + ', '.join(pin.platforms) + ') and ' + MANIFEST_ASSET)
    raise NothingQualifies('No green GUI.Forms build for ' + wanted + ' in ' + pin.repository + ': ' + detail)


def write_resolved(workspace: Path, record: dict[str, Any]) -> Path:
    path: Path = workspace / RESOLVED_RECORD
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(record, indent=2, sort_keys=True) + '\n', encoding='utf-8')
    return path


def read_resolved(workspace: Path) -> dict[str, Any]:
    path: Path = workspace / RESOLVED_RECORD
    if not path.is_file():
        raise ResolveError('No ' + RESOLVED_RECORD + ' in ' + str(workspace) + '; run resolve first')
    value: Any = json.loads(path.read_text(encoding='utf-8'))
    record: dict[str, Any] = value if isinstance(value, dict) else {}
    return record


def file_digest(path: Path) -> str:
    stream: BinaryIO
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def common_top(names: list[PurePosixPath]) -> str:
    """The one top directory every member lies under, or "" (members then unpack as they are)."""
    tops: set[str] = {name.parts[0] for name in names if name.parts}
    if len(tops) != 1:
        return ''
    top: str = next(iter(tops))
    nested: bool = all(len(name.parts) > 1 or name.parts == (top,) for name in names)
    return top if nested else ''


def unpack_sdk(archive: Path, destination: Path) -> None:
    """Unpacks an SDK archive at destination, replacing what was there; a single top directory is stripped.

    Members must be relative and stay inside. The archive is unpacked beside
    destination first, so a failed unpack leaves the previous SDK in place.
    """
    staging: Path = destination.with_name(destination.name + '.new')
    shutil.rmtree(staging, ignore_errors=True)
    payload: tarfile.TarFile
    with tarfile.open(archive, 'r:*') as payload:
        members: list[tarfile.TarInfo] = payload.getmembers()
        names: list[PurePosixPath] = [PurePosixPath(member.name) for member in members]
        name: PurePosixPath
        for name in names:
            if not name.parts or name.is_absolute() or '..' in name.parts:
                raise ResolveError('Unexpected SDK archive member: ' + str(name))
        top: str = common_top(names)
        member: tarfile.TarInfo
        for member in members:
            if top:
                parts: tuple[str, ...] = PurePosixPath(member.name).parts[1:]
                if not parts:
                    continue
                member.name = PurePosixPath(*parts).as_posix()
            payload.extract(member, staging, filter='data')
    replace_directory(staging, destination)


def replace_directory(staging: Path, destination: Path) -> None:
    """Moves staging to destination, replacing what was there."""
    previous: Path = destination.with_name(destination.name + '.old')
    shutil.rmtree(previous, ignore_errors=True)
    if destination.exists():
        destination.rename(previous)
    staging.rename(destination)
    shutil.rmtree(previous, ignore_errors=True)


class HashingReader:
    """A read-only stream that hashes what passes through it."""

    def __init__(self, stream: IO[bytes]) -> None:
        self.stream: IO[bytes] = stream
        self.digest: Any = hashlib.sha256()

    def read(self, size: int = -1) -> bytes:
        data: bytes = self.stream.read(size)
        self.digest.update(data)
        return data

    def drain(self) -> str:
        """Reads the rest; returns the hex digest of everything."""
        while self.read(1 << 20):
            pass
        return str(self.digest.hexdigest())


def checked_name(name: str) -> PurePosixPath:
    path: PurePosixPath = PurePosixPath(name)
    if not path.parts or path.is_absolute() or '..' in path.parts:
        raise ResolveError('Unexpected test cache archive member: ' + name)
    return path


def unpack_test_cache(bundle_path: Path, platform: str, destination: Path) -> dict[str, Any]:
    """Unpacks the prefix/ of a test cache artifact's archive at destination, replacing what was there; returns
    the archive's manifest.

    The archive is checked against the .sha256 beside it in the zip and its
    manifest must name platform; on any refusal the previous SDK stays.
    """
    archive_name: str = TEST_CACHE_ARCHIVE.format(platform=platform)
    staging: Path = destination.with_name(destination.name + '.new')
    shutil.rmtree(staging, ignore_errors=True)
    staging.mkdir(parents=True)
    manifest: dict[str, Any] = {}
    try:
        bundle: zipfile.ZipFile
        with zipfile.ZipFile(bundle_path) as bundle:
            names: list[str] = bundle.namelist()
            if archive_name not in names:
                raise ResolveError(bundle_path.name + ' holds no ' + archive_name + ' (it holds '
                                   + ', '.join(names[:5]) + ')')
            expected: str = ''
            if archive_name + '.sha256' in names:
                expected = bundle.read(archive_name + '.sha256').decode('utf-8').split()[0]
            raw: IO[bytes]
            with bundle.open(archive_name) as raw:
                hashing: HashingReader = HashingReader(raw)
                payload: tarfile.TarFile
                with tarfile.open(fileobj=hashing, mode='r|gz') as payload:
                    member: tarfile.TarInfo
                    for member in payload:
                        parts: tuple[str, ...] = checked_name(member.name).parts
                        if parts[0] != TEST_CACHE_ROOT:
                            continue
                        if parts[1:] == ('manifest.json',) and member.isfile():
                            content: IO[bytes] | None = payload.extractfile(member)
                            value: Any = json.loads(content.read().decode('utf-8')) if content else {}
                            manifest = value if isinstance(value, dict) else {}
                        elif len(parts) > 2 and parts[1] == 'prefix':
                            member.name = PurePosixPath(*parts[2:]).as_posix()
                            if member.islnk():
                                linked: tuple[str, ...] = checked_name(member.linkname).parts
                                if linked[:2] != (TEST_CACHE_ROOT, 'prefix') or len(linked) < 3:
                                    raise ResolveError('A hard link outside the prefix: ' + member.linkname)
                                member.linkname = PurePosixPath(*linked[2:]).as_posix()
                            payload.extract(member, staging, filter='data')
                digest: str = hashing.drain()
        if expected and digest != expected:
            raise ResolveError(archive_name + ' does not match the SHA-256 beside it')
        if not manifest:
            raise ResolveError(archive_name + ' has no ' + TEST_CACHE_ROOT + '/manifest.json')
        if manifest.get('platform') != platform:
            raise ResolveError(archive_name + ' was packed for ' + str(manifest.get('platform')) + ', not ' + platform)
        if not any(staging.iterdir()):
            raise ResolveError(archive_name + ' has no ' + TEST_CACHE_ROOT + '/prefix/')
    except (ResolveError, OSError, tarfile.TarError, zipfile.BadZipFile, ValueError):
        shutil.rmtree(staging, ignore_errors=True)
        raise
    replace_directory(staging, destination)
    return manifest


def extract_into(archive: Path, workspace: Path) -> None:
    """Extracts an archive into the workspace; members must be relative and stay inside."""
    payload: tarfile.TarFile
    with tarfile.open(archive, 'r:*') as payload:
        member: tarfile.TarInfo
        for member in payload.getmembers():
            name: PurePosixPath = PurePosixPath(member.name)
            if not name.parts or name.is_absolute() or '..' in name.parts:
                raise ResolveError('Unexpected runtime archive member: ' + member.name)
        payload.extractall(workspace, filter='data')


def fetch_runtime(workspace: Path, record: dict[str, Any], runtime: dict[str, str], dry_run: bool,
                  downloader: Callable[[str, str, str, Path], Path]) -> None:
    """Restores the build's runtime asset into the workspace, once per asset."""
    marker: Path = workspace / RUNTIME_RECORD
    if marker.is_file() and json.loads(marker.read_text(encoding='utf-8')).get('sha256') == runtime['sha256'] \
            and runtime['sha256']:
        return
    if dry_run:
        print('would restore ' + runtime['name'] + ' of ' + str(record.get('tag')) + ' into ' + str(workspace),
              flush=True)
        return
    archive: Path = downloader(str(record['repository']), str(record['tag']), runtime['name'],
                               workspace / DOWNLOAD_DIRECTORY)
    digest: str = file_digest(archive)
    if runtime['sha256'] and digest != runtime['sha256']:
        raise ResolveError(runtime['name'] + ' of ' + str(record['tag']) + ' does not match its recorded SHA-256')
    extract_into(archive, workspace)
    marker.parent.mkdir(parents=True, exist_ok=True)
    marker.write_text(json.dumps({'tag': record['tag'], 'asset': runtime['name'], 'sha256': digest}) + '\n',
                      encoding='utf-8')
    print('Restored ' + runtime['name'] + ' of ' + str(record['tag']) + '; restore_local.py runtime verifies it',
          flush=True)


def fetch_test_cache(workspace: Path, record: dict[str, Any], platform: str, sdk: dict[str, str], dry_run: bool,
                     downloader: Callable[[str, str, str, Path], Path]) -> Path:
    """Unpacks a CI run's test cache SDK (a record of source "runs") at the fixed path; returns that path."""
    destination: Path = workspace / SDK_DIRECTORY
    marker: Path = destination / SDK_RECORD
    present: dict[str, Any] = {}
    if marker.is_file():
        present = json.loads(marker.read_text(encoding='utf-8'))
    if (present.get('sha256') == sdk['sha256'] and present.get('platform') == platform and sdk['sha256']
            and present.get('revision') == record['revision']):
        print('The test cache SDK of run ' + sdk['run'] + ' is already at ' + str(destination), flush=True)
        if present.get('version') and not record.get('version'):
            write_resolved(workspace, dict(record, version=present['version']))
        return destination
    if dry_run:
        print('would download ' + sdk['name'] + ' of run ' + sdk['run'] + ' and unpack its prefix at '
              + str(destination), flush=True)
        return destination
    bundle: Path = downloader(str(record['repository']), sdk['artifact'], sdk['name'], workspace / DOWNLOAD_DIRECTORY)
    digest: str = file_digest(bundle)
    if sdk['sha256'] and digest != sdk['sha256']:
        raise ResolveError(sdk['name'] + ' of run ' + sdk['run'] + ' does not match its listed SHA-256')
    manifest: dict[str, Any] = unpack_test_cache(bundle, platform, destination)
    bundle.unlink()
    version: str = str(manifest.get('version', ''))
    written: dict[str, Any] = {'schema': 1, 'repository': record['repository'], 'tag': 'run-' + sdk['run'],
                               'revision': record['revision'], 'version': version, 'platform': platform,
                               'asset': sdk['name'], 'sha256': digest,
                               'packed_commit': str(manifest.get('commit', '')), 'tree': str(manifest.get('tree', '')),
                               'producer': {'compiler_version': str(manifest.get('cxx_compiler_version', ''))}}
    marker.write_text(json.dumps(written, indent=2, sort_keys=True) + '\n', encoding='utf-8')
    write_resolved(workspace, dict(record, version=version))
    print('Unpacked the GUI.Forms ' + version + ' test cache SDK of run ' + sdk['run'] + ' (head '
          + str(record['revision'])[:12] + ', packed from ' + str(manifest.get('commit', ''))[:12] + ') for '
          + platform + ' at ' + str(destination), flush=True)
    return destination


def fetch(workspace: Path, platform: str, dry_run: bool = False,
          downloader: Callable[[str, str, str, Path], Path] = download_asset,
          artifact_downloader: Callable[[str, str, str, Path], Path] = download_artifact) -> Path:
    """Restores the resolved build's runtime when it has one and unpacks its SDK for platform at the fixed path;
    returns that path."""
    record: dict[str, Any] = read_resolved(workspace)
    assets: Any = record.get('assets', {}).get(platform)
    if not isinstance(assets, dict):
        reason: str = (' (an optional platform this build does not publish)'
                       if platform in record.get('optional_absent', []) else '')
        raise ResolveError('The resolved build ' + str(record.get('tag')) + ' has no SDK for ' + platform + reason)
    if record.get('source') == RUNS_SOURCE:
        return fetch_test_cache(workspace, record, platform, assets['sdk'], dry_run, artifact_downloader)
    if isinstance(assets.get('runtime'), dict):
        fetch_runtime(workspace, record, assets['runtime'], dry_run, downloader)
    sdk: dict[str, str] = assets['sdk']
    destination: Path = workspace / SDK_DIRECTORY
    marker: Path = destination / SDK_RECORD
    if marker.is_file():
        present: dict[str, Any] = json.loads(marker.read_text(encoding='utf-8'))
        if present.get('sha256') == sdk['sha256'] and present.get('platform') == platform and sdk['sha256']:
            print('The SDK of ' + str(record.get('tag')) + ' is already at ' + str(destination), flush=True)
            return destination
    if dry_run:
        print('would download ' + sdk['name'] + ' of ' + str(record.get('tag')) + ' and unpack it at '
              + str(destination), flush=True)
        return destination
    archive: Path = downloader(str(record['repository']), str(record['tag']), sdk['name'],
                               workspace / DOWNLOAD_DIRECTORY)
    digest: str = file_digest(archive)
    if sdk['sha256'] and digest != sdk['sha256']:
        raise ResolveError(sdk['name'] + ' of ' + str(record['tag']) + ' does not match its recorded SHA-256')
    unpack_sdk(archive, destination)
    platform_record: Any = record.get('manifest', {}).get('platforms', {}).get(platform, {})
    written: dict[str, Any] = {'schema': 1, 'repository': record['repository'], 'tag': record['tag'],
                               'revision': record['revision'], 'version': record['version'], 'platform': platform,
                               'asset': sdk['name'], 'sha256': digest, 'producer': platform_record}
    marker.write_text(json.dumps(written, indent=2, sort_keys=True) + '\n', encoding='utf-8')
    print('Unpacked GUI.Forms ' + str(record['version']) + ' (' + str(record['revision'])[:12] + ') for ' + platform
          + ' at ' + str(destination), flush=True)
    return destination


def main(argv: list[str] | None = None) -> int:
    parser: argparse.ArgumentParser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    commands: argparse._SubParsersAction[argparse.ArgumentParser] = parser.add_subparsers(dest='command',
                                                                                          required=True)
    resolving: argparse.ArgumentParser = commands.add_parser('resolve')
    resolving.add_argument('--devkit', type=Path, default=DEVKIT_FILE)
    resolving.add_argument('--workspace', type=Path, default=DEVKIT_ROOT)
    resolving.add_argument('--channel', choices=CHANNELS, default=None)
    exact: argparse._MutuallyExclusiveGroup = resolving.add_mutually_exclusive_group()
    exact.add_argument('--revision', default='')
    exact.add_argument('--floor', action='store_true')
    exact.add_argument('--before', default='')
    exact.add_argument('--cached', action='store_true')
    resolving.add_argument('--ignore-revision-floor', action='store_true',
                           help='drop devkit.toml\'s minimum_revision (the version floor still holds)')
    resolving.add_argument('--or-run', action='store_true',
                           help='with --revision: take a CI run\'s test cache SDK when the commit has no green build')
    resolving.add_argument('--devkit-repository', default=os.environ.get('GITHUB_REPOSITORY', DEVKIT_REPOSITORY))
    resolving.add_argument('--dry-run', action='store_true')
    fetching: argparse.ArgumentParser = commands.add_parser('fetch')
    fetching.add_argument('--workspace', type=Path, default=DEVKIT_ROOT)
    fetching.add_argument('--platform', choices=PLATFORMS, required=True)
    fetching.add_argument('--dry-run', action='store_true')
    naming: argparse.ArgumentParser = commands.add_parser('ref')
    naming.add_argument('--ref', required=True)
    naming.add_argument('--devkit', type=Path, default=DEVKIT_FILE)
    arguments: argparse.Namespace = parser.parse_args(argv)
    try:
        if arguments.command == 'ref':
            print(resolve_ref(load_pin(arguments.devkit).repository, arguments.ref), flush=True)
        elif arguments.command == 'resolve':
            pin: Pin = load_pin(arguments.devkit)
            channel: str = arguments.channel or pin.channel
            cached: frozenset[str] | None = None
            if arguments.cached:
                cached = cached_revisions(list_releases(arguments.devkit_repository), pin.platforms)
            if arguments.or_run and not FULL_SHA.fullmatch(arguments.revision):
                raise ResolveError('--or-run needs --revision with a full commit')
            record: dict[str, Any]
            try:
                record = resolve(pin, arguments.workspace.resolve(), channel, arguments.revision, arguments.floor,
                                 arguments.before, cached=cached, revision_floor=not arguments.ignore_revision_floor)
            except NothingQualifies as refused:
                if not arguments.or_run:
                    raise
                print(str(refused) + '; taking its CI runs\' test caches', flush=True)
                record = resolve_run(pin, arguments.revision)
            print('GUI.Forms ' + (record['version'] or 'test cache') + ' at ' + record['revision'][:12] + ' ('
                  + record['tag'] + ')', flush=True)
            if not arguments.dry_run:
                print('Wrote ' + str(write_resolved(arguments.workspace.resolve(), record)), flush=True)
        else:
            fetch(arguments.workspace.resolve(), arguments.platform, arguments.dry_run)
    except NothingQualifies as error:
        print('resolve_gui_forms: ' + str(error), file=sys.stderr)
        return NOTHING_QUALIFIES_EXIT
    except ResolveError as error:
        print('resolve_gui_forms: ' + str(error), file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
