# Troubleshooting

A devkit command that stops prints what went wrong and the fix. This page
lists each stop under the step that prints it, in the order a first build
runs them, with its cause. To see what a step would do, run it again with
`--dry-run`: every devkit command that takes it prints its steps and
changes nothing.

## The bootstrap cannot start

| The script says | Cause | Fix |
|---|---|---|
| `bootstrap: no Python 3.11 or later found; set HARNESS_PYTHON to one` | none of `$HARNESS_PYTHON`, `python3`, `python`, `py -3` is 3.11 or later | install one, or point `HARNESS_PYTHON` at it |
| `bootstrap: Git Bash (bash.exe from Git for Windows) was not found; install Git for Windows` | `bootstrap.ps1` found no `bash.exe` beside `git.exe` on `PATH` or at `%ProgramFiles%\Git\bin` | install Git for Windows |
| `new-app: --name must be snake case: ...` | the name is not lowercase letters and digits in words joined by `_`, starting with a letter | rename; prefer one word ([below](#an-apps-first-compile-fails-in-stableidliteral)) |
| `new-app: --name ... is reserved` or `--name may not start with gui` | the name is a workspace directory or harness name, or starts with `gui`, which GUI.Forms' own programs use | rename |
| `new-app: ... exists and is not an empty directory` | the target directory holds files | name a missing or empty directory |

The Windows toolchain restore needs Python 3.14.

## build.py cannot find the devkit

`build.py` looks for the devkit at `--devkit DIR`, then
`$GUI_FORMS_DEVKIT_DIR`, then the harness the app sits in, then
`../template_harness`, then `.devkit/` at the commit `harness.lock` pins.

| `build.py` says | Cause | Fix |
|---|---|---|
| `No devkit harness found: give --devkit DIR (a gui_forms_devkit checkout)` | the app has no `.devkit/` and no `harness.lock` to clone it from | pass `--devkit DIR` or set `GUI_FORMS_DEVKIT_DIR` |
| `cloning ... failed; give --devkit DIR or set GUI_FORMS_DEVKIT_DIR` | GitHub is unreachable | pass `--devkit DIR` with a local checkout; `GUI_FORMS_DEVKIT_GITHUB` replaces `https://github.com` for the clone |
| `... has uncommitted changes and is not at the pinned <commit>` | `.devkit/` holds local edits and the pin moved; `build.py` never moves an edited `.devkit/` | commit, discard or move the edits, or build with `--devkit .devkit` to use it as it is |
| `... has no commit <sha> (harness.lock)` | the pinned devkit commit is not on GitHub: the app was made from a devkit commit that was never pushed | move the pin to a published commit: `python3 .devkit/harness/harness/lock.py bump --to main` |

## Resolving GUI.Forms fails

### gh is installed but signed out

```text
resolve_gui_forms: gh api repos/malkuth-software/gui_forms/releases?per_page=100&page=1 failed: To get started with GitHub CLI, please run:  gh auth login
devkit_build: resolving GUI.Forms failed (1)
```

`resolve_gui_forms.py` calls `gh api` whenever `gh` is on `PATH`, and a
failed call stops the build: it does not fall back to the public API. A
workspace that has resolved already stops one step later, at "fetching the
SDK", where `gh release download` prints the same `gh auth login` message
followed by a Python traceback. `devkit_cache.py restore` reaches GitHub the
same way. Any one of these fixes it:

```sh
gh auth login
export GH_TOKEN=<a GitHub token>    # gh uses it while signed out
```

or build with a `PATH` that has no `gh`, which sends every call to GitHub's
public endpoints, with `GH_TOKEN` or `GITHUB_TOKEN` when set
([Installing](installing.md#github-access)).

### Other resolve errors

| The build says | Cause | Fix |
|---|---|---|
| `No green GUI.Forms build for ...` (exit status 3) | no published build satisfies `devkit.toml`'s `major`, `minimum` and `minimum_revision`; on the `stable` channel, a major with no `v<major>.*` release admits nothing | lower a floor that is newer than every green build, or wait for a build at or above it |
| `... does not match its recorded SHA-256` | a downloaded archive is damaged or changed | build again; when it repeats, resolve again with `python3 build.py --resolve` |
| `The resolved build ... has no SDK for <platform>` | the platform is not among those the resolved build publishes | build for a platform in `devkit.toml`'s `platforms` |
| `No green GUI.Forms build has a published devkit cache; taking the newest green build ...` | a notice of `resolve --cached`, not an error | none: the build runs without a matching devkit cache |

## The C++ runtime

On macOS and Linux the build fetches the C++ runtime that
`harness/harness/toolchain.lock` pins (`[runtime."llvm-23.1.7-macos14"]`,
`[runtime."llvm-23.1.7-linux-x86_64-glibc"]`,
`[runtime."llvm-23.1.7-linux-aarch64-glibc"]`) into `.build/toolchain/`
and verifies it against its manifest. It builds a runtime there only for a
host with no pin, which takes several minutes, once per workspace.

| The build says | Cause | Fix |
|---|---|---|
| `The C++ runtime is not restored: <reason>` | the pinned runtime could not be downloaded or used; a Linux host needs glibc 2.39 or later | fix the reason it names; check the network |
| `The C++ runtime is not built: no clang 22.1 on PATH ...` | no runtime is pinned for this host and the `clang` on `PATH` is not LLVM 23.1 (the check reads `clang version 23.1.`; the message names the wrong release) | put the pinned compiler first on `PATH` ([Installing](installing.md#the-compiler)) |
| `warning: the restored C++ runtime at ... does not verify here` | a restored runtime records another compiler or SDK | none: it is set aside with a suffix and replaced |
| `own_runtime_local: the own runtime is Windows' ...` | `own-runtime` ran on macOS or Linux, where it would cross-build | run it on Windows, or pass `--allow-cross` for a cross build |

## The build guard stopped the build

```text
devkit build guard: likely misconfiguration preventing efficient incremental building.
```

`DevkitBuildGuard.cmake` runs `build_guard.py` at configure time. It stops a
build that would compile GUI.Forms sources, miss the prebuilt SDK or miss
the restored compiler cache. Each finding below the headline carries a tag
and a `fix:` line.

| Tag | Cause | Fix |
|---|---|---|
| `sdk` | no SDK at `.sdk/gui-forms-sdk`, or not the build `.ci/gui_forms-resolved.json` names | `python3 build.py --resolve`, or the `resolve_gui_forms.py` commands the fix prints |
| `sdk-path` | CMake found `GUIForms` outside `.sdk/gui-forms-sdk`, or builds it from source (`add_subdirectory`, `FetchContent`) | remove the `GUIForms_DIR` or `CMAKE_PREFIX_PATH` entry that points elsewhere, or clear the CMake cache; link the SDK with `find_package(GUIForms CONFIG)` |
| `sources` | a configured target or the Ninja dry run compiles GUI.Forms sources | drop the GUI.Forms source tree from the build |
| `compiler` | the C++ compiler is not byte-identical to the one that built the SDK and filled the cache | put the pinned compiler first on `PATH` ([Installing](installing.md#the-compiler)), then configure a fresh build directory |
| `launcher` | ccache is not the compiler launcher | install ccache; the devkit's CMake sets the launcher when ccache is on `PATH` |
| `ccache` | `CCACHE_BASEDIR` is not the workspace, `CCACHE_DIR` is not the restored or [shared](#one-compiler-cache-for-several-workspaces) cache, or `CCACHE_COMPILERCHECK` or `CCACHE_SLOPPINESS` differ from the cache's | load the build environment: `. .ci/local-build-env.sh` |
| `locale` | `LANG`, `LC_ALL`, `LC_CTYPE` or `LC_MESSAGES` differ from the cache's; ccache hashes the locale unless `CCACHE_SLOPPINESS` has `locale` | load the build environment |
| `runtime` | a warning: no C++ runtime under `.build/toolchain/` on macOS or Linux | none: the build fetches or builds it |
| `hit-rate` | fewer than 90% of the objects to compile would hit the restored cache | a mismatch above; a cache of another GUI.Forms revision ([below](#no-published-cache-for-the-revision-you-build)); or a moved workspace or SDK path. In a lockstep advance it is a warning |

The threshold is the CMake cache entry `GUI_FORMS_DEVKIT_HIT_THRESHOLD`
(`0.9`). The guard runs the same way when an IDE configures. To build
anyway, a full build that compiles every object, pass `--allow-full-build`
to `build.py`, set `GUI_FORMS_DEVKIT_ALLOW_FULL_BUILD=1`, or configure with
`-DGUI_FORMS_DEVKIT_ALLOW_FULL_BUILD=ON`. `build.py` without
`--allow-full-build` configures with the option `OFF`, so an override never
stays in the build directory.

### No published cache for the revision you build

The devkit publishes a compiler cache for each GUI.Forms build it proves,
as the pre-release `gf-<GUI.Forms sha>`
([The lockstep run](lockstep-and-releases.md#the-lockstep-run),
[checkpoint caches](lockstep-and-releases.md#caches-for-guiforms-checkpoints)).
When none exists for the SDK you build against, the restore takes the
newest, which was filled with other GUI.Forms headers, and the guard stops
on `hit-rate`. Its fix names both revisions:

```text
fix: no cache of this SDK's GUI.Forms 1a2b3c4d5e6f is restored (the restored cache is of GUI.Forms 9f8e7d6c5b4a): ...
```

The guard counts hits only against a restored or stamped cache record
(`.ci/devkit-deps.json`). The published caches hold the devkit's own
objects, so this stop meets a build of the devkit, and an app only once it
has stamped a cache of its own and then moved to another GUI.Forms build.

In the devkit checkout, restore that revision's cache when it is
published:

```sh
python3 -B harness/harness/devkit_cache.py restore --workspace . --platform <platform> --revision <sha>
```

When none is, build once in full:

```sh
python3 build.py --allow-full-build
```

That build fills the workspace's cache, then `devkit_cache.py stamp`
records it as the expected cache of the SDK's revision
(`.ci/devkit-deps.json` and a `cache-manifest.json` of kind `local`).
Later builds at that revision count against the stamp and pass. Stamp a
full build made another way, such as an IDE with the CMake override `ON`,
by hand (in an app, the harness is at `.devkit/harness/harness/`):

```sh
python3 -B harness/harness/devkit_cache.py stamp --workspace . --platform <platform> --build-dir <build>
```

The stamp records the compiler and the ccache settings the build used, so
build with the pinned compiler and `.ci/local-build-env.sh` loaded.
Restoring a published cache replaces the stamp.

### One compiler cache for several workspaces

Each workspace has its own cache in `.ccache/`. Several workspaces of one
app, such as a checkout per branch, can share one cache directory:

```sh
python3 build.py --shared-ccache /path/to/shared-ccache
export GUI_FORMS_DEVKIT_SHARED_CCACHE=/path/to/shared-ccache   # for every build and IDE configure
```

The directory must be absolute; the guard reports a relative one as a
`ccache` finding. `build.py` writes `GUI_FORMS_DEVKIT_SHARED_CCACHE` and
`CCACHE_DIR` into `.ci/local-build-env.*`, and the guard then accepts a
`CCACHE_DIR` naming that directory and stops on any other. The other checks
hold: `CCACHE_BASEDIR` is each workspace's own root, which is what lets one
workspace's objects hit in another, and `CCACHE_COMPILERCHECK`,
`CCACHE_SLOPPINESS` and the locale match the recorded ones. A published
cache is restored into the workspace's `.ccache/`, which a shared build
does not read: the first build at a revision fills the shared directory,
and the workspaces after it hit.

## An app's first compile fails in StableIdLiteral

The first build of an app whose name contains `_` (made with
`new-app hello_forms`) stops compiling `src/greeter.cpp` with a Clang
error that `StableIdLiteral`'s `consteval` constructor is not a constant
expression, naming the non-`constexpr` function
`stable_id_literal_is_not_dot_separated_lowercase_dash_segments`.

The app template writes the app's name into its stable IDs
(`StableId("hello_forms.root")`). A GUI.Forms stable ID is one or more
segments separated by `.`, each lowercase letters and digits joined by
single `-` (`[a-z0-9]+(-[a-z0-9]+)*`), and `StableIdLiteral` checks a
literal at compile time, so `_` fails the compile. `new-app` accepts the
name because it validates snake case.

Make the app with a one-word name (`new-app hello`). In an app already
made, replace `_` with `-` inside the `StableId("...")` literals of
`src/greeter.cpp` and `tests/interaction_tests.cpp`; the target, namespace
and file names keep the snake-case name.

## Errors from code written for an earlier GUI.Forms

GUI.Forms does its best not to make breaking changes, it is moving toward a
stable ABI, and there have been few changes since 1.0. Code written for an
earlier 1.0.x build stops on these:

| The build says | What GUI.Forms has | Change |
|---|---|---|
| `find_package` finds no `GUIForms` compatible with version `0.6` | the SDK accepts a request for its own major only | ask for `GUIForms 1.0` |
| `E924 control_expression_invalid: ... expected ',' or ')' in bind()` in a `.control` file | a binding is a child element; bound attributes (`text="bind(self.title, one_way)"`) are refused | `<bind property="text" to="self.title" mode="one-way"/>` |
| no `paint_button_content` takes a `Rect` | it takes the icon's and the label's `PartGeometry` | declare the content with `declare_content_drawn`, then pass both geometries |
| no `has_value` on `Window::theme_fallback()` | it returns `stxlib::Optional` | `present()` or `absent()` |
| no member `raster` in `PartLightPlanes` | the presenter keeps a lit part's composite; a control keeps no raster | remove the control's own raster (`views/process_control`'s lamp key is the example) |
| a test expects a composite's `type_name()` with hyphens | `CompositeControl::type_name()` returns the registered snake-case name (`command_capsule`) | compare with the snake-case name |

Read every error of one build, change them all, then build again.

## The app starts on the build machine only

On any other Mac, `dyld` reports a missing `libc++.1.dylib` or
`libunwind.1.dylib`. The program was linked against a runtime prefix that
holds only dylibs, so it loads the C++ runtime through an rpath into the
build machine's folders.
[Run it on another Mac](using-with-a-product.md#run-it-on-another-mac) has
the check and the two ways out: the static runtime, or a bundle that
carries the libraries.

## The window's title bar differs between two builds of one app

On macOS the window frame (the title bar's height, the size of the close,
minimize and zoom buttons, where the title sits) follows the macOS SDK the
program was linked against, not GUI.Forms and not the app's bundle. A
program linked against the macOS 26 SDK gets the macOS 26 frame on macOS
26; the same sources linked against a 15.x SDK keep the macOS 15 frame. The
toolchain file therefore builds against the newest `MacOSX15*.sdk` and
stops the configure when there is none
([Installing](installing.md#macos)). A program linked another way, or with
`HARNESS_MACOS_SDK` naming a 26 SDK, shows the macOS 26 frame. To see which
SDK a program was linked against:

```sh
otool -l <program> | grep -A4 LC_BUILD_VERSION
```

## The program stops in layout

```text
GUI.Forms child layout bounds must be finite and nonnegative
```

A control's `arrange` gave a child a negative or non-finite width or
height. GUI.Forms does not repair the value: the program stops at once,
and the report lists the frames it stopped under, the app's own among
them. A subtraction from the available size (`bounds.height - 32`) at a
window smaller than the layout was written for gives this. Clamp such sums
at zero, and give the window a `minimum_size` the layout works at.

## The program uses the processor while nothing changes

Two things make a window paint by themselves; rule them out first:

- **The invalidation overlay.** It outlines every area a window presents
  again and labels it with the control's stable ID in capital letters (a
  red `SETTINGS-ALPHA-COLOR` in a text box is that label, not a missing
  string). It is on when `GUI_FORMS_DEBUG_INVALIDATION` is set, or after
  holding D and pressing the secondary button on the business card's
  vendor name; the same gesture turns it off. Measure with it off.
  GUI.Forms'
  [Debugging redraws](https://gui-forms.readthedocs.io/en/latest/user/debugging.html)
  describes it.
- **A held MCP session.** A session that holds a window keeps it painting
  (the control band's edge strips, a few passes a second). Read the
  counters, release control, then sample.

Then find what wakes the window, what each wake damages and where a
paint's time goes: the counters card (wakes, timer ticks, paints, damage
rectangles), and on macOS `sample <pid> 30` for the stacks. Fix a cost at
its cause; turning the behavior off (a caret that stops blinking) hides it.

To compare two builds of one app, bring both to the same state and compare
private memory. Virtual size counts reserved address space the program has
not touched. Two builds of one app share a bundle identifier, so tell them
apart by path.

## Pocket Reference has no pages

Pocket Reference's `reference.pack` is made from GUI.Forms' reference docs
of exactly the build it links. The devkit's configure takes them from the
SDK when it installs `share/GUIForms/docs/api` and
`share/GUIForms/ledgers/controls.json` (the API reference only), else from
`POCKET_REFERENCE_DOCS`. Without either, Pocket Reference builds with no
pack. For the API reference and the written books, give it a GUI.Forms
checkout at the resolved revision (`revision` in
`.ci/gui_forms-resolved.json`), from the devkit checkout:

```sh
git clone --filter=blob:none https://github.com/malkuth-software/gui_forms .sdk/gui-forms-docs
git -C .sdk/gui-forms-docs checkout --detach <revision>
. .ci/local-build-env.sh
cmake -B .build/native-<platform> -DPOCKET_REFERENCE_DOCS=.sdk/gui-forms-docs
python3 -B harness/harness/devkit_build.py --app . --project harness/projects/gui_forms_devkit.toml
```

The CMake cache keeps the setting across later `devkit_build.py` runs; a
relative path is taken from the source directory. CI makes the same
checkout sparse (the books under `docs/`, `packaging/RELEASE_NOTES.md`,
`manifests/controls.json`, `CMakeLists.txt` and the headers the books read
numbers from; `.github/workflows/build.yml`).
`pocket_reference/tools/make_reference_text.py` refuses docs of another
build.

## Tests

- On Linux with no `DISPLAY`, `devkit_build.py` runs `ctest` under
  `xvfb-run -a`; install `xvfb` and `xauth`. Without `xvfb-run` it runs
  `ctest` directly, and the tests that open a window have no display.
- The app's start test (`<app>_starts`) runs the program with
  `--close-when-ready`, which opens a real window and closes it once it is
  ready.
- A test that opens a window or starts a program runs much longer on a
  machine that is building something else at the same time. Rerun a
  timed-out test on its own before reading it as a failure. Raising its
  limit hides the contention; giving the tests that start programs one
  ctest `RESOURCE_LOCK` makes them take turns.

## Mockups

A mockup that does not load is shown in `gui-forms-mockup`'s window with
its file, line, column and code, and the last good mockup stays on screen.
To check the checked-in mockups without a build:

```sh
python3 -B programs/tools/check_mockups.py
```

Each finding is printed as `<file>:<line>: <message>`.

## Devkit CI

| Sign | Cause | Fix |
|---|---|---|
| an issue "Lockstep red at GUI.Forms `<sha>`" | the lockstep failed against that GUI.Forms build and published nothing | the issue lists each job's result and links the run |
| a checkpoint build publishes nothing | `gf-<sha>` exists (the lockstep's, or an earlier run's), and a checkpoint never replaces it; the claim job's summary says so | delete the release by hand only when it is a stale checkpoint release |
| warning `HOUSE_STYLE.md differs from notes main` | the copy differs from the canonical text | `python3 -B harness/harness/sync_house_style.py`, then commit the result |
| the docs job fails | `mkdocs build --strict` turns every warning into a failure, most often a link to a page or anchor that does not exist | run the same command after `pip install -r docs/requirements.txt` |
