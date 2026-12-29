#pragma once

#include "gui_forms/audio/audio.hpp"

#include <stxlib/threads.hpp>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "effect.hpp"

// The serial chain as it is played. An AudioPlan is made on the UI thread
// from the checked chain while no stream runs, with its steps, its prepared
// effects and every buffer it will use. A run (chain_run.hpp) then plays it.
// The plan notes which effect the run is inside, so that a run that crashes
// or hangs is given up with the effect it was in, and with no other.
namespace gui_forms::gui_host {

// One effect of the chain, in order. `instance` is the running copy's number.
struct PlanStep final {
    std::uint64_t instance{};
    std::shared_ptr<Effect> effect{};
    bool bypassed{};
};

// The first thing that went wrong while a plan ran. Any of them is silence
// from that block on.
enum class PlanFault : std::uint8_t {
    none,
    // The stream gave a block of another shape than it was opened with.
    bad_block,
    // An effect said it failed.
    effect_failed,
    // An effect, or the input, gave a value that is not a number.
    not_finite,
};

// The plan's levels and fault as the UI last read them.
struct PlanReport final {
    // The largest sample magnitude since the last report.
    float input_peak{};
    float output_peak{};
    PlanFault fault{PlanFault::none};
    // The effect a fault belongs to; 0 for none.
    std::uint64_t fault_instance{};
};

// What the run does after a call of the plan.
enum class PlanAnswer : std::uint8_t {
    carry_on,
    // A fault: no more sound, but the plan is still the run's to end.
    faulted,
    // The run was given up: it is to return without touching the plan.
    given_up,
};

class PlanCreation;

class AudioPlan final {
public:
    // Prepares every effect of `steps` for `setup` and allocates the
    // buffers. A refusal releases what was already prepared.
    [[nodiscard]] static PlanCreation make(const EffectSetup& setup, std::vector<PlanStep> steps);

    // An effect prepared for this plan; released with it, unless its code
    // was given up.
    class PreparedEffect final {
    public:
        explicit PreparedEffect(PlanStep prepared) noexcept;
        ~PreparedEffect();
        PreparedEffect(PreparedEffect&& other) noexcept;
        PreparedEffect& operator=(PreparedEffect&&) = delete;
        PreparedEffect(const PreparedEffect&) = delete;
        PreparedEffect& operator=(const PreparedEffect&) = delete;

        [[nodiscard]] const PlanStep& step() const& noexcept { return step_; }
        const PlanStep& step() const&& = delete;
        // Releases the effect and lets go of it now.
        void let_go() noexcept;

    private:
        PlanStep step_;
    };

    AudioPlan(const EffectSetup& setup, std::vector<PreparedEffect> effects);
    AudioPlan(const AudioPlan&) = delete;
    AudioPlan& operator=(const AudioPlan&) = delete;

    // The run. Switches every effect's processing on. `stop` is the run's
    // own signal, kept until end or a given_up answer.
    [[nodiscard]] PlanAnswer begin(const stxlib::StopSignal& stop) noexcept;
    // The run. One block of interleaved stereo. `output` is whole only when
    // the answer is carry_on.
    [[nodiscard]] PlanAnswer play(std::uint64_t position, std::span<const float> input,
                                  std::span<float> output) noexcept;
    // The run. Switches processing off again. False when it was given up.
    [[nodiscard]] bool end() noexcept;

    // UI thread. The run is to stop by itself; its stop signal then means
    // that, and not that it was condemned.
    void ask_to_leave() noexcept;
    // UI thread, once, when the run cannot be waited for. The effect it was
    // in is given up; the others are ended and released here. Returns that
    // effect's instance, or 0 when the run was in none. The plan is then to
    // be kept for the life of the program: its buffers are lent for good.
    std::uint64_t give_up() noexcept;

    // UI thread. Takes effect at the next block. False when no step is
    // `instance`.
    bool set_bypassed(std::uint64_t instance, bool bypassed) noexcept;
    // UI thread. The levels since the last call, and the fault.
    [[nodiscard]] PlanReport take_report() noexcept;
    // The chain's lag with nothing bypassed: its effects' together.
    [[nodiscard]] std::uint64_t latency_frames() const noexcept { return latency_frames_; }

private:
    // One stereo bus of the plan's memory.
    using BusSamples = std::vector<float>;

    [[nodiscard]] PlanAnswer fail(PlanFault fault, std::uint64_t instance) noexcept;
    // Notes that the run is about to call effect `index`; false when it was
    // given up, and must not.
    [[nodiscard]] bool enter(std::size_t index) noexcept;
    // After the call came back; false when the run was given up or condemned
    // meanwhile. The note then stands: this effect took too long.
    [[nodiscard]] bool leave() noexcept;
    [[nodiscard]] static std::span<float> channel_of(BusSamples& bus, std::size_t channel,
                                                     std::size_t capacity, std::size_t frames) noexcept;

    std::size_t maximum_frames_{};
    std::uint64_t latency_frames_{};
    std::vector<PreparedEffect> effects_{};
    // One flag for each effect. Sized once: an atomic cannot move.
    std::vector<std::atomic<bool>> bypassed_{};
    // Whether each effect's processing is on.
    std::vector<std::atomic<bool>> begun_{};
    // The effect the run is inside, counted from 1; 0 for none. With
    // given_up_ it decides, in one order both threads see, whether the run
    // may still call an effect.
    std::atomic<std::size_t> inside_{0U};
    std::atomic<bool> given_up_{false};
    std::atomic<bool> leaving_{false};
    const stxlib::StopSignal* stop_{};
    // The two buses the steps alternate between, each channel after channel.
    BusSamples front_{};
    BusSamples back_{};
    std::atomic<float> input_peak_{0.0F};
    std::atomic<float> output_peak_{0.0F};
    std::atomic<std::uint64_t> fault_instance_{0U};
    std::atomic<PlanFault> fault_{PlanFault::none};
};

// What making a plan came to: the plan, or why there is none.
class PlanCreation final {
public:
    [[nodiscard]] static PlanCreation made(std::unique_ptr<AudioPlan> plan);
    [[nodiscard]] static PlanCreation refused(std::string reason);

    // Hands over the plan; null after a refusal or a second call.
    [[nodiscard]] std::unique_ptr<AudioPlan> take() noexcept;
    // Why there is none; empty when there is one. Valid while this lives.
    [[nodiscard]] std::string_view reason() const& noexcept;
    std::string_view reason() const&& = delete;

private:
    explicit PlanCreation(std::variant<std::unique_ptr<AudioPlan>, std::string> state);

    std::variant<std::unique_ptr<AudioPlan>, std::string> state_;
};

} // namespace gui_forms::gui_host
