// SPDX-License-Identifier: MIT
#pragma once
// Exhibit pump-station-equipment: the pump station (pump_station_model.hpp)
// with its equipment as the program's own control types
// (pump_station_controls.hpp) instead of one drawn mimic with a palette in code,
// themed by two packages the program ships (themes/pump_station_daylight and
// themes/pump_station_night), swapped from the exhibit's Room menu. A side pane of
// stock controls shows the selected equipment's parts and states, the
// active package's rules that name it, and what its parts resolve to.
//
// What the packages use, all public before the theme extension: the
// program's control types (passed to every compile with the stock ones),
// application colour roles (pump-station-running, pump-station-stopped, pump-station-tripped,
// pump-station-warning, pump-station-liquid), an application effect (trip-beacon,
// pump_station_effects.hpp) and a published value (mix-temperature, the mix
// tank's temperature, which drives the heater's glow). With the theme
// extension, the types also register style properties (--wall-thickness,
// --level-marks, --head-shape, --liquid-colour, --symbol-standard,
// --line-weight) that their code reads with product::part_value, and the
// packages select the program's own primitives (pump_station_primitives.hpp),
// liquid-surface for the tanks' liquid and lamp-glow for the heater at the
// published temperature's strength: the night room changes
// the equipment's geometry as well as its colours, with no code for
// either look.
//
// Behaviour: the pump station runs at twenty times real time on the board's
// animation timer (a tick every half second advances ten station seconds).
// A click on equipment selects it; a click on the selected equipment, or
// Space or Enter on a focused pump or valve, toggles it; the pane's button
// acts on the selection. Start line, Stop all and Acknowledge alarms act on
// the pump station; "Operator control" off disables the pumps and valves.
//
// What repaints when (as pump_station_desk.hpp states it for the desk):
// a tick sets each symbol's reading, and a symbol marks paint only when its
// reading changed, or only its states when only a state did; the mix
// temperature is published, which repaints only the parts whose
// expressions read it; the status bar's texts are written only when they
// change. The side pane's parts list and resolved list refill on a change
// of selection, room or the selected symbol's states; its rules list on a
// change of selection or room. Nothing is laid out per tick.
#include <gui_forms/theme/theme_compiler/theme_compiler.hpp>
#include <gui_forms/types/geometry/geometry.hpp>
#include <gui_forms/window/window.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string_view>

namespace pocket_reference::exhibits {

inline constexpr std::string_view pump_station_equipment_id = "pump-station-equipment";
inline constexpr gui_forms::Size pump_station_equipment_size{1180.0, 720.0};

// The two control rooms, each one theme package.
enum class PumpStationRoom : std::uint8_t { daylight, night };

// The exhibit's window, laid out at its size, showing the daylight room.
[[nodiscard]] std::unique_ptr<gui_forms::Window> make_pump_station_equipment();

// The room's package, as the program ships it (embedded at build time).
[[nodiscard]] gui_forms::ThemePackage pump_station_room_package(PumpStationRoom room);
// What the exhibit compiles its packages with: the windows-professional
// base, the stock control types and the pump station's, the pump station's effect
// registry and the published value mix-temperature. Its views are of
// static storage.
[[nodiscard]] gui_forms::ThemeCompileOptions pump_station_compile_options();
// The name the mix tank's temperature is published under.
inline constexpr std::string_view mix_temperature_value = "mix-temperature";

// For tests and automation, on a window make_pump_station_equipment made: shows
// `room`, or advances the pump station `ticks` ticks as the timer would. False for
// another window.
bool show_pump_station_room(gui_forms::Window &window, PumpStationRoom room);
bool advance_pump_station_equipment(gui_forms::Window &window, std::size_t ticks);

} // namespace pocket_reference::exhibits
