// SPDX-License-Identifier: MIT
#include "speed_stage.hpp"

#include <gui_forms/surface_root/surface_root.hpp>

#if defined(__APPLE__)
#include <pthread/qos.h>
#endif

#include <algorithm>
#include <chrono>
#include <utility>

namespace pocket_reference::exhibits {
namespace {

namespace gf = gui_forms;

// The sub-surface's clock asks for a step every 8 ms (a 120 Hz display); the
// sub-surface renders only when its tree is dirty and paces its frames to
// what the window shows.
constexpr gf::FrameInterval stage_interval = std::chrono::milliseconds(8);
// A step never advances by more than this, so a stall shows as a pause.
constexpr double longest_step = 0.1;

} // namespace

SpeedStage::SpeedStage(gf::StableId stable_id) : gf::Control(std::move(stable_id)), interval_(stage_interval) {}

void SpeedStage::set_rate(double rate) {
    rate = std::clamp(rate, 1.0, 240.0);
    const auto interval = std::chrono::duration_cast<gf::FrameInterval>(std::chrono::duration<double>(1.0 / rate));
    if (interval == interval_)
        return;
    interval_ = interval;
    if (clock_.connected()) {
        clock_.disconnect();
        start_clock();
    }
}

SpeedStage::~SpeedStage() { clock_.disconnect(); }

void SpeedStage::start_clock() {
    if (clock_.connected() || !running_)
        return;
    const gf::BorrowedPointer<gf::SurfaceRoot> root = attached_surface_root();
    if (root == nullptr)
        return;
    has_last_ = false;
    clock_ = (*root).schedule_ui_timer(*this, interval_, gf::FrameClock::now(),
                                       Tick{std::static_pointer_cast<SpeedStage>(shared_from_this())});
}

void SpeedStage::set_running(bool running) {
    if (running_ == running)
        return;
    running_ = running;
    if (running_)
        start_clock();
    else
        clock_.disconnect();
}

void SpeedStage::on_detached_from_window() noexcept {
    gf::Control::on_detached_from_window();
    clock_.disconnect();
}

void SpeedStage::Tick::operator()(gf::FrameTime now) const {
    const std::shared_ptr<SpeedStage> live = stage.lock();
    if (live)
        (*live).tick(now);
}

void SpeedStage::tick(gf::FrameTime now) {
    double seconds = 0.0;
    if (has_last_)
        seconds = std::clamp(std::chrono::duration<double>(now - last_).count(), 0.0, longest_step);
    last_ = now;
    has_last_ = true;
    step(seconds);
}

void StageCommand::operator()() const {
    if (!slot)
        return;
    const std::shared_ptr<SpeedStage> stage = (*slot).stage.lock();
    if (stage)
        (*stage).command(kind, value);
}

void post_stage_command(const gf::WindowDispatcher &dispatcher, const std::shared_ptr<StageSlot> &slot,
                        std::uint32_t kind, double value) {
    if (!dispatcher.window_alive())
        return;
    static_cast<void>(dispatcher.begin_invoke(StageCommand{slot, kind, value}));
}

SpeedContent::SpeedContent(Make make, std::shared_ptr<StageSlot> slot)
    : make_(std::move(make)), slot_(std::move(slot)) {}

gf::Control::Ptr SpeedContent::build_root() {
    stage_ = make_ ? make_() : nullptr;
    if (stage_ && slot_)
        (*slot_).stage = stage_;
    return stage_;
}

void SpeedContent::root_started(const gf::WindowDispatcher &dispatcher) {
    static_cast<void>(dispatcher);
#if defined(__APPLE__)
    // The sub-surface's thread renders what the window shows every frame,
    // but starts at the default QoS, which on Apple silicon runs it on the
    // efficiency cores (an A18 Pro took about 25 ms a frame there for the
    // market board). User-interactive QoS puts it with the UI thread.
    static_cast<void>(pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0));
#endif
    if (stage_)
        (*stage_).start_clock();
}

} // namespace pocket_reference::exhibits
