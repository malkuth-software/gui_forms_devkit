# Installing

The devkit is not installed: you clone it, and the tools inside it set up
everything else per workspace. Nothing is written outside the app or devkit
directory you name, apart from what Git and your package manager do.

If you only want the programs, skip to [Downloading the programs](#downloading-the-programs).

## What you need

On every platform:

| Tool | Version | Why |
|---|---|---|
| Git | any recent | clones the devkit and makes your app's repository |
| Python | 3.11 or later | runs the harness (`tomllib`); `bootstrap.sh` looks for `$HARNESS_PYTHON`, then `python3`, `python` and `py -3` |
| CMake | 3.25 or later | configures the build (`cmake_minimum_required` in the templates) |
| Ninja | any recent | the build tool every configure uses (`-G Ninja`) |
| ccache | any recent | the compiler cache; the build guard requires it as the compiler launcher |

Per platform:

- **macOS (arm64)**: LLVM 23.1.7 (`clang`, `clang++`) on `PATH`. The first
  build also builds the static C++ runtime once, under `.build/toolchain/`
  (several minutes).
- **Linux (x64 or arm64, Ubuntu 24.04 is what CI uses)**: LLVM 23 (`clang-23`)
  and the X11 and accessibility development libraries the Linux host links.
  The app template's `harness.toml` lists them under
  `[linux_packages.consumer]`: `cmake`, `ninja-build`, `ccache`, `clang-23`,
  `pkg-config`, `libx11-dev`, `libxext-dev`, `libxrandr-dev`,
  `libxcursor-dev`, `libxfixes-dev`, `libxi-dev`, `libatk1.0-dev`,
  `libatk-bridge2.0-dev`, and `xvfb` and `xauth` for running tests without a
  display. As on macOS, the first build builds the C++ runtime once.
- **Windows (x64)**: Git for Windows, whose Git Bash runs the bootstrap
  (`bootstrap.ps1` finds `bash.exe` beside `git.exe`, else in the default
  install directory). The build restores the pinned Windows tools itself,
  the official release archives of LLVM 23.1.7, CMake, Ninja and ccache
  (`harness/harness/windows_toolchain.py`; no MSYS2), and GUI.Forms' own C++
  runtime.

You do not need a GUI.Forms checkout, and you should not have one on the
build's path: the build guard stops a build that would compile GUI.Forms
sources.

Network access is needed for the first build of a workspace (the SDK, the
runtime and, on Windows, the toolchain come from GitHub releases). Whether
a sign-in is needed depends on whether `gh` is on `PATH`, because the build
resolves the GUI.Forms pin and downloads the SDK and the build's runtime
asset (`harness/harness/resolve_gui_forms.py`) through `gh` whenever it
finds it:

- **`gh` installed.** Every one of those calls goes through `gh api` or
  `gh release download`, with no fallback to the public endpoints, so `gh`
  must be signed in (`gh auth login`) or `GH_TOKEN` must hold a token. With
  a signed-out `gh` the build stops at its first GitHub call.
- **No `gh`.** The calls go to GitHub's public endpoints. The repositories
  are public, so no sign-in is needed; a token in `GH_TOKEN` or
  `GITHUB_TOKEN` is sent with each request when one is set.

Two downloads need no sign-in either way. On macOS and Linux the pinned
C++ runtime (`harness/harness/pinned_runtime.py`) is fetched through `gh`
and, when that fails, over plain HTTPS from the public release; on Windows
the tool archives (`harness/harness/windows_toolchain.json`) always come over
plain HTTPS from their official release addresses.

## Getting the devkit

```sh
git clone https://github.com/malkuth-software/gui_forms_devkit
```

The same command works in PowerShell on Windows. That checkout is all you
need to make apps; each app you make gets its own pinned copy of the devkit
at `.devkit/` (see [Using it with a product](using-with-a-product.md)).

To check the setup without changing anything, ask `new-app` what it would
write:

```sh
sh gui_forms_devkit/harness/bootstrap.sh new-app hello_forms --dry-run
```

On Windows:

```powershell
powershell -File gui_forms_devkit\harness\bootstrap.ps1 new-app hello_forms --dry-run
```

If no suitable Python is found the script stops with
`bootstrap: no Python 3.11 or later found; set HARNESS_PYTHON to one`.

## Downloading the programs

Each devkit release (a `v<x.y.z>` tag, `.github/workflows/release.yml`)
attaches Pocket Reference and the packaged programs for macOS (arm64),
Windows (x64) and Linux (x64 and arm64), with `SHA256SUMS.txt` and
`gui_forms-resolved.json`, the GUI.Forms build they were made on. Download
the archive for your platform from the
[releases page](https://github.com/malkuth-software/gui_forms_devkit/releases)
and check it against `SHA256SUMS.txt`:

```sh
sha256sum --check --ignore-missing SHA256SUMS.txt     # Linux
shasum -a 256 --check --ignore-missing SHA256SUMS.txt # macOS
```

Releases carry no harness, toolchain or compiler cache; those are for
building, which the rest of this guide covers. The lockstep pre-releases
(`gf-<GUI.Forms sha>`) carry the same packages for every GUI.Forms advance,
but only the newest five (and any pinned in
`harness/projects/gui_forms_devkit_pinned.json`) are kept.
