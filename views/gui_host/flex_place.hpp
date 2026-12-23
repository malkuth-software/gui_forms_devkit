#pragma once

#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/flex_panel.hpp"
#include "gui_forms/layout/style/layout_style.hpp"
#include "gui_forms/types/geometry/geometry.hpp"

#include <memory>
#include <string>
#include <utility>

// Rows and columns of controls, as this view's windows and panels lay them
// out.
namespace gui_forms::gui_host {

// How a child sits in its flex panel: its size (0: from its content, or
// stretched), and how much of the space left over it takes.
struct FlexPlace final {
    double width{};
    double height{};
    double grow{};
};

[[nodiscard]] inline SizeValue length_of(double units) noexcept {
    const SizeValue value{SizeKind::length_percentage, LengthPercentage{LogicalLength{units}, 0.0}};
    return value;
}

template <typename Child>
void add_item(FlexPanel& panel, const std::shared_ptr<Child>& child, const FlexPlace& place) {
    (*child).margin = Insets{};
    panel.add_child(child);
    FlexItemLayout layout{};
    layout.flex.grow = FlexFactor{place.grow};
    layout.flex.shrink = FlexFactor{place.grow > 0.0 ? 1.0 : 0.0};
    if (place.width > 0.0) {
        layout.width = length_of(place.width);
    }
    if (place.height > 0.0) {
        layout.height = length_of(place.height);
    }
    panel.set_item_layout(*child, layout);
}

// A flex panel along `direction`, `gap` units between its items, inside
// `padding`. A row's items are centred on it; a column's fill its width.
[[nodiscard]] inline std::shared_ptr<FlexPanel> make_flex(StableId id, FlexDirection direction, double gap,
                                                          Insets padding) {
    const std::shared_ptr<FlexPanel> made = make_control<FlexPanel>(std::move(id));
    (*made).flex_direction = direction;
    (*made).padding = padding;
    (*made).margin = Insets{};
    const LengthPercentage spacing{LogicalLength{gap}, 0.0};
    if (direction == FlexDirection::column) {
        (*made).align_items = LayoutAlignment::stretch;
        (*made).row_gap = spacing;
    } else {
        (*made).align_items = LayoutAlignment::center;
        (*made).column_gap = spacing;
    }
    return made;
}

} // namespace gui_forms::gui_host
