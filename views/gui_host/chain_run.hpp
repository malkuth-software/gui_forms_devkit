#pragma once

#include "gui_forms/audio/audio.hpp"

#include <stxlib/atomic_word.hpp>
#include <stxlib/clocks.hpp>
#include <stxlib/managed_thread.hpp>
#include <stxlib/threads.hpp>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "audio_plan.hpp"
#include "outcome.hpp"

// The thread the chain plays on, and the hand-over between it and the audio
// device's callback.
//
// Effects are code this program did not write. They run on an STXlib
// ManagedThread, one for the whole chain, so an effect that crashes or stops
// answering there is given up with its run, and the program goes on. The
// callback runs none of their code and never waits for them: it hands over
// the block it was given and plays one that is finished.
//
// The hand-over is a ring of blocks, allocated before either side runs. The
// callback writes a block's input and counts it submitted; the run plays the
// blocks in order and counts them finished. The callback plays the block a
// fixed number of blocks back, the lag. One block is the least it can be, and
// is enough when the device asks for one block at a time; a device that asks
// for several at once needs as many. So the first moments are silent while
// the lag is measured. After that, a block that is not finished in time is
// silence, is counted, and lengthens the lag by one, so that nothing is left
// out of what follows.
namespace gui_forms::gui_host {

// A run that ended other than by leaving when asked.
struct GivenUp final {
    // The copy of the effect it was in; 0 when it was in none.
    std::uint64_t instance{};
    // What happened, for people: "It crashed (code 11)".
    std::string reason{};
};

class ChainRun final {
public:
    // The shape of the stream the run plays for.
    struct Shape final {
        std::uint32_t rate{};
        std::uint32_t block_frames{};
    };

    ChainRun(std::unique_ptr<AudioPlan> plan, const Shape& shape);
    // Only once finish left it whole, or before it was started.
    ~ChainRun() = default;
    ChainRun(const ChainRun&) = delete;
    ChainRun& operator=(const ChainRun&) = delete;

    // UI thread, before the stream opens. Starts the thread; it waits for
    // blocks. The first start of the program can take some 200 ms, while the
    // system is asked for the priority of an audio thread.
    [[nodiscard]] Outcome start();

    // The callback: hands `input` over (empty for silence) and fills
    // `output`. False when the chain has a fault: no more sound will come.
    // Never waits, locks or allocates; it wakes the run.
    [[nodiscard]] bool exchange(std::uint64_t position, std::span<const float> input,
                                std::span<float> output) noexcept;

    // UI thread. Whether the run ended by itself: crashed, or condemned for
    // not answering.
    [[nodiscard]] bool lost() const noexcept;
    // UI thread. Whether the run finished a block since the last call. While
    // it does not, an effect may be hanging with a lock its other half wants.
    [[nodiscard]] bool progressed() noexcept;
    // UI thread. Whether the run finished a block just now, or is about to:
    // false once it is lost or has been quiet for longer than any block.
    [[nodiscard]] bool answering() noexcept;
    // Whether the system did not give the run an audio thread's priority. It
    // plays on all the same, and may be late more often.
    [[nodiscard]] bool priority_refused() const noexcept;
    // UI thread, after the stream has closed: asks the run to leave and waits
    // for that, for a bounded time. True when it left and everything here can
    // be destroyed. False when it was given up: `given_up` says why, and this
    // object is to be kept for the life of the program, for the run may still
    // use it.
    [[nodiscard]] bool finish(GivenUp& given_up) noexcept;

    bool set_bypassed(std::uint64_t instance, bool bypassed) noexcept;
    [[nodiscard]] PlanReport take_report() noexcept;
    // How far the output is behind the input, in frames: the lag and the
    // effects' own.
    [[nodiscard]] std::uint64_t latency_frames() const noexcept;
    [[nodiscard]] std::uint64_t late_blocks() const noexcept;

private:
    // How many blocks the ring holds. A power of two: the counts below wrap
    // round it whole.
    static constexpr std::uint32_t ring_blocks = 32U;
    static constexpr std::uint32_t maximum_lag = ring_blocks - 2U;

    struct Block final {
        std::uint64_t position{};
        std::vector<float> input{};
        std::vector<float> output{};
    };

    static void entry(const stxlib::StopSignal& stop, void* context) noexcept;
    void play_until_stopped(const stxlib::StopSignal& stop) noexcept;
    [[nodiscard]] static Block& block_at(std::vector<Block>& ring, std::uint32_t count) noexcept {
        return ring[count % ring_blocks];
    }
    // The callback's two halves.
    void take_block(std::uint32_t submitted, std::uint32_t finished, std::span<float> output) noexcept;
    void hand_block(std::uint32_t submitted, std::uint32_t finished, std::uint64_t position,
                    std::span<const float> input) noexcept;
    [[nodiscard]] std::string reason_of_loss() const;

    std::unique_ptr<AudioPlan> plan_;
    std::vector<Block> ring_{};
    std::size_t block_samples_{};
    // The time between two blocks of the stream.
    stxlib::Duration period_{};
    // Blocks counted since the start, modulo 2^32.
    std::atomic<std::uint32_t> submitted_{0U};
    std::atomic<std::uint32_t> finished_{0U};
    // Rung for each block and to leave: what the run sleeps on.
    stxlib::AtomicWord bell_{};
    std::atomic<bool> faulted_{false};
    // The run's last word: it left by itself, with every effect ended.
    std::atomic<bool> left_{false};

    std::atomic<std::uint32_t> lag_{1U};
    std::atomic<std::uint64_t> late_blocks_{0U};
    // The callback's own: the silent first blocks still to come, and the
    // part of them whose lag is measured.
    std::uint32_t settling_blocks_{};
    std::uint32_t measured_blocks_{};
    // The UI's own: what finished_ was when progressed was last asked.
    std::uint32_t seen_finished_{};
    // When it was last seen to change.
    stxlib::IntervalTime moved_on_at_{};

    // Last: it is let go before what its entry uses.
    stxlib::ManagedThread thread_{};
};

// The stream's handler: plays the published run, or leaves silence. It never
// answers with sound after a fault, without a run, or once the system has
// moved the stream to a device nobody chose.
class ChainPlayer final : public AudioStreamHandler {
public:
    ChainPlayer() = default;
    ~ChainPlayer() = default;
    ChainPlayer(const ChainPlayer&) = delete;
    ChainPlayer& operator=(const ChainPlayer&) = delete;

    // UI thread, while no stream calls this handler. The run is borrowed
    // until retire.
    void publish(ChainRun& run) noexcept;
    // UI thread, after the stream has closed.
    void retire() noexcept;
    // Whether the system moved the stream to another device.
    [[nodiscard]] bool moved() const noexcept;

    AudioBlockAnswer process(const AudioBlock& block, std::span<const float> input,
                             std::span<float> output) noexcept override;
    void changed(const AudioStreamNotice& notice) noexcept override;

private:
    std::atomic<ChainRun*> run_{nullptr};
    std::atomic<bool> moved_{false};
};

} // namespace gui_forms::gui_host
