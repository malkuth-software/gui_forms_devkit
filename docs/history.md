# Where the code came from

The devkit was assembled from three repositories. These tables record
where each part came from and what moved out of GUI.Forms.

## The histories

| Path | Source | History |
|---|---|---|
| root | new | this repository's own |
| `pocket_reference/` | malkuth-software/pocket_reference main 3328697, relicensed to MIT (936bcb5) | all 13 commits plus the relicence, merged with `--allow-unrelated-histories` |
| `pocket_reference/src/map/`, `tests/map_model_tests.cpp`, `tools/test_package.py` | malkuth-software/pocket_reference e9db0c1, relicensed to MIT | none: a plain copy, the last code taken from that repository |
| `programs/`, `views/` | malkuth-software/gui_forms main 8b920c0f2 (1.0.3) | the 308 commits touching the moving paths (filter-repo `--path` then `--path-rename`), merged the same way |
| `harness/` | template_harness, see `harness/README.md` | none: a plain copy |

## What came from gui_forms

| gui_forms path | Here |
|---|---|
| `demo/{code_zoom,correspondence,data_workbench,process_control,touch_start}/` | `views/<id>/` |
| `demo/program_options.hpp`, `gallery_staging.hpp`, `gallery_headless_capture.hpp` | `programs/shell/` |
| `demo/*_lab.{cpp,hpp}` (nine labs), `demo/visual_inspector_poll.hpp` | `programs/labs/` |
| `src/host/{macos,windows,linux}/*_main.*` except `windows/menu_probe_main.cpp` | `programs/host/<os>/` |
| `file_manager_demoboard/` | `programs/file_manager_demoboard/` |
| `packaging/{programs.json,deb_control.in,linux_desktop.in,windows_installer.nsi.in}` | `programs/packaging/` (moved) |
| `packaging/licenses.json`, `packaging/licenses/` | `programs/packaging/` (copied: the SDK and the STXlib package read them too) |
| `tools/{package_programs,smoke_package,test_package_programs}.py` | `programs/tools/` |
| `tools/{publication_version,check_mcp_launch}.py` | `programs/tools/` (copied: the package and smoke tools import them) |

Kept in gui_forms, against the first cut of the design, because the
installed Gallery models (then one `GalleryModel` component) or their `Lab`
and `DemoControls` dependencies build them (CMakeLists.txt, `gui_forms_gallery_model`):
`demo/gallery.cpp`, `gallery.hpp`, `gallery_instrument.*`, `gallery_parts.*`,
`gallery_assets.hpp`, `gallery.form`, `gallery_form_pages.form`,
`demo/composites/`, `demo/themes/{gallery,industrial,gost_paints}`,
`demo/lab_controls/` and `lab/`. `windows/menu_probe_main.cpp` stays too: it
is gui_forms_tests' menu probe, not a program.
