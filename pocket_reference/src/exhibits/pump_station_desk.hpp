// SPDX-License-Identifier: MIT
#pragma once
// Exhibit pump-station-desk: an industrial operator's desk over a simulated
// batch-blending line (pump_station_model.hpp). A pump station mimic (tanks with their
// levels and temperatures, the pumps, P-101 tripped, the valves, the heater
// and agitator, the flow and temperature instruments), a trend of the
// levels and the mix temperature against its setpoint, the alarm list, and
// the operator's panel: the setpoint, automatic or manual, the pump speeds,
// the agitator, and the selected equipment with its action.
//
// Behaviour: the pump station runs at twenty times real time on the mimic's
// animation timer (a tick every half second advances ten station seconds);
// a click on equipment selects it, a second click (or the panel's button)
// toggles it; Start line, Stop all and Acknowledge alarms act on the pump station.
// The mimic repaints per tick; the trend only when a sample is added; the
// alarm rows only when the list changes; the labels only when their text
// changes. Nothing is laid out per tick.
#include "pump_station_model.hpp"

#include <gui_forms/types/geometry/geometry.hpp>
#include <gui_forms/window/window.hpp>

#include <memory>
#include <string_view>

namespace pocket_reference::exhibits {

inline constexpr std::string_view pump_station_desk_id = "pump-station-desk";
inline constexpr gui_forms::Size pump_station_desk_size{1120.0, 740.0};

// The exhibit's window, laid out at its size.
[[nodiscard]] std::unique_ptr<gui_forms::Window> make_pump_station_desk();

} // namespace pocket_reference::exhibits
