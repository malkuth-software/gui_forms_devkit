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
#include <cstdlib>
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
            const std::uint64_t published = (*host_).statistics().frames_published;
            const double made = static_cast<double>(published - published_seen_) / elapsed;
            published_seen_ = published;
            presents_seen_ = presents;
            shown_rate_ = static_cast<std::uint32_t>(std::lround(shown));
            std::array<char, 64> text{};
            std::snprintf(text.data(), text.size(), "%.0f fps", shown);
            rate_text_ = text.data();
            std::snprintf(text.data(), text.size(), "%.0f published a second", made);
            published_text_ = text.data();
        }
        frames_in_window_ = 0U;
        window_start_ = now;
        read_frame_cost();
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
    const double milliseconds = static_cast<double>(nanoseconds) / static_cast<double>(frames) / 1.0e6;
    std::array<char, 96> text{};
    if (milliseconds > 0.0)
        std::snprintf(text.data(), text.size(), "window frame %.2f ms  \u00b7  room for %.0f fps", milliseconds,
                      1000.0 / milliseconds);
    else
        std::snprintf(text.data(), text.size(), "frame under 0.01 ms");
    cost_text_ = text.data();
}

void FrameMeter::on_paint(gf::Painter &painter, gf::Rect local_damage) {
    static_cast<void>(local_damage);
    timer_.note_painted();
    ++frames_in_window_;
    const gf::Rect bounds = client_rectangle();
    painter.fill_rect(bounds, speed::panel);

    const gf::FontSpec title_font = drawn_font(gf::FontRole::control, 30.0, 700);
    painter.draw_text_utf8(gf::Point{bounds.x + 18.0, bounds.y + 38.0}, title_, title_font, speed::ink_strong);
    // Which way the sub-surface paces its frames (GUI.Forms' experiment
    // switch, read here as GUI.Forms reads it), so two copies side by side
    // can be told apart, and how many frames it published each second.
    if (host_) {
        // std-rules: allow(getenv) the same switch GUI.Forms reads, once
        static const bool inventory = std::getenv("GUI_FORMS_LIVE_SLOTS") != nullptr;
        const gf::FontSpec mode_font = drawn_font(gf::FontRole::control, 14.0, 700);
        const std::string_view mode = inventory ? std::string_view("INVENTORY PACING") : std::string_view("DISPLAY PACING");
        const double mode_width = painter.measure_text_utf8(mode, mode_font).width;
        const gf::Rect badge{bounds.x + bounds.width * 0.42, bounds.y + 14.0, mode_width + 20.0, 26.0};
        painter.fill_rounded_rect(badge, 13.0, inventory ? gf::Color::rgba(196, 120, 20) : gf::Color::rgba(46, 116, 196));
        painter.draw_text_utf8(gf::Point{badge.x + 10.0, badge.y + 18.0}, mode, mode_font, speed::ink_strong);
        if (!published_text_.empty())
            painter.draw_text_utf8(gf::Point{badge.x + badge.width + 16.0, badge.y + 18.0}, published_text_,
                                   drawn_font(gf::FontRole::control, 14.0, 600), speed::ink_soft);
    }
    const double title_width = painter.measure_text_utf8(title_, title_font).width;
    const std::string_view rate = running_ ? std::string_view(rate_text_) : std::string_view("paused");
    painter.draw_text_utf8(gf::Point{bounds.x + 18.0 + title_width + 28.0, bounds.y + 38.0}, rate, title_font,
                           speed::ink_strong);

    // The frame cost, at the right.
    if (!cost_text_.empty()) {
        const gf::FontSpec cost_font = drawn_font(gf::FontRole::control, 14.0, 600);
        const double cost_width = painter.measure_text_utf8(cost_text_, cost_font).width;
        painter.draw_text_utf8(gf::Point{bounds.x + bounds.width - 18.0 - cost_width, bounds.y + 34.0}, cost_text_,
                               cost_font, speed::ink_soft);
    }

    // The bar: a track the width of the strip, the marker moving along it.
    const gf::Rect track{bounds.x + 10.0, bounds.y + bounds.height - 14.0, std::max(0.0, bounds.width - 20.0), 8.0};
    painter.fill_rect(track, speed::track);
    const double marker_width = track.width * sweep_marker;
    const double marker_left = track.x + (track.width - marker_width) * sweep_;
    painter.fill_rect(gf::Rect{marker_left, track.y, marker_width, track.height}, speed::marker);
}

} // namespace pocket_reference::exhibits
