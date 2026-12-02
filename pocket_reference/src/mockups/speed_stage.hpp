// SPDX-License-Identifier: MIT
#pragma once
// The live-surface half of Pocket Reference's speed mockups (market board,
// card stream, tile sweep). Each mockup's moving part runs as a threaded
// sub-surface (gui_forms::SubSurfaceHost), the path GUI.Forms' animations
// and producers use: its controls are made, stepped, painted and published
// into a LiveSurface on the sub-surface's own thread, and the window composes
// the newest frame's changed region, paced to the display. The window's own
// tree (the frame meter, the toolbar) never repaints for it.
//
// SpeedStage is the root control of such a sub-surface: it steps itself on
// its root's UI timer (SurfaceRoot::schedule_ui_timer, on that thread). The
// toolbar on the window's thread reaches it only by posting a StageCommand
// through the host's dispatcher, which runs on the sub-surface's thread.
#include <gui_forms/control/control/control.hpp>
#include <gui_forms/dispatcher/window_dispatcher/window_dispatcher.hpp>
#include <gui_forms/scheduler/frame_request_token/frame_request_token.hpp>
#include <gui_forms/scheduler/types/scheduler_types.hpp>
#include <gui_forms/surface_root/sub_surface/sub_surface.hpp>

#include <cstdint>
#include <functional>
#include <memory>

namespace pocket_reference::exhibits {

class SpeedStage : public gui_forms::Control {
  public:
    explicit SpeedStage(gui_forms::StableId stable_id);
    ~SpeedStage() override;
    SpeedStage(const SpeedStage &) = delete;
    SpeedStage &operator=(const SpeedStage &) = delete;
    SpeedStage(SpeedStage &&) = delete;
    SpeedStage &operator=(SpeedStage &&) = delete;

    // Starts stepping on this control's surface root (the sub-surface's);
    // called on the sub-surface's thread once the root is attached.
    void start_clock();
    void set_running(bool running);
    // Steps (and so frames published) per second: the clock's interval is
    // one second divided by `rate`, between 1 and 240.
    void set_rate(double rate);
    [[nodiscard]] bool running() const noexcept { return running_; }
    // A command from the toolbar, run on the sub-surface's thread.
    virtual void command(std::uint32_t kind, double value) = 0;

  protected:
    // Advances the model by `seconds` (since the last step, capped) and
    // damages what changed.
    virtual void step(double seconds) = 0;
    void on_detached_from_window() noexcept override;

  private:
    struct Tick final {
        std::weak_ptr<SpeedStage> stage;
        void operator()(gui_forms::FrameTime now) const;
    };
    void tick(gui_forms::FrameTime now);

    gui_forms::FrameRequestToken clock_{};
    gui_forms::FrameInterval interval_{};
    gui_forms::FrameTime last_{};
    bool has_last_{};
    bool running_{true};
};

// Where the window's thread finds the stage: written once on the
// sub-surface's thread when the stage is built, read only by StageCommand,
// which runs there too.
struct StageSlot final {
    std::weak_ptr<SpeedStage> stage{};
};

// A toolbar command posted to the sub-surface (SubSurfaceHost::dispatcher).
struct StageCommand final {
    std::shared_ptr<StageSlot> slot;
    std::uint32_t kind{};
    double value{};
    void operator()() const;
};
// Posts `kind` and `value` to the stage behind `host`, if it is running.
void post_stage_command(const gui_forms::WindowDispatcher &dispatcher, const std::shared_ptr<StageSlot> &slot,
                        std::uint32_t kind, double value);

// The sub-surface content: makes the stage on the sub-surface's thread with
// `make`, records it in `slot` and starts its clock.
class SpeedContent final : public gui_forms::SubSurfaceContent {
  public:
    using Make = std::function<std::shared_ptr<SpeedStage>()>;
    SpeedContent(Make make, std::shared_ptr<StageSlot> slot);
    [[nodiscard]] gui_forms::Control::Ptr build_root() override;
    void root_started(const gui_forms::WindowDispatcher &dispatcher) override;

  private:
    Make make_;
    std::shared_ptr<StageSlot> slot_;
    std::shared_ptr<SpeedStage> stage_{};
};

} // namespace pocket_reference::exhibits
