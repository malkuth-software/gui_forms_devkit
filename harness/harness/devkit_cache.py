#!/usr/bin/env python3
"""The devkit's own compiler cache and the cache proof.

    python3 -B harness/harness/devkit_cache.py pack --workspace W --platform P --build-dir B
            --revision SHA --compiler PATH
    python3 -B harness/harness/devkit_cache.py stamp --workspace W --platform P --build-dir B
    python3 -B harness/harness/devkit_cache.py restore --workspace W --platform P [--repository R]
            [--tag TAG | --revision SHA]
    python3 -B harness/harness/devkit_cache.py expect --workspace W --row ROW
    python3 -B harness/harness/devkit_cache.py prove --workspace W --platform P --row ROW --stats FILE
            [--gui-forms LABEL]

pack
    After a lockstep build: records each object's inputs (build_guard.py
    record, .ci/devkit-deps.json), writes cache-manifest.json (the compiler's
    SHA-256, the ccache settings and locale the compiles ran with, and the GUI.Forms
    build it was made against, from .ci/gui_forms-resolved.json), and packs
    .ccache/, the dependency record and the manifest into
    gui-forms-devkit-cache-<platform>.tar.gz at the workspace root, the name
    projects/gui_forms_devkit.toml gives publish_cache.py. It also writes the
    identity publish_cache.py checks (.ci/inputs.json: platform, revision).
    The settings are the build's launcher environment
    (GUI_FORMS_DEVKIT_COMPILE_ENVIRONMENT in the build directory's
    CMakeCache.txt, DevkitBuildGuard.cmake), not the job's: the launcher
    sets them from the restored cache or the SDK's producer, and a
    consumer compiles with what this manifest records, so any other value
    (CCACHE_SLOPPINESS without `locale` hashes LANG) makes every key
    differ. Without a launcher the compiles saw the job's environment.

stamp
    After a full local build (devkit_build.py --allow-full-build runs it):
    the workspace's ccache now holds that build's objects, so this records
    it as the expected cache of the SDK it was built against, as pack does
    but without an archive: .ci/devkit-deps.json from the build directory,
    and cache-manifest.json with `kind` "local", the SDK's GUI.Forms
    revision (devkit-sdk.json), the build's C++ compiler (CMakeCache.txt)
    and launcher environment, and the workspace's HEAD as `revision`. The
    build guard then counts later builds at that revision against it and
    does not stop them. Restoring a published cache replaces the stamp.

restore
    Extracts the newest devkit cache into the workspace: the newest
    `gf-<GUI.Forms sha>` pre-release of the repository carrying this
    platform's asset (or --tag's), checked against the digest GitHub lists.
    --revision SHA prefers `gf-<SHA>`, the cache filled on that GUI.Forms
    build (build.yml passes the resolved revision, so every row restores
    the cache of the SDK it compiles against when one is published), and
    takes the newest when there is none. The cache proof keeps the newest:
    its rows prove the previous lockstep's cache against R and R-1.
    No published cache yet is not an error: the first lockstep run fills it.
    A cache built by another compiler is not a cache for this build: before
    extracting, restore reads the archive's cache-manifest.json and skips a
    cache whose compiler_sha256 is not this build's C++ compiler (--compiler,
    default $CXX or clang++ on PATH; no check when CCACHE_COMPILERCHECK is
    not `content`, as the build guard), trying the next candidate (at most
    COMPILER_CANDIDATES downloads); with none left the build runs cold and
    fills a cache of its own compiler. The build guard stays fatal for a
    cache that was restored and mismatches.

expect
    Before a cache-proof build, after the SDK of the row is unpacked: the
    expected hits, computed and not guessed. An object whose recorded inputs
    (the restored .ci/devkit-deps.json) are byte identical in this workspace
    must hit; .ci/cache-proof-expected-<row>.json holds the count.

prove
    After the build, with `ccache --print-stats` in --stats: the row's hits
    (direct and preprocessed) against its expectation. Rows and their pass
    conditions (DEVKIT_DESIGN.md section 2):

        current, previous   at least 99% of the expected hits
        stable, floor       recorded; a warning below a 50% hit rate
        gui-forms-current   GUI.Forms built at R from its own published
                            cache: at least a 98% hit rate
        gui-forms-previous  the same from R-1's cache: recorded

    Each row is appended to .ci/cache-proof-<platform>.json (the job's
    artifact) and, under Actions, to the job summary. Exit 1 when a row
    fails.
"""
from __future__ import annotations
import argparse
from dataclasses import dataclass
import json
import math
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile
from typing import Any, Callable

import build_guard
import resolve_gui_forms as resolver

CACHE_ASSET: str = resolver.DEVKIT_CACHE_ASSET
DEVKIT_TAG_PREFIX: str = 'gf-'
DEVKIT_REPOSITORY: str = resolver.DEVKIT_REPOSITORY
INPUTS_RECORD: str = '.ci/inputs.json'
RESTORED_RECORD: str = '.ci/devkit-cache-restored.json'
EXPECTED_RECORD: str = '.ci/cache-proof-expected-{row}.json'
PROOF_RECORD: str = '.ci/cache-proof-{platform}.json'
CACHE_DIRECTORY: str = '.ccache'
# DevkitBuildGuard.cmake's record of the launcher's assignments (name=value; empty: unset).
COMPILE_ENVIRONMENT_ENTRY: str = 'GUI_FORMS_DEVKIT_COMPILE_ENVIRONMENT:INTERNAL='
# How many published caches restore downloads looking for one of this build's compiler.
COMPILER_CANDIDATES: int = 3


@dataclass(frozen=True)
class Rule:
    # 'expected': hits against the computed expectation; 'rate': hits against all compilations.
    basis: str
    # The least share that passes; 0 records only.
    required: float
    # Below this share the row warns (0: never).
    warn_below: float


RULES: dict[str, Rule] = {
    'current': Rule('expected', 0.99, 0.0),
    'previous': Rule('expected', 0.99, 0.0),
    'stable': Rule('rate', 0.0, 0.5),
    'floor': Rule('rate', 0.0, 0.5),
    'gui-forms-current': Rule('rate', 0.98, 0.0),
    'gui-forms-previous': Rule('rate', 0.0, 0.0),
}


def recorded_environment(environment: dict[str, str]) -> dict[str, str | None]:
    """The compile settings a consumer must match (None: unset), as cache-manifest.json records them."""
    values: dict[str, str | None] = {}
    name: str
    for name in build_guard.CCACHE_VARIABLES + build_guard.LOCALE_VARIABLES:
        values[name] = environment.get(name) or None
    return values


def compile_environment(build_dir: Path, environment: dict[str, str]) -> dict[str, str]:
    """The environment the build's compiles ran with: the launcher's assignments over `environment`."""
    values: dict[str, str] = dict(environment)
    cache: Path = build_dir / 'CMakeCache.txt'
    if not cache.is_file():
        return values
    line: str
    for line in cache.read_text(encoding='utf-8', errors='replace').splitlines():
        if not line.startswith(COMPILE_ENVIRONMENT_ENTRY):
            continue
        assignment: str
        for assignment in line[len(COMPILE_ENVIRONMENT_ENTRY):].split(';'):
            name: str
            value: str
            name, _, value = assignment.partition('=')
            if name:
                values[name] = value
    return values


def cache_manifest(workspace: Path, platform: str, revision: str, compiler: Path,
                   environment: dict[str, str]) -> dict[str, Any]:
    resolved: dict[str, Any] = build_guard.read_json(workspace / resolver.RESOLVED_RECORD)
    producer: Any = resolved.get('manifest', {}).get('platforms', {}).get(platform, {})
    manifest: dict[str, Any] = {
        # Schema 2: the environment is the launcher's (build_guard.expected_record corrects schema 1).
        'schema': 2, 'product': build_guard.DEVKIT_PRODUCT, 'platform': platform, 'revision': revision,
        'compiler_sha256': build_guard.file_digest(compiler.resolve()),
        'compiler_version': str(producer.get('compiler_version', '')) if isinstance(producer, dict) else '',
        'environment': recorded_environment(environment),
        'gui_forms': {key: resolved.get(key, '') for key in ('tag', 'revision', 'version')}}
    return manifest


def pack(workspace: Path, platform: str, build_dir: Path, revision: str, compiler: Path, deps_text: str,
         environment: dict[str, str]) -> Path:
    """Writes the dependency record, the manifest and the identity; returns the cache archive."""
    record: dict[str, Any] = build_guard.deps_record(workspace, build_dir, deps_text)
    deps: Path = workspace / build_guard.DEPS_RECORD
    deps.parent.mkdir(parents=True, exist_ok=True)
    deps.write_text(json.dumps(record, indent=1, sort_keys=True) + '\n', encoding='utf-8')
    manifest: dict[str, Any] = cache_manifest(workspace, platform, revision, compiler,
                                              compile_environment(build_dir, environment))
    (workspace / build_guard.CACHE_MANIFEST).write_text(json.dumps(manifest, indent=2, sort_keys=True) + '\n',
                                                         encoding='utf-8')
    (workspace / INPUTS_RECORD).write_text(json.dumps({'platform': platform, 'revision': revision}) + '\n',
                                           encoding='utf-8')
    archive: Path = workspace / CACHE_ASSET.format(platform=platform)
    payload: tarfile.TarFile
    with tarfile.open(archive, 'w:gz') as payload:
        name: str
        for name in (CACHE_DIRECTORY, build_guard.DEPS_RECORD, build_guard.CACHE_MANIFEST):
            if (workspace / name).exists():
                payload.add(workspace / name, arcname=name)
    print('Packed ' + str(len(record['objects'])) + ' recorded objects and ' + CACHE_DIRECTORY + ' into '
          + str(archive), flush=True)
    return archive


CXX_COMPILER_ENTRIES: tuple[str, ...] = ('CMAKE_CXX_COMPILER:FILEPATH=', 'CMAKE_CXX_COMPILER:STRING=',
                                         'CMAKE_CXX_COMPILER:PATH=')


def build_compiler(build_dir: Path) -> Path | None:
    """The C++ compiler the build directory was configured with (CMakeCache.txt), or None."""
    cache: Path = build_dir / 'CMakeCache.txt'
    if not cache.is_file():
        return None
    line: str
    for line in cache.read_text(encoding='utf-8', errors='replace').splitlines():
        entry: str
        for entry in CXX_COMPILER_ENTRIES:
            if line.startswith(entry) and line[len(entry):].strip():
                compiler: Path = Path(line[len(entry):].strip())
                if not compiler.is_file() and Path(str(compiler) + '.exe').is_file():
                    compiler = Path(str(compiler) + '.exe')
                return compiler
    return None


def workspace_revision(workspace: Path) -> str:
    """The workspace's HEAD commit, or "" outside a git checkout."""
    completed: subprocess.CompletedProcess[str] = subprocess.run(['git', '-C', str(workspace), 'rev-parse', 'HEAD'],
                                                                 capture_output=True, text=True, check=False)
    revision: str = completed.stdout.strip() if completed.returncode == 0 else ''
    return revision


def stamp(workspace: Path, platform: str, build_dir: Path, deps_text: str,
          environment: dict[str, str]) -> dict[str, Any]:
    """Records the workspace's cache, just filled by a full local build, as the expected cache of the SDK's
    revision: writes the dependency record and a local manifest; returns the manifest."""
    sdk: dict[str, Any] = build_guard.read_json(workspace / build_guard.SDK_DIRECTORY / build_guard.SDK_RECORD)
    revision: Any = sdk.get('revision')
    if not isinstance(revision, str) or not revision:
        raise resolver.ResolveError('no SDK at ' + (workspace / build_guard.SDK_DIRECTORY).as_posix() + ' to stamp the '
                                    'cache for (no ' + build_guard.SDK_RECORD + ')')
    compiler: Path | None = build_compiler(build_dir)
    if compiler is None or not compiler.is_file():
        raise resolver.ResolveError('no C++ compiler in ' + (build_dir / 'CMakeCache.txt').as_posix()
                                    + ': stamp after the build has been configured and built')
    record: dict[str, Any] = build_guard.deps_record(workspace, build_dir, deps_text)
    deps: Path = workspace / build_guard.DEPS_RECORD
    deps.parent.mkdir(parents=True, exist_ok=True)
    deps.write_text(json.dumps(record, indent=1, sort_keys=True) + '\n', encoding='utf-8')
    manifest: dict[str, Any] = cache_manifest(workspace, platform, workspace_revision(workspace), compiler,
                                              compile_environment(build_dir, environment))
    manifest['kind'] = build_guard.LOCAL_KIND
    manifest['gui_forms'] = dict(manifest['gui_forms'], revision=revision)
    (workspace / build_guard.CACHE_MANIFEST).write_text(json.dumps(manifest, indent=2, sort_keys=True) + '\n',
                                                         encoding='utf-8')
    print('Stamped the workspace cache as the expected cache of GUI.Forms ' + revision[:12] + ' ('
          + str(len(record['objects'])) + ' recorded objects); later builds at that revision count against it',
          flush=True)
    return manifest


def cache_candidates(releases: list[dict[str, Any]], platform: str, tag: str,
                     revision: str = '') -> list[tuple[str, dict[str, Any]]]:
    """(tag, asset) of every devkit pre-release carrying the platform's cache, in the order restore takes
    them: `gf-<revision>` first when it carries one, then newest first; only `tag` when named."""
    wanted: str = CACHE_ASSET.format(platform=platform)
    found: list[tuple[str, str, dict[str, Any]]] = []
    release: dict[str, Any]
    for release in releases:
        name: str = str(release.get('tag_name', ''))
        if tag and name != tag:
            continue
        if not tag and (not name.startswith(DEVKIT_TAG_PREFIX) or not release.get('prerelease')):
            continue
        asset: dict[str, Any]
        for asset in release.get('assets', []):
            if asset.get('name') == wanted:
                found.append((str(release.get('published_at', '')), name, asset))
    found.sort(key=lambda entry: entry[0], reverse=True)
    if revision and found:
        wanted_tag: str = DEVKIT_TAG_PREFIX + revision.lower()
        matching: list[tuple[str, str, dict[str, Any]]] = [entry for entry in found if entry[1] == wanted_tag]
        if matching:
            found = matching + [entry for entry in found if entry[1] != wanted_tag]
        else:
            print('No devkit cache of GUI.Forms ' + revision[:12] + ' for ' + platform + '; restoring the newest',
                  flush=True)
    return [(entry[1], entry[2]) for entry in found]


def newest_cache(releases: list[dict[str, Any]], platform: str, tag: str,
                 revision: str = '') -> tuple[str, dict[str, Any]] | None:
    """(tag, asset) of the newest devkit pre-release carrying the platform's cache, or of `tag` when named;
    with `revision`, of `gf-<revision>` when it carries one."""
    candidates: list[tuple[str, dict[str, Any]]] = cache_candidates(releases, platform, tag, revision)
    return candidates[0] if candidates else None


def archive_manifest(archive: Path) -> dict[str, Any]:
    """The cache-manifest.json inside a cache archive ({} when it has none or it does not parse)."""
    payload: tarfile.TarFile
    with tarfile.open(archive, 'r:*') as payload:
        member: tarfile.TarInfo
        for member in payload.getmembers():
            if member.name.removeprefix('./') != build_guard.CACHE_MANIFEST or not member.isfile():
                continue
            stream = payload.extractfile(member)
            if stream is None:
                return {}
            try:
                manifest: Any = json.loads(stream.read().decode('utf-8'))
            except (UnicodeDecodeError, json.JSONDecodeError):
                return {}
            return manifest if isinstance(manifest, dict) else {}
    return {}


def build_compiler_digest(compiler: Path | None, environment: dict[str, str]) -> str:
    """The SHA-256 restore compares caches against: the build's C++ compiler's, or '' for no check
    (no compiler found, or ccache not comparing compilers by content, as build_guard.check_compiler)."""
    check: str = environment.get('CCACHE_COMPILERCHECK', 'content') or 'content'
    if compiler is None or check != 'content':
        return ''
    if not compiler.is_file() and Path(str(compiler) + '.exe').is_file():
        compiler = Path(str(compiler) + '.exe')
    if not compiler.is_file():
        return ''
    return build_guard.file_digest(compiler.resolve())


def default_compiler(environment: dict[str, str]) -> Path | None:
    """The C++ compiler the build will configure with: $CXX, else clang++, found on PATH."""
    name: str = environment.get('CXX', '') or 'clang++'
    found: str | None = shutil.which(name)
    return Path(found) if found else None


def restore(workspace: Path, platform: str, repository: str, tag: str,
            releases: Callable[[str], list[dict[str, Any]]] = resolver.list_releases,
            downloader: Callable[[str, str, str, Path], Path] = resolver.download_asset,
            revision: str = '', compiler_digest: str = '') -> bool:
    """Extracts the devkit cache of `revision` or the newest; False when none is published. With
    `compiler_digest`, only a cache whose manifest records that compiler (build_compiler_digest)."""
    candidates: list[tuple[str, dict[str, Any]]] = cache_candidates(releases(repository), platform, tag, revision)
    if not candidates:
        print('No published devkit cache for ' + platform + (' in ' + tag if tag else '') + '; the build fills one',
              flush=True)
        return False
    release_tag: str = ''
    asset: dict[str, Any] = {}
    archive: Path | None = None
    digest: str = ''
    candidate: tuple[str, dict[str, Any]]
    for candidate in candidates[:COMPILER_CANDIDATES if compiler_digest else 1]:
        release_tag, asset = candidate
        downloaded: Path = downloader(repository, release_tag, str(asset['name']),
                                      workspace / resolver.DOWNLOAD_DIRECTORY)
        expected: str = resolver.asset_digest(asset)
        digest = resolver.file_digest(downloaded)
        if expected and digest != expected:
            raise resolver.ResolveError(str(asset['name']) + ' of ' + release_tag
                                        + ' does not match its listed SHA-256')
        recorded: str = str(archive_manifest(downloaded).get('compiler_sha256', ''))
        if compiler_digest and recorded and recorded != compiler_digest:
            print('Skipped ' + str(asset['name']) + ' of ' + release_tag + ': built by another compiler (sha256 '
                  + recorded[:12] + ', this build ' + compiler_digest[:12] + ')', flush=True)
            continue
        archive = downloaded
        break
    if archive is None:
        print('No published devkit cache for ' + platform + ' was built by this compiler (sha256 '
              + compiler_digest[:12] + '); the build runs cold and fills one', flush=True)
        return False
    resolver.extract_into(archive, workspace)
    marker: Path = workspace / RESTORED_RECORD
    marker.parent.mkdir(parents=True, exist_ok=True)
    marker.write_text(json.dumps({'tag': release_tag, 'asset': asset['name'], 'sha256': digest}) + '\n',
                      encoding='utf-8')
    print('Restored ' + str(asset['name']) + ' of ' + release_tag, flush=True)
    return True


def expect(workspace: Path, row: str) -> dict[str, Any]:
    record: dict[str, Any] = build_guard.read_json(workspace / build_guard.DEPS_RECORD)
    objects: list[str] = list(record.get('objects', {}))
    hits: int
    known: int
    misses: list[str]
    hits, known, misses = build_guard.projected_hits(workspace, record, objects)
    expectation: dict[str, Any] = {'row': row, 'expected': hits, 'recorded': known, 'will_miss': misses}
    path: Path = workspace / EXPECTED_RECORD.format(row=row)
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(expectation, indent=2) + '\n', encoding='utf-8')
    print('cache proof ' + row + ': ' + str(hits) + ' of ' + str(known) + ' recorded objects must hit', flush=True)
    return expectation


def stats_counters(text: str) -> dict[str, int]:
    """`ccache --print-stats` lines (name TAB value) as counters."""
    counters: dict[str, int] = {}
    line: str
    for line in text.splitlines():
        fields: list[str] = line.split('\t')
        if len(fields) == 2 and fields[1].strip().isdigit():
            counters[fields[0].strip()] = int(fields[1])
    return counters


def judge(row: str, counters: dict[str, int], expected: int) -> dict[str, Any]:
    """The row's verdict: 'pass', 'warn' or 'fail', with the numbers it rests on."""
    rule: Rule = RULES[row]
    hits: int = counters.get('direct_cache_hit', 0) + counters.get('preprocessed_cache_hit', 0)
    compilations: int = hits + counters.get('cache_miss', 0)
    rate: float = hits / compilations if compilations else 1.0
    verdict: str = 'pass'
    reason: str = ''
    if rule.basis == 'expected':
        needed: int = math.ceil(rule.required * expected)
        if hits < needed:
            verdict = 'fail'
            reason = (str(hits) + ' hits, ' + str(needed) + ' needed (' + str(round(rule.required * 100)) + '% of '
                      + str(expected) + ' expected)')
    elif rule.required and rate < rule.required:
        verdict = 'fail'
        reason = 'hit rate ' + format(rate, '.1%') + ' below ' + format(rule.required, '.0%')
    if verdict == 'pass' and rule.warn_below and rate < rule.warn_below:
        verdict = 'warn'
        reason = 'hit rate ' + format(rate, '.1%') + ' below ' + format(rule.warn_below, '.0%')
    misses: dict[str, int] = {name: value for name, value in counters.items()
                              if value and (name.startswith('cache_miss') or name in (
                                  'compiler_check_failed', 'could_not_use_precompiled_header',
                                  'could_not_use_modules', 'unsupported_compiler_option',
                                  'preprocessor_error', 'compile_failed'))}
    result: dict[str, Any] = {'row': row, 'verdict': verdict, 'reason': reason, 'hits': hits,
                              'compilations': compilations, 'expected': expected, 'hit_rate': round(rate, 4),
                              'misses': misses}
    return result


def prove(workspace: Path, platform: str, row: str, stats_text: str, gui_forms: str) -> dict[str, Any]:
    expectation: dict[str, Any] = build_guard.read_json(workspace / EXPECTED_RECORD.format(row=row))
    result: dict[str, Any] = judge(row, stats_counters(stats_text), int(expectation.get('expected', 0)))
    result['gui_forms'] = gui_forms
    result['will_miss'] = expectation.get('will_miss', [])
    path: Path = workspace / PROOF_RECORD.format(platform=platform)
    proof: dict[str, Any] = build_guard.read_json(path) or {'schema': 1, 'platform': platform, 'rows': []}
    proof['rows'] = [entry for entry in proof.get('rows', []) if entry.get('row') != row] + [result]
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(proof, indent=2) + '\n', encoding='utf-8')
    line: str = ('| ' + platform + ' | ' + row + ' | ' + gui_forms + ' | ' + str(result['hits']) + ' / '
                 + str(result['compilations']) + ' | ' + str(result['expected']) + ' | ' + result['verdict']
                 + (' (' + result['reason'] + ')' if result['reason'] else '') + ' |')
    print('cache proof: ' + line, flush=True)
    summary: str = os.environ.get('GITHUB_STEP_SUMMARY', '')
    if summary:
        with open(summary, 'a', encoding='utf-8') as stream:
            stream.write(line + '\n')
    return result


def main(argv: list[str] | None = None) -> int:
    parser: argparse.ArgumentParser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    commands: argparse._SubParsersAction[argparse.ArgumentParser] = parser.add_subparsers(dest='command',
                                                                                          required=True)
    packing: argparse.ArgumentParser = commands.add_parser('pack')
    packing.add_argument('--workspace', type=Path, required=True)
    packing.add_argument('--platform', choices=resolver.PLATFORMS, required=True)
    packing.add_argument('--build-dir', type=Path, required=True)
    packing.add_argument('--revision', required=True)
    packing.add_argument('--compiler', type=Path, required=True)
    stamping: argparse.ArgumentParser = commands.add_parser('stamp')
    stamping.add_argument('--workspace', type=Path, required=True)
    stamping.add_argument('--platform', choices=resolver.PLATFORMS, required=True)
    stamping.add_argument('--build-dir', type=Path, required=True)
    restoring: argparse.ArgumentParser = commands.add_parser('restore')
    restoring.add_argument('--workspace', type=Path, required=True)
    restoring.add_argument('--platform', choices=resolver.PLATFORMS, required=True)
    restoring.add_argument('--repository', default=os.environ.get('GITHUB_REPOSITORY', DEVKIT_REPOSITORY))
    which: argparse._MutuallyExclusiveGroup = restoring.add_mutually_exclusive_group()
    which.add_argument('--tag', default='')
    which.add_argument('--revision', default='')
    restoring.add_argument('--compiler', type=Path, default=None,
                           help="the build's C++ compiler (default $CXX or clang++ on PATH); a cache built by "
                                'another is skipped')
    expecting: argparse.ArgumentParser = commands.add_parser('expect')
    expecting.add_argument('--workspace', type=Path, required=True)
    expecting.add_argument('--row', choices=sorted(RULES), required=True)
    proving: argparse.ArgumentParser = commands.add_parser('prove')
    proving.add_argument('--workspace', type=Path, required=True)
    proving.add_argument('--platform', choices=resolver.PLATFORMS, required=True)
    proving.add_argument('--row', choices=sorted(RULES), required=True)
    proving.add_argument('--stats', type=Path, required=True)
    proving.add_argument('--gui-forms', default='')
    arguments: argparse.Namespace = parser.parse_args(argv)
    workspace: Path = arguments.workspace.resolve()
    try:
        if arguments.command == 'pack':
            completed: subprocess.CompletedProcess[str] = subprocess.run(
                ['ninja', '-C', str(arguments.build_dir), '-t', 'deps'], capture_output=True, text=True, check=False)
            if completed.returncode != 0:
                print('devkit_cache: ninja -t deps failed: ' + completed.stderr.strip(), file=sys.stderr)
                return 1
            compiler: Path = arguments.compiler
            # MSYS2's command -v names clang++ without its .exe.
            if not compiler.is_file() and Path(str(compiler) + '.exe').is_file():
                compiler = Path(str(compiler) + '.exe')
            pack(workspace, arguments.platform, arguments.build_dir, arguments.revision, compiler,
                 completed.stdout, dict(os.environ))
        elif arguments.command == 'stamp':
            deps_listing: subprocess.CompletedProcess[str] = subprocess.run(
                ['ninja', '-C', str(arguments.build_dir), '-t', 'deps'], capture_output=True, text=True, check=False)
            if deps_listing.returncode != 0:
                print('devkit_cache: ninja -t deps failed: ' + deps_listing.stderr.strip(), file=sys.stderr)
                return 1
            stamp(workspace, arguments.platform, arguments.build_dir.resolve(), deps_listing.stdout, dict(os.environ))
        elif arguments.command == 'restore':
            environment: dict[str, str] = dict(os.environ)
            compiler_path: Path | None = arguments.compiler or default_compiler(environment)
            restore(workspace, arguments.platform, arguments.repository, arguments.tag, revision=arguments.revision,
                    compiler_digest=build_compiler_digest(compiler_path, environment))
        elif arguments.command == 'expect':
            expect(workspace, arguments.row)
        else:
            result: dict[str, Any] = prove(workspace, arguments.platform, arguments.row,
                                           arguments.stats.read_text(encoding='utf-8'), arguments.gui_forms)
            return 1 if result['verdict'] == 'fail' else 0
    except resolver.ResolveError as error:
        print('devkit_cache: ' + str(error), file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
