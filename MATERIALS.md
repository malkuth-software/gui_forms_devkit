# The local material studies

Nacre and Euclid are GUI.Forms themes: the built-in packages `nacre` and `euclid` (GUI.Forms assets/themes) appear in the Gallery's Theme settings list and its Workspaces theme gallery on every host, and load in any program by `--theme <package directory>`. The comparison below is the separate material study.

Open Gallery and choose Gallery, Green board, Slate or Nacre on its command strip. These are window-wide choices on the installed GUI.Forms Gallery model. Change Classic checkbox on Control spectrum or move the slider on Values and state, then switch finishes. The selection and control values belong to the one live model. Some special-purpose gallery controls own their own content or use a local theme override. Those keep that artwork. The original Theme settings gallery page still has its own controls for overriding themes.

In Pocket Reference use Mockups → Mockups → Euclid or Nacre. The same catalogue feeds --interface euclid, --interface nacre, --list-interfaces, the screenshot runner and interface_open. Each scene has a separate window. Nacre’s View → Switch theme changes only the sound editor.

## What is shared

The renderer in pocket_reference/src/mockups/materials/lib is shared by both programs. In Gallery, programs/materials/surfaces.cpp registers a C++ engine primitive and renders the material samples once. The three theme sheets select the stock and the surface treatment for each part. The Gallery has its own composition and adapts the material to its existing button, slider, choice and other part bounds. The Gallery uses prepared Nacre relief samples, including the held key and the cap, and state-dependent painting. The full spatial solver, per-instance support assemblies and menu sheet motion remain in Soundings.

Green board and Slate use a retained ground from lib/slate/board.cpp. There is no photographic background. The fields are generated in display space from a directional reflection, local slopes and broad variations. The green ground has overlapping sweeps, the stone has fractured planes. Euclid uses lib/slate/accent.cpp to draw above the ground. A bare board needs only the ground. The material engine uses the Dev Kit’s prebuilt GUI.Forms package and keeps the program’s library allocator.

## Scenes and assets

Euclid has four starting configurations. Drag any colored vertex. The buttons select starting positions, and subsequent drags are free. The constructions, measurements and readouts follow the geometry. Undo restores the last edit, Reset returns to the opening construction, and Bare board hides the accents. Left and Right switch surfaces on the empty board, and clicking it returns to the drawing. The geometry excludes coincident or nearly collinear vertices. Angles use tenths distributed by largest fractional remainder so the readings add to 180 degrees.

Both scenes draw at device pixels. Each sizes its live surface to its client rectangle times the window's scale and draws every pixel of it, so nothing is resampled and nothing is baked at one scale. Nacre's page keeps its 1536 by 1024 design space: the sheet solver runs on its design lattice, and the lighting, paper, marks and folds are evaluated at each device pixel through a uniform, centred fit (nacre::Viewport). Euclid's board was already generated at device size; its chalk is drawn there too.

All text in both scenes is GUI.Forms text. The scenes record labels (text, place, size, face, colour) and a Lettering control on the overlay plane draws them with the painter's text call, so the text engine shapes, falls back and scales them. The faces are the bundled Carlito and Tinos. The sheet's fabric uses stxlib::conv for its random bend field and its plate solver from stxlib::drape (the obstacle-projected Nesterov relaxation, moved into STXlib from this scene); see the fabric examination for why the solver is new work.

Nacre's sheet is a GUI.Forms GridPanel (nacre/sheet_grid.hpp). Its tracks are drawn up from the lines the parts' areas declare, in proportion to the page, so the grid lays the controls out at the studio's scale. Its wells give the frame: the spine, lip, rim, bank, slot and divider. Each part's height above the sheet is the depth of its relief. After a layout that changed them, the studio reads back where the grid placed each control and each well, and solves the sheet over that geometry. The theme keeps the material's response (`--tension`, `--finish`). The 30 creases (nacre/design_geometry.hpp) and each control's solids (nacre/arrangement.hpp) are material shape, which belongs to painting rather than layout, so they stay in the scene's code.

Euclid draws only when its surface's pacer grants a frame: a change arms the pacer, a shown frame grants the next, and with nothing pending it idles. A drag redraws the construction; its controls are placed again when the drag ends. The six 48 kHz stereo recordings use the compact Vorbis editions and GUI.Forms Audio; their credits are in assets/materials.

Not yet done: Nacre's illustrations and the Euclid hand face return as vector drawings and a bundled face (Tinos italic stands in); chalk texture on Euclid's text is gone with the masks; the Gallery's material samples (programs/materials/surfaces.cpp) still render at one scale.

## Build and check

pocket-reference-material-tests checks three classes: no theme or scene asset is a baked raster, both scenes render at 100%, 150% and 200% with GUI.Forms text, and Euclid's frames follow its pacer and rest. pocket-reference-interface-tests opens every interface off screen.

The Gallery's comparison is mounted by its shell on every host (programs/shell/gallery_materials.hpp): each host's main calls install_gallery_materials before the application and keeps the result of attach_gallery_materials for the Gallery window's life. The devkit links it, and defines GALLERY_MATERIALS, wherever Pocket Reference's material library is built; without it both calls do nothing. The two scene factories live in Pocket Reference and do not depend on the Gallery executable.

The generated Gallery sheets are tracked. Run python3 programs/materials/sheets.py after changing the shared CSS template. The Gallery reads them from Contents/Resources/materials in its macOS bundle and from materials beside the executable on Linux and Windows; the build copies them there. A missing or invalid sheet disables its button.

tests/atelier.py uses GUI.Forms/tools on PYTHONPATH. Run it with gallery or pocket from a temporary directory next to the two app bundles. It starts isolated MCP copies, writes captures, verifies state through switches, checks the actual Mockups submenu and opens both scenes through the book.
