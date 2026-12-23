# Installing

The devkit is a Git checkout, not an installed package. Its tools keep what
they fetch inside the directory they work in: the GUI.Forms SDK under
`.sdk/`, the C++ runtime under `.build/toolchain/`, toolchain archives under
`.toolchain/` and the compiler cache under `.ccache/`, in the app's
directory or the devkit checkout. The system packages below are the only
thing installed outside it.

To run the programs without building anything, go to
[Downloading the programs](#downloading-the-programs).

## What you need

| Need | macOS (arm64) | Linux (x64, arm64) | Windows (x64) |
|---|---|---|---|
| Git | any recent | any recent | Git for Windows: its Git Bash runs the bootstrap |
| Python | 3.11 or later | 3.11 or later (Ubuntu 24.04's `python3` is 3.12) | 3.14 for the toolchain restore |
| CMake 3.25 or later, Ninja, ccache | Homebrew | Ubuntu packages | restored by the build |
| `zstd` | Homebrew | Ubuntu package | not used |
| C++ compiler | the devkit's LLVM 23.1.7 package | LLVM 23.1.7's own release archive | restored by the build |
| Platform SDK or libraries | the macOS 15 SDK | X11 and ATK development packages | none |

Python 3.11 is the floor because the harness reads TOML with `tomllib`.
`bootstrap.sh` takes `$HARNESS_PYTHON` when it is set, else the first of
`python3`, `python` and `py -3` that is 3.11 or later, and otherwise stops
with `bootstrap: no Python 3.11 or later found; set HARNESS_PYTHON to one`.
CMake 3.25 is the `cmake_minimum_required` of the app template; every
configure uses `-G Ninja`; the build guard requires ccache as the compiler
launcher ([Troubleshooting](troubleshooting.md#the-build-guard-stopped-the-build)).

### The compiler

The compiler must be byte-identical to the one GUI.Forms built its SDK and
compiler cache with. ccache compares compilers by content
(`CCACHE_COMPILERCHECK=content`), so the build guard reads the compiler's
SHA-256 from the SDK manifest and stops the build with a `compiler` finding
when the configured `clang++` differs. Another clang 23.1.7, such as
Homebrew's `llvm@23` or apt.llvm.org's `clang-23`, is a different file and
is refused. The toolchain file (`harness/harness/cmake/llvm.cmake`) takes
`clang` and `clang++` from `PATH`, so the pinned compiler goes first on
`PATH`. Both packages are pinned by SHA-256 and size in
`harness/harness/toolchain.lock`.

### macOS

```sh
brew install git python cmake ninja ccache zstd
export PATH="$(python3 gui_forms_devkit/harness/harness/pinned_toolchain.py path)/bin:$PATH"
```

`pinned_toolchain.py path` downloads `llvm-23.1.7-gf1-macos-arm64.tar.zst`
once (46 MB, 238 MB unpacked), checks it and prints its prefix under
`gui_forms_devkit/.toolchain/`. Put the `export` line in your shell profile
or run it in each shell that builds.

The toolchain file builds against the macOS 15 SDK and never falls back to
a newer one: it takes the newest `MacOSX15*.sdk` in
`/Library/Developer/CommandLineTools/SDKs` or in the selected Xcode
(`xcode-select -p`, which honors `DEVELOPER_DIR`), and stops the configure
when there is none. Install the Command Line Tools for macOS 15, or select
an Xcode 16:

```sh
export DEVELOPER_DIR=/Applications/Xcode_16.4.app/Contents/Developer
```

`HARNESS_MACOS_SDK=<SDK folder>` builds against another SDK; the reason the
pin exists is under
[The window's title bar differs](troubleshooting.md#the-windows-title-bar-differs-between-two-builds-of-one-app).
The minimum macOS a program runs on is 14.0 whatever the SDK.

The first configure also fetches the linker: the patched `ld64.lld` that
`toolchain.lock` pins (`[lld]`, LLVM 23.1.7's lld with upstream fixes for
duplicate unwind entries), cached under `.toolchain/lld/<sha256>/`.

### Linux

Ubuntu 24.04 is the Linux that CI builds on, and the pinned C++ runtime
needs glibc 2.39 or later.

```sh
sudo apt-get install git python3 cmake ninja-build ccache pkg-config zstd \
    libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxfixes-dev libxi-dev \
    libatk1.0-dev libatk-bridge2.0-dev xvfb xauth
export PATH="$(python3 gui_forms_devkit/harness/harness/linux_llvm.py path)/bin:$PATH"
```

The package list is the app template's `[linux_packages.consumer]` in
`harness.toml`, plus Git, Python and `zstd`; `xvfb` and `xauth` run the
tests on a machine with no display. `linux_llvm.py path` downloads LLVM's
own `LLVM-23.1.7-Linux-X64.tar.zst` (1.2 GB; `Linux-ARM64`, 1.1 GB, on
arm64) once, unpacks it through `zstd -d --long=31`, keeps the 3 GB a build
reads under `gui_forms_devkit/.toolchain/` and prints the prefix. The
linker is the `ld.lld` beside that `clang`. `linux_llvm.py install` does
the same and also names the prefix `/usr/lib/llvm-23`, with
`/usr/local/bin/clang-23` and the other programs, as CI does (it runs
`sudo`); then put `/usr/lib/llvm-23/bin` first on `PATH`.

### Windows

Install Git for Windows and Python 3.14. `bootstrap.ps1` runs
`bootstrap.sh` with Git Bash, found beside `git.exe` on `PATH`
(`<Git>\cmd\git.exe` gives `<Git>\bin\bash.exe`), else at
`%ProgramFiles%\Git\bin\bash.exe`.

The build restores the rest. `harness/harness/windows_toolchain.json` pins
each tool's official release archive by size and SHA-256: LLVM 23.1.7,
CMake 4.4.4, Ninja 1.13.2 and ccache 4.14.1, extracted under
`.toolchain/windows-x64-<digest>/` and put first on the build's `PATH`. The
C++ runtime on Windows is GUI.Forms' own: the build restores the resolved
GUI.Forms build's runtime asset, or builds it from a sparse GUI.Forms
checkout (tens of minutes, once).

## GitHub access

The first build of a workspace downloads from GitHub releases: the
GUI.Forms SDK, its C++ runtime and the devkit's compiler cache, and on
Windows the toolchain. A build that stays on the GUI.Forms build it
resolved needs no network afterwards.

The GitHub calls that resolve and fetch GUI.Forms
(`resolve_gui_forms.py`, `devkit_cache.py`, `restore_local.py`) go through
`gh` whenever `gh` is on `PATH`, and through GitHub's public API and
download addresses when it is not:

| Your machine | Result |
|---|---|
| `gh` installed and signed in | works |
| `gh` installed and signed out, `GH_TOKEN` set | works: `gh` uses the token |
| `gh` installed and signed out, no token | the build stops at "resolving GUI.Forms" with `To get started with GitHub CLI, please run: gh auth login` |
| no `gh` on `PATH` | works over the public API; `GH_TOKEN` or `GITHUB_TOKEN`, when set, is sent with each request |

A signed-out `gh` is not skipped. Run `gh auth login`, set `GH_TOKEN`, or
build with a `PATH` that has no `gh`. All the repositories are public, so
a token needs no scopes; without one, GitHub's limit for unauthenticated
API requests applies. The other downloads are unaffected by a signed-out
`gh`: the compiler packages (`pinned_toolchain.py`, `linux_llvm.py`) come
over plain HTTPS, and the macOS linker and the C++ runtime
(`pinned_lld.py`, `pinned_runtime.py`) try `gh` and fall back to HTTPS.

## Getting the devkit

```sh
git clone https://github.com/malkuth-software/gui_forms_devkit
```

The same command works in PowerShell. The checkout is what `new-app` copies
from: each app gets its own copy of the devkit at `.devkit/`, at the commit
its `harness.lock` pins ([Using it with a product](using-with-a-product.md)).

To check the setup without writing anything, ask `new-app` what it would
make:

```sh
sh gui_forms_devkit/harness/bootstrap.sh new-app hello --dry-run
```

```powershell
powershell -File gui_forms_devkit\harness\bootstrap.ps1 new-app hello --dry-run
```

It prints the app's names, the GUI.Forms pin, the devkit commit and every
file it would write. Use a name without an underscore: the app template
puts the name into stable IDs, which refuse `_`
([Troubleshooting](troubleshooting.md#an-apps-first-compile-fails-in-stableidliteral)).

## Downloading the programs

Each devkit release (a `v<x.y.z>` tag, `.github/workflows/release.yml`)
attaches Pocket Reference and the packaged programs (GUI.Forms Controls,
GUI.Forms Graphics, Explore and Correspondence) for macOS (arm64), Windows (x64) and Linux (x64 and
arm64), with `SHA256SUMS.txt` and `gui_forms-resolved.json`, the record of
the GUI.Forms build they were made on. Download the archive for your
platform from the
[releases page](https://github.com/malkuth-software/gui_forms_devkit/releases)
and check it:

```sh
sha256sum --check --ignore-missing SHA256SUMS.txt     # Linux
shasum -a 256 --check --ignore-missing SHA256SUMS.txt # macOS
```

Releases carry no harness, toolchain or compiler cache. The lockstep
pre-releases (`gf-<GUI.Forms sha>`) carry the same packages for each
GUI.Forms build the devkit was proven against; the prune keeps the newest
five and any listed in `harness/projects/gui_forms_devkit_pinned.json`.
