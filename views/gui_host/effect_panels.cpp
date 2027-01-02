#include "effect_panels.hpp"

#include "gui_forms/events/input_events/input_events.hpp"
#include "gui_forms/events/key_events/key_events.hpp"

#include "flex_place.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace gui_forms::gui_host {
namespace {

constexpr Size panel_size{520.0, 420.0};
constexpr double button_height = 28.0;
constexpr Insets panel_padding{18.0, 16.0, 18.0, 16.0};

[[nodiscard]] Size held_size(Size available) noexcept {
    const Size size{std::min(available.width, panel_size.width), std::min(available.height, panel_size.height)};
    return size;
}

[[nodiscard]] std::shared_ptr<Label> make_heading(StableId id, std::string text) {
    const std::shared_ptr<Label> made = make_control<Label>(std::move(id), std::move(text));
    (*made).text_style_role = TextStyleRole::heading;
    (*made).use_mnemonic = false;
    return made;
}

[[nodiscard]] std::shared_ptr<Label> make_note(StableId id) {
    const std::shared_ptr<Label> made = make_control<Label>(std::move(id));
    (*made).text_wrapping = TextWrapping::word;
    (*made).vertical_alignment = VerticalAlignment::start;
    (*made).use_mnemonic = false;
    return made;
}

[[nodiscard]] bool same_effect(const EffectDescription& left, const EffectDescription& right) noexcept {
    const bool same =
        left.identity.format == right.identity.format && left.identity.class_id == right.identity.class_id;
    return same;
}

} // namespace

// -- adding an effect ---------------------------------------------------------------------

AddEffectPanel::AddEffectPanel(StableId stable_id) : Panel(std::move(stable_id)) {
    accessible_name = "Add effect";
    visual_role = ControlVisualRole::card;
}

// The panel's children: add_child needs a shared owner, so after
// construction (make_control, initialize_tree_after_construction).
void AddEffectPanel::initialize_control_tree() {
    const std::shared_ptr<FlexPanel> column =
        make_flex(StableId("gui-host.add.column"), FlexDirection::column, 10.0, panel_padding);
    (*column).dock = DockStyle::fill;
    add_child(column);
    add_item(*column, make_heading(StableId("gui-host.add.title"), "Add effect"), FlexPlace{.height = 22.0});
    list_ = make_control<ListBox>(StableId("gui-host.add.list"));
    (*list_).accessible_name = "Effects found";
    add_item(*column, list_, FlexPlace{.grow = 1.0});
    status_ = make_note(StableId("gui-host.add.status"));
    add_item(*column, status_, FlexPlace{.height = 38.0});

    const std::shared_ptr<FlexPanel> buttons =
        make_flex(StableId("gui-host.add.buttons"), FlexDirection::row, 8.0, Insets{});
    add_item(*column, buttons, FlexPlace{.height = button_height});
    search_ = make_control<Button>(StableId("gui-host.add.search"), "Look for effects");
    (*search_).tool_tip_text = "Load every plug-in in this system's plug-in folders to see what it holds";
    add_item(*buttons, search_, FlexPlace{.width = 132.0, .height = button_height});
    const std::shared_ptr<Button> file =
        make_control<Button>(StableId("gui-host.add.file"), "Choose file\xE2\x80\xA6");
    add_item(*buttons, file, FlexPlace{.width = 104.0, .height = button_height});
    add_item(*buttons, make_control<Panel>(StableId("gui-host.add.space")), FlexPlace{.height = 1.0, .grow = 1.0});
    const std::shared_ptr<Button> cancel = make_control<Button>(StableId("gui-host.add.cancel"), "Cancel");
    add_item(*buttons, cancel, FlexPlace{.width = 84.0, .height = button_height});
    add_ = make_control<Button>(StableId("gui-host.add.add"), "Add");
    (*add_).default_button = true;
    (*add_).enabled = false;
    add_item(*buttons, add_, FlexPlace{.width = 84.0, .height = button_height});

    on((*list_).selection_changed(), *this, &AddEffectPanel::on_selection);
    on((*list_).item_activated(), *this, &AddEffectPanel::on_add);
    on((*search_).clicked(), *this, &AddEffectPanel::on_search);
    on((*file).clicked(), *this, &AddEffectPanel::on_file);
    on((*cancel).clicked(), *this, &AddEffectPanel::on_cancel);
    on((*add_).clicked(), *this, &AddEffectPanel::on_add);
}

Size AddEffectPanel::measure(Size available) {
    static_cast<void>(Panel::measure(available));
    const Size size = held_size(available);
    return size;
}

const EffectDescription* AddEffectPanel::chosen() const& noexcept {
    const stxlib::Optional<std::size_t> selected = (*list_).selected_index();
    if (!selected.present() || *selected.value() >= effects_.size()) {
        return nullptr;
    }
    return &effects_[*selected.value()];
}

void AddEffectPanel::show_effects(std::vector<EffectDescription> effects) {
    EffectDescription kept{};
    const EffectDescription* const before = chosen();
    if (before != nullptr) {
        kept = *before;
    }
    effects_ = std::move(effects);
    std::vector<std::string> names{};
    std::size_t place = effects_.size();
    for (std::size_t index = 0U; index < effects_.size(); ++index) {
        const EffectDescription& effect = effects_[index];
        std::string name = effect.identity.name;
        if (!effect.vendor.empty()) {
            name.append(", ");
            name.append(effect.vendor);
        }
        names.push_back(std::move(name));
        if (same_effect(effect, kept)) {
            place = index;
        }
    }
    (*list_).clear_selection();
    (*list_).items = std::move(names);
    if (place < effects_.size()) {
        (*list_).select_index(place);
    }
    on_selection();
}

void AddEffectPanel::show_status(std::string_view status) { (*status_).text = std::string(status); }

void AddEffectPanel::show_searching(bool searching) {
    (*search_).text = searching ? "Stop looking" : "Look for effects";
}

void AddEffectPanel::on_selection() { (*add_).enabled = chosen() != nullptr; }

void AddEffectPanel::on_add() {
    if (chosen() != nullptr) {
        add_asked_.emit();
    }
}

void AddEffectPanel::on_search() { search_asked_.emit(); }

void AddEffectPanel::on_file() { file_asked_.emit(); }

void AddEffectPanel::on_cancel() { cancel_asked_.emit(); }

// -- an effect's parameters ---------------------------------------------------------------

ParameterPanel::ParameterPanel(StableId stable_id) : Panel(std::move(stable_id)) {
    accessible_name = "Effect parameters";
    visual_role = ControlVisualRole::card;
}

// The panel's children: add_child needs a shared owner, so after
// construction (make_control, initialize_tree_after_construction).
void ParameterPanel::initialize_control_tree() {
    const std::shared_ptr<FlexPanel> column =
        make_flex(StableId("gui-host.parameters.column"), FlexDirection::column, 10.0, panel_padding);
    (*column).dock = DockStyle::fill;
    add_child(column);
    title_ = make_heading(StableId("gui-host.parameters.title"), {});
    add_item(*column, title_, FlexPlace{.height = 22.0});
    list_ = make_control<ListBox>(StableId("gui-host.parameters.list"));
    (*list_).accessible_name = "Parameters";
    add_item(*column, list_, FlexPlace{.grow = 1.0});
    reading_ = make_note(StableId("gui-host.parameters.reading"));
    add_item(*column, reading_, FlexPlace{.height = 20.0});
    value_ = make_control<TrackBar>(StableId("gui-host.parameters.value"));
    (*value_).accessible_name = "Value";
    (*value_).show_ticks = false;
    (*value_).enabled = false;
    add_item(*column, value_, FlexPlace{.height = 32.0});
    const std::shared_ptr<FlexPanel> buttons =
        make_flex(StableId("gui-host.parameters.buttons"), FlexDirection::row, 8.0, Insets{});
    add_item(*column, buttons, FlexPlace{.height = button_height});
    add_item(*buttons, make_control<Panel>(StableId("gui-host.parameters.space")),
             FlexPlace{.height = 1.0, .grow = 1.0});
    const std::shared_ptr<Button> close = make_control<Button>(StableId("gui-host.parameters.close"), "Close");
    (*close).default_button = true;
    add_item(*buttons, close, FlexPlace{.width = 84.0, .height = button_height});

    on((*list_).selection_changed(), *this, &ParameterPanel::on_selection);
    on((*value_).scroll(), *this, &ParameterPanel::on_scroll);
    on((*value_).mouse_capture_changed(), *this, &ParameterPanel::on_capture_changed);
    on((*value_).key_down(), *this, &ParameterPanel::on_key_down);
    on((*value_).key_up(), *this, &ParameterPanel::on_key_up);
    on((*value_).focus_observed(), *this, &ParameterPanel::on_focus);
    on((*close).clicked(), *this, &ParameterPanel::on_close);
}

Size ParameterPanel::measure(Size available) {
    static_cast<void>(Panel::measure(available));
    const Size size = held_size(available);
    return size;
}

void ParameterPanel::show_effect(std::string_view name, std::string_view key, std::shared_ptr<Effect> effect) {
    key_ = std::string(key);
    effect_ = std::move(effect);
    parameters_.clear();
    if (effect_ != nullptr) {
        parameters_ = (*effect_).parameters();
    }
    (*title_).text = std::string(name);
    std::vector<std::string> names{};
    for (const EffectParameter& parameter : parameters_) {
        names.push_back(parameter.name);
    }
    (*list_).clear_selection();
    (*list_).items = std::move(names);
    if (!parameters_.empty()) {
        (*list_).select_index(0U);
    }
    show_value();
}

void ParameterPanel::close_effect() noexcept {
    end_steps();
    effect_.reset();
}

namespace {

// "Gain: -6 dB".
[[nodiscard]] std::string reading_of(const EffectParameter& parameter, double value) {
    std::string reading = parameter.name + ": " + value_text(value);
    if (!parameter.unit.empty()) {
        reading.push_back(' ');
        reading.append(parameter.unit);
    }
    return reading;
}

} // namespace

const EffectParameter* ParameterPanel::chosen() const noexcept {
    const stxlib::Optional<std::size_t> selected = (*list_).selected_index();
    if (effect_ == nullptr || !selected.present() || *selected.value() >= parameters_.size()) {
        return nullptr;
    }
    return &parameters_[*selected.value()];
}

void ParameterPanel::show_value() {
    const EffectParameter* const parameter = chosen();
    if (parameter == nullptr) {
        (*value_).enabled = false;
        (*reading_).text = parameters_.empty() ? "This effect has no parameters." : "Choose a parameter.";
        return;
    }
    const EffectParameter& shown = *parameter;
    const double value = (*effect_).parameter(shown.id);
    (*value_).set_range(shown.minimum, shown.maximum);
    (*value_).small_change = (shown.maximum - shown.minimum) / 100.0;
    (*value_).large_change = (shown.maximum - shown.minimum) / 10.0;
    (*value_).value = value;
    (*value_).enabled = true;
    (*reading_).text = reading_of(shown, value);
}

void ParameterPanel::show_refused(double asked) {
    const EffectParameter* const parameter = chosen();
    if (parameter == nullptr) {
        return;
    }
    std::string reading = reading_of(*parameter, (*effect_).parameter((*parameter).id));
    reading.append(". The effect refused " + value_text(asked));
    if (!(*parameter).unit.empty()) {
        reading.append(" " + (*parameter).unit);
    }
    reading.push_back('.');
    (*reading_).text = std::move(reading);
}

void ParameterPanel::on_selection() {
    end_steps();
    show_value();
}

void ParameterPanel::refresh() {
    if (effect_ != nullptr) {
        show_value();
    }
}

void ParameterPanel::end_steps() {
    if (stepping_) {
        stepping_ = false;
        drag_ended_.emit();
    }
}

// Only a person's input scrolls: a drag tracks the thumb and ends at its
// position; keys, the wheel and assistive technology make single steps,
// which join while they come close together.
void ParameterPanel::on_scroll(const RangeScrollEvent& scroll) {
    const EffectParameter* const parameter = chosen();
    const bool step = scroll.action == RangeAction::small_increment || scroll.action == RangeAction::small_decrement;
    if (step && parameter != nullptr) {
        const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
        const bool joins =
            stepping_ && stepping_parameter_ == (*parameter).id && (key_held_ || now - last_step_ <= step_join);
        if (!joins) {
            end_steps();
        }
        stepping_ = true;
        stepping_parameter_ = (*parameter).id;
        last_step_ = now;
        if (scroll.new_value != scroll.old_value) {
            const ValueChange change{.key = key_, .kind = ValueKind::parameter, .parameter = (*parameter).id,
                                     .after = scroll.new_value};
            value_set_.emit(change, true);
        }
        return;
    }
    end_steps();
    const bool dragging = scroll.action == RangeAction::thumb_track || scroll.action == RangeAction::thumb_position;
    if (parameter != nullptr && scroll.new_value != scroll.old_value) {
        const ValueChange change{.key = key_, .kind = ValueKind::parameter, .parameter = (*parameter).id,
                                 .after = scroll.new_value};
        value_set_.emit(change, dragging);
    }
    if (scroll.action != RangeAction::thumb_track) {
        drag_ended_.emit();
    }
}

void ParameterPanel::on_capture_changed() { drag_ended_.emit(); }

namespace {

[[nodiscard]] bool arrow_key(const KeyEventArgs& key) noexcept {
    const std::uint32_t pressed = key.physical_key;
    return pressed == PhysicalKey::left || pressed == PhysicalKey::right || pressed == PhysicalKey::up ||
           pressed == PhysicalKey::down;
}

} // namespace

void ParameterPanel::on_key_down(KeyEventArgs& key) {
    if (arrow_key(key)) {
        key_held_ = true;
    }
}

// The key's steps end with the key.
void ParameterPanel::on_key_up(KeyEventArgs& key) {
    if (arrow_key(key)) {
        key_held_ = false;
        end_steps();
    }
}

// A key let go elsewhere never comes up here.
void ParameterPanel::on_focus(bool focused) {
    if (!focused) {
        key_held_ = false;
        end_steps();
    }
}

void ParameterPanel::on_close() { close_asked_.emit(); }

} // namespace gui_forms::gui_host
