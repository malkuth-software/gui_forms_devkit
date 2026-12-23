"""Tests resolve_gui_forms.py: the pin, the candidate rules, the fixed SDK path."""

import functools
import hashlib
import io
import json
from pathlib import Path
import tarfile
import tempfile
from typing import Any
import unittest
import unittest.mock
import zipfile

import resolve_gui_forms as resolver

LLVM: str = resolver.harness_llvm()
PLATFORMS: tuple[str, ...] = ('linux-x64', 'macos-arm64')


def sha(number: int) -> str:
    return format(number, 'x').ljust(40, 'a')


def pin(minimum: tuple[int, int, int] = (1, 0, 3), minimum_revision: str = '') -> resolver.Pin:
    return resolver.Pin('owner/gui_forms', 1, minimum, 'main', PLATFORMS, minimum_revision)


class History:
    """A linear GUI.Forms history: each commit descends from those before it in the list."""

    def __init__(self, order: list[str]) -> None:
        self.order: list[str] = order
        self.compared: list[str] = []

    def descends_from(self, repository: str, ancestor: str, revision: str) -> bool:
        self.compared.append(revision)
        return self.order.index(revision) >= self.order.index(ancestor)


def asset(name: str) -> dict[str, Any]:
    return {'name': name, 'digest': 'sha256:' + hashlib.sha256(name.encode()).hexdigest()}


def release(tag: str, published: str, prerelease: bool = True, platforms: tuple[str, ...] = PLATFORMS,
            manifest: bool = True) -> dict[str, Any]:
    names: list[str] = [resolver.MANIFEST_ASSET] if manifest else []
    for platform in platforms:
        names += [resolver.SDK_ASSET.format(platform=platform), resolver.CACHE_ASSET.format(platform=platform)]
    return {'tag_name': tag, 'prerelease': prerelease, 'published_at': published, 'target_commitish': sha(99),
            'assets': [asset(name) for name in names]}


def sdk_manifest(version: str, compiler: str = LLVM, platforms: tuple[str, ...] = PLATFORMS) -> dict[str, Any]:
    return {'schema': 1, 'version': version,
            'platforms': {platform: {'compiler_version': compiler, 'compiler_sha256': 'c' * 64,
                                     'environment': {'CCACHE_COMPILERCHECK': 'content'}} for platform in platforms}}


def devkit_release(revision: str, platforms: tuple[str, ...] = PLATFORMS, prerelease: bool = True) -> dict[str, Any]:
    return {'tag_name': 'gf-' + revision, 'prerelease': prerelease, 'published_at': '2026-11-21T00:00:00Z',
            'assets': [asset(resolver.DEVKIT_CACHE_ASSET.format(platform=platform)) for platform in platforms]}


class Fixture:
    def __init__(self, releases: list[dict[str, Any]], manifests: dict[str, dict[str, Any]]) -> None:
        self.releases: list[dict[str, Any]] = releases
        self.manifests: dict[str, dict[str, Any]] = manifests
        self.read: list[str] = []

    def list(self, repository: str) -> list[dict[str, Any]]:
        return self.releases

    def manifest(self, repository: str, tag: str, name: str, directory: Path) -> dict[str, Any]:
        self.read.append(tag)
        return self.manifests[tag]


class PinTests(unittest.TestCase):
    def write(self, text: str) -> Path:
        directory: Path = Path(tempfile.mkdtemp())
        self.addCleanup(lambda: __import__('shutil').rmtree(directory, True))
        path: Path = directory / 'devkit.toml'
        path.write_text(text, encoding='utf-8')
        return path

    def test_the_repository_file_loads(self) -> None:
        loaded: resolver.Pin = resolver.load_pin(resolver.DEVKIT_FILE)
        self.assertEqual(loaded.major, 1)
        self.assertEqual(loaded.minimum[0], 1)
        # The menu cues, the HelpBook port and FormMockup need 1.0.5 (coordinator, 2026-11-25).
        self.assertGreaterEqual(loaded.minimum, (1, 0, 5))

    def test_a_floor_outside_the_major_is_refused(self) -> None:
        path: Path = self.write('[gui_forms]\nrepository = "a/b"\nmajor = 1\nminimum = "2.0.0"\n')
        with self.assertRaises(resolver.ResolveError):
            resolver.load_pin(path)

    def test_the_repository_file_names_the_revision_floor(self) -> None:
        # The theme extension Pocket Reference's plant-equipment exhibit uses first reached
        # GUI.Forms main at fcb2638a4 (devkit.toml), after the layer-order header paths (b44331f45).
        loaded: resolver.Pin = resolver.load_pin(resolver.DEVKIT_FILE)
        self.assertEqual(loaded.minimum_revision, 'fcb2638a4327bd3dd2c035e65fd34a42a8f459d1')

    def test_a_revision_floor_is_optional_and_must_be_a_full_commit(self) -> None:
        base: str = '[gui_forms]\nrepository = "a/b"\nmajor = 1\nminimum = "1.0.0"\n'
        self.assertEqual(resolver.load_pin(self.write(base)).minimum_revision, '')
        self.assertEqual(resolver.load_pin(self.write(base + 'minimum_revision = "' + sha(5) + '"\n')).minimum_revision,
                         sha(5))
        with self.assertRaisesRegex(resolver.ResolveError, 'full commit'):
            resolver.load_pin(self.write(base + 'minimum_revision = "3b865142c"\n'))

    def test_an_unknown_channel_is_refused(self) -> None:
        path: Path = self.write('[gui_forms]\nrepository = "a/b"\nmajor = 1\nminimum = "1.0.0"\nchannel = "x"\n')
        with self.assertRaises(resolver.ResolveError):
            resolver.load_pin(path)


class ResolveTests(unittest.TestCase):
    def setUp(self) -> None:
        self.workspace: Path = Path(tempfile.mkdtemp())
        self.addCleanup(lambda: __import__('shutil').rmtree(self.workspace, True))

    def run_resolve(self, fixture: Fixture, **options: Any) -> dict[str, Any]:
        record: dict[str, Any] = resolver.resolve(options.pop('the_pin', pin()), self.workspace,
                                                  options.pop('channel', 'main'), releases=fixture.list,
                                                  manifest_reader=fixture.manifest, **options)
        return record

    def test_the_newest_green_build_in_range_wins(self) -> None:
        fixture: Fixture = Fixture(
            [release('build-' + sha(1), '2026-11-20T00:00:00Z'), release('build-' + sha(2), '2026-11-22T00:00:00Z')],
            {'build-' + sha(1): sdk_manifest('1.0.3'), 'build-' + sha(2): sdk_manifest('1.0.4')})
        record: dict[str, Any] = self.run_resolve(fixture)
        self.assertEqual(record['revision'], sha(2))
        self.assertEqual(record['version'], '1.0.4')
        self.assertEqual(record['assets']['macos-arm64']['sdk']['name'], 'gui-forms-sdk-macos-arm64.tar.gz')
        self.assertEqual(len(record['assets']['linux-x64']['cache']['sha256']), 64)

    def test_a_build_missing_a_platform_is_not_green(self) -> None:
        fixture: Fixture = Fixture(
            [release('build-' + sha(1), '2026-11-20T00:00:00Z'),
             release('build-' + sha(2), '2026-11-22T00:00:00Z', platforms=('linux-x64',))],
            {'build-' + sha(1): sdk_manifest('1.0.3')})
        self.assertEqual(self.run_resolve(fixture)['revision'], sha(1))
        self.assertNotIn('build-' + sha(2), fixture.read)

    def test_optional_platforms_are_recorded_when_published_and_named_when_not(self) -> None:
        # The class: a platform devkit.toml does not require (windows-arm64) is fetched whenever the resolved
        # build publishes it, never required of a build, and named when absent, so a row that needs it says why.
        optional: str = 'windows-arm64'
        with_it: dict[str, Any] = release('build-' + sha(2), '2026-11-22T00:00:00Z', platforms=PLATFORMS + (optional,))
        fixture: Fixture = Fixture([release('build-' + sha(1), '2026-11-20T00:00:00Z'), with_it],
                                   {'build-' + sha(1): sdk_manifest('1.0.3'), 'build-' + sha(2): sdk_manifest('1.0.4')})
        record: dict[str, Any] = self.run_resolve(fixture)
        self.assertEqual(record['revision'], sha(2))
        self.assertEqual(record['assets'][optional]['sdk']['name'], 'gui-forms-sdk-windows-arm64.tar.gz')
        self.assertEqual(record['assets'][optional]['cache']['name'], 'gui-forms-cache-windows-arm64.tar.gz')
        self.assertNotIn(optional, record['optional_absent'])
        without: Fixture = Fixture([release('build-' + sha(1), '2026-11-20T00:00:00Z')],
                                   {'build-' + sha(1): sdk_manifest('1.0.3')})
        record = self.run_resolve(without)
        self.assertEqual(record['revision'], sha(1))
        self.assertNotIn(optional, record['assets'])
        self.assertIn(optional, record['optional_absent'])
        resolver.write_resolved(self.workspace, record)
        with self.assertRaisesRegex(resolver.ResolveError,
                                    'has no SDK for windows-arm64 \\(an optional platform this build does not publish\\)'):
            resolver.fetch(self.workspace, optional)

    def test_a_build_without_the_sdk_manifest_is_skipped(self) -> None:
        fixture: Fixture = Fixture([release('build-' + sha(2), '2026-11-22T00:00:00Z', manifest=False)], {})
        with self.assertRaises(resolver.ResolveError):
            self.run_resolve(fixture)

    def test_below_the_floor_or_another_major_is_refused(self) -> None:
        fixture: Fixture = Fixture(
            [release('build-' + sha(1), '2026-11-20T00:00:00Z'), release('build-' + sha(2), '2026-11-22T00:00:00Z')],
            {'build-' + sha(1): sdk_manifest('1.0.2'), 'build-' + sha(2): sdk_manifest('2.0.0')})
        with self.assertRaises(resolver.ResolveError) as raised:
            self.run_resolve(fixture)
        self.assertIn('below the floor', str(raised.exception))
        self.assertIn('outside major', str(raised.exception))

    def test_another_compiler_is_refused(self) -> None:
        fixture: Fixture = Fixture([release('build-' + sha(1), '2026-11-20T00:00:00Z')],
                                   {'build-' + sha(1): sdk_manifest('1.0.3', compiler='21.1.0')})
        with self.assertRaises(resolver.ResolveError) as raised:
            self.run_resolve(fixture)
        self.assertIn('LLVM 21.1.0', str(raised.exception))

    def test_revision_takes_one_build_exactly(self) -> None:
        fixture: Fixture = Fixture(
            [release('build-' + sha(1), '2026-11-20T00:00:00Z'), release('build-' + sha(2), '2026-11-22T00:00:00Z')],
            {'build-' + sha(1): sdk_manifest('1.0.3'), 'build-' + sha(2): sdk_manifest('1.0.4')})
        self.assertEqual(self.run_resolve(fixture, revision=sha(1)[:12])['revision'], sha(1))

    def test_before_takes_the_previous_green_build(self) -> None:
        fixture: Fixture = Fixture(
            [release('build-' + sha(1), '2026-11-20T00:00:00Z'), release('build-' + sha(2), '2026-11-21T00:00:00Z'),
             release('build-' + sha(3), '2026-11-22T00:00:00Z')],
            {'build-' + sha(1): sdk_manifest('1.0.3'), 'build-' + sha(2): sdk_manifest('1.0.3'),
             'build-' + sha(3): sdk_manifest('1.0.4')})
        self.assertEqual(self.run_resolve(fixture, before=sha(3))['revision'], sha(2))
        with self.assertRaises(resolver.ResolveError):
            self.run_resolve(fixture, before=sha(1))
        with self.assertRaises(resolver.ResolveError):
            self.run_resolve(fixture, before='f' * 40)

    def test_cached_prefers_the_build_the_devkit_published_its_cache_for(self) -> None:
        # The lockstep published gf-<sha(1)>; GUI.Forms has since gone green at sha(2) with no devkit cache yet.
        fixture: Fixture = Fixture(
            [release('build-' + sha(1), '2026-11-20T00:00:00Z'), release('build-' + sha(2), '2026-11-22T00:00:00Z')],
            {'build-' + sha(1): sdk_manifest('1.0.3'), 'build-' + sha(2): sdk_manifest('1.0.4')})
        cached: frozenset[str] = resolver.cached_revisions([devkit_release(sha(1))], PLATFORMS)
        self.assertEqual(self.run_resolve(fixture, cached=cached)['revision'], sha(1))
        self.assertEqual(self.run_resolve(fixture)['revision'], sha(2))

    def test_cached_falls_back_to_the_newest_green_build(self) -> None:
        fixture: Fixture = Fixture(
            [release('build-' + sha(1), '2026-11-20T00:00:00Z'), release('build-' + sha(2), '2026-11-22T00:00:00Z')],
            {'build-' + sha(1): sdk_manifest('1.0.3', compiler='21.1.0'), 'build-' + sha(2): sdk_manifest('1.0.4')})
        # No devkit cache at all (the first lockstep run), or only one for a pruned build.
        self.assertEqual(self.run_resolve(fixture, cached=frozenset())['revision'], sha(2))
        self.assertEqual(self.run_resolve(fixture, cached=frozenset({sha(7)}))['revision'], sha(2))
        # The cached build is refused (another compiler): the newest green build is next.
        self.assertEqual(self.run_resolve(fixture, cached=frozenset({sha(1)}))['revision'], sha(2))

    def test_a_devkit_cache_counts_only_with_every_platform(self) -> None:
        releases: list[dict[str, Any]] = [devkit_release(sha(1)), devkit_release(sha(2), ('linux-x64',)),
                                          devkit_release(sha(3), prerelease=False),
                                          dict(devkit_release(sha(4)), tag_name='build-' + sha(4))]
        self.assertEqual(resolver.cached_revisions(releases, PLATFORMS), frozenset({sha(1)}))

    def test_floor_takes_the_floor_version(self) -> None:
        fixture: Fixture = Fixture(
            [release('build-' + sha(1), '2026-11-20T00:00:00Z'), release('build-' + sha(2), '2026-11-22T00:00:00Z')],
            {'build-' + sha(1): sdk_manifest('1.0.3'), 'build-' + sha(2): sdk_manifest('1.0.4')})
        self.assertEqual(self.run_resolve(fixture, floor=True)['version'], '1.0.3')

    def test_stable_takes_the_highest_release_of_the_major(self) -> None:
        fixture: Fixture = Fixture(
            [release('v1.0.3', '2026-11-20T00:00:00Z', prerelease=False),
             release('v1.0.10', '2026-11-19T00:00:00Z', prerelease=False),
             release('v2.0.0', '2026-11-23T00:00:00Z', prerelease=False),
             release('build-' + sha(2), '2026-11-22T00:00:00Z')],
            {'v1.0.3': sdk_manifest('1.0.3'), 'v1.0.10': sdk_manifest('1.0.10')})
        self.assertEqual(self.run_resolve(fixture, channel='stable')['tag'], 'v1.0.10')

    def floored(self) -> tuple[Fixture, History]:
        # Three green 1.0.6 builds; the devkit uses API that appeared at sha(2) without a version bump.
        fixture: Fixture = Fixture(
            [release('build-' + sha(1), '2026-11-20T00:00:00Z'), release('build-' + sha(2), '2026-11-21T00:00:00Z'),
             release('build-' + sha(3), '2026-11-22T00:00:00Z')],
            {'build-' + sha(number): sdk_manifest('1.0.6') for number in (1, 2, 3)})
        return fixture, History([sha(1), sha(2), sha(3)])

    def test_before_never_goes_below_the_revision_floor(self) -> None:
        fixture: Fixture
        history: History
        fixture, history = self.floored()
        floored: resolver.Pin = pin((1, 0, 6), sha(2))
        # R-1 of sha(3) is sha(2), the floor itself.
        self.assertEqual(self.run_resolve(fixture, the_pin=floored, before=sha(3),
                                          ancestry=history.descends_from)['revision'], sha(2))
        # Before sha(2) only sha(1) is green, and it predates the floor: nothing qualifies.
        with self.assertRaises(resolver.NothingQualifies) as raised:
            self.run_resolve(fixture, the_pin=floored, before=sha(2), ancestry=history.descends_from)
        self.assertIn('predates the revision floor ' + sha(2)[:12], str(raised.exception))
        # The cache proof's GUI.Forms rows drop the revision floor and still take sha(1).
        self.assertEqual(self.run_resolve(fixture, the_pin=floored, before=sha(2), revision_floor=False,
                                          ancestry=history.descends_from)['revision'], sha(1))

    def test_every_selection_honours_the_revision_floor(self) -> None:
        fixture: Fixture
        history: History
        fixture, history = self.floored()
        floored: resolver.Pin = pin((1, 0, 6), sha(3))
        self.assertEqual(self.run_resolve(fixture, the_pin=floored, ancestry=history.descends_from)['revision'],
                         sha(3))
        self.assertEqual(self.run_resolve(fixture, the_pin=floored, floor=True,
                                          ancestry=history.descends_from)['revision'], sha(3))
        # A cached build below the floor is passed over for the newest one at or above it.
        self.assertEqual(self.run_resolve(fixture, the_pin=floored, cached=frozenset({sha(1)}),
                                          ancestry=history.descends_from)['revision'], sha(3))
        with self.assertRaises(resolver.NothingQualifies):
            self.run_resolve(fixture, the_pin=floored, revision=sha(2), ancestry=history.descends_from)
        record: dict[str, Any] = self.run_resolve(fixture, the_pin=floored, ancestry=history.descends_from)
        self.assertEqual(record['minimum_revision'], sha(3))

    def test_ancestry_is_asked_only_of_a_build_that_passed_its_manifest(self) -> None:
        fixture: Fixture
        history: History
        fixture, history = self.floored()
        fixture.manifests['build-' + sha(3)] = sdk_manifest('1.0.6', compiler='21.1.0')
        record: dict[str, Any] = self.run_resolve(fixture, the_pin=pin((1, 0, 6), sha(1)),
                                                  ancestry=history.descends_from)
        self.assertEqual(record['revision'], sha(2))
        self.assertEqual(history.compared, [sha(2)])

    def test_without_a_revision_floor_ancestry_is_not_asked(self) -> None:
        fixture: Fixture
        history: History
        fixture, history = self.floored()
        self.assertEqual(self.run_resolve(fixture, the_pin=pin((1, 0, 6)), before=sha(2),
                                          ancestry=history.descends_from)['revision'], sha(1))
        self.assertEqual(history.compared, [])

    def test_nothing_qualifying_exits_3_and_other_refusals_exit_1(self) -> None:
        devkit: Path = self.workspace / 'devkit.toml'
        devkit.write_text('[gui_forms]\nrepository = "owner/gui_forms"\nmajor = 1\nminimum = "1.0.6"\n'
                          'platforms = ["linux-x64", "macos-arm64"]\n', encoding='utf-8')
        fixture: Fixture
        history: History
        fixture, history = self.floored()
        patched: Any = unittest.mock.patch.object(resolver, 'resolve', functools.partial(
            resolver.resolve, releases=fixture.list, manifest_reader=fixture.manifest))
        patched.start()
        self.addCleanup(patched.stop)
        arguments: list[str] = ['resolve', '--devkit', str(devkit), '--workspace', str(self.workspace), '--dry-run']
        self.assertEqual(resolver.main(arguments + ['--before', sha(1)]), resolver.NOTHING_QUALIFIES_EXIT)
        self.assertEqual(resolver.main(arguments + ['--before', 'f' * 40]), 1)
        self.assertEqual(resolver.main(arguments + ['--before', sha(2)]), 0)

    def test_the_record_is_written_under_ci(self) -> None:
        fixture: Fixture = Fixture([release('build-' + sha(1), '2026-11-20T00:00:00Z')],
                                   {'build-' + sha(1): sdk_manifest('1.0.3')})
        path: Path = resolver.write_resolved(self.workspace, self.run_resolve(fixture))
        self.assertEqual(path, self.workspace / '.ci' / 'gui_forms-resolved.json')
        self.assertEqual(resolver.read_resolved(self.workspace)['version'], '1.0.3')


def sdk_archive(directory: Path, name: str, top: str, marker: str) -> Path:
    path: Path = directory / name
    with tarfile.open(path, 'w:gz') as archive:
        data: bytes = marker.encode()
        info: tarfile.TarInfo = tarfile.TarInfo(top + '/lib/cmake/GUIForms/GUIFormsConfig.cmake')
        info.size = len(data)
        archive.addfile(info, io.BytesIO(data))
    return path


class FetchTests(unittest.TestCase):
    def setUp(self) -> None:
        self.workspace: Path = Path(tempfile.mkdtemp())
        self.addCleanup(lambda: __import__('shutil').rmtree(self.workspace, True))
        self.archives: Path = self.workspace / 'archives'
        self.archives.mkdir()

    def record(self, revision: str, archive: Path) -> None:
        digest: str = hashlib.sha256(archive.read_bytes()).hexdigest()
        resolver.write_resolved(self.workspace, {
            'repository': 'owner/gui_forms', 'tag': 'build-' + revision, 'revision': revision, 'version': '1.0.4',
            'manifest': sdk_manifest('1.0.4'),
            'assets': {'macos-arm64': {'sdk': {'name': archive.name, 'sha256': digest},
                                       'cache': {'name': 'c', 'sha256': ''}}}})

    def downloader(self, archive: Path) -> Any:
        def download(repository: str, tag: str, name: str, directory: Path) -> Path:
            return archive
        return download

    def test_every_revision_unpacks_at_the_same_path(self) -> None:
        first: Path = sdk_archive(self.archives, 'first.tar.gz', 'gui-forms-sdk-1.0.4', 'one')
        self.record(sha(1), first)
        path: Path = resolver.fetch(self.workspace, 'macos-arm64', downloader=self.downloader(first))
        self.assertEqual(path, self.workspace / '.sdk' / 'gui-forms-sdk')
        config: Path = path / 'lib/cmake/GUIForms/GUIFormsConfig.cmake'
        self.assertEqual(config.read_text(), 'one')
        second: Path = sdk_archive(self.archives, 'second.tar.gz', 'gui-forms-sdk-1.0.5', 'two')
        self.record(sha(2), second)
        self.assertEqual(resolver.fetch(self.workspace, 'macos-arm64', downloader=self.downloader(second)), path)
        self.assertEqual(config.read_text(), 'two')
        written: dict[str, Any] = json.loads((path / resolver.SDK_RECORD).read_text())
        self.assertEqual(written['revision'], sha(2))
        self.assertEqual(written['producer']['compiler_sha256'], 'c' * 64)

    def test_a_wrong_digest_leaves_the_previous_sdk(self) -> None:
        first: Path = sdk_archive(self.archives, 'first.tar.gz', 'top', 'one')
        self.record(sha(1), first)
        resolver.fetch(self.workspace, 'macos-arm64', downloader=self.downloader(first))
        second: Path = sdk_archive(self.archives, 'second.tar.gz', 'top', 'two')
        self.record(sha(2), second)
        other: Path = sdk_archive(self.archives, 'other.tar.gz', 'top', 'tampered')
        with self.assertRaises(resolver.ResolveError):
            resolver.fetch(self.workspace, 'macos-arm64', downloader=self.downloader(other))
        config: Path = self.workspace / '.sdk/gui-forms-sdk/lib/cmake/GUIForms/GUIFormsConfig.cmake'
        self.assertEqual(config.read_text(), 'one')

    def test_the_runtime_asset_is_restored_into_the_workspace(self) -> None:
        sdk: Path = sdk_archive(self.archives, 'sdk.tar.gz', 'top', 'one')
        runtime: Path = self.archives / 'gui-forms-runtime-macos-arm64.tar.gz'
        with tarfile.open(runtime, 'w:gz') as archive:
            data: bytes = b'{}'
            info: tarfile.TarInfo = tarfile.TarInfo('.build/toolchain/llvm-23.1.7-macos14/runtime-manifest.json')
            info.size = len(data)
            archive.addfile(info, io.BytesIO(data))
        self.record(sha(1), sdk)
        record: dict[str, Any] = resolver.read_resolved(self.workspace)
        record['assets']['macos-arm64']['runtime'] = {'name': runtime.name,
                                                      'sha256': hashlib.sha256(runtime.read_bytes()).hexdigest()}
        resolver.write_resolved(self.workspace, record)

        def download(repository: str, tag: str, name: str, directory: Path) -> Path:
            return runtime if name == runtime.name else sdk
        resolver.fetch(self.workspace, 'macos-arm64', downloader=download)
        self.assertTrue((self.workspace / '.build/toolchain/llvm-23.1.7-macos14/runtime-manifest.json').is_file())
        self.assertTrue((self.workspace / resolver.RUNTIME_RECORD).is_file())

    def test_a_runtime_asset_is_recorded_when_published(self) -> None:
        listed: dict[str, Any] = release('build-' + sha(1), '2026-11-20T00:00:00Z')
        listed['assets'].append(asset('gui-forms-runtime-linux-x64.tar.gz'))
        candidate: resolver.Candidate = resolver.candidates([listed], pin(), 'main')[0]
        record: dict[str, Any] = resolver.resolved_record(pin(), 'main', candidate, sdk_manifest('1.0.3'))
        self.assertEqual(record['assets']['linux-x64']['runtime']['name'], 'gui-forms-runtime-linux-x64.tar.gz')
        self.assertNotIn('runtime', record['assets']['macos-arm64'])

    def test_an_escaping_member_is_refused(self) -> None:
        path: Path = self.archives / 'bad.tar.gz'
        with tarfile.open(path, 'w:gz') as archive:
            info: tarfile.TarInfo = tarfile.TarInfo('../outside')
            archive.addfile(info, io.BytesIO(b''))
        with self.assertRaises(resolver.ResolveError):
            resolver.unpack_sdk(path, self.workspace / 'sdk')



HEAD: str = sha(7)


class RefTests(unittest.TestCase):
    def setUp(self) -> None:
        self.asked: list[str] = []

    def api(self, path: str) -> Any:
        self.asked.append(path)
        if '/pulls/' in path:
            return {'head': {'sha': HEAD}}
        return {'sha': sha(8)}

    def test_a_pull_request_names_its_head(self) -> None:
        self.assertEqual(resolver.resolve_ref('owner/gui_forms', '#504', self.api), HEAD)
        self.assertEqual(resolver.resolve_ref('owner/gui_forms', '501', self.api), HEAD)
        self.assertEqual(self.asked, ['repos/owner/gui_forms/pulls/504', 'repos/owner/gui_forms/pulls/501'])

    def test_a_full_commit_is_taken_as_it_is(self) -> None:
        self.assertEqual(resolver.resolve_ref('owner/gui_forms', HEAD.upper(), self.api), HEAD)
        self.assertEqual(self.asked, [])

    def test_a_branch_is_asked_for_its_commit(self) -> None:
        self.assertEqual(resolver.resolve_ref('owner/gui_forms', 'checkpoint/2026-11-30-x', self.api), sha(8))
        self.assertEqual(self.asked, ['repos/owner/gui_forms/commits/checkpoint/2026-11-30-x'])

    def test_other_text_is_refused_before_any_request(self) -> None:
        text: str
        for text in ('main..x', 'a b', '/etc', '$(true)', ''):
            with self.assertRaises(resolver.ResolveError):
                resolver.resolve_ref('owner/gui_forms', text, self.api)
        self.assertEqual(self.asked, [])

    def test_an_answer_without_a_commit_is_refused(self) -> None:
        with self.assertRaises(resolver.ResolveError):
            resolver.resolve_ref('owner/gui_forms', '12', lambda path: {'head': {}})


def test_cache_artifact(platform: str, artifact_id: int, expired: bool = False) -> dict[str, Any]:
    name: str = resolver.TEST_CACHE_ARTIFACT.format(platform=platform)
    return {'id': artifact_id, 'name': name, 'expired': expired,
            'digest': 'sha256:' + hashlib.sha256(name.encode()).hexdigest()}


class RunResolveTests(unittest.TestCase):
    def setUp(self) -> None:
        self.runs: list[dict[str, Any]] = [
            {'id': 30, 'head_sha': HEAD}, {'id': 20, 'head_sha': HEAD}, {'id': 10, 'head_sha': HEAD},
            {'id': 40, 'head_sha': sha(9)}]
        self.artifacts: dict[str, list[dict[str, Any]]] = {
            '30': [test_cache_artifact('linux-x64', 3)],
            '20': [test_cache_artifact('macos-arm64', 2, expired=True), test_cache_artifact('linux-x64', 22)],
            '10': [test_cache_artifact('macos-arm64', 1)],
            '40': [test_cache_artifact('macos-arm64', 4)]}
        self.listed: list[str] = []

    def list_runs(self, repository: str, revision: str) -> list[dict[str, Any]]:
        return self.runs

    def list_artifacts(self, repository: str, run: str) -> list[dict[str, Any]]:
        self.listed.append(run)
        return self.artifacts[run]

    def test_each_platform_takes_the_newest_run_of_the_head_holding_its_test_cache(self) -> None:
        record: dict[str, Any] = resolver.resolve_run(pin(), HEAD, self.list_runs, self.list_artifacts)
        self.assertEqual(record['source'], resolver.RUNS_SOURCE)
        self.assertEqual(record['revision'], HEAD)
        self.assertEqual(record['assets']['linux-x64']['sdk']['run'], '30')
        self.assertEqual(record['assets']['linux-x64']['sdk']['artifact'], '3')
        self.assertEqual(record['assets']['macos-arm64']['sdk']['run'], '10')
        self.assertEqual(record['assets']['macos-arm64']['sdk']['sha256'],
                         hashlib.sha256(b'gui-forms-test-cache-macos-arm64').hexdigest())
        self.assertEqual(self.listed, ['30', '20', '10'])

    def test_listing_stops_once_every_platform_is_found(self) -> None:
        self.artifacts['30'].append(test_cache_artifact('macos-arm64', 5))
        resolver.resolve_run(pin(), HEAD, self.list_runs, self.list_artifacts)
        self.assertEqual(self.listed, ['30'])

    def test_a_platform_no_run_holds_is_left_out(self) -> None:
        self.artifacts['10'] = []
        record: dict[str, Any] = resolver.resolve_run(pin(), HEAD, self.list_runs, self.list_artifacts)
        self.assertEqual(list(record['assets']), ['linux-x64'])
        workspace: Path = Path(tempfile.mkdtemp())
        self.addCleanup(lambda: __import__('shutil').rmtree(workspace, True))
        resolver.write_resolved(workspace, record)
        with self.assertRaisesRegex(resolver.ResolveError, 'has no SDK for macos-arm64'):
            resolver.fetch(workspace, 'macos-arm64')

    def test_an_optional_platform_is_taken_from_the_runs_listed_for_the_required_ones(self) -> None:
        self.artifacts['10'].append(test_cache_artifact('windows-arm64', 7))
        record: dict[str, Any] = resolver.resolve_run(pin(), HEAD, self.list_runs, self.list_artifacts)
        self.assertEqual(record['assets']['windows-arm64']['sdk']['run'], '10')
        self.assertNotIn('windows-arm64', record['optional_absent'])
        self.assertEqual(self.listed, ['30', '20', '10'])

    def test_no_test_cache_at_all_qualifies_nothing(self) -> None:
        self.runs = [run for run in self.runs if run['id'] == 40]
        with self.assertRaises(resolver.NothingQualifies):
            resolver.resolve_run(pin(), HEAD, self.list_runs, self.list_artifacts)

    def test_or_run_falls_back_only_when_the_commit_has_no_green_build(self) -> None:
        workspace: Path = Path(tempfile.mkdtemp())
        self.addCleanup(lambda: __import__('shutil').rmtree(workspace, True))
        devkit: Path = workspace / 'devkit.toml'
        devkit.write_text('[gui_forms]\nrepository = "owner/gui_forms"\nmajor = 1\nminimum = "1.0.3"\n'
                          'channel = "main"\nplatforms = ["linux-x64", "macos-arm64"]\n', encoding='utf-8')
        fallback: dict[str, Any] = resolver.resolve_run(pin(), HEAD, self.list_runs, self.list_artifacts)
        arguments: list[str] = ['resolve', '--devkit', str(devkit), '--workspace', str(workspace), '--revision', HEAD]
        with unittest.mock.patch.object(resolver, 'gh_json', return_value=[]), \
                unittest.mock.patch.object(resolver, 'resolve_run', return_value=fallback) as run:
            self.assertEqual(resolver.main(arguments), resolver.NOTHING_QUALIFIES_EXIT)
            run.assert_not_called()
            self.assertEqual(resolver.main(arguments + ['--or-run']), 0)
            run.assert_called_once()
        self.assertEqual(resolver.read_resolved(workspace)['source'], resolver.RUNS_SOURCE)
        self.assertEqual(resolver.main(['resolve', '--devkit', str(devkit), '--workspace', str(workspace),
                                        '--revision', HEAD[:12], '--or-run']), 1)


def test_cache_zip(directory: Path, platform: str, marker: str, manifest_platform: str = '',
                   checksum: str | None = None, extra: str = '') -> Path:
    """A test cache artifact: a zip holding the archive (manifest, prefix/, source/) and its .sha256."""
    archive: Path = directory / resolver.TEST_CACHE_ARCHIVE.format(platform=platform)
    root: str = resolver.TEST_CACHE_ROOT
    with tarfile.open(archive, 'w:gz') as payload:
        name: str
        data: bytes
        for name, data in ((root + '/source/include/gui_forms/x.hpp', b'source'),
                           (root + '/prefix/lib/cmake/GUIForms/GUIFormsConfig.cmake', marker.encode()),
                           (root + '/manifest.json', json.dumps({
                               'platform': manifest_platform or platform, 'version': '1.0.8',
                               'commit': sha(5), 'tree': sha(6), 'cxx_compiler_version': '23.1.7'}).encode())):
            info: tarfile.TarInfo = tarfile.TarInfo(name)
            info.size = len(data)
            payload.addfile(info, io.BytesIO(data))
        link: tarfile.TarInfo = tarfile.TarInfo(root + '/prefix/lib/libgui_forms.so')
        link.type = tarfile.SYMTYPE
        link.linkname = 'libgui_forms.so.1'
        payload.addfile(link)
        if extra:
            info = tarfile.TarInfo(extra)
            payload.addfile(info, io.BytesIO(b''))
    digest: str = hashlib.sha256(archive.read_bytes()).hexdigest() if checksum is None else checksum
    bundle: Path = directory / (marker + '.zip')
    with zipfile.ZipFile(bundle, 'w') as written:
        written.write(archive, archive.name)
        written.writestr(archive.name + '.sha256', digest + '  ' + archive.name + '\n')
    archive.unlink()
    return bundle


class FetchTestCacheTests(unittest.TestCase):
    def setUp(self) -> None:
        self.workspace: Path = Path(tempfile.mkdtemp())
        self.addCleanup(lambda: __import__('shutil').rmtree(self.workspace, True))
        self.archives: Path = self.workspace / 'archives'
        self.archives.mkdir()
        self.sdk: Path = self.workspace / resolver.SDK_DIRECTORY

    def record(self, bundle: Path, listed: str | None = None) -> None:
        digest: str = hashlib.sha256(bundle.read_bytes()).hexdigest() if listed is None else listed
        resolver.write_resolved(self.workspace, {
            'repository': 'owner/gui_forms', 'source': resolver.RUNS_SOURCE, 'tag': 'runs-' + HEAD[:12],
            'revision': HEAD, 'version': '', 'manifest': {'revision': HEAD, 'platforms': {}},
            'assets': {'linux-x64': {'sdk': {'name': 'gui-forms-test-cache-linux-x64', 'sha256': digest,
                                             'run': '46919568239', 'artifact': '77'}}}})

    def fetch(self, bundle: Path) -> Path:
        def download(repository: str, artifact: str, name: str, directory: Path) -> Path:
            self.assertEqual((repository, artifact, name), ('owner/gui_forms', '77', 'gui-forms-test-cache-linux-x64'))
            copy: Path = directory / (name + '.zip')
            directory.mkdir(parents=True, exist_ok=True)
            copy.write_bytes(bundle.read_bytes())
            return copy
        return resolver.fetch(self.workspace, 'linux-x64', artifact_downloader=download)

    def test_only_the_prefix_unpacks_at_the_fixed_path_and_the_head_names_it(self) -> None:
        bundle: Path = test_cache_zip(self.archives, 'linux-x64', 'one')
        self.record(bundle)
        self.assertEqual(self.fetch(bundle), self.sdk)
        self.assertEqual((self.sdk / 'lib/cmake/GUIForms/GUIFormsConfig.cmake').read_text(), 'one')
        self.assertEqual((self.sdk / 'lib/libgui_forms.so').readlink().as_posix(), 'libgui_forms.so.1')
        self.assertFalse((self.sdk / 'source').exists())
        self.assertFalse((self.sdk / 'manifest.json').exists())
        written: dict[str, Any] = json.loads((self.sdk / resolver.SDK_RECORD).read_text())
        self.assertEqual(written['revision'], HEAD)
        self.assertEqual(written['packed_commit'], sha(5))
        self.assertEqual(written['version'], '1.0.8')
        self.assertEqual(written['tag'], 'run-46919568239')
        self.assertEqual(resolver.read_resolved(self.workspace)['version'], '1.0.8')
        self.assertFalse(any((self.workspace / resolver.DOWNLOAD_DIRECTORY).iterdir()))

    def test_the_same_artifact_is_not_downloaded_again(self) -> None:
        bundle: Path = test_cache_zip(self.archives, 'linux-x64', 'one')
        self.record(bundle)
        self.fetch(bundle)

        def refuse(repository: str, artifact: str, name: str, directory: Path) -> Path:
            raise AssertionError('downloaded again')
        resolver.fetch(self.workspace, 'linux-x64', artifact_downloader=refuse)

    def test_a_refused_artifact_leaves_the_previous_sdk(self) -> None:
        first: Path = test_cache_zip(self.archives, 'linux-x64', 'one')
        self.record(first)
        self.fetch(first)
        bundle: Path
        listed: str | None
        for bundle, listed in ((test_cache_zip(self.archives, 'linux-x64', 'listed'), 'f' * 64),
                               (test_cache_zip(self.archives, 'linux-x64', 'beside', checksum='e' * 64), None),
                               (test_cache_zip(self.archives, 'linux-x64', 'platform', manifest_platform='linux-arm64'),
                                None),
                               (test_cache_zip(self.archives, 'linux-x64', 'escape', extra='../outside'), None)):
            self.record(bundle, listed)
            with self.subTest(bundle=bundle.name), self.assertRaises(resolver.ResolveError):
                self.fetch(bundle)
            self.assertEqual((self.sdk / 'lib/cmake/GUIForms/GUIFormsConfig.cmake').read_text(), 'one')
            self.assertFalse(self.sdk.with_name(self.sdk.name + '.new').exists())

    def test_a_zip_without_the_platforms_archive_is_refused(self) -> None:
        bundle: Path = test_cache_zip(self.archives, 'macos-arm64', 'other')
        with self.assertRaises(resolver.ResolveError):
            resolver.unpack_test_cache(bundle, 'linux-x64', self.sdk)


class HeadWorkflowTests(unittest.TestCase):
    """gui-forms-head.yml and build.yml's named uploads (read as text: the runner has no YAML module)."""

    def read(self, name: str) -> str:
        return (resolver.DEVKIT_ROOT / '.github' / 'workflows' / name).read_text(encoding='utf-8')

    def test_the_head_build_resolves_the_ref_and_builds_with_packages(self) -> None:
        text: str = self.read('gui-forms-head.yml')
        self.assertIn('workflow_dispatch:', text)
        self.assertIn('gui_forms_ref:', text)
        self.assertIn('resolve_gui_forms.py ref --ref "$GUI_FORMS_REF"', text)
        self.assertNotIn('${{ inputs.gui_forms_ref }}"', text.split('steps:', 1)[1].split('run: |', 1)[1])
        self.assertIn('uses: ./.github/workflows/build.yml', text)
        for line in ('package: true', 'advance: true', 'head: true', 'artifact-days: 3', 'secrets: inherit'):
            self.assertIn(line, text)

    def test_build_takes_a_run_sdk_only_for_a_head(self) -> None:
        text: str = self.read('build.yml')
        self.assertIn('if [ "${{ inputs.head }}" = "true" ]; then or_run="--or-run"; fi', text)
        self.assertIn('secrets.GUI_FORMS_ARTIFACT_TOKEN || github.token', text)

    def test_pocket_reference_and_the_galleries_upload_named_by_the_gui_forms_head(self) -> None:
        text: str = self.read('build.yml')
        self.assertIn('name: pocket-reference-${{ matrix.platform }}-gf${{ steps.resolved.outputs.short }}', text)
        self.assertIn('name: gallery-${{ matrix.platform }}-gf${{ steps.resolved.outputs.short }}', text)
        self.assertIn('dist/PocketReference-*', text)
        self.assertIn('dist/gui-forms-controls-*', text)
        self.assertIn('dist/gui-forms-graphics-*', text)
        self.assertEqual(text.count('retention-days: 3'), 2)
        self.assertIn("retention-days: ${{ inputs.artifact-days > 0 && inputs.artifact-days || '' }}", text)


class GhUsableTest(unittest.TestCase):
    """Which way GitHub calls go: gh only when it can authenticate (stop 0 of the outsider study: a signed-out gh
    failed the first build.py), the public API otherwise."""

    def test_missing_gh_is_never_used(self) -> None:
        asked: list[bool] = []
        self.assertFalse(resolver.gh_usable_for(False, True, lambda: asked.append(True) or True))
        self.assertEqual(asked, [])

    def test_token_uses_gh_without_asking(self) -> None:
        asked: list[bool] = []
        self.assertTrue(resolver.gh_usable_for(True, True, lambda: asked.append(True) or False))
        self.assertEqual(asked, [])

    def test_signed_out_gh_without_token_is_not_used(self) -> None:
        self.assertFalse(resolver.gh_usable_for(True, False, lambda: False))

    def test_signed_in_gh_is_used(self) -> None:
        self.assertTrue(resolver.gh_usable_for(True, False, lambda: True))

    def test_signed_out_gh_reads_the_public_api(self) -> None:
        with unittest.mock.patch.object(resolver, 'gh_usable', return_value=False), \
                unittest.mock.patch.object(resolver.subprocess, 'run') as run, \
                unittest.mock.patch.object(resolver.urllib.request, 'urlopen') as urlopen:
            urlopen.return_value.__enter__.return_value.read.return_value = b'[]'
            self.assertEqual(resolver.gh_json('repos/a/b/releases'), [])
        run.assert_not_called()
        self.assertEqual(urlopen.call_count, 1)



if __name__ == '__main__':
    unittest.main()
