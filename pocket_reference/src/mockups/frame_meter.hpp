// SPDX-License-Identifier: MIT
#pragma once
// The strip across the top of Pocket Reference's speed mockups (market
// board, card stream, tile sweep): the mockup's name, the frames shown in
// the last second, and a bar whose marker moves every frame, so a stall
// shows as a jump.
//
// It is also the worked example of a program weaving its own drawing into a
// GUI.Forms window from its UI thread (docs: Animation and live content, "A
// producer on the window's UI thread"):
//
// - the producer is the meter's tick, which writes the bar's pixels itself;
// - the surface is a gui_forms::LiveSurface the bar owns, sized to the bar
//   in device pixels at layout, never per frame;
// - the control that places it is MeterBar: it registers the surface with
//   its window (Window::queue_live_surface_presentation) and draws it in
//   on_paint, so the window shows each new frame without painting anything;
// - there is no clock: the surface's gui_forms::LiveSurfacePacer posts the
//   meter's step to the window's thread (LiveSurfacePacer::connect_ready)
//   once the window has shown the bar's last frame, so the meter draws one
//   frame per frame shown, and steps its motion by the display time the
//   pacer names (plan's frame_time);
// - it rests: paused (set_running(false)) it idles the pacer; hidden, or in
//   an occluded or minimised window, no frame is shown, so no step is
//   posted and it holds no wake. arm() (running again) starts it.
//
// The readings stay retained: they are laid out when they change, once a
// second, and the strip is painted then; between readings only the bar's
// surface changes. The mockup's FrameStep runs on the same tick.
#include <gui_forms/control/control/control.hpp>
#include <gui_forms/live_surface/pacer/live_surface_pacer.hpp>
#include <gui_forms/live_surface/surface/live_surface.hpp>
#include <gui_forms/surface_root/sub_surface/sub_surface_host.hpp>
#include <gui_forms/types/painter/painter.hpp>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>

namespace pocket_reference::exhibits {

// What a speed mockup does once a frame: advance its model by `seconds`
// (the time since the previous step, capped) and damage what changed.
class FrameStep {
  public:
    FrameStep() = default;
    FrameStep(const FrameStep &) = delete;
    FrameStep &operator=(const FrameStep &) = delete;
    FrameStep(FrameStep &&) = delete;
    FrameStep &operator=(FrameStep &&) = delete;
    virtual void step(double seconds) = 0;

  protected:
    ~FrameStep() = default;
};

inline constexpr double frame_meter_height = 64.0;

// The meter's bar: a track and a marker the program draws itself into a
// LiveSurface, which the window places over this control. Its paint is
// recorded once (the surface, or the bar drawn the ordinary way until the
// surface has a frame); each new frame reaches the screen without a paint.
class MeterBar final : public gui_forms::Control {
  public:
    explicit MeterBar(gui_forms::StableId stable_id);

    // Draws the track with the marker at `sweep` (0 to 1 along it) into a
    // free buffer and publishes it. False when the bar has no surface yet
    // (not laid out in a window) or no buffer is free (the window still
    // holds the frames ahead of the screen; the pacer never asks then).
    bool draw(double sweep);
    // The surface the meter's pacer follows; empty until the bar is laid
    // out in a window.
    [[nodiscard]] const std::shared_ptr<gui_forms::LiveSurface> &surface() const noexcept { return surface_; }
    // Called when the bar makes its surface (its first layout in a window),
    // so the meter connects its pacer to it.
    void set_surface_made(std::function<void()> made) { surface_made_ = std::move(made); }

    void on_detached_from_window() noexcept override;
    [[nodiscard]] bool paint_depends_on_size() const noexcept override { return true; }
    void on_layout() override;
    void on_paint(gui_forms::Painter &painter, gui_forms::Rect local_damage) override;

  private:
    std::shared_ptr<gui_forms::LiveSurface> surface_{};
    std::function<void()> surface_made_{};
    std::uint32_t width_{};
    std::uint32_t height_{};
    // The window places the surface over the bar.
    bool placed_{};
    double sweep_{};
};

class FrameMeter final : public gui_forms::Control {
  public:
    // The bar is a child, added once the meter is owned (make_control).
    static constexpr bool initialize_tree_after_construction = true;

    FrameMeter(gui_forms::StableId stable_id, std::string title);
    void initialize_control_tree();

    // The mockup stepped each frame; it outlives the meter (both belong to
    // the mockup's root).
    void set_step(FrameStep *step) noexcept { step_ = step; }
    // A threaded sub-surface whose frames the meter counts instead of its
    // own paints: the frames the window put on the screen from its
    // LiveSurface each second.
    void set_host(std::shared_ptr<gui_forms::SubSurfaceHost> host) noexcept { host_ = std::move(host); }
    // Runs or pauses the meter; paused, its pacer idles.
    void set_running(bool running);
    [[nodiscard]] bool running() const noexcept { return running_; }
    // Steps run since the meter was made (each drew one frame of the bar).
    [[nodiscard]] std::uint64_t steps() const noexcept { return steps_; }
    // Frames shown in the last whole second (the sub-surface's, else the
    // bar's).
    [[nodiscard]] std::uint32_t frames_per_second() const noexcept { return shown_rate_; }
    // Shows a window frame cost of `milliseconds` (what each reading does,
    // from the window's metrics) and lays the readings out again.
    void show_frame_cost(double milliseconds);
    // Where the readings are, in the meter's client coordinates: the title's
    // right edge (the left margin when it is left out), the rate's span, and
    // the cost's span (empty when it is left out).
    struct ReadingSpans final {
        double title_right{};
        double rate_left{};
        double rate_right{};
        double cost_left{};
        double cost_right{};
        bool title_elided{};
        bool cost_shown{};
        bool cost_brief{};
    };
    [[nodiscard]] ReadingSpans reading_spans() const noexcept;

    void on_attached_to_window() override;
    void on_detached_from_window() noexcept override;
    [[nodiscard]] bool paint_depends_on_size() const noexcept override { return true; }
    void arrange(gui_forms::Rect final_bounds) override;
    void on_layout() override;
    void on_paint(gui_forms::Painter &painter, gui_forms::Rect local_damage) override;

  private:
    // The pacer's post: the window showed the bar's last frame, or the
    // meter was armed.
    struct Ready final {
        std::weak_ptr<FrameMeter> meter;
        void operator()() const;
    };
    // The bar's call when it made its surface.
    struct SurfaceMade final {
        std::weak_ptr<FrameMeter> meter;
        void operator()() const;
    };
    void step_frame();
    // Follows the bar's surface with a pacer connected to the window's
    // thread (made once the bar has its surface), and arms it if running.
    void connect_pacer();
    // The frames the window has shown of the sub-surface (set_host), else
    // of the bar.
    [[nodiscard]] std::uint64_t shown_presents() const noexcept;
    void read_frame_cost();
    // Places the title, the rate and the cost so that none overlaps another,
    // for the strip's width and the texts it shows: run when either changes
    // (a layout pass, a reading, a pause), never per frame. The rate always
    // shows; the cost falls back to its short form and then is left out; the
    // title is elided last.
    void lay_out_readings();

    // Where on_paint draws the readings (lay_out_readings).
    enum class CostForm : std::uint8_t { none, whole, brief };
    struct Readings final {
        std::string title;
        double title_width{};
        double rate_x{};
        double rate_width{};
        CostForm cost{CostForm::none};
        double cost_x{};
        double cost_width{};
    };
    Readings readings_{};

    std::string title_;
    std::string rate_text_;
    std::string cost_text_;
    // The cost's short form ("4.20 ms") for a narrow strip.
    std::string cost_short_;
    std::uint64_t frames_seen_{};
    std::uint64_t present_seen_{};
    bool has_cost_baseline_{};
    FrameStep *step_{};
    std::shared_ptr<gui_forms::SubSurfaceHost> host_{};
    std::shared_ptr<MeterBar> bar_{};
    // The bar surface's pacer, connected to the window's dispatcher; made
    // when the bar has its surface, dropped when the meter leaves its window.
    std::unique_ptr<gui_forms::LiveSurfacePacer> pacer_{};
    std::shared_ptr<gui_forms::LiveSurface> paced_surface_{};
    std::uint64_t presents_seen_{};
    std::uint64_t steps_{};
    gui_forms::FrameTime window_start_{};
    gui_forms::FrameTime last_step_{};
    double sweep_{};
    std::uint32_t shown_rate_{};
    bool has_window_start_{};
    bool has_last_step_{};
    bool running_{true};
};

} // namespace pocket_reference::exhibits
