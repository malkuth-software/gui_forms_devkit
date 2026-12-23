#pragma once

#include "gui_forms/audio/audio.hpp"

#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <stxlib/optional.hpp>

#include "audio_plan.hpp"
#include "chain_run.hpp"
#include "outcome.hpp"

// The live audio: which devices were chosen, the open stream and the run it
// plays. UI thread throughout. A session is open only while it plays: stopping
// closes the stream first and ends the run after, so a device is held only
// while it is heard. Nothing here starts audio on its own, and nothing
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
    // Frames in each callback. Always asked for: the hand-over to the run is
    // in whole blocks of one size.
    std::uint32_t block_frames{256U};
    std::chrono::milliseconds buffering{50};
};

// What the running stream says of itself, and why it ended if it has.
struct SessionReport final {
    AudioStreamFacts facts{};
    AudioStreamCounters counters{};
    PlanReport plan{};
    // Blocks that were silence because the effects were not done in time.
    std::uint64_t late_blocks{};
    // Whether the effects finished a block since the last report.
    bool progressed{};
    // How far the output is behind the input, the devices aside.
    std::uint64_t latency_frames{};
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

    [[nodiscard]] bool running() const noexcept { return run_ != nullptr; }
    // Whether the effects can be called on the UI thread without a risk of
    // waiting for one that hangs in the run: nothing runs, or it answers.
    [[nodiscard]] bool answering() noexcept;
    // Whether the effects play without an audio thread's priority because the
    // system gave none.
    [[nodiscard]] bool priority_refused() const noexcept;
    // Prepares `steps`, opens the devices and starts. A refusal leaves the
    // session stopped, with nothing held.
    [[nodiscard]] Outcome start(std::vector<PlanStep> steps);
    // Silence at once: the devices are closed first. Then waits, for a
    // bounded time, for the run to leave the effects; one that does not is
    // given up (take_given_up).
    void stop() noexcept;
    // The effect a stop had to give up since the last call, if any.
    [[nodiscard]] stxlib::Optional<GivenUp> take_given_up();

    bool set_bypassed(std::uint64_t instance, bool bypassed) noexcept;
    // The running session's state. When the sound has ended (a device gone, a
    // fault, an effect that crashed or hung), it is stopped here and `ended`
    // says why.
    [[nodiscard]] SessionReport poll();

private:
    AudioSettings settings_{};
    ChainPlayer player_{};
    std::unique_ptr<ChainRun> run_{};
    stxlib::Optional<GivenUp> given_up_{};
    // After what it calls into: it is destroyed first.
    AudioStream stream_{};
};

} // namespace gui_forms::gui_host
