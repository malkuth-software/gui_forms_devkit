#!/usr/bin/env python3
"""Tests for devkit_build.py: the steps per platform, the toolchain file, the guard wiring and the refusals."""
from __future__ import annotations
import contextlib
import io
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
import devkit_build  # noqa: E402


class DevkitBuildTests(unittest.TestCase):
    def setUp(self) -> None:
        directory: tempfile.TemporaryDirectory[str] = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.app: Path = Path(directory.name).resolve() / 'paint_box'
        self.app.mkdir()
        for name in (devkit_build.DEVKIT_FILE, devkit_build.PROJECT_FILE, 'CMakeLists.txt'):
            (self.app / name).write_text('\n', encoding='utf-8')

    def options(self, platform: str, **values: object) -> devkit_build.Options:
        options: devkit_build.Options = devkit_build.Options(app=self.app, project=self.app / 'harness.toml',
                                                             platform=platform, **values)
        return options

    def whats(self, steps: list[devkit_build.Step]) -> list[str]:
        return [step.what for step in steps]

    def test_a_first_build_resolves_then_fetches_and_restores_the_runtime(self) -> None:
        steps: list[devkit_build.Step] = devkit_build.preparation(self.options('macos-arm64'))
        self.assertEqual(self.whats(steps), ['resolving GUI.Forms', 'fetching the SDK',
                                             'verifying or building the C++ runtime'])
        self.assertEqual(steps[0].command[3:], ['resolve', '--devkit', str(self.app / 'devkit.toml'),
                                                '--workspace', str(self.app)])
        self.assertEqual(steps[1].command[3:], ['fetch', '--platform', 'macos-arm64', '--workspace', str(self.app)])

    def test_a_resolved_build_stays_on_its_gui_forms_until_asked(self) -> None:
        record: Path = self.app / devkit_build.RESOLVED_RECORD
        record.parent.mkdir()
        record.write_text('{}', encoding='utf-8')
        self.assertEqual(self.whats(devkit_build.preparation(self.options('linux-x64')))[0], 'fetching the SDK')
        floor: list[devkit_build.Step] = devkit_build.preparation(self.options('linux-x64', floor=True))
        self.assertEqual(floor[0].command[-1], '--floor')
        exact: list[devkit_build.Step] = devkit_build.preparation(self.options('linux-x64', revision='abc'))
        self.assertEqual(exact[0].command[-2:], ['--revision', 'abc'])

    def test_windows_restores_the_toolchain_and_the_own_runtime_whose_toolchain_file_it_uses(self) -> None:
        steps: list[devkit_build.Step] = devkit_build.preparation(self.options('windows-x64', jobs=8))
        self.assertEqual(self.whats(steps)[-2:], ['restoring the Windows toolchain',
                                                  'restoring or building the own runtime'])
        self.assertTrue(steps[-1].settings)
        self.assertEqual(Path(steps[-1].command[2]).name, 'own_runtime_local.py')
        self.assertEqual(steps[-1].command[-2:], ['--jobs', '8'])
        settings: list[tuple[str, str]] = devkit_build.settings_of(
            'own runtime: reused\nGUI_FORMS_LIBCXX_PREFIX=C:/r/libcxx\nCMAKE_TOOLCHAIN_FILE=C:/t/llvm22-windows-msvc.cmake\n')
        self.assertEqual(devkit_build.toolchain_file(settings), 'C:/t/llvm22-windows-msvc.cmake')
        environment: devkit_build.Step = devkit_build.environment_step(self.options('windows-x64'), settings)
        self.assertEqual(environment.command[3:], ['env', '--platform', 'windows-x64',
                                                   '--set', 'GUI_FORMS_LIBCXX_PREFIX=C:/r/libcxx',
                                                   '--set', 'CMAKE_TOOLCHAIN_FILE=C:/t/llvm22-windows-msvc.cmake'])

    def test_windows_configures_the_toolchain_in_its_own_runtime_mode_with_its_three_locations(self) -> None:
        settings: list[tuple[str, str]] = devkit_build.settings_of(
            'GUI_FORMS_OWN_RUNTIME_SOURCE=C:/r/stxlib\nGUI_FORMS_OWN_RUNTIME_PREFIX=C:/r/own-runtime\n'
            'GUI_FORMS_LIBCXX_PREFIX=C:/r/libcxx\nCMAKE_TOOLCHAIN_FILE=C:/t/llvm22-windows-msvc.cmake\n')
        configure: list[str] = devkit_build.build_steps(self.options('windows-x64'), settings, display=True)[0].command
        self.assertIn('-DCMAKE_TOOLCHAIN_FILE=C:/t/llvm22-windows-msvc.cmake', configure)
        self.assertEqual(configure[configure.index('-DGUI_FORMS_MSVC_RUNTIME=OWN'):][:4],
                         ['-DGUI_FORMS_MSVC_RUNTIME=OWN', '-DGUI_FORMS_OWN_RUNTIME_SOURCE=C:/r/stxlib',
                          '-DGUI_FORMS_OWN_RUNTIME_PREFIX=C:/r/own-runtime', '-DGUI_FORMS_LIBCXX_PREFIX=C:/r/libcxx'])
        self.assertFalse([argument for argument in configure if argument.startswith('-DCMAKE_TOOLCHAIN_FILE=')
                          and argument != '-DCMAKE_TOOLCHAIN_FILE=C:/t/llvm22-windows-msvc.cmake'])
        # Elsewhere the toolchain has no runtime mode to choose.
        linux: list[str] = devkit_build.build_steps(self.options('linux-x64'), [], display=True)[0].command
        self.assertFalse([argument for argument in linux if argument.startswith('-DGUI_FORMS_MSVC_RUNTIME')])

    def test_windows_arm64_prepares_and_configures_as_windows_naming_its_target(self) -> None:
        steps: list[devkit_build.Step] = devkit_build.preparation(self.options('windows-arm64'))
        self.assertTrue([step for step in steps if step.what == 'restoring the Windows toolchain'])
        self.assertTrue([step for step in steps if step.what == 'restoring or building the own runtime'])
        settings: list[tuple[str, str]] = devkit_build.settings_of(
            'GUI_FORMS_OWN_RUNTIME_SOURCE=C:/r/stxlib\nCMAKE_TOOLCHAIN_FILE=C:/t/llvm22-windows-msvc.cmake\n')
        configure: list[str] = devkit_build.build_steps(self.options('windows-arm64'), settings, display=True)[0].command
        self.assertIn('-DGUI_FORMS_MSVC_RUNTIME=OWN', configure)
        self.assertIn('-DGUI_FORMS_WINDOWS_ARCH=arm64', configure)
        x64: list[str] = devkit_build.build_steps(self.options('windows-x64'), settings, display=True)[0].command
        self.assertFalse([argument for argument in x64 if argument.startswith('-DGUI_FORMS_WINDOWS_ARCH')])

    def test_a_consumer_configures_with_llvm22_and_the_guard_of_this_harness(self) -> None:
        steps: list[devkit_build.Step] = devkit_build.build_steps(self.options('linux-x64'), [], display=False)
        self.assertEqual(self.whats(steps), ['configuring', 'building', 'testing'])
        configure: list[str] = steps[0].command
        self.assertIn('-DCMAKE_TOOLCHAIN_FILE=' + devkit_build.TOOLCHAIN.as_posix(), configure)
        self.assertIn('-DGUI_FORMS_DEVKIT_HARNESS_ROOT=' + devkit_build.HARNESS_ROOT.as_posix(), configure)
        self.assertNotIn('-DGUI_FORMS_DEVKIT_ALLOW_FULL_BUILD=ON', configure)
        self.assertIn('-DGUI_FORMS_DEVKIT_ALLOW_FULL_BUILD=OFF', configure)
        self.assertEqual(configure[configure.index('-B') + 1], str(self.app / '.build' / 'native-linux-x64'))
        # Linux without a display runs the tests under xvfb-run.
        self.assertEqual(steps[2].command[:3], ['xvfb-run', '-a', 'ctest'])
        shown: list[devkit_build.Step] = devkit_build.build_steps(self.options('linux-x64'), [], display=True)
        self.assertEqual(shown[2].command[0], 'ctest')

    def test_configure_only_and_the_override_and_the_devkit_itself(self) -> None:
        steps: list[devkit_build.Step] = devkit_build.build_steps(
            self.options('macos-arm64', configure_only=True, allow_full_build=True), [], display=True)
        self.assertEqual(self.whats(steps), ['configuring'])
        self.assertIn('-DGUI_FORMS_DEVKIT_ALLOW_FULL_BUILD=ON', steps[0].command)
        devkit: devkit_build.Options = devkit_build.Options(app=devkit_build.HARNESS_ROOT.parent,
                                                            project=Path('p.toml'), platform='linux-x64', tests=False)
        own: list[devkit_build.Step] = devkit_build.build_steps(devkit, [], display=True)
        self.assertEqual(self.whats(own), ['configuring', 'building'])
        self.assertFalse([argument for argument in own[0].command if 'GUI_FORMS_DEVKIT_HARNESS_ROOT' in argument])

    def test_the_override_stamps_the_cache_it_filled_and_its_absence_clears_it(self) -> None:
        steps: list[devkit_build.Step] = devkit_build.build_steps(
            self.options('linux-x64', allow_full_build=True), [], display=True)
        self.assertEqual(self.whats(steps), ['configuring', 'building', 'stamping the workspace cache', 'testing'])
        self.assertEqual(Path(steps[2].command[2]).name, 'devkit_cache.py')
        self.assertEqual(steps[2].command[3:], ['stamp', '--workspace', str(self.app), '--platform', 'linux-x64',
                                                '--build-dir', str(self.app / '.build' / 'native-linux-x64')])
        plain: list[devkit_build.Step] = devkit_build.build_steps(self.options('linux-x64'), [], display=True)
        self.assertNotIn('stamping the workspace cache', self.whats(plain))
        # An earlier override does not stay in the CMake cache.
        self.assertIn('-DGUI_FORMS_DEVKIT_ALLOW_FULL_BUILD=OFF', plain[0].command)

    def test_a_shared_ccache_sets_the_switch_and_the_directory(self) -> None:
        shared: Path = self.app.parent / 'shared-ccache'
        step: devkit_build.Step = devkit_build.environment_step(self.options('linux-x64', shared_ccache=shared), [])
        self.assertIn('GUI_FORMS_DEVKIT_SHARED_CCACHE=' + shared.as_posix(), step.command)
        self.assertIn('CCACHE_DIR=' + shared.as_posix(), step.command)
        plain: devkit_build.Step = devkit_build.environment_step(self.options('linux-x64'), [])
        self.assertFalse([argument for argument in plain.command if argument.startswith('CCACHE_DIR=')])

    def test_the_shared_ccache_comes_from_the_option_else_the_environment(self) -> None:
        variable: str = 'GUI_FORMS_DEVKIT_SHARED_CCACHE'
        self.assertIsNone(devkit_build.shared_ccache(None, {}))
        self.assertEqual(devkit_build.shared_ccache(None, {variable: str(self.app.parent / 'env')}),
                         (self.app.parent / 'env').resolve())
        self.assertEqual(devkit_build.shared_ccache(self.app.parent / 'flag', {variable: '/env'}),
                         (self.app.parent / 'flag').resolve())

    def test_the_devkit_cache_is_restored_only_when_asked(self) -> None:
        asked: list[devkit_build.Step] = devkit_build.preparation(self.options('linux-x64', restore_devkit_cache=True))
        self.assertEqual(asked[-1].what, "restoring the devkit's cache")
        self.assertNotIn("restoring the devkit's cache", self.whats(devkit_build.preparation(self.options('linux-x64'))))

    def test_a_dry_run_prints_every_step(self) -> None:
        output: io.StringIO = io.StringIO()
        with contextlib.redirect_stdout(output):
            status: int = devkit_build.main(['--app', str(self.app), '--platform', 'windows-x64', '--dry-run'])
        self.assertEqual(status, 0)
        lines: list[str] = [line for line in output.getvalue().splitlines() if line.startswith('would run: ')]
        self.assertEqual(len(lines), 8, output.getvalue())
        # resolve, fetch, toolchain, own runtime, env, configure, build, test.
        self.assertIn(' env --platform windows-x64', lines[4])
        self.assertIn('CMAKE_TOOLCHAIN_FILE=', lines[4])
        self.assertTrue(lines[5].startswith('would run: cmake -S'))
        self.assertIn('llvm22-windows-msvc.cmake', lines[5])
        self.assertIn('-DGUI_FORMS_MSVC_RUNTIME=OWN', lines[5])
        self.assertFalse((self.app / '.ci').exists())

    def test_an_app_without_its_pin_or_project_is_refused(self) -> None:
        (self.app / devkit_build.DEVKIT_FILE).unlink()
        errors: io.StringIO = io.StringIO()
        with contextlib.redirect_stderr(errors):
            self.assertEqual(devkit_build.main(['--app', str(self.app), '--dry-run']), 1)
        self.assertIn('has no devkit.toml', errors.getvalue())
        (self.app / devkit_build.DEVKIT_FILE).write_text('\n', encoding='utf-8')
        (self.app / devkit_build.PROJECT_FILE).unlink()
        errors = io.StringIO()
        with contextlib.redirect_stderr(errors):
            self.assertEqual(devkit_build.main(['--app', str(self.app), '--dry-run']), 1)
        self.assertIn('No project file', errors.getvalue())


if __name__ == '__main__':
    unittest.main()
