# What's in the box

A devkit checkout holds the harness, the app template, the programs and the
CI that keeps them in lockstep with GUI.Forms.

```text
devkit.toml          the GUI.Forms pin: major, floor (minimum, minimum_revision), channel, platforms
CMakeLists.txt       the devkit's own build: views, programs, Pocket Reference and their tests
HOUSE_STYLE.md       the house programming style, a verbatim copy of the canonical text
harness/             the devkit harness: tools, app template, example app, project files
pocket_reference/    Pocket Reference, the book of GUI.Forms as a desktop program and agent tools
views/<id>/          demonstrator views, one static library each
programs/            host mains, labs, the File Manager demoboard (Explore), packaging tools
mockups/             mockups gui-forms-mockup lists: .form, .fixture, .theme.css
tests/               the program test suites (ctest)
docs/, mkdocs.yml    this guide
```

## The harness

`harness/` is what consumers build with. The commands you use directly:

| Command | What it does |
|---|---|
| `harness/bootstrap.sh new-app` (`harness/harness/new_local_app.py`) | makes a new app from the template, with its own pinned copy of the devkit, a first commit and no remote |
| `build.py` in an app (`harness/templates/app/build.py`) | finds the devkit and runs the build or the checks for that app |
| `harness/harness/devkit_build.py` | resolve, fetch, toolchain and runtime, build environment, configure (with the build guard), build and test |
| `harness/bootstrap.sh --workspace DIR --project NAME` (`harness/harness/bootstrap.py`) | sets up a workspace for one product: its checkout, toolchain, caches and a smoke build |
| `harness/bootstrap.sh own-runtime` (`harness/harness/own_runtime_local.py`) | Windows: restores or builds GUI.Forms' own C++ runtime and prints the toolchain file to configure with |
| `harness/harness/resolve_gui_forms.py` | turns `devkit.toml`'s pin into one green GUI.Forms build and unpacks its SDK at `.sdk/gui-forms-sdk` |
| `harness/harness/restore_local.py` | restores the published toolchain, compiler cache and C++ runtime, and writes the build environment |
| `harness/harness/run_checks.py` | the source checks, by profile (below) |
| `harness/harness/lock.py` | shows, checks out or bumps an app's `harness.lock` (the devkit commit it builds with) |
| `harness/harness/sync_house_style.py` | refreshes `HOUSE_STYLE.md` from the canonical copy, or checks it (`--check`) |

The other modules under `harness/harness/` are what those commands import,
plus the tools a consumer's own CI can reuse: `ci_cache.py` (save and
restore a ccache), `compiler_identity.py` (cache keys),
`install_linux_ci_packages.sh` (a CI runner's Ubuntu packages),
`publish_cache.py` and `prune_cache_releases.py` (publishing a compiler
cache as release assets), `prepare_build.py` (a project's prepare commands
in CI) and `audit_macos_minimum.py` (macOS binaries against the deployment
minimum). `harness/README.md` lists what was kept from template_harness, what
was dropped and why.

### The build guard

`harness/harness/build_guard.py` and `harness/harness/cmake/DevkitBuildGuard.cmake`
check a build when its configure ends and again before the first compile.
A build that would compile GUI.Forms, or would not use the prebuilt SDK and
the restored compiler cache, stops with:

```text
devkit build guard: likely misconfiguration preventing efficient incremental building.
```

Each finding below that line is tagged with its kind (`sdk`, `sdk-path`,
`sources`, `compiler`, `launcher`, `ccache`, `locale`, `runtime`,
`hit-rate`) and says how to fix it. A missing C++ runtime is only a
warning. [Troubleshooting](troubleshooting.md#the-build-guard-stopped-the-build)
covers each finding.

### The checks

`run_checks.py` runs the checks of a profile over the paths you give it:

- **consumer** (the default): the retained-mode review
  (`check_retained_mode.py`), which reports layout requested from paint,
  text flowed on every arrange and the other ways a control stops being
  retained. Every GUI.Forms app benefits from it.
- **strict**: consumer, plus the house style (`check_house_style.py`) and the
  lifetime rules (`check_lifetime_rules.py`). The devkit's own code and the
  in-house apps use it; it is opt-in for everyone else.

The checks cover only the mechanical part of the style. Read
`HOUSE_STYLE.md` before writing code; in an app it is at
`.devkit/HOUSE_STYLE.md`.

### The app template and the example app

`harness/templates/app/` is what `new-app` renders, and
`harness/example_app/` is the same app checked in, built against the
prebuilt SDK. A new app holds:

| Path | What |
|---|---|
| `src/`, `tests/` | a greeter form and its entry point, the form's test, and the interaction test, which holds hover and drag to no layout work |
| `CMakeLists.txt`, `build.py` | the build against the prebuilt SDK, with the build guard |
| `devkit.toml` | the GUI.Forms pin (major and floor) and the checks' profile |
| `harness.toml`, `harness.lock` | the project file the devkit's tools read, and the devkit commit the app uses |
| `test_build.py` | the tests of `build.py` itself |
| `AGENTS.md`, `CLAUDE.md` | the rules for building on GUI.Forms, for you and for any coding agent you work with |
| `LICENSE`, `THIRD_PARTY_NOTICES.md` | the licence you chose with `--license`, and GUI.Forms' notices |

The reference custom control, GUI.Forms' `LinkPage`, is not copied into
the app. It is the retained control to copy when you write your own, and
the SDK installs its sources at
`.sdk/gui-forms-sdk/share/GUIForms/reference/link_page/`
(`GUIForms_REFERENCE_DIR` in CMake). The interaction test compiles it from
there, and a configure against an SDK without it stops and says to resolve
a newer build.

`harness/templates/` also holds the in-house parts (agents, CI, notes and
desk templates) that `harness/new_app.sh` uses for the in-house tier;
`new-app` leaves them out. `harness/docs/adopting.md` and
`harness/docs/new_app.md` are template_harness's guides to those, copied
with the harness.

## Pocket Reference

`pocket_reference/` is the book of GUI.Forms as a desktop program: the user
guide, how GUI.Forms works, the API reference, the STXC proof, STXlib's
pages when given, building, development and the release notes. It reads one
file, `reference.pack`, made at build time from the docs of exactly the
GUI.Forms build it links (the whole book from a checkout; an SDK ships only
the API pages). Each control's page shows the control as GUI.Forms draws it.

Every page, section and symbol has one address: a dotted path
(`gui.forms.guide.painting-and-damage.the-frame`) or a C++ qualified name
(`gui_forms::LiveSurface::try_acquire_write`). A person browses the
contents or types in the search field: names show as they type, Enter gives
the full results in labelled groups, each hit with its place, a snippet and
why it matched; an address goes straight to its place. An agent calls four
read-only tools over the program's MCP: `reference_outline`,
`reference_read` (bounded by a byte budget), `reference_search` and
`reference_symbol`, each replying in tab-separated rows that name the
content's generation and end `ok` or `error`. Its **Mockups** menu opens the
exhibits, the mockups and the devkit's showcase views, and **View >
Showcase** shows them in the window beside a list.
`pocket_reference/README.md` describes the search, the tools, its command
line (`--list-interfaces`, `--interface=<id>`, `--screenshots <dir>`) and how
the text is made and tested.

Its three speed mockups (`market-board`, `card-stream` and `tile-sweep`, in
`pocket_reference/src/mockups/`) are worked examples of animation and live
content: each runs its moving part on a threaded sub-surface, steps on the
sub-surface's own UI timer and damages only what changed. The strip
across their top (`frame_meter.hpp`, `frame_meter.cpp`) is the example to
copy for a program that draws its own pixels on the window's thread: its
bar is a `LiveSurface` the program writes, placed by a small control
(`MeterBar`) and stepped by the surface's `LiveSurfacePacer`
(`connect_ready`), with no timer. The pacer posts the next step once the
window has shown the last frame, the step moves the marker by the display
time the pacer names, and a paused, hidden or occluded meter holds no
wake. GUI.Forms'
[Animation and live content](https://gui-forms.readthedocs.io/en/latest/user/animation-and-live-content.html)
page explains the patterns.

## The demonstrator programs

`programs/CMakeLists.txt` builds each program from a host main
(`programs/host/<os>/`) and a model: a view under `views/`, a lab under
`programs/labs/`, or a GUI.Forms SDK component.

| Program | Model | Linux |
|---|---|---|
| GUI.Forms Controls (the stock controls) | `GUIForms::GalleryControls` (SDK) | `gui-forms-controls` |
| GUI.Forms Graphics (3D, LCD panes, instruments, live surfaces, plots) | `GUIForms::GalleryGraphics` (SDK) | `gui-forms-graphics` |
| GUI.Forms Process Control | `views/process_control` | `gui-forms-process-control` |
| GUI.Forms Data Workbench | `views/data_workbench` | `gui-forms-data-workbench` |
| GUI.Forms Mockup | `views/mockup_factory` | `gui-forms-mockup` |
| GUI.Forms Touch Start | `views/touch_start` | `gui-forms-touch-start` |
| GUI.Forms Code Zoom | `views/code_zoom` | `gui-forms-code-zoom` |
| GUI.Forms Correspondence | `views/correspondence` | `gui-forms-correspondence` |
| GUI.Forms Compositor Lab | `programs/labs/compositor_lab` | `gui-forms-compositor-lab` |
| File Manager Demoboard (Explore) | `programs/file_manager_demoboard` | `gui-forms-explore` |
| VSync + Waterfall, Visual Inspector, Layered Material Fidelity, Custom Chrome, Typography + Scale, Responsive Tracks, Connected Controls and Physical Seam + Proximity labs | `programs/labs/<lab>` | macOS and Windows only |

Every program links `GUIForms::Application` and takes the shared command
line in `programs/shell/program_options.hpp` (`--smoke-test`, `--capture`,
`--size` and the MCP options, among others; see the [Reference](reference.md#program-command-line)).
`programs/packaging/programs.json` names the programs that are packaged
for download: GUI.Forms Controls, GUI.Forms Graphics, Explore and
Correspondence.

## Mockups and gui-forms-mockup

`gui-forms-mockup` (`views/mockup_factory`, `programs/host/<os>/mockup_main.*`)
shows a form document, its fixture data and its theme sheet at once, with
no build, and shows them again each time one is saved. A mockup is files:
add `mockups/<name>.form` (and, if it wants them, `<name>.fixture` and
`<name>.theme.css`) and it is listed. The checked-in mockups are
`claim_form`, `registry_browser` and `settings_dialog`.
`programs/tools/check_mockups.py` checks the mockups' XML, bindings and IDs
without a build. GUI.Forms' [Mockups](https://gui-forms.readthedocs.io/en/latest/user/mockups.html)
page describes the fixture format and the library API (`FormMockup`).

While it runs:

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
- 
## Packaging and the program tests

`programs/tools/package_programs.py` packages the built programs for one
platform (macOS: a zipped `.app` and a `pkg`; Windows: a zip and an NSIS
installer; Linux: a `tar.gz` and a Debian package) with `SHA256SUMS.txt` and
a `packages-<platform>.json` receipt. `programs/tools/smoke_package.py`
extracts and launches each package with `--smoke-test` and checks it serves
MCP (`check_mcp_launch.py`). `pocket_reference/tools/package.py` packages
Pocket Reference.

`tests/` holds the program suites that moved from gui_forms_tests: the
labs, the demonstrators, Correspondence, the File Manager demoboard and the
shared command line. `tests/README.md` lists them. They build with the
devkit (`GUI_FORMS_DEVKIT_BUILD_TESTS`, on by default) and run with `ctest`.

## CI

| Workflow | What |
|---|---|
| `lockstep.yml` | builds, packages, smoke-launches and proves the devkit against each GUI.Forms advance, then publishes into `gf-<GUI.Forms sha>` |
| `gui-forms-head.yml` | builds the devkit against any GUI.Forms commit by hand; for a `checkpoint/*` branch it publishes like the lockstep |
| `publish-devkit-cache.yml` | the publish and prune jobs the lockstep and a checkpoint build share |
| `cache-proof.yml` | proves the compiler caches keep hitting as GUI.Forms advances |
| `pull-request.yml` | tests and checks every pull request and push to main |
| `release.yml` | the devkit's own release of the programs |
| `build.yml` | the one build the others call, per platform |
| `docs.yml` | builds this guide when it changes |

[The lockstep and releases](lockstep-and-releases.md) explains them.
