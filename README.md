# gui_forms_devkit

The GUI.Forms companion ecosystem, built in lockstep with GUI.Forms: the
devkit harness that GUI.Forms applications build with, Pocket Reference, and
the demonstrator views and programs. The devkit fetches a prebuilt GUI.Forms
SDK and builds only your code; GUI.Forms itself is never compiled.

[![Pull request](https://github.com/malkuth-software/gui_forms_devkit/actions/workflows/pull-request.yml/badge.svg)](https://github.com/malkuth-software/gui_forms_devkit/actions/workflows/pull-request.yml) [![Lockstep](https://github.com/malkuth-software/gui_forms_devkit/actions/workflows/lockstep.yml/badge.svg)](https://github.com/malkuth-software/gui_forms_devkit/actions/workflows/lockstep.yml) [![Release](https://img.shields.io/github/v/release/malkuth-software/gui_forms_devkit?display_name=tag)](https://github.com/malkuth-software/gui_forms_devkit/releases) [![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

**[Get started](docs/installing.md)** ·
**[Documentation](docs/index.md)** ·
**[Programs and downloads](https://github.com/malkuth-software/gui_forms_devkit/releases)** ·
**[GUI.Forms guide](https://gui-forms.readthedocs.io/en/latest/user/index.html)** ·
**[Contributing](#contributing)** ·
**[Licence](#licence)**

## Get started

You need Git, Python 3.11 or later, CMake 3.25 or later, Ninja and ccache;
on macOS and Linux also LLVM 23.1.7 (clang) on `PATH`.
[Installing](docs/installing.md) lists everything for each platform.

```sh
git clone https://github.com/malkuth-software/gui_forms_devkit
sh gui_forms_devkit/harness/bootstrap.sh new-app hello_forms --license mit
cd hello_forms
python3 build.py --jobs 4
```

On Windows, run the bootstrap in PowerShell with
`powershell -File gui_forms_devkit\harness\bootstrap.ps1 new-app hello_forms --license mit`,
then `python build.py --jobs 4`. `new-app` makes the app and its first
commit and pushes nothing; `build.py` resolves the GUI.Forms pin, fetches
the SDK, builds and runs the tests.
[Using it with a product](docs/using-with-a-product.md) covers the rest.

## Documentation

The user guide is in [`docs/`](docs/index.md) (MkDocs, published on Read
the Docs). The GUI.Forms API itself is in the
[GUI.Forms guide](https://gui-forms.readthedocs.io/en/latest/user/index.html).

- [What's in the box](docs/whats-in-the-box.md): the harness, the build
  guard and checks, Pocket Reference, the demonstrators, mockups and CI.
- [Using it with a product](docs/using-with-a-product.md): making, building
  and keeping an app current, and building the devkit itself.
- [The lockstep and releases](docs/lockstep-and-releases.md): the pin, the
  lockstep run and the cache proof.
- [Troubleshooting](docs/troubleshooting.md) and the
  [reference](docs/reference.md) of every command and option.
- [Building the programs by hand](docs/building-the-programs.md) and
  [where the code came from](docs/history.md).

Read [`HOUSE_STYLE.md`](HOUSE_STYLE.md) (in an app, `.devkit/HOUSE_STYLE.md`)
before writing code; the checks cover only its mechanical part.

## The GUI.Forms family

To build an application, start here. To read the documentation or change
the toolkit, start with GUI.Forms.

| Repository | What it is |
|---|---|
| [GUI.Forms](https://github.com/malkuth-software/gui_forms) | The toolkit: controls, hosts, the CPU renderer, the C ABI and the SDK. |
| **gui_forms_devkit** (this repository) | Where applications are built: the devkit harness and app template, Pocket Reference, the two Gallery programs (GUI.Forms Controls and GUI.Forms Graphics) and the demonstrators. |
| [STXlib](https://github.com/malkuth-software/stxlib) | The boundary library between GUI.Forms and the host: platform services, algorithms and the allocator. |
| [stx](https://github.com/malkuth-software/stx) | Small self-contained C++20 packages: zlib, PNG, the CPU Skia derivative and others. |
| [template_harness](https://github.com/malkuth-software/template_harness) | The shared build harness: the pinned toolchain, caches, checkers and reusable CI. |
| [gui_forms_tests](https://github.com/malkuth-software/gui_forms_tests) | GUI.Forms' tests, built against the test cache its CI publishes. |
| [PyGUIForms](https://github.com/malkuth-software/pyguiforms) | Python over the C ABI. |

The devkit's `harness/` is a copy of template_harness's consumer-facing
parts; neither repository depends on the other
([how they relate](docs/index.md#how-it-relates-to-guiforms-and-template_harness)).

## Contributing

[Build the devkit itself](docs/using-with-a-product.md#build-the-devkit-itself)
shows how the devkit builds as a consumer of itself, and lists the checks
to run before you push.

## Licence

MIT; see [`LICENSE`](LICENSE) and
[`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md).
