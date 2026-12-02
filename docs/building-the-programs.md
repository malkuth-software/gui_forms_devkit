# Building the programs by hand

[Build the devkit itself](using-with-a-product.md#build-the-devkit-itself)
gives the usual commands. This page lists what they do, step by step, and
how a cross build works.

`harness/harness/devkit_build.py --app . --project
harness/projects/gui_forms_devkit.toml --restore-devkit-cache` does all of
this in one command. By hand, as `.github/workflows/build.yml` does it:

```sh
export HARNESS_PROJECT=$PWD/harness/projects/gui_forms_devkit.toml HARNESS_WORKSPACE=$PWD HARNESS_ENV_PREFIX=GUI_FORMS_DEVKIT
python3 -B harness/harness/resolve_gui_forms.py resolve
python3 -B harness/harness/resolve_gui_forms.py fetch --platform macos-arm64
python3 -B harness/harness/restore_local.py runtime --platform macos-arm64
python3 -B harness/harness/restore_local.py env --platform macos-arm64 && . .ci/local-build-env.sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE=harness/harness/cmake/llvm22.cmake
cmake --build build
python3 -B programs/tools/package_programs.py --platform macos-arm64 --build-dir build --version 1.0.0 --out dist
```

`fetch` restores the build's C++ runtime (`gui-forms-runtime-<platform>`)
when it publishes one, and unpacks its SDK at `.sdk/gui-forms-sdk`;
`restore_local.py runtime` verifies that runtime, or builds one when none
verifies (macOS and Linux; Windows builds on GUI.Forms' own runtime, through
the `windows-own-runtime` action or `bootstrap.sh own-runtime`); and
`restore_local.py env` writes the build environment the build guard expects.

Pocket Reference needs GUI.Forms' reference docs of the resolved build:
see [Build the devkit itself](using-with-a-product.md#build-the-devkit-itself).

`programs/CMakeLists.txt` builds each program under its GUI.Forms target and
output name (`gui_forms_gallery`, `gui_forms_gallery_windows`,
`gui_forms_gallery_linux`, ...), so `programs/packaging/programs.json` and the
package and smoke tools are unchanged. Every program links
`GUIForms::Application` and its model: the Gallery `GUIForms::GalleryModel`,
a demonstrator its view (`views/`), a lab `programs/labs/<lab>.cpp`, Explore
the demoboard's model over `GUIForms::Lab`. The faces' notices come from the
SDK's `share/GUIForms/fonts`, as does the packager's (`--sdk`, default
`.sdk/gui-forms-sdk`).

The programs used two private GUI.Forms headers (a thread starter and a file
writer); `programs/shell/program_support.hpp` rebuilds them on STXlib and the
standard library, so nothing here includes a `src/` header. The Code Zoom
view shows one of this repository's files
(`GUI_FORMS_DEVKIT_CODE_ZOOM_SOURCE`, default `views/code_zoom/code_sheet.cpp`)
where GUI.Forms showed one of its own.

## Cross builds

A cross build (Windows x64 configured on a Mac, for example) cannot run the
programs it compiles. The build runs three kinds of program while it builds:
the SDK's form compiler (Pocket Reference's forms), `pocket-reference-figures`
and `pocket-reference-pack`. A cross build takes each from a native build of
the same commits instead. Set `GUI_FORMS_HOST_TOOLS_DIR` to the devkit's
native build tree. Every native configure writes
`<build>/gui_forms_host_tools.cmake`, which names the native SDK's form
compiler and the two tools. The mechanism is the SDK's
`GUIFormsHostTools.cmake` (gui_forms `cmake/HostTools.cmake`). A tool the
build needs and that folder lacks stops the configure.
