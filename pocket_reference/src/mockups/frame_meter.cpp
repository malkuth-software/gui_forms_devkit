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
#include <cstddef>
#include <span>
#include <utility>

namespace pocket_reference::exhibits {
namespace {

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

// -- the bar: the control that places the program's own surface ------------------------

MeterBar::MeterBar(gf::StableId stable_id) : gf::Control(std::move(stable_id)) {}

void MeterBar::on_detached_from_window() noexcept {
    gf::Control::on_detached_from_window();
    // A window lets its placement go with the control; the next window the
    // bar joins places the surface again at the first frame drawn there.
    placed_ = false;
}

// The surface takes the bar's size in device pixels here, in the layout
// pass, when the size or the window's scale changed: never per frame. A
// frame at the new size is drawn at once, so a paused meter shows its bar.
void MeterBar::on_layout() {
    gf::Control::on_layout();
    const gf::BorrowedPointer<gf::Window> window = attached_window();
    if (window == nullptr)
        return;
    const gf::SurfaceRoot &root = *window;
    const gf::Rect bounds = client_rectangle();
    const std::uint32_t width = static_cast<std::uint32_t>(std::max(1L, std::lround(bounds.width * root.scale())));
    const std::uint32_t height = static_cast<std::uint32_t>(std::max(1L, std::lround(bounds.height * root.scale())));
    if (surface_ && width == width_ && height == height_)
        return;
    bool made = false;
    gf::LiveSurfaceDescription description{};
    description.width = width;
    description.height = height;
    description.pixel_format = gf::native_live_surface_pixel_format();
    // Every pixel the bar writes is opaque: the window copies the frame and
    // paints nothing under it.
    description.opaque = true;
    if (surface_) {
        // The window keeps showing the old frame, scaled, until one at the
        // new size is published.
        if (!(*surface_).reconfigure(description))
            return;
    } else {
        surface_ = gf::LiveSurface::create(description);
        if (!surface_)
            return;
        made = true;
    }
    width_ = width;
    height_ = height;
    static_cast<void>(draw(sweep_));
    if (made && surface_made_)
        surface_made_();
}

bool MeterBar::draw(double sweep) {
    sweep_ = sweep;
    const gf::BorrowedPointer<gf::Window> window = attached_window();
    if (!surface_ || window == nullptr)
        return false;
    if (!placed_) {
        // From now on the window puts each new frame of the surface over the
        // bar itself; the bar's paint is recorded once more, to show it.
        placed_ = (*window).queue_live_surface_presentation(shared_from_this(), surface_);
        invalidate(gf::Dirty::paint);
    }
    // Refused, not blocked, when every free buffer is ahead of the screen.
    gf::LiveSurfaceWriteLease lease = (*surface_).try_acquire_write();
    if (!lease)
        return false;
    const std::uint32_t width = lease.width();
    const std::uint32_t height = lease.height();
    const std::uint64_t row_bytes = lease.row_bytes();
    const std::span<std::byte> pixels = lease.pixels();
    const double marker_span = std::max(1.0, std::round(static_cast<double>(width) * sweep_marker));
    const std::uint32_t marker_width = static_cast<std::uint32_t>(std::min(marker_span, static_cast<double>(width)));
    const double along = static_cast<double>(width - marker_width) * std::clamp(sweep, 0.0, 1.0);
    const std::uint32_t marker_left = static_cast<std::uint32_t>(std::lround(along));
    // The whole bar is written each frame (a few thousand pixels). A larger
    // picture writes only what changed since the buffer's own frame
    // (LiveSurfaceWriteLease::held_generation) and publishes that rectangle.
    for (std::uint32_t y = 0U; y < height; ++y) {
        std::byte *row = pixels.data() + static_cast<std::size_t>(row_bytes) * y;
        for (std::uint32_t x = 0U; x < width; ++x) {
            const bool on_marker = x >= marker_left && x < marker_left + marker_width;
            const gf::Color colour = on_marker ? speed::marker : speed::track;
            // Premultiplied BGRA; opaque, so the channels are the colour's.
            std::byte *pixel = row + static_cast<std::size_t>(x) * 4U;
            pixel[0] = static_cast<std::byte>(colour.blue);
            pixel[1] = static_cast<std::byte>(colour.green);
            pixel[2] = static_cast<std::byte>(colour.red);
            pixel[3] = std::byte{0xFF};
        }
    }
    static_cast<void>(lease.publish(gf::Rect{0.0, 0.0, static_cast<double>(width), static_cast<double>(height)}));
    return true;
}

void MeterBar::on_paint(gf::Painter &painter, gf::Rect local_damage) {
    static_cast<void>(local_damage);
    const gf::Rect bounds = client_rectangle();
    if (placed_) {
        painter.draw_live_surface(surface_, bounds);
        return;
    }
    // Before the window places the surface: the bar drawn the ordinary way.
    painter.fill_rect(bounds, speed::track);
    const double marker_width = bounds.width * sweep_marker;
    painter.fill_rect(
        gf::Rect{bounds.x + (bounds.width - marker_width) * sweep_, bounds.y, marker_width, bounds.height},
        speed::marker);
}

// -- the meter: the producer, stepped by its surface's pacer -------------------------------

FrameMeter::FrameMeter(gf::StableId stable_id, std::string title)
    : gf::Control(std::move(stable_id)), title_(std::move(title)), rate_text_("-- fps") {}

void FrameMeter::initialize_control_tree() {
    if (bar_)
        return;
    bar_ = gf::make_control<MeterBar>(gf::StableId(std::string(stable_id().value()) + ".bar"));
    (*bar_).set_surface_made(SurfaceMade{std::static_pointer_cast<FrameMeter>(shared_from_this())});
    add_child(bar_);
}

void FrameMeter::set_running(bool running) {
    if (running_ == running)
        return;
    running_ = running;
    has_last_step_ = false;
    has_window_start_ = false;
    if (pacer_) {
        if (running_)
            (*pacer_).arm();
        else
            (*pacer_).idle();
    }
    lay_out_readings();
    invalidate(gf::Dirty::paint);
}

void FrameMeter::on_attached_to_window() {
    gf::Control::on_attached_to_window();
    connect_pacer();
}

void FrameMeter::on_detached_from_window() noexcept {
    gf::Control::on_detached_from_window();
    // The connection ends with the pacer: no step posted to the old window
    // runs.
    pacer_.reset();
    paced_surface_.reset();
    has_last_step_ = false;
    has_window_start_ = false;
}

void FrameMeter::connect_pacer() {
    const gf::BorrowedPointer<gf::Window> window = attached_window();
    if (window == nullptr || !bar_)
        return;
    const std::shared_ptr<gf::LiveSurface> &surface = (*bar_).surface();
    if (!surface || surface == paced_surface_)
        return;
    paced_surface_ = surface;
    pacer_ = std::make_unique<gf::LiveSurfacePacer>(surface);
    (*pacer_).connect_ready((*window).dispatcher(),
                            Ready{std::static_pointer_cast<FrameMeter>(shared_from_this())});
    // arm() posts the first step; paused, the pacer idles until set_running.
    if (running_)
        (*pacer_).arm();
    else
        (*pacer_).idle();
}

void FrameMeter::SurfaceMade::operator()() const {
    const std::shared_ptr<FrameMeter> live = meter.lock();
    if (live)
        (*live).connect_pacer();
}

void FrameMeter::Ready::operator()() const {
    const std::shared_ptr<FrameMeter> live = meter.lock();
    if (live)
        (*live).step_frame();
}

std::uint64_t FrameMeter::shown_presents() const noexcept {
    std::shared_ptr<gf::LiveSurface> surface = host_ ? (*host_).live_surface() : (*bar_).surface();
    return surface ? (*surface).presentation_record().presents : 0U;
}

// One step, posted by the pacer: the window showed the bar's last frame (or
// the meter was armed). The pacer decides whether a frame is due; while one
// still waits for the window, the step does nothing and the next report
// posts it again.
void FrameMeter::step_frame() {
    if (!running_ || !pacer_)
        return;
    const gf::LivePacingResult decision = (*pacer_).plan(gf::FrameClock::now());
    if (decision.outcome != gf::LivePacingOutcome::frame && decision.outcome != gf::LivePacingOutcome::deadline)
        return;
    const gf::FrameTime now = decision.frame_time;
    ++steps_;
    if (!has_window_start_) {
        window_start_ = now;
        presents_seen_ = shown_presents();
        has_window_start_ = true;
    }
    // Motion by display time: the time since the previous step's frame,
    // refreshes the window did not show included, so the marker keeps its
    // speed; capped, so a stall (or a rest in an occluded window) shows as a
    // pause, not a leap.
    const double seconds =
        has_last_step_ ? std::clamp(std::chrono::duration<double>(now - last_step_).count(), 0.0, longest_step)
                       : 0.0;
    last_step_ = now;
    has_last_step_ = true;
    sweep_ = std::fmod(sweep_ + seconds / sweep_period, 1.0);
    if (step_ != nullptr)
        (*step_).step(seconds);
    // The producer's own drawing: the bar's next frame. Nothing is painted;
    // the window copies the frame at its next refresh and reports it shown,
    // which posts the next step.
    static_cast<void>((*bar_).draw(sweep_));

    // The rate is the frames the window showed over each whole second.
    const double elapsed = std::chrono::duration<double>(now - window_start_).count();
    if (elapsed < 1.0)
        return;
    const std::uint64_t presents = shown_presents();
    const double shown = static_cast<double>(presents - presents_seen_) / elapsed;
    presents_seen_ = presents;
    window_start_ = now;
    shown_rate_ = static_cast<std::uint32_t>(std::lround(shown));
    std::array<char, 64> text{};
    std::snprintf(text.data(), text.size(), "%.0f fps", shown);
    rate_text_ = text.data();
    read_frame_cost();
    lay_out_readings();
    // The readings changed: the strip is painted again, once a second.
    invalidate(gf::Dirty::paint);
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

// The bar along the strip's foot, a track the width of the strip.
void FrameMeter::arrange(gf::Rect final_bounds) {
    arrange_self(final_bounds);
    if (bar_)
        set_child_layout(bar_,
                         gf::Rect{10.0, final_bounds.height - 14.0, std::max(0.0, final_bounds.width - 20.0), 8.0});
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
    const gf::Rect bounds = client_rectangle();
    painter.fill_rect(bounds, speed::panel);

    // The readings where lay_out_readings placed them: nothing is measured
    // here. The bar is a child (MeterBar), drawn by the producer.
    if (!readings_.title.empty())
        painter.draw_text_utf8(gf::Point{bounds.x + text_margin, bounds.y + 38.0}, readings_.title, title_font(),
                               speed::ink_strong);
    const std::string_view rate = running_ ? std::string_view(rate_text_) : std::string_view("paused");
    painter.draw_text_utf8(gf::Point{readings_.rate_x, bounds.y + 38.0}, rate, title_font(), speed::ink_strong);
    if (readings_.cost != CostForm::none) {
        const std::string &cost = readings_.cost == CostForm::whole ? cost_text_ : cost_short_;
        painter.draw_text_utf8(gf::Point{readings_.cost_x, bounds.y + 34.0}, cost, cost_font(), speed::ink_soft);
    }
}

} // namespace pocket_reference::exhibits
