#pragma once

#include "gui_forms/audio/audio.hpp"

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

// What the audio thread runs. An AudioPlan is made on the UI thread from the
// checked chain while no stream runs, with its steps, its prepared effects
// and every buffer it will use. It is published once to a PlanPlayer, before
// the stream starts, and retired after the stream has closed, so the audio
// thread never makes, waits for or lets go of anything.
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

class PlanCreation;

class AudioPlan final {
public:
    // Prepares every effect of `steps` for `setup` and allocates the
    // buffers. A refusal releases what was already prepared.
    [[nodiscard]] static PlanCreation make(const EffectSetup& setup, std::vector<PlanStep> steps);

    // An effect prepared for this plan; released with it.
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

    private:
        PlanStep step_;
    };

    AudioPlan(const EffectSetup& setup, std::vector<PreparedEffect> effects);
    AudioPlan(const AudioPlan&) = delete;
    AudioPlan& operator=(const AudioPlan&) = delete;

    // Audio thread. One block of interleaved stereo; an empty `input` is
    // silence. False when the block is a fault or one came before: `output`
    // is then to be silent.
    [[nodiscard]] bool run(std::uint64_t position, std::span<const float> input, std::span<float> output) noexcept;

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

    [[nodiscard]] bool fail(PlanFault fault, std::uint64_t instance) noexcept;
    [[nodiscard]] static std::span<float> channel_of(BusSamples& bus, std::size_t channel,
                                                     std::size_t capacity, std::size_t frames) noexcept;

    std::size_t maximum_frames_{};
    std::uint64_t latency_frames_{};
    std::vector<PreparedEffect> effects_{};
    // One flag for each effect. Sized once: an atomic cannot move.
    std::vector<std::atomic<bool>> bypassed_{};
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

// The stream's handler: runs the published plan, or leaves silence. It never
// answers with sound after a fault, without a plan, or once the system has
// moved the stream to a device nobody chose.
class PlanPlayer final : public AudioStreamHandler {
public:
    PlanPlayer() = default;
    ~PlanPlayer() = default;
    PlanPlayer(const PlanPlayer&) = delete;
    PlanPlayer& operator=(const PlanPlayer&) = delete;

    // UI thread, while no stream calls this handler. The plan is borrowed
    // until retire.
    void publish(AudioPlan& plan) noexcept;
    // UI thread, after the stream has closed.
    void retire() noexcept;
    // Whether the system moved the stream to another device.
    [[nodiscard]] bool moved() const noexcept;

    AudioBlockAnswer process(const AudioBlock& block, std::span<const float> input,
                             std::span<float> output) noexcept override;
    void changed(const AudioStreamNotice& notice) noexcept override;

private:
    std::atomic<AudioPlan*> plan_{nullptr};
    std::atomic<bool> moved_{false};
};

} // namespace gui_forms::gui_host
