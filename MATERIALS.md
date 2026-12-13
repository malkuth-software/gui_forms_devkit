# The local material studies

Open Gallery and choose Gallery, Green board, Slate or Nacre on its command strip. These are window-wide choices on the installed GUI.Forms Gallery model. Change Classic checkbox on Control spectrum or move the slider on Values and state, then switch finishes. The selection and control values belong to the one live model. Some special-purpose gallery controls own their own content or use a local theme override. Those keep that artwork. The original Theme settings gallery page still has its own controls for overriding themes.

In Pocket Reference use Mockups → Mockups → Euclid or Nacre. The same catalogue feeds --interface euclid, --interface nacre, --list-interfaces, the screenshot runner and interface_open. Each scene has a separate window. Nacre’s View → Switch theme changes only the sound editor.

## What is shared

The renderer in pocket_reference/src/mockups/materials/lib is shared by both programs. In Gallery, programs/materials/surfaces.cpp registers a C++ engine primitive and renders the material samples once. The three theme sheets select the stock and the surface treatment for each part. The Gallery has its own composition and adapts the material to its existing button, slider, choice and other part bounds. The Gallery uses prepared Nacre relief samples, including the held key and the cap, and state-dependent painting. The full spatial solver, per-instance support assemblies and menu sheet motion remain in Soundings.

Green board and Slate use a retained ground from lib/slate/board.cpp. There is no photographic background. The fields are generated in display space from a directional reflection, local slopes and broad variations. The green ground has overlapping sweeps, the stone has fractured planes. Euclid uses lib/slate/accent.cpp to draw above the ground. A bare board needs only the ground. The material engine uses the Dev Kit’s prebuilt GUI.Forms package and keeps the program’s library allocator.

## Scenes and assets

Euclid has four starting configurations. Drag any colored vertex. The buttons select starting positions, and subsequent drags are free. The constructions, measurements and readouts follow the geometry. Undo restores the last edit, Reset returns to the opening construction, and Bare board hides the accents. Left and Right switch surfaces on the empty board, and clicking it returns to the drawing. The geometry excludes coincident or nearly collinear vertices. Angles use tenths distributed by largest fractional remainder so the readings add to 180 degrees.

The letter masks in assets/materials/letters.bin came from the Euclid typesetter using Carlito, Kalam and Patrick Hand. Nacre’s plates.bin contains the illustrated and lettered coverage masks from the WebAssembly exhibit. Its six 48 kHz stereo recordings use the compact Vorbis editions and GUI.Forms Audio. The original credits and type licenses accompany the bundle. Nacre uses the portable two-pass transfer and letter masks here in place of the Mac-specific graphics and scaling backends. Each scene currently reads its assets at window creation. That can make the first opening slower than later interaction.

## Build and check

The working branch starts at Dev Kit 501cef0. On the project's M4, local.sh selects the 9a1460445 rollup and the restored consumer workspace. Override GUI_FORMS_DEVKIT_WORKSPACE to point at another prepared SDK workspace. The build invokes the normal Dev Kit guard. Run the instructions in AGENTS.md from the checkout, and include pocket-reference-interface-tests for the complete offscreen catalogue test.

The local Gallery switcher is wired to the Mac host. On another host the main work is to call atelier::install before the application, retain the result of atelier::attach for the lifetime of the Gallery window, and supply the theme files next to the program. The two scene factories live in Pocket Reference and do not depend on the Gallery executable. This integration has only been exercised on Apple silicon macOS.

The generated Gallery sheets are tracked. Run python3 programs/materials/sheets.py after changing the shared CSS template. The Mac bundle reads the resulting sheets under Contents/Resources/materials. An invalid sheet disables its button.

tests/atelier.py uses GUI.Forms/tools on PYTHONPATH. Run it with gallery or pocket from a temporary directory next to the two app bundles. It starts isolated MCP copies, writes captures, verifies state through switches, checks the actual Mockups submenu and opens both scenes through the book.
