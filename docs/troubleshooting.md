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
| `compiler` | the compiler is not the one that filled the cache or built the SDK | use LLVM 22.1.8; load `.ci/local-build-env.sh` (or `.ps1`) before building outside `build.py` |
| `launcher` | ccache is not installed or is not the compiler launcher | install ccache; let the devkit's CMake set the launcher |
| `ccache` | `CCACHE_BASEDIR`, `CCACHE_DIR`, `CCACHE_COMPILERCHECK` or `CCACHE_SLOPPINESS` differ from the recorded ones | load the build environment, `. .ci/local-build-env.sh` |
| `locale` | `LANG`, `LC_ALL`, `LC_CTYPE` or `LC_MESSAGES` differ (ccache hashes the locale) | load the build environment |
| `runtime` | a warning only: no C++ runtime yet on macOS or Linux | none needed; the build builds it once (several minutes) |
| `hit-rate` | too few of the objects to compile would hit the restored cache | usually one of the above; a lockstep advance only warns |

The guard runs the same way inside an IDE. To build anyway, expecting a
full and much longer build, pass `--allow-full-build` to `build.py`, set
`GUI_FORMS_DEVKIT_ALLOW_FULL_BUILD=1`, or configure with
`-DGUI_FORMS_DEVKIT_ALLOW_FULL_BUILD=ON`.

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
- `The C++ runtime is not built: no clang 22.1 on PATH`: install LLVM 22
  first (on Linux, the packages on [Installing](installing.md#what-you-need)).
- On Windows, `own_runtime_local` refuses to run on another host unless
  given `--allow-cross`: the own runtime is Windows'.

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
- **`HOUSE_STYLE.md differs from notes main`** warning: the copy has drifted;
  run `python3 -B harness/harness/sync_house_style.py` and commit the result.
- **The docs job fails**: `mkdocs build --strict` turns every warning into a
  failure, most often a link to a page or anchor that does not exist. Run
  the same command locally after `pip install -r docs/requirements.txt`.
