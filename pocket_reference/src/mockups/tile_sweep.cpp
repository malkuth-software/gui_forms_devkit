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

// The band takes this many seconds to cross the wall once; sector hues
// drift one place every this many seconds.
constexpr double sweep_seconds = 3.0;
constexpr double drift_seconds = 0.6;
constexpr double toolbar_height = 40.0;
constexpr double tile_gap = 2.0;
constexpr double tile_height = 20.0;

std::uint64_t mix(std::uint64_t value) noexcept {
    value += 0x9E3779B97F4A7C15ULL;
    value = (value ^ (value >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    value = (value ^ (value >> 27U)) * 0x94D049BB133111EBULL;
    return value ^ (value >> 31U);
}

} // namespace

gf::Color tile_colour(std::size_t index, std::size_t columns, double phase) noexcept {
    columns = std::max<std::size_t>(columns, 1U);
    // The sector's hue: sectors shift one hue along each drift step, so
    // colour runs travel down the wall.
    const std::size_t sector = index / tile_sector_size;
    const std::size_t drift = static_cast<std::size_t>(phase * sweep_seconds / drift_seconds);
    const std::size_t hue = static_cast<std::size_t>(mix(sector + drift) % speed::tile_hues.size());
    gf::Color colour = speed::tile_hues[hue];
    // The band: a diagonal wave whose crest crosses the wall once a turn.
    const double column = static_cast<double>(index % columns) / static_cast<double>(columns);
    const double row = static_cast<double>(index / columns) / static_cast<double>(columns);
    double distance = std::abs(std::fmod(column + row * 0.6 - phase * 1.6 + 2.0, 1.6) - 0.8);
    distance = std::clamp(1.0 - distance / 0.12, 0.0, 1.0);
    if (distance > 0.0)
        colour = speed::mixed(colour, gf::Color::rgba(235, 244, 255), 0.75 * distance);
    return colour;
}

namespace {

class Wall final : public gf::Control {
  public:
    explicit Wall(gf::StableId stable_id) : gf::Control(std::move(stable_id)) {}

    [[nodiscard]] bool paint_depends_on_size() const noexcept override { return true; }
    [[nodiscard]] std::size_t tile_count() const noexcept { return numbers_.size(); }

    void set_tile_width(double width) {
        width = std::clamp(width, 18.0, 80.0);
        if (width == tile_width_)
            return;
        tile_width_ = width;
        grid_width_ = -1.0;
        invalidate(gf::Dirty::paint);
    }

    void advance(double seconds) {
        phase_ = std::fmod(phase_ + seconds / sweep_seconds, 1.0);
        invalidate(gf::Dirty::paint);
    }

    void on_paint(gf::Painter &painter, gf::Rect local_damage) override {
        static_cast<void>(local_damage);
        const gf::Rect client = client_rectangle();
        painter.fill_rect(client, speed::ground);
        make_grid(client);
        const gf::FontSpec number_font = drawn_font(gf::FontRole::control, 9.5, 600);
        const double pitch_x = tile_width_ + tile_gap;
        const double pitch_y = tile_height + tile_gap;
        for (std::size_t index = 0U; index < numbers_.size(); ++index) {
            const double x = client.x + 8.0 + static_cast<double>(index % columns_) * pitch_x;
            const double y = client.y + 6.0 + static_cast<double>(index / columns_) * pitch_y;
            painter.fill_rect(gf::Rect{x, y, tile_width_, tile_height}, tile_colour(index, columns_, phase_));
            painter.draw_text_utf8(gf::Point{x + 3.0, y + 14.0}, numbers_[index], number_font, speed::ink_strong);
        }
    }

  private:
    // The grid for this size: made again only when the size or the tile
    // width changed.
    void make_grid(gf::Rect client) {
        if (client.width == grid_width_ && client.height == grid_height_)
            return;
        grid_width_ = client.width;
        grid_height_ = client.height;
        columns_ = std::max<std::size_t>(1U, static_cast<std::size_t>((client.width - 16.0 + tile_gap) /
                                                                       (tile_width_ + tile_gap)));
        const std::size_t rows = std::max<std::size_t>(
            1U, static_cast<std::size_t>((client.height - 12.0 + tile_gap) / (tile_height + tile_gap)));
        const std::size_t count = columns_ * rows;
        if (numbers_.size() != count) {
            numbers_.clear();
            numbers_.reserve(count);
            for (std::size_t index = 0U; index < count; ++index)
                numbers_.push_back(std::to_string(index));
        }
    }

    std::vector<std::string> numbers_{};
    std::size_t columns_{1U};
    double tile_width_{26.0};
    double grid_width_{-1.0};
    double grid_height_{-1.0};
    double phase_{};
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
        add_at(*tools, make_label("tiles.width.caption", "Tile width", 12.0), gf::Rect{104.0, 10.0, 70.0, 20.0});
        tile_width_ = gf::make_control<gf::NumericUpDown>(gf::StableId("tiles.width"));
        (*tile_width_).accessible_name = "Tile width";
        (*tile_width_).minimum = 18.0;
        (*tile_width_).maximum = 80.0;
        (*tile_width_).increment = 2.0;
        (*tile_width_).value = 26.0;
        add_at(*tools, tile_width_, gf::Rect{176.0, 6.0, 70.0, 26.0});
        statistics_ = make_label("tiles.statistics", "", 11.5);
        (*statistics_).anchor = anchor_top_wide;
        add_at(*tools, statistics_, gf::Rect{266.0, 10.0, width - 280.0, 20.0});

        wall_ = gf::make_control<Wall>(gf::StableId("tiles.wall"));
        (*wall_).anchor = anchor_all;
        const double top = frame_meter_height + toolbar_height;
        add_at(*this, wall_, gf::Rect{0.0, top, width, height - top});

        gf::on((*tile_width_).value_changed(), *this, &TileSweep::on_tile_width);
        gf::on((*animate_).checked_changed(), *this, &TileSweep::on_animate);
        (*meter_).set_step(this);
    }

    void step(double seconds) override {
        (*wall_).advance(seconds);
        // The tile count changes only with the size or the tile width.
        if ((*wall_).tile_count() != shown_count_) {
            shown_count_ = (*wall_).tile_count();
            std::array<char, 120> text{};
            std::snprintf(text.data(), text.size(), "%zu tiles, every one recoloured every frame", shown_count_);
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
    void on_tile_width(double value) { (*wall_).set_tile_width(value); }
    void on_animate(bool checked) { (*meter_).set_running(checked); }

    std::shared_ptr<FrameMeter> meter_{};
    std::shared_ptr<gf::CheckBox> animate_{};
    std::shared_ptr<gf::NumericUpDown> tile_width_{};
    std::shared_ptr<gf::Label> statistics_{};
    std::shared_ptr<Wall> wall_{};
    std::size_t shown_count_{};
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
