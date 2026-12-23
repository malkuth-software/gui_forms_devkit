# The demonstrator views, one static library each, over the prebuilt SDK.
# A program (programs/) or Pocket Reference links a view and shows it; a
# view names no host. Each library's include directories are its own folder
# and programs/shell (the shared program options its *_program.hpp reads).

set(GUI_FORMS_DEVKIT_SHELL_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../programs/shell" CACHE INTERNAL
    "The shared program headers (program_options.hpp, the headless capture)")

# gui_forms_devkit_view(<name> SOURCES <files...> [LINKS <targets...>])
function(gui_forms_devkit_view name)
    cmake_parse_arguments(PARSE_ARGV 1 view "" "" "SOURCES;LINKS")
    add_library(gui_forms_devkit_view_${name} STATIC ${view_SOURCES})
    add_library(gui_forms_devkit::view_${name} ALIAS gui_forms_devkit_view_${name})
    target_include_directories(gui_forms_devkit_view_${name} PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/${name}" "${GUI_FORMS_DEVKIT_SHELL_DIR}")
    target_link_libraries(gui_forms_devkit_view_${name} PUBLIC GUIForms::Controls ${view_LINKS})
endfunction()

# The process-control demonstrator: the owner's dialog built from the
# library's light maps, finishes and lamps.
gui_forms_devkit_view(process_control SOURCES process_control/process_control.cpp)

# The data workbench: fifty thousand orders on a virtual DataGridView with a
# find panel, a column chooser, layouts, summaries and a CRM dashboard.
gui_forms_devkit_view(data_workbench SOURCES data_workbench/data_workbench.cpp)

# The mockup factory (gui-forms-mockup): a .form, its fixture and a theme
# sheet shown at once and reloaded on save; the catalogue is ../mockups.
gui_forms_devkit_view(mockup_factory SOURCES mockup_factory/mockup_catalogue.cpp mockup_factory/mockup_factory.cpp)
target_compile_definitions(gui_forms_devkit_view_mockup_factory PUBLIC
    "GUI_FORMS_DEVKIT_MOCKUPS_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/../mockups\"")

# Touch Start: a panning surface of live tiles through the touch seams.
gui_forms_devkit_view(touch_start SOURCES touch_start/touch_input.cpp touch_start/touch_start.cpp)

# Correspondence: the fixture-backed mail client (Modern.Forms "Outlaw"); its
# CorrespondenceView is GUI.Forms' lab control (GUIForms::Lab).
gui_forms_devkit_view(correspondence
    SOURCES correspondence/correspondence_model.cpp correspondence/correspondence_controls.cpp
            correspondence/correspondence.cpp
    LINKS GUIForms::Lab)

# Code Zoom: a C++ source embedded at build time and highlighted
# (stxlib/syntax.hpp), zoomed from a minimap to a few characters with every
# frame's text rasterized at its true size. It shows one of this
# repository's files; GUI_FORMS_DEVKIT_CODE_ZOOM_SOURCE names it, relative
# to the devkit root.
set(GUI_FORMS_DEVKIT_CODE_ZOOM_SOURCE "views/code_zoom/code_sheet.cpp" CACHE STRING
    "The source the code-zoom view shows, relative to the devkit root")
set(_devkit_code_zoom_generated "${CMAKE_CURRENT_BINARY_DIR}/generated/code_zoom")
set(_devkit_code_zoom_embedded "${_devkit_code_zoom_generated}/code_zoom_embedded_source.inc")
add_custom_command(
    OUTPUT "${_devkit_code_zoom_embedded}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${_devkit_code_zoom_generated}"
    COMMAND "${CMAKE_COMMAND}"
        "-DSOURCE=${PROJECT_SOURCE_DIR}/${GUI_FORMS_DEVKIT_CODE_ZOOM_SOURCE}"
        "-DNAME=${GUI_FORMS_DEVKIT_CODE_ZOOM_SOURCE}"
        "-DOUTPUT=${_devkit_code_zoom_embedded}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/code_zoom/embed_text_file.cmake"
    DEPENDS "${PROJECT_SOURCE_DIR}/${GUI_FORMS_DEVKIT_CODE_ZOOM_SOURCE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/code_zoom/embed_text_file.cmake"
    COMMENT "Embedding the code-zoom view's source"
    VERBATIM)
# The font sandbox (code_zoom/font_sandbox.hpp) shows each bundled face's
# licence from the SDK's font notices (GUIForms_FONT_DIR, the OFL-*.txt and
# LICENSE-*.txt the programs also ship), embedded at build time.
set(_devkit_code_zoom_notices "${_devkit_code_zoom_generated}/font_notices.inc")
file(GLOB _devkit_font_notice_files CONFIGURE_DEPENDS "${GUIForms_FONT_DIR}/OFL-*.txt" "${GUIForms_FONT_DIR}/LICENSE-*.txt")
add_custom_command(
    OUTPUT "${_devkit_code_zoom_notices}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${_devkit_code_zoom_generated}"
    COMMAND "${CMAKE_COMMAND}" "-DDIRECTORY=${GUIForms_FONT_DIR}" "-DOUTPUT=${_devkit_code_zoom_notices}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/code_zoom/embed_font_notices.cmake"
    DEPENDS ${_devkit_font_notice_files} "${CMAKE_CURRENT_SOURCE_DIR}/code_zoom/embed_font_notices.cmake"
    COMMENT "Embedding the font sandbox's licence notices"
    VERBATIM)
gui_forms_devkit_view(code_zoom
    SOURCES code_zoom/zoom_model.cpp code_zoom/code_bench.cpp code_zoom/code_sheet.cpp code_zoom/code_zoom.cpp
            code_zoom/font_sandbox.cpp "${_devkit_code_zoom_embedded}" "${_devkit_code_zoom_notices}"
    LINKS stxlib::algorithms)
target_include_directories(gui_forms_devkit_view_code_zoom PRIVATE "${_devkit_code_zoom_generated}")

# GUI_Host: a patch of audio effects, played live, over the SDK's audio
# component. Pocket Reference stops the configure when that is missing.
if(TARGET GUIForms::Audio)
    gui_forms_devkit_view(gui_host
        SOURCES gui_host/audio_plan.cpp gui_host/audio_session.cpp gui_host/audio_settings_panel.cpp
                gui_host/chain_run.cpp gui_host/effect_catalogue.cpp gui_host/effect_panels.cpp gui_host/effect_rack.cpp
                gui_host/gui_host.cpp gui_host/host_commands.cpp gui_host/host_root.cpp
                gui_host/patch_canvas.cpp gui_host/patch_document.cpp gui_host/patch_theme.cpp
        LINKS GUIForms::Audio)

    # Its VST3 effects, on the systems the format has. They need the headers
    # of Steinberg's vst3_pluginterfaces (MIT), and none of its sources.
    option(GUI_FORMS_DEVKIT_VST3 "Give the gui_host view VST3 effects; fetches vst3_pluginterfaces" ON)
    set(GUI_FORMS_DEVKIT_VST3_PLUGINTERFACES_DIR "" CACHE PATH
        "A copy of vst3_pluginterfaces to use instead of fetching it")
    if(GUI_FORMS_DEVKIT_VST3 AND CMAKE_SYSTEM_NAME MATCHES "^(Windows|Darwin|Linux)$")
        set(_devkit_vst3_source "${GUI_FORMS_DEVKIT_VST3_PLUGINTERFACES_DIR}")
        if(NOT _devkit_vst3_source)
            include(FetchContent)
            # Release v3.8.1_build_84.
            FetchContent_Declare(vst3_pluginterfaces
                GIT_REPOSITORY https://github.com/steinbergmedia/vst3_pluginterfaces.git
                GIT_TAG 4f547e8e102b47de4a8b8aaf343c73b700786372)
            FetchContent_MakeAvailable(vst3_pluginterfaces)
            set(_devkit_vst3_source "${vst3_pluginterfaces_SOURCE_DIR}")
        endif()
        if(NOT EXISTS "${_devkit_vst3_source}/vst/ivstcomponent.h")
            message(FATAL_ERROR "No vst3_pluginterfaces in '${_devkit_vst3_source}'")
        endif()
        # The headers include each other as pluginterfaces/..., so they are
        # copied to a folder of that name.
        set(_devkit_vst3_headers "${CMAKE_CURRENT_BINARY_DIR}/generated/vst3")
        file(COPY "${_devkit_vst3_source}/base" "${_devkit_vst3_source}/gui" "${_devkit_vst3_source}/vst"
            DESTINATION "${_devkit_vst3_headers}/pluginterfaces" FILES_MATCHING PATTERN "*.h")
        target_sources(gui_forms_devkit_view_gui_host PRIVATE
            gui_host/vst3/host_objects.cpp gui_host/vst3/interfaces.cpp gui_host/vst3/module.cpp
            gui_host/vst3/native_editor.cpp gui_host/vst3/parameter_flow.cpp gui_host/vst3/plug_in.cpp
            gui_host/vst3/plug_in_format.cpp gui_host/vst3/run_loop.cpp)
        if(WIN32)
            target_sources(gui_forms_devkit_view_gui_host PRIVATE gui_host/vst3/native_module_windows.cpp
                gui_host/vst3/native_view_windows.cpp)
        elseif(APPLE)
            target_sources(gui_forms_devkit_view_gui_host PRIVATE gui_host/vst3/native_module_macos.cpp
                gui_host/vst3/native_view_macos.cpp)
            target_link_libraries(gui_forms_devkit_view_gui_host PRIVATE "-framework CoreFoundation")
        else()
            target_sources(gui_forms_devkit_view_gui_host PRIVATE gui_host/vst3/native_module_linux.cpp
                gui_host/vst3/native_view_linux.cpp)
            target_link_libraries(gui_forms_devkit_view_gui_host PRIVATE ${CMAKE_DL_LIBS})
        endif()
        target_include_directories(gui_forms_devkit_view_gui_host SYSTEM PRIVATE "${_devkit_vst3_headers}")
        target_compile_definitions(gui_forms_devkit_view_gui_host PRIVATE GUI_HOST_WITH_VST3)
    endif()
endif()
