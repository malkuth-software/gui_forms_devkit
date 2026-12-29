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
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE=harness/harness/cmake/llvm.cmake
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
output name (`gui_forms_correspondence`,
`gui_forms_correspondence_windows`, `gui_forms_correspondence_linux`, ...),
which `programs/packaging/programs.json` and the package and smoke tools
name. The two Gallery programs share one main per host. Every program links
`GUIForms::Application` and its model: GUI.Forms Controls
`GUIForms::GalleryControls`, GUI.Forms Graphics `GUIForms::GalleryGraphics`,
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

## Comparing Gallery themes

**GUI.Theme** is the default. Switch between **Depth** and **Color** on
the current page. Depth has a fixed blue palette and uses gold for active
tools on the royal blue ribbon. Color offers presets, the system accent
and a custom swatch. Type a six-digit colour in the editor and press Enter.
**Perceptual depth** shows the resolved colours and lightness values.

Use `--familiar-theme gui-prototype` for the original stock controls.
Use `--theme-base gui-prototype` to keep the Gallery's project sheet
over that same compatibility base. GUI.Theme includes the project
sheet in both launch and interactive mode.

These commands run from the macOS build directory. The Gallery programs
on Windows and Linux take the same options.

```sh
controls='programs/GUI.Forms Controls.app/Contents/MacOS/GUI.Forms Controls'
"$controls" --page ranges-and-progress --familiar-theme gui-prototype
"$controls" --page ranges-and-progress --theme-base gui-prototype
"$controls" --page control-spectrum --familiar-theme gui-theme --appearance depth --scheme light
"$controls" --page value-editors --familiar-theme gui-theme --appearance color --accent '#DC376A'
"$controls" --page theme-settings --familiar-theme gui-theme --show-diagnostics
```

An explicit `--accent` with `gui-theme` implies Color. Combining it with
`--appearance depth` is an error. These options affect only this run.
Use `--show-diagnostics` or **Show layout outlines** to see the allocated
bounds without changing the control tree.

Configure the devkit with `-DGUI_FORMS_DEVKIT_REVIEW_THEMES=ON` for a
review copy of GUI.Forms Controls that opens Control spectrum in light
GUI.Theme with Depth. Ordinary builds keep their usual startup page and default theme.

### Pages that exercise the theme

The program supplies a control and its state; the theme paints it. Review
treatments on ordinary controls, so the result carries to other programs.
Switch Depth and Color with an input selected, and read the palette roles of
the running theme on **Perceptual depth**.

| Page | What to try |
|---|---|
| **Control spectrum** | Compare the ordinary button, default action and accent action. The default casts a deeper shadow. Only the button designated as default handles the dialog's Enter action. |
| **Guided tasks** | Compare the wizard with the standalone step indicator. A check marks a completed step, the progress fill marks the current number, and the remaining numbers use the unfilled track. Click a completed step on either indicator to go back. |

The composed pages show the theme over whole program surfaces. They are in
Pocket Reference's Showcase (**View > Showcase**), in its own theme.

| Showcase page | What to try |
|---|---|
| **Open file** | Hover over the ends of the scrollbar. Each arrow gains a face on approach. Filter by type and check that the selection still reaches across the wide list. |
| **Playback desk** | Select Bass and point to Drums. Bass retains its background while Drums gets the hover treatment. Move out of the list to clear it. |
| **Snapshot studio** | Press Help on Home and on View. Each tab gives a different hint. Change the selected tool. Tab and Shift+Tab follow the available commands with a single focus ring. Click the active tab to fold the ribbon, then press Down to open its temporary command plane. Escape dismisses an open command menu before the plane. |
| **Mail desk** | Change folders while editing a reply. Each conversation retains its own draft. Inspect the inner shade of the text fields. |
| **Picture properties** | Drag the scale marker. Its position changes while its face stays fixed. Toggle Favourite and check that the light cap stays distinct from the blue track. |
| **Editor preferences** | Try a larger body size, wrap long lines, then revert. The sample retains the text you typed. |

The [debugging page](https://gui-forms.readthedocs.io/en/latest/user/debugging.html#redraws-the-invalidation-overlay)
gives the shortcut for the live-redraw overlay.
