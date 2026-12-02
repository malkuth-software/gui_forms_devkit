# Pocket Reference

Pocket Reference is GUI.Forms' API reference as a desktop program. It reads
one file, `reference.pack`, made at build time from GUI.Forms' generated
docs: a page for every control and type, with a contents tree, links, search,
find in page, back and forward, and page text you can select and copy (a
table copies as tab-separated rows). Each control's page shows that control as
GUI.Forms draws it, rendered from its stock specimen when the pack is built.

It is built with GUI.Forms, so it is also a small example of a GUI.Forms
program: its window and panes are forms (`forms/`), its look is a theme
package (`themes/pocket_reference`), and the page view is a control of its
own (`src/reference_page.cpp`).

![Pocket Reference showing the Button page](docs/capture.png)

## Exhibits, mockups and views

The reference is the window Pocket Reference opens. Its **Mockups** menu
opens the other interfaces, each in its own window:

- **Exhibits**, light programs with real behaviour: `operator-station` (a
  simulated batch-blending line: plant mimic, a tripped pump, valves, trend
  and alarms), `signal-analyser` (a four-channel oscilloscope over synthetic
  signals with trigger, time cursors, spectrum and measurements),
  `claim-form` (a motor claim's intake with masked input, date pickers, an
  item grid and validation) and `node-graph` (a procedural dataflow on
  NodeCanvas, in the macOS style).
- **Mockups**: `chat-stress` (a 10,000,000-message timeline on
  VirtualRowsView), three speed mockups that repaint every frame and show
  their frame rate (`market-board`, a trading dashboard; `card-stream`,
  100,000 cards from one card sub-form; `tile-sweep`, 10,000 flowed boxes
  recoloured every frame); each shows the window's own frame cost and, in the devkit, `mockup-factory`.
- **Showcase Views**, in the devkit: `process-control`, `data-workbench`,
  `touch-start`, `correspondence` and `code-zoom` (with its font sandbox).

From the command line:

```sh
PocketReference --list-interfaces              # the catalogue as JSON
PocketReference --interface=operator-station   # open one as the main window
PocketReference --screenshots shots            # shots/<id>.png for each
```

The program's MCP (`--mcp`) lists and opens them too: `interface_list` and
`interface_open {"id": "node-graph"}`.

## Download

Builds for macOS, Windows and Linux are attached to each
[gui_forms_devkit release](https://github.com/malkuth-software/gui_forms_devkit/releases),
beside the demonstration programs.

## Building

In the devkit, Pocket Reference builds with everything else against the
prebuilt SDK (the devkit's `README.md` and user guide, `../docs/`). On its
own it needs GUI.Forms 1.0 or later in major 1 and LLVM 22. Either point
CMake at an installed GUI.Forms SDK:

```sh
cmake -S . -B build -G Ninja -DCMAKE_PREFIX_PATH=<sdk> \
  -DCMAKE_TOOLCHAIN_FILE=<sdk>/lib/cmake/GUIForms/llvm22.cmake \
  -DPOCKET_REFERENCE_DOCS=<GUI.Forms checkout>
cmake --build build --target pocket-reference
```

or build GUI.Forms from the pinned source, which is also where the docs come
from:

```sh
python3 scripts/fetch-gui-forms.py
cmake -S . -B build -G Ninja -DCMAKE_TOOLCHAIN_FILE=gui_forms/cmake/llvm22.cmake \
  -DPOCKET_REFERENCE_TOOLKIT_SOURCE_DIR=$PWD/gui_forms
cmake --build build --target pocket-reference
```

The pages name the GUI.Forms build the program links. With an SDK, the
reference docs come from the SDK itself when it ships them
(`share/GUIForms/docs/api` and `share/GUIForms/ledgers/controls.json`), and
otherwise from `POCKET_REFERENCE_DOCS`, a checkout of the same GUI.Forms
build: its version must match the SDK's, and `-DPOCKET_REFERENCE_COMMIT=<sha>`
makes the commit checked too. Docs of another build are refused.

The pin is in `third_party/gui-forms.lock.json`. `tools/package.py` makes the
download for the host it runs on.

## Licence

MIT; see `LICENSE` (owner's decision, 2026-11-24: Pocket Reference is the
all-in-one demonstrator and is MIT like GUI.Forms). The pack coder in
`pack_coder/` is copied from Pocket Library and is MIT in this copy. The
fonts, icons and runtime libraries a build ships come from the GUI.Forms SDK
and keep their own licences: `tools/package.py` copies the SDK's notices
(`share/licenses/GUIForms`) and, on macOS, the LLVM runtime's into each
package's `licenses/`. See `THIRD_PARTY_NOTICES.md`.
