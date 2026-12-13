#include "lettering.hpp"

#include <gui_forms/typography/font_families/font_families.hpp>
#include <gui_forms/window.hpp>

#include <algorithm>
#include <cmath>
#include <utility>

namespace material_text {
bool same(const Label& a, const Label& b) noexcept {
    return a.text == b.text && a.x == b.x && a.y == b.y && a.size == b.size && a.face == b.face &&
           a.align == b.align && a.color == b.color && a.opacity == b.opacity;
}
namespace {
gf::Color colour(const Label& label) {
    const std::uint8_t alpha = static_cast<std::uint8_t>(std::lround(std::clamp(label.opacity, 0.f, 1.f) * 255.f));
    return gf::Color::rgba(static_cast<std::uint8_t>(label.color >> 16 & 255U),
                           static_cast<std::uint8_t>(label.color >> 8 & 255U),
                           static_cast<std::uint8_t>(label.color & 255U), alpha);
}
bool overlaps(const gf::Rect& a, const gf::Rect& b) {
    return a.x < b.x + b.width && b.x < a.x + a.width && a.y < b.y + b.height && b.y < a.y + a.height;
}
gf::Rect unite(const gf::Rect& a, const gf::Rect& b) {
    const double l = std::min(a.x, b.x), t = std::min(a.y, b.y);
    const double r = std::max(a.x + a.width, b.x + b.width), s = std::max(a.y + a.height, b.y + b.height);
    return {l, t, r - l, s - t};
}
} // namespace

gf::FontSpec font_for(const Face face, const double size) {
    gf::FontSpec font{};
    font.role = gf::FontRole::content;
    font.size = size;
    font.weight = face == Face::sans_bold ? 700 : 400;
    font.italic = face == Face::serif_italic;
    font.family = face == Face::serif || face == Face::serif_italic ? gf::tinos_font_family : gf::carlito_font_family;
    return font;
}

Lettering::Lettering(gf::StableId id) : gf::Control(std::move(id)) {
    hit_test_transparent = true;
    set_paint_plane(gf::PaintPlane::overlay);
}

void Lettering::set_mapping(const double unit, const gf::Point origin) {
    if (unit == unit_ && origin.x == origin_.x && origin.y == origin_.y) {
        return;
    }
    unit_ = unit;
    origin_ = origin;
    invalidate(gf::Dirty::paint);
}

void Lettering::set_labels(const std::span<const Label> labels) {
    if (labels.size() != labels_.size()) {
        labels_.assign(labels.begin(), labels.end());
        invalidate(gf::Dirty::paint);
        return;
    }
    for (std::size_t i = 0; i < labels.size(); ++i) {
        if (same(labels[i], labels_[i])) {
            continue;
        }
        const gf::Rect before = extent(labels_[i]);
        labels_[i] = labels[i];
        invalidate(unite(before, extent(labels_[i])));
    }
}

float Lettering::width(const std::string_view text, const float size, const Face face) const {
    const gf::BorrowedPointer<gf::Window> owner = window();
    if (!owner) {
        return 0.5f * size * static_cast<float>(text.size());
    }
    return static_cast<float>((*owner).measure_text_extent_utf8(text, font_for(face, size)).logical_size.width);
}

gf::Rect Lettering::extent(const Label& label) const {
    const double size = label.size * unit_;
    const double w = width(label.text, label.size, label.face) * unit_;
    double x = origin_.x + label.x * unit_;
    if (label.align == Align::center) {
        x -= w / 2;
    }
    const double baseline = origin_.y + label.y * unit_;
    // Ascent and descent are within the size for every face here; grow by
    // two logical pixels for antialiasing.
    return {x - 2, baseline - 1.1 * size - 2, w + 4, 1.45 * size + 4};
}

void Lettering::on_paint(gf::Painter& painter, const gf::Rect damage) {
    drawn_ = 0;
    for (const Label& label : labels_) {
        if (label.text.empty() || !overlaps(extent(label), damage)) {
            continue;
        }
        const gf::FontSpec font = font_for(label.face, label.size * unit_);
        double x = origin_.x + label.x * unit_;
        if (label.align == Align::center) {
            x -= painter.measure_text_utf8(label.text, font).width / 2;
        }
        painter.draw_text_utf8({x, origin_.y + label.y * unit_}, label.text, font, colour(label));
        ++drawn_;
    }
}
} // namespace material_text
