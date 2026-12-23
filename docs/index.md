# gui_forms_devkit

The devkit is where you build GUI.Forms applications. It fetches a
prebuilt GUI.Forms SDK, builds only your code against it, and never
compiles GUI.Forms itself. It also carries GUI.Forms' companion programs,
Pocket Reference and the demonstrators, built the same way and proven
against every GUI.Forms build the devkit publishes for.

This guide covers the devkit: its tools, what a build does, and what it
provides. Forms, controls, themes and binding are the subject of the
[GUI.Forms documentation](https://gui-forms.readthedocs.io/en/latest/user/index.html),
which this guide links to instead of repeating.

## Who it is for

- **Application developers** making a GUI.Forms app: one command makes the
  app from a template, one command builds and tests it.
- **Teams with an existing product** building against released GUI.Forms
  builds with the toolchain, caches and checks the devkit's own programs
  use.
- **Anyone who wants the programs**: Pocket Reference (GUI.Forms' API
  reference as a desktop program), GUI.Forms Controls and Graphics, Explore, Correspondence and
  the other demonstrators, as downloads or built from source.

## What you get

| Part | What it does for you |
|---|---|
| The harness (`harness/`) | `new-app`, the build (`build.py`, `devkit_build.py`), the GUI.Forms pin resolver, the toolchain and runtime restore, and the source checks |
| The build guard | stops a build that would compile GUI.Forms or miss the prebuilt SDK and compiler cache, and prints the fix |
| The app template | a small working app with tests and the rules for coding agents, built against the SDK's reference custom control |
| Pocket Reference and the programs | the API reference program, GUI.Forms Controls and GUI.Forms Graphics, Explore, the demonstrator views and the labs |
| `gui-forms-mockup` | shows a form, its sample data and its theme from files, with no compile |
| Lockstep CI | rebuilds, packages and proves the devkit against each GUI.Forms build before publishing for it |

[What's in the box](whats-in-the-box.md) has the full list.

## How a build works

GUI.Forms publishes a green build (its SDK, its compiler cache and, where
it has one, its C++ runtime) for every platform each time its main line
advances. The devkit pins GUI.Forms by **major version with a floor**
(`devkit.toml`): a build resolves the pin to the newest green GUI.Forms
build in that range, records it in `.ci/gui_forms-resolved.json`, and stays
on it; `--resolve`, `--floor` and `--revision` move it. It then unpacks
that build's SDK at the fixed path `.sdk/gui-forms-sdk` and compiles
through ccache with the LLVM 23.1.7 the SDK was built with and the ccache
settings it recorded. The fixed path
and the identical compiler keep cache entries hitting across GUI.Forms
builds; a cache entry misses only when a header it reads changed.

GUI.Forms does its best not to make breaking changes, it is moving toward a
stable ABI, and there have been few changes since 1.0.
[The lockstep and releases](lockstep-and-releases.md) has the resolution
rules and the CI that proves each build;
[Troubleshooting](troubleshooting.md#errors-from-code-written-for-an-earlier-guiforms)
lists the changes an older app meets.

## How it relates to GUI.Forms and template_harness

[template_harness](https://github.com/malkuth-software/template_harness) is
the harness of the library tier (stx, STXlib, GUI.Forms and its tests),
which pins exact commits. The devkit's `harness/` is a copy of
template_harness's consumer-facing parts, plus the tools a consumer needs
to build against a prebuilt SDK. Neither repository depends on the other.
For the harness side of a product (the project file, `harness.lock` and
CI), read template_harness's own documentation.

## Where to start

1. [Installing](installing.md): the tools, the pinned compiler, GitHub
   access, and getting the devkit.
2. [Using it with a product](using-with-a-product.md): make an app, build
   it, run it, and keep it current.
3. [Troubleshooting](troubleshooting.md) when a step stops, and the
   [Reference](reference.md) for every command and option.

The devkit is MIT licensed. The fonts, icons and runtime libraries a build
ships come from the GUI.Forms SDK and keep their own licenses
(`THIRD_PARTY_NOTICES.md`).
