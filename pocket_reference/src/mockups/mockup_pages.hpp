// SPDX-License-Identifier: MIT
#pragma once
// The page mockups: composed screens and widgets, each built from stock
// controls as one control tree for the place it is shown in
// (interface_place.hpp). Their data is sample data held in memory; none
// reads or writes a file.
#include "../interfaces/interface_place.hpp"

#include <gui_forms/control/control/control.hpp>
#include <gui_forms/types/geometry/geometry.hpp>

#include <memory>
#include <string_view>

namespace pocket_reference::mockups {

// Every page is designed at this size and scrolls when it is taller.
inline constexpr gui_forms::Size page_size{1020.0, 700.0};
// The print workshop, which the snapshot studio opens. It takes a detail:
// the light its proof starts with (snapshot_pictures.hpp, shore_lights).
inline constexpr std::string_view print_workshop_id = "print-workshop";

[[nodiscard]] std::shared_ptr<gui_forms::Control> show_snapshot_studio(const InterfacePlace& place);
[[nodiscard]] std::shared_ptr<gui_forms::Control> show_playback_desk(const InterfacePlace& place);
[[nodiscard]] std::shared_ptr<gui_forms::Control> show_print_workshop(const InterfacePlace& place);
[[nodiscard]] std::shared_ptr<gui_forms::Control> show_open_file(const InterfacePlace& place);
[[nodiscard]] std::shared_ptr<gui_forms::Control> show_mail_desk(const InterfacePlace& place);
[[nodiscard]] std::shared_ptr<gui_forms::Control> show_picture_properties(const InterfacePlace& place);
[[nodiscard]] std::shared_ptr<gui_forms::Control> show_editor_preferences(const InterfacePlace& place);
[[nodiscard]] std::shared_ptr<gui_forms::Control> show_lookups_and_pickers(const InterfacePlace& place);
[[nodiscard]] std::shared_ptr<gui_forms::Control> show_media_and_motion(const InterfacePlace& place);
[[nodiscard]] std::shared_ptr<gui_forms::Control> show_navigation_patterns(const InterfacePlace& place);
[[nodiscard]] std::shared_ptr<gui_forms::Control> show_dashboard_pieces(const InterfacePlace& place);
[[nodiscard]] std::shared_ptr<gui_forms::Control> show_authoring_pieces(const InterfacePlace& place);
[[nodiscard]] std::shared_ptr<gui_forms::Control> show_workspaces_and_themes(const InterfacePlace& place);
[[nodiscard]] std::shared_ptr<gui_forms::Control> show_ui_templates(const InterfacePlace& place);

#ifdef POCKET_REFERENCE_BRIDGE_PANELS
// The bridge panels draw half of each screen from an ARINC 661 definition,
// so they are built where GUI.Forms has GUIForms::A661.
[[nodiscard]] std::shared_ptr<gui_forms::Control> show_avionics_panel(const InterfacePlace& place);
[[nodiscard]] std::shared_ptr<gui_forms::Control> show_naval_panel(const InterfacePlace& place);
[[nodiscard]] std::shared_ptr<gui_forms::Control> show_radio_panel(const InterfacePlace& place);
[[nodiscard]] std::shared_ptr<gui_forms::Control> show_engine_room_panel(const InterfacePlace& place);
#endif

} // namespace pocket_reference::mockups
