// SPDX-License-Identifier: MIT
#pragma once
// The pump-station-equipment exhibit's effect program and the registry its themes
// name effects from. `trip_beacon` (written `trip-beacon` in a sheet) is a
// slow ring that swells and fades round a pump's status lamp; the sheets
// select it for a tripped pump's lamp:
//
//   pump-symbol::part(lamp):state(tripped) {
//     effect: trip-beacon;
//     effect-primary: role(pump-station-tripped);
//     effect-secondary: role(pump-station-tripped);
//   }
//
// It is registered the way the toolkit's own effects are: one class with a
// declaration and a bounded `run`, made into an entry by
// make_effect_entry and added to a registry. The registry is the
// toolkit's built-in effects and this one, passed to every compile of the
// exhibit's packages (ThemeCompileOptions::effects) and to the
// application's (ApplicationThemeConfig::effects), and consulted by
// PumpSymbol when it attaches the effect its theme names.
//
// Reduced motion and turned-off ambient motion are honoured: the pump runs
// the ring only while motion is allowed, and otherwise draws the still
// pose, the ring held at its middle strength. The ring swells once every
// 1.6 seconds, well under three flashes a second.
#include "pump_station_controls.hpp"

#include <gui_forms/engine/effect/effect.hpp>
#include <gui_forms/engine/effect_canvas/effect_canvas.hpp>
#include <gui_forms/engine/effect_registry/effect_registry.hpp>

#include <string_view>

namespace gui_forms {

// What the beacon reads of its pump: a snapshot taken when the frame runs,
// in lamp-local logical units.
template <>
struct EffectView<pocket_reference::exhibits::PumpSymbol> final {
    static constexpr std::string_view parent_name{"pump_symbol"};

    // The lamp part's size: the ring is drawn inside it.
    Size lamp{};
    // One swell of the ring, in seconds.
    double period_seconds{1.6};
};

} // namespace gui_forms

namespace pocket_reference::exhibits {

class TripBeacon final {
  public:
    using parent_type = PumpSymbol;
    static constexpr double ring_width = 1.5;
    static constexpr gui_forms::EffectDeclaration declaration{
        .name = "trip_beacon",
        .engine_version = 1U,
        .time_model = gui_forms::EffectTimeModel::ambient,
        .cost = {.fixed = 300U, .per_device_pixel = 6U},
        .state_budget = 16U,
        .frames_per_second = 20.0,
    };
    void run(const gui_forms::EffectView<PumpSymbol> &parent, const gui_forms::EffectFrame &frame,
             gui_forms::EffectCanvas &canvas);

  private:
    // Where the swell is, in [0, 1).
    double phase_{};
};

// The built-in effects and the pump station's, made once. Static storage, never
// changed after it is made.
[[nodiscard]] const gui_forms::EffectRegistry &pump_station_effect_registry();

} // namespace pocket_reference::exhibits
