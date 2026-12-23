# Reference

Every command here is a script in the devkit; the path after each heading
is its source, and its docstring or header comment is the full contract.
Paths are relative to a devkit checkout (in an app, `.devkit/`). Platforms
are `macos-arm64`, `windows-x64`, `linux-x64` and `linux-arm64`. Run the
Python tools with Python 3.11 or later; `-B` keeps them from writing
`__pycache__`.

## Local commands

### bootstrap.sh and bootstrap.ps1

`harness/bootstrap.sh`, `harness/bootstrap.ps1`

```text
sh harness/bootstrap.sh new-app NAME [DIR] [options]      runs harness/harness/new_local_app.py
sh harness/bootstrap.sh own-runtime [options]             runs harness/harness/own_runtime_local.py
sh harness/bootstrap.sh --workspace DIR --project NAME [options]   runs harness/harness/bootstrap.py
```

`bootstrap.sh` finds a Python of 3.11 or later (`$HARNESS_PYTHON`, else
`python3`, `python`, `py -3`) and passes every argument on.
`bootstrap.ps1` runs `bootstrap.sh` with Git Bash, passing every argument
through.

### new-app

`harness/harness/new_local_app.py`

```text
sh harness/bootstrap.sh new-app NAME [DIR] [--title TITLE] [--namespace NS]
    [--license mit|proprietary|polyform-noncommercial|none] [--licensor HOLDER]
    [--repository OWNER/NAME] [--strict] [--no-devkit-clone] [--dry-run]
```

| Option | Meaning |
|---|---|
| `NAME` | the app's name in snake case (`paint_box`) |
| `DIR` | where to make it, missing or empty (default `./NAME`) |
| `--title` | the window title and display name (default: from `NAME`) |
| `--namespace` | the C++ namespace (default: `NAME`) |
| `--license` | the licence file to add (default `none`) |
| `--licensor` | the copyright holder (default: your `git config user.name`) |
| `--repository` | `owner/name` for the project file (default `local/NAME`) |
| `--strict` | check at the strict profile instead of consumer |
| `--no-devkit-clone` | leave the `.devkit/` checkout to `build.py`, which clones it from GitHub |
| `--dry-run` | print what it would write; change nothing |

### build.py

`harness/templates/app/build.py` (in every app)

```text
python3 build.py [--devkit DIR] [devkit_build.py options]
python3 build.py check [--devkit DIR] [--profile consumer|strict]
```

Without `check`, every option goes to `devkit_build.py` with `--app` set to
the app. `check` runs `run_checks.py` over `src`, `tests` and `reference`
at `--profile`, else `devkit.toml`'s `[checks] profile`, else `consumer`.
The devkit is `--devkit DIR`, else `$GUI_FORMS_DEVKIT_DIR`, else a harness
the app sits in, else `../template_harness`, else `.devkit/` at the
`harness.lock` commit.

### devkit_build.py

`harness/harness/devkit_build.py`

```text
python3 -B harness/harness/devkit_build.py [--app DIR] [--project FILE] [--platform P]
    [--resolve] [--floor | --revision SHA] [--restore-devkit-cache]
    [--configure-only] [--no-tests] [--jobs N] [--build-dir DIR]
    [--allow-full-build] [--shared-ccache DIR] [--dry-run]
```

| Option | Meaning |
|---|---|
| `--app` | the app's checkout and workspace (default: the current directory) |
| `--project` | the project file (default `DIR/harness.toml`) |
| `--platform` | the target platform (default: the host's) |
| `--resolve` | resolve GUI.Forms again (the newest green build) |
| `--floor` | resolve the build at the pin's minimum |
| `--revision SHA` | resolve that GUI.Forms commit's build |
| `--restore-devkit-cache` | restore the devkit's own compiler cache (the devkit's smoke build) |
| `--configure-only` | stop after configuring |
| `--no-tests` | build, but do not run `ctest` |
| `--jobs N` | parallel build jobs (default 4) |
| `--build-dir DIR` | the build directory (default `DIR/.build/native-<platform>`) |
| `--allow-full-build` | build even when the build guard objects, then stamp the cache it filled as the expected cache of the SDK's revision ([no published cache](troubleshooting.md#no-published-cache-for-the-revision-you-build)) |
| `--shared-ccache DIR` | one compiler cache directory shared by workspaces, in place of the workspace's `.ccache` (default `$GUI_FORMS_DEVKIT_SHARED_CCACHE`; [shared cache](troubleshooting.md#one-compiler-cache-for-several-workspaces)) |
| `--dry-run` | print every step; change nothing |

### bootstrap (workspaces)

`harness/harness/bootstrap.py`

```text
sh harness/bootstrap.sh --workspace DIR (--project NAME | --project-file PATH)
    [--in-house] [--dry-run] [--platform P] [--no-restore] [--no-smoke] [--github-base URL]
```

| Option | Meaning |
|---|---|
| `--workspace` | the workspace directory (required) |
| `--project` | `harness/projects/<NAME>.toml` in the devkit |
| `--project-file` | a project file elsewhere, instead of `--project` |
| `--in-house` | also clone the in-house notes and projects repositories |
| `--platform` | the platform (default: the host's) |
| `--no-restore` | skip the toolchain, cache and runtime restore |
| `--no-smoke` | skip the project's smoke build |
| `--github-base` | replaces `https://github.com` (tests) |
| `--dry-run` | print every step; change nothing |

### own-runtime (Windows)

`harness/harness/own_runtime_local.py`

```text
sh harness/bootstrap.sh own-runtime [--workspace DIR] [--jobs N] [--github-base URL] [--dry-run] [--allow-cross]
```

Restores or builds GUI.Forms' own runtime for the resolved build, prints
its `NAME=VALUE` settings and `CMAKE_TOOLCHAIN_FILE=...`, and records them
in `.ci/windows-own-runtime.json`. Run it in a workspace where `resolve`
and `fetch` have run (after a first build). `--allow-cross` lets it run on
a host other than Windows.

### resolve_gui_forms.py

`harness/harness/resolve_gui_forms.py`

```text
python3 -B harness/harness/resolve_gui_forms.py resolve [--devkit FILE] [--workspace DIR]
    [--channel main|stable] [--revision SHA | --before SHA | --floor | --cached]
    [--ignore-revision-floor] [--devkit-repository R] [--dry-run]
python3 -B harness/harness/resolve_gui_forms.py fetch --platform P [--workspace DIR] [--dry-run]
```

| Option | Meaning |
|---|---|
| `--devkit` | the pin file (default: the devkit's `devkit.toml`) |
| `--workspace` | where `.ci/` and `.sdk/` go (default: the devkit checkout) |
| `--channel` | override the pin's channel |
| `--revision SHA` | that commit's build exactly |
| `--before SHA` | the newest candidate older than that commit's build |
| `--floor` | the newest build whose version is exactly `minimum` |
| `--cached` | prefer the newest build the devkit's lockstep published a cache for |
| `--ignore-revision-floor` | drop `minimum_revision` (the version floor still holds) |
| `--devkit-repository` | where to look for `gf-` caches (default `$GITHUB_REPOSITORY` or the devkit) |

`resolve` writes `.ci/gui_forms-resolved.json` and exits 3 when no build
qualifies, 1 on other failures. `fetch` unpacks the SDK at
`.sdk/gui-forms-sdk` and restores the build's runtime asset when there is
one.

### restore_local.py

`harness/harness/restore_local.py`

```text
python3 -B harness/harness/restore_local.py toolchain|cache|runtime|env --platform P [--dry-run]
    [--revision SHA] [--set NAME=VALUE ...]
```

| Command | What |
|---|---|
| `toolchain` | Windows: the pinned official LLVM, CMake, Ninja and ccache archives under `.toolchain/windows-<arch>-<digest>/` (`windows_toolchain.json`); Linux: prints the package installation (needs sudo; not run); macOS: verifies the runtime or prints how to build it |
| `cache` | the newest compiler cache published for the project; `--revision SHA` takes that commit's |
| `runtime` | macOS and Linux: verifies a restored C++ runtime under `.build/toolchain/`, else builds one with clang 22.1 |
| `env` | writes the build environment to `.ci/local-build-env.json`, `.sh` and `.ps1`; each `--set NAME=VALUE` adds one variable |

It works on the project named by `HARNESS_PROJECT` in the workspace named
by `HARNESS_WORKSPACE`, as `bootstrap.py` and `devkit_build.py` set them.

### run_checks.py

`harness/harness/run_checks.py`

```text
python3 -B harness/harness/run_checks.py [--profile consumer|strict] PATH [PATH ...]
```

The profile is `--profile`, else `$GUI_FORMS_DEVKIT_CHECKS`, else
`consumer`. Every check of the profile runs; the exit status is 1 when any
failed and 2 for a usage error.

### lock.py

`harness/harness/lock.py`

```text
python3 -B harness/harness/lock.py [--lock PATH] [--github-base URL] show
python3 -B harness/harness/lock.py [--lock PATH] [--github-base URL] checkout DIR
python3 -B harness/harness/lock.py [--lock PATH] [--github-base URL] bump [--to REF]
```

`show` prints the pinned repository and commit; `checkout` makes `DIR`
that commit, refusing a checkout with uncommitted changes; `bump` moves the
pin to `REF`'s commit (default `main`). `--lock` defaults to `harness.lock`
in the current directory.

### sync_house_style.py

`harness/harness/sync_house_style.py`

```text
python3 -B harness/harness/sync_house_style.py           refresh HOUSE_STYLE.md from the canonical copy
python3 -B harness/harness/sync_house_style.py --check   exit 1 when the copy has drifted
```

### check_mockups.py

`programs/tools/check_mockups.py`

```text
python3 -B programs/tools/check_mockups.py [MOCKUPS_DIR]
```

Checks every `.form` (with its `.fixture` and `.theme.css`) under the
directory (default `mockups/`): well-formed XML in the form and fixture
namespaces, unique `id`s, bindings that name a source, fixture names used
once. Exit 0 when every mockup passes.

## Packaging

### package_programs.py

`programs/tools/package_programs.py`

```text
python3 -B programs/tools/package_programs.py --build-dir DIR --version X.Y.Z --out DIR
    [--platform P] [--manifest FILE] [--revision SHA] [--runtime DIR] [--runtime-dir DIR]
    [--stx-source DIR] [--sdk DIR] [--no-installer] [--dry-run]
```

Packages each enabled program in `programs/packaging/programs.json`.
`--runtime` is the macOS LLVM runtime prefix (default
`$GUI_FORMS_LLVM_RUNTIME`), `--runtime-dir` (Windows, optional) a toolchain
`bin` directory whose prefix supplies `$MSYS_PREFIX` notices (none are listed
with the own runtime), `--sdk` the SDK whose notices ship (default `.sdk/gui-forms-sdk`),
`--no-installer` writes archives only.

### smoke_package.py

`programs/tools/smoke_package.py`

```text
python3 -B programs/tools/smoke_package.py --dist DIR [--platform P] [--install]
    [--timeout SECONDS] [--receipt FILE] [--dry-run]
```

Extracts each package, launches it with `--smoke-test` and checks its MCP
with `check_mcp_launch.py`. `--install` also applies each installer and
launches the installed copy. Results go to `<dist>/smoke-<platform>.json`.

### check_mcp_launch.py

`programs/tools/check_mcp_launch.py`

```text
python3 -B programs/tools/check_mcp_launch.py PROGRAM [PROGRAM ...] [--timeout 60]
```

### Pocket Reference's package.py

`pocket_reference/tools/package.py`

```text
python3 -B pocket_reference/tools/package.py --build DIR --toolkit SDK_DIR
    [--runtime DIR] [--version X.Y.Z] [--output DIR]
```

## CI tools

These run in the devkit's workflows; a consumer's CI can use them the same
way.

| Command | Source | What |
|---|---|---|
| `devkit_cache.py pack --workspace W --platform P --build-dir B --revision SHA --compiler PATH` | `harness/harness/devkit_cache.py` | packs the devkit's compiler cache with its manifest and dependency record |
| `devkit_cache.py stamp --workspace W --platform P --build-dir B` | same | after a full local build, records the workspace's cache as the expected cache of the SDK's revision (`devkit_build.py --allow-full-build` runs it) |
| `devkit_cache.py restore --workspace W --platform P [--repository R] [--tag TAG \| --revision SHA]` | same | restores the devkit cache of a `gf-` release |
| `devkit_cache.py expect --workspace W --row ROW` | same | the cache proof's computed expected hits |
| `devkit_cache.py prove --workspace W --platform P --row ROW --stats FILE [--gui-forms LABEL]` | same | the cache proof's verdict for a row |
| `publish_cache.py --platform P [--tag TAG] [--inputs FILE] [--asset FILE ...]` | `harness/harness/publish_cache.py` | publishes one platform's cache and assets into a pre-release |
| `prune_cache_releases.py [--repo R] [--keep N] [--pinned FILE] [--tag-prefix P] [--apply]` | `harness/harness/prune_cache_releases.py` | lists, and with `--apply` deletes, cache pre-releases nothing pins |

## Program command line

`programs/shell/program_options.hpp` (every demonstrator program)

| Option | Meaning |
|---|---|
| `--smoke-test` | run normally, close once a frame has been presented, print `GUI.Forms window smoke passed` and exit 0 (1 when no frame came within ten seconds) |
| `--capture PATH` | write the first full presented frame as PNG to `PATH`, print a JSON line and close |
| `--headless` | the Gallery programs (GUI.Forms Controls and GUI.Forms Graphics), Process Control and Touch Start draw offscreen for `--capture` |
| `--size WxH` | create the window at this logical size |
| `--scale FACTOR` | recorded as a hint only |
| `--page ID` | a Gallery program opens on this page, one of its own |
| `--theme-base gui-theme\|gui-forms\|windows-professional` | the Gallery's theme base: GUI.Theme by default; `gui-forms` (also `gui-prototype`) and `windows-professional` are compatibility bases |
| `--scheme light\|dark` | the Gallery's colour scheme |
| `--familiar-theme ID` | the Gallery runs in a built-in theme by ID: `gui-theme`, or a compatibility ID |
| `--appearance depth\|color`, `--accent #RRGGBB` | GUI.Theme's treatment for this run; an accent implies Color |
| `--show-diagnostics` | outline each control's layout bounds |
| `--reveal ID`, `--open-menu ID[/ITEM]`, `--check ID` | the Gallery's capture staging |
| `--backdrop LIST` | the compositor lab's window backdrop |
| `--mcp`, `--mcp-shared`, `--mcp-fcfs`, `--mcp-socket`, `--mcp-appearance-review`, `--mcp-script FILE`, `--mcp-help [TOPIC]` | the library's automation (MCP) options |
| `--theme NAME`, `--export-themes [FOLDER]` | the library's user-theme options |

GUI.Forms' [MCP tools](https://gui-forms.readthedocs.io/en/latest/user/mcp-tools.html)
and [Talk to a running program](https://gui-forms.readthedocs.io/en/latest/user/talk-to-a-program.html)
pages describe the MCP options.

### gui-forms-mockup

`views/mockup_factory/mockup_program.hpp`

```text
gui-forms-mockup [FILE.form] [--fixture FILE] [--sheet FILE.theme.css] [--mockups DIR]
    [--interface=NAME] [--screenshots DIR] [--base gui-forms|windows-professional]
    [--familiar-theme ID] [--no-sheet] [--scheme light|dark] [--size WxH] [--smoke-test]
    [--mcp-shared|--mcp-fcfs|--mcp] [--mcp-script FILE] [--theme ...]
```

- A form named on the command line opens with its fixture and sheet (the
  given ones, else the siblings that exist).
- Otherwise the catalogue is every `.form` under `--mockups`, else
  `$GUI_FORMS_MOCKUPS`, else `./mockups`, else the devkit's own `mockups/`;
  `--interface=NAME` opens one.
- `--screenshots DIR` writes `DIR/<name>.png` for each listed mockup,
  windowless, and exits 0 when every one was written.
- The theme is `--base` (`windows-professional` unless given) with the
  mockup's sheet unless `--no-sheet`, or a `--familiar-theme`.
- Over MCP (`--mcp-shared` or `--mcp-fcfs`) it serves `mockup_list`,
  `mockup_open`, `mockup_reload`, `mockup_check` and `mockup_events`.

## Environment variables

| Variable | Read by | Meaning |
|---|---|---|
| `HARNESS_PYTHON` | `bootstrap.sh` | the Python to run the harness with |
| `GUI_FORMS_DEVKIT_DIR` | `build.py` | the devkit checkout to use |
| `GUI_FORMS_DEVKIT_GITHUB` | `build.py` | replaces `https://github.com` when cloning `.devkit/` |
| `GUI_FORMS_DEVKIT_ALLOW_FULL_BUILD` | the build guard | `1` builds even when the guard objects |
| `GUI_FORMS_DEVKIT_SHARED_CCACHE` | `devkit_build.py`, the build guard | an absolute directory: the compiler cache every workspace that sets it shares; the guard then expects `CCACHE_DIR` to name it |
| `GUI_FORMS_DEVKIT_CHECKS` | `run_checks.py` | the default check profile |
| `HARNESS_PROJECT`, `HARNESS_WORKSPACE` | the harness tools | the project file and workspace (set by `bootstrap.py` and `devkit_build.py`) |
| `HARNESS_LLVM_RUNTIME` (`<HARNESS_ENV_PREFIX>_LLVM_RUNTIME` when `HARNESS_ENV_PREFIX` is set) | `llvm.cmake` | the C++ runtime prefix on macOS and Linux; `.ci/local-build-env.sh` sets it. On macOS a prefix with the static archives gives a program that needs no bundled runtime ([Run it on another Mac](using-with-a-product.md#run-it-on-another-mac)) |
| `GUI_FORMS_MOCKUPS` | `gui-forms-mockup` | the mockups folder |

## CMake options (the devkit's own build)

`CMakeLists.txt`, `views/CMakeLists.txt`, `pocket_reference/CMakeLists.txt`,
`harness/harness/cmake/DevkitBuildGuard.cmake` (the guard's options hold in
an app too)

| Option | Default | Meaning |
|---|---|---|
| `GUI_FORMS_DEVKIT_BUILD_PROGRAMS` | `ON` | build the programs (`programs/`) |
| `GUI_FORMS_DEVKIT_BUILD_POCKET_REFERENCE` | `ON` | build Pocket Reference |
| `GUI_FORMS_DEVKIT_BUILD_TESTS` | `ON` | build the program suites (`tests/programs_tests.cmake`) |
| `GUI_FORMS_DEVKIT_ALLOW_FULL_BUILD` | `OFF` | build even when the build guard objects |
| `GUI_FORMS_DEVKIT_WORKSPACE` | the source directory | the workspace root, which holds `.sdk/gui-forms-sdk`, `.ccache` and the cache manifest |
| `GUI_FORMS_DEVKIT_SDK` | `<workspace>/.sdk/gui-forms-sdk` | the GUI.Forms SDK the build guard puts first on the package path; name another to [build against an SDK you built](using-with-a-product.md#build-against-an-sdk-you-built) |
| `GUI_FORMS_DEVKIT_CODE_ZOOM_SOURCE` | `views/code_zoom/code_sheet.cpp` | the file Code Zoom shows |
| `POCKET_REFERENCE_DOCS` | the SDK's docs when it ships them | a GUI.Forms checkout of the same build, for Pocket Reference's pages |
| `POCKET_REFERENCE_COMMIT` | empty | the GUI.Forms commit the docs must match |

## What a workspace holds

| Path | Written by | What |
|---|---|---|
| `.ci/gui_forms-resolved.json` | `resolve_gui_forms.py resolve` | the GUI.Forms build this workspace builds against |
| `.sdk/gui-forms-sdk/` | `resolve_gui_forms.py fetch` | the prebuilt SDK, at a fixed path |
| `.ci/local-build-env.sh`, `.ps1`, `.json` | `restore_local.py env` | the build environment |
| `.build/native-<platform>/` | `devkit_build.py` | the build directory |
| `.build/toolchain/` | `restore_local.py runtime` | the macOS and Linux C++ runtime |
| `.toolchain/` | `restore_local.py toolchain`, `.github/actions/windows-tools` | the pinned Windows tools (LLVM, CMake, Ninja, ccache) |
| `.ccache/` | the build, `restore_local.py cache`, `devkit_cache.py restore` | the compiler cache (unused with a shared cache directory) |
| `.devkit/` | `new-app`, `build.py` | the app's pinned devkit checkout |

The app template's `.gitignore` ignores every one.
