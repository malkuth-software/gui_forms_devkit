#include "audio_session.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace gui_forms::gui_host {
namespace {

constexpr std::string_view client_name = "GUI_Host";
constexpr std::uint32_t minimum_block_frames = 32U;

[[nodiscard]] std::string_view direction_word(AudioDirection direction) noexcept {
    const std::string_view word = direction == AudioDirection::playback ? "output" : "input";
    return word;
}

// The device a choice names, in `list`; null when it is not there.
[[nodiscard]] const AudioDevice* find_device(const AudioDeviceList& list, AudioDirection direction,
                                             const DeviceChoice& choice) noexcept {
    for (const AudioDevice& device : list.devices) {
        if (device.direction != direction) {
            continue;
        }
        const bool wanted = choice.kind == DeviceChoiceKind::system_default ? device.is_default
                                                                            : device.id == choice.id;
        if (wanted) {
            return &device;
        }
    }
    return nullptr;
}
const AudioDevice* find_device(const AudioDeviceList&& list, AudioDirection direction,
                               const DeviceChoice& choice) = delete;

[[nodiscard]] Outcome check_device(const AudioDeviceList& list, AudioDirection direction,
                                   const DeviceChoice& choice) {
    if (find_device(list, direction, choice) != nullptr) {
        return Outcome::done();
    }
    const std::string word(direction_word(direction));
    if (choice.kind == DeviceChoiceKind::system_default) {
        return Outcome::refused("The system has no default audio " + word + " device.");
    }
    return Outcome::refused("The " + word + " device \xE2\x80\x9C" + choice.name +
                            "\xE2\x80\x9D is not connected. Choose another in Audio Settings.");
}

[[nodiscard]] Outcome check_values(const AudioSettings& settings) {
    if (settings.output.kind == DeviceChoiceKind::none) {
        return Outcome::refused("Choose an output device.");
    }
    if (settings.rate < audio_minimum_rate || settings.rate > audio_maximum_rate) {
        return Outcome::refused("The sample rate is outside what the audio system takes.");
    }
    if (settings.block_frames < minimum_block_frames || settings.block_frames > audio_maximum_block_frames) {
        return Outcome::refused("The callback size is outside what the program can play.");
    }
    if (settings.buffering < audio_minimum_buffering || settings.buffering > audio_maximum_buffering) {
        return Outcome::refused("The buffering is outside what the audio system takes.");
    }
    return Outcome::done();
}

[[nodiscard]] Outcome check_against(const AudioDeviceList& list, const AudioSettings& settings) {
    Outcome values = check_values(settings);
    if (!values.succeeded()) {
        return values;
    }
    if (list.status != AudioStatus::ok) {
        return Outcome::refused(audio_problem(list.status, {}));
    }
    Outcome output = check_device(list, AudioDirection::playback, settings.output);
    if (!output.succeeded() || settings.input.kind == DeviceChoiceKind::none) {
        return output;
    }
    Outcome input = check_device(list, AudioDirection::capture, settings.input);
    return input;
}

[[nodiscard]] std::string fault_sentence(PlanFault fault) {
    switch (fault) {
    case PlanFault::effect_failed: return "An effect failed. The audio is stopped.";
    case PlanFault::not_finite: return "A sample was not a number. The audio is stopped.";
    case PlanFault::bad_block: return "The device changed the shape of its audio. The audio is stopped.";
    case PlanFault::none: break;
    }
    return "The audio stopped.";
}

} // namespace

std::string audio_problem(AudioStatus status, std::string_view detail) {
    std::string sentence = "The audio system failed.";
    switch (status) {
    case AudioStatus::ok: sentence = "The audio system answered."; break;
    case AudioStatus::unsupported: sentence = "This system has no audio support the program can use."; break;
    case AudioStatus::not_found: sentence = "No audio device or sound server was found."; break;
    case AudioStatus::permission_denied:
        sentence = "The system refused access to the audio device. Allow it in the system's privacy settings.";
        break;
    case AudioStatus::device_busy: sentence = "Another program is holding the audio device."; break;
    case AudioStatus::device_unavailable: sentence = "The audio device is no longer available."; break;
    case AudioStatus::allocation_failed: sentence = "There is not enough memory for the audio."; break;
    case AudioStatus::invalid_value: sentence = "The audio device does not take these settings."; break;
    default: break;
    }
    if (!detail.empty()) {
        sentence.append(" (");
        sentence.append(detail);
        sentence.append(")");
    }
    return sentence;
}

AudioSession::~AudioSession() { stop(); }

Outcome AudioSession::check(const AudioSettings& settings) const {
    const AudioDeviceList list = list_audio_devices(AudioBackend::automatic);
    Outcome checked = check_against(list, settings);
    return checked;
}

Outcome AudioSession::adopt(const AudioSettings& settings) {
    if (running()) {
        return Outcome::refused("Stop the audio before changing its settings.");
    }
    Outcome values = check_values(settings);
    if (values.succeeded()) {
        settings_ = settings;
    }
    return values;
}

Outcome AudioSession::start(std::vector<PlanStep> steps) {
    stop();
    const AudioDeviceList list = list_audio_devices(AudioBackend::automatic);
    Outcome usable = check_against(list, settings_);
    if (!usable.succeeded()) {
        return usable;
    }
    // The default is named by its id: an empty id would let the system move
    // the stream to another device while it plays.
    const AudioDevice& output = *find_device(list, AudioDirection::playback, settings_.output);
    const bool takes_input = settings_.input.kind != DeviceChoiceKind::none;
    AudioStreamConfig config{};
    config.rate = settings_.rate;
    config.output_channels = bus_channels;
    config.input_channels = takes_input ? bus_channels : 0U;
    config.block_frames = settings_.block_frames;
    config.buffering = settings_.buffering;
    config.output_device = output.id;
    config.backend = output.backend;
    config.application_name = client_name;
    if (takes_input) {
        const AudioDevice& input = *find_device(list, AudioDirection::capture, settings_.input);
        config.input_device = input.id;
    }

    EffectSetup setup{};
    setup.rate = settings_.rate;
    setup.maximum_frames = settings_.block_frames;
    PlanCreation creation = AudioPlan::make(setup, std::move(steps));
    std::unique_ptr<AudioPlan> plan = creation.take();
    if (plan == nullptr) {
        return Outcome::refused(std::string(creation.reason()));
    }

    const ChainRun::Shape shape{.rate = settings_.rate, .block_frames = settings_.block_frames};
    std::unique_ptr<ChainRun> run = std::make_unique<ChainRun>(std::move(plan), shape);
    Outcome started = (*run).start();
    if (!started.succeeded()) {
        return started;
    }
    run_ = std::move(run);
    player_.publish(*run_);
    AudioStatus status = stream_.open(config, player_);
    if (status == AudioStatus::ok) {
        status = stream_.start();
    }
    if (status != AudioStatus::ok) {
        const std::string sentence = audio_problem(status, stream_.failure_message());
        stop();
        return Outcome::refused(sentence);
    }
    return Outcome::done();
}

// The stream goes first: close returns once the player is no longer called.
// A run that was given up may still use what it was lent, so it is let go of
// without being destroyed, on purpose: it stays for the life of the program.
void AudioSession::stop() noexcept {
    stream_.close();
    player_.retire();
    if (run_ == nullptr) {
        return;
    }
    GivenUp given_up{};
    if ((*run_).finish(given_up)) {
        run_.reset();
        return;
    }
    static_cast<void>(run_.release());
    given_up_.set(std::move(given_up));
}

stxlib::Optional<GivenUp> AudioSession::take_given_up() {
    stxlib::Optional<GivenUp> taken = given_up_;
    given_up_.reset();
    return taken;
}

bool AudioSession::set_bypassed(std::uint64_t instance, bool bypassed) noexcept {
    if (run_ == nullptr) {
        return false;
    }
    const bool set = (*run_).set_bypassed(instance, bypassed);
    return set;
}

bool AudioSession::answering() noexcept {
    const bool safe = run_ == nullptr || (*run_).answering();
    return safe;
}

bool AudioSession::priority_refused() const noexcept {
    const bool refused = run_ != nullptr && (*run_).priority_refused();
    return refused;
}

SessionReport AudioSession::poll() {
    SessionReport report{};
    if (run_ == nullptr) {
        return report;
    }
    report.facts = stream_.facts();
    report.counters = stream_.counters();
    report.plan = (*run_).take_report();
    report.late_blocks = (*run_).late_blocks();
    report.latency_frames = (*run_).latency_frames();
    report.progressed = (*run_).progressed();
    const AudioStreamState state = stream_.state();
    if ((*run_).lost()) {
        report.ended = "The effects' thread ended. The audio is stopped.";
    } else if (report.plan.fault != PlanFault::none) {
        report.ended = fault_sentence(report.plan.fault);
    } else if (player_.moved()) {
        report.ended = "The system moved the audio to another device. The audio is stopped; start it again to use "
                       "the new device.";
    } else if (state == AudioStreamState::lost) {
        report.ended = "The audio device was disconnected. The audio is stopped.";
    } else if (state != AudioStreamState::running) {
        report.ended = audio_problem(AudioStatus::backend_error, stream_.failure_message());
    }
    if (!report.ended.empty()) {
        stop();
    }
    return report;
}

} // namespace gui_forms::gui_host
