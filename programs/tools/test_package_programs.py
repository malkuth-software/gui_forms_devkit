"""The program manifest validates, plans honestly, and names artifacts per platform."""
from __future__ import annotations

import copy
import dataclasses
import io
import json
import contextlib
import tempfile
import unittest
from unittest import mock
from pathlib import Path
from typing import Any

import package_programs as pp


def manifest_data() -> dict[str, Any]:
    return json.loads(pp.MANIFEST_PATH.read_text(encoding="utf-8"))


class ManifestTests(unittest.TestCase):
    def test_checked_in_manifest_validates(self) -> None:
        manifest = pp.load_manifest()
        ids = [program.id for program in manifest.programs]
        self.assertEqual(ids, ["controls", "graphics", "explore", "correspondence"])
        self.assertTrue(manifest.program("controls").enabled)
        self.assertTrue(manifest.program("graphics").enabled)
        self.assertTrue(manifest.program("explore").enabled)
        self.assertTrue(manifest.program("correspondence").enabled)
        self.assertEqual(manifest.program("controls").required_platforms, ("macos-arm64", "windows-x64"))
        self.assertEqual(manifest.program("controls").automation_flag, "--mcp-fcfs")
        self.assertIsNone(manifest.program("explore").automation_flag)
        self.assertIn("--product-only", manifest.program("explore").smoke["extra_arguments"])

    def test_manifest_names_the_built_outputs(self) -> None:
        controls = pp.load_manifest().program("controls")
        self.assertEqual(controls.platforms["macos-arm64"].bundle, "GUI.Forms Controls.app")
        self.assertEqual(controls.platforms["macos-arm64"].target, "gui_forms_controls_program")
        self.assertEqual(controls.platforms["windows-x64"].executable, "GUI.Forms Controls.exe")
        self.assertEqual(controls.platforms["windows-x64"].target, "gui_forms_controls_program_windows")
        self.assertFalse(controls.platforms["linux-x64"].planned)
        self.assertEqual(controls.platforms["linux-x64"].executable, "gui-forms-controls")
        graphics = pp.load_manifest().program("graphics")
        self.assertEqual(graphics.platforms["macos-arm64"].bundle, "GUI.Forms Graphics.app")
        self.assertEqual(graphics.platforms["windows-x64"].target, "gui_forms_graphics_program_windows")
        self.assertEqual(graphics.platforms["linux-arm64"].executable, "gui-forms-graphics")
        explore = pp.load_manifest().program("explore")
        self.assertEqual(explore.platforms["macos-arm64"].bundle, "File Manager Demoboard.app")
        self.assertEqual(explore.display_name, "GUI.Forms Explore (preview)")

    def test_font_notices_match_the_sdk_font_directory(self) -> None:
        manifest = pp.load_manifest()
        source = pp.sdk_source(manifest.fonts["source"][0], pp.DEFAULT_SDK)
        self.assertEqual(source, pp.DEFAULT_SDK / pp.SDK_FONTS_PATH)
        if not source.is_dir():
            self.skipTest("no SDK unpacked at " + str(pp.DEFAULT_SDK))
        for name in manifest.fonts["notices"] + manifest.fallback_font_names():
            self.assertTrue((source / name).is_file(), name)
        # Every licence the build's programs carry (GUI_FORMS_PROGRAM_FONT_NOTICES).
        for name in ("OFL-Arimo.txt", "OFL-Tinos.txt", "LICENSE-PortsmouthRapids.txt", "ATTRIBUTION.md"):
            self.assertIn(name, manifest.fonts["notices"])

    def test_fallback_notices_are_the_noto_licences_and_a_per_program_choice(self) -> None:
        manifest = pp.load_manifest()
        self.assertTrue(all(name.startswith("OFL-Noto") for name in manifest.fonts["fallback_notices"]))
        self.assertFalse(any("Noto" in name for name in manifest.fonts["notices"]))
        controls = manifest.program("controls")
        self.assertTrue(controls.fallback_fonts)
        self.assertIn("OFL-NotoEmoji.txt", manifest.font_notices(controls))
        without = dataclasses.replace(controls, fallback_fonts=False)
        self.assertEqual(manifest.font_notices(without), manifest.fonts["notices"])

    def test_a_package_carries_font_licences_and_no_face_file(self) -> None:
        manifest = pp.load_manifest()
        without = dataclasses.replace(manifest.program("controls"), fallback_fonts=False)
        with tempfile.TemporaryDirectory() as scratch:
            root = Path(scratch)
            fonts = root / "fonts"
            fonts.mkdir()
            # What a stale build copy or an old macOS bundle may still hold.
            (fonts / "NotoEmoji-Regular.ttf").write_bytes(b"face")
            (fonts / "Carlito-Regular.ttf").write_bytes(b"face")
            (fonts / "OFL-Noto.txt").write_text("licence", encoding="utf-8")
            sdk = root / "sdk"
            sdk_fonts = sdk / pp.SDK_FONTS_PATH
            sdk_fonts.mkdir(parents=True)
            for name in manifest.fonts["notices"] + manifest.fallback_font_names():
                (sdk_fonts / name).write_text("licence", encoding="utf-8")
            packager = pp.Packager(manifest, "windows-x64", root, "0.1.7", root, "abc", False, None, None, True,
                                   log=lambda *_: None, sdk=sdk)
            packager.copy_fonts(fonts, without)
            names = {path.name for path in fonts.iterdir()}
            self.assertEqual(names, set(manifest.font_notices(without)))
            packager.copy_fonts(fonts, manifest.program("controls"))
            names = {path.name for path in fonts.iterdir()}
            self.assertEqual(names, set(manifest.font_notices(manifest.program("controls"))))
            self.assertFalse(any(Path(name).suffix in pp.FACE_SUFFIXES for name in names))

    def test_notice_list_is_well_formed(self) -> None:
        data = json.loads(pp.LICENSES_PATH.read_text(encoding="utf-8"))
        # Names are package paths, so they are unique among the notices one platform ships.
        for platform in pp.PLATFORMS:
            names = [notice["name"] for notice in data["notices"]
                     if not notice.get("platforms") or platform in notice["platforms"]]
            self.assertEqual(len(names), len(set(names)), platform)
        # The stx checkout the $STX notices resolve from, when this host names one
        # (a build's fetched checkout is found by the packaging run itself).
        stx = pp.stx_source_directory(None, None)
        for notice in data["notices"]:
            source: str = notice["source"]
            if source.startswith(pp.STX_PREFIX + "/"):
                relative: str = source[len(pp.STX_PREFIX) + 1:]
                # Never a tree path: GUI.Forms holds no stx sources.
                self.assertFalse((pp.ROOT / relative).exists(), source)
                if stx is not None and not notice.get("optional"):
                    self.assertTrue((stx / relative).is_file(), source)
            # Any other $PREFIX source comes from a toolchain prefix given at packaging time.
            elif not notice.get("optional") and not source.startswith("$"):
                self.assertTrue((pp.ROOT / source).is_file(), source)

    def test_notices_come_from_the_sdk_or_this_tree(self) -> None:
        data = json.loads(pp.LICENSES_PATH.read_text(encoding="utf-8"))
        for notice in data["notices"]:
            source: str = notice["source"]
            # No GUI.Forms or stx checkout is read in the devkit.
            self.assertFalse(source.startswith(pp.STX_PREFIX + "/") or source.startswith(pp.STXLIB_PREFIX + "/"),
                             source)
            if not source.startswith("$"):
                self.assertTrue((pp.ROOT / source).is_file(), source)
        sources = [notice["source"] for notice in data["notices"]]
        self.assertIn("$GUI_FORMS_SDK/THIRD_PARTY_NOTICES.md", sources)
        self.assertIn("$GUI_FORMS_SDK/LICENSE", sources)

    def test_sdk_sources_resolve_under_the_sdk(self) -> None:
        sdk = Path("/sdk")
        self.assertEqual(pp.sdk_source("$GUI_FORMS_SDK/LICENSE", sdk), sdk / "share/licenses/GUIForms/LICENSE")
        self.assertEqual(pp.sdk_source("$GUI_FORMS_FONTS", sdk), sdk / "share/GUIForms/fonts")
        self.assertIsNone(pp.sdk_source("packaging/licenses/llvm/libcxx-LICENSE.TXT", sdk))
        self.assertIsNone(pp.sdk_source("$GUI_FORMS_SDKX/LICENSE", sdk))

    def test_a_package_takes_its_notices_from_the_sdk(self) -> None:
        manifest = pp.load_manifest()
        data = json.loads(pp.LICENSES_PATH.read_text(encoding="utf-8"))
        with tempfile.TemporaryDirectory() as scratch:
            root = Path(scratch)
            sdk = root / "sdk"
            for notice in data["notices"]:
                origin = pp.sdk_source(notice["source"], sdk)
                if origin is not None:
                    origin.parent.mkdir(parents=True, exist_ok=True)
                    origin.write_text(notice["source"], encoding="utf-8")
            packager = pp.Packager(manifest, "linux-x64", root, "0.1.7", root, "abc", False, None, None, True,
                                   log=lambda *_: None, sdk=sdk)
            licenses = root / "licenses"
            with self.assertRaisesRegex(RuntimeError, "configure the build again"):
                packager.copy_notices(licenses, "plain")
            (root / "package_parts").mkdir()
            (root / "package_parts" / "plain.txt").write_text("", encoding="utf-8")
            packager.copy_notices(licenses, "plain")
            self.assertEqual((licenses / "GUIForms.txt").read_text(encoding="utf-8"), "$GUI_FORMS_SDK/LICENSE")
            self.assertTrue((licenses / "LLVM" / "libunwind-LICENSE.TXT").is_file())
            # A part's notice ships with the programs whose build record lists
            # the part, named in their notices file, and with no other. No
            # program holds a part now, so the test makes one up.
            made_up = root / "made-up-LICENSE.txt"
            made_up.write_text("made up", encoding="utf-8")
            parted = [{"name": "made_up.txt", "source": str(made_up), "part": "made_up", "title": "A made-up part"}]
            with_part = root / "licenses.json"
            with_part.write_text(json.dumps({**data, "notices": data["notices"] + parted}), encoding="utf-8")
            (root / "package_parts" / "full.txt").write_text(
                "".join(notice["part"] + "\n" for notice in parted), encoding="utf-8")
            with mock.patch.object(pp, "LICENSES_PATH", with_part):
                packager.copy_notices(root / "full", "full")
            named = (root / "full" / pp.NOTICES_NAME).read_text(encoding="utf-8")
            for notice in parted:
                self.assertFalse((licenses / notice["name"]).exists(), notice["name"])
                self.assertTrue((root / "full" / notice["name"]).is_file(), notice["name"])
                self.assertIn("licenses/" + notice["name"], named)

    def test_stx_notices_resolve_from_the_build_checkout(self) -> None:
        # The variable would name a checkout ahead of the build's; this test reads the build's.
        with mock.patch.dict(pp.os.environ), tempfile.TemporaryDirectory() as temporary:
            pp.os.environ.pop("GUI_FORMS_STX_SOURCE_DIR", None)
            build = Path(temporary) / "build"
            (build / "_deps").mkdir(parents=True)
            self.assertIsNone(pp.stx_source_directory(build, None))
            local = Path(temporary) / "stx"
            (local / "stx_zlib").mkdir(parents=True)
            (local / "stx_zlib" / "CMakeLists.txt").write_text("", encoding="utf-8")
            (build / "CMakeCache.txt").write_text(
                pp.STX_OVERRIDE_VARIABLE + ":PATH=" + str(local) + "\n", encoding="utf-8")
            self.assertEqual(pp.stx_source_directory(build, None), local)
            self.assertEqual(pp.stx_source_directory(None, local), local)
            with self.assertRaisesRegex(RuntimeError, "not an stx checkout"):
                pp.stx_source_directory(None, build)

    def test_stx_notices_resolve_from_a_reused_package(self) -> None:
        with mock.patch.dict(pp.os.environ), tempfile.TemporaryDirectory() as temporary:
            pp.os.environ.pop("GUI_FORMS_STX_SOURCE_DIR", None)
            build = Path(temporary) / "build"
            build.mkdir()
            package = Path(temporary) / "stx-package"
            (build / "CMakeCache.txt").write_text(
                "GUI_FORMS_STX_PREFIX:PATH=\nGUI_FORMS_STX_PACKAGE_DIR:PATH=" + str(package) + "\n",
                encoding="utf-8")
            self.assertIsNone(pp.stx_source_directory(build, None))
            notices = package / "build" / "share" / "stx_text" / "notices"
            notices.mkdir(parents=True)
            self.assertEqual(pp.stx_source_directory(build, None), notices)

    def test_only_system_libraries_are_accepted(self) -> None:
        # One module: a program names no GUI.Forms, STXlib or bundled library
        # and no compiler runtime, whatever the platform's spelling.
        for name in ("libgui_forms_threading.so.0", "libgui_forms_application.dylib", "gui_forms_abi1.dll",
                     "libgui_drawing_raster.so", "gui_drawing_abi0.dll", "libstxlib_state.so",
                     "stxlib_state.dll", "@rpath/libstxlib_state.dylib", "libfreetype.so.6",
                     "libharfbuzz.so.0", "libc++.so.1", "libunwind.so.1", "libstdc++-6.dll",
                     "libwinpthread-1.dll", "C:\\build\\libgui_forms_threading.dll"):
            self.assertIsNotNone(pp.refused_dependency(name), name)
        for name in ("libc.so.6", "libm.so.6", "libX11.so.6", "libatk-1.0.so.0", "kernel32.dll",
                     "/usr/lib/libSystem.B.dylib", "/System/Library/Frameworks/AppKit.framework/Versions/C/AppKit",
                     "libc++.1.dylib"):
            self.assertIsNone(pp.refused_dependency(name), name)
        self.assertTrue(pp.windows_system_import("KERNEL32.dll"))
        self.assertTrue(pp.windows_system_import("api-ms-win-core-synch-l1-2-0.dll"))
        self.assertTrue(pp.windows_system_import("ucrtbase.dll"))
        # The own runtime (owner, 2026-11-24): the UCRT by name, never a
        # Microsoft C or C++ runtime DLL or the UCRT's forwarders.
        for name in ("api-ms-win-crt-runtime-l1-1-0.dll", "msvcrt.dll", "VCRUNTIME140.dll", "vcruntime140_1.dll",
                     "MSVCP140.dll", "ucrtbased.dll"):
            self.assertFalse(pp.windows_system_import(name), name)
            self.assertIsNotNone(pp.refused_dependency(name), name)
        self.assertFalse(pp.windows_system_import("gui_forms_abi1.dll"))
        # macOS bundles only the LLVM runtime dylibs, while the runtime tree has no archives.
        for name in ("libc++.1.dylib", "libc++abi.1.dylib", "libunwind.1.dylib"):
            self.assertIsNotNone(pp.MACOS_BUNDLED_RUNTIME.fullmatch(name), name)
        for name in ("libgui_forms_threading.dylib", "libstxlib_state.dylib", "libfoo.dylib"):
            self.assertIsNone(pp.MACOS_BUNDLED_RUNTIME.fullmatch(name), name)

    def test_linux_needed_libraries_are_read_from_readelf(self) -> None:
        readelf = (" 0x0000000000000001 (NEEDED)             Shared library: [libX11.so.6]\n"
                   " 0x0000000000000001 (NEEDED)             Shared library: [libc.so.6]\n"
                   " 0x0000000000000001 (NEEDED)             Shared library: [libX11.so.6]\n"
                   " 0x000000000000000e (SONAME)             Library soname: [libother.so.1]\n")
        self.assertEqual(pp.linux_needed_libraries(readelf), ["libX11.so.6", "libc.so.6"])
        self.assertEqual(pp.linux_needed_libraries(""), [])

    def test_windows_closure_refuses_a_non_system_import(self) -> None:
        packager = pp.Packager.__new__(pp.Packager)
        packager.log = lambda message: None
        packager.tool = lambda name: "objdump" if name == "objdump" else None
        with tempfile.TemporaryDirectory() as temporary:
            bundle = Path(temporary)
            executable = bundle / "Program.exe"
            executable.write_bytes(b"MZ")
            packager.run = lambda command, **options: "\tDLL Name: KERNEL32.dll\n\tDLL Name: USER32.dll\n"
            packager.windows_closure(bundle, executable)
            packager.run = lambda command, **options: "\tDLL Name: KERNEL32.dll\n\tDLL Name: gui_forms_abi1.dll\n"
            with self.assertRaisesRegex(RuntimeError, "one module"):
                packager.windows_closure(bundle, executable)
            packager.run = lambda command, **options: "\tDLL Name: somevendor.dll\n"
            with self.assertRaisesRegex(RuntimeError, "not a system DLL"):
                packager.windows_closure(bundle, executable)
            self.assertEqual(sorted(path.name for path in bundle.iterdir()), ["Program.exe"])

    def test_windows_runtime_imports_are_recognised(self) -> None:
        for name in ("libgcc_s_seh-1.dll", "libstdc++-6.dll", "LIBSTDC++-6.DLL", "libc++.dll", "libunwind.dll",
                     "libwinpthread-1.dll", "libgomp-1.dll"):
            self.assertIsNotNone(pp.WINDOWS_FORBIDDEN_RUNTIME_DLL.fullmatch(name), name)
        for name in ("gui_forms_abi1.dll", "kernel32.dll"):
            self.assertIsNone(pp.WINDOWS_FORBIDDEN_RUNTIME_DLL.fullmatch(name), name)

    def test_linux_runtime_dependencies_are_read_from_ldd_and_readelf(self) -> None:
        ldd = ("\tlinux-vdso.so.1 (0x00007ffd1c5f2000)\n"
               "\tlibgui_forms_threading.so => /build/libgui_forms_threading.so (0x00007f3a1c000000)\n"
               "\tlibc++.so.1 => /lib/x86_64-linux-gnu/libc++.so.1 (0x00007f3a1bc00000)\n"
               "\tlibc++abi.so.1 => /lib/x86_64-linux-gnu/libc++abi.so.1 (0x00007f3a1bb00000)\n"
               "\tlibunwind.so.1 => not found\n"
               "\tlibstdc++.so.6 => /lib/x86_64-linux-gnu/libstdc++.so.6 (0x00007f3a1b900000)\n"
               "\tlibm.so.6 => /lib/x86_64-linux-gnu/libm.so.6 (0x00007f3a1ba00000)\n"
               "\tlibc.so.6 => /lib/x86_64-linux-gnu/libc.so.6 (0x00007f3a1b800000)\n")
        self.assertEqual(pp.linux_runtime_dependencies(ldd),
                         ["libc++.so.1", "libc++abi.so.1", "libunwind.so.1"])
        readelf = (" 0x0000000000000001 (NEEDED)             Shared library: [libgui_forms_threading.so.0]\n"
                   " 0x0000000000000001 (NEEDED)             Shared library: [libc++abi.so.1]\n"
                   " 0x0000000000000001 (NEEDED)             Shared library: [libc.so.6]\n")
        self.assertEqual(pp.linux_runtime_dependencies(readelf), ["libc++abi.so.1"])
        # A statically linked program: neither tool names a runtime library.
        static = ("\tlinux-vdso.so.1 (0x00007ffd1c5f2000)\n"
                  "\tlibm.so.6 => /lib/x86_64-linux-gnu/libm.so.6 (0x00007f3a1ba00000)\n"
                  "\tlibc.so.6 => /lib/x86_64-linux-gnu/libc.so.6 (0x00007f3a1b800000)\n")
        self.assertEqual(pp.linux_runtime_dependencies(static), [])
        self.assertEqual(pp.linux_runtime_dependencies(""), [])
        for name in ("libc++.so.1", "libc++abi.so.1", "libunwind.so.1"):
            self.assertIsNotNone(pp.LINUX_LLVM_RUNTIME.fullmatch(name), name)
        for name in ("libstdc++.so.6", "libc.so.6", "libgui_forms_threading.so", "libc++.so"):
            self.assertIsNone(pp.LINUX_LLVM_RUNTIME.fullmatch(name), name)

    def test_linux_packages_carry_the_libcxx_notices(self) -> None:
        data = json.loads(pp.LICENSES_PATH.read_text(encoding="utf-8"))
        for platform in ("linux-x64", "linux-arm64"):
            names = [notice["name"] for notice in data["notices"]
                     if platform in notice.get("platforms", [])
                     and notice.get("component") in {"LLVM libc++ and libc++abi", "LLVM libunwind"}]
            self.assertEqual(names, ["LLVM/libcxx-LICENSE.TXT", "LLVM/libcxxabi-LICENSE.TXT",
                                     "LLVM/libunwind-LICENSE.TXT"], platform)
        for name in ("libcxx-LICENSE.TXT", "libcxxabi-LICENSE.TXT", "libunwind-LICENSE.TXT"):
            text = (pp.ROOT / "packaging/licenses/llvm" / name).read_text(encoding="utf-8")
            self.assertIn("Apache License", text)
            self.assertIsNone(pp.GPL_TITLE.search(text), name)

    def assert_rejected(self, mutate, pattern: str) -> None:
        data = manifest_data()
        mutate(data)
        with self.assertRaisesRegex(pp.ManifestError, pattern):
            pp.validate_manifest(data)

    def test_validation_rejects_structural_mistakes(self) -> None:
        self.assert_rejected(lambda d: d.__setitem__("schema", 2), "schema")
        self.assert_rejected(lambda d: d["programs"].append(copy.deepcopy(d["programs"][0])), "duplicate id")
        self.assert_rejected(lambda d: d["programs"][0].__setitem__("id", "Controls App"), "must match")
        self.assert_rejected(lambda d: d["programs"][0]["platforms"].__setitem__("freebsd-x64", {}), "unknown platform")
        self.assert_rejected(lambda d: d["programs"][0]["platforms"]["macos-arm64"].pop("bundle"), "bundle")
        self.assert_rejected(lambda d: d["programs"][0]["platforms"]["windows-x64"].__setitem__("executable", "Controls"), r"\.exe")
        self.assert_rejected(lambda d: d["programs"][0]["platforms"]["windows-x64"].__setitem__("fonts", "host"), "fonts must be")
        self.assert_rejected(lambda d: (d["programs"][0]["platforms"]["linux-x64"].__setitem__("planned", True), d["programs"][0].__setitem__("required_platforms", ["linux-x64"])), "planned")
        self.assert_rejected(lambda d: d["programs"][0].pop("automation_flag"), "automation_flag")
        self.assert_rejected(lambda d: d["programs"][0]["smoke"].__setitem__("mode", "pray"), "extra_arguments")
        self.assert_rejected(lambda d: d["programs"][0].__setitem__("enabled", "yes"), "enabled")
        self.assert_rejected(lambda d: d["programs"][0].pop("fallback_fonts"), "fallback_fonts")
        self.assert_rejected(lambda d: d["fonts"].pop("fallback_notices"), "fallback_notices")
        self.assert_rejected(lambda d: d["fonts"].__setitem__("files", ["Carlito-Regular.ttf"]), "not packaged")
        self.assert_rejected(lambda d: d["fonts"]["notices"].append("Carlito-Regular.ttf"), "names a face file")
        self.assert_rejected(lambda d: d["fonts"]["notices"].append("OFL-Noto.txt"), "also listed")


class ArtifactNameTests(unittest.TestCase):
    def test_names_follow_prefix_id_version_platform(self) -> None:
        manifest = pp.load_manifest()
        controls = manifest.program("controls")
        self.assertEqual(pp.artifact_names(manifest, controls, "0.1.7", "macos-arm64"),
                         {"archive": "gui-forms-controls-0.1.7-macos-arm64.zip", "installer": "gui-forms-controls-0.1.7-macos-arm64.pkg"})
        self.assertEqual(pp.artifact_names(manifest, controls, "0.1.7", "windows-x64")["installer"], "gui-forms-controls-0.1.7-windows-x64-setup.exe")
        linux = pp.artifact_names(manifest, manifest.program("explore"), "0.1.7", "linux-arm64")
        self.assertEqual(linux, {"archive": "gui-forms-explore-0.1.7-linux-arm64.tar.gz", "installer": "gui-forms-explore-0.1.7-linux-arm64.deb"})


class PlanTests(unittest.TestCase):
    def test_plan_packages_built_programs_and_skips_absent_ones(self) -> None:
        manifest = pp.load_manifest()
        with tempfile.TemporaryDirectory() as directory:
            build = Path(directory)
            (build / "GUI.Forms Controls.app/Contents/MacOS").mkdir(parents=True)
            plans = {plan.program.id: plan for plan in pp.make_plan(manifest, "macos-arm64", build)}
            self.assertTrue(plans["controls"].packages)
            self.assertEqual(plans["controls"].built, build / "GUI.Forms Controls.app")
            self.assertFalse(plans["explore"].packages)
            self.assertIn("not built", plans["explore"].reason)
            self.assertIn("gui_forms_file_manager_demoboard", plans["explore"].reason)
            self.assertFalse(plans["correspondence"].packages)
            self.assertIn("gui_forms_correspondence", plans["correspondence"].reason)

    def test_linux_planned_targets_are_skipped_with_a_note_not_an_error(self) -> None:
        data = manifest_data()
        data["programs"][0]["platforms"]["linux-x64"]["planned"] = True
        manifest = pp.validate_manifest(data)
        with tempfile.TemporaryDirectory() as directory:
            plans = pp.make_plan(manifest, "linux-x64", Path(directory))
            controls = next(plan for plan in plans if plan.program.id == "controls")
            self.assertFalse(controls.packages)
            self.assertIn("planned target", controls.reason)

    def test_executables_are_found_below_the_build_root(self) -> None:
        manifest = pp.load_manifest()
        with tempfile.TemporaryDirectory() as directory:
            build = Path(directory)
            (build / "demo").mkdir()
            (build / "demo/GUI.Forms Controls.exe").write_bytes(b"MZ")
            (build / "CMakeFiles/GUI.Forms Controls.exe").parent.mkdir(parents=True)
            plans = pp.make_plan(manifest, "windows-x64", build)
            controls = next(plan for plan in plans if plan.program.id == "controls")
            self.assertEqual(controls.built, build / "demo/GUI.Forms Controls.exe")

    def test_windows_arm64_packages_from_the_windows_x64_entry(self) -> None:
        manifest = pp.load_manifest()
        with tempfile.TemporaryDirectory() as directory:
            build = Path(directory)
            (build / "demo").mkdir()
            (build / "demo/GUI.Forms Controls.exe").write_bytes(b"MZ")
            plans = pp.make_plan(manifest, "windows-arm64", build)
            controls = next(plan for plan in plans if plan.program.id == "controls")
            self.assertEqual(controls.built, build / "demo/GUI.Forms Controls.exe")
            self.assertIs(controls.entry, manifest.program("controls").platforms["windows-x64"])
        self.assertEqual(pp.artifact_names(manifest, manifest.program("controls"), "0.1.7", "windows-arm64")["installer"],
                         "gui-forms-controls-0.1.7-windows-arm64-setup.exe")
        # No fallback for other platforms: a program without a Linux entry stays unpackaged there.
        self.assertIsNone(pp.ENTRY_FALLBACK.get("linux-arm64"))


class NoticeCheckTests(unittest.TestCase):
    """check_package_notices on a fixture package."""

    def make_package(self, root: Path) -> dict[str, Any]:
        (root / "licenses").mkdir()
        (root / "fonts").mkdir()
        lines = ["| Example | 1.0 | MIT | all | `licenses/Example.txt` | x |", "`fonts/OFL-Example.txt`"]
        (root / "licenses" / pp.NOTICES_NAME).write_text("\n".join(lines) + "\n", encoding="utf-8")
        (root / "licenses" / "Example.txt").write_text("MIT License\n", encoding="utf-8")
        (root / "fonts" / "OFL-Example.txt").write_text("SIL Open Font License\n", encoding="utf-8")
        licenses = {"notices": [{"name": "Example.txt", "source": "x", "component": "Example"}]}
        return licenses

    def test_a_covered_package_passes(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            licenses = self.make_package(root)
            pp.check_package_notices(root, "windows-x64", licenses, ["OFL-Example.txt"])

    def test_the_sdk_notices_name_every_component(self) -> None:
        notices = pp.DEFAULT_SDK / pp.SDK_NOTICES_PATH / pp.NOTICES_NAME
        if not notices.is_file():
            self.skipTest("no SDK unpacked at " + str(pp.DEFAULT_SDK))
        text = notices.read_text(encoding="utf-8")
        self.assertIsNone(pp.GPL_TITLE.search(text))
        data = json.loads(pp.LICENSES_PATH.read_text(encoding="utf-8"))
        for notice in data["notices"]:
            if notice.get("component"):
                self.assertIn(f"| {notice['component']} |", text, notice["component"])

    def test_each_defect_is_refused(self) -> None:
        cases = (
            ("unnamed licence", "not named"),
            ("missing row", "has no row"),
            ("gpl text", "General Public License text"),
            ("gpl name", "whose name says GPL"),
        )
        for case, message in cases:
            with tempfile.TemporaryDirectory() as temporary:
                root = Path(temporary)
                licenses = self.make_package(root)
                notices = root / "licenses" / pp.NOTICES_NAME
                text = notices.read_text(encoding="utf-8")
                if case == "unnamed licence":
                    (root / "licenses" / "Other.txt").write_text("BSD\n", encoding="utf-8")
                elif case == "missing row":
                    licenses["notices"].append({"name": "Absent.txt", "source": "y", "component": "Absent"})
                elif case == "gpl text":
                    (root / "README.txt").write_text("GNU GENERAL PUBLIC LICENSE\nVersion 2, June 1991\n",
                                                     encoding="utf-8")
                else:
                    (root / "licenses" / "GPLv2.TXT").write_text("text\n", encoding="utf-8")
                    notices.write_text(text + "`licenses/GPLv2.TXT`\n", encoding="utf-8")
                with self.assertRaisesRegex(RuntimeError, message, msg=case):
                    pp.check_package_notices(root, "windows-x64", licenses, ["OFL-Example.txt"])


class StagingTests(unittest.TestCase):
    def test_placeholder_icon_is_a_png(self) -> None:
        data = pp.placeholder_png(8)
        self.assertTrue(data.startswith(b"\x89PNG\r\n\x1a\n"))
        self.assertIn(b"IHDR", data)
        self.assertTrue(data.endswith(b"IEND\xaeB`\x82"))

    def test_sums_file_lists_each_artifact(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            out = Path(directory)
            (out / "b.zip").write_bytes(b"b")
            (out / "a.pkg").write_bytes(b"a")
            text = pp.write_sums(out, [out / "b.zip", out / "a.pkg"]).read_text()
            self.assertEqual([line.split("  ")[1] for line in text.splitlines()], ["a.pkg", "b.zip"])
            self.assertEqual(len(text.splitlines()[0].split("  ")[0]), 64)

    def test_nsis_script_fills_every_placeholder(self) -> None:
        manifest = pp.load_manifest()
        controls = manifest.program("controls")
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            bundle = root / "GUI.Forms Controls"
            (bundle / "fonts").mkdir(parents=True)
            (bundle / "GUI.Forms Controls.exe").write_bytes(b"MZ")
            (bundle / "fonts/OFL-Carlito.txt").write_bytes(b"licence")
            packager = pp.Packager(manifest, "windows-x64", root, "0.1.7", root, "abc", False, None, None, True, log=lambda *_: None)
            script = root / "installer.nsi"
            packager.write_nsis_script(bundle, controls, controls.platforms["windows-x64"], root / "setup.exe", script)
            text = script.read_text()
            self.assertNotRegex(text.split("\n", 1)[1], r"@[A-Z0-9_]+@")
            self.assertIn('InstallDir "$LOCALAPPDATA\\Rainstar\\GUI.Forms\\controls"', text)
            self.assertIn('WriteRegStr HKCU "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\RainstarGUIForms-controls" "DisplayName" "GUI.Forms Controls"', text)
            self.assertIn('Delete "$INSTDIR\\fonts\\OFL-Carlito.txt"', text)
            self.assertIn('RMDir "$INSTDIR\\fonts"', text)
            self.assertIn('VIProductVersion "0.1.7.0"', text)
            self.assertIn('RequestExecutionLevel user', text)
            # Windows field report D8: the empty vendor folders go with the
            # last program, and Apps & features gets an icon and a size.
            self.assertIn('RMDir "$LOCALAPPDATA\\Rainstar\\GUI.Forms"\n  RMDir "$LOCALAPPDATA\\Rainstar"', text)
            self.assertNotIn('RMDir "$LOCALAPPDATA"', text)
            self.assertIn('"DisplayIcon" \'$\\"$INSTDIR\\GUI.Forms Controls.exe$\\",0\'', text)
            self.assertIn('"EstimatedSize" 1', text)
            self.assertIn('"$INSTDIR\\GUI.Forms Controls.exe" ""', text)

    def test_explore_shortcut_starts_the_product(self) -> None:
        # Windows field report D7: the installed Explore started the
        # developer harness; its shortcut passes --product-only.
        manifest = pp.load_manifest()
        explore = manifest.program("explore")
        self.assertEqual(explore.launch_arguments, ("--product-only",))
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            entry = explore.platforms["windows-x64"]
            bundle = root / explore.display_name
            bundle.mkdir()
            (bundle / entry.executable).write_bytes(b"MZ")
            packager = pp.Packager(manifest, "windows-x64", root, "0.1.7", root, "abc", False, None, None, True, log=lambda *_: None)
            script = root / "installer.nsi"
            packager.write_nsis_script(bundle, explore, entry, root / "setup.exe", script)
            self.assertIn(f'"$INSTDIR\\{entry.executable}" "--product-only"', script.read_text())

    def test_launch_arguments_are_plain_flags(self) -> None:
        data = manifest_data()
        data["programs"][0]["launch_arguments"] = ["--page basics"]
        with self.assertRaises(pp.ManifestError):
            pp.validate_manifest(data)


class DryRunTests(unittest.TestCase):
    def test_dry_run_prints_a_plan_without_tools_or_files(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            build = Path(directory) / "build"
            (build / "GUI.Forms Controls.app/Contents/MacOS").mkdir(parents=True)
            out = Path(directory) / "dist"
            buffer = io.StringIO()
            with contextlib.redirect_stdout(buffer):
                status = pp.main(["--platform", "macos-arm64", "--build-dir", str(build), "--version", "0.1.7",
                                  "--out", str(out), "--dry-run"])
            text = buffer.getvalue()
            self.assertEqual(status, 0)
            self.assertFalse(out.exists())
            self.assertIn("[dry run]", text)
            self.assertIn("gui-forms-controls-0.1.7-macos-arm64.zip", text)
            self.assertIn("org.rainstar.guiforms.controls", text)
            self.assertIn("skipped: not built", text)
            self.assertIn("GUI.Forms Correspondence [correspondence]: skipped: not built", text)

    def test_version_must_be_canonical(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            with self.assertRaises(ValueError), contextlib.redirect_stdout(io.StringIO()):
                pp.main(["--platform", "linux-x64", "--build-dir", directory, "--version", "1.0", "--out", directory, "--dry-run"])


if __name__ == "__main__":
    unittest.main()
