# Using it with a product

This page takes an app from nothing to a running window, then covers
keeping it current. Commands are shown for macOS and Linux; on Windows run
the same scripts through `powershell -File ...\bootstrap.ps1` and use
`python` for `python3`.

## Make an app

From the directory holding your devkit checkout:

```sh
sh gui_forms_devkit/harness/bootstrap.sh new-app hello_forms --license mit
```

```powershell
powershell -File gui_forms_devkit\harness\bootstrap.ps1 new-app hello_forms --license mit
```

`new-app` (`harness/harness/new_local_app.py`):

1. derives the app's names from the snake-case name you give (`hello_forms`),
   refusing reserved names and names starting with `gui`;
2. renders the app template into `./hello_forms`, or the directory you name
   after the app's name, which must be missing or empty;
3. pins GUI.Forms in the app's `devkit.toml` at the devkit's major and floor,
   and pins the devkit itself in `harness.lock` at your checkout's current
   commit;
4. clones your devkit checkout into the app's `.devkit/` at that commit
   (ignored by the app's `.gitignore`), so the first build needs no network
   for the devkit;
5. runs `git init` on `main` and makes the first commit. It adds no remote
   and pushes nothing.

Options: `--title` (the window title), `--namespace` (the C++ namespace),
`--license` (`mit`, `proprietary`, `polyform-noncommercial` or `none`, the
default), `--licensor` (default: your `git config user.name`),
`--repository OWNER/NAME` (for the project file; default `local/NAME`),
`--strict` (the strict check profile), `--no-devkit-clone` (let `build.py`
clone the devkit from GitHub instead) and `--dry-run`.

Because `harness.lock` names your devkit checkout's commit, make apps from a
devkit at a commit that is on GitHub (for example `origin/main`): someone
who clones your app gets the devkit by fetching that commit.

The app gets no CI workflow; the in-house CI, agent and SushiBuild
configuration in the template is left out. For CI, see
[CI for your app](#ci-for-your-app).

## Build and test

```sh
cd hello_forms
python3 build.py --jobs 4
```

`build.py` finds the devkit (below) and runs its
`harness/harness/devkit_build.py` for the app, which:

1. resolves `devkit.toml`'s pin to one green GUI.Forms build and records it
   in `.ci/gui_forms-resolved.json` (`resolve_gui_forms.py resolve`);
2. downloads that build's SDK, checks its SHA-256 and unpacks it at
   `.sdk/gui-forms-sdk` (`resolve_gui_forms.py fetch`), with the build's C++
   runtime when it publishes one;
3. sets up the toolchain and runtime: on macOS and Linux the static runtime
   under `.build/toolchain/` (verified when restored, else built, several
   minutes, once) with `harness/harness/cmake/llvm22.cmake`; on Windows the
   pinned official LLVM, CMake, Ninja and ccache archives and GUI.Forms' own
   runtime;
4. writes the build environment to `.ci/local-build-env.sh` and `.ps1`;
5. configures with CMake and Ninja into `.build/native-<platform>`, with the
   build guard on;
6. builds and runs the tests with `ctest` (under `xvfb-run` on Linux when
   there is no display).

GUI.Forms is not compiled. Useful options: `--configure-only`, `--no-tests`,
`--build-dir DIR`, `--dry-run` (print every step, change nothing) and
`--allow-full-build` (build even when the build guard objects). The
[Reference](reference.md#buildpy) lists them all.

`build.py` looks for the devkit in this order: `--devkit DIR`, then
`$GUI_FORMS_DEVKIT_DIR`, then a harness the app sits inside (the devkit's own
example app), then `../template_harness` (the in-house sibling layout), then
`.devkit/` at the commit `harness.lock` pins, cloning it when missing and
moving it when it is clean and elsewhere.

## Run

```sh
open .build/native-macos-arm64/hello_forms.app     # macOS
.build/native-linux-x64/hello_forms                # Linux (arm64: native-linux-arm64)
```

```powershell
.build\native-windows-x64\hello_forms.exe
```

`hello_forms --close-when-ready` opens the window and closes it once it is
ready; the app's start test runs it that way.

## Check

```sh
python3 build.py check
```

runs the devkit's checks (`run_checks.py`) over `src`, `tests` and
`reference` at the profile `devkit.toml`'s `[checks]` names: `consumer`
unless the app opted into `strict`. `--profile strict` or
`--profile consumer` overrides it for one run. The app's own Python tests
(`test_build.py`) run with:

```sh
python3 -B -m unittest discover -s . -p "test_*.py"
```

## Write your own code

The GUI.Forms guide covers the API:

- [Your first window](https://gui-forms.readthedocs.io/en/latest/user/first-window.html):
  a form document, the model it binds, a theme and an event handler.
- [Custom controls](https://gui-forms.readthedocs.io/en/latest/user/custom-controls.html):
  a retained control of your own. The worked example to copy is GUI.Forms'
  `LinkPage`, whose sources the SDK installs at
  `.sdk/gui-forms-sdk/share/GUIForms/reference/link_page/`.
- [Mockups](https://gui-forms.readthedocs.io/en/latest/user/mockups.html):
  a form and a theme from files alone. The devkit's `gui-forms-mockup`
  shows them (see [What's in the box](whats-in-the-box.md#mockups-and-gui-forms-mockup)).
- [Talk to a running program](https://gui-forms.readthedocs.io/en/latest/user/talk-to-a-program.html):
  drive any GUI.Forms program over MCP.

Read the app's `AGENTS.md` before writing code, and give it to any coding
agent you work with: it holds the retained-mode rules the checks enforce
and points at `.devkit/HOUSE_STYLE.md`.

## Use an IDE

Configure once with `python3 build.py --configure-only`, then point the IDE
at `.build/native-<platform>`. The build guard runs the same way when the
IDE builds. If you build outside `build.py`, load the build environment
first (`. .ci/local-build-env.sh`, or `.ci/local-build-env.ps1` in
PowerShell): without it the compiler cache settings and locale differ and
the guard stops the build.

## Keep it current

**GUI.Forms.** A build stays on the GUI.Forms build it resolved until you
move it:

```sh
python3 build.py --resolve          # the newest green build in the pin's range
python3 build.py --floor            # the build at the pin's minimum
python3 build.py --revision <sha>   # that GUI.Forms commit's build exactly
```

From the 1.0.9 LTS on, GUI.Forms makes no breaking change within a major,
so `--resolve` is safe. The promise begins at 1.0.9: a 1.0.x release before
it may break an app, so until the LTS build a release with `--revision
<sha>` (or `--floor`) at the commit you tested, and move to a newer one
deliberately. When your code starts using newer API, raise `minimum` in
`devkit.toml` in the same commit; `--floor` then proves the app builds at
the new floor.

**The devkit.** `harness.lock` pins the devkit commit the app builds with.
To move it:

```sh
python3 .devkit/harness/harness/lock.py bump --to main
python3 build.py --jobs 4
```

`bump` rewrites the lock's commit to the ref's commit on GitHub; the next
build checks `.devkit/` out at it. `lock.py show` prints the pin.

## Build against an SDK you built

`build.py` and `devkit_build.py` build against published GUI.Forms builds
only. They resolve the pin and download that build's SDK, and no option of
theirs names an SDK directory. To build against a GUI.Forms you built
yourself (a branch that is not published yet, for example), configure with
CMake directly.

1. Build the SDK from the GUI.Forms checkout with
   `tools/build_sdk.py --features all`
   ([Consume the SDK](https://gui-forms.readthedocs.io/en/latest/user/consume-the-sdk.html)).
   The install prefix GUI.Forms' own test build leaves in its build tree is
   not a substitute: it is built without the optional components
   (`AudioLoopTransport` among them), and a prefix that was installed into
   more than once keeps the headers and libraries of the earlier builds.
2. Run `python3 build.py --configure-only` once in the app if it never
   built, so the toolchain, the C++ runtime and `.ci/local-build-env.sh`
   exist, then load the environment: `. .ci/local-build-env.sh`.
3. Configure and build in a build directory of its own:

   ```sh
   cmake -S . -B .build/local-sdk -G Ninja -DCMAKE_BUILD_TYPE=Release \
       -DCMAKE_TOOLCHAIN_FILE=.devkit/harness/harness/cmake/llvm22.cmake \
       -DGUI_FORMS_DEVKIT_SDK=<sdk> -DGUI_FORMS_DEVKIT_ALLOW_FULL_BUILD=ON
   cmake --build .build/local-sdk
   ```

`GUI_FORMS_DEVKIT_SDK` is the SDK the build guard puts first on the package
path (default `.sdk/gui-forms-sdk`). An SDK you built carries no download
record and sits outside the workspace's `.sdk/`, so the guard objects
(`sdk`, `sdk-path`), and `GUI_FORMS_DEVKIT_ALLOW_FULL_BUILD` is the
intended answer. This is the one case for it. The devkit's own build takes
the same two options.

A product with its own CMake and no build guard takes the SDK as
`-DCMAKE_PREFIX_PATH=<sdk>`. A project that sets or requires `GUIForms_DIR`
does not look at `CMAKE_PREFIX_PATH`: give it
`-DGUIForms_DIR=<sdk>/lib/cmake/GUIForms`.

What to expect from such an SDK:

- **Version.** The SDK accepts a `find_package(GUIForms <version> ...)` of
  its own major version only. A 1.0.x SDK refuses a project that still asks
  for `0.6`; ask for `1.0`.
- **Components.** `find_package` fails at configure, naming the component,
  when the app asks for one the SDK was built without.
- **One SDK for several apps.** Keep each build directory inside its app and
  make the SDK read-only, so no build writes into it. Files a build copies
  out of a read-only SDK (the fonts, the licence notices) keep that mode: a
  packaging step that later rewrites or deletes its staged copy must make
  it writable first. Pocket Reference's `tools/package.py` does.
- **Pocket Reference's pages** take the GUI.Forms commit they name from the
  SDK's `share/GUIForms/docs/api/REVISION`
  (`pocket_reference/tools/make_reference_text.py`). `build_sdk.py` writes
  that file; an SDK installed another way may lack it.
- **Source paths.** A library compiled without a prefix map carries the
  build machine's source paths in its `__FILE__` strings, and they end up
  in every app that links it. `build_sdk.py` maps them away; check a
  hand-built SDK with `strings <library> | grep <build folder>`.

## Run it on another Mac

On macOS the toolchain file (`harness/harness/cmake/llvm22.cmake`) links
the C++ runtime in one of two ways, by what the runtime prefix
(`HARNESS_LLVM_RUNTIME`) holds:

| The prefix's `lib/` holds | The program | `HARNESS_STATIC_CXX_RUNTIME` |
|---|---|---|
| `libc++.a`, `libc++abi.a` and `libunwind.a` | carries its C++ runtime and depends on system libraries only | `ON` |
| the dylibs only | loads `libc++`, `libc++abi` and `libunwind` through an rpath into that prefix | `OFF` |

A program of the second kind starts only on a machine that has that folder
at that path. The runtime the devkit builds
(`harness/harness/build_macos_runtimes.py`) holds both forms; a Homebrew
LLVM or an older runtime tree may hold the dylibs only. The CMake cache
says which a build got, and so does the program:

```sh
grep HARNESS_STATIC_CXX_RUNTIME .build/native-macos-arm64/CMakeCache.txt
otool -L <program>                       # a static build lists no libc++ or libunwind
otool -l <program> | grep -A2 LC_RPATH   # no path into a build machine's folders
```

Prefer the static runtime: point `HARNESS_LLVM_RUNTIME` at a prefix with
the archives and nothing needs bundling. When a program must ship with the
shared runtime, its bundle has to carry it:

1. copy `libc++`, `libc++abi` and `libunwind` (and what they load through
   `@rpath`) into `Contents/Frameworks`;
2. delete every rpath that does not start with `@`, and keep
   `@executable_path/../Frameworks`;
3. sign the libraries and then the bundle ad hoc, and verify:
   `codesign --verify --deep --strict <app>`.

`pocket_reference/tools/package.py` (`--runtime`) is the worked example.
Two things to know when writing your own: CMake's `fixup_bundle` deletes
the `@executable_path/../Frameworks` rpath, so add it back afterwards; and
any file copied into a bundle after signing breaks the signature, so the
signing step runs last, on every build that changes the bundle. The app
template has no bundling step of its own.

## Windows: the own runtime on its own

`build.py` restores or builds GUI.Forms' own C++ runtime on Windows
itself. To do that step alone after a first build, for example to configure
by hand:

```powershell
powershell -File .devkit\harness\bootstrap.ps1 own-runtime --workspace .
```

It prints the runtime settings and the `CMAKE_TOOLCHAIN_FILE` to configure
with, and records them in `.ci/windows-own-runtime.json`.

## An existing product

A product that already has a repository adopts the harness instead of
starting from `new-app`: a project file (`harness.toml`), a `harness.lock`,
a `devkit.toml` pin and a `CMakeLists.txt` that includes
`DevkitBuildGuard.cmake`. The app template shows each one working.

The harness side (project files, `harness.lock`, workspaces, CI and the
local checkpoint workflow) is template_harness's subject; read
[template_harness's documentation](https://github.com/malkuth-software/template_harness)
for it. The devkit carries copies of its adopting and new-app guides at
`harness/docs/adopting.md` and `harness/docs/new_app.md`.

To set up a workspace for a product with a project file in
`harness/projects/`:

```sh
sh gui_forms_devkit/harness/bootstrap.sh --workspace DIR --project NAME
```

`bootstrap.py` clones or updates the product, restores the toolchain,
compiler cache and runtime, writes the build environment and runs the
project's smoke build. It never resets, deletes or force-updates a
checkout. In-house developers add `--in-house` to also get the notes and
projects repositories.

## Build the devkit itself

The devkit builds as a consumer of itself, the same way:

```sh
sh gui_forms_devkit/harness/bootstrap.sh --workspace gui_forms_devkit --project gui_forms_devkit
```

This restores the toolchain, then runs the project's smoke build
(`devkit_build.py --app . --project harness/projects/gui_forms_devkit.toml
--restore-devkit-cache --no-tests`), which also restores the devkit's own
compiler cache from its newest lockstep release. Pocket Reference is then at
`.build/native-<platform>/pocket_reference/` and the other programs under
`.build/native-<platform>/programs/`.

Pocket Reference's pages are made from GUI.Forms' reference docs of exactly
the resolved build. Until the SDK ships them, configure with
`-DPOCKET_REFERENCE_DOCS=<a GUI.Forms checkout at the resolved revision>`
(CI makes a sparse checkout of `docs/api/`, the written books under
`docs/`, `manifests/controls.json`, `CMakeLists.txt` and the few headers the
books' numbers are read from at `.sdk/gui-forms-docs`,
`.github/workflows/build.yml`); without it Pocket Reference builds without
its reference pack.

To build and test again later, from the devkit checkout:

```sh
python3 -B harness/harness/devkit_build.py --app . --project harness/projects/gui_forms_devkit.toml --restore-devkit-cache
```

The devkit's own checks:

```sh
python3 -B -m unittest discover -s harness/harness -p "test_*.py"
python3 -B -m unittest discover -s programs/tools -p "test_*.py"
python3 -B -m unittest discover -s pocket_reference/tools -p "test_*.py"
python3 -B harness/harness/run_checks.py --profile strict views programs
python3 -B programs/tools/check_mockups.py
```

## CI for your app

The harness ships the pieces a consumer's CI reuses: `install_linux_ci_packages.sh`
for a runner's Ubuntu packages, `compiler_identity.py` and `ci_cache.py` to
key, save and restore a ccache, `publish_cache.py` and
`prune_cache_releases.py` to publish it as release assets, and
`audit_macos_minimum.py` to check macOS binaries before they ship. The
devkit's own `.github/workflows/build.yml` is a complete example: resolve,
fetch, runtime, restore the cache, configure, build, test and pack the
cache. A build in CI runs the same `devkit_build.py` steps as a local one.
