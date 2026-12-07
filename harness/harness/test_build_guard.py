"""Tests build_guard.py: a matching build passes, each mismatch stops with its message, the override goes on."""

import contextlib
import dataclasses
import hashlib
import io
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
from typing import Any
import unittest
from unittest import mock

import build_guard as guard

REVISION: str = 'ab' * 20
ENVIRONMENT: dict[str, str] = {'CCACHE_COMPILERCHECK': 'content', 'CCACHE_SLOPPINESS': 'pch_defines,time_macros',
                               'LANG': 'C.UTF-8', 'LC_ALL': '', 'LC_CTYPE': '', 'LC_MESSAGES': ''}


class Workspace:
    """A workspace with an unpacked SDK record, a resolved record and a fake compiler."""

    def __init__(self) -> None:
        self.root: Path = Path(tempfile.mkdtemp()).resolve()
        self.compiler: Path = self.root / 'toolchain' / 'clang++'
        self.compiler.parent.mkdir()
        self.compiler.write_bytes(b'the producer clang')
        self.digest: str = hashlib.sha256(b'the producer clang').hexdigest()
        sdk: Path = self.root / guard.SDK_DIRECTORY
        (sdk / 'lib' / 'cmake' / 'GUIForms').mkdir(parents=True)
        self.write(sdk / guard.SDK_RECORD, {'revision': REVISION, 'platform': 'linux-x64',
                                            'producer': {'compiler_version': '23.1.7', 'compiler_sha256': self.digest,
                                                         'environment': ENVIRONMENT}})
        self.write(self.root / guard.RESOLVED_RECORD, {'revision': REVISION})
        self.build: Path = self.root / 'build'
        self.build.mkdir()
        runtime: Path = self.root / guard.RUNTIME_DIRECTORY / 'llvm-23.1.7-linux-glibc-x86_64'
        runtime.mkdir(parents=True)
        (runtime / guard.RUNTIME_MANIFEST).write_text('{}', encoding='utf-8')
        self.runtime: Path = runtime

    @staticmethod
    def write(path: Path, value: dict[str, Any]) -> None:
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(json.dumps(value), encoding='utf-8')

    def remove(self) -> None:
        shutil.rmtree(self.root, True)

    def inputs(self, **changes: Any) -> guard.Inputs:
        environment: dict[str, str] = {'CCACHE_BASEDIR': self.root.as_posix(),
                                       'CCACHE_DIR': (self.root / '.ccache').as_posix(), **ENVIRONMENT}
        environment = {name: value for name, value in environment.items() if value != ''}
        inputs: guard.Inputs = guard.Inputs(
            workspace=self.root, platform='linux-x64', build_dir=self.build, cxx_compiler=str(self.compiler),
            launcher='ccache', compile_environment=environment,
            gui_forms_dir=(self.root / guard.SDK_DIRECTORY / 'lib' / 'cmake' / 'GUIForms').as_posix(),
            imported='yes', sources=(), dry_run='objects', threshold=0.9)
        return dataclasses.replace(inputs, **changes)


class GuardTests(unittest.TestCase):
    def setUp(self) -> None:
        self.workspace: Workspace = Workspace()
        self.addCleanup(self.workspace.remove)

    def kinds(self, inputs: guard.Inputs) -> list[str]:
        return [finding.kind for finding in guard.check(inputs)]

    def test_a_matching_build_passes(self) -> None:
        self.assertEqual(guard.check(self.workspace.inputs()), [])

    def test_no_sdk_stops(self) -> None:
        (self.workspace.root / guard.SDK_DIRECTORY / guard.SDK_RECORD).unlink()
        findings: list[guard.Finding] = guard.check(self.workspace.inputs())
        self.assertEqual(findings[0].kind, 'sdk')
        self.assertIn('resolve_gui_forms.py', findings[0].fix)

    def test_a_stale_sdk_stops(self) -> None:
        Workspace.write(self.workspace.root / guard.RESOLVED_RECORD, {'revision': 'cd' * 20})
        self.assertIn('sdk', self.kinds(self.workspace.inputs()))

    def test_gui_forms_found_elsewhere_stops(self) -> None:
        self.assertIn('sdk-path', self.kinds(self.workspace.inputs(gui_forms_dir='/opt/gui_forms/lib/cmake/GUIForms')))

    def test_gui_forms_built_from_source_stops(self) -> None:
        self.assertIn('sdk-path', self.kinds(self.workspace.inputs(imported='no')))

    def test_a_gui_forms_source_stops(self) -> None:
        tree: Path = self.workspace.root / 'gui_forms'
        (tree / 'include' / 'gui_forms').mkdir(parents=True)
        (tree / 'src' / 'core').mkdir(parents=True)
        source: Path = tree / 'src' / 'core' / 'window.cpp'
        source.write_text('', encoding='utf-8')
        findings: list[guard.Finding] = guard.check(self.workspace.inputs(sources=(str(source),)))
        self.assertEqual([finding.kind for finding in findings], ['sources'])
        self.assertIn('window.cpp', findings[0].what)

    def test_the_installed_sdk_headers_are_not_sources(self) -> None:
        header: Path = self.workspace.root / guard.SDK_DIRECTORY / 'include' / 'gui_forms' / 'window.hpp'
        header.parent.mkdir(parents=True)
        header.write_text('', encoding='utf-8')
        self.assertEqual(self.kinds(self.workspace.inputs(sources=(str(header),))), [])

    def test_another_compiler_stops(self) -> None:
        other: Path = self.workspace.root / 'toolchain' / 'other-clang++'
        other.write_bytes(b'a different clang')
        findings: list[guard.Finding] = guard.check(self.workspace.inputs(cxx_compiler=str(other)))
        self.assertEqual([finding.kind for finding in findings], ['compiler'])
        self.assertIn('every object misses', findings[0].what)

    def test_the_restored_cache_manifest_wins_over_the_sdk(self) -> None:
        Workspace.write(self.workspace.root / guard.CACHE_MANIFEST,
                        {'compiler_sha256': 'f' * 64, 'compiler_version': '23.1.7', 'environment': ENVIRONMENT})
        self.assertEqual(self.kinds(self.workspace.inputs()), ['compiler'])

    def test_no_launcher_stops(self) -> None:
        self.assertEqual(self.kinds(self.workspace.inputs(launcher='')), ['launcher'])

    def test_another_basedir_stops(self) -> None:
        inputs: guard.Inputs = self.workspace.inputs()
        environment: dict[str, str] = dict(inputs.compile_environment, CCACHE_BASEDIR='/elsewhere')
        self.assertEqual(self.kinds(dataclasses.replace(inputs, compile_environment=environment)), ['ccache'])

    def test_another_compiler_check_stops(self) -> None:
        inputs: guard.Inputs = self.workspace.inputs()
        environment: dict[str, str] = dict(inputs.compile_environment, CCACHE_COMPILERCHECK='mtime')
        findings: list[guard.Finding] = guard.check(dataclasses.replace(inputs, compile_environment=environment))
        self.assertEqual([finding.kind for finding in findings], ['ccache'])
        self.assertIn('CCACHE_COMPILERCHECK', findings[0].what)

    def test_another_locale_stops(self) -> None:
        inputs: guard.Inputs = self.workspace.inputs()
        environment: dict[str, str] = dict(inputs.compile_environment, LANG='de_DE.UTF-8')
        findings: list[guard.Finding] = guard.check(dataclasses.replace(inputs, compile_environment=environment))
        self.assertEqual([finding.kind for finding in findings], ['locale'])
        self.assertIn('LANG=C.UTF-8', findings[0].fix)

    def test_a_locale_sloppy_cache_ignores_the_locale(self) -> None:
        sloppy: dict[str, str] = dict(ENVIRONMENT, CCACHE_SLOPPINESS='pch_defines,time_macros,locale')
        Workspace.write(self.workspace.root / guard.CACHE_MANIFEST,
                        {'compiler_sha256': self.workspace.digest, 'environment': sloppy})
        inputs: guard.Inputs = self.workspace.inputs()
        environment: dict[str, str] = dict(inputs.compile_environment, LANG='de_DE.UTF-8',
                                           CCACHE_SLOPPINESS='pch_defines,time_macros,locale')
        self.assertEqual(self.kinds(dataclasses.replace(inputs, compile_environment=environment)), [])

    def record_objects(self, count: int) -> None:
        header: Path = self.workspace.root / 'views' / 'view.hpp'
        header.parent.mkdir(parents=True, exist_ok=True)
        header.write_text('recorded', encoding='utf-8')
        objects: dict[str, Any] = {}
        number: int
        for number in range(count):
            inputs: list[str] = ['views/view.hpp']
            objects['obj/' + str(number) + '.o'] = {'inputs': inputs,
                                                    'digest': guard.input_digest(self.workspace.root, inputs)}
        Workspace.write(self.workspace.root / guard.DEPS_RECORD, {'schema': 1, 'objects': objects})

    def test_a_projected_hit_rate_above_the_threshold_passes(self) -> None:
        self.record_objects(4)
        self.assertEqual(self.kinds(self.workspace.inputs()), [])

    def test_a_projected_hit_rate_below_the_threshold_stops(self) -> None:
        self.record_objects(4)
        (self.workspace.root / 'views' / 'view.hpp').write_text('changed', encoding='utf-8')
        findings: list[guard.Finding] = guard.check(self.workspace.inputs())
        self.assertEqual([finding.kind for finding in findings], ['hit-rate'])
        self.assertIn('0 of 4', findings[0].what)

    def git(self, *arguments: str) -> str:
        completed: subprocess.CompletedProcess[str] = subprocess.run(['git', '-C', str(self.workspace.root), '-c', 'user.name=guard',
                                    '-c', 'user.email=guard@example.invalid', '-c', 'commit.gpgsign=false']
                                   + list(arguments), capture_output=True, text=True, check=True)
        return completed.stdout.strip()

    def own_change_workspace(self) -> None:
        """Objects 0-1 read views/view.hpp (tracked), 2-3 the SDK's h.hpp (not tracked), 4 both; the cache was
        filled at the commit the manifest names."""
        root: Path = self.workspace.root
        (root / 'views').mkdir(exist_ok=True)
        (root / 'views' / 'view.hpp').write_text('recorded', encoding='utf-8')
        sdk_header: Path = root / guard.SDK_DIRECTORY / 'include' / 'h.hpp'
        sdk_header.parent.mkdir(parents=True, exist_ok=True)
        sdk_header.write_text('recorded', encoding='utf-8')
        self.git('init', '-q')
        self.git('add', 'views/view.hpp')
        self.git('commit', '-q', '-m', 'the cache\'s commit')
        revision: str = self.git('rev-parse', 'HEAD')
        sdk: str = guard.SDK_DIRECTORY + '/include/h.hpp'
        reads: list[list[str]] = [['views/view.hpp'], ['views/view.hpp'], [sdk], [sdk], ['views/view.hpp', sdk]]
        objects: dict[str, Any] = {'obj/' + str(number) + '.o': {'inputs': inputs,
                                                                 'digest': guard.input_digest(root, inputs)}
                                   for number, inputs in enumerate(reads)}
        Workspace.write(root / guard.DEPS_RECORD, {'schema': 1, 'objects': objects})
        Workspace.write(root / guard.CACHE_MANIFEST, {'schema': 2, 'compiler_sha256': self.workspace.digest,
                                                      'environment': ENVIRONMENT, 'revision': revision})

    def test_misses_only_from_files_changed_since_the_cache_are_not_counted(self) -> None:
        self.own_change_workspace()
        # The pull request edits a header three objects include: 2 of 5 hit, 3 are its own misses.
        (self.workspace.root / 'views' / 'view.hpp').write_text('edited by the pull request', encoding='utf-8')
        output: io.StringIO = io.StringIO()
        with contextlib.redirect_stdout(output):
            self.assertEqual(self.kinds(self.workspace.inputs()), [])
        self.assertIn('2 of 5 cached objects', output.getvalue())
        self.assertIn('3 miss only', output.getvalue())
        self.assertIn('2 of 2 (100%)', output.getvalue())

    def test_an_object_also_missing_by_an_untouched_file_still_counts(self) -> None:
        self.own_change_workspace()
        (self.workspace.root / 'views' / 'view.hpp').write_text('edited by the pull request', encoding='utf-8')
        # The SDK's header differs too (not a source change): objects 2-4 count as misses, 0-1 are excused.
        (self.workspace.root / guard.SDK_DIRECTORY / 'include' / 'h.hpp').write_text('other', encoding='utf-8')
        findings: list[guard.Finding] = guard.check(self.workspace.inputs())
        self.assertEqual([finding.kind for finding in findings], ['hit-rate'])
        self.assertIn('only 0 of 5 cached objects to compile (0%)', findings[0].what)
        self.assertIn('2 miss only by files changed since', findings[0].what)
        self.assertIn('0 of 3 (0%)', findings[0].what)
        self.assertIn('obj/4.o', findings[0].what)

    def test_without_the_caches_commit_nothing_is_excused(self) -> None:
        self.own_change_workspace()
        Workspace.write(self.workspace.root / guard.CACHE_MANIFEST,
                        {'schema': 2, 'compiler_sha256': self.workspace.digest, 'environment': ENVIRONMENT,
                         'revision': 'f' * 40})
        (self.workspace.root / 'views' / 'view.hpp').write_text('edited by the pull request', encoding='utf-8')
        findings: list[guard.Finding] = guard.check(self.workspace.inputs())
        self.assertEqual([finding.kind for finding in findings], ['hit-rate'])
        self.assertIn('only 2 of 5', findings[0].what)
        self.assertIn('could not be listed', findings[0].what)

    def test_windows_spellings_of_an_input_meet_git_names(self) -> None:
        workspace: str = 'D:/a/gui_forms_devkit/gui_forms_devkit'
        spellings: list[str] = ['views/mockup_factory/Mockup_Factory.hpp', 'views\\mockup_factory\\mockup_factory.hpp',
                                'd:/A/gui_forms_devkit/gui_forms_devkit/views/mockup_factory/mockup_factory.hpp',
                                'D:\\a\\gui_forms_devkit\\gui_forms_devkit\\views\\mockup_factory\\mockup_factory.hpp',
                                '/d/a/gui_forms_devkit/gui_forms_devkit/views/mockup_factory/mockup_factory.hpp',
                                './views/mockup_factory/mockup_factory.hpp',
                                # A /showIncludes-style spelling: backslashes, upper case.
                                'D:\\A\\GUI_FORMS_DEVKIT\\GUI_FORMS_DEVKIT\\VIEWS\\MOCKUP_FACTORY\\MOCKUP_FACTORY.HPP']
        spelling: str
        for spelling in spellings:
            self.assertEqual(guard.change_key(workspace, spelling, True), 'views/mockup_factory/mockup_factory.hpp',
                             spelling)
        # Elsewhere names keep their case, and a path outside the workspace stays absolute.
        self.assertEqual(guard.change_key('/w', 'Views/A.hpp', False), 'Views/A.hpp')
        self.assertEqual(guard.change_key(workspace, 'C:/sdk/include/h.hpp', True), 'c:/sdk/include/h.hpp')

    def test_git_trusts_only_the_workspace(self) -> None:
        completed: subprocess.CompletedProcess[bytes] = subprocess.CompletedProcess([], 0, b'commit\n', b'')
        with mock.patch.object(guard.subprocess, 'run', return_value=completed) as run:
            guard.git_output(self.workspace.root, ['cat-file', '-t', 'ab' * 20])
        command: list[str] = run.call_args.args[0]
        self.assertIn('safe.directory=' + self.workspace.root.resolve().as_posix(), command)
        self.assertNotIn('safe.directory=*', command)

    def test_a_windows_record_is_excused_by_git_names(self) -> None:
        # Run 46228925223: the Windows rows matched none of git's names against the record's inputs.
        old: str = hashlib.sha256(b'recorded').hexdigest()
        names: list[str] = ['D:\\a\\ws\\Views\\View.hpp', 'd:/a/ws/views/view.hpp', 'views\\view.hpp']
        objects: dict[str, Any] = {}
        number: int
        name: str
        for number, name in enumerate(names):
            digest = hashlib.sha256()
            digest.update(name.encode('utf-8') + b'\0')
            digest.update(old.encode('ascii') + b'\n')
            objects['obj/' + str(number) + '.obj'] = {'inputs': [name], 'digest': digest.hexdigest()}
        changes: guard.SourceChanges = guard.SourceChanges('ab' * 20, {'views/view.hpp': old}, 'D:/a/ws', True)
        projection: guard.Projection = guard.project(self.workspace.root, {'objects': objects}, list(objects),
                                                     changes)
        self.assertEqual((projection.hits, projection.own, projection.counted), (0, 3, 3))
        # Compared as elsewhere (case kept, no drive folding), only the backslash spelling is excused.
        posix: guard.SourceChanges = guard.SourceChanges('ab' * 20, {'views/view.hpp': old}, 'D:/a/ws', False)
        self.assertEqual(guard.project(self.workspace.root, {'objects': objects}, list(objects), posix).own, 1)

    def test_a_crlf_checkout_is_compared_as_checked_out(self) -> None:
        # Run 46230268282: Windows checks text out with CRLF (core.autocrlf) except pocket_reference/ (eol=lf),
        # so the recorded digests are of CRLF headers. The stored blob is LF; only the checked-out form matches.
        root: Path = self.workspace.root
        (root / 'views').mkdir(exist_ok=True)
        header: Path = root / 'views' / 'mockup_factory.hpp'
        header.write_bytes(b'line one\nline two\n')
        self.git('init', '-q')
        self.git('config', 'core.autocrlf', 'true')
        self.git('add', 'views/mockup_factory.hpp')
        self.git('commit', '-q', '-m', 'the cache\'s commit')
        revision: str = self.git('rev-parse', 'HEAD')
        header.write_bytes(b'line one\r\nline two\r\n')  # as a Windows checkout writes it
        inputs: list[str] = ['views/mockup_factory.hpp']
        record: dict[str, Any] = {'objects': {'obj/0.obj': {'inputs': inputs,
                                                            'digest': guard.input_digest(root, inputs)}}}
        header.write_bytes(b'line one\r\nline two, edited by the pull request\r\n')
        changes: guard.SourceChanges | None
        changes, why = guard.source_changes(root, revision, windows=True)
        self.assertIsNotNone(changes, why)
        projection: guard.Projection = guard.project(root, record, ['obj/0.obj'], changes)
        self.assertEqual((projection.hits, projection.own), (0, 1))

    def eol_workspace(self, autocrlf: str, files: dict[str, bytes]) -> str:
        """A repository with core.autocrlf as given, whose commit holds files (LF); returns the commit."""
        root: Path = self.workspace.root
        name: str
        content: bytes
        for name, content in files.items():
            (root / name).parent.mkdir(parents=True, exist_ok=True)
            (root / name).write_bytes(content)
        self.git('init', '-q')
        self.git('config', 'core.autocrlf', autocrlf)
        self.git('add', *files)
        self.git('commit', '-q', '-m', 'the cache\'s commit')
        return self.git('rev-parse', 'HEAD')

    def excused(self, revision: str, recorded: dict[str, bytes], now: dict[str, bytes]) -> guard.Projection:
        """One object reading the files: recorded with the bytes the producer had, compared with the bytes now."""
        root: Path = self.workspace.root
        name: str
        content: bytes
        for name, content in recorded.items():
            (root / name).write_bytes(content)
        inputs: list[str] = list(recorded)
        record: dict[str, Any] = {'objects': {'obj/0.obj': {'inputs': inputs,
                                                            'digest': guard.input_digest(root, inputs)}}}
        for name, content in now.items():
            (root / name).write_bytes(content)
        changes: guard.SourceChanges | None
        changes, why = guard.source_changes(root, revision, windows=True)
        self.assertIsNotNone(changes, why)
        return guard.project(root, record, ['obj/0.obj'], changes)

    def test_a_crlf_producer_is_excused_whatever_git_filters_give(self) -> None:
        # Run 46231635287: the producer's checkout was CRLF, the guard's git filters gave LF (another git, or
        # core.autocrlf unset for it). The CRLF form of the stored blob matches.
        revision: str = self.eol_workspace('false', {'views/a.hpp': b'one\ntwo\n'})
        projection: guard.Projection = self.excused(revision, {'views/a.hpp': b'one\r\ntwo\r\n'},
                                                    {'views/a.hpp': b'one\r\ntwo, edited\r\n'})
        self.assertEqual((projection.hits, projection.own), (0, 1))

    def test_an_lf_producer_is_excused_when_git_filters_give_crlf(self) -> None:
        # pocket_reference/ is eol=lf; a git whose filters miss that would give CRLF. The stored form matches.
        revision: str = self.eol_workspace('true', {'views/a.hpp': b'one\ntwo\n'})
        projection: guard.Projection = self.excused(revision, {'views/a.hpp': b'one\ntwo\n'},
                                                    {'views/a.hpp': b'one\ntwo, edited\n'})
        self.assertEqual(projection.own, 1)

    def test_each_changed_file_may_have_its_own_form(self) -> None:
        # An object reading an eol=lf file and a CRLF one, both changed.
        revision: str = self.eol_workspace('false', {'pocket/a.hpp': b'a\n', 'views/b.hpp': b'b\n'})
        projection: guard.Projection = self.excused(revision, {'pocket/a.hpp': b'a\n', 'views/b.hpp': b'b\r\n'},
                                                    {'pocket/a.hpp': b'a2\n', 'views/b.hpp': b'b2\r\n'})
        self.assertEqual(projection.own, 1)

    def test_other_content_is_still_not_excused(self) -> None:
        revision: str = self.eol_workspace('false', {'views/a.hpp': b'one\ntwo\n'})
        projection: guard.Projection = self.excused(revision, {'views/a.hpp': b'something else\r\n'},
                                                    {'views/a.hpp': b'edited\r\n'})
        self.assertEqual((projection.own, projection.first_miss), (0, 'obj/0.obj'))

    def test_many_changed_files_try_each_form_for_all(self) -> None:
        keys: list[str] = ['f' + str(number) for number in range(7)]
        changes: guard.SourceChanges = guard.SourceChanges(
            'ab' * 20, {key: 'a' for key in keys}, '/w', False,
            {key: {'filtered': 'a', 'stored': 'b', 'crlf': 'c'} for key in keys})
        self.assertEqual(len(guard.form_choices(keys[:5], changes)), 3 ** 5)
        self.assertEqual(guard.form_choices(keys, changes),
                         [{key: form for key in keys} for form in ('a', 'b', 'c')])

    def test_an_unexcused_miss_explains_itself(self) -> None:
        revision: str = self.eol_workspace('false', {'views/a.hpp': b'one\n'})
        root: Path = self.workspace.root
        (root / 'views' / 'a.hpp').write_bytes(b'other\n')
        inputs: list[str] = ['views/a.hpp']
        record: dict[str, Any] = {'objects': {'obj/0.obj': {'inputs': inputs,
                                                            'digest': guard.input_digest(root, inputs)}}}
        (root / 'views' / 'a.hpp').write_bytes(b'edited\n')
        changes: guard.SourceChanges | None
        changes, _ = guard.source_changes(root, revision, windows=True)
        self.assertIsNotNone(changes)
        text: str = '\n'.join(guard.explain_miss(root, record, 'obj/0.obj', changes))
        self.assertIn('obj/0.obj', text)
        self.assertIn(record['objects']['obj/0.obj']['digest'], text)
        self.assertIn('views/a.hpp (git: views/a.hpp)', text)
        self.assertIn('stored ' + hashlib.sha256(b'one\n').hexdigest()[:16], text)
        self.assertIn('crlf ' + hashlib.sha256(b'one\r\n').hexdigest()[:16], text)
        self.assertIn('now ' + hashlib.sha256(b'edited\n').hexdigest()[:16], text)
        self.assertIn('core.autocrlf=false', text)

    def test_a_committed_change_since_the_cache_is_excused_too(self) -> None:
        self.own_change_workspace()
        (self.workspace.root / 'views' / 'view.hpp').write_text('merged since', encoding='utf-8')
        self.git('commit', '-q', '-am', 'a later commit')
        with contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(self.kinds(self.workspace.inputs()), [])

    def advancing(self, cached: str) -> guard.Inputs:
        self.record_objects(4)
        (self.workspace.root / 'views' / 'view.hpp').write_text('changed', encoding='utf-8')
        Workspace.write(self.workspace.root / guard.CACHE_MANIFEST,
                        {'compiler_sha256': self.workspace.digest, 'environment': ENVIRONMENT,
                         'gui_forms': {'revision': cached}})
        inputs: guard.Inputs = self.workspace.inputs()
        environment: dict[str, str] = dict(inputs.compile_environment, **{guard.ADVANCE_VARIABLE: REVISION})
        return dataclasses.replace(inputs, compile_environment=environment)

    def test_a_lockstep_advance_warns_of_the_hit_rate(self) -> None:
        findings: list[guard.Finding] = guard.check(self.advancing('cd' * 20))
        self.assertEqual([(finding.kind, finding.stops) for finding in findings], [('hit-rate', False)])

    def test_an_advance_to_the_cached_revision_still_stops(self) -> None:
        findings: list[guard.Finding] = guard.check(self.advancing(REVISION))
        self.assertEqual([(finding.kind, finding.stops) for finding in findings], [('hit-rate', True)])

    def test_an_advance_to_another_revision_still_stops(self) -> None:
        inputs: guard.Inputs = self.advancing('cd' * 20)
        environment: dict[str, str] = dict(inputs.compile_environment, **{guard.ADVANCE_VARIABLE: 'ef' * 20})
        findings: list[guard.Finding] = guard.check(dataclasses.replace(inputs, compile_environment=environment))
        self.assertEqual([(finding.kind, finding.stops) for finding in findings], [('hit-rate', True)])

    def test_built_objects_are_not_projected(self) -> None:
        self.record_objects(2)
        (self.workspace.root / 'views' / 'view.hpp').write_text('changed', encoding='utf-8')
        (self.workspace.build / 'obj').mkdir()
        (self.workspace.build / 'obj' / '0.o').write_bytes(b'')
        (self.workspace.build / 'obj' / '1.o').write_bytes(b'')
        self.assertEqual(self.kinds(self.workspace.inputs()), [])

    def test_ninja_compiles_are_parsed(self) -> None:
        text: str = ('[1/2] /usr/bin/ccache /usr/bin/clang++ -I../x -o views/CMakeFiles/v.dir/a.cpp.o '
                     '-c /src/views/a.cpp\n[2/2] : && /usr/bin/clang++ -o app a.o\n')
        compiles: list[guard.Compile] = guard.parse_compiles(text, self.workspace.build)
        self.assertEqual(compiles, [guard.Compile('/src/views/a.cpp', 'views/CMakeFiles/v.dir/a.cpp.o')])

    def test_the_deps_record_is_workspace_relative(self) -> None:
        header: Path = self.workspace.root / 'views' / 'v.hpp'
        header.parent.mkdir(parents=True)
        header.write_text('x', encoding='utf-8')
        text: str = 'views/v.o: #deps 2, deps mtime 1 (VALID)\n    ../views/v.hpp\n    /usr/include/stdio.h\n\n'
        record: dict[str, Any] = guard.deps_record(self.workspace.root, self.workspace.build, text)
        self.assertEqual(record['objects']['views/v.o']['inputs'][0], 'views/v.hpp')
        self.assertEqual(record['build_dir'], 'build')

    def test_the_deps_record_leaves_out_links(self) -> None:
        text: str = ('views/v.o: #deps 1, deps mtime 1 (VALID)\n    /usr/include/stdio.h\n\n'
                     'app_tests: #deps 2, deps mtime 1 (VALID)\n    views/v.o\n    libview.a\n\n'
                     'views/w.obj: #deps 1, deps mtime 1 (VALID)\n    /usr/include/stdio.h\n\n')
        record: dict[str, Any] = guard.deps_record(self.workspace.root, self.workspace.build, text)
        self.assertEqual(sorted(record['objects']), ['views/v.o', 'views/w.obj'])

    def test_a_recorded_link_is_not_projected(self) -> None:
        self.record_objects(4)
        record: dict[str, Any] = json.loads((self.workspace.root / guard.DEPS_RECORD).read_text(encoding='utf-8'))
        inputs: list[str] = ['build/obj/0.o']
        record['objects']['app_tests'] = {'inputs': inputs, 'digest': 'recorded with its objects built'}
        Workspace.write(self.workspace.root / guard.DEPS_RECORD, record)
        self.assertEqual(self.kinds(self.workspace.inputs()), [])

    def shared(self, directory: str, **changes: str) -> guard.Inputs:
        """The inputs with SHARED_VARIABLE naming directory and the compile's settings changed."""
        inputs: guard.Inputs = self.workspace.inputs()
        environment: dict[str, str] = dict(inputs.compile_environment, **{guard.SHARED_VARIABLE: directory})
        environment.update(changes)
        return dataclasses.replace(inputs, compile_environment=environment)

    def test_a_shared_ccache_directory_is_accepted(self) -> None:
        shared: str = (self.workspace.root.parent / 'shared-ccache').as_posix()
        self.assertEqual(self.kinds(self.shared(shared, CCACHE_DIR=shared)), [])

    def test_a_shared_ccache_the_compile_does_not_use_stops(self) -> None:
        shared: str = (self.workspace.root.parent / 'shared-ccache').as_posix()
        findings: list[guard.Finding] = guard.check(self.shared(shared))
        self.assertEqual([finding.kind for finding in findings], ['ccache'])
        self.assertIn('not the shared cache ' + shared, findings[0].what)
        self.assertIn(guard.SHARED_VARIABLE, findings[0].what)

    def test_a_relative_shared_ccache_stops(self) -> None:
        findings: list[guard.Finding] = guard.check(self.shared('shared-ccache', CCACHE_DIR='shared-ccache'))
        self.assertEqual([finding.kind for finding in findings], ['ccache'])
        self.assertIn('not an absolute directory', findings[0].what)

    def test_a_shared_ccache_still_checks_the_other_settings(self) -> None:
        shared: str = (self.workspace.root.parent / 'shared-ccache').as_posix()
        self.assertEqual(self.kinds(self.shared(shared, CCACHE_DIR=shared, LANG='en_US.UTF-8')), ['locale'])
        self.assertEqual(self.kinds(self.shared(shared, CCACHE_DIR=shared, CCACHE_SLOPPINESS='time_macros')),
                         ['ccache'])
        self.assertEqual(self.kinds(self.shared(shared, CCACHE_DIR=shared, CCACHE_COMPILERCHECK='mtime')),
                         ['ccache'])
        findings: list[guard.Finding] = guard.check(self.shared(shared, CCACHE_DIR=shared, CCACHE_BASEDIR=shared))
        self.assertEqual([finding.kind for finding in findings], ['ccache'])
        self.assertIn('CCACHE_BASEDIR', findings[0].what)

    def test_without_a_shared_ccache_the_fix_names_the_switch(self) -> None:
        inputs: guard.Inputs = self.workspace.inputs()
        environment: dict[str, str] = dict(inputs.compile_environment, CCACHE_DIR='/elsewhere')
        findings: list[guard.Finding] = guard.check(dataclasses.replace(inputs, compile_environment=environment))
        self.assertEqual([finding.kind for finding in findings], ['ccache'])
        self.assertIn(guard.SHARED_VARIABLE, findings[0].fix)

    def missing_against(self, manifest: dict[str, Any] | None) -> list[guard.Finding]:
        """The findings of four recorded objects that all miss, with manifest (None: no cache restored)."""
        self.record_objects(4)
        (self.workspace.root / 'views' / 'view.hpp').write_text('changed', encoding='utf-8')
        if manifest is not None:
            Workspace.write(self.workspace.root / guard.CACHE_MANIFEST, manifest)
        return guard.check(self.workspace.inputs())

    def test_no_cache_of_the_sdk_revision_names_the_local_full_build(self) -> None:
        findings: list[guard.Finding] = self.missing_against(
            {'schema': 2, 'compiler_sha256': self.workspace.digest, 'environment': ENVIRONMENT,
             'gui_forms': {'revision': 'cd' * 20}})
        self.assertEqual([finding.kind for finding in findings], ['hit-rate'])
        fix: str = findings[0].fix
        self.assertIn('no cache of this SDK\'s GUI.Forms ' + REVISION[:12] + ' is restored', fix)
        self.assertIn('the restored cache is of GUI.Forms ' + 'cd' * 6, fix)
        self.assertIn('--revision ' + REVISION, fix)
        self.assertIn('build once with --allow-full-build', fix)
        self.assertIn('stamps it as the expected cache of ' + REVISION[:12], fix)
        self.assertIn('devkit_cache.py stamp', fix)

    def test_no_restored_cache_names_the_local_full_build_too(self) -> None:
        findings: list[guard.Finding] = self.missing_against(None)
        self.assertEqual([finding.kind for finding in findings], ['hit-rate'])
        self.assertIn('of no named revision', findings[0].fix)
        self.assertIn('--allow-full-build', findings[0].fix)

    def test_a_cache_of_the_sdk_revision_names_the_headers(self) -> None:
        findings: list[guard.Finding] = self.missing_against(
            {'schema': 2, 'compiler_sha256': self.workspace.digest, 'environment': ENVIRONMENT,
             'gui_forms': {'revision': REVISION}})
        self.assertEqual([finding.kind for finding in findings], ['hit-rate'])
        self.assertIn('their headers differ', findings[0].fix)
        self.assertNotIn('--allow-full-build', findings[0].fix)

    def test_a_locally_stamped_cache_of_the_sdk_revision_is_the_expected_one(self) -> None:
        # The stamp (devkit_cache.py stamp) after a full build: its record, compiler and environment are this
        # workspace's, so a later build at the same revision goes on.
        self.record_objects(4)
        compiler: Path = self.workspace.root / 'toolchain' / 'own-clang++'
        compiler.write_bytes(b'a local clang')
        local: dict[str, Any] = {'schema': 2, 'product': guard.DEVKIT_PRODUCT, 'kind': guard.LOCAL_KIND,
                                 'compiler_sha256': hashlib.sha256(b'a local clang').hexdigest(),
                                 'environment': ENVIRONMENT, 'gui_forms': {'revision': REVISION}, 'revision': ''}
        Workspace.write(self.workspace.root / guard.CACHE_MANIFEST, local)
        self.assertEqual(self.kinds(self.workspace.inputs(cxx_compiler=str(compiler))), [])
        # The producer's compiler no longer matches the cache the workspace holds.
        self.assertEqual(self.kinds(self.workspace.inputs()), ['compiler'])

    def test_a_runtime_to_build_is_a_warning_not_a_stop(self) -> None:
        shutil.rmtree(self.workspace.runtime)
        findings: list[guard.Finding] = guard.check(self.workspace.inputs())
        self.assertEqual([finding.kind for finding in findings], ['runtime'])
        self.assertFalse(findings[0].stops)

    def test_an_unverified_runtime_does_not_count(self) -> None:
        self.workspace.runtime.rename(self.workspace.runtime.with_name(self.workspace.runtime.name + '.unverified'))
        self.assertEqual(self.kinds(self.workspace.inputs()), ['runtime'])

    def test_windows_needs_no_restored_runtime(self) -> None:
        shutil.rmtree(self.workspace.runtime)
        self.assertEqual(self.kinds(self.workspace.inputs(platform='windows-x64')), [])

    def test_the_diagnostic_names_the_cause_and_the_override(self) -> None:
        text: str = guard.diagnostic([guard.Finding('locale', 'LANG is x', 'set LANG=C.UTF-8')], False)
        self.assertTrue(text.startswith(guard.HEADLINE))
        self.assertIn('[locale] LANG is x', text)
        self.assertIn('GUI_FORMS_DEVKIT_ALLOW_FULL_BUILD=1', text)


class CommandTests(unittest.TestCase):
    def setUp(self) -> None:
        self.workspace: Workspace = Workspace()
        self.addCleanup(self.workspace.remove)

    def run_main(self, arguments: list[str], environment: dict[str, str]) -> tuple[int, str]:
        errors: io.StringIO = io.StringIO()
        with mock.patch.dict(os.environ, environment, clear=True), contextlib.redirect_stderr(errors), \
                contextlib.redirect_stdout(io.StringIO()):
            code: int = guard.main(arguments)
        return code, errors.getvalue()

    def base(self) -> list[str]:
        return ['check', '--workspace', str(self.workspace.root), '--platform', 'linux-x64', '--build-dir',
                str(self.workspace.build), '--cxx-compiler', str(self.workspace.compiler), '--launcher', 'ccache',
                '--dry-run', 'objects', '--compile-env', 'CCACHE_BASEDIR=' + self.workspace.root.as_posix(),
                '--compile-env', 'CCACHE_DIR=' + (self.workspace.root / '.ccache').as_posix(),
                '--compile-env', 'CCACHE_COMPILERCHECK=content',
                '--compile-env', 'CCACHE_SLOPPINESS=pch_defines,time_macros', '--compile-env', 'LANG=C.UTF-8']

    def test_a_matching_build_goes_on(self) -> None:
        self.assertEqual(self.run_main(self.base(), {})[0], 0)

    def test_a_mismatch_stops_the_build(self) -> None:
        code: int
        text: str
        code, text = self.run_main(self.base() + ['--launcher', ''], {})
        self.assertEqual(code, guard.STOP_EXIT)
        self.assertIn(guard.HEADLINE, text)

    def test_the_environment_override_goes_on(self) -> None:
        code: int
        text: str
        code, text = self.run_main(self.base() + ['--launcher', ''], {guard.OVERRIDE_VARIABLE: '1'})
        self.assertEqual(code, 0)
        self.assertIn('expect a full, slow build', text)

    def test_the_flag_override_goes_on(self) -> None:
        self.assertEqual(self.run_main(self.base() + ['--launcher', '', '--allow-full-build'], {})[0], 0)

    def test_a_runtime_warning_goes_on(self) -> None:
        shutil.rmtree(self.workspace.runtime)
        code: int
        text: str
        code, text = self.run_main(self.base(), {})
        self.assertEqual(code, 0)
        self.assertIn('warning: [runtime]', text)

    def test_a_schema_one_devkit_cache_takes_the_sdk_producers_environment(self) -> None:
        # gf-66a57f2d's manifest recorded the job's sloppiness (no locale); its compiles ran with the producer's.
        recorded: dict[str, Any] = dict(ENVIRONMENT, CCACHE_SLOPPINESS='pch_defines,time_macros')
        producer: dict[str, Any] = dict(ENVIRONMENT, CCACHE_SLOPPINESS='pch_defines,time_macros,locale')
        record: dict[str, Any] = json.loads((self.workspace.root / guard.SDK_DIRECTORY / guard.SDK_RECORD).read_text())
        record['producer']['environment'] = producer
        Workspace.write(self.workspace.root / guard.SDK_DIRECTORY / guard.SDK_RECORD, record)
        manifest: dict[str, Any] = {'schema': 1, 'product': guard.DEVKIT_PRODUCT, 'environment': recorded,
                                    'compiler_sha256': self.workspace.digest}
        Workspace.write(self.workspace.root / guard.CACHE_MANIFEST, manifest)
        self.assertEqual(guard.expected_environment(self.workspace.root)['CCACHE_SLOPPINESS'],
                         'pch_defines,time_macros,locale')
        # Schema 2 records the launcher's environment and is taken as it is.
        Workspace.write(self.workspace.root / guard.CACHE_MANIFEST, dict(manifest, schema=2))
        self.assertEqual(guard.expected_environment(self.workspace.root)['CCACHE_SLOPPINESS'],
                         'pch_defines,time_macros')

    def test_environment_names_the_shared_ccache(self) -> None:
        shared: Path = self.workspace.root.parent / 'shared-ccache'
        output: io.StringIO = io.StringIO()
        with mock.patch.dict(os.environ, {guard.SHARED_VARIABLE: str(shared)}, clear=True), \
                contextlib.redirect_stdout(output):
            guard.main(['environment', '--workspace', str(self.workspace.root), '--platform', 'linux-x64'])
        lines: list[str] = output.getvalue().splitlines()
        self.assertIn('CCACHE_DIR=' + shared.resolve().as_posix(), lines)
        self.assertIn(guard.SHARED_VARIABLE + '=' + shared.resolve().as_posix(), lines)

    def test_a_shared_ccache_build_goes_on(self) -> None:
        shared: str = (self.workspace.root.parent / 'shared-ccache').as_posix()
        arguments: list[str] = self.base() + ['--compile-env', 'CCACHE_DIR=' + shared,
                                              '--compile-env', guard.SHARED_VARIABLE + '=' + shared]
        self.assertEqual(self.run_main(arguments, {})[0], 0)
        code: int
        text: str
        code, text = self.run_main(self.base() + ['--compile-env', guard.SHARED_VARIABLE + '=' + shared], {})
        self.assertEqual(code, guard.STOP_EXIT)
        self.assertIn('not the shared cache', text)

    def test_environment_prints_the_compile_settings(self) -> None:
        output: io.StringIO = io.StringIO()
        with contextlib.redirect_stdout(output):
            guard.main(['environment', '--workspace', str(self.workspace.root), '--platform', 'linux-x64'])
        lines: list[str] = output.getvalue().splitlines()
        self.assertIn('CCACHE_BASEDIR=' + self.workspace.root.as_posix(), lines)
        self.assertIn('LANG=C.UTF-8', lines)


if __name__ == '__main__':
    unittest.main()
