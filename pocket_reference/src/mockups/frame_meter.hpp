// SPDX-License-Identifier: MIT
#pragma once
// The strip across the top of Pocket Reference's speed mockups (market
// board, card stream, tile sweep): the mockup's name, the frames painted in
// the last second, and a bar whose marker moves every frame, so a stall
// shows as a jump. It owns the mockup's frame clock: a paint-gated
// gui_forms::AnimationTimer at the display rate, which calls the mockup's
// FrameStep before each frame and so ticks only as fast as frames are
// painted. Nothing is laid out per frame; each step only changes values and
// damages what they paint.
#include <gui_forms/animation/animation_timer/animation_timer.hpp>
#include <gui_forms/control/control/control.hpp>
#include <gui_forms/surface_root/sub_surface/sub_surface_host.hpp>
#include <gui_forms/types/painter/painter.hpp>

#include <cstdint>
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

class FrameMeter final : public gui_forms::Control {
  public:
    FrameMeter(gui_forms::StableId stable_id, std::string title);

    // The mockup stepped each frame; it outlives the meter (both belong to
    // the mockup's root).
    void set_step(FrameStep *step) noexcept { step_ = step; }
    // A threaded sub-surface whose frames the meter counts instead of its
    // own paints: the frames the window put on the screen from its
    // LiveSurface each second.
    void set_host(std::shared_ptr<gui_forms::SubSurfaceHost> host) noexcept { host_ = std::move(host); }
    // Runs or pauses the frame clock.
    void set_running(bool running);
    [[nodiscard]] bool running() const noexcept { return running_; }
    // Frames painted in the last whole second.
    [[nodiscard]] std::uint32_t frames_per_second() const noexcept { return shown_rate_; }

    void on_attached_to_window() override;
    void on_detached_from_window() noexcept override;
    [[nodiscard]] bool paint_depends_on_size() const noexcept override { return true; }
    void on_paint(gui_forms::Painter &painter, gui_forms::Rect local_damage) override;

  private:
    struct Tick final {
        std::weak_ptr<FrameMeter> meter;
        gui_forms::AnimationTickResult operator()(gui_forms::FrameTime now) const;
    };
    gui_forms::AnimationTickResult tick(gui_forms::FrameTime now);
    void start_clock();
    void read_frame_cost();

    std::string title_;
    std::string rate_text_;
    std::string cost_text_;
    std::uint64_t frames_seen_{};
    std::uint64_t present_seen_{};
    bool has_cost_baseline_{};
    FrameStep *step_{};
    std::shared_ptr<gui_forms::SubSurfaceHost> host_{};
    std::uint64_t presents_seen_{};
    std::uint64_t published_seen_{};
    std::string published_text_;
    gui_forms::AnimationTimer timer_{};
    gui_forms::FrameTime last_tick_{};
    gui_forms::FrameTime window_start_{};
    double sweep_{};
    std::uint32_t frames_in_window_{};
    std::uint32_t shown_rate_{};
    bool has_last_tick_{};
    bool running_{true};
};

} // namespace pocket_reference::exhibits
