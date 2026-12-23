#include "chain_run.hpp"

#include <stxlib/clocks.hpp>
#include <stxlib/error.hpp>
#include <stxlib/result.hpp>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <utility>

namespace gui_forms::gui_host {
namespace {

static_assert(std::atomic<ChainRun*>::is_always_lock_free);
static_assert(std::atomic<std::uint32_t>::is_always_lock_free);

// How long the run may go without a heartbeat: far past any block, so only
// an effect that hangs meets it.
constexpr std::int64_t heartbeat_milliseconds = 2000;
// How long the run sleeps before it beats again without a block.
constexpr std::int64_t idle_milliseconds = 20;
// How long the run may finish no block and still count as answering: longer
// than any block, and than the UI's own pauses between two looks.
constexpr std::int64_t quiet_milliseconds = 250;
constexpr std::int64_t nanoseconds_in_second = 1000000000;
// How long the UI waits for the run to leave, and then, condemned, to be let
// go. Leaving includes every effect's end.
constexpr std::int64_t leave_milliseconds = 1000;
constexpr std::int64_t condemned_milliseconds = 200;
// The silence before the first sound, in parts of a second, and the last part
// of it that the lag is measured over.
constexpr std::uint32_t settling_part = 3U;
constexpr std::uint32_t measured_part = 6U;

// Waits until STXlib has let the run go; false when `milliseconds` passed.
[[nodiscard]] bool wait_until_let_go(const stxlib::ManagedThread& thread, std::int64_t milliseconds) noexcept {
    const stxlib::IntervalTime started = stxlib::IntervalTime::now();
    const stxlib::Duration limit = stxlib::Duration::milliseconds(milliseconds);
    while (!thread.let_go()) {
        if (limit < stxlib::IntervalTime::now().since(started)) {
            return false;
        }
        stxlib::sleep_for(stxlib::Duration::milliseconds(1));
    }
    return true;
}

} // namespace

ChainRun::ChainRun(std::unique_ptr<AudioPlan> plan, const Shape& shape)
    : plan_(std::move(plan)), ring_(ring_blocks),
      block_samples_(static_cast<std::size_t>(shape.block_frames) * bus_channels),
      period_(stxlib::Duration::nanoseconds(static_cast<std::int64_t>(shape.block_frames) * nanoseconds_in_second /
                                            static_cast<std::int64_t>(shape.rate))),
      settling_blocks_(shape.rate / settling_part / shape.block_frames + 1U),
      measured_blocks_(shape.rate / measured_part / shape.block_frames + 1U) {
    for (Block& block : ring_) {
        block.input.resize(block_samples_, 0.0F);
        block.output.resize(block_samples_, 0.0F);
    }
}

Outcome ChainRun::start() {
    stxlib::ManagedThreadBudget budget{};
    budget.heartbeat = stxlib::Duration::milliseconds(heartbeat_milliseconds);
    budget.audio_period = period_;
    const stxlib::OperationStatus started = thread_.start(&ChainRun::entry, this, budget);
    if (started.succeeded()) {
        moved_on_at_ = stxlib::IntervalTime::now();
        return Outcome::done();
    }
    if ((*started.error()).code() == static_cast<std::uint32_t>(stxlib::ManagedThreadFailure::no_free_slot)) {
        return Outcome::refused("Every thread that effects can run on is taken, some of them by effects that crashed. "
                                "Restart the program to play again.");
    }
    return Outcome::refused("The system did not give the program a thread to run the effects on.");
}

// -- the run ------------------------------------------------------------------------------

void ChainRun::entry(const stxlib::StopSignal& stop, void* context) noexcept {
    (*static_cast<ChainRun*>(context)).play_until_stopped(stop);
}

// Allocates nothing: what a run allocates goes with it. Every heartbeat is
// between effects, so a condemned run that comes back is taken there.
void ChainRun::play_until_stopped(const stxlib::StopSignal& stop) noexcept {
    PlanAnswer answer = (*plan_).begin(stop);
    std::uint32_t finished = 0U;
    while (answer != PlanAnswer::given_up) {
        stxlib::ManagedThread::heartbeat();
        const std::uint32_t rung = bell_.load(stxlib::MemoryOrder::acquire);
        if (stop.requested()) {
            break;
        }
        if (answer == PlanAnswer::faulted) {
            faulted_.store(true, std::memory_order_release);
        }
        const bool waiting = submitted_.load(std::memory_order_acquire) != finished;
        if (answer == PlanAnswer::faulted || !waiting) {
            static_cast<void>(bell_.wait_for(rung, stxlib::Duration::milliseconds(idle_milliseconds),
                                             stxlib::MemoryOrder::acquire));
            continue;
        }
        Block& block = block_at(ring_, finished);
        answer = (*plan_).play(block.position, block.input, block.output);
        if (answer == PlanAnswer::carry_on) {
            ++finished;
            finished_.store(finished, std::memory_order_release);
        }
    }
    if (answer == PlanAnswer::given_up || !(*plan_).end()) {
        return;
    }
    left_.store(true, std::memory_order_release);
}

// -- the callback -------------------------------------------------------------------------

bool ChainRun::exchange(std::uint64_t position, std::span<const float> input, std::span<float> output) noexcept {
    const bool shaped = output.size() == block_samples_ && (input.empty() || input.size() == block_samples_);
    if (!shaped || faulted_.load(std::memory_order_acquire)) {
        return false;
    }
    const std::uint32_t submitted = submitted_.load(std::memory_order_relaxed);
    const std::uint32_t finished = finished_.load(std::memory_order_acquire);
    take_block(submitted, finished, output);
    hand_block(submitted, finished, position, input);
    return true;
}

// Of the blocks counted from 0, `submitted` is the one about to be handed
// over and `finished` the first that is not done. `behind` is how many are
// under way; the newest finished block is one further back.
void ChainRun::take_block(std::uint32_t submitted, std::uint32_t finished, std::span<float> output) noexcept {
    const std::uint32_t behind = submitted - finished;
    const std::uint32_t lag = lag_.load(std::memory_order_relaxed);
    if (settling_blocks_ > 0U) {
        --settling_blocks_;
        if (settling_blocks_ < measured_blocks_) {
            lag_.store(std::min(maximum_lag, std::max(lag, behind + 1U)), std::memory_order_relaxed);
        }
        std::fill(output.begin(), output.end(), 0.0F);
        return;
    }
    if (behind < lag) {
        const Block& block = block_at(ring_, submitted - lag);
        std::copy(block.output.begin(), block.output.end(), output.begin());
        return;
    }
    std::fill(output.begin(), output.end(), 0.0F);
    late_blocks_.fetch_add(1U, std::memory_order_relaxed);
    if (lag < maximum_lag) {
        lag_.store(lag + 1U, std::memory_order_relaxed);
    }
}

// A ring that is full drops the block: the run is far behind, or hangs.
void ChainRun::hand_block(std::uint32_t submitted, std::uint32_t finished, std::uint64_t position,
                          std::span<const float> input) noexcept {
    if (submitted - finished >= ring_blocks - 1U) {
        return;
    }
    Block& block = block_at(ring_, submitted);
    block.position = position;
    if (input.empty()) {
        std::fill(block.input.begin(), block.input.end(), 0.0F);
    } else {
        std::copy(input.begin(), input.end(), block.input.begin());
    }
    submitted_.store(submitted + 1U, std::memory_order_release);
    bell_.fetch_add(1U, stxlib::MemoryOrder::release);
    bell_.notify_one();
}

// -- the owner ----------------------------------------------------------------------------

bool ChainRun::lost() const noexcept {
    const bool ended = thread_.let_go() && !left_.load(std::memory_order_acquire);
    return ended;
}

bool ChainRun::progressed() noexcept {
    const std::uint32_t finished = finished_.load(std::memory_order_acquire);
    const bool moved_on = finished != seen_finished_;
    seen_finished_ = finished;
    if (moved_on) {
        moved_on_at_ = stxlib::IntervalTime::now();
    }
    return moved_on;
}

bool ChainRun::answering() noexcept {
    if (lost()) {
        return false;
    }
    if (progressed()) {
        return true;
    }
    const stxlib::Duration quiet = stxlib::IntervalTime::now().since(moved_on_at_);
    const bool still = quiet < stxlib::Duration::milliseconds(quiet_milliseconds);
    return still;
}

bool ChainRun::priority_refused() const noexcept {
    const bool refused = thread_.diagnostics().audio_priority == stxlib::ManagedThreadPriority::refused;
    return refused;
}

std::string ChainRun::reason_of_loss() const {
    const stxlib::ManagedThreadDiagnostics record = thread_.diagnostics();
    switch (record.reason) {
    case stxlib::ManagedThreadReason::crash: return "It crashed (code " + std::to_string(record.crash_code) + ").";
    case stxlib::ManagedThreadReason::heartbeat_missed:
        return "It did not answer for " + std::to_string(heartbeat_milliseconds / 1000) + " seconds.";
    default: break;
    }
    return "It did not stop when asked.";
}

bool ChainRun::finish(GivenUp& given_up) noexcept {
    (*plan_).ask_to_leave();
    thread_.request_stop();
    bell_.fetch_add(1U, stxlib::MemoryOrder::release);
    bell_.notify_one();
    if (!wait_until_let_go(thread_, leave_milliseconds)) {
        thread_.condemn();
        static_cast<void>(wait_until_let_go(thread_, condemned_milliseconds));
    }
    if (left_.load(std::memory_order_acquire) && thread_.reclaimed()) {
        return true;
    }
    given_up.instance = (*plan_).give_up();
    given_up.reason = reason_of_loss();
    return false;
}

bool ChainRun::set_bypassed(std::uint64_t instance, bool bypassed) noexcept {
    const bool set = (*plan_).set_bypassed(instance, bypassed);
    return set;
}

PlanReport ChainRun::take_report() noexcept {
    const PlanReport report = (*plan_).take_report();
    return report;
}

std::uint64_t ChainRun::latency_frames() const noexcept {
    const std::uint64_t lag = lag_.load(std::memory_order_relaxed) * (block_samples_ / bus_channels);
    const std::uint64_t frames = lag + (*plan_).latency_frames();
    return frames;
}

std::uint64_t ChainRun::late_blocks() const noexcept {
    const std::uint64_t late = late_blocks_.load(std::memory_order_relaxed);
    return late;
}

// -- the player ---------------------------------------------------------------------------

void ChainPlayer::publish(ChainRun& run) noexcept {
    moved_.store(false, std::memory_order_relaxed);
    run_.store(&run, std::memory_order_release);
}

void ChainPlayer::retire() noexcept { run_.store(nullptr, std::memory_order_release); }

bool ChainPlayer::moved() const noexcept {
    const bool moved = moved_.load(std::memory_order_relaxed);
    return moved;
}

AudioBlockAnswer ChainPlayer::process(const AudioBlock& block, std::span<const float> input,
                                      std::span<float> output) noexcept {
    ChainRun* const run = run_.load(std::memory_order_acquire);
    const bool allowed = run != nullptr && !moved_.load(std::memory_order_relaxed);
    if (allowed && (*run).exchange(block.position, input, output)) {
        return AudioBlockAnswer::carry_on;
    }
    std::fill(output.begin(), output.end(), 0.0F);
    return AudioBlockAnswer::abort;
}

void ChainPlayer::changed(const AudioStreamNotice& notice) noexcept {
    if (notice.kind == AudioNoticeKind::device_changed) {
        moved_.store(true, std::memory_order_relaxed);
    }
}

} // namespace gui_forms::gui_host
