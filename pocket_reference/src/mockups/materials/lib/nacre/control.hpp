#pragma once
#include "geometry.hpp"
#include <gui_forms/control.hpp>
#include <gui_forms/control/product/resolved_product.hpp>
#include <gui_forms/theme/stock_anatomies/stock_anatomies.hpp>
#include <gui_forms/types/painter/painter.hpp>
namespace nacre {
namespace gf = gui_forms;
inline constexpr std::array<std::string_view, 3> finishes{"satin", "ivory", "pearl"};
// The material's response, which the theme chooses. A part's height above
// the sheet (Style::elevation) is a length, so it is the form's: the depth
// of the part's relief in the sheet's grid, which the studio reads.
inline constexpr std::array<gf::StylePropertyDeclaration, 2> settings{
    {{.name = "--tension",
      .kind = gf::StylePropertyKind::number,
      .minimum = 0,
      .maximum = 1,
      .initial_number = .3,
      .use = gf::StylePropertyUse::arrangement},
     {.name = "--finish",
      .kind = gf::StylePropertyKind::choice,
      .choices = finishes,
      .initial_choice = 0,
      .use = gf::StylePropertyUse::arrangement}}};
inline gf::ControlAnatomy mounted_type(gf::ControlAnatomy t) {
    if (t.control_id == "button") {
        t.control_id = "nacre_button";
    } else if (t.control_id == "check_box") {
        t.control_id = "nacre_check";
    } else if (t.control_id == "track_bar") {
        t.control_id = "nacre_range";
    } else {
        return {};
    }
    t.style_properties = settings;
    return t;
}
inline std::span<const gf::ControlAnatomy> types() {
    struct Catalogue {
        std::array<gf::ControlAnatomy, 3> records{};
        Catalogue() {
            std::size_t next = 0;
            for (const gf::ControlAnatomy& t : gf::stock_control_anatomies()) {
                const gf::ControlAnatomy a = mounted_type(t);
                if (!a.control_id.empty()) {
                    records.at(next++) = a;
                }
            }
        }
    };
    static const Catalogue table{};
    return table.records;
}
// The theme's half of a part's style; the elevation is left at 0 for the
// caller to take from the part's relief.
inline Style read_style(const gf::Control& c) {
    const gf::StyleValue t = gf::product::part_value(c, "", "--tension");
    const gf::StyleValue f = gf::product::part_value(c, "", "--finish");
    return {0.f, float(t.number), static_cast<Finish>(f.choice)};
}
// The instance owns its local objects, including positions, independent
// of the selected theme. Preserve all native input and semantic actions.
template <typename Base, typename Listener> class Mounted final : public Base {
    Listener events;
    gf::ControlAnatomy published;

  public:
    Assembly geometry;
    bool decorated = true;
    template <typename... Args>
    explicit Mounted(gf::StableId id, Listener listener, Args&&... args)
        : Base(std::move(id), std::forward<Args>(args)...), events(listener),
          published(mounted_type(Base::anatomy())) {
        published.style_properties = settings;
        (*this).set_paint_plane(gf::PaintPlane::overlay);
    }
    const gf::ControlAnatomy& anatomy() const noexcept override { return published; }
    void on_mouse_enter() override {
        Base::on_mouse_enter();
        events.hover(true);
    }
    void on_mouse_leave() override {
        Base::on_mouse_leave();
        events.hover(false);
    }
    void on_paint(gf::Painter& p, gf::Rect damage) override {
        if (!decorated) {
            Base::on_paint(p, damage);
            return;
        }
        if ((*this).focused_in_surface() && (*this).surface_focus_cue_visible()) {
            const gf::Rect r = (*this).client_rectangle();
            if (r.width > 12 && r.height > 5) {
                p.fill_rect({5, r.height - 3, r.width - 10, 1.5}, gf::Color::rgba(22, 108, 104, 120));
            }
        }
    }
};
} // namespace nacre
