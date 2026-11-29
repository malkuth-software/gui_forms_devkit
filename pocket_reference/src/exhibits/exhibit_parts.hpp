// SPDX-License-Identifier: MIT
#pragma once
// Small shared pieces of Pocket Reference's exhibits (the light programs its
// Mockups menu opens: operator_station, signal_analyser, claim_form,
// node_graph): placing a child at its bounds, labels in a size and weight,
// the anchor sets, and the windows-professional palette the drawn parts use
// so that they sit with the stock controls.
#include <gui_forms/control/control/control.hpp>
#include <gui_forms/control/stable_id/stable_id.hpp>
#include <gui_forms/controls/label.hpp>
#include <gui_forms/drawing/color/color.hpp>
#include <gui_forms/types/geometry/geometry.hpp>
#include <gui_forms/types/paint_types/paint_types.hpp>

#include <cstdint>
#include <memory>
#include <string>
#include <stxlib/optional.hpp>
#include <utility>

namespace pocket_reference::exhibits {

namespace gf = gui_forms;

// Puts `child` in `parent` at `bounds` (the parent's coordinates).
template <typename Child>
void add_at(gf::Control &parent, const std::shared_ptr<Child> &child, gf::Rect bounds) {
    (*child).set_requested_bounds(bounds);
    parent.add_child(child);
}

// A label in the control face at `size` and `weight`.
inline std::shared_ptr<gf::Label> make_label(std::string id, std::string text, double size = 12.0,
                                             std::uint16_t weight = 400) {
    std::shared_ptr<gf::Label> made = gf::make_control<gf::Label>(gf::StableId(std::move(id)), std::move(text));
    gf::FontSpec font{};
    font.role = gf::FontRole::control;
    font.size = size;
    font.weight = weight;
    (*made).font = stxlib::Optional<gf::FontSpec>::of(font);
    return made;
}

// A font for drawn text: `role` at `size` and `weight`.
inline gf::FontSpec drawn_font(gf::FontRole role, double size, std::uint16_t weight = 400) {
    gf::FontSpec font{};
    font.role = role;
    font.size = size;
    font.weight = weight;
    return font;
}

inline constexpr gf::AnchorStyles anchor_all =
    gf::AnchorStyles::top | gf::AnchorStyles::bottom | gf::AnchorStyles::left | gf::AnchorStyles::right;
inline constexpr gf::AnchorStyles anchor_top_wide = gf::AnchorStyles::top | gf::AnchorStyles::left | gf::AnchorStyles::right;
inline constexpr gf::AnchorStyles anchor_top_right = gf::AnchorStyles::top | gf::AnchorStyles::right;
inline constexpr gf::AnchorStyles anchor_right_tall =
    gf::AnchorStyles::top | gf::AnchorStyles::bottom | gf::AnchorStyles::right;
inline constexpr gf::AnchorStyles anchor_bottom_wide =
    gf::AnchorStyles::bottom | gf::AnchorStyles::left | gf::AnchorStyles::right;
inline constexpr gf::AnchorStyles anchor_bottom_left = gf::AnchorStyles::bottom | gf::AnchorStyles::left;
inline constexpr gf::AnchorStyles anchor_bottom_right = gf::AnchorStyles::bottom | gf::AnchorStyles::right;

// The windows-professional surfaces and inks the drawn parts use.
namespace palette {
inline constexpr gf::Color paper = gf::Color::rgba(255, 255, 255);
inline constexpr gf::Color canvas = gf::Color::rgba(250, 251, 252);
inline constexpr gf::Color grid = gf::Color::rgba(226, 230, 236);
inline constexpr gf::Color grid_strong = gf::Color::rgba(200, 206, 214);
inline constexpr gf::Color frame = gf::Color::rgba(171, 173, 179);
inline constexpr gf::Color ink = gf::Color::rgba(30, 30, 30);
inline constexpr gf::Color soft_ink = gf::Color::rgba(96, 104, 114);
inline constexpr gf::Color accent = gf::Color::rgba(0, 120, 215);
inline constexpr gf::Color running = gf::Color::rgba(46, 160, 67);
inline constexpr gf::Color stopped = gf::Color::rgba(150, 156, 164);
inline constexpr gf::Color tripped = gf::Color::rgba(209, 52, 56);
inline constexpr gf::Color warning = gf::Color::rgba(202, 130, 0);
inline constexpr gf::Color liquid = gf::Color::rgba(74, 144, 226);
inline constexpr gf::Color liquid_deep = gf::Color::rgba(52, 112, 196);
inline constexpr gf::Color steel_light = gf::Color::rgba(236, 238, 241);
inline constexpr gf::Color steel_dark = gf::Color::rgba(168, 172, 178);
} // namespace palette

} // namespace pocket_reference::exhibits
