# gui_forms_devkit

The GUI.Forms companion ecosystem, built in lockstep with GUI.Forms: the
devkit harness that GUI.Forms applications build with, Pocket Reference, and
the demonstrator views and programs. MIT; see `LICENSE` and
`THIRD_PARTY_NOTICES.md`.

Build GUI.Forms applications here: the devkit fetches a prebuilt GUI.Forms
SDK and builds only your code; GUI.Forms itself is never compiled.

**Documentation.** The user guide is in [`docs/`](docs/index.md) (MkDocs,
published on Read the Docs from `.readthedocs.yaml`): installing, what the
devkit provides, using it with a product, the lockstep and release flow,
troubleshooting, and a reference of every command and option. The GUI.Forms
API itself is in the [GUI.Forms guide](https://gui-forms.readthedocs.io/en/latest/user/index.html).

## Quick start

You need Git, Python 3.11 or later, CMake 3.25 or later, Ninja and ccache.
On macOS and Linux you also need LLVM 22.1.8 (clang) on `PATH`; on Linux the
X11 and accessibility development libraries too
([Installing](docs/installing.md) lists them). On Windows you need Git for
Windows, whose Git Bash runs the bootstrap; the build restores the LLVM
toolchain itself (with Python 3.14).

```sh
git clone https://github.com/malkuth-software/gui_forms_devkit
sh gui_forms_devkit/harness/bootstrap.sh new-app hello_forms --license mit
cd hello_forms
python3 build.py --jobs 4
open .build/native-macos-arm64/hello_forms.app     # Linux: .build/native-linux-x64/hello_forms
```

On Windows (PowerShell):

```powershell
git clone https://github.com/malkuth-software/gui_forms_devkit
powershell -File gui_forms_devkit\harness\bootstrap.ps1 new-app hello_forms --license mit
cd hello_forms
python build.py --jobs 4
.build\native-windows-x64\hello_forms.exe
```

`new-app` makes the app from the devkit's template in a new directory,
pins GUI.Forms (`devkit.toml`) and the devkit (`harness.lock`), copies the
devkit into it at `.devkit/` and makes the first commit with `git init`. It
pushes nothing and adds no remote. `build.py` resolves the GUI.Forms pin to
one green build, downloads and checks its SDK, sets up the toolchain and the
C++ runtime (the first build on macOS and Linux builds the runtime once,
which takes several minutes), configures with CMake and Ninja behind the
build guard, builds and runs the tests. `python3 build.py check` runs the
checks for house style, lifetime rules and retained mode.

The checks cover only the mechanical part of the style: read
[`HOUSE_STYLE.md`](HOUSE_STYLE.md) (in an app, `.devkit/HOUSE_STYLE.md`)
before writing code. It is a verbatim copy of the canonical text in the
notes repository; `python3 -B harness/harness/sync_house_style.py` refreshes
it.

[Using it with a product](docs/using-with-a-product.md) covers the rest:
moving to newer GUI.Forms builds (`--resolve`, `--floor`, `--revision`),
moving the devkit pin (`lock.py bump`), IDEs, the Windows own runtime and
adopting the devkit in an existing product.

### Pocket Reference and the demonstrators

The devkit builds its own programs the same way, as a consumer of itself:

```sh
sh gui_forms_devkit/harness/bootstrap.sh --workspace gui_forms_devkit --project gui_forms_devkit
```

Pocket Reference is then at
`gui_forms_devkit/.build/native-<platform>/pocket_reference/` and the other
programs under `programs/` beside it. Prebuilt downloads are attached to
each [release](https://github.com/malkuth-software/gui_forms_devkit/releases).

## Layout

```text
devkit.toml          the GUI.Forms pin: major 1, floor 1.0.6 plus minimum_revision, channel main
harness/             the devkit harness (see harness/README.md)
pocket_reference/    Pocket Reference, with its history
views/<id>/          demonstrator views, one static library each
mockups/             mockups gui-forms-mockup lists: .form, .fixture, .theme.css
programs/            host mains, labs, the File Manager demoboard, packaging
tests/               the program suites that moved from gui_forms_tests
docs/, mkdocs.yml    the user guide (Read the Docs: .readthedocs.yaml)
```

## Relation to template_harness

`harness/` is a copy of template_harness's consumer-facing parts plus the
tools for building against the prebuilt SDK (`harness/README.md` lists what
was kept, added and dropped). template_harness stays the library tier's
harness (stx, STXlib, gui_forms, gui_forms_tests), with exact pins; neither
repository depends on the other. For the harness side of a product (project
files, `harness.lock`, CI, the checkpoint workflow), read template_harness's
own documentation.

## Mockups

`gui-forms-mockup` (programs/host/<os>/mockup_main.*, views/mockup_factory)
shows a form document, its fixture data and its theme sheet at once, with
no build, and shows them again each time one is saved. A mockup is files:
add `mockups/<name>.form` (and, if it wants them, `<name>.fixture` and
`<name>.theme.css`) and it is listed. GUI.Forms' `docs/user/mockups.md`
describes the fixture format and the library API (`FormMockup`).

```text
gui-forms-mockup                          the catalogue: every .form under mockups/
gui-forms-mockup --interface=claim_form   opens one by name
gui-forms-mockup path/to/my.form [--fixture f] [--sheet s.theme.css]
gui-forms-mockup --screenshots out/       writes out/<name>.png for each, then exits
```

- A refused file is shown in the window with its file, line, column and
  code; the last good mockup stays on screen.
- The Theme menu switches the base (windows-professional by default,
  gui-forms), the mockup's sheet on or off, or a familiar theme; the Scheme
  menu the system's, light or dark colour scheme. `--base`, `--no-sheet`,
  `--familiar-theme` and `--scheme` choose them at start.
- Declared handlers (`on-click="save_claim"`) and bound commands record
  each time they run: the status line, a JSON line on standard output, and
  over MCP (`--mcp-shared` or `--mcp-fcfs`) the tools `mockup_list`, `mockup_open`,
  `mockup_reload`, `mockup_check` and `mockup_events`.
- `--mockups <dir>` (or `$GUI_FORMS_MOCKUPS`, else `./mockups`) lists
  another folder. `python3 -B programs/tools/check_mockups.py` checks the
  checked-in mockups' XML, sources and stable IDs without a build.

## The pin

`devkit.toml` names the GUI.Forms major and the oldest 1.x whose API the
devkit uses. A build takes the newest green GUI.Forms build in that range:
the newest `build-<sha>` pre-release carrying every platform's SDK and cache
(or, on the stable channel, the newest `v1.*` release). GUI.Forms refuses
breaking changes within a major, so the devkit evolves with it without a
pin bump; raise `minimum` when the devkit starts using newer API.

GUI.Forms also gains API without a version bump. Then raise
`minimum_revision` in the commit that first uses it, to the first GUI.Forms
commit carrying it (a full sha): every resolution takes only that commit or
its descendants, and the cache proof's previous row (R-1) is skipped, with a
notice naming the floor, when no green build before R qualifies.

## Where the histories came from

| Path | Source | History |
|---|---|---|
| root | new | this repository's own |
| `pocket_reference/` | malkuth-software/pocket_reference main 3328697, relicensed to MIT (936bcb5) | all 13 commits plus the relicence, merged with `--allow-unrelated-histories` |
| `programs/`, `views/` | malkuth-software/gui_forms main 8b920c0f2 (1.0.3) | the 308 commits touching the moving paths (filter-repo `--path` then `--path-rename`), merged the same way |
| `harness/` | template_harness, see `harness/README.md` | none: a plain copy |

## What came from gui_forms

| gui_forms path | Here |
|---|---|
| `demo/{code_zoom,correspondence,data_workbench,process_control,touch_start}/` | `views/<id>/` |
| `demo/program_options.hpp`, `gallery_staging.hpp`, `gallery_headless_capture.hpp` | `programs/shell/` |
| `demo/*_lab.{cpp,hpp}` (nine labs), `demo/visual_inspector_poll.hpp` | `programs/labs/` |
| `src/host/{macos,windows,linux}/*_main.*` except `windows/menu_probe_main.cpp` | `programs/host/<os>/` |
| `file_manager_demoboard/` | `programs/file_manager_demoboard/` |
| `packaging/{programs.json,deb_control.in,linux_desktop.in,windows_installer.nsi.in}` | `programs/packaging/` (moved) |
| `packaging/licenses.json`, `packaging/licenses/` | `programs/packaging/` (copied: the SDK and the STXlib package read them too) |
| `tools/{package_programs,smoke_package,test_package_programs}.py` | `programs/tools/` |
| `tools/{publication_version,check_mcp_launch}.py` | `programs/tools/` (copied: the package and smoke tools import them) |

Kept in gui_forms, against the first cut of the design, because the
installed `GalleryModel` component or its `Lab` and `DemoControls`
dependencies build them (CMakeLists.txt, `gui_forms_gallery_model`):
`demo/gallery.cpp`, `gallery.hpp`, `gallery_instrument.*`, `gallery_parts.*`,
`gallery_assets.hpp`, `gallery.form`, `gallery_form_pages.form`,
`demo/composites/`, `demo/themes/{gallery,industrial,gost_paints}`,
`demo/lab_controls/` and `lab/`. `windows/menu_probe_main.cpp` stays too: it
is gui_forms_tests' menu probe, not a program.

## Building the programs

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

Pocket Reference's pages come from GUI.Forms' reference docs of exactly the
resolved build. The SDK does not ship them yet, so pass
`-DPOCKET_REFERENCE_DOCS=<GUI.Forms checkout at the resolved revision>` (CI
makes a sparse checkout at `.sdk/gui-forms-docs`); without it Pocket
Reference builds without its reference pack.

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

### Cross builds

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

## Local commands

Anyone can run these from a devkit checkout; none needs in-house access.

```sh
sh harness/bootstrap.sh new-app paint_box ~/apps/paint_box   # a new app, git init, never pushed
cd ~/apps/paint_box && python3 build.py --jobs 4              # resolve, fetch, build, test
sh harness/bootstrap.sh own-runtime --workspace DIR           # Windows: the own runtime and its toolchain file
sh harness/bootstrap.sh --workspace DIR --project gui_forms_devkit   # this devkit, built as a consumer
```

`harness/harness/devkit_build.py --app .` builds this devkit the same way
(`--project harness/projects/gui_forms_devkit.toml --restore-devkit-cache`).

## CI

| Workflow | When | What |
|---|---|---|
| `lockstep.yml` | `repository_dispatch` `gui-forms-advanced` from GUI.Forms (and Run workflow) | builds everything against exactly that GUI.Forms build, packages and smoke-launches it, runs the cache proof; on success publishes the packages and the devkit cache into the pre-release `gf-<GUI.Forms sha>` and prunes to the five newest; on failure opens one issue |
| `cache-proof.yml` | every lockstep run, nightly, Run workflow | the devkit against GUI.Forms R, R-1, the newest stable and (weekly) the floor, with the devkit cache of the previous lockstep run: at least 99% of the computed expected hits for R and R-1; GUI.Forms itself at R from its own cache: at least 98% |
| `pull-request.yml` | pull requests, pushes to main | harness, packaging and Pocket Reference tool tests, strict checks, a build against the newest green build the lockstep has cached (`resolve --cached`) and (pull requests) the floor's |
| `release.yml` | tag `v<x.y.z>` (Run workflow: a draft) | Pocket Reference and the programs as per-platform downloads with `SHA256SUMS.txt` and the GUI.Forms build they were made on; no harness or cache |
| `docs.yml` | changes to `docs/`, `mkdocs.yml`, `.readthedocs.yaml` | `mkdocs build --strict`, as Read the Docs builds the guide |

`build.yml` is the one build all of them call (`.github/actions/devkit-setup`
sets up the toolchain and compile environment).

## Checks

```sh
python3 -B -m unittest discover -s harness/harness -p "test_*.py"
python3 -B -m unittest discover -s programs/tools -p "test_*.py"
python3 -B -m unittest discover -s pocket_reference/tools -p "test_*.py"
python3 -B harness/harness/run_checks.py --profile strict views programs
python3 -B programs/tools/check_mockups.py
```
