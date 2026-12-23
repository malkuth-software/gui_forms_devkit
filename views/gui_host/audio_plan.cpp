#include "audio_plan.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace gui_forms::gui_host {
namespace {

// The audio thread uses these without a lock, or not at all.
static_assert(std::atomic<float>::is_always_lock_free);
static_assert(std::atomic<bool>::is_always_lock_free);
static_assert(std::atomic<PlanFault>::is_always_lock_free);
static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
static_assert(std::atomic<AudioPlan*>::is_always_lock_free);

// -- sample kernels -----------------------------------------------------------------------
//
// Each is given spans whose sizes the caller has already matched.

// `interleaved` holds left, right for each frame.
void split_frames(std::span<const float> interleaved, std::span<float> left, std::span<float> right) noexcept {
    for (std::size_t frame = 0U; frame < left.size(); ++frame) {
        left[frame] = interleaved[2U * frame];
        right[frame] = interleaved[2U * frame + 1U];
    }
}

void join_frames(std::span<const float> left, std::span<const float> right, std::span<float> interleaved) noexcept {
    for (std::size_t frame = 0U; frame < left.size(); ++frame) {
        interleaved[2U * frame] = left[frame];
        interleaved[2U * frame + 1U] = right[frame];
    }
}

[[nodiscard]] float peak_of(std::span<const float> samples) noexcept {
    float peak = 0.0F;
    for (const float sample : samples) {
        peak = std::max(peak, std::fabs(sample));
    }
    return peak;
}

// A finite sample less itself is zero; an infinity or a NaN less itself is
// NaN, and stays so through the sum. Nothing is decided for each sample.
[[nodiscard]] bool all_finite(std::span<const float> samples) noexcept {
    float residue = 0.0F;
    for (const float sample : samples) {
        residue += sample - sample;
    }
    const bool finite = residue == 0.0F;
    return finite;
}

// Raises `held` to `peak`. The UI's exchange may fall between the two steps;
// the peak then shows in the next report instead.
void hold_peak(std::atomic<float>& held, float peak) noexcept {
    if (peak > held.load(std::memory_order_relaxed)) {
        held.store(peak, std::memory_order_relaxed);
    }
}

} // namespace

// -- the prepared effect ------------------------------------------------------------------

AudioPlan::PreparedEffect::PreparedEffect(PlanStep prepared) noexcept : step_(std::move(prepared)) {}

AudioPlan::PreparedEffect::PreparedEffect(PreparedEffect&& other) noexcept : step_(std::move(other.step_)) {
    other.step_.effect.reset();
}

AudioPlan::PreparedEffect::~PreparedEffect() {
    if (step_.effect != nullptr) {
        (*step_.effect).release();
    }
}

// -- the plan -----------------------------------------------------------------------------

PlanCreation AudioPlan::make(const EffectSetup& setup, std::vector<PlanStep> steps) {
    if (setup.rate == 0U || setup.maximum_frames == 0U || setup.maximum_frames > audio_maximum_block_frames) {
        return PlanCreation::refused("The audio settings ask for a block this program cannot run.");
    }
    std::vector<PreparedEffect> prepared{};
    prepared.reserve(steps.size());
    for (PlanStep& step : steps) {
        if (step.effect == nullptr) {
            return PlanCreation::refused("An effect of the chain is missing.");
        }
        const Outcome ready = (*step.effect).prepare(setup);
        if (!ready.succeeded()) {
            return PlanCreation::refused("An effect could not be prepared: " + std::string(ready.reason()));
        }
        prepared.push_back(PreparedEffect(std::move(step)));
    }
    std::unique_ptr<AudioPlan> plan = std::make_unique<AudioPlan>(setup, std::move(prepared));
    return PlanCreation::made(std::move(plan));
}

AudioPlan::AudioPlan(const EffectSetup& setup, std::vector<PreparedEffect> effects)
    : maximum_frames_(setup.maximum_frames), effects_(std::move(effects)), bypassed_(effects_.size()),
      front_(maximum_frames_ * bus_channels, 0.0F), back_(maximum_frames_ * bus_channels, 0.0F) {
    for (std::size_t index = 0U; index < effects_.size(); ++index) {
        const PlanStep& step = effects_[index].step();
        bypassed_[index].store(step.bypassed, std::memory_order_relaxed);
        latency_frames_ += (*step.effect).latency_frames();
    }
}

std::span<float> AudioPlan::channel_of(BusSamples& bus, std::size_t channel, std::size_t capacity,
                                       std::size_t frames) noexcept {
    const std::span<float> samples = std::span<float>(bus.data(), bus.size()).subspan(channel * capacity, frames);
    return samples;
}

// The first fault stands; its instance is written before it is seen.
bool AudioPlan::fail(PlanFault fault, std::uint64_t instance) noexcept {
    fault_instance_.store(instance, std::memory_order_relaxed);
    fault_.store(fault, std::memory_order_release);
    return false;
}

bool AudioPlan::run(std::uint64_t position, std::span<const float> input, std::span<float> output) noexcept {
    if (fault_.load(std::memory_order_relaxed) != PlanFault::none) {
        return false;
    }
    const std::size_t frames = output.size() / bus_channels;
    const bool whole = output.size() == frames * bus_channels && frames <= maximum_frames_;
    const bool matched = input.empty() || input.size() == output.size();
    if (!whole || !matched) {
        return fail(PlanFault::bad_block, 0U);
    }

    // The bus the next step reads, and the one it writes; each step swaps
    // them.
    BusSamples* source = &front_;
    BusSamples* target = &back_;
    const std::span<float> first_left = channel_of(*source, 0U, maximum_frames_, frames);
    const std::span<float> first_right = channel_of(*source, 1U, maximum_frames_, frames);
    if (input.empty()) {
        std::fill(first_left.begin(), first_left.end(), 0.0F);
        std::fill(first_right.begin(), first_right.end(), 0.0F);
    } else {
        if (!all_finite(input)) {
            return fail(PlanFault::not_finite, 0U);
        }
        split_frames(input, first_left, first_right);
        hold_peak(input_peak_, peak_of(input));
    }

    for (std::size_t index = 0U; index < effects_.size(); ++index) {
        // A bypassed step leaves its input where the next step reads it.
        if (bypassed_[index].load(std::memory_order_relaxed)) {
            continue;
        }
        const PlanStep& step = effects_[index].step();
        const std::array<std::span<const float>, bus_channels> read{
            channel_of(*source, 0U, maximum_frames_, frames), channel_of(*source, 1U, maximum_frames_, frames)};
        const std::array<std::span<float>, bus_channels> written{
            channel_of(*target, 0U, maximum_frames_, frames), channel_of(*target, 1U, maximum_frames_, frames)};
        const EffectBlock block{.input = read, .output = written, .position = position};
        if (!(*step.effect).process(block)) {
            return fail(PlanFault::effect_failed, step.instance);
        }
        if (!all_finite(written[0]) || !all_finite(written[1])) {
            return fail(PlanFault::not_finite, step.instance);
        }
        std::swap(source, target);
    }

    join_frames(channel_of(*source, 0U, maximum_frames_, frames), channel_of(*source, 1U, maximum_frames_, frames),
                output);
    hold_peak(output_peak_, peak_of(output));
    return true;
}

bool AudioPlan::set_bypassed(std::uint64_t instance, bool bypassed) noexcept {
    for (std::size_t index = 0U; index < effects_.size(); ++index) {
        if (effects_[index].step().instance == instance) {
            bypassed_[index].store(bypassed, std::memory_order_relaxed);
            return true;
        }
    }
    return false;
}

PlanReport AudioPlan::take_report() noexcept {
    PlanReport report{};
    report.input_peak = input_peak_.exchange(0.0F, std::memory_order_relaxed);
    report.output_peak = output_peak_.exchange(0.0F, std::memory_order_relaxed);
    report.fault = fault_.load(std::memory_order_acquire);
    report.fault_instance = fault_instance_.load(std::memory_order_relaxed);
    return report;
}

// -- making one ---------------------------------------------------------------------------

PlanCreation::PlanCreation(std::variant<std::unique_ptr<AudioPlan>, std::string> state) : state_(std::move(state)) {}

PlanCreation PlanCreation::made(std::unique_ptr<AudioPlan> plan) {
    return PlanCreation(std::variant<std::unique_ptr<AudioPlan>, std::string>(std::move(plan)));
}

PlanCreation PlanCreation::refused(std::string reason) {
    return PlanCreation(std::variant<std::unique_ptr<AudioPlan>, std::string>(std::move(reason)));
}

std::unique_ptr<AudioPlan> PlanCreation::take() noexcept {
    std::unique_ptr<AudioPlan>* const plan = std::get_if<std::unique_ptr<AudioPlan>>(&state_);
    if (plan == nullptr) {
        return nullptr;
    }
    std::unique_ptr<AudioPlan> taken = std::move(*plan);
    return taken;
}

std::string_view PlanCreation::reason() const& noexcept {
    const std::string* const why = std::get_if<std::string>(&state_);
    if (why == nullptr) {
        return std::string_view{};
    }
    const std::string_view text(*why);
    return text;
}

// -- the player ---------------------------------------------------------------------------

void PlanPlayer::publish(AudioPlan& plan) noexcept {
    moved_.store(false, std::memory_order_relaxed);
    plan_.store(&plan, std::memory_order_release);
}

void PlanPlayer::retire() noexcept { plan_.store(nullptr, std::memory_order_release); }

bool PlanPlayer::moved() const noexcept {
    const bool moved = moved_.load(std::memory_order_relaxed);
    return moved;
}

AudioBlockAnswer PlanPlayer::process(const AudioBlock& block, std::span<const float> input,
                                     std::span<float> output) noexcept {
    AudioPlan* const plan = plan_.load(std::memory_order_acquire);
    const bool allowed = plan != nullptr && !moved_.load(std::memory_order_relaxed);
    if (allowed && (*plan).run(block.position, input, output)) {
        return AudioBlockAnswer::carry_on;
    }
    std::fill(output.begin(), output.end(), 0.0F);
    return AudioBlockAnswer::abort;
}

void PlanPlayer::changed(const AudioStreamNotice& notice) noexcept {
    if (notice.kind == AudioNoticeKind::device_changed) {
        moved_.store(true, std::memory_order_relaxed);
    }
}

} // namespace gui_forms::gui_host
