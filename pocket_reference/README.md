# Pocket Reference

Pocket Reference is the book of GUI.Forms as a desktop program: the user
guide, how GUI.Forms works, the API reference, the STXC proof, STXlib's
pages (when the build is given them), building, development and the release
notes, in one window and through four agent tools. It reads one file,
`reference.pack`, made at build time from the docs of exactly the GUI.Forms
build it links. Each control's page shows that control as GUI.Forms draws
it, rendered from its stock specimen when the pack is built.

It is built with GUI.Forms, so it is also a small example of a GUI.Forms
program: its window is a form (`forms/`), its look a theme package
(`themes/pocket_reference`), and the book is GUI.Forms' own help viewer,
`HelpBookViewer`, over a helpbook section the program makes from the pack
(`src/reference_help.cpp`): each page a help record whose stable ID is its
address.

[![Pull request](https://github.com/malkuth-software/gui_forms_devkit/actions/workflows/pull-request.yml/badge.svg)](https://github.com/malkuth-software/gui_forms_devkit/actions/workflows/pull-request.yml) [![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

**[Download](https://github.com/malkuth-software/gui_forms_devkit/releases)** ·
**[Building](#building)** ·
**[GUI.Forms documentation](https://gui-forms.readthedocs.io/)** ·
**[Licence](#licence)**

![Pocket Reference showing the Button page](docs/capture.png)

## The book

The contents: Home; User guide (by its toctree groups); How GUI.Forms works;
Controls (by category); Library (by topic); All types, A to Z; STXC; STXlib;
Building; Development; Release notes.

Every page, every section under a heading and every symbol has one address:
a dotted path for pages and sections
(`gui.forms.guide.painting-and-damage.the-frame`), the C++ qualified name for
a symbol (`gui_forms::LiveSurface::try_acquire_write`). An address given to
a tool or to `--page` goes to its place; typed in the search field it is
found as a name. A page's help record takes its address as a stable ID
(`gui_forms::LiveSurface` is `gui-forms.livesurface`).

The search has no relevance number. It matches names (exactly, from the
first letter, one letter away) and words (in a title, as a phrase, all in one
paragraph, all in one section), reads a word and its plural as one, offers a
word the text never uses its one-letter neighbours, and follows the phrasing
table, which leads from words people bring from other toolkits (from the
pages' porting tables and the control registry) to where GUI.Forms speaks of
them. Results come in labelled groups in document order; each hit says why
it is there, and the reply gives every group's count and says the search is
complete. `src/reference_index.hpp` describes the engine.

## For a person

Browse the Contents, type a keyword in the Index, or type in the search
field: the names that match show in the Search tab as you type; Enter shows
the full results, each with its place in the book, a snippet and why it is
there. Links between pages work as in a browser (Back, Forward, Home); a
link that leaves the book is shown in the status bar, not followed. Find in
page, select and copy (a table copies as tab-separated rows) work on every
page. This is the help window every GUI.Forms program has; Pocket Reference
adds the figures and the About page, and with the interfaces the View and
Mockups menus (below). The bar has no Show me: it rings a program's own
control, and Pocket Reference has none to ring.

## For an agent

Run the program with the library's MCP options (`--mcp`, `--mcp-shared`,
`--mcp-fcfs`, `--mcp-socket <path>`) and call:

| Tool | Arguments | Gives |
|---|---|---|
| `reference_outline` | `address` (default `gui.forms`), `depth` | the sections under an address: depth, address, title, how many sections and bytes are inside |
| `reference_read` | `address`, `offset`, `budget` (200 to 65536 bytes), `deep` | the text at an address, a piece at a time; the `extent` row says where the next piece starts |
| `reference_search` | `query`, `scope` (an address), `group`, `cursor`, `limit` | the grouped results, each hit with its address, place, snippet and why |
| `reference_symbol` | `name` | a symbol's declaration, the section that documents it and its members |

All four read only and run off the UI thread. A reply is text in
tab-separated rows, each beginning with its kind (`hit`, `p`, `sig`,
`extent`, ...), the first `generation <version>+<commit>`, the last
`ok <call>` or `error <message>`; the same rows come as structured content,
`{"rows": [[...], ...]}`. A cursor from another generation is refused. The
toolkit's help lists them as the group `reference`.

`tools/reference_oracle.py` answers the same calls over a reference text
from a shell (`reference_oracle.py search reference.txt live surface`); it is
the slow reference the program is tested against.

## The text and the pack

`tools/make_reference_text.py` writes the text (its docstring documents the
markup): the API pages from the generated reference, and from a GUI.Forms
checkout the written books, which `tools/make_book_text.py` imports from
MyST. What the importer does not understand stops the build, naming the
file and line. The text carries the address table and the phrasing table
beside the pages; `pocket-reference-pack` codes it whole. The program builds
its index when it opens the pack.

The figures go in beside the text. A control page's figure is its stock
specimen as PNGs at 1x and 2x, which `pocket-reference-figures` captures;
specimens several controls share are stored once. A diagram of the docs
(`book_figures/<name>.svg`) is stored once as a drawing: its SVG with the
text already turned into glyph outlines (`tools/svg_outline.py`), so no font
is needed to draw it and every platform draws the same pixels. Each drawing
is coded on its own, and the program decodes and rasterizes one, through
GUI.Forms' vector reader, when its page is shown, at the window's scale. It
keeps the raster until the scale changes. A diagram the outliner refuses
(text with markup) is noted when the text is written and kept as PNGs;
`raster_figures.txt` beside the figures lists those.

Tests: `python3 -B -m unittest discover -s tools -p "test_*.py"` (the
importer and the oracle); `pocket-reference-index-tests` holds the C++
engine and tools to the oracle's golden replies
(`tests/fixtures/reference_golden.txt`; after changing the oracle or the
fixture, `python3 tools/reference_oracle.py golden
tests/fixtures/reference_fixture.txt tests/fixtures/reference_golden.txt`). With
`POCKET_REFERENCE_DOCS`, `pocket-reference-pack-tests` checks the built
pack's figures: every drawing decodes, holds no text and paints at 1x and
2x, and no diagram is shipped as PNGs while its outlined SVG exists.

## Exhibits, mockups and views

The reference is the window Pocket Reference opens. Its **Mockups** menu
opens the other interfaces, each in its own window. **View > Showcase**
gives the window its other layout: the same interfaces in a list, and the
chosen one beside it. **View > Reference** brings the book back, and the
program remembers the choice.

- **Exhibits**, light programs with real behaviour: `operator-station` (a
  simulated batch-blending line: plant mimic, a tripped pump, valves, trend
  and alarms), `plant-equipment` (the same plant's tanks, pumps and valves
  as the program's own control types, themed by two packages it ships, a
  daylight and a night control room, with a pane showing each part's rules
  and resolved look), `signal-analyser` (a four-channel oscilloscope over synthetic
  signals with trigger, time cursors, spectrum and measurements),
  `claim-form` (a motor claim's intake with masked input, date pickers, an
  item grid and validation) and `node-graph` (a procedural dataflow on
  NodeCanvas, in the macOS style).
- **Mockups**: `chat-stress` (a 10,000,000-message timeline on
  VirtualRowsView), three speed mockups that repaint every frame and show
  their frame rate (`market-board`, a trading dashboard; `card-stream`,
  100,000 cards from one card sub-form; `tile-sweep`, 10,000 flowed boxes
  recoloured every frame), each showing the window's own frame cost, and
  the page mockups (`src/mockups/mockup_pages.hpp`), composed from stock
  controls over sample data in memory: `snapshot-studio`, `playback-desk`,
  `print-workshop`, `open-file`, `mail-desk`, `picture-properties`,
  `editor-preferences`, `lookups-and-pickers`, `media-and-motion`,
  `navigation-patterns`, `dashboard-pieces`, `authoring-pieces`,
  `workspaces-and-themes` and `ui-templates`. `world-map` shows the world's
  capitals on `stx_map`'s built-in Natural Earth map (see
  [The world map](#the-world-map)). Four bridge panels read ARINC 661 files
  through `GUIForms::A661` (`avionics-panel`, `naval-panel`, `radio-panel`,
  `engine-room-panel`), and in the devkit there is `mockup-factory`.
- **Showcase Views**, in the devkit: `process-control`, `data-workbench`,
  `touch-start`, `correspondence`, `code-zoom` (with its font sandbox) and
  `gui-host`: live audio through a chain of effects made with the GUI.Forms plug-in kit
  (`../views/gui_host/README.md`).

From the command line:

```sh
PocketReference --list-interfaces              # the catalogue as JSON
PocketReference --interface=operator-station   # open one as the main window
PocketReference --layout showcase              # the Showcase, for this run
PocketReference --screenshots shots            # shots/<id>.png for each
```

An interface that is a control tree (`InterfaceSpec::show` in
`src/interfaces/interface_catalogue.hpp`) is shown in place in the
Showcase; it is made when chosen and disposed when another replaces it. One
that is a whole window opens in its own: the devkit's views, the mockup
factory, and `plant-equipment`, which themes its window. The page mockups
are examples to look at and copy from; no automated test covers their
content.

The program's MCP lists and opens them too: `interface_list` and
`interface_open {"id": "node-graph"}`.

## The world map

`world-map` gives each region its own mark and joins nearby capitals into
numbered discs that split as the map zooms in; a click on a mark opens a fan
of cards, one per capital, turned on a dial. Drag or scroll to pan, use the
wheel or a pinch to zoom; a touch screen pans, pinches and flings. Two
controls of the program's own draw it, `MapView` and `FanOut` (`src/map/`):
the map's lines are cut into tiles of shared paths once, every pan, zoom or
data change lays the view out once, and painting replays that layout.
`tests/map_model_tests.cpp` checks its geometry without a window.

## Download

Builds for macOS, Windows and Linux are attached to each
[gui_forms_devkit release](https://github.com/malkuth-software/gui_forms_devkit/releases),
beside the demonstration programs.

## Building

In the devkit, Pocket Reference builds with everything else against the
prebuilt SDK (the devkit's `README.md` and user guide, `../docs/`). On its
own it needs an installed GUI.Forms SDK, 1.0 or later in major 1, and
LLVM 23:

```sh
cmake -S . -B build -G Ninja -DCMAKE_PREFIX_PATH=<sdk> \
  -DCMAKE_TOOLCHAIN_FILE=<sdk>/lib/cmake/GUIForms/llvm.cmake \
  -DPOCKET_REFERENCE_DOCS=<GUI.Forms checkout>
cmake --build build --target pocket-reference
```

The devkit's build requires `stx_map`, `GUIForms::A661` and
`GUIForms::Audio` in the SDK and stops at configure when one is missing
(`POCKET_REFERENCE_REQUIRE_PARTS`, on by default there). Built any other way,
without `stx_map` or `GUIForms::A661` the program leaves out the world map or
the bridge panels, and without the devkit's view libraries it leaves out the
views, GUI Host among them, with their Mockups menu entries. The rule is the
same on every platform.

The other ways to build it:

- `-DPOCKET_REFERENCE_TOOLKIT_SOURCE_DIR=<GUI.Forms checkout>` builds
  GUI.Forms (and the STXlib it brings) in the same tree, in place of an
  installed SDK; the checkout's docs are then the default
  `POCKET_REFERENCE_DOCS`.
- `-DPOCKET_REFERENCE_STX_SOURCE_DIR=<stx checkout>` takes `stx_map` from
  that checkout's `stx_map/`.
- `-DPOCKET_REFERENCE_TESTS=OFF` leaves out the tests.
- `POCKET_REFERENCE_CONTENT=ON`, for a program that already has GUI.Forms
  and shows the reference inside a window of its own (the malkuthsoft.com
  site's card), builds only the library `pocket_reference_content` on that
  program's GUI.Forms: no executable, tool, test or pack. The host adds
  `pocket_reference/` after its GUI.Forms, makes the frame
  (`ReferenceFrame`, from `forms/reference_frame.form`) and a
  `ReferenceBrowser` with `WindowUse::hosted`, which leaves the host
  window's title and keys alone, and compiles the theme package
  (`themes/pocket_reference`) itself.
- `-DPOCKET_REFERENCE_INTERFACES=OFF`, with `POCKET_REFERENCE_CONTENT`,
  builds the reference alone: no exhibits, mockups, views or World Map, so
  no Mockups menu and no Showcase layout (the site's web book).

The pages name the GUI.Forms build the program links. The reference docs come from the SDK itself when it ships them
(`share/GUIForms/docs/api` and `share/GUIForms/ledgers/controls.json`), and
otherwise from `POCKET_REFERENCE_DOCS`, a checkout of the same GUI.Forms
build: its version must match the SDK's, and `-DPOCKET_REFERENCE_COMMIT=<sha>`
makes the commit checked too. Docs of another build are refused. An SDK
ships only the API pages; the written books come from a checkout.
`-DPOCKET_REFERENCE_STXLIB_DOCS=<STXlib checkout>/docs` adds STXlib's pages.

`tools/package.py` makes the download for the host it runs on.

## The GUI.Forms family

This folder is the one Pocket Reference. The
[gui_forms_devkit](https://github.com/malkuth-software/gui_forms_devkit)
builds it with the other GUI.Forms programs and attaches it to each release.
[GUI.Forms](https://github.com/malkuth-software/gui_forms) is the toolkit and
holds the documentation the reference is made from.

## Licence

MIT; see `LICENSE` (owner's decision, 2026-11-24: Pocket Reference is the
all-in-one demonstrator and is MIT like GUI.Forms). The pack coder in
`pack_coder/` is copied from Pocket Library and is MIT in this copy. The
fonts, icons and runtime libraries a build ships come from the GUI.Forms SDK
and keep their own licences: `tools/package.py` copies the SDK's notices
(`share/licenses/GUIForms`) and, on macOS, the LLVM runtime's into each
package's `licenses/`. See `THIRD_PARTY_NOTICES.md`.
