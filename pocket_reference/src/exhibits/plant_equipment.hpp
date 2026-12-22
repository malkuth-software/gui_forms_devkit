// SPDX-License-Identifier: MIT
#pragma once
// Exhibit plant-equipment: the operator station's plant (plant_model.hpp)
// with its equipment as the program's own control types
// (plant_controls.hpp) instead of one drawn mimic with a palette in code,
// themed by two packages the program ships (themes/plant_daylight and
// themes/plant_night), swapped from the exhibit's Room menu. A side pane of
// stock controls shows the selected equipment's parts and states, the
// active package's rules that name it, and what its parts resolve to.
//
// What the packages use, all public before the theme extension: the
// program's control types (passed to every compile with the stock ones),
// application colour roles (plant-running, plant-stopped, plant-tripped,
// plant-warning, plant-liquid), an application effect (trip-beacon,
// plant_effects.hpp) and a published value (mix-temperature, the mix
// tank's temperature, which drives the heater's glow). With the theme
// extension, the types also register style properties (--wall-thickness,
// --level-marks, --head-shape, --liquid-colour, --symbol-standard,
// --line-weight) that their code reads with product::part_value, and the
// packages select the program's own primitives (plant_primitives.hpp),
// liquid-surface for the tanks' liquid and lamp-glow for the heater at the
// published temperature's strength: the night room changes
// the equipment's geometry as well as its colours, with no code for
// either look.
//
// Behaviour: the plant runs at twenty times real time on the board's
// animation timer (a tick every half second advances ten plant seconds).
// A click on equipment selects it; a click on the selected equipment, or
// Space or Enter on a focused pump or valve, toggles it; the pane's button
// acts on the selection. Start line, Stop all and Acknowledge alarms act on
// the plant; "Operator control" off disables the pumps and valves.
//
// What repaints when (as operator_station.hpp states it for the station):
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

inline constexpr std::string_view plant_equipment_id = "plant-equipment";
inline constexpr gui_forms::Size plant_equipment_size{1180.0, 720.0};

// The two control rooms, each one theme package.
enum class PlantRoom : std::uint8_t { daylight, night };

// The exhibit's window, laid out at its size, showing the daylight room.
[[nodiscard]] std::unique_ptr<gui_forms::Window> make_plant_equipment();

// The room's package, as the program ships it (embedded at build time).
[[nodiscard]] gui_forms::ThemePackage plant_room_package(PlantRoom room);
// What the exhibit compiles its packages with: the windows-professional
// base, the stock control types and the plant's, the plant's effect
// registry and the published value mix-temperature. Its views are of
// static storage.
[[nodiscard]] gui_forms::ThemeCompileOptions plant_compile_options();
// The name the mix tank's temperature is published under.
inline constexpr std::string_view mix_temperature_value = "mix-temperature";

// For tests and automation, on a window make_plant_equipment made: shows
// `room`, or advances the plant `ticks` ticks as the timer would. False for
// another window.
bool show_plant_room(gui_forms::Window &window, PlantRoom room);
bool advance_plant_equipment(gui_forms::Window &window, std::size_t ticks);

} // namespace pocket_reference::exhibits
