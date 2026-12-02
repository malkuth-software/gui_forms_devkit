// SPDX-License-Identifier: MIT
#include "tile_sweep.hpp"

#include "../exhibits/exhibit_parts.hpp"
#include "frame_meter.hpp"
#include "speed_palette.hpp"
#include "speed_stage.hpp"

#include <gui_forms/controls/check_box.hpp>
#include <gui_forms/controls/numeric_up_down.hpp>
#include <gui_forms/controls/panel.hpp>
#include <gui_forms/surface_root/sub_surface/sub_surface_host.hpp>
#include <gui_forms/event/event/event.hpp>
#include <gui_forms/types/painter/painter.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <span>
#include <stxlib/optional.hpp>
#include <string>
#include <string_view>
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
// Lit boxes turn this blue, deep enough that the white numbers keep at least
// 4.5:1 on it, so the numbers never change colour and never repaint.
constexpr gf::Color lit_blue = gf::Color::rgba(52, 116, 214);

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
    return lit ? lit_blue : hue;
}

namespace {

// Where every box sits and what colour it is, shared by the wall and its
// rows. The flow is worked out again only when the size or the count
// changed.
struct Flow final {
    std::vector<std::string> numbers{};
    std::vector<gf::Rect> boxes{};
    std::vector<gf::Color> colours{};
    std::vector<std::uint8_t> lit{};
    // The first box of each row, and one past the last box in view.
    std::vector<std::size_t> row_starts{};
    std::size_t count{tile_sweep_default_boxes};
    std::size_t in_view{};
};

// One row of the wall: its boxes and their numbers, recorded again only when
// one of its boxes changes colour, and rasterised only where it did.
class Row final : public gf::Control {
  public:
    Row(gf::StableId stable_id, std::shared_ptr<Flow> flow, std::size_t first, std::size_t end)
        : gf::Control(std::move(stable_id)), flow_(std::move(flow)), first_(first), end_(end) {}

    [[nodiscard]] std::size_t first() const noexcept { return first_; }
    [[nodiscard]] std::size_t end() const noexcept { return end_; }

    void on_paint(gf::Painter &painter, gf::Rect local_damage) override {
        static_cast<void>(local_damage);
        const Flow &flow = *flow_;
        const double top = requested_bounds().y;
        local_.clear();
        for (std::size_t index = first_; index < end_; ++index) {
            gf::Rect box = flow.boxes[index];
            box.y -= top;
            local_.push_back(box);
        }
        painter.fill_rects_each(local_, std::span<const gf::Color>(flow.colours.data() + first_, end_ - first_));
        const gf::FontSpec number_font = drawn_font(gf::FontRole::control, 9.0, 600);
        for (std::size_t index = first_; index < end_; ++index) {
            const gf::Rect &box = local_[index - first_];
            painter.draw_text_utf8(gf::Point{box.x + box_padding, box.y + 11.0}, flow.numbers[index], number_font,
                                   speed::ink_strong);
        }
    }

  private:
    std::shared_ptr<Flow> flow_;
    std::size_t first_{};
    std::size_t end_{};
    std::vector<gf::Rect> local_{};
};

// The wall: lays the boxes out into rows when its size or the count changes,
// and each frame damages only the boxes that changed colour, in their rows.
// What the window's thread reads of the wall, written on the sub-surface's
// thread.
struct WallStats final {
    std::atomic<std::size_t> count{tile_sweep_default_boxes};
    std::atomic<std::size_t> in_view{};
    std::atomic<std::size_t> changed{};
    std::atomic<std::size_t> steps{};
};

// The toolbar's commands to the wall.
enum WallCommand : std::uint32_t { wall_count = 1U, wall_repaint_all = 2U, wall_running = 3U };

// The wall, the root of the sub-surface: lays the boxes out into rows on
// change and steps on the sub-surface's own clock.
class Wall final : public SpeedStage {
  public:
    Wall(gf::StableId stable_id, std::shared_ptr<WallStats> stats)
        : SpeedStage(std::move(stable_id)), flow_(std::make_shared<Flow>()), stats_(std::move(stats)) {}

    void command(std::uint32_t kind, double value) override {
        switch (kind) {
        case wall_count:
            set_box_count(static_cast<std::size_t>(std::max(0.0, std::round(value))));
            break;
        case wall_repaint_all:
            repaint_all_ = value != 0.0;
            break;
        case wall_running:
            set_running(value != 0.0);
            break;
        default:
            break;
        }
    }

    [[nodiscard]] std::size_t box_count() const noexcept { return (*flow_).count; }
    [[nodiscard]] std::size_t boxes_in_view() const noexcept { return (*flow_).in_view; }
    [[nodiscard]] std::size_t changed_last_frame() const noexcept { return changed_; }
    // Every box repainted every frame, as an immediate-mode wall would be.
    void set_repaint_all(bool all) noexcept { repaint_all_ = all; }

    void set_box_count(std::size_t count) {
        count = std::clamp<std::size_t>(count, 100U, 100'000U);
        if (count == (*flow_).count)
            return;
        (*flow_).count = count;
        flowed_size_ = gf::Size{};
    }

    void on_paint(gf::Painter &painter, gf::Rect local_damage) override {
        static_cast<void>(local_damage);
        painter.fill_rect(client_rectangle(), speed::ground);
    }
    // The wall fills its own ground: no themed surface material beneath it.
    void on_paint_background(gf::PaintEventArgs &arguments) override { static_cast<void>(arguments); }

  protected:
    void step(double seconds) override {
        advance(seconds);
        WallStats &stats = *stats_;
        stats.count.store((*flow_).count, std::memory_order_relaxed);
        stats.in_view.store((*flow_).in_view, std::memory_order_relaxed);
        stats.changed.fetch_add(changed_, std::memory_order_relaxed);
        stats.steps.fetch_add(1U, std::memory_order_relaxed);
    }

  private:
    void advance(double seconds) {
        travel_ += seconds * travel_per_second;
        if (travel_ > 1.0e9)
            travel_ = 0.0;
        reflow();
        Flow &flow = *flow_;
        changed_ = 0U;
        // Each row damages one span, from its first changed box to its last:
        // the window keeps at most DamageRegion::maximum_rectangles (64)
        // rectangles a frame and joins only rectangles that tile exactly, so
        // a rectangle per box (about 80 when the runs step) would collapse
        // to the whole wall. A span per row stays under that.
        for (std::size_t row = 0U; row < rows_.size(); ++row) {
            Row &strip = *rows_[row];
            double left = 0.0;
            double right = -1.0;
            for (std::size_t index = strip.first(); index < strip.end(); ++index) {
                const bool lit = tile_lit(index, travel_);
                if (lit == (flow.lit[index] != 0U))
                    continue;
                flow.lit[index] = lit ? 1U : 0U;
                flow.colours[index] = tile_colour(index, lit);
                ++changed_;
                const gf::Rect &box = flow.boxes[index];
                if (right < left) {
                    left = box.x;
                    right = box.x + box.width;
                } else {
                    left = std::min(left, box.x);
                    right = std::max(right, box.x + box.width);
                }
            }
            if (repaint_all_)
                strip.invalidate(gf::Dirty::paint);
            else if (right > left)
                strip.invalidate(gf::Rect{left, 0.0, right - left, box_height});
        }
    }

    // The flow and the rows for this size: made again only when the size or
    // the count changed (retained mode: lay out on change). Called when the
    // window is first laid out and then before each frame's step.
    void reflow() {
        const gf::Rect client = client_rectangle();
        const gf::Size size{client.width, client.height};
        if (!(size.width > 0.0) || (size.width == flowed_size_.width && size.height == flowed_size_.height))
            return;
        flowed_size_ = size;
        Flow &flow = *flow_;
        const gf::FontSpec number_font = drawn_font(gf::FontRole::control, 9.0, 600);
        // Digits share one advance in the UI face, so a box's width is its
        // digit count times that advance.
        const double digit = measure_text_extent_utf8("0123456789", number_font).logical_size.width / 10.0;
        flow.numbers.resize(flow.count);
        flow.boxes.resize(flow.count);
        flow.row_starts.clear();
        double x = wall_margin;
        double y = wall_margin;
        flow.in_view = flow.count;
        flow.row_starts.push_back(0U);
        for (std::size_t index = 0U; index < flow.count; ++index) {
            if (flow.numbers[index].empty())
                flow.numbers[index] = std::to_string(index);
            const double width = std::ceil(digit * static_cast<double>(flow.numbers[index].size()) + 2.0 * box_padding);
            if (x > wall_margin && x + width > client.width - wall_margin) {
                x = wall_margin;
                y += box_height + box_gap;
                if (y + box_height > client.height) {
                    flow.in_view = index;
                    break;
                }
                flow.row_starts.push_back(index);
            }
            flow.boxes[index] = gf::Rect{x, y, width, box_height};
            x += width + box_gap;
        }
        flow.row_starts.push_back(flow.in_view);
        flow.lit.assign(flow.in_view, 0U);
        flow.colours.resize(flow.in_view);
        for (std::size_t index = 0U; index < flow.in_view; ++index) {
            const bool lit = tile_lit(index, travel_);
            flow.lit[index] = lit ? 1U : 0U;
            flow.colours[index] = tile_colour(index, lit);
        }
        for (const std::shared_ptr<Row> &row : rows_)
            static_cast<void>(remove_child((*row).runtime_id()));
        rows_.clear();
        for (std::size_t row = 0U; row + 1U < flow.row_starts.size(); ++row) {
            const std::size_t first = flow.row_starts[row];
            const std::size_t end = flow.row_starts[row + 1U];
            if (first >= end)
                continue;
            std::shared_ptr<Row> strip = gf::make_control<Row>(gf::StableId("tiles.row." + std::to_string(row)),
                                                               flow_, first, end);
            add_at(*this, strip, gf::Rect{0.0, flow.boxes[first].y, client.width, box_height});
            rows_.push_back(std::move(strip));
        }
    }

  private:
    std::shared_ptr<Flow> flow_;
    std::shared_ptr<WallStats> stats_;
    std::vector<std::shared_ptr<Row>> rows_{};
    gf::Size flowed_size_{};
    std::size_t changed_{};
    double travel_{};
    bool repaint_all_{};
};

// Makes the wall on the sub-surface's thread.
struct MakeWall final {
    std::shared_ptr<WallStats> stats;
    std::shared_ptr<SpeedStage> operator()() const {
        return gf::make_control<Wall>(gf::StableId("tiles.wall"), stats);
    }
};

// The window's side: the frame meter, the toolbar and the host the wall's
// sub-surface is composed into. The meter's step reads the wall's counters
// for the statistics line; the toolbar posts commands to the wall.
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
        all_ = gf::make_control<gf::CheckBox>(gf::StableId("tiles.all"), "Repaint every box");
        add_at(*tools, all_, gf::Rect{262.0, 8.0, 150.0, 24.0});
        statistics_ = make_label("tiles.statistics", "", 11.5);
        (*statistics_).anchor = anchor_top_wide;
        add_at(*tools, statistics_, gf::Rect{428.0, 10.0, width - 442.0, 20.0});

        const double top = frame_meter_height + toolbar_height;
        host_ = gf::make_control<gf::SubSurfaceHost>(gf::StableId("tiles.live"));
        (*host_).anchor = anchor_all;
        add_at(*this, host_, gf::Rect{0.0, top, width, height - top});

        gf::on((*count_).value_changed(), *this, &TileSweep::on_count);
        gf::on((*animate_).checked_changed(), *this, &TileSweep::on_animate);
        gf::on((*all_).checked_changed(), *this, &TileSweep::on_all);
        (*meter_).set_host(host_);
        (*meter_).set_step(this);
    }

    // The meter's step on the window's thread: the statistics line, at most
    // twice a second, from the wall's counters.
    void step(double seconds) override {
        start_content();
        statistics_clock_ += seconds;
        if (statistics_clock_ < 0.5)
            return;
        statistics_clock_ = 0.0;
        const WallStats &stats = *stats_;
        const std::size_t steps = stats.steps.load(std::memory_order_relaxed);
        const std::size_t changed = stats.changed.load(std::memory_order_relaxed);
        const double per_step =
            steps > steps_seen_ ? static_cast<double>(changed - changed_seen_) / static_cast<double>(steps - steps_seen_)
                                : 0.0;
        steps_seen_ = steps;
        changed_seen_ = changed;
        std::array<char, 200> text{};
        std::snprintf(text.data(), text.size(),
                      "%zu boxes on a sub-surface thread; %zu in view; %.0f changed per frame, %s",
                      stats.count.load(std::memory_order_relaxed), stats.in_view.load(std::memory_order_relaxed),
                      per_step, (*all_).checked.read() ? "every box repainted" : "only those repainted");
        const std::string_view shown(text.data());
        if ((*statistics_).text.read() != shown)
            (*statistics_).text = std::string(shown);
    }

  protected:
    void on_dispose() noexcept override {
        if (meter_)
            (*meter_).set_step(nullptr);
        gf::Panel::on_dispose();
    }

  private:
    // The sub-surface's content, given once the window is on screen: the
    // window makes a sub-surface's framebuffer only once its host has
    // installed a painter, and the host sends a new framebuffer only on a
    // size change, so content given earlier would never publish.
    void start_content() {
        if (content_started_)
            return;
        content_started_ = true;
        (*host_).set_content(std::make_unique<SpeedContent>(MakeWall{stats_}, slot_), true);
        post_stage_command((*host_).dispatcher(), slot_, wall_count, (*count_).value.read());
    }
    void send(std::uint32_t kind, double value) { post_stage_command((*host_).dispatcher(), slot_, kind, value); }
    void on_count(double value) { send(wall_count, value); }
    void on_animate(bool checked) { send(wall_running, checked ? 1.0 : 0.0); }
    void on_all(bool checked) { send(wall_repaint_all, checked ? 1.0 : 0.0); }

    std::shared_ptr<FrameMeter> meter_{};
    std::shared_ptr<gf::CheckBox> animate_{};
    std::shared_ptr<gf::NumericUpDown> count_{};
    std::shared_ptr<gf::CheckBox> all_{};
    std::shared_ptr<gf::Label> statistics_{};
    std::shared_ptr<gf::SubSurfaceHost> host_{};
    std::shared_ptr<WallStats> stats_ = std::make_shared<WallStats>();
    std::shared_ptr<StageSlot> slot_ = std::make_shared<StageSlot>();
    std::size_t steps_seen_{};
    std::size_t changed_seen_{};
    double statistics_clock_{};
    bool content_started_{};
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
