// SPDX-License-Identifier: MIT
#pragma once
// Exhibit operator-station: an industrial operator station over a simulated
// batch-blending line (plant_model.hpp). A plant mimic (tanks with their
// levels and temperatures, the pumps, P-101 tripped, the valves, the heater
// and agitator, the flow and temperature instruments), a trend of the
// levels and the mix temperature against its setpoint, the alarm list, and
// the operator's panel: the setpoint, automatic or manual, the pump speeds,
// the agitator, and the selected equipment with its action.
//
// Behaviour: the plant runs at twenty times real time on the mimic's
// animation timer (a tick every half second advances ten plant seconds);
// a click on equipment selects it, a second click (or the panel's button)
// toggles it; Start line, Stop all and Acknowledge alarms act on the plant.
// The mimic repaints per tick; the trend only when a sample is added; the
// alarm rows only when the list changes; the labels only when their text
// changes. Nothing is laid out per tick.
#include "plant_model.hpp"

#include <gui_forms/control/control/control.hpp>
#include <gui_forms/types/geometry/geometry.hpp>
#include <gui_forms/window/window.hpp>

#include <memory>
#include <string_view>

namespace pocket_reference::exhibits {

inline constexpr std::string_view operator_station_id = "operator-station";
inline constexpr gui_forms::Size operator_station_size{1120.0, 740.0};

// The exhibit's control tree, for the window or place it is shown in.
[[nodiscard]] std::shared_ptr<gui_forms::Control> make_operator_station_root();
// The exhibit's window, laid out at its size.
[[nodiscard]] std::unique_ptr<gui_forms::Window> make_operator_station();

} // namespace pocket_reference::exhibits
