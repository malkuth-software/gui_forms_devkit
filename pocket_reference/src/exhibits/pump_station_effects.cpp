// SPDX-License-Identifier: MIT
// The trip beacon. Every function the effect reaches obeys the effect rules
// (gui_forms/engine/effect/effect.hpp): no loops but bounded ones, no
// recursion, allocation, globals, clocks or host maths; drawing through
// the canvas alone. CMakeLists.txt lists this file with
// gui_forms_verify_effects, so the GUI.Forms plugin's effect pass checks
// and records it where the toolchain can load the plugin.
#include "pump_station_effects.hpp"

// Built without the plugin's effect pass, CMake defines this, and the
// effect registered here runs labelled unverified: a theme may then not
// select it (EffectSelectionOutcome::unverified), and the pump's lamp is
// drawn without it.
#if defined(GUI_FORMS_EFFECTS_UNVERIFIED)
#if defined(_MSC_VER) && !defined(__clang__)
#pragma message("effect trip_beacon is unverified: its bounds are not checked")
#else
#warning "effect trip_beacon is unverified: its bounds are not checked"
#endif
#endif

#include <array>
#include <cstdint>

namespace pocket_reference::exhibits {
namespace {

namespace gf = gui_forms;

constexpr double tick_seconds = 1.0 / static_cast<double>(gf::effect_ticks_per_second);
constexpr double two_pi = 6.283185307179586;
// The ring's strength: between these, a sine over the period; the still
// pose holds the middle.
constexpr double faint = 0.25;
constexpr double strong = 0.85;

double advanced_phase(double phase, std::uint32_t ticks, double period) noexcept {
    const double cycles = period > 0.0 ? static_cast<double>(ticks) * tick_seconds / period : 0.0;
    const double advanced = gf::effect_fraction(phase + cycles);
    return advanced;
}

gf::EffectRegistry make_pump_station_effect_registry() {
    gf::EffectRegistry registry = gf::built_in_effect_registry();
    const gf::EffectEntry beacon = gf::make_effect_entry<TripBeacon>();
    static_cast<void>(registry.add(beacon));
    return registry;
}

} // namespace

void TripBeacon::run(const gf::EffectView<PumpSymbol> &parent, const gf::EffectFrame &frame,
                     gf::EffectCanvas &canvas) {
    if (!frame.still)
        phase_ = advanced_phase(phase_, frame.ticks, parent.period_seconds);
    const double width = parent.lamp.width;
    const double height = parent.lamp.height;
    const double side = width < height ? width : height;
    if (!(side > ring_width * 2.0))
        return;
    const double swell = 0.5 + 0.5 * gf::effect_sine(two_pi * phase_);
    const double strength = frame.still ? (faint + strong) * 0.5 : gf::effect_mix(faint, strong, swell);
    const gf::Point centre{width * 0.5, height * 0.5};
    const double radius = side * 0.5 - ring_width;
    canvas.soft_dot(centre, radius, gf::effect_faded(frame.colours.secondary, strength * 0.5));
    canvas.stroke_circle(centre, radius, gf::effect_faded(frame.colours.primary, strength), ring_width);
}

const gf::EffectRegistry &pump_station_effect_registry() {
    static const gf::EffectRegistry registry = make_pump_station_effect_registry();
    return registry;
}

} // namespace pocket_reference::exhibits
