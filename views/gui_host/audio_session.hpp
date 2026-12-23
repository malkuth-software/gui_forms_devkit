#pragma once

#include "gui_forms/audio/audio.hpp"

#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "audio_plan.hpp"
#include "outcome.hpp"

// The live audio: which devices were chosen, the open stream and the plan it
// runs. UI thread throughout. A session is open only while it runs: stopping
// closes the stream first and lets go of the plan after, so a device is held
// only while it is heard. Nothing here starts audio on its own, and nothing
// chooses a device in place of one that is gone.
namespace gui_forms::gui_host {

enum class DeviceChoiceKind : std::uint8_t {
    // No device in this direction (input only).
    none,
    // Whichever device is the system's default when the audio starts. The
    // stream then stays with it: a later change of default stops the audio.
    system_default,
    // The device whose id is `id`.
    named,
};

struct DeviceChoice final {
    DeviceChoiceKind kind{DeviceChoiceKind::system_default};
    std::string id{};
    // For people, kept so that a missing device can still be named.
    std::string name{};

    friend bool operator==(const DeviceChoice& left, const DeviceChoice& right) noexcept {
        return left.kind == right.kind && left.id == right.id;
    }
};

struct AudioSettings final {
    DeviceChoice output{};
    DeviceChoice input{};
    std::uint32_t rate{48000U};
    // Frames in each callback; 0 lets the device choose.
    std::uint32_t block_frames{};
    std::chrono::milliseconds buffering{50};
};

// What the running stream says of itself, and why it ended if it has.
struct SessionReport final {
    AudioStreamFacts facts{};
    AudioStreamCounters counters{};
    PlanReport plan{};
    // Empty while the audio runs; otherwise the sentence to show.
    std::string ended{};
};

// The status as a sentence for people; `detail` is the host's own message.
[[nodiscard]] std::string audio_problem(AudioStatus status, std::string_view detail);

class AudioSession final {
public:
    AudioSession() = default;
    ~AudioSession();
    AudioSession(const AudioSession&) = delete;
    AudioSession& operator=(const AudioSession&) = delete;

    [[nodiscard]] const AudioSettings& settings() const& noexcept { return settings_; }
    const AudioSettings& settings() const&& = delete;
    // Whether `settings` could be used now: the values are ones the stream
    // takes and the devices named are present. Touches nothing.
    [[nodiscard]] Outcome check(const AudioSettings& settings) const;
    // Keeps `settings` for the next start. Only while stopped; a running
    // session is refused.
    [[nodiscard]] Outcome adopt(const AudioSettings& settings);

    [[nodiscard]] bool running() const noexcept { return plan_ != nullptr; }
    // Prepares `steps`, opens the devices and starts. A refusal leaves the
    // session stopped, with nothing held.
    [[nodiscard]] Outcome start(std::vector<PlanStep> steps);
    // Silence at once: returns when the audio thread is out of the plan and
    // the devices are closed.
    void stop() noexcept;

    bool set_bypassed(std::uint64_t instance, bool bypassed) noexcept;
    // The running session's state. When the stream has ended (a device gone,
    // a fault), it is stopped here and `ended` says why.
    [[nodiscard]] SessionReport poll();
    // The running chain's lag in frames; 0 while stopped.
    [[nodiscard]] std::uint64_t chain_latency_frames() const noexcept;

private:
    AudioSettings settings_{};
    PlanPlayer player_{};
    std::unique_ptr<AudioPlan> plan_{};
    // After what it calls into: it is destroyed first.
    AudioStream stream_{};
};

} // namespace gui_forms::gui_host
