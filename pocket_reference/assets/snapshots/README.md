# Snapshot pictures

Twelve pictures made for GUI.Forms, under this repository's MIT licence.

| File | Used as |
| --- | --- |
| `shore.png`, `dawn.png`, `dusk.png` | one view in three lights: the photographs of the snapshot studio, print workshop, open file and picture properties mockups |
| `shore_small.png`, `dawn_small.png`, `dusk_small.png` | their thumbnails |
| `new.png`, `open.png`, `compare.png`, `export.png`, `print.png`, `preview.png` | the snapshot studio's command images |

`CMakeLists.txt` embeds each file through `cmake/embed_text_file.cmake`; the
program loads them from memory and reads no file at run time.
