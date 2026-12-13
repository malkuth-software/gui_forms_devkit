#pragma once
// Lettering for the material scenes. A scene's labels are GUI.Forms text:
// shaped, fallen back, scaled to the window and drawn at device pixels by
// the text engine, on the overlay plane above the scene's live surface. A
// scene positions its labels in its own design units; the Lettering
// control maps them into the window. No glyph is a pixel of the surface.
#include <gui_forms/control.hpp>
#include <gui_forms/types/painter/painter.hpp>

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace material_text {
namespace gf = gui_forms;

// The faces the scenes letter in, each a bundled GUI.Forms family: Carlito
// for the sans faces, Tinos for the serif ones.
enum class Face : std::uint8_t { sans, sans_bold, serif, serif_italic };
enum class Align : std::uint8_t { left, center };

// One line of lettering, in the scene's design units: the start of its
// baseline (its middle when centred), the size in design pixels, the
// colour as 0xRRGGBB and an opacity.
struct Label {
    std::string text;
    float x = 0, y = 0, size = 16;
    Face face = Face::sans;
    Align align = Align::left;
    std::uint32_t color = 0;
    float opacity = 1;
};
[[nodiscard]] bool same(const Label& a, const Label& b) noexcept;

[[nodiscard]] gf::FontSpec font_for(Face face, double size);

// The width of a label's text, in design units, for scenes that leave room
// for their lettering in the surface (a construction line broken under its
// label).
class Measure {
  public:
    virtual ~Measure() = default;
    [[nodiscard]] virtual float width(std::string_view text, float size, Face face) const = 0;
};

class Lettering final : public gf::Control, public Measure {
  public:
    explicit Lettering(gf::StableId id);
    // Design units to this control's logical coordinates: p * unit + origin.
    // A change damages every label.
    void set_mapping(double unit, gf::Point origin);
    // Replaces the labels. Damages only the labels that changed: the union
    // of each changed label's old and new extent.
    void set_labels(std::span<const Label> labels);
    [[nodiscard]] std::span<const Label> labels() const noexcept { return labels_; }
    [[nodiscard]] double unit() const noexcept { return unit_; }
    // Through the window's text engine; an estimate while detached.
    [[nodiscard]] float width(std::string_view text, float size, Face face) const override;
    // The labels the last paint drew.
    [[nodiscard]] std::size_t drawn() const noexcept { return drawn_; }
    void on_paint(gf::Painter& painter, gf::Rect damage) override;

  private:
    [[nodiscard]] gf::Rect extent(const Label& label) const;
    std::vector<Label> labels_;
    double unit_ = 1;
    gf::Point origin_{};
    std::size_t drawn_ = 0;
};
} // namespace material_text
