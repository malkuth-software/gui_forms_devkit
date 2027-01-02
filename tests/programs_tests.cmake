# The program suites that moved here from malkuth-software/gui_forms_tests
# with the programs (DEVKIT_DESIGN.md, step 7; cp14 decision 3). Include this
# file from the devkit's top-level CMakeLists.txt after the program targets
# (programs/, views/) are defined, with enable_testing() on. Each suite is
# configured only when the target it links exists: the devkit's models
# (programs/CMakeLists.txt, views/CMakeLists.txt) under their devkit names,
# gui_forms_devkit_lab_<lab>, gui_forms_devkit_view_<view> and
# gui_forms_devkit_file_manager_demoboard. The suites keep the names they
# had in gui_forms_tests.
#
# Include roots: programs/shell (program_options.hpp, gallery_staging.hpp,
# gallery_headless_capture.hpp), programs/labs (the labs), views/ (for
# "correspondence/..."), views/process_control, programs/ (for
# "file_manager_demoboard/src/..."), and tests/ (support/).
#
# Every suite here uses the installed SDK's public API only; the suites that
# read GUI.Forms' private sources or test lab/ controls stay in
# gui_forms_tests.
set(_gf_devkit_tests "${CMAKE_CURRENT_LIST_DIR}")
set(_gf_devkit_root "${CMAKE_CURRENT_LIST_DIR}/..")

# Adds suite `name` from tests/<source>, linking `libraries`, with the shell,
# labs and tests directories as include roots.
function(gui_forms_devkit_suite name source)
    add_executable(${name} ${_gf_devkit_tests}/${source})
    target_include_directories(${name} PRIVATE
        ${_gf_devkit_tests} ${_gf_devkit_root}/programs/shell ${_gf_devkit_root}/programs/labs
        ${_gf_devkit_root}/views)
    target_link_libraries(${name} PRIVATE ${ARGN})
    add_test(NAME ${name} COMMAND ${name})
endfunction()

# The demo programs' shared command line (programs/shell/program_options.hpp).
gui_forms_devkit_suite(gui_forms_program_options_tests program_options_tests.cpp GUIForms::Controls)

foreach(_gf_lab IN ITEMS visual_inspector_lab layered_material_lab typography_scale_lab
        responsive_tracks_lab connected_controls_lab seam_proximity_lab)
    if(TARGET gui_forms_devkit_lab_${_gf_lab})
        gui_forms_devkit_suite(gui_forms_${_gf_lab}_tests ${_gf_lab}_tests.cpp gui_forms_devkit_lab_${_gf_lab})
    endif()
endforeach()

if(TARGET gui_forms_devkit_view_process_control)
    # The process-control demonstrator's window: its dialog, sheet and strip.
    gui_forms_devkit_suite(gui_forms_process_control_tests process_control_tests.cpp
        gui_forms_devkit_view_process_control)
    target_include_directories(gui_forms_process_control_tests PRIVATE ${_gf_devkit_root}/views/process_control)
endif()

# The demonstrator views: Code Zoom (its C++ language, zoom, bench report
# and sheet), the data workbench (find panel, sort, column chooser, layouts,
# summaries, dashboard) and Touch Start (its touch input and tiles).
foreach(_gf_view IN ITEMS code_zoom data_workbench touch_start)
    if(TARGET gui_forms_devkit_view_${_gf_view})
        gui_forms_devkit_suite(gui_forms_${_gf_view}_tests ${_gf_view}_tests.cpp gui_forms_devkit_view_${_gf_view})
    endif()
endforeach()

# The code-zoom font sandbox: every shipped face listed, its licence found,
# and a family change measured by the text engine (an off-screen raster, so
# GUIForms::Application).
if(TARGET gui_forms_devkit_view_code_zoom)
    gui_forms_devkit_suite(gui_forms_code_zoom_font_tests code_zoom_font_tests.cpp gui_forms_devkit_view_code_zoom
        GUIForms::Application)
    gui_forms_use_library_allocator(gui_forms_code_zoom_font_tests)
endif()

# GUI_Host's MCP tools make the changes the window's gestures make (a class
# test over seeded sequences; no window, no audio device).
if(TARGET gui_forms_devkit_view_gui_host)
    gui_forms_devkit_suite(gui_forms_gui_host_tools_tests gui_host_tools_tests.cpp gui_forms_devkit_view_gui_host)
    # What it offers and plays: kit effects that never jump, and VST3 bundles
    # answered from their files, none offered (a class test; no audio device).
    gui_forms_devkit_suite(gui_forms_gui_host_effects_tests gui_host_effects_tests.cpp gui_forms_devkit_view_gui_host)
endif()

if(TARGET gui_forms_devkit_view_correspondence)
    gui_forms_devkit_suite(gui_forms_correspondence_tests correspondence_tests.cpp gui_forms_devkit_view_correspondence)
    gui_forms_devkit_suite(gui_forms_correspondence_interaction_tests correspondence_interaction_tests.cpp
        gui_forms_devkit_view_correspondence)
endif()

if(TARGET gui_forms_devkit_file_manager_demoboard)
    gui_forms_devkit_suite(gui_forms_file_manager_demoboard_tests file_manager_demoboard/demoboard_tests.cpp
        gui_forms_devkit_file_manager_demoboard)
    target_include_directories(gui_forms_file_manager_demoboard_tests PRIVATE ${_gf_devkit_root}/programs)
    add_test(NAME gui_forms_file_manager_demoboard_public_policy
        COMMAND ${CMAKE_COMMAND}
            -DDEMOBOARD_DIRECTORY=${_gf_devkit_root}/programs/file_manager_demoboard
            -P ${_gf_devkit_tests}/cmake/check_demoboard_boundaries.cmake)
endif()

# The Gallery programs' headless page capture, one suite for each program (--page <id> --capture <png> --headless;
# programs/shell/gallery_headless_capture.hpp). The installed Application
# library holds OffscreenRaster::create and the embedded font pack, so an
# empty font directory looks where the hosts look.
if(TARGET GUIForms::GalleryControls)
    gui_forms_devkit_suite(gui_forms_gallery_controls_headless_capture_tests gallery_headless_capture_tests.cpp
        GUIForms::GalleryControls GUIForms::Application)
    target_compile_definitions(gui_forms_gallery_controls_headless_capture_tests PRIVATE
        GUI_FORMS_TEST_FONT_DIR="" GUI_FORMS_GALLERY_PROGRAM=controls)
    gui_forms_use_library_allocator(gui_forms_gallery_controls_headless_capture_tests)
endif()
if(TARGET GUIForms::GalleryGraphics)
    gui_forms_devkit_suite(gui_forms_gallery_graphics_headless_capture_tests gallery_headless_capture_tests.cpp
        GUIForms::GalleryGraphics GUIForms::Application)
    target_compile_definitions(gui_forms_gallery_graphics_headless_capture_tests PRIVATE
        GUI_FORMS_TEST_FONT_DIR="" GUI_FORMS_GALLERY_PROGRAM=graphics GUI_FORMS_GALLERY_GRAPHICS_SUITE)
    gui_forms_use_library_allocator(gui_forms_gallery_graphics_headless_capture_tests)
endif()

# Pocket Reference's book as help: every page a record the help pass takes
# whole, every address an anchor of its record's page, every link reaching
# its record (pocket_reference/CMakeLists.txt builds the suite).
if(TARGET pocket-reference-help-tests)
    add_test(NAME pocket_reference_help_tests COMMAND pocket-reference-help-tests)
endif()
# Its book: the engine and the four agent tools against the oracle's golden
# replies over a fixture.
if(TARGET pocket-reference-index-tests)
    add_test(NAME pocket_reference_index_tests COMMAND pocket-reference-index-tests)
endif()
# Its built pack's figures: every drawing decodes, reads without text and
# paints at 1x and 2x, and no book figure is shipped as PNGs while its
# outlined SVG exists (built only with POCKET_REFERENCE_DOCS).
if(TARGET pocket-reference-pack-tests)
    add_test(NAME pocket_reference_pack_tests COMMAND pocket-reference-pack-tests)
endif()
# Its interfaces: --list-interfaces names every one, each lays out and
# draws at its default size, and the exhibits' models behave.
if(TARGET pocket-reference-interface-tests)
    add_test(NAME pocket_reference_interface_tests COMMAND pocket-reference-interface-tests)
endif()
# Its pages under the devkit's layout audit (harness/layout_audit): no
# layout runs with its inputs unchanged while scrolling, hovering, resizing.
if(TARGET pocket-reference-layout-audit-tests)
    add_test(NAME pocket_reference_layout_audit_tests COMMAND pocket-reference-layout-audit-tests)
endif()
# Its World Map mockup's model, without a window.
if(TARGET pocket-reference-map-model-tests)
    add_test(NAME pocket_reference_map_model_tests COMMAND pocket-reference-map-model-tests)
endif()
# Its plant-equipment exhibit: the program's own control types and the two
# theme packages it ships for them.
if(TARGET pocket-reference-plant-tests)
    add_test(NAME pocket_reference_plant_tests COMMAND pocket-reference-plant-tests)
endif()

# Each program bundle or folder carries the font licences and no face file
# (font pack stage 4).
foreach(_gf_program IN ITEMS gui_forms_controls_program gui_forms_graphics_program gui_forms_correspondence
        gui_forms_visual_inspector_lab
        gui_forms_layered_material_lab gui_forms_custom_chrome_lab gui_forms_typography_scale_lab
        gui_forms_responsive_tracks_lab gui_forms_connected_controls_lab gui_forms_seam_proximity_lab)
    if(APPLE AND TARGET ${_gf_program})
        add_test(NAME ${_gf_program}_font_policy
            COMMAND ${CMAKE_COMMAND}
                -DFONT_DIRECTORY=$<TARGET_BUNDLE_CONTENT_DIR:${_gf_program}>/Resources/fonts
                -P ${_gf_devkit_tests}/cmake/check_gallery_fonts.cmake)
    endif()
endforeach()
