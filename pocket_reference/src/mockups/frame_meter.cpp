// SPDX-License-Identifier: MIT
#include "frame_meter.hpp"

#include "../exhibits/exhibit_parts.hpp"
#include "speed_palette.hpp"

#include <gui_forms/metrics/types/metrics_types.hpp>
#include <gui_forms/live_surface.hpp>
#include <gui_forms/window/window.hpp>

#include <algorithm>
#include <array>
#include <cstdio>
#include <chrono>
#include <cmath>
#include <utility>

namespace pocket_reference::exhibits {
namespace {

// The frame clock asks for a tick every 8 ms (a 120 Hz display); the timer
// is paint-gated, so it never runs ahead of the frames actually painted.
constexpr gf::FrameInterval frame_interval = std::chrono::milliseconds(8);
// A step never advances the model by more than this, so a stall shows as a
// pause rather than a leap.
constexpr double longest_step = 0.1;
// The marker crosses the bar in this many seconds.
constexpr double sweep_period = 2.0;
constexpr double sweep_marker = 0.095;
// The strip's text: its margin at each side, the gap after the title, and
// the least gap between the rate and the cost.
constexpr double text_margin = 18.0;
constexpr double title_gap = 28.0;
constexpr double cost_gap = 24.0;
constexpr std::string_view ellipsis = "\u2026";

gf::FontSpec title_font() { return drawn_font(gf::FontRole::control, 30.0, 700); }
gf::FontSpec cost_font() { return drawn_font(gf::FontRole::control, 14.0, 600); }

// `text` without its last code point (UTF-8).
std::string_view drop_last_code_point(std::string_view text) {
    std::size_t end = text.size();
    while (end > 0U) {
        --end;
        if ((static_cast<unsigned char>(text[end]) & 0xC0U) != 0x80U)
            break;
    }
    return text.substr(0U, end);
}

} // namespace

FrameMeter::FrameMeter(gf::StableId stable_id, std::string title)
    : gf::Control(std::move(stable_id)), title_(std::move(title)), rate_text_("-- fps") {}

void FrameMeter::set_running(bool running) {
    if (running_ == running)
        return;
    running_ = running;
    has_last_tick_ = false;
    if (running_)
        start_clock();
    else
        timer_.stop();
    lay_out_readings();
    invalidate(gf::Dirty::paint);
}

void FrameMeter::on_attached_to_window() {
    gf::Control::on_attached_to_window();
    if (running_)
        start_clock();
}

void FrameMeter::on_detached_from_window() noexcept {
    gf::Control::on_detached_from_window();
    timer_.stop();
    has_last_tick_ = false;
}

void FrameMeter::start_clock() {
    if (attached_window() == nullptr)
        return;
    timer_.start(*this, frame_interval, Tick{std::static_pointer_cast<FrameMeter>(shared_from_this())});
}

gf::AnimationTickResult FrameMeter::Tick::operator()(gf::FrameTime now) const {
    const std::shared_ptr<FrameMeter> live = meter.lock();
    if (!live)
        return gf::AnimationTickResult::unchanged;
    return (*live).tick(now);
}

gf::AnimationTickResult FrameMeter::tick(gf::FrameTime now) {
    double seconds = 0.0;
    if (has_last_tick_)
        seconds = std::chrono::duration<double>(now - last_tick_).count();
    else
        window_start_ = now;
    last_tick_ = now;
    has_last_tick_ = true;
    seconds = std::clamp(seconds, 0.0, longest_step);

    sweep_ = std::fmod(sweep_ + seconds / sweep_period, 1.0);
    if (step_ != nullptr)
        (*step_).step(seconds);

    // The rate is the paints counted over each whole second.
    const double elapsed = std::chrono::duration<double>(now - window_start_).count();
    if (elapsed >= 1.0) {
        shown_rate_ = static_cast<std::uint32_t>(std::lround(static_cast<double>(frames_in_window_) / elapsed));
        rate_text_ = std::to_string(shown_rate_) + " fps";
        // With a sub-surface, the frames of it the window showed.
        if (host_) {
            const std::shared_ptr<gf::LiveSurface> surface = (*host_).live_surface();
            const std::uint64_t presents = surface ? (*surface).presentation_record().presents : 0U;
            const double shown = static_cast<double>(presents - presents_seen_) / elapsed;
            presents_seen_ = presents;
            shown_rate_ = static_cast<std::uint32_t>(std::lround(shown));
            std::array<char, 64> text{};
            std::snprintf(text.data(), text.size(), "%.0f fps", shown);
            rate_text_ = text.data();
        }
        frames_in_window_ = 0U;
        window_start_ = now;
        read_frame_cost();
        lay_out_readings();
        // The readings changed: the whole strip.
        invalidate(gf::Dirty::paint);
    } else {
        // Only the bar moves between readings.
        const gf::Rect client = client_rectangle();
        invalidate(gf::Rect{client.x, client.y + client.height - 16.0, client.width, 12.0});
    }
    return gf::AnimationTickResult::damaged;
}

// The window's own count of what each frame cost it: the presents of the
// last second (painting, composing and copying to the screen, from
// MetricsSnapshot), averaged, and the frame rate that cost would allow.
void FrameMeter::read_frame_cost() {
    const gf::BorrowedPointer<gf::Window> window = attached_window();
    if (window == nullptr)
        return;
    const gf::SurfaceRoot &root = *window;
    const gf::MetricsSnapshot snapshot = root.metrics_snapshot();
    const std::uint64_t frames = snapshot.frames_presented - frames_seen_;
    const std::uint64_t nanoseconds = snapshot.present_duration_nanoseconds - present_seen_;
    frames_seen_ = snapshot.frames_presented;
    present_seen_ = snapshot.present_duration_nanoseconds;
    if (!has_cost_baseline_) {
        has_cost_baseline_ = true;
        return;
    }
    if (frames == 0U)
        return;
    show_frame_cost(static_cast<double>(nanoseconds) / static_cast<double>(frames) / 1.0e6);
}

void FrameMeter::show_frame_cost(double milliseconds) {
    std::array<char, 96> text{};
    if (milliseconds > 0.0)
        std::snprintf(text.data(), text.size(), "window frame %.2f ms  \u00b7  room for %.0f fps", milliseconds,
                      1000.0 / milliseconds);
    else
        std::snprintf(text.data(), text.size(), "frame under 0.01 ms");
    cost_text_ = text.data();
    std::array<char, 32> brief{};
    if (milliseconds > 0.0)
        std::snprintf(brief.data(), brief.size(), "%.2f ms", milliseconds);
    else
        std::snprintf(brief.data(), brief.size(), "<0.01 ms");
    cost_short_ = brief.data();
    lay_out_readings();
}

FrameMeter::ReadingSpans FrameMeter::reading_spans() const noexcept {
    ReadingSpans spans{};
    const gf::Rect bounds = client_rectangle();
    spans.title_right = bounds.x + text_margin + readings_.title_width;
    spans.title_elided = readings_.title != title_;
    spans.rate_left = readings_.rate_x;
    spans.rate_right = readings_.rate_x + readings_.rate_width;
    spans.cost_shown = readings_.cost != CostForm::none;
    spans.cost_brief = readings_.cost == CostForm::brief;
    spans.cost_left = readings_.cost_x;
    spans.cost_right = readings_.cost_x + (spans.cost_shown ? readings_.cost_width : 0.0);
    return spans;
}

void FrameMeter::on_layout() {
    gf::Control::on_layout();
    lay_out_readings();
}

void FrameMeter::lay_out_readings() {
    const gf::Rect bounds = client_rectangle();
    const std::string_view rate = running_ ? std::string_view(rate_text_) : std::string_view("paused");
    const double rate_width = measure_text_extent_utf8(rate, title_font()).logical_size.width;
    const double right = bounds.x + bounds.width - text_margin;
    // The title: whole when it fits before the rate, else elided, else left
    // out (the rate then starts at the margin).
    std::string_view title = title_;
    std::string shown(title);
    double title_width = measure_text_extent_utf8(shown, title_font()).logical_size.width;
    while (!shown.empty() && bounds.x + text_margin + title_width + title_gap + rate_width > right) {
        title = drop_last_code_point(title);
        shown = title.empty() ? std::string() : std::string(title) + std::string(ellipsis);
        title_width = shown.empty() ? 0.0 : measure_text_extent_utf8(shown, title_font()).logical_size.width;
    }
    readings_.title = std::move(shown);
    readings_.title_width = readings_.title.empty() ? 0.0 : title_width;
    readings_.rate_width = rate_width;
    readings_.rate_x = bounds.x + text_margin + (readings_.title.empty() ? 0.0 : title_width + title_gap);
    // The cost: whole, short, or left out, whichever fits after the rate.
    const double free_left = readings_.rate_x + rate_width + cost_gap;
    readings_.cost = CostForm::none;
    readings_.cost_x = right;
    readings_.cost_width = 0.0;
    const std::array<std::pair<CostForm, const std::string *>, 2> forms{
        {{CostForm::whole, &cost_text_}, {CostForm::brief, &cost_short_}}};
    for (const std::pair<CostForm, const std::string *> &form : forms) {
        if ((*form.second).empty())
            continue;
        const double width = measure_text_extent_utf8(*form.second, cost_font()).logical_size.width;
        if (right - width >= free_left) {
            readings_.cost = form.first;
            readings_.cost_x = right - width;
            readings_.cost_width = width;
            break;
        }
    }
}

void FrameMeter::on_paint(gf::Painter &painter, gf::Rect local_damage) {
    static_cast<void>(local_damage);
    timer_.note_painted();
    ++frames_in_window_;
    const gf::Rect bounds = client_rectangle();
    painter.fill_rect(bounds, speed::panel);

    // The readings where lay_out_readings placed them: nothing is measured
    // here.
    if (!readings_.title.empty())
        painter.draw_text_utf8(gf::Point{bounds.x + text_margin, bounds.y + 38.0}, readings_.title, title_font(),
                               speed::ink_strong);
    const std::string_view rate = running_ ? std::string_view(rate_text_) : std::string_view("paused");
    painter.draw_text_utf8(gf::Point{readings_.rate_x, bounds.y + 38.0}, rate, title_font(), speed::ink_strong);
    if (readings_.cost != CostForm::none) {
        const std::string &cost = readings_.cost == CostForm::whole ? cost_text_ : cost_short_;
        painter.draw_text_utf8(gf::Point{readings_.cost_x, bounds.y + 34.0}, cost, cost_font(), speed::ink_soft);
    }

    // The bar: a track the width of the strip, the marker moving along it.
    const gf::Rect track{bounds.x + 10.0, bounds.y + bounds.height - 14.0, std::max(0.0, bounds.width - 20.0), 8.0};
    painter.fill_rect(track, speed::track);
    const double marker_width = track.width * sweep_marker;
    const double marker_left = track.x + (track.width - marker_width) * sweep_;
    painter.fill_rect(gf::Rect{marker_left, track.y, marker_width, track.height}, speed::marker);
}

} // namespace pocket_reference::exhibits
