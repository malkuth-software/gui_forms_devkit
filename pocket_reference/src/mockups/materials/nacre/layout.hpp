#pragma once
#include "gui_forms/semantics.hpp"
#include "study.hpp"
#include <charconv>
#include <string_view>
namespace marsh {
using Role = gui_forms::SemanticRole;

struct Part {
    const char* id;
    const char* name;
    Hit hit;
    Role role;
    gui_forms::Rect bounds;
};
// Each entry places a retained control on the common sheet, in paper units.
constexpr Part parts[]{{"menu.file", "File", Hit::file, Role::button, {307, 2, 93, 52}},
                       {"menu.edit", "Edit", Hit::edit, Role::button, {417, 2, 96, 52}},
                       {"menu.listen", "Listen", Hit::listen, Role::button, {530, 2, 118, 52}},
                       {"menu.view", "View", Hit::view, Role::button, {667, 2, 105, 52}},
                       {"track.marsh", "Salt marsh", Hit::track, Role::list_item, {0, 169, 380, 138}},
                       {"track.pool", "Rock pools", Hit::track, Role::list_item, {0, 307, 380, 138}},
                       {"track.grass", "Dune grass", Hit::track, Role::list_item, {0, 445, 380, 138}},
                       {"track.buoy", "Bell buoy", Hit::track, Role::list_item, {0, 583, 380, 138}},
                       {"track.forest", "Wet forest", Hit::track, Role::list_item, {0, 721, 380, 138}},
                       {"track.rain", "Rain on glass", Hit::track, Role::list_item, {0, 859, 380, 138}},
                       {"transport.seek", "Playback position", Hit::seek, Role::slider, {420, 272, 1080, 265}},
                       {"transport.previous", "Previous", Hit::previous, Role::button, {478, 570, 145, 108}},
                       {"transport.play", "Play", Hit::play, Role::button, {625, 570, 155, 108}},
                       {"transport.next", "Next", Hit::next, Role::button, {785, 570, 145, 108}},
                       {"transport.loop", "Loop", Hit::loop, Role::check_box, {940, 570, 142, 108}},
                       {"mix.gain", "Gain", Hit::gain, Role::slider, {644, 719, 361, 54}},
                       {"mix.pan", "Pan", Hit::pan, Role::slider, {644, 776, 361, 54}},
                       {"mix.normalize", "Normalize", Hit::normal, Role::check_box, {413, 873, 201, 62}},
                       {"mix.high", "High-pass", Hit::high, Role::slider, {659, 854, 112, 110}},
                       {"mix.low", "Low-pass", Hit::low, Role::slider, {899, 854, 112, 110}},
                       {"mix.reset", "Reset", Hit::reset, Role::button, {1169, 855, 165, 108}},
                       {"mix.apply", "Apply", Hit::apply, Role::button, {1353, 855, 166, 108}}};
inline float level(const Controls& c, Hit h) {
    switch (h) {
    case Hit::gain:
        return c.mix.gain;
    case Hit::pan:
        return c.mix.pan;
    case Hit::high:
        return c.mix.high;
    case Hit::low:
        return c.mix.low;
    case Hit::seek:
        return c.playhead;
    default:
        return 0;
    }
}
inline void set_level(Controls& c, Hit h, float v) {
    switch (h) {
    case Hit::gain:
        c.mix.gain = v;
        break;
    case Hit::pan:
        c.mix.pan = v;
        break;
    case Hit::high:
        c.mix.high = v;
        break;
    case Hit::low:
        c.mix.low = v;
        break;
    case Hit::seek:
        c.playhead = v;
        break;
    default:
        break;
    }
}
inline Point center(const Part& p) {
    return {float(p.bounds.x + p.bounds.width * .5), float(p.bounds.y + p.bounds.height * .5)};
}
} // namespace marsh
