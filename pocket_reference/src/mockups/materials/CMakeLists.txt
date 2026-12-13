# Both programs consume the same surface implementations.
add_library(material_surfaces STATIC
    lib/slate/board.cpp lib/slate/accent.cpp
    lib/nacre/sheet.cpp lib/nacre/stock.cpp lib/nacre/transfer.cpp lib/nacre/menu.cpp
    lib/lettering/lettering.cpp)
target_compile_features(material_surfaces PUBLIC cxx_std_20)
target_include_directories(material_surfaces PUBLIC lib)
# Public: the sheet keeps a stxlib::drape workspace (lib/nacre/geometry.hpp).
target_link_libraries(material_surfaces PUBLIC GUIForms::Application stxlib::algorithms)
target_compile_options(material_surfaces PRIVATE -ffp-contract=off)

add_library(pocket_material_scenes STATIC
    windows.cpp euclid/window.cpp euclid/state.cpp euclid/figure.cpp
    nacre/studio.cpp nacre/deck.cpp nacre/state.cpp nacre/ink.cpp)
target_compile_features(pocket_material_scenes PRIVATE cxx_std_20)
target_include_directories(pocket_material_scenes PRIVATE web)
target_compile_options(pocket_material_scenes PRIVATE -ffp-contract=off)
target_link_libraries(pocket_material_scenes PRIVATE material_surfaces GUIForms::Application GUIForms::Audio)
gui_forms_add_theme(pocket_material_scenes "${CMAKE_CURRENT_SOURCE_DIR}/../../../themes/nacre" FUNCTION nacre_theme NAMESPACE nacre)
target_link_libraries(pocket_reference_interfaces PRIVATE pocket_material_scenes)
