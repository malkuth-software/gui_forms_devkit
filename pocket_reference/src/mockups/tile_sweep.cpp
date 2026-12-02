// SPDX-License-Identifier: MIT
#include "tile_sweep.hpp"

#include "../exhibits/exhibit_parts.hpp"
#include "frame_meter.hpp"
#include "speed_palette.hpp"

#include <gui_forms/controls/check_box.hpp>
#include <gui_forms/controls/numeric_up_down.hpp>
#include <gui_forms/controls/panel.hpp>
#include <gui_forms/event/event/event.hpp>
#include <gui_forms/types/painter/painter.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <stxlib/optional.hpp>
#include <string>
#include <utility>
#include <vector>

namespace pocket_reference::exhibits {
namespace {

// The runs travel this many boxes a second along the flow; one run in
// eleven is lit.
constexpr double travel_per_second = 36.0;
constexpr std::uint64_t lit_one_in = 11U;
constexpr double toolbar_height = 40.0;
constexpr double box_height = 15.0;
constexpr double box_gap = 2.0;
constexpr double box_padding = 3.5;
constexpr double wall_margin = 8.0;

// Muted hues for the boxes, and the light tints the lit runs take.
constexpr std::array<gf::Color, 9> box_hues{{
    gf::Color::rgba(52, 96, 168), gf::Color::rgba(110, 72, 158), gf::Color::rgba(36, 124, 102),
    gf::Color::rgba(176, 106, 40), gf::Color::rgba(98, 118, 40), gf::Color::rgba(164, 58, 72),
    gf::Color::rgba(58, 70, 90),  gf::Color::rgba(126, 88, 58), gf::Color::rgba(36, 120, 150),
}};
constexpr gf::Color lit_tint = gf::Color::rgba(126, 178, 255);

std::uint64_t mix(std::uint64_t value) noexcept {
    value += 0x9E3779B97F4A7C15ULL;
    value = (value ^ (value >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    value = (value ^ (value >> 27U)) * 0x94D049BB133111EBULL;
    return value ^ (value >> 31U);
}

} // namespace

bool tile_lit(std::size_t index, double travel) noexcept {
    const double place = static_cast<double>(index) - travel;
    const auto run = static_cast<std::int64_t>(std::floor(place / static_cast<double>(tile_run_length)));
    return mix(static_cast<std::uint64_t>(run) ^ 0xA5A5A5A5ULL) % lit_one_in == 0U;
}

gf::Color tile_colour(std::size_t index, bool lit) noexcept {
    const gf::Color hue = box_hues[static_cast<std::size_t>(mix(index) % box_hues.size())];
    return lit ? speed::mixed(hue, lit_tint, 0.86) : hue;
}

namespace {

class Wall final : public gf::Control {
  public:
    explicit Wall(gf::StableId stable_id) : gf::Control(std::move(stable_id)) {}

    [[nodiscard]] bool paint_depends_on_size() const noexcept override { return true; }
    [[nodiscard]] std::size_t box_count() const noexcept { return count_; }
    [[nodiscard]] std::size_t boxes_in_view() const noexcept { return in_view_; }

    void set_box_count(std::size_t count) {
        count = std::clamp<std::size_t>(count, 100U, 100'000U);
        if (count == count_)
            return;
        count_ = count;
        flow_width_ = -1.0;
        invalidate(gf::Dirty::paint);
    }

    void advance(double seconds) {
        travel_ += seconds * travel_per_second;
        if (travel_ > 1.0e9)
            travel_ = 0.0;
        invalidate(gf::Dirty::paint);
    }

    void on_paint(gf::Painter &painter, gf::Rect local_damage) override {
        static_cast<void>(local_damage);
        const gf::Rect client = client_rectangle();
        painter.fill_rect(client, speed::ground);
        make_flow(painter, client);
        const gf::FontSpec number_font = drawn_font(gf::FontRole::control, 9.0, 600);
        for (std::size_t index = 0U; index < in_view_; ++index) {
            const gf::Rect box = boxes_[index];
            const bool lit = tile_lit(index, travel_);
            painter.fill_rect(box, tile_colour(index, lit));
            painter.draw_text_utf8(gf::Point{box.x + box_padding, box.y + 11.0}, numbers_[index], number_font,
                                   lit ? gf::Color::rgba(14, 22, 40) : speed::ink_strong);
        }
    }

  private:
    // Where every box sits: worked out again only when the width or the
    // count changed.
    void make_flow(gf::Painter &painter, gf::Rect client) {
        if (client.width == flow_width_ && client.height == flow_height_)
            return;
        flow_width_ = client.width;
        flow_height_ = client.height;
        const gf::FontSpec number_font = drawn_font(gf::FontRole::control, 9.0, 600);
        // Digits share one advance in the UI face, so a box's width is its
        // digit count times that advance.
        const double digit = painter.measure_text_utf8("0123456789", number_font).width / 10.0;
        numbers_.resize(count_);
        boxes_.resize(count_);
        double x = wall_margin;
        double y = wall_margin;
        in_view_ = count_;
        for (std::size_t index = 0U; index < count_; ++index) {
            if (numbers_[index].empty())
                numbers_[index] = std::to_string(index);
            const double width = std::ceil(digit * static_cast<double>(numbers_[index].size()) + 2.0 * box_padding);
            if (x > wall_margin && x + width > client.width - wall_margin) {
                x = wall_margin;
                y += box_height + box_gap;
            }
            if (y + box_height > client.height && in_view_ == count_)
                in_view_ = index;
            boxes_[index] = gf::Rect{x, y, width, box_height};
            x += width + box_gap;
        }
    }

    std::vector<std::string> numbers_{};
    std::vector<gf::Rect> boxes_{};
    std::size_t count_{tile_sweep_default_boxes};
    std::size_t in_view_{};
    double flow_width_{-1.0};
    double flow_height_{-1.0};
    double travel_{};
};

class TileSweep final : public gf::Panel, public FrameStep {
  public:
    explicit TileSweep(gf::StableId stable_id) : gf::Panel(std::move(stable_id)) {}

    void build() {
        const double width = tile_sweep_size.width;
        const double height = tile_sweep_size.height;
        meter_ = gf::make_control<FrameMeter>(gf::StableId("tiles.meter"), "GUI.Forms");
        (*meter_).anchor = anchor_top_wide;
        add_at(*this, meter_, gf::Rect{0.0, 0.0, width, frame_meter_height});

        std::shared_ptr<gf::Panel> tools = gf::make_control<gf::Panel>(gf::StableId("tiles.tools"));
        (*tools).anchor = anchor_top_wide;
        add_at(*this, tools, gf::Rect{0.0, frame_meter_height, width, toolbar_height});
        animate_ = gf::make_control<gf::CheckBox>(gf::StableId("tiles.animate"), "Sweep");
        (*animate_).checked = true;
        add_at(*tools, animate_, gf::Rect{14.0, 8.0, 80.0, 24.0});
        add_at(*tools, make_label("tiles.count.caption", "Boxes", 12.0), gf::Rect{104.0, 10.0, 44.0, 20.0});
        count_ = gf::make_control<gf::NumericUpDown>(gf::StableId("tiles.count"));
        (*count_).accessible_name = "Number of boxes";
        (*count_).minimum = 100.0;
        (*count_).maximum = 100'000.0;
        (*count_).increment = 1000.0;
        (*count_).value = static_cast<double>(tile_sweep_default_boxes);
        add_at(*tools, count_, gf::Rect{150.0, 6.0, 96.0, 26.0});
        statistics_ = make_label("tiles.statistics", "", 11.5);
        (*statistics_).anchor = anchor_top_wide;
        add_at(*tools, statistics_, gf::Rect{266.0, 10.0, width - 280.0, 20.0});

        wall_ = gf::make_control<Wall>(gf::StableId("tiles.wall"));
        (*wall_).anchor = anchor_all;
        const double top = frame_meter_height + toolbar_height;
        add_at(*this, wall_, gf::Rect{0.0, top, width, height - top});

        gf::on((*count_).value_changed(), *this, &TileSweep::on_count);
        gf::on((*animate_).checked_changed(), *this, &TileSweep::on_animate);
        (*meter_).set_step(this);
    }

    void step(double seconds) override {
        (*wall_).advance(seconds);
        // The counts change only with the size or the box count.
        if ((*wall_).boxes_in_view() != shown_in_view_ || (*wall_).box_count() != shown_count_) {
            shown_in_view_ = (*wall_).boxes_in_view();
            shown_count_ = (*wall_).box_count();
            std::array<char, 160> text{};
            std::snprintf(text.data(), text.size(),
                          "%zu boxes with text, flowed once per size; the %zu in view recoloured every frame",
                          shown_count_, shown_in_view_);
            (*statistics_).text = std::string(text.data());
        }
    }

  protected:
    void on_dispose() noexcept override {
        if (meter_)
            (*meter_).set_step(nullptr);
        gf::Panel::on_dispose();
    }

  private:
    void on_count(double value) {
        (*wall_).set_box_count(static_cast<std::size_t>(std::max(0.0, std::round(value))));
    }
    void on_animate(bool checked) { (*meter_).set_running(checked); }

    std::shared_ptr<FrameMeter> meter_{};
    std::shared_ptr<gf::CheckBox> animate_{};
    std::shared_ptr<gf::NumericUpDown> count_{};
    std::shared_ptr<gf::Label> statistics_{};
    std::shared_ptr<Wall> wall_{};
    std::size_t shown_count_{};
    std::size_t shown_in_view_{};
};

} // namespace

std::unique_ptr<gf::Window> make_tile_sweep() {
    std::shared_ptr<TileSweep> root = gf::make_control<TileSweep>(gf::StableId("tiles.root"));
    (*root).build();
    std::unique_ptr<gf::Window> window = std::make_unique<gf::Window>(root, tile_sweep_size);
    (*window).perform_layout();
    return window;
}

} // namespace pocket_reference::exhibits
