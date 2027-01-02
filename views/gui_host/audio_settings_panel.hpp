#pragma once

#include "gui_forms/audio/audio.hpp"
#include "gui_forms/controls/button.hpp"
#include "gui_forms/controls/combo_box.hpp"
#include "gui_forms/controls/flex_panel.hpp"
#include "gui_forms/controls/label.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/event.hpp"

#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "audio_session.hpp"

// The Audio Settings panel, shown in a modal layer. It edits a copy: nothing
// it does reaches the audio until apply_asked is taken up by its owner. A
// device that has gone keeps its place in the list, marked, so what was
// chosen is never exchanged for something else in silence.
namespace gui_forms::gui_host {

// "48 kHz", "44.1 kHz"; "Unknown" for 0.
[[nodiscard]] std::string rate_text(std::uint32_t rate);

class AudioSettingsPanel final : public Panel {
public:
    static constexpr bool initialize_tree_after_construction = true;
    explicit AudioSettingsPanel(StableId stable_id);
    // Adds the children once make_control holds the panel.
    void initialize_control_tree();

    // Shows `settings` over the devices present now, and what the stream
    // says of itself (or that there is none) in `stream`.
    void show_settings(const AudioSettings& settings, std::string_view stream);
    void show_stream(std::string_view stream);
    // Says why the settings could not be applied; empty clears it.
    void show_problem(std::string_view problem);
    // The settings as they stand in the panel.
    [[nodiscard]] AudioSettings edited() const;

    [[nodiscard]] Event<>& apply_asked() noexcept { return apply_asked_; }
    [[nodiscard]] Event<>& cancel_asked() noexcept { return cancel_asked_; }

    [[nodiscard]] Size measure(Size available) override;

private:
    // A row's caption and its list, related for assistive technology.
    [[nodiscard]] std::shared_ptr<ComboBox> add_row(FlexPanel& column, std::string_view id, std::string_view caption);
    // Fills one direction's list from the devices and selects `chosen`.
    void list_devices(ComboBox& list, std::vector<DeviceChoice>& choices, AudioDirection direction,
                      const DeviceChoice& chosen);
    void list_everything(const AudioSettings& settings);
    void on_refresh();
    void on_apply();
    void on_cancel();

    AudioDeviceList devices_{};
    std::vector<DeviceChoice> output_choices_{};
    std::vector<DeviceChoice> input_choices_{};
    std::shared_ptr<Label> backend_{};
    std::shared_ptr<ComboBox> output_{};
    std::shared_ptr<ComboBox> input_{};
    std::shared_ptr<ComboBox> rate_{};
    std::shared_ptr<ComboBox> block_{};
    std::shared_ptr<ComboBox> buffering_{};
    std::shared_ptr<Label> notes_{};
    std::shared_ptr<Label> stream_{};
    std::shared_ptr<Label> problem_{};
    Event<> apply_asked_{};
    Event<> cancel_asked_{};
};

} // namespace gui_forms::gui_host
