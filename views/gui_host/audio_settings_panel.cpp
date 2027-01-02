#include "audio_settings_panel.hpp"

#include "flex_place.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace gui_forms::gui_host {
namespace {

constexpr Size panel_size{580.0, 500.0};
constexpr double row_height = 28.0;
constexpr double caption_width = 130.0;
constexpr double button_width = 96.0;

constexpr std::array<std::uint32_t, 6> rates{44100U, 48000U, 88200U, 96000U, 176400U, 192000U};
constexpr std::array<std::uint32_t, 5> blocks{64U, 128U, 256U, 512U, 1024U};
constexpr std::array<std::uint32_t, 5> bufferings{10U, 20U, 50U, 100U, 200U};

// The position of `value`, or of `other` when it is not offered.
[[nodiscard]] std::size_t position_of(std::span<const std::uint32_t> offered, std::uint32_t value,
                                      std::uint32_t other) noexcept {
    std::size_t position = 0U;
    for (std::size_t index = 0U; index < offered.size(); ++index) {
        if (offered[index] == other) {
            position = index;
        }
    }
    for (std::size_t index = 0U; index < offered.size(); ++index) {
        if (offered[index] == value) {
            position = index;
        }
    }
    return position;
}

[[nodiscard]] std::size_t selected_of(const ComboBox& list, std::size_t count) {
    const stxlib::Optional<std::size_t> selected = list.selected_index.read();
    const std::size_t index = selected.present() ? *selected.value() : 0U;
    const std::size_t held = index < count ? index : 0U;
    return held;
}

void select(ComboBox& list, std::size_t index) {
    list.selected_index = stxlib::Optional<std::size_t>::of(index);
}

// How many devices of one direction share `name`.
[[nodiscard]] std::size_t count_named(const AudioDeviceList& list, AudioDirection direction,
                                      std::string_view name) noexcept {
    std::size_t named = 0U;
    for (const AudioDevice& device : list.devices) {
        if (device.direction == direction && device.name == name) {
            ++named;
        }
    }
    return named;
}

[[nodiscard]] std::string device_text(const AudioDeviceList& list, const AudioDevice& device) {
    std::string text = device.name.empty() ? device.id : device.name;
    if (count_named(list, device.direction, device.name) > 1U) {
        text.append(" [");
        text.append(device.id);
        text.append("]");
    }
    text.append(", ");
    text.append(std::to_string(device.channels));
    text.append(" ch, ");
    text.append(device.rate == 0U ? std::string("rate unknown") : rate_text(device.rate));
    if (device.is_default) {
        text.append(" (system default)");
    }
    return text;
}

[[nodiscard]] std::shared_ptr<Label> make_text(StableId id, std::string text, TextStyleRole role) {
    const std::shared_ptr<Label> made = make_control<Label>(std::move(id), std::move(text));
    (*made).text_style_role = role;
    (*made).text_wrapping = TextWrapping::word;
    (*made).vertical_alignment = VerticalAlignment::start;
    (*made).use_mnemonic = false;
    return made;
}

} // namespace

std::string rate_text(std::uint32_t rate) {
    if (rate == 0U) {
        return "Unknown";
    }
    // Tenths of a kilohertz are enough for every rate offered here.
    const std::uint32_t tenths = (rate + 50U) / 100U;
    std::string text = std::to_string(tenths / 10U);
    if (tenths % 10U != 0U) {
        text.push_back('.');
        text.append(std::to_string(tenths % 10U));
    }
    text.append(" kHz");
    return text;
}

AudioSettingsPanel::AudioSettingsPanel(StableId stable_id) : Panel(std::move(stable_id)) {
    accessible_name = "Audio Settings";
    visual_role = ControlVisualRole::card;
}

// The panel's children: add_child needs a shared owner, so after
// construction (make_control, initialize_tree_after_construction).
void AudioSettingsPanel::initialize_control_tree() {
    const std::shared_ptr<FlexPanel> column = make_flex(StableId("gui-host.audio.column"), FlexDirection::column, 8.0,
                                                        Insets{18.0, 16.0, 18.0, 16.0});
    (*column).dock = DockStyle::fill;
    add_child(column);

    add_item(*column, make_text(StableId("gui-host.audio.title"), "Audio Settings", TextStyleRole::heading),
             FlexPlace{.height = 22.0});
    backend_ = make_text(StableId("gui-host.audio.backend"), {}, TextStyleRole::caption);
    add_item(*column, backend_, FlexPlace{.height = 18.0});
    output_ = add_row(*column, "output", "Output device");
    input_ = add_row(*column, "input", "Input device");
    rate_ = add_row(*column, "rate", "Sample rate");
    block_ = add_row(*column, "block", "Callback size");
    buffering_ = add_row(*column, "buffering", "Buffering");

    std::vector<std::string> rate_names{};
    for (const std::uint32_t rate : rates) {
        rate_names.push_back(rate_text(rate));
    }
    (*rate_).items = std::move(rate_names);
    std::vector<std::string> block_names{};
    for (const std::uint32_t block : blocks) {
        block_names.push_back(std::to_string(block) + " frames");
    }
    (*block_).items = std::move(block_names);
    std::vector<std::string> buffering_names{};
    for (const std::uint32_t buffering : bufferings) {
        buffering_names.push_back("Up to " + std::to_string(buffering) + " ms");
    }
    (*buffering_).items = std::move(buffering_names);

    notes_ = make_text(StableId("gui-host.audio.notes"), {}, TextStyleRole::caption);
    add_item(*column, notes_, FlexPlace{.height = 34.0});
    stream_ = make_text(StableId("gui-host.audio.stream"), {}, TextStyleRole::body);
    add_item(*column, stream_, FlexPlace{.grow = 1.0});
    problem_ = make_text(StableId("gui-host.audio.problem"), {}, TextStyleRole::body);
    add_item(*column, problem_, FlexPlace{.height = 38.0});

    const std::shared_ptr<FlexPanel> buttons =
        make_flex(StableId("gui-host.audio.buttons"), FlexDirection::row, 8.0, Insets{});
    add_item(*column, buttons, FlexPlace{.height = row_height});
    const std::shared_ptr<Button> refresh = make_control<Button>(StableId("gui-host.audio.refresh"), "Refresh");
    (*refresh).tool_tip_text = "List the devices again; the ones chosen here stay chosen";
    add_item(*buttons, refresh, FlexPlace{.width = button_width, .height = row_height});
    add_item(*buttons, make_control<Panel>(StableId("gui-host.audio.space")), FlexPlace{.height = 1.0, .grow = 1.0});
    const std::shared_ptr<Button> cancel = make_control<Button>(StableId("gui-host.audio.cancel"), "Cancel");
    add_item(*buttons, cancel, FlexPlace{.width = button_width, .height = row_height});
    const std::shared_ptr<Button> apply = make_control<Button>(StableId("gui-host.audio.apply"), "Apply");
    (*apply).default_button = true;
    add_item(*buttons, apply, FlexPlace{.width = button_width, .height = row_height});
    on((*refresh).clicked(), *this, &AudioSettingsPanel::on_refresh);
    on((*cancel).clicked(), *this, &AudioSettingsPanel::on_cancel);
    on((*apply).clicked(), *this, &AudioSettingsPanel::on_apply);
}

Size AudioSettingsPanel::measure(Size available) {
    static_cast<void>(Panel::measure(available));
    const Size wanted{std::min(available.width, panel_size.width), std::min(available.height, panel_size.height)};
    return wanted;
}

std::shared_ptr<ComboBox> AudioSettingsPanel::add_row(FlexPanel& column, std::string_view id,
                                                      std::string_view caption) {
    const std::string base = "gui-host.audio." + std::string(id);
    const std::shared_ptr<FlexPanel> row = make_flex(StableId(base + ".row"), FlexDirection::row, 8.0, Insets{});
    add_item(column, row, FlexPlace{.height = row_height});
    const std::shared_ptr<Label> label = make_control<Label>(StableId(base + ".caption"), std::string(caption));
    add_item(*row, label, FlexPlace{.width = caption_width, .height = 20.0});
    std::shared_ptr<ComboBox> list = make_control<ComboBox>(StableId(base));
    (*list).accessible_name = std::string(caption);
    (*list).drop_down_style = ComboBoxStyle::drop_down_list;
    add_item(*row, list, FlexPlace{.height = row_height, .grow = 1.0});
    (*label).set_labelled_control(list);
    return list;
}

// No input first, for the input list; then the system's default, every
// device present, and the chosen one again if it is not among them.
void AudioSettingsPanel::list_devices(ComboBox& list, std::vector<DeviceChoice>& choices, AudioDirection direction,
                                      const DeviceChoice& chosen) {
    choices.clear();
    std::vector<std::string> names{};
    if (direction == AudioDirection::capture) {
        choices.push_back(DeviceChoice{.kind = DeviceChoiceKind::none});
        names.emplace_back("No input (silence)");
    }
    const AudioDevice* current = nullptr;
    for (const AudioDevice& device : devices_.devices) {
        if (device.direction == direction && device.is_default) {
            current = &device;
        }
    }
    choices.push_back(DeviceChoice{.kind = DeviceChoiceKind::system_default});
    names.push_back("System default when the audio starts" +
                    (current != nullptr ? ": now " + (*current).name : std::string(": none now")));
    for (const AudioDevice& device : devices_.devices) {
        if (device.direction == direction) {
            choices.push_back(DeviceChoice{.kind = DeviceChoiceKind::named, .id = device.id, .name = device.name});
            names.push_back(device_text(devices_, device));
        }
    }
    std::size_t index = choices.size();
    for (std::size_t place = 0U; place < choices.size(); ++place) {
        if (choices[place] == chosen) {
            index = place;
        }
    }
    if (index == choices.size()) {
        choices.push_back(chosen);
        names.push_back(chosen.name + " (not connected)");
    }
    list.items = std::move(names);
    select(list, index);
}

void AudioSettingsPanel::list_everything(const AudioSettings& settings) {
    devices_ = list_audio_devices(AudioBackend::automatic);
    list_devices(*output_, output_choices_, AudioDirection::playback, settings.output);
    list_devices(*input_, input_choices_, AudioDirection::capture, settings.input);
    std::string backend = "Audio system: ";
    backend.append(devices_.devices.empty() ? std::string_view("none found")
                                            : audio_backend_name(devices_.devices.front().backend));
    (*backend_).text = std::move(backend);

    std::string notes{};
    if (devices_.status != AudioStatus::ok) {
        notes = audio_problem(devices_.status, {});
    } else if (devices_.truncated) {
        notes = "This system has more devices than the list shows.";
    }
    bool shared_name = false;
    for (const AudioDevice& device : devices_.devices) {
        shared_name = shared_name || count_named(devices_, device.direction, device.name) > 1U;
    }
    if (shared_name) {
        notes.append(notes.empty() ? "" : " ");
        notes.append("Devices with the same name show their system id in brackets.");
    }
    (*notes_).text = std::move(notes);
}

void AudioSettingsPanel::show_settings(const AudioSettings& settings, std::string_view stream) {
    list_everything(settings);
    select(*rate_, position_of(rates, settings.rate, 48000U));
    select(*block_, position_of(blocks, settings.block_frames, 256U));
    select(*buffering_, position_of(bufferings, static_cast<std::uint32_t>(settings.buffering.count()), 50U));
    show_stream(stream);
    show_problem({});
}

void AudioSettingsPanel::show_stream(std::string_view stream) { (*stream_).text = std::string(stream); }

void AudioSettingsPanel::show_problem(std::string_view problem) { (*problem_).text = std::string(problem); }

AudioSettings AudioSettingsPanel::edited() const {
    AudioSettings settings{};
    settings.output = output_choices_[selected_of(*output_, output_choices_.size())];
    settings.input = input_choices_[selected_of(*input_, input_choices_.size())];
    settings.rate = rates[selected_of(*rate_, rates.size())];
    settings.block_frames = blocks[selected_of(*block_, blocks.size())];
    settings.buffering = std::chrono::milliseconds(bufferings[selected_of(*buffering_, bufferings.size())]);
    return settings;
}

void AudioSettingsPanel::on_refresh() {
    const AudioSettings kept = edited();
    list_everything(kept);
    show_problem({});
}

void AudioSettingsPanel::on_apply() { apply_asked_.emit(); }

void AudioSettingsPanel::on_cancel() { cancel_asked_.emit(); }

} // namespace gui_forms::gui_host
