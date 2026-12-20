# Using it with a product

This page takes an app from nothing to a running window, then covers
keeping it current, building against an SDK of your own, shipping it and
adopting the harness in an existing product. It assumes the tools on
[Installing](installing.md) are in place, the pinned compiler first on
`PATH`. Commands are shown for macOS and Linux; on Windows run the same
scripts through `powershell -File ...\bootstrap.ps1` and use `python` for
`python3`.

## Make an app

From the directory holding your devkit checkout:

```sh
sh gui_forms_devkit/harness/bootstrap.sh new-app hello --license mit
```

```powershell
powershell -File gui_forms_devkit\harness\bootstrap.ps1 new-app hello --license mit
```

`new-app` (`harness/harness/new_local_app.py`):

1. derives the app's names from the snake-case name you give: `hello`
   gives the type `Hello`, the title "Hello", the namespace `hello`, the
   executable `hello` and the environment prefix `HELLO`. It refuses a name
   that is not snake case, is longer than 40 characters, is reserved, or
   starts with `gui`;
2. renders the app template (`harness/templates/app/`) into `./hello`, or
   the directory you name after the app's name, which must be missing or
   empty;
3. pins GUI.Forms in the app's `devkit.toml` at the devkit's major and
   `minimum`, and pins the devkit in `harness.lock` at your checkout's
   `HEAD`;
4. clones your devkit checkout into the app's `.devkit/` at that commit
   (ignored by the app's `.gitignore`), so the first build needs no network
   for the devkit;
5. runs `git init` on `main` and makes the first commit. It adds no remote
   and pushes nothing. With no Git identity it leaves the files staged and
   says so.

Give the app a name without `_`. The template writes the name into the
app's stable IDs, and a stable ID segment refuses `_`, so `hello_forms`
fails its first compile
([Troubleshooting](troubleshooting.md#an-apps-first-compile-fails-in-stableidliteral)).
`--title` sets a title of several words: `new-app hello --title "Hello Forms"`.

| Option | Effect |
|---|---|
| `--title TITLE` | the window title and display name (default: from the name) |
| `--namespace NS` | the C++ namespace, snake case (default: the name) |
| `--license CHOICE` | `mit`, `proprietary`, `polyform-noncommercial` or `none` (default); writes `LICENSE` |
| `--licensor HOLDER` | the copyright holder (default: `git config user.name`) |
| `--repository OWNER/NAME` | the repository in the project file (default `local/NAME`) |
| `--strict` | the `strict` check profile instead of `consumer` |
| `--no-devkit-clone` | no `.devkit/`; `build.py` clones it from GitHub |
| `--dry-run` | print what it would write; change nothing |

`harness.lock` names your checkout's commit, and a clone of your app gets
the devkit by fetching that commit from GitHub. Make apps from a devkit
commit that is on GitHub (`origin/main`).

The app has no CI workflow: `new-app` leaves out the template's
`.github/`, `.claude/` and `.sushi/` directories and puts its own
`README.md`, `AGENTS.md` and `CLAUDE.md` in place of the template's. For
CI, see [CI for your app](#ci-for-your-app).

## Build and test

```sh
cd hello
python3 build.py --jobs 4
```

`build.py` finds the devkit and runs its `harness/harness/devkit_build.py`
for the app, which:

1. resolves `devkit.toml`'s pin to one green GUI.Forms build and records it
   in `.ci/gui_forms-resolved.json` (`resolve_gui_forms.py resolve`), when
   there is no record or `--resolve`, `--floor` or `--revision` asks for
   another;
2. downloads that build's SDK, checks its SHA-256 and unpacks it at
   `.sdk/gui-forms-sdk` (`resolve_gui_forms.py fetch`), with the build's C++
   runtime when it publishes one; an SDK already unpacked from the same
   archive is kept;
3. sets up the C++ runtime: on macOS and Linux the pinned static runtime
   under `.build/toolchain/` (`restore_local.py runtime`: verified, else
   fetched, else built); on Windows the pinned LLVM, CMake, Ninja and
   ccache archives (`restore_local.py toolchain`) and GUI.Forms' own
   runtime (`own_runtime_local.py`);
4. writes the build environment to `.ci/local-build-env.sh` and `.ps1`;
5. configures with CMake and Ninja into `.build/native-<platform>` with
   the toolchain file `harness/harness/cmake/llvm.cmake` (on Windows the
   own runtime's), with the build guard on;
6. builds, and runs the tests with `ctest --timeout 300` (under `xvfb-run`
   on Linux when there is no display).

GUI.Forms is not compiled. The platform is the host's; the build
directory is `native-macos-arm64`, `native-linux-x64`, `native-linux-arm64`
or `native-windows-x64`.

| Option | Effect |
|---|---|
| `--configure-only` | stop after the configure |
| `--no-tests` | build, run no tests |
| `--jobs N` | parallel compiles (default 4) |
| `--build-dir DIR` | another build directory |
| `--resolve`, `--floor`, `--revision SHA` | move to another GUI.Forms build ([Keep it current](#keep-it-current)) |
| `--allow-full-build` | build even when the build guard objects |
| `--shared-ccache DIR` | one compiler cache for several workspaces |
| `--devkit DIR` | build with another devkit checkout |
| `--dry-run` | print every step; change nothing |

The [Reference](reference.md#buildpy) lists every option.

`build.py` looks for the devkit at `--devkit DIR`, then
`$GUI_FORMS_DEVKIT_DIR`, then a harness the app sits inside (the devkit's
own example app), then `../template_harness`, then `.devkit/` at the
commit `harness.lock` pins: cloned from GitHub when missing, moved to the
pin when it is clean and at another commit.

## Run

```sh
open .build/native-macos-arm64/hello.app     # macOS
.build/native-linux-x64/hello                # Linux (arm64: native-linux-arm64)
```

```powershell
.build\native-windows-x64\hello.exe
```

`hello --close-when-ready` opens the window and closes it once it is
ready; the app's start test, `hello_starts`, runs it that way.

## Check

```sh
python3 build.py check
```

runs the devkit's static checks (`run_checks.py`: house style, lifetime
rules, retained mode) over `src` and `tests` at the profile
`devkit.toml`'s `[checks]` names: `consumer` unless the app opted into
`strict`. `--profile strict` or `--profile consumer` overrides it for one
run. The app's own Python tests (`test_build.py`) run with:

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
  `.sdk/gui-forms-sdk/share/GUIForms/reference/link_page/`; the app's
  interaction tests compile it.
- [Mockups](https://gui-forms.readthedocs.io/en/latest/user/mockups.html):
  a form and a theme from files alone, shown by the devkit's
  `gui-forms-mockup` ([What's in the box](whats-in-the-box.md#mockups-and-gui-forms-mockup)).
- [Talk to a running program](https://gui-forms.readthedocs.io/en/latest/user/talk-to-a-program.html):
  drive any GUI.Forms program over MCP.

[Theming your own controls](theming-your-own-controls.md) walks through
control types of a program's own, their anatomy and the theme packages
that style them.

The app's `AGENTS.md` holds the retained-mode rules the checks enforce and
points at `.devkit/HOUSE_STYLE.md`. Read it before writing code, and give
it to any coding agent you work with.

## Use an IDE

Configure once with `python3 build.py --configure-only`, then open
`.build/native-<platform>` (it has `compile_commands.json`) in the IDE.
The build guard runs the same way when the IDE builds. To build outside
`build.py`, load the build environment first (`. .ci/local-build-env.sh`,
or `.ci/local-build-env.ps1` in PowerShell): without it the compiler cache
settings and the locale differ and the guard stops the build.

## Keep it current

**GUI.Forms.** A build stays on the GUI.Forms build it resolved. These move
it:

```sh
python3 build.py --resolve          # the newest green build in the pin's range
python3 build.py --floor            # the build at the pin's minimum
python3 build.py --revision <sha>   # that GUI.Forms commit's build exactly
```

GUI.Forms does its best not to make breaking changes, it is moving toward a
stable ABI, and there have been few changes since 1.0. Build a release of
your app with `--revision <sha>` at the GUI.Forms commit you tested, and
move it by choice; [Troubleshooting](troubleshooting.md#errors-from-code-written-for-an-earlier-guiforms)
lists the changes an older app meets. When your code starts using newer
API, raise `minimum` in `devkit.toml` in the same commit; `--floor` then
proves the app builds at the floor. The
[lockstep page](lockstep-and-releases.md#the-pin) has the resolution rules.

**The devkit.** `harness.lock` pins the devkit commit the app builds with.
To move it:

```sh
python3 .devkit/harness/harness/lock.py bump --to main
python3 build.py --jobs 4
```

`bump` rewrites the lock's commit to the ref's commit on GitHub (read with
`git ls-remote`; a full commit hash is taken as given); the next build
checks `.devkit/` out at it. `lock.py show` prints the pin.

## Build against an SDK you built

`build.py` and `devkit_build.py` build against published GUI.Forms builds
only: they resolve the pin and download that build's SDK, and no option of
theirs names an SDK directory. To build against a GUI.Forms you built
yourself, such as an unpublished branch, configure with CMake directly.

1. Build the SDK from the GUI.Forms checkout with
   `tools/build_sdk.py --features all`
   ([Consume the SDK](https://gui-forms.readthedocs.io/en/latest/user/consume-the-sdk.html)).
   The install prefix GUI.Forms' own test build leaves in its build tree is
   not a substitute: it is built without the optional components
   (`AudioLoopTransport` among them), and a prefix installed into more than
   once keeps the headers and libraries of the earlier installs.
2. Run `python3 build.py --configure-only` once in the app, so the C++
   runtime and `.ci/local-build-env.sh` exist, then load the environment:
   `. .ci/local-build-env.sh`.
3. Configure and build in a build directory of its own:

   ```sh
   cmake -S . -B .build/local-sdk -G Ninja -DCMAKE_BUILD_TYPE=Release \
       -DCMAKE_TOOLCHAIN_FILE=.devkit/harness/harness/cmake/llvm.cmake \
       -DGUI_FORMS_DEVKIT_SDK=<sdk> -DGUI_FORMS_DEVKIT_ALLOW_FULL_BUILD=ON
   cmake --build .build/local-sdk
   ```

`GUI_FORMS_DEVKIT_SDK` is the SDK the build guard puts first on
`CMAKE_PREFIX_PATH` (default `.sdk/gui-forms-sdk`). An SDK you built has
no download record and sits outside the workspace's `.sdk/`, so the guard
reports `sdk` and `sdk-path`, and `GUI_FORMS_DEVKIT_ALLOW_FULL_BUILD` is the
override for exactly this case. The devkit's own build takes the same two
options.

A product with its own CMake and no build guard takes the SDK as
`-DCMAKE_PREFIX_PATH=<sdk>`. A project that sets or requires `GUIForms_DIR`
does not read `CMAKE_PREFIX_PATH`: give it
`-DGUIForms_DIR=<sdk>/lib/cmake/GUIForms`.

| Concern | Behavior |
|---|---|
| Version | the SDK accepts `find_package(GUIForms <version> ...)` of its own major only: a 1.0.x SDK refuses a project that asks for `0.6` |
| Components | `find_package` fails at configure, naming the component, when the app asks for one the SDK was built without |
| One SDK for several apps | keep each build directory inside its app and make the SDK read-only, so no build writes into it. Files a build copies out of a read-only SDK (the fonts, the license notices) keep that mode: a packaging step that rewrites or deletes its staged copy makes it writable first, as Pocket Reference's `tools/package.py` does |
| Pocket Reference's pages | name the GUI.Forms commit from the SDK's `share/GUIForms/docs/api/REVISION` (`pocket_reference/tools/make_reference_text.py`), which `build_sdk.py` writes; check that a prefix installed another way has it |
| Source paths | a library compiled without a prefix map carries the build machine's source paths in its `__FILE__` strings, into every app that links it. `build_sdk.py` maps them away; check a hand-built SDK by running `strings` over its libraries and searching for the build folder |

## Run it on another Mac

On macOS the toolchain file links the C++ runtime in one of two ways, by
what the runtime prefix holds. The prefix is the environment variable
`<ENV_PREFIX>_LLVM_RUNTIME` (the project file's `env_prefix`, `HELLO` for
`hello`), else `HARNESS_LLVM_RUNTIME`; the build environment sets it to the
runtime under `.build/toolchain/`.

| The prefix's `lib/` holds | The program | `HARNESS_STATIC_CXX_RUNTIME` |
|---|---|---|
| `libc++.a`, `libc++abi.a` and `libunwind.a` | carries its C++ runtime and depends on system libraries only | `ON` |
| no archives, the dylibs only | loads `libc++`, `libc++abi` and `libunwind` through an rpath into that prefix | `OFF` |

A program of the second kind starts only on a machine that has that folder
at that path. The runtime the devkit pins and builds
(`llvm-23.1.7-macos14`, `harness/harness/build_macos_runtimes.py`) holds
the archives, so `build.py` builds the first kind; the second comes from
pointing the variable at a prefix with dylibs only. The CMake cache says
which a build got, and so does the program:

```sh
grep HARNESS_STATIC_CXX_RUNTIME .build/native-macos-arm64/CMakeCache.txt
otool -L <program>                       # a static build lists no libc++ or libunwind
otool -l <program> | grep -A2 LC_RPATH   # no path into a build machine's folders
```

A program that ships with the shared runtime carries it in its bundle:

1. copy `libc++`, `libc++abi` and `libunwind` (and what they load through
   `@rpath`) into `Contents/Frameworks`;
2. delete every rpath that does not start with `@`, and keep
   `@executable_path/../Frameworks`;
3. sign the libraries, then the bundle, ad hoc, and verify:
   `codesign --verify --deep --strict <app>`.

`pocket_reference/tools/package.py` (`--runtime`) is the worked example.
CMake's `fixup_bundle` deletes the `@executable_path/../Frameworks` rpath,
so add it back afterwards. A file copied into a bundle after signing
breaks the signature, so the signing step runs last, on every build that
changes the bundle. The app template has no bundling step.

On Linux the toolchain file links the runtime statically, always, and
refuses a prefix without the three archives.

## Windows: the own runtime on its own

`build.py` restores or builds GUI.Forms' own C++ runtime on Windows itself.
To run that step alone after a first build, for example to configure by
hand:

```powershell
powershell -File .devkit\harness\bootstrap.ps1 own-runtime --workspace .
```

It checks GUI.Forms out sparsely at the resolved revision into
`.ci/gui_forms-tools`, runs its `tools/own_runtime.py` (which reuses the
build's runtime asset when its stamp matches, else builds the runtime, tens
of minutes), prints the runtime settings and the `CMAKE_TOOLCHAIN_FILE` to
configure with, and records them in `.ci/windows-own-runtime.json`.

## An existing product

A product that already has a repository adopts the harness instead of
starting from `new-app`. It needs four files, each of which the app
template shows working:

| File | Holds |
|---|---|
| `harness.toml` | the project file: names, build directory name, environment prefix, Linux packages |
| `harness.lock` | the devkit repository and commit the product builds with |
| `devkit.toml` | the GUI.Forms pin (`[gui_forms]`) and the check profile (`[checks]`) |
| `CMakeLists.txt` | `include(${GUI_FORMS_DEVKIT_HARNESS_ROOT}/harness/cmake/DevkitBuildGuard.cmake)`, `gui_forms_devkit_use_sdk()`, `gui_forms_devkit_cache_launcher()`, then `find_package(GUIForms 1.0 CONFIG ...)` |

Copy the template's `build.py` to get the same build command. The
harness side (project files, `harness.lock`, workspaces and CI) is
[template_harness's](https://github.com/malkuth-software/template_harness)
subject; the devkit carries its adopting and new-app guides at
`harness/docs/adopting.md` and `harness/docs/new_app.md`.

To set up a workspace for a product with a project file in
`harness/projects/`:

```sh
sh gui_forms_devkit/harness/bootstrap.sh --workspace DIR --project NAME
```

`bootstrap.py` clones or updates the product, restores the toolchain,
compiler cache and runtime the project names, writes the build environment
and runs the project's smoke build. It never resets, deletes or
force-updates a checkout.

## Build the devkit itself

The devkit builds as a consumer of itself:

```sh
sh gui_forms_devkit/harness/bootstrap.sh --workspace gui_forms_devkit --project gui_forms_devkit
```

This restores the toolchain, then runs the project's smoke build
(`devkit_build.py --app . --project harness/projects/gui_forms_devkit.toml
--restore-devkit-cache --no-tests`), which also restores the devkit's own
compiler cache from its newest `gf-` release. Pocket Reference is then at
`.build/native-<platform>/pocket_reference/` and the other programs under
`.build/native-<platform>/programs/`. Pocket Reference's pages need
GUI.Forms' docs of the same build
([Pocket Reference has no pages](troubleshooting.md#pocket-reference-has-no-pages)).

To build and test again, from the devkit checkout:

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

The harness ships the pieces a product's CI reuses:

| Tool | Does |
|---|---|
| `install_linux_ci_packages.sh` | installs a project's Ubuntu packages from an Actions-cached archive directory, then the pinned LLVM (`linux_llvm.py install`) |
| `compiler_identity.py`, `ci_cache.py` | key, save and restore a ccache |
| `publish_cache.py`, `prune_cache_releases.py` | publish the cache as release assets, and keep the newest |
| `audit_macos_minimum.py` | check macOS binaries against the minimum OS before they ship |

The devkit's own `.github/workflows/build.yml` and
`.github/actions/devkit-setup` are a complete example: install the pinned
compiler, resolve, fetch, restore the runtime and the cache, configure,
build, test and pack the cache. A build in CI runs the same steps as
`devkit_build.py` locally. Set `GH_TOKEN` in the job
([Installing](installing.md#github-access)).
