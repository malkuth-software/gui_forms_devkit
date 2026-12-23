// SPDX-License-Identifier: MIT
#pragma once
// The World Map mockup: the map (map_view.hpp) with a status line under it,
// which names what the pointer is over and the capital a card chose, under
// the map's own theme (themes/world_map). It fills whatever place it is
// given: the Showcase's stage or a window of its own.
#include "interfaces/interface_place.hpp"

#include <gui_forms/control/control/control.hpp>
#include <gui_forms/types/geometry/geometry.hpp>

#include <memory>
#include <string_view>

namespace pocket_reference::map {

inline constexpr std::string_view world_map_id = "world-map";
inline constexpr gui_forms::Size world_map_size{1100.0, 740.0};

[[nodiscard]] std::shared_ptr<gui_forms::Control> show_world_map(const InterfacePlace &place);

} // namespace pocket_reference::map
