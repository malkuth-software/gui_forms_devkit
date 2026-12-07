# Troubleshooting

Most stops print what went wrong and how to fix it. This page collects the
common ones. When a step is unclear, run it again with `--dry-run`: every
devkit command that takes it prints its steps and changes nothing.

## The build guard stopped the build

```text
devkit build guard: likely misconfiguration preventing efficient incremental building.
```

The build would not use the prebuilt SDK and the restored compiler cache as
expected, so it would compile far more than it should. Each finding below
the headline is tagged; the fix is printed under it.

| Finding | Usual cause | Fix |
|---|---|---|
| `sdk` | no SDK at `.sdk/gui-forms-sdk`, or not the resolved build | `python3 build.py --resolve` (or run the build through `build.py` once) |
| `sdk-path` | CMake found GUIForms somewhere else, or builds it from source | remove the `GUIForms_DIR` or `CMAKE_PREFIX_PATH` entry that points elsewhere, or clear the CMake cache |
| `sources` | a GUI.Forms source tree is on the build's path | remove it from the build; the devkit only uses the SDK |
| `compiler` | the compiler is not the one that filled the cache or built the SDK | use LLVM 23.1.7; load `.ci/local-build-env.sh` (or `.ps1`) before building outside `build.py` |
| `launcher` | ccache is not installed or is not the compiler launcher | install ccache; let the devkit's CMake set the launcher |
| `ccache` | `CCACHE_BASEDIR`, `CCACHE_DIR`, `CCACHE_COMPILERCHECK` or `CCACHE_SLOPPINESS` differ from the recorded ones, or `CCACHE_DIR` is not the [shared directory](#one-compiler-cache-for-several-workspaces) `GUI_FORMS_DEVKIT_SHARED_CCACHE` names | load the build environment, `. .ci/local-build-env.sh` |
| `locale` | `LANG`, `LC_ALL`, `LC_CTYPE` or `LC_MESSAGES` differ (ccache hashes the locale) | load the build environment |
| `runtime` | a warning only: no C++ runtime yet on macOS or Linux | none needed; the build builds it once (several minutes) |
| `hit-rate` | too few of the objects to compile would hit the restored cache | usually one of the above, or [no published cache for the revision you build](#no-published-cache-for-the-revision-you-build); a lockstep advance only warns |

The guard runs the same way inside an IDE. To build anyway, expecting a
full and much longer build, pass `--allow-full-build` to `build.py`, set
`GUI_FORMS_DEVKIT_ALLOW_FULL_BUILD=1`, or configure with
`-DGUI_FORMS_DEVKIT_ALLOW_FULL_BUILD=ON`.

### No published cache for the revision you build

The devkit publishes a compiler cache for each GUI.Forms main advance and
each `checkpoint/*` branch it is run on ([checkpoint caches](lockstep-and-releases.md#caches-for-guiforms-checkpoints)),
under `gf-<GUI.Forms sha>`. When none is published for the SDK you build
against, the restore takes the newest, which was filled with other GUI.Forms
headers, and the guard stops on `hit-rate`. Its fix says so:

```text
fix: no cache of this SDK's GUI.Forms 1a2b3c4d5e6f is restored (the restored cache is of GUI.Forms 9f8e7d6c5b4a): ...
```

Restore that revision's cache if it is published
(`python3 -B harness/harness/devkit_cache.py restore --workspace . --platform <platform> --revision <sha>`).
If none is, build once with `--allow-full-build`:

```sh
python3 build.py --allow-full-build
```

That build fills the workspace's cache, then stamps it as the expected cache
of the SDK's revision (`devkit_cache.py stamp`: `.ci/devkit-deps.json` and a
`cache-manifest.json` of kind `local`). Later builds at the same revision
count against the stamp and are not stopped. A full build made another way
(an IDE with `GUI_FORMS_DEVKIT_ALLOW_FULL_BUILD=ON`) is stamped with
`python3 -B harness/harness/devkit_cache.py stamp --workspace . --platform <platform> --build-dir <build>`.
The stamp records the compiler and settings the build used, so build with
the restored toolchain and `.ci/local-build-env.sh`, not around them.
Restoring a published cache later replaces the stamp. `build.py` without
`--allow-full-build` turns the CMake override off again, so it does not
stay in the build directory.

### One compiler cache for several workspaces

By default each workspace has its own cache in `.ccache`. Several workspaces
of the same app (one per worker, or a checkout per branch) can share one
cache directory instead:

```sh
python3 build.py --shared-ccache /path/to/shared-ccache
# or, for every build and IDE configure:
export GUI_FORMS_DEVKIT_SHARED_CCACHE=/path/to/shared-ccache
```

The directory must be absolute. `build.py` writes both
`GUI_FORMS_DEVKIT_SHARED_CCACHE` and `CCACHE_DIR` into
`.ci/local-build-env.*`, and the devkit's CMake launcher sets them for each
compile. The guard then accepts `CCACHE_DIR` naming the shared directory
(and stops when it names anything else). It still checks the rest:
`CCACHE_BASEDIR` must be each workspace's own root, which is what lets one
workspace's objects hit in another, and `CCACHE_COMPILERCHECK`,
`CCACHE_SLOPPINESS` and the locale must match the recorded ones. A published
cache is still restored into the workspace's `.ccache`, which a shared build
does not read: the first build at a revision fills the shared directory, and
the workspaces after it hit.

## The bootstrap cannot start

- `bootstrap: no Python 3.11 or later found; set HARNESS_PYTHON to one`:
  install Python 3.11 or later, or point `HARNESS_PYTHON` at one.
- On Windows, `Git Bash (bash.exe from Git for Windows) was not found`:
  install Git for Windows. `bootstrap.ps1` looks beside `git.exe` on `PATH`,
  then in `%ProgramFiles%\Git\bin`.
- Restoring the Windows toolchain needs Python 3.14 (it uses the standard
  library's zstd).

## build.py cannot find the devkit

- `No devkit harness found: give --devkit DIR (a gui_forms_devkit checkout)`:
  the app has no `.devkit/` and no `harness.lock` to clone it from. Pass
  `--devkit DIR` or set `GUI_FORMS_DEVKIT_DIR`.
- `cloning ... failed`: the network or GitHub is unreachable. Pass
  `--devkit DIR` with a local checkout. `GUI_FORMS_DEVKIT_GITHUB` replaces
  `https://github.com` for the clone.
- `.devkit has uncommitted changes and is not at the pinned <commit>`:
  `build.py` will not move a `.devkit/` with local edits. Commit, discard or
  move them, or build with `--devkit .devkit` to use it as it is.
- `... has no commit <sha> (harness.lock)`: the pinned devkit commit is not
  on GitHub, usually because the app was made from a local devkit commit
  that was never pushed. Bump the pin to a published commit
  (`python3 .devkit/harness/harness/lock.py bump --to main`).

## Resolving GUI.Forms fails

- `No green GUI.Forms build for ...` (exit status 3): no published build
  satisfies the pin and both floors. Check `devkit.toml`'s `major`,
  `minimum` and `minimum_revision`; a floor newer than every green build
  admits nothing. On the `stable` channel, a major with no `v<major>.*`
  release yet admits nothing either.
- `... does not match its recorded SHA-256`: a download was damaged or
  changed. Run the build again; if it persists, resolve again
  (`--resolve`).
- `No green GUI.Forms build has a published devkit cache; taking the newest
  green build ...`: a notice from `resolve --cached`, not an error. The
  build goes on without a matching devkit cache.

## The C++ runtime

- On macOS and Linux the first build of a workspace builds the static C++
  runtime under `.build/toolchain/` when no published one verifies. It takes
  several minutes, once.
- `The C++ runtime is not built: no clang 22.1 on PATH`: install LLVM 23
  first (on Linux, the packages on [Installing](installing.md#what-you-need)).
- On Windows, `own_runtime_local` refuses to run on another host unless
  given `--allow-cross`: the own runtime is Windows'.

## The app starts on the build machine only

On macOS, `dyld` reports a missing `libc++.1.dylib` or `libunwind.1.dylib`
on any other machine. The program was linked against a runtime prefix that
holds only dylibs, so it loads the C++ runtime through an rpath into the
build machine's folders. [Run it on another Mac](using-with-a-product.md#run-it-on-another-mac)
has the check and the two ways out: the static runtime, or a bundle that
carries the libraries.

## The window's title bar differs from an older build of the same app

On macOS the look of the window frame (the title bar's height, the size of
the close, minimise and zoom buttons, where the title sits) follows the
macOS SDK the program was linked against, not GUI.Forms and not the app's
bundle. A program linked against the macOS 26 SDK gets the macOS 26 window
design when it runs on macOS 26, and the same sources linked against a 15.x
SDK keep the earlier one. The toolchain file therefore pins the macOS 15
SDK: it takes the newest `MacOSX15.x.sdk` in the Command Line Tools'
`SDKs` folder or the selected Xcode's (`xcode-select -p`, or
`DEVELOPER_DIR`), and stops when there is none, rather than falling back to
a newer one. Install the Command Line Tools for macOS 15, or select an Xcode
16 (`export DEVELOPER_DIR=/Applications/Xcode_16.4.app/Contents/Developer`).
`HARNESS_MACOS_SDK=<SDK folder>` chooses another SDK deliberately. An older
build linked against 26 shows the newer frame. To see which SDK a program
was linked against:

```sh
otool -l <program> | grep -A4 LC_BUILD_VERSION
```

## A build stops after moving to a newer GUI.Forms

GUI.Forms' promise of no breaking change within a major begins at the
1.0.9 LTS; a 1.0.x release before it may break an app. What stopped the
in-house apps when they moved to the December 2026 line, and the change
each needed:

| The build says | Cause | Change |
|---|---|---|
| `find_package` finds no GUIForms compatible with version `0.6` | the SDK accepts requests of its own major version only | ask for `GUIForms 1.0` |
| `E924 control_expression_invalid: ... expected ',' or ')' in bind()` in a `.control` file | bound attributes (`text="bind(self.title, one_way)"`) were replaced by child elements | `<bind property="text" to="self.title" mode="one-way"/>` |
| no `paint_button_content` takes a `Rect` | it takes the icon's and the label's `PartGeometry` | declare the content with `declare_content_drawn`, then pass both geometries |
| no `has_value` on `Window::theme_fallback()` | it returns `stxlib::Optional` | `present()` or `absent()` |
| no member `raster` in `PartLightPlanes` | the presenter keeps a lit part's composite; the control keeps no raster | remove the control's own raster (`views/process_control`'s lamp key is the example) |
| a test expects a composite's `type_name()` with hyphens | `CompositeControl::type_name()` returns the registered snake-case name (`command_capsule`) | compare with the snake-case name |

Read every error of one build, change them all, then build again.

## The program stops in layout

```text
GUI.Forms child layout bounds must be finite and nonnegative
```

A control's `arrange` gave a child a negative or non-finite width or height.
GUI.Forms does not repair the value: the program stops at once, and the
report lists the frames it stopped under, the app's own among them. The
usual cause is
a subtraction from the available size (`bounds.height - 32`) at a window
smaller than the layout was written for. Clamp such sums at zero, and give
the window a `minimum_size` the layout works at. GUI.Forms builds before
the December 2026 line also laid a minimised window out at 1×1 on Windows,
which reached the same stop without any fault in the app; later builds keep
a minimised window's size.

## The program uses the processor while nothing changes

Before looking for a cause in the app, rule out the two things that make a
window paint by themselves:

- **The invalidation overlay.** It outlines every area a window presents
  again and labels it with the control's stable id, in capital letters
  (a red `SETTINGS-ALPHA-COLOR` in a text box is that label, not a missing
  string). It is on when `GUI_FORMS_DEBUG_INVALIDATION` is set, or after
  holding D and pressing the secondary button on the business card's vendor
  name; the same gesture turns it off. Measure with it off. GUI.Forms'
  [Debugging redraws](https://gui-forms.readthedocs.io/en/latest/user/debugging.html)
  describes it.
- **A held MCP session.** A session that holds a window can keep it
  painting (the control band's edge strips, a few passes a second). Read
  the counters, release control, then sample.

Then find what wakes the window, what each wake damages and where a paint's
time goes: the counters card (wakes, timer ticks, paints, damage
rectangles), and on macOS `sample <pid> 30` for the stacks. A cost found
this way is fixed at its cause; turning the behaviour off (a caret that no
longer blinks) only hides it.

When two builds of one app are compared, bring both to the same state
first, and compare private memory, not virtual size: virtual size is
mostly reserved address space and says little about what a program holds.
Two builds of one app share a bundle identifier, so tell them apart by
path.

## Pocket Reference has no pages

A local build of the devkit makes Pocket Reference's `reference.pack` only
when it has GUI.Forms' reference docs of the same build: from the SDK when
it ships them (`share/GUIForms/docs/api`), else from
`POCKET_REFERENCE_DOCS`. Configure with
`-DPOCKET_REFERENCE_DOCS=<a GUI.Forms checkout at the resolved revision>`;
the revision is in `.ci/gui_forms-resolved.json`. Docs of another build
are refused.

## Tests

- On Linux without a display, `devkit_build.py` runs `ctest` under
  `xvfb-run`; install `xvfb` and `xauth`.
- The app's start test opens a real window (`--close-when-ready`); a headless
  machine needs a virtual display for it.
- A test that opens a window or starts a program can run many times longer
  on a machine that is building something else at the same moment (under a
  second alone, minutes beside other builds). Run a timed-out test again on
  its own before reading it as a failure, and do not raise its limit. Where
  several tests start programs, give them one ctest `RESOURCE_LOCK` so they
  take turns.

## Mockups

A mockup that does not load is shown in `gui-forms-mockup`'s window with its
file, line, column and code, and the last good mockup stays on screen. To
check the checked-in mockups without a build:

```sh
python3 -B programs/tools/check_mockups.py
```

Each finding is printed as `<file>:<line>: <message>`.

## Devkit CI

- **"Lockstep red at GUI.Forms <sha>"** issue: the lockstep failed against
  that GUI.Forms build and published nothing. The issue lists each job's
  result and links the run.
- **A checkpoint build publishes nothing**: `gf-<sha>` already exists (the
  lockstep's, or an earlier run's), and a checkpoint never replaces it; the
  claim job's summary says so. Delete the release by hand only when it is a
  stale checkpoint release.
- **`HOUSE_STYLE.md differs from notes main`** warning: the copy has drifted;
  run `python3 -B harness/harness/sync_house_style.py` and commit the result.
- **The docs job fails**: `mkdocs build --strict` turns every warning into a
  failure, most often a link to a page or anchor that does not exist. Run
  the same command locally after `pip install -r docs/requirements.txt`.
