// SPDX-License-Identifier: MIT
#include "frame_meter.hpp"

#include "../exhibits/exhibit_parts.hpp"
#include "speed_palette.hpp"

#include <algorithm>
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
        frames_in_window_ = 0U;
        window_start_ = now;
    }
    invalidate(gf::Dirty::paint);
    return gf::AnimationTickResult::damaged;
}

void FrameMeter::on_paint(gf::Painter &painter, gf::Rect local_damage) {
    static_cast<void>(local_damage);
    timer_.note_painted();
    ++frames_in_window_;
    const gf::Rect bounds = client_rectangle();
    painter.fill_rect(bounds, speed::panel);

    const gf::FontSpec title_font = drawn_font(gf::FontRole::control, 30.0, 700);
    painter.draw_text_utf8(gf::Point{bounds.x + 18.0, bounds.y + 38.0}, title_, title_font, speed::ink_strong);
    const double title_width = painter.measure_text_utf8(title_, title_font).width;
    const std::string_view rate = running_ ? std::string_view(rate_text_) : std::string_view("paused");
    painter.draw_text_utf8(gf::Point{bounds.x + 18.0 + title_width + 28.0, bounds.y + 38.0}, rate, title_font,
                           speed::ink_strong);

    // The bar: a track the width of the strip, the marker moving along it.
    const gf::Rect track{bounds.x + 10.0, bounds.y + bounds.height - 14.0, std::max(0.0, bounds.width - 20.0), 8.0};
    painter.fill_rect(track, speed::track);
    const double marker_width = track.width * sweep_marker;
    const double marker_left = track.x + (track.width - marker_width) * sweep_;
    painter.fill_rect(gf::Rect{marker_left, track.y, marker_width, track.height}, speed::marker);
}

} // namespace pocket_reference::exhibits
