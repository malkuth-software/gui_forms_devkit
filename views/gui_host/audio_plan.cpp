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

// The run uses these without a lock, or not at all.
static_assert(std::atomic<float>::is_always_lock_free);
static_assert(std::atomic<bool>::is_always_lock_free);
static_assert(std::atomic<PlanFault>::is_always_lock_free);
static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
static_assert(std::atomic<std::size_t>::is_always_lock_free);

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

AudioPlan::PreparedEffect::~PreparedEffect() { let_go(); }

void AudioPlan::PreparedEffect::let_go() noexcept {
    if (step_.effect != nullptr && !(*step_.effect).given_up()) {
        (*step_.effect).release();
    }
    step_.effect.reset();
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
      begun_(effects_.size()), front_(maximum_frames_ * bus_channels, 0.0F),
      back_(maximum_frames_ * bus_channels, 0.0F) {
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
PlanAnswer AudioPlan::fail(PlanFault fault, std::uint64_t instance) noexcept {
    fault_instance_.store(instance, std::memory_order_relaxed);
    fault_.store(fault, std::memory_order_release);
    return PlanAnswer::faulted;
}

// Both this and give_up write one flag and then read the other's, in the one
// total order of sequentially consistent operations: either the run sees that
// it was given up and does not call the effect, or give_up sees which effect
// it is in.
bool AudioPlan::enter(std::size_t index) noexcept {
    inside_.store(index + 1U, std::memory_order_seq_cst);
    const bool allowed = !given_up_.load(std::memory_order_seq_cst);
    return allowed;
}

bool AudioPlan::leave() noexcept {
    const bool condemned = (*stop_).requested() && !leaving_.load(std::memory_order_acquire);
    if (condemned || given_up_.load(std::memory_order_seq_cst)) {
        return false;
    }
    inside_.store(0U, std::memory_order_seq_cst);
    return true;
}

PlanAnswer AudioPlan::begin(const stxlib::StopSignal& stop) noexcept {
    stop_ = &stop;
    for (std::size_t index = 0U; index < effects_.size(); ++index) {
        if (!enter(index)) {
            return PlanAnswer::given_up;
        }
        const PlanStep& step = effects_[index].step();
        begun_[index].store(true, std::memory_order_release);
        const bool begun = (*step.effect).begin();
        if (!leave()) {
            return PlanAnswer::given_up;
        }
        if (!begun) {
            return fail(PlanFault::effect_failed, step.instance);
        }
    }
    return PlanAnswer::carry_on;
}

bool AudioPlan::end() noexcept {
    for (std::size_t index = 0U; index < effects_.size(); ++index) {
        if (!begun_[index].load(std::memory_order_relaxed)) {
            continue;
        }
        if (!enter(index)) {
            return false;
        }
        (*effects_[index].step().effect).end();
        begun_[index].store(false, std::memory_order_release);
        if (!leave()) {
            return false;
        }
    }
    return true;
}

void AudioPlan::ask_to_leave() noexcept { leaving_.store(true, std::memory_order_release); }

std::uint64_t AudioPlan::give_up() noexcept {
    given_up_.store(true, std::memory_order_seq_cst);
    const std::size_t inside = inside_.load(std::memory_order_seq_cst);
    std::uint64_t instance = 0U;
    if (inside > 0U) {
        const PlanStep& culprit = effects_[inside - 1U].step();
        instance = culprit.instance;
        (*culprit.effect).give_up();
    }
    for (std::size_t index = 0U; index < effects_.size(); ++index) {
        // The one the run may still be in is left as it is.
        if (index + 1U == inside) {
            continue;
        }
        Effect& effect = *effects_[index].step().effect;
        if (!effect.given_up() && begun_[index].load(std::memory_order_acquire)) {
            effect.end();
        }
        effects_[index].let_go();
    }
    return instance;
}

PlanAnswer AudioPlan::play(std::uint64_t position, std::span<const float> input, std::span<float> output) noexcept {
    if (fault_.load(std::memory_order_relaxed) != PlanFault::none) {
        return PlanAnswer::faulted;
    }
    const std::size_t frames = output.size() / bus_channels;
    if (output.size() != frames * bus_channels || frames > maximum_frames_ || input.size() != output.size()) {
        return fail(PlanFault::bad_block, 0U);
    }
    if (!all_finite(input)) {
        return fail(PlanFault::not_finite, 0U);
    }

    // The bus the next step reads, and the one it writes; each step swaps
    // them.
    BusSamples* source = &front_;
    BusSamples* target = &back_;
    split_frames(input, channel_of(*source, 0U, maximum_frames_, frames),
                 channel_of(*source, 1U, maximum_frames_, frames));
    hold_peak(input_peak_, peak_of(input));

    for (std::size_t index = 0U; index < effects_.size(); ++index) {
        // A bypassed step leaves its input where the next step reads it.
        if (bypassed_[index].load(std::memory_order_relaxed)) {
            continue;
        }
        const std::array<std::span<const float>, bus_channels> read{
            channel_of(*source, 0U, maximum_frames_, frames), channel_of(*source, 1U, maximum_frames_, frames)};
        const std::array<std::span<float>, bus_channels> written{
            channel_of(*target, 0U, maximum_frames_, frames), channel_of(*target, 1U, maximum_frames_, frames)};
        const EffectBlock block{.input = read, .output = written, .position = position};
        if (!enter(index)) {
            return PlanAnswer::given_up;
        }
        const PlanStep& step = effects_[index].step();
        const bool processed = (*step.effect).process(block);
        if (!leave()) {
            return PlanAnswer::given_up;
        }
        if (!processed) {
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
    return PlanAnswer::carry_on;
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

} // namespace gui_forms::gui_host
