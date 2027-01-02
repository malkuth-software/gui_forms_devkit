# SPDX-License-Identifier: MIT
# Pocket Reference: the book of GUI.Forms as a program. Its pages are
# generated from GUI.Forms' docs (POCKET_REFERENCE_DOCS: a GUI.Forms checkout,
# which gives the whole book, or an installed SDK, which ships only the API
# reference under share/GUIForms), and from STXlib's pages when
# POCKET_REFERENCE_STXLIB_DOCS names them; each control page's figure is that
# control's stock specimen rendered through the SDK, and the whole is coded
# into reference.pack with the coder in pack_coder/ (copied from Pocket
# Library).
cmake_minimum_required(VERSION 3.25)
project(PocketReference VERSION 0.1.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# GUI.Forms, one of three ways:
# - POCKET_REFERENCE_CONTENT: Pocket Reference's content for a program that
#   has GUI.Forms already and shows the reference inside a window of its own
#   (the malkuthsoft.com site's card): the library pocket_reference_content
#   on the host's toolkit, with no executable, tool, test or pack. The host
#   makes the frame and the browser itself (src/reference_browser.hpp,
#   WindowUse::hosted) and compiles the theme package.
# - POCKET_REFERENCE_TOOLKIT_SOURCE_DIR: a GUI.Forms source tree built in
#   this tree (it brings STXlib).
# - otherwise the installed SDK on CMAKE_PREFIX_PATH (the devkit's build).
option(POCKET_REFERENCE_CONTENT "Only the reference's libraries, for a program that hosts it" OFF)
set(POCKET_REFERENCE_TOOLKIT_SOURCE_DIR "" CACHE PATH "A GUI.Forms source tree, built in this tree")
set(pocket_reference_sdk_prefix "")
set(pocket_reference_default_docs "")
if(POCKET_REFERENCE_CONTENT)
  if(NOT TARGET GUIForms::Application)
    message(FATAL_ERROR "POCKET_REFERENCE_CONTENT: add Pocket Reference after the host's GUI.Forms")
  endif()
elseif(POCKET_REFERENCE_TOOLKIT_SOURCE_DIR)
  set(GUI_FORMS_BUILD_GALLERY OFF CACHE BOOL "" FORCE)
  set(GUI_FORMS_BUILD_TESTS OFF CACHE BOOL "" FORCE)
  set(GUI_FORMS_ENABLE_HARFBUZZ_TEXT ON CACHE BOOL "" FORCE)
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(GUI_FORMS_ENABLE_LINUX_HOST ON CACHE BOOL "" FORCE)
  endif()
  add_subdirectory("${POCKET_REFERENCE_TOOLKIT_SOURCE_DIR}" toolkit EXCLUDE_FROM_ALL)
  set(GUIForms_FONT_DIR "${POCKET_REFERENCE_TOOLKIT_SOURCE_DIR}/assets/fonts")
  # The toolkit's add_subdirectory scope keeps the theme embed script's
  # directory to itself, so name it here as well.
  set(GUI_FORMS_THEME_EMBED_SCRIPT "${POCKET_REFERENCE_TOOLKIT_SOURCE_DIR}/cmake/GUIFormsThemeEmbed.cmake")
  set(pocket_reference_default_docs "${POCKET_REFERENCE_TOOLKIT_SOURCE_DIR}")
else()
  # Keep the selected SDK ahead of ambient headers from another SDK.
  set(CMAKE_NO_SYSTEM_FROM_IMPORTED ON)
  find_package(GUIForms 1.0 CONFIG REQUIRED COMPONENTS Application)
  set_property(TARGET GUIForms::Application PROPERTY IMPORTED_NO_SYSTEM TRUE)
  # The SDK's own reference docs, when it installs them
  # (share/GUIForms/docs/api beside share/GUIForms/ledgers/controls.json);
  # otherwise POCKET_REFERENCE_DOCS names a checkout of the same build.
  get_filename_component(pocket_reference_sdk_prefix "${GUIForms_DIR}/../../.." ABSOLUTE)
  if(EXISTS "${pocket_reference_sdk_prefix}/share/GUIForms/docs/api"
     AND EXISTS "${pocket_reference_sdk_prefix}/share/GUIForms/ledgers/controls.json")
    set(pocket_reference_default_docs "${pocket_reference_sdk_prefix}")
  endif()
endif()
# The optional parts (the bridge panels on GUIForms::A661, the World Map on
# stx_map, GUI Host on GUIForms::Audio): required in the devkit's build,
# whose SDK has them all, and left out with their Mockups menu entries
# otherwise. A build option, the same on every platform.
if(PROJECT_IS_TOP_LEVEL OR POCKET_REFERENCE_CONTENT)
  set(pocket_reference_require_default OFF)
else()
  set(pocket_reference_require_default ON)
endif()
option(POCKET_REFERENCE_REQUIRE_PARTS "Stop the configure when an optional part is missing"
       ${pocket_reference_require_default})
option(POCKET_REFERENCE_TESTS "Build Pocket Reference's tests" ON)
# The interfaces: the exhibits, the mockups, the showcase views and the World
# Map, which the Mockups menu and the Showcase layout open. OFF builds the
# reference alone (the malkuthsoft.com site's web book): no Mockups menu, no
# Showcase layout, and pocket_reference_interfaces and the map are not
# built. The program and its tests open the interfaces, so OFF is for
# POCKET_REFERENCE_CONTENT only. A build option, the same on every platform.
option(POCKET_REFERENCE_INTERFACES "Build the exhibits, mockups, views and World Map the Mockups menu opens" ON)
if(NOT POCKET_REFERENCE_INTERFACES AND NOT POCKET_REFERENCE_CONTENT)
  message(FATAL_ERROR "POCKET_REFERENCE_INTERFACES=OFF builds only the content library: "
                      "the program and its tests need the interfaces (set POCKET_REFERENCE_CONTENT=ON)")
endif()
if(POCKET_REFERENCE_CONTENT)
  set(POCKET_REFERENCE_TESTS OFF)
endif()
if(NOT TARGET stxlib::algorithms)
  find_package(stxlib CONFIG REQUIRED)
endif()
find_package(Python3 COMPONENTS Interpreter REQUIRED)

set(POCKET_REFERENCE_DOCS "${pocket_reference_default_docs}" CACHE PATH
    "The GUI.Forms checkout or SDK prefix whose reference docs the pack is made from (the SDK when it ships them, by default)")
# A relative POCKET_REFERENCE_DOCS (the lockstep's .sdk/gui-forms-docs) is
# the workspace's: made absolute here, since the pack's build rules run in
# the build tree and would read it from there.
if(POCKET_REFERENCE_DOCS AND NOT IS_ABSOLUTE "${POCKET_REFERENCE_DOCS}")
  cmake_path(ABSOLUTE_PATH POCKET_REFERENCE_DOCS BASE_DIRECTORY "${CMAKE_SOURCE_DIR}" NORMALIZE)
endif()
set(POCKET_REFERENCE_COMMIT "" CACHE STRING
    "The GUI.Forms commit the program is built against, which the pages name (the docs checkout's HEAD by default)")
set(POCKET_REFERENCE_STXLIB_DOCS "" CACHE PATH
    "A folder of STXlib's pages (an STXlib checkout's docs/) the book takes as its STXlib part; empty for none")

add_library(pocket_reference_coder STATIC pack_coder/lz_coder.cpp pack_coder/sha256.cpp)
target_compile_features(pocket_reference_coder PUBLIC cxx_std_20)

if(NOT POCKET_REFERENCE_CONTENT)
  add_executable(pocket-reference-pack tools/pack_main.cpp)
  target_link_libraries(pocket-reference-pack PRIVATE pocket_reference_coder)

  # Renders the stock specimen of each control a page shows a figure of.
  add_executable(pocket-reference-figures tools/figures_main.cpp)
  target_link_libraries(pocket-reference-figures PRIVATE GUIForms::Application)

  # The two build-time tools above, as the pack's rules run them: these
  # targets in a native build; in a cross build, which cannot run what it
  # compiles, a native build's (GUI.Forms' host-tool mechanism,
  # GUIFormsHostTools.cmake: GUI_FORMS_HOST_TOOLS_DIR names that build, and a
  # missing tool stops the configure). Their outputs do not depend on the
  # target: the figures are drawn headless in the windows-professional theme
  # whatever the platform, and the pack's words are little-endian
  # (tools/pack_main.cpp). The form compiler gui_forms_add_form runs (below)
  # resolves through the same mechanism.
  if(COMMAND gui_forms_add_host_tool)
    gui_forms_add_host_tool(pocket-reference-figures pocket-reference-figures)
    gui_forms_add_host_tool(pocket-reference-pack pocket-reference-pack)
  elseif(CMAKE_CROSSCOMPILING)
    message(FATAL_ERROR "A cross build of Pocket Reference runs its build-time tools from a native build, "
                        "which needs a GUI.Forms with GUIFormsHostTools.cmake (cmake/HostTools.cmake)")
  endif()
endif()

# package_parts.txt lists the third-party parts the program holds beyond the
# SDK's, empty for none: tools/package.py ships their notices.
set(pocket_reference_parts "")
if(POCKET_REFERENCE_INTERFACES)
  # The interfaces the Mockups menu, --interface and --screenshots open
  # (src/interfaces/interface_catalogue.hpp): the exhibits, the chat-stress
  # mockup, the page mockups, the catalogue and its launcher. The
  # plant-equipment exhibit brings the program's own control types, its effect program and the two
  # theme packages it ships (themes/plant_daylight, themes/plant_night). In the devkit the catalogue also
  # lists the showcase views and the mockup factory, from the devkit's view
  # libraries (views/), when every one of them is built.
  add_library(pocket_reference_interfaces STATIC
    src/exhibits/plant_model.cpp src/exhibits/operator_station.cpp
    src/exhibits/signal_model.cpp src/exhibits/signal_analyser.cpp
    src/exhibits/claim_rules.cpp src/exhibits/claim_form.cpp
    src/exhibits/node_dataflow.cpp src/exhibits/node_graph_exhibit.cpp
    src/exhibits/plant_controls.cpp src/exhibits/plant_effects.cpp src/exhibits/plant_equipment.cpp
    src/exhibits/plant_primitives.cpp
    src/mockups/chat_stress.cpp src/mockups/frame_meter.cpp src/mockups/speed_stage.cpp src/mockups/market_board.cpp
    src/mockups/card_stream.cpp src/mockups/tile_sweep.cpp
    src/mockups/mockup_page.cpp src/mockups/snapshot_pictures.cpp
    src/mockups/snapshot_studio.cpp src/mockups/playback_desk.cpp src/mockups/print_workshop.cpp
    src/mockups/open_file.cpp src/mockups/mail_desk.cpp src/mockups/picture_properties.cpp
    src/mockups/editor_preferences.cpp src/mockups/lookups_and_pickers.cpp src/mockups/media_and_motion.cpp
    src/mockups/navigation_patterns.cpp src/mockups/dashboard_pieces.cpp src/mockups/authoring_pieces.cpp
    src/mockups/workspaces_and_themes.cpp src/mockups/ui_templates.cpp
    src/interfaces/interface_catalogue.cpp src/interfaces/interface_launcher.cpp)
  target_compile_features(pocket_reference_interfaces PUBLIC cxx_std_20)
  target_include_directories(pocket_reference_interfaces PUBLIC src)
  target_link_libraries(pocket_reference_interfaces PUBLIC GUIForms::Application)
  # The trip beacon is an effect program: the GUI.Forms plugin's effect pass
  # bounds and records it where the toolchain loads the plugin. Unverified, a
  # theme may not select it, and the pump's lamp is drawn without it.
  if(COMMAND gui_forms_verify_effects)
    gui_forms_verify_effects(pocket_reference_interfaces SOURCES src/exhibits/plant_effects.cpp)
  endif()
  # The plant-equipment exhibit's two rooms, packages the program ships and
  # swaps at run time, each checked at build time with the program's own
  # control types and primitive from its declarations file
  # (plant_equipment.controls, written by write_control_declarations; the
  # plant tests hold it equal to what the code declares). Each package is
  # checked alone, as the exhibit compiles it.
  gui_forms_add_theme(pocket_reference_interfaces themes/plant_daylight FUNCTION plant_daylight_theme
                      NAMESPACE pocket_reference)
  gui_forms_add_theme(pocket_reference_interfaces themes/plant_night FUNCTION plant_night_theme
                      NAMESPACE pocket_reference)
  gui_forms_add_theme_check(pocket_reference_interfaces themes/plant_daylight BASE windows-professional
                            CONTROLS plant_equipment.controls)
  gui_forms_add_theme_check(pocket_reference_interfaces themes/plant_night BASE windows-professional
                            CONTROLS plant_equipment.controls)
  # The page mockups (src/mockups/mockup_pages.hpp): their screens written as
  # form documents, their theme and the pictures they show.
  foreach(page
          "snapshot-studio|SnapshotStudio" "playback-desk|PlaybackDesk" "print-workshop|PrintWorkshop"
          "open-file|OpenFile" "mail-desk|MailDesk" "picture-properties|PictureProperties"
          "editor-preferences|EditorPreferences")
    string(REPLACE "|" ";" page "${page}")
    list(GET page 0 page_id)
    list(GET page 1 page_class)
    string(REPLACE "-" "_" page_source "${page_id}")
    gui_forms_add_form(pocket_reference_interfaces forms/mockups/${page_id}.form
      CLASS ${page_class}Document NAMESPACE pocket_reference::mockups
      USED_BY src/mockups/${page_source}.cpp)
  endforeach()
  foreach(template "sign-in|SignIn" "settings|Settings" "record|Record" "dashboard|Dashboard")
    string(REPLACE "|" ";" template "${template}")
    list(GET template 0 template_id)
    list(GET template 1 template_class)
    gui_forms_add_form(pocket_reference_interfaces forms/mockups/template-${template_id}.form
      CLASS Template${template_class}Document NAMESPACE pocket_reference::mockups
      USED_BY src/mockups/ui_templates.cpp)
  endforeach()
  gui_forms_add_theme(pocket_reference_interfaces themes/mockups CHECK
    FUNCTION mockups_theme_package NAMESPACE pocket_reference::mockups
    FORMS forms/mockups/snapshot-studio.form forms/mockups/playback-desk.form forms/mockups/print-workshop.form
          forms/mockups/open-file.form forms/mockups/mail-desk.form forms/mockups/picture-properties.form
          forms/mockups/editor-preferences.form)
  set(pocket_reference_pictures "${CMAKE_CURRENT_BINARY_DIR}/mockup_pictures")
  file(MAKE_DIRECTORY "${pocket_reference_pictures}")
  foreach(picture shore dawn dusk shore_small dawn_small dusk_small new compare export open print preview)
    set(picture_file "${CMAKE_CURRENT_SOURCE_DIR}/assets/snapshots/${picture}.png")
    set(picture_include "${pocket_reference_pictures}/snapshot_${picture}.inc")
    add_custom_command(OUTPUT "${picture_include}"
      COMMAND "${CMAKE_COMMAND}" "-DSOURCE=${picture_file}" "-DNAME=${picture}.png" "-DOUTPUT=${picture_include}"
              -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_text_file.cmake"
      DEPENDS "${picture_file}" "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_text_file.cmake"
      VERBATIM)
    target_sources(pocket_reference_interfaces PRIVATE "${picture_include}")
  endforeach()
  target_include_directories(pocket_reference_interfaces PRIVATE "${pocket_reference_pictures}")
  # The four bridge panels, whose ARINC 661 halves GUIForms::A661 reads. The
  # devkit's SDK always has that component, so there a missing one stops the
  # configure; this folder built alone against another SDK leaves them out.
  if(NOT TARGET GUIForms::A661)
    if(POCKET_REFERENCE_REQUIRE_PARTS)
      message(FATAL_ERROR "The GUI.Forms ${pocket_reference_sdk_prefix} has no GUIForms::A661, which Pocket "
                          "Reference's bridge panels need: use a GUI.Forms built with GUI_FORMS_BUILD_A661")
    endif()
    message(STATUS "Pocket Reference: no GUIForms::A661, so no bridge panels")
  else()
    set(pocket_reference_bridge_pages src/mockups/avionics_panel.cpp src/mockups/naval_panel.cpp
                                      src/mockups/radio_panel.cpp src/mockups/engine_room_panel.cpp)
    target_sources(pocket_reference_interfaces PRIVATE src/mockups/bridge_parts.cpp src/mockups/bridge_a661.cpp
                                                       ${pocket_reference_bridge_pages})
    set(pocket_reference_bridge_composites "")
    foreach(control
            "alert-button|AlertButton" "alert-row|AlertRow" "attitude|Attitude" "bar-gauge|BarGauge"
            "brilliance|Brilliance" "command-lever|CommandLever" "frequency|Frequency" "heading|Heading"
            "mode-key|ModeKey" "radial-gauge|RadialGauge" "rate-of-turn|RateOfTurn" "readout|Readout"
            "rudder|Rudder" "setpoint-readout|SetpointReadout" "switch-unit|SwitchUnit" "top-bar|TopBar")
      string(REPLACE "|" ";" control "${control}")
      list(GET control 0 control_id)
      list(GET control 1 control_class)
      string(REPLACE "-" "_" control_header "${control_id}")
      gui_forms_add_control(pocket_reference_interfaces forms/bridge/bridge-${control_id}.control
        CLASS Bridge${control_class} NAMESPACE pocket_reference::mockups::bridge
        USED_BY ${pocket_reference_bridge_pages})
      list(APPEND pocket_reference_bridge_composites
           "forms/bridge/bridge-${control_id}.control,pocket_reference::mockups::bridge::Bridge${control_class},bridge_${control_header}_control.hpp")
    endforeach()
    foreach(panel "avionics-panel|AvionicsPanel" "naval-panel|NavalPanel" "radio-panel|RadioPanel"
                  "engine-room-panel|EngineRoomPanel")
      string(REPLACE "|" ";" panel "${panel}")
      list(GET panel 0 panel_id)
      list(GET panel 1 panel_class)
      string(REPLACE "-" "_" panel_source "${panel_id}")
      gui_forms_add_form(pocket_reference_interfaces forms/mockups/${panel_id}.form
        CLASS ${panel_class}Document NAMESPACE pocket_reference::mockups
        USED_BY src/mockups/${panel_source}.cpp
        COMPOSITES ${pocket_reference_bridge_composites})
    endforeach()
    gui_forms_add_theme(pocket_reference_interfaces themes/lodestar CHECK
      FUNCTION lodestar_theme_package NAMESPACE pocket_reference::mockups
      FORMS forms/mockups/avionics-panel.form forms/mockups/naval-panel.form forms/mockups/radio-panel.form
            forms/mockups/engine-room-panel.form)
    target_link_libraries(pocket_reference_interfaces PRIVATE GUIForms::A661)
    target_compile_definitions(pocket_reference_interfaces PRIVATE POCKET_REFERENCE_BRIDGE_PANELS)
  endif()
  # The World Map mockup (src/map/): the model, the tiles, the two controls and
  # the page around them, over stx_map: a local stx checkout
  # (POCKET_REFERENCE_STX_SOURCE_DIR), else the package the GUI.Forms SDK
  # carries with its other stx packages. As with GUIForms::A661, the devkit's
  # build requires it.
  set(POCKET_REFERENCE_STX_SOURCE_DIR "" CACHE PATH "A local stx checkout to take stx_map from")
  if(NOT TARGET stx_map::stx_map AND POCKET_REFERENCE_STX_SOURCE_DIR)
    add_subdirectory("${POCKET_REFERENCE_STX_SOURCE_DIR}/stx_map" stx_map EXCLUDE_FROM_ALL)
  endif()
  if(NOT TARGET stx_map::stx_map)
    find_package(stx_map 1.0 CONFIG QUIET HINTS "${pocket_reference_sdk_prefix}")
  endif()
  if(NOT TARGET stx_map::stx_map)
    if(POCKET_REFERENCE_REQUIRE_PARTS)
      message(FATAL_ERROR "The GUI.Forms ${pocket_reference_sdk_prefix} has no stx_map 1.x package, which "
                          "Pocket Reference's World Map needs: use an SDK that installs stx_map with its stx packages, "
                          "or name an stx checkout in POCKET_REFERENCE_STX_SOURCE_DIR")
    endif()
    message(STATUS "Pocket Reference: no stx_map, so no World Map")
  else()
    add_library(pocket_reference_map STATIC
      src/map/capitals.cpp src/map/world_map.cpp src/map/map_tiles.cpp src/map/clusters.cpp
      src/map/fan_geometry.cpp src/map/map_camera.cpp src/map/fan_out.cpp src/map/map_view.cpp
      src/map/map_page.cpp)
    target_compile_features(pocket_reference_map PUBLIC cxx_std_20)
    target_include_directories(pocket_reference_map PUBLIC src)
    target_link_libraries(pocket_reference_map PUBLIC GUIForms::Application stx_map::stx_map)
    gui_forms_add_theme(pocket_reference_map themes/world_map FUNCTION world_map_theme_package
                        NAMESPACE pocket_reference::map)
    target_link_libraries(pocket_reference_interfaces PRIVATE pocket_reference_map)
    target_compile_definitions(pocket_reference_interfaces PRIVATE POCKET_REFERENCE_WORLD_MAP)
    # The map's model without a window: the camera, the tiles, the cut and the
    # fan's geometry, each over a family of views, levels and text scales.
    if(POCKET_REFERENCE_TESTS)
      add_executable(pocket-reference-map-model-tests tests/map_model_tests.cpp)
      target_link_libraries(pocket-reference-map-model-tests PRIVATE pocket_reference_map)
      gui_forms_use_library_allocator(pocket-reference-map-model-tests)
    endif()
  endif()
  # GUI Host, which plays live audio through a chain of effects, from the
  # devkit's view library, which needs GUIForms::Audio. As with GUIForms::A661,
  # the devkit's build requires it.
  if(NOT TARGET gui_forms_devkit_view_gui_host)
    if(POCKET_REFERENCE_REQUIRE_PARTS)
      message(FATAL_ERROR "The GUI.Forms ${pocket_reference_sdk_prefix} has no GUIForms::Audio, which Pocket "
                          "Reference's GUI Host needs: use an SDK built with GUI_FORMS_BUILD_AUDIO")
    endif()
    message(STATUS "Pocket Reference: no GUI Host view library here, so no GUI Host")
  else()
    target_link_libraries(pocket_reference_interfaces PRIVATE gui_forms_devkit_view_gui_host)
    target_compile_definitions(pocket_reference_interfaces PRIVATE POCKET_REFERENCE_GUI_HOST)
  endif()
  set(pocket_reference_devkit_views process_control data_workbench touch_start correspondence code_zoom mockup_factory)
  set(pocket_reference_has_devkit_views TRUE)
  foreach(view IN LISTS pocket_reference_devkit_views)
    if(NOT TARGET gui_forms_devkit_view_${view})
      set(pocket_reference_has_devkit_views FALSE)
    endif()
  endforeach()
  if(pocket_reference_has_devkit_views)
    foreach(view IN LISTS pocket_reference_devkit_views)
      target_link_libraries(pocket_reference_interfaces PRIVATE gui_forms_devkit_view_${view})
    endforeach()
    target_compile_definitions(pocket_reference_interfaces PRIVATE POCKET_REFERENCE_DEVKIT_VIEWS)
  endif()
endif()
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/package_parts.txt" "${pocket_reference_parts}")

# The reference: the book, its help section, index and tools, the browser,
# the Showcase and the frame they fill (forms/reference_frame.form), which
# the program's window holds and a host program shows in a window of its
# own.
add_library(pocket_reference_content STATIC src/reference_document.cpp src/reference_help.cpp
            src/reference_browser.cpp src/reference_index.cpp src/reference_tools.cpp src/layout_setting.cpp)
target_compile_features(pocket_reference_content PUBLIC cxx_std_20)
target_include_directories(pocket_reference_content PUBLIC src)
target_link_libraries(pocket_reference_content PUBLIC GUIForms::Application stxlib::algorithms
                      pocket_reference_coder)
# The Mockups menu and the Showcase layout, with the interfaces. PUBLIC: the
# browser's header reads it.
if(POCKET_REFERENCE_INTERFACES)
  target_sources(pocket_reference_content PRIVATE src/showcase_view.cpp)
  target_link_libraries(pocket_reference_content PUBLIC pocket_reference_interfaces)
  target_compile_definitions(pocket_reference_content PUBLIC POCKET_REFERENCE_INTERFACES)
endif()
gui_forms_add_form(pocket_reference_content forms/reference_frame.form CLASS ReferenceFrame
                   NAMESPACE pocket_reference DERIVED)
# The generated header is part of the library's interface (the browser's
# header includes it).
target_include_directories(pocket_reference_content PUBLIC "${CMAKE_CURRENT_BINARY_DIR}/gui_forms_forms")
if(POCKET_REFERENCE_CONTENT)
  return()
endif()

set(pocket_reference_sources src/main.cpp)
if(APPLE)
  add_executable(pocket-reference MACOSX_BUNDLE ${pocket_reference_sources})
  set_target_properties(pocket-reference PROPERTIES
    MACOSX_BUNDLE_GUI_IDENTIFIER com.malkuthsoft.pocketreference
    MACOSX_BUNDLE_BUNDLE_NAME "Pocket Reference"
    MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION}
    BUILD_RPATH "@executable_path/../Frameworks"
    INSTALL_RPATH "@executable_path/../Frameworks"
    BUILD_WITH_INSTALL_RPATH TRUE)
else()
  add_executable(pocket-reference WIN32 ${pocket_reference_sources})
  # x86_64-pc-windows-msvc: a WIN32 program that defines main enters at
  # mainCRTStartup (the startup's WinMainCRTStartup calls WinMain).
  if(MSVC OR CMAKE_CXX_SIMULATE_ID STREQUAL "MSVC")
    target_link_options(pocket-reference PRIVATE "LINKER:/ENTRY:mainCRTStartup")
  endif()
endif()
set_target_properties(pocket-reference PROPERTIES OUTPUT_NAME PocketReference)
# Pocket Reference's identity (GUI.Forms application identity) from the one
# icon file: on Windows the ICON, VERSIONINFO and manifest resources, on
# macOS the .icns and the Info.plist keys (over the bundle properties
# above), on Linux the .desktop file and icon sizes, and the icon every
# window shows. An SDK older than the function builds it without them.
if(COMMAND gui_forms_application_identity)
  gui_forms_application_identity(pocket-reference
    NAME "Pocket Reference" ID com.malkuthsoft.pocketreference VERSION ${PROJECT_VERSION}
    VENDOR "Malkuth Software" ICON assets/app-icon.svg
    DESCRIPTION "GUI.Forms API reference" CATEGORIES "Development;Documentation;")
endif()
target_link_libraries(pocket-reference PRIVATE pocket_reference_content)
# The book as help: every page of the fixture book is a record whose body
# the help pass takes whole, every address's place is an anchor of its
# record's page, every link of the book reaches its record, and the
# section's index is the book's. No window, no pack, no host. The devkit
# registers it with CTest (tests/programs_tests.cmake); this folder
# built alone registers it here.
if(POCKET_REFERENCE_TESTS)
  add_executable(pocket-reference-help-tests tests/reference_help_tests.cpp src/reference_document.cpp
                                             src/reference_index.cpp src/reference_help.cpp)
  target_include_directories(pocket-reference-help-tests PRIVATE src)
  target_compile_definitions(pocket-reference-help-tests PRIVATE
                             POCKET_REFERENCE_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
  target_link_libraries(pocket-reference-help-tests PRIVATE GUIForms::Application stxlib::algorithms
                                                            pocket_reference_coder)
  # The book's engine and its four agent tools, held to the golden replies
  # tools/reference_oracle.py writes over tests/fixtures/reference_fixture.txt
  # (regenerate them with `reference_oracle.py golden` when the oracle or the
  # fixture changes; tools/test_reference_oracle.py checks they are current).
  add_executable(pocket-reference-index-tests tests/reference_index_tests.cpp src/reference_document.cpp
                                              src/reference_index.cpp src/reference_help.cpp src/reference_tools.cpp)
  target_include_directories(pocket-reference-index-tests PRIVATE src)
  target_compile_definitions(pocket-reference-index-tests PRIVATE
                             POCKET_REFERENCE_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
  target_link_libraries(pocket-reference-index-tests PRIVATE GUIForms::Application stxlib::algorithms
                                                             pocket_reference_coder)
  # The devkit's layout audit (harness/layout_audit) over every page of the
  # fixture book, shown in the HelpBookViewer as the window shows it:
  # scrolling, hovering and resizing run no layout whose inputs are unchanged.
  add_executable(pocket-reference-layout-audit-tests tests/layout_audit_tests.cpp src/reference_document.cpp
                                                     src/reference_index.cpp src/reference_help.cpp)
  target_include_directories(pocket-reference-layout-audit-tests PRIVATE src)
  target_compile_definitions(pocket-reference-layout-audit-tests PRIVATE
                             POCKET_REFERENCE_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
  target_link_libraries(pocket-reference-layout-audit-tests PRIVATE GUIForms::Application stxlib::algorithms
                                                                    pocket_reference_coder)
  # The interfaces: --list-interfaces names every one; each but the reference
  # is made, laid out and drawn off screen at its default size; the exhibits'
  # models (plant, signals, claim rules, dataflow, chat) behave.
  add_executable(pocket-reference-interface-tests tests/interface_tests.cpp)
  target_link_libraries(pocket-reference-interface-tests PRIVATE pocket_reference_interfaces GUIForms::Application)
  gui_forms_use_library_allocator(pocket-reference-interface-tests)
  # The plant-equipment exhibit's controls and packages: every declared part
  # painted with its key under published checking, each custom state selects
  # its rules, the colour roles follow light and dark, both packages compile
  # with the program's types (and lose their rules without them), and a tick
  # lays nothing out.
  add_executable(pocket-reference-plant-tests tests/plant_equipment_tests.cpp)
  target_link_libraries(pocket-reference-plant-tests PRIVATE pocket_reference_interfaces GUIForms::Application)
  target_compile_definitions(pocket-reference-plant-tests PRIVATE
                             POCKET_REFERENCE_PLANT_CONTROLS="${CMAKE_CURRENT_SOURCE_DIR}/plant_equipment.controls")
  gui_forms_use_library_allocator(pocket-reference-plant-tests)
  if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    enable_testing()
    add_test(NAME pocket_reference_plant_tests COMMAND pocket-reference-plant-tests)
    add_test(NAME pocket_reference_help_tests COMMAND pocket-reference-help-tests)
    add_test(NAME pocket_reference_index_tests COMMAND pocket-reference-index-tests)
    add_test(NAME pocket_reference_layout_audit_tests COMMAND pocket-reference-layout-audit-tests)
    add_test(NAME pocket_reference_interface_tests COMMAND pocket-reference-interface-tests)
    if(TARGET pocket-reference-map-model-tests)
      add_test(NAME pocket_reference_map_model_tests COMMAND pocket-reference-map-model-tests)
    endif()
  endif()
endif()

# All the program's C++ allocations come from STXlib's allocator, as in
# GUI.Forms' own programs; a sanitizer build keeps the toolchain's operator new.
gui_forms_use_library_allocator(pocket-reference)

# The program's window: the frame (pocket_reference_content's form), filling it.
gui_forms_add_form(pocket-reference forms/reference_window.form CLASS ReferenceWindow NAMESPACE pocket_reference
                   DERIVED TYPES "reference_frame,pocket_reference::ReferenceFrame,panel,reference_frame_form.hpp")
target_include_directories(pocket-reference PRIVATE src)
# The version the business card names.
target_compile_definitions(pocket-reference PRIVATE POCKET_REFERENCE_VERSION="${PROJECT_VERSION}")
gui_forms_add_theme(pocket-reference themes/pocket_reference FUNCTION pocket_reference_theme
                    NAMESPACE pocket_reference
                    FORMS forms/reference_window.form forms/reference_frame.form)

# The pack: the page text from the docs, the figures it names, then the
# coded pack, copied into the bundle's Resources (beside the program
# elsewhere).
if(POCKET_REFERENCE_DOCS)
  set(pocket_reference_text "${CMAKE_CURRENT_BINARY_DIR}/reference.txt")
  set(pocket_reference_figures "${CMAKE_CURRENT_BINARY_DIR}/figures")
  set(pocket_reference_figures_list "${pocket_reference_figures}/figures.txt")
  set(pocket_reference_pack "${CMAKE_CURRENT_BINARY_DIR}/reference.pack")
  if(EXISTS "${POCKET_REFERENCE_DOCS}/manifests/controls.json")
    set(pocket_reference_api "${POCKET_REFERENCE_DOCS}/docs/api")
    set(pocket_reference_registry "${POCKET_REFERENCE_DOCS}/manifests/controls.json")
  else()
    set(pocket_reference_api "${POCKET_REFERENCE_DOCS}/share/GUIForms/docs/api")
    set(pocket_reference_registry "${POCKET_REFERENCE_DOCS}/share/GUIForms/ledgers/controls.json")
  endif()
  if(NOT EXISTS "${pocket_reference_registry}" OR NOT IS_DIRECTORY "${pocket_reference_api}")
    message(FATAL_ERROR "POCKET_REFERENCE_DOCS (${POCKET_REFERENCE_DOCS}) is neither a GUI.Forms checkout "
                        "nor an SDK prefix with share/GUIForms/docs/api")
  endif()
  # The pages name the GUI.Forms build the program links: the SDK's version
  # and, when given, the commit; make_reference_text.py refuses docs of
  # another build.
  set(pocket_reference_build_arguments "")
  if(GUIForms_VERSION)
    list(APPEND pocket_reference_build_arguments --version "${GUIForms_VERSION}")
  endif()
  if(POCKET_REFERENCE_COMMIT)
    list(APPEND pocket_reference_build_arguments --commit "${POCKET_REFERENCE_COMMIT}")
  endif()
  file(GLOB pocket_reference_rst CONFIGURE_DEPENDS "${pocket_reference_api}/*.rst"
       "${pocket_reference_api}/generated/*.rst")
  # The written books of a checkout (docs/*/**.md, and what they include),
  # and STXlib's pages when given.
  set(pocket_reference_book_sources "")
  if(EXISTS "${POCKET_REFERENCE_DOCS}/docs/user")
    file(GLOB_RECURSE pocket_reference_book_sources CONFIGURE_DEPENDS "${POCKET_REFERENCE_DOCS}/docs/user/*.md"
         "${POCKET_REFERENCE_DOCS}/docs/dev/*.md" "${POCKET_REFERENCE_DOCS}/docs/building/*.md"
         "${POCKET_REFERENCE_DOCS}/docs/release/*.md" "${POCKET_REFERENCE_DOCS}/docs/integrity/STXC.md")
  endif()
  if(POCKET_REFERENCE_STXLIB_DOCS)
    list(APPEND pocket_reference_build_arguments --stxlib "${POCKET_REFERENCE_STXLIB_DOCS}")
    file(GLOB_RECURSE pocket_reference_stxlib_pages CONFIGURE_DEPENDS "${POCKET_REFERENCE_STXLIB_DOCS}/*.md")
    list(APPEND pocket_reference_book_sources ${pocket_reference_stxlib_pages})
  endif()
  add_custom_command(OUTPUT "${pocket_reference_text}"
    COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tools/make_reference_text.py"
            --gui-forms "${POCKET_REFERENCE_DOCS}" ${pocket_reference_build_arguments} --out "${pocket_reference_text}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tools/make_reference_text.py"
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/make_book_text.py" "${CMAKE_CURRENT_SOURCE_DIR}/tools/reference_oracle.py"
            ${pocket_reference_rst} ${pocket_reference_book_sources} "${pocket_reference_registry}"
    COMMENT "Pocket Reference: writing the page text"
    VERBATIM)
  set(pocket_reference_figures_tool pocket-reference-figures)
  set(pocket_reference_pack_tool pocket-reference-pack)
  if(COMMAND gui_forms_host_tool_for)
    gui_forms_host_tool_for(pocket_reference_figures_tool pocket-reference-figures)
    gui_forms_host_tool_for(pocket_reference_pack_tool pocket-reference-pack)
  endif()
  add_custom_command(OUTPUT "${pocket_reference_figures_list}"
    COMMAND ${pocket_reference_figures_tool} "${pocket_reference_text}" "${pocket_reference_figures}"
    DEPENDS ${pocket_reference_figures_tool} "${pocket_reference_text}"
    COMMENT "Pocket Reference: rendering the figures"
    VERBATIM)
  add_custom_command(OUTPUT "${pocket_reference_pack}"
    COMMAND ${pocket_reference_pack_tool} "${pocket_reference_text}" "${pocket_reference_figures_list}"
            "${pocket_reference_pack}"
    DEPENDS ${pocket_reference_pack_tool} "${pocket_reference_text}" "${pocket_reference_figures_list}"
    COMMENT "Pocket Reference: coding the pack"
    VERBATIM)
  add_custom_target(pocket-reference-pack-file DEPENDS "${pocket_reference_pack}")
  add_dependencies(pocket-reference pocket-reference-pack-file)
  # The built pack's figures: every drawing decodes, reads without text and
  # paints at 1x and 2x; no book figure is held as PNGs while its outlined
  # SVG exists (unless the figures tool listed it in raster_figures.txt);
  # every book figure the text names is held. The devkit registers it with
  # CTest (tests/programs_tests.cmake); this folder built alone does below.
  if(POCKET_REFERENCE_TESTS)
    add_executable(pocket-reference-pack-tests tests/reference_pack_tests.cpp src/reference_document.cpp)
    target_include_directories(pocket-reference-pack-tests PRIVATE src)
    target_compile_definitions(pocket-reference-pack-tests PRIVATE
                               POCKET_REFERENCE_PACK="${pocket_reference_pack}"
                               POCKET_REFERENCE_TEXT="${pocket_reference_text}"
                               POCKET_REFERENCE_FIGURES="${pocket_reference_figures}")
    target_link_libraries(pocket-reference-pack-tests PRIVATE GUIForms::Application pocket_reference_coder)
    add_dependencies(pocket-reference-pack-tests pocket-reference-pack-file)
    gui_forms_use_library_allocator(pocket-reference-pack-tests)
    if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
      add_test(NAME pocket_reference_pack_tests COMMAND pocket-reference-pack-tests)
    endif()
  endif()
  if(APPLE)
    set(pocket_reference_pack_destination "$<TARGET_BUNDLE_CONTENT_DIR:pocket-reference>/Resources")
  else()
    set(pocket_reference_pack_destination "$<TARGET_FILE_DIR:pocket-reference>")
  endif()
  add_custom_command(TARGET pocket-reference POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "${pocket_reference_pack_destination}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${pocket_reference_pack}" "${pocket_reference_pack_destination}/reference.pack"
    VERBATIM)
endif()

# Built on its own, it records its build-time tools for a cross build's
# GUI_FORMS_HOST_TOOLS_DIR (<build>/gui_forms_host_tools.cmake); inside the
# devkit, the devkit's top level does.
if(PROJECT_IS_TOP_LEVEL AND COMMAND gui_forms_write_host_tools)
  gui_forms_write_host_tools()
endif()
