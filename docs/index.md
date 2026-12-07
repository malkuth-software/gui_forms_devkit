# gui_forms_devkit

The devkit is where you build GUI.Forms applications. It fetches a prebuilt
GUI.Forms SDK, builds only your code against it, and never compiles
GUI.Forms itself. It also carries GUI.Forms' companion programs, Pocket
Reference and the demonstrators, built the same way and in lockstep with
every GUI.Forms advance.

This guide explains how to use the devkit and what it provides. It is not
the GUI.Forms API guide: forms, controls, themes and binding are covered by
the [GUI.Forms documentation](https://gui-forms.readthedocs.io/en/latest/user/index.html),
and this guide links there instead of repeating it.

## Who it is for

- **Application developers** who want a GUI.Forms app: one command makes the
  app from a template, one command builds and tests it.
- **Teams with an existing product** that should build against released
  GUI.Forms builds, with the same toolchain, caches and checks the devkit's
  own programs use.
- **Anyone who wants the programs**: Pocket Reference (GUI.Forms' API
  reference as a desktop program), the Gallery, Explore, Correspondence and
  the other demonstrators, as downloads or built from source.

## What you get

| Part | What it does for you |
|---|---|
| The harness (`harness/`) | `new-app`, the build (`build.py`, `devkit_build.py`), the GUI.Forms pin resolver, the toolchain and runtime restore, and the source checks |
| The build guard | stops a build that would compile GUI.Forms or miss the prebuilt SDK and compiler cache, and says how to fix it |
| The app template | a small working app with tests and the rules for coding agents, built against the SDK's reference custom control |
| Pocket Reference and the programs | the API reference program, the Gallery, Explore, the demonstrator views and the labs |
| `gui-forms-mockup` | shows a form, its sample data and its theme straight from files, with no compile |
| Lockstep CI | every GUI.Forms advance rebuilds, packages and proves the devkit before it is published |

[What's in the box](whats-in-the-box.md) has the full list.

## How it relates to GUI.Forms and template_harness

GUI.Forms publishes a green build (its SDK, its compiler cache and, where it
has one, its C++ runtime) for every platform when its main branch advances.
The devkit pins GUI.Forms by **major version with a floor**
(`devkit.toml`), so a build takes the newest green GUI.Forms build in that
range. From the 1.0.9 LTS on, GUI.Forms makes no breaking change within a
major, so the devkit moves with it without a pin bump. The promise begins at
1.0.9: the 1.0.x releases before it may break apps (see
[Troubleshooting](troubleshooting.md) for the changes that did). [The lockstep and releases](lockstep-and-releases.md)
explains the flow.

[template_harness](https://github.com/malkuth-software/template_harness) is
the harness of the library tier (stx, STXlib, GUI.Forms and its tests), with
exact pins and its own checkpoint and lockstep tooling. The devkit's
`harness/` is a copy of template_harness's consumer-facing parts, plus the
tools a consumer needs to build against a prebuilt SDK. The devkit does not
depend on template_harness, and template_harness does not depend on the
devkit. For the harness side of a product (the project file, `harness.lock`,
CI and the checkpoint workflow), read template_harness's own documentation.

## Where to start

1. [Installing](installing.md): what to have on your machine, and getting
   the devkit.
2. [Using it with a product](using-with-a-product.md): make an app, build
   it, run it, and keep it current.
3. [Troubleshooting](troubleshooting.md) when a step stops, and the
   [Reference](reference.md) for every command and option.

The devkit is MIT licensed. The fonts, icons and runtime libraries a build
ships come from the GUI.Forms SDK and keep their own licences
(`THIRD_PARTY_NOTICES.md`).
