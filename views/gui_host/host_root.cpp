#include "host_root.hpp"

#include "gui_forms/components/open_file_dialog/open_file_dialog.hpp"
#include "gui_forms/components/save_file_dialog/save_file_dialog.hpp"

#include "flex_place.hpp"
#include "host_tools.hpp"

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

constexpr std::chrono::milliseconds poll_interval{50};
constexpr double level_row_height = 28.0;
// A peak this small is silence to the eye; one at full scale is clipping.
constexpr float silent_peak = 0.001F;
constexpr float clipping_peak = 1.0F;
constexpr std::string_view layout_filter = "GUI_Host layouts (*.guihost)|*.guihost|All files (*.*)|*.*";

constexpr std::string_view accept_button = "accept";
constexpr std::string_view cancel_button = "cancel";
constexpr std::string_view save_button = "save";
constexpr std::string_view discard_button = "discard";
constexpr std::string_view look_button = "look";
constexpr std::string_view remove_button = "remove";

[[nodiscard]] TaskDialogButton make_button(std::string_view id, std::string_view text) {
    TaskDialogButton button{};
    button.stable_id = std::string(id);
    button.text = std::string(text);
    return button;
}

[[nodiscard]] IndicatorLampState lamp_for(float peak) noexcept {
    if (peak >= clipping_peak) {
        return IndicatorLampState::error;
    }
    const IndicatorLampState state = peak > silent_peak ? IndicatorLampState::on : IndicatorLampState::off;
    return state;
}

// Written only when it changes: a level that stays draws nothing.
void show_lamp(IndicatorLamp& lamp, IndicatorLampState state) {
    if (lamp.state.read() != state) {
        lamp.state = state;
    }
}

// The file's name without its folder and extension.
[[nodiscard]] std::string name_of(const std::string& path) {
    const std::size_t slash = path.find_last_of("/\\");
    std::string name = slash == std::string::npos ? path : path.substr(slash + 1U);
    const std::size_t dot = name.rfind('.');
    if (dot != std::string::npos && dot > 0U) {
        name.resize(dot);
    }
    return name;
}

[[nodiscard]] std::string channels_text(std::string_view word, std::uint32_t channels) {
    std::string text(word);
    text.push_back(' ');
    text.append(std::to_string(channels));
    text.append(" ch");
    return text;
}

// The gaps heard so far: the device ran dry, or the effects were late.
[[nodiscard]] std::string late_text(const SessionReport& report) {
    std::string text = "Underflows " + std::to_string(report.counters.output_underflows);
    text.append(", late blocks ");
    text.append(std::to_string(report.late_blocks));
    return text;
}

// "12.3 ms", or "Unknown" when the system gave none.
[[nodiscard]] std::string latency_text(std::chrono::nanoseconds latency) {
    if (latency.count() <= 0) {
        return "Unknown";
    }
    const std::int64_t tenths = latency.count() / 100000;
    return std::to_string(tenths / 10) + "." + std::to_string(tenths % 10) + " ms";
}

[[nodiscard]] std::string device_text(const DeviceChoice& choice) {
    switch (choice.kind) {
    case DeviceChoiceKind::none: return "No device: silence";
    case DeviceChoiceKind::named: return choice.name;
    case DeviceChoiceKind::system_default: break;
    }
    return "System default";
}

} // namespace

// -- building -----------------------------------------------------------------------------

HostRoot::HostRoot(StableId stable_id) : Panel(std::move(stable_id)), rack_(built_in_effects()) {}

HostRoot::~HostRoot() { let_go(); }

void HostRoot::build() {
    accessible_name = "GUI_Host";
    // The children dock in the order they are added, the canvas last over
    // what is left.
    menu_ = make_control<MenuStrip>(StableId("gui-host.menu"));
    (*menu_).dock = DockStyle::top;
    (*menu_).set_items(commands_.menus());
    add_child(menu_);
    strip_ = make_control<ToolStrip>(StableId("gui-host.strip"));
    (*strip_).accessible_name = "Commands";
    (*strip_).dock = DockStyle::top;
    (*strip_).set_items(commands_.strip());
    add_child(strip_);
    banner_ = make_control<InfoBanner>(StableId("gui-host.banner"));
    (*banner_).dock = DockStyle::top;
    (*banner_).visible = false;
    add_child(banner_);
    build_status();
    build_level_row();
    canvas_ = make_control<PatchCanvas>(StableId("gui-host.patch"));
    (*canvas_).accessible_name = "Patch";
    (*canvas_).dock = DockStyle::fill;
    static_cast<void>((*canvas_).set_theme_sheet(patch_theme_sheet(), "gui-host-patch"));
    add_child(canvas_);

    layer_ = make_control<ModalLayer>(StableId("gui-host.layer"));
    audio_panel_ = make_control<AudioSettingsPanel>(StableId("gui-host.audio-panel"));
    add_panel_ = make_control<AddEffectPanel>(StableId("gui-host.add-panel"));
    parameter_panel_ = make_control<ParameterPanel>(StableId("gui-host.parameter-panel"));
}

void HostRoot::build_status() {
    status_ = make_control<StatusStrip>(StableId("gui-host.status"));
    (*status_).accessible_name = "Audio status";
    (*status_).dock = DockStyle::bottom;
    constexpr std::array<std::string_view, status_item_count> ids{
        "gui-host.status.state",  "gui-host.status.rate",    "gui-host.status.input",
        "gui-host.status.output", "gui-host.status.latency", "gui-host.status.late"};
    std::vector<ToolStripItemSpec> items{};
    for (const std::string_view id : ids) {
        items.push_back(ToolStripItemSpec{.stable_id = std::string(id), .kind = ToolStripItemKind::label});
    }
    (*status_).set_items(std::move(items));
    add_child(status_);
}

void HostRoot::build_level_row() {
    const std::shared_ptr<FlexPanel> row =
        make_flex(StableId("gui-host.levels"), FlexDirection::row, 12.0, Insets{12.0, 2.0, 12.0, 2.0});
    (*row).dock = DockStyle::bottom;
    (*row).set_requested_bounds(Rect{0.0, 0.0, 0.0, level_row_height});
    hint_ = make_control<Label>(StableId("gui-host.hint"), "Double-click the canvas to add an effect");
    add_item(*row, hint_, FlexPlace{.height = 20.0, .grow = 1.0});
    input_lamp_ = make_control<IndicatorLamp>(StableId("gui-host.input-level"), "Input");
    (*input_lamp_).accessible_name = "Input level";
    (*input_lamp_).lamp_style = IndicatorLampStyle::pinpoint;
    add_item(*row, input_lamp_, FlexPlace{.width = 72.0, .height = 20.0});
    output_lamp_ = make_control<IndicatorLamp>(StableId("gui-host.output-level"), "Output");
    (*output_lamp_).accessible_name = "Output level";
    (*output_lamp_).lamp_style = IndicatorLampStyle::pinpoint;
    add_item(*row, output_lamp_, FlexPlace{.width = 72.0, .height = 20.0});
    add_child(row);
}

void HostRoot::connect() {
    for (std::size_t index = 0U; index < host_action_count; ++index) {
        const HostAction action = static_cast<HostAction>(index);
        on((*commands_.at(action)).invoked(), *this, &HostRoot::run, action);
    }
    on((*canvas_).selection_changed(), *this, &HostRoot::update_commands);
    on((*canvas_).graph_edited(), *this, &HostRoot::on_graph_edited);
    on((*canvas_).palette_requested(), *this, &HostRoot::on_palette);
    on((*canvas_).link_refused(), *this, &HostRoot::on_link_refused);
    on((*banner_).closed(), *this, &HostRoot::clear_report);
    on((*layer_).closed(), *this, &HostRoot::on_layer_closed);
    on((*audio_panel_).apply_asked(), *this, &HostRoot::apply_audio_settings);
    on((*audio_panel_).cancel_asked(), *this, &HostRoot::close_layer);
    on((*add_panel_).add_asked(), *this, &HostRoot::add_chosen_effect);
    on((*add_panel_).search_asked(), *this, &HostRoot::toggle_search);
    on((*add_panel_).file_asked(), *this, &HostRoot::choose_effect_file);
    on((*add_panel_).cancel_asked(), *this, &HostRoot::close_layer);
    on((*parameter_panel_).close_asked(), *this, &HostRoot::close_layer);
    on((*parameter_panel_).value_set(), *this, &HostRoot::on_parameter_set);
    on((*parameter_panel_).drag_ended(), *this, &HostRoot::on_parameter_drag_ended);
    on((*timer_).tick(), *this, &HostRoot::on_tick);
}

void HostRoot::attach(Window& window) {
    window_ = &window;
    build();
    timer_ = std::make_unique<Timer>(window, poll_interval);
    connect();
    shortcuts_ = commands_.bind(window);
    show_patch(nullptr);
    mark_saved();
    after_edit();
    hold_host_tools();
    tools_held_ = true;
}

void HostRoot::show_opening() { (*canvas_).frame_all(); }

// The stream first, which runs the effects, then what listens to the window.
void HostRoot::let_go() noexcept {
    if (tools_held_) {
        tools_held_ = false;
        release_host_tools();
    }
    restart_pending_ = false;
    searching_ = false;
    session_.stop();
    shortcuts_.clear();
    timer_.reset();
    if (canvas_ != nullptr) {
        (*canvas_).detach();
    }
    if (parameter_panel_ != nullptr) {
        (*parameter_panel_).close_effect();
    }
    window_ = nullptr;
}

void HostRoot::on_detaching_from_window(SurfaceRoot& former_window) noexcept {
    let_go();
    Panel::on_detaching_from_window(former_window);
}

void HostRoot::on_dispose() noexcept {
    let_go();
    Panel::on_dispose();
}

// -- the commands -------------------------------------------------------------------------

void HostRoot::run(HostAction action) {
    // Silence is never refused.
    if (action == HostAction::start_stop && (session_.running() || restart_pending_)) {
        toggle_audio();
        return;
    }
    const bool beside_parameters = action == HostAction::undo || action == HostAction::redo;
    if (!waiting_for(beside_parameters, false).empty()) {
        return;
    }
    switch (action) {
    case HostAction::new_patch: ask_to_replace(Replacement::opening_patch); break;
    case HostAction::open: ask_to_replace(Replacement::file); break;
    case HostAction::save: static_cast<void>(save(false)); break;
    case HostAction::save_as: static_cast<void>(save(true)); break;
    case HostAction::undo: static_cast<void>(history_.undo(*this)); break;
    case HostAction::redo: static_cast<void>(history_.redo(*this)); break;
    case HostAction::add_effect: add_effect(); break;
    case HostAction::edit: edit_selection(); break;
    case HostAction::bypass: bypass_selection(); break;
    case HostAction::disconnect: disconnect_selection(); break;
    case HostAction::remove: remove_selection(); break;
    case HostAction::audio_settings: show_audio_settings(); break;
    case HostAction::start_stop: toggle_audio(); break;
    case HostAction::fit: (*canvas_).frame_all(); break;
    case HostAction::frame_selection: (*canvas_).frame_selection(); break;
    case HostAction::keyboard:
        tell("Keyboard", "On the patch: the arrows move between nodes, Enter goes to a node's ports, and L on an "
                         "output links it. F2 edits the selected node, Delete removes it, Home shows the whole patch, "
                         "Escape cancels.\n\nAnywhere: F5 starts and stops the audio, Ctrl+E adds an effect, Ctrl+B "
                         "bypasses, Ctrl+D disconnects, Ctrl+, opens Audio Settings. On a Mac, Command works for "
                         "Control.");
        break;
    case HostAction::about:
        tell("GUI_Host", "A patch of audio effects, played live from an input device to an output device. An example "
                         "of GUI.Forms' node canvas and audio.");
        break;
    default: break;
    }
}

std::vector<NodeId> HostRoot::selected_nodes() const {
    const std::span<const NodeId> selection = (*canvas_).selection();
    std::vector<NodeId> nodes(selection.begin(), selection.end());
    return nodes;
}

std::vector<NodeId> HostRoot::selected_effects() const {
    std::vector<NodeId> effects{};
    for (const NodeId node : (*canvas_).selection()) {
        const NodeRecord* const record = document_.graph().node(node);
        if (record != nullptr && (*record).kind == effect_kind) {
            effects.push_back(node);
        }
    }
    return effects;
}

void HostRoot::update_commands() {
    const bool one = (*canvas_).selection().size() == 1U;
    const bool effects = !selected_effects().empty();
    const bool cable = (*canvas_).selected_link().present();
    const bool nodes = !(*canvas_).selection().empty();
    (*commands_.at(HostAction::undo)).set_enabled(history_.undo_steps() > 0U);
    (*commands_.at(HostAction::redo)).set_enabled(history_.redo_steps() > 0U);
    (*commands_.at(HostAction::edit)).set_enabled(one);
    (*commands_.at(HostAction::bypass)).set_enabled(effects);
    (*commands_.at(HostAction::disconnect)).set_enabled(nodes || cable);
    (*commands_.at(HostAction::remove)).set_enabled(effects || cable);
    (*commands_.at(HostAction::frame_selection)).set_enabled(nodes);
    const bool sounding = session_.running() || restart_pending_;
    (*commands_.at(HostAction::start_stop)).set_text(sounding ? "Stop Audio" : "Start Audio");
}

void HostRoot::add_effect() { show_add_panel(); }

// Edit on Input or Output is Audio Settings; on a missing effect, its
// repair; on an effect, its parameters.
void HostRoot::edit_selection() {
    const std::vector<NodeId> nodes = selected_nodes();
    if (nodes.size() != 1U) {
        return;
    }
    const NodeRecord* const record = document_.graph().node(nodes.front());
    if (record == nullptr) {
        return;
    }
    if ((*record).kind != effect_kind) {
        show_audio_settings();
        return;
    }
    edit_effect(nodes.front());
}

void HostRoot::edit_effect(NodeId node) {
    const NodeRecord& record = *document_.graph().node(node);
    const std::string title = record.title;
    RackEntry& entry = rack_.hold(record.key, document_.identity(node));
    if (entry.effect == nullptr) {
        repair_key_ = record.key;
        TaskDialogPage page{};
        page.caption = "GUI_Host";
        page.heading = title + " is missing";
        page.text = entry.missing + " Its place and cables are kept, and the audio cannot start through it.";
        page.icon = TaskDialogIcon::warning;
        page.buttons = {make_button(look_button, "Look for it"), make_button(remove_button, "Remove it"),
                        make_button(cancel_button, "Keep it")};
        page.default_button = std::string(look_button);
        page.allow_cancel = true;
        ask(Question::repair, std::move(page));
        return;
    }
    if (!entry.given_up.empty()) {
        tell(title + " is out of the chain", entry.given_up + " It is not called again while the program runs, and "
                                                              "the sound passes it by. Restart the program to try it "
                                                              "again.");
        return;
    }
    const std::string waiting = values_refused();
    if (!waiting.empty()) {
        report(NoticeSeverity::warning, title + " cannot be opened now", waiting);
        return;
    }
    show_parameters(title, record.key, entry);
}

void HostRoot::show_parameters(const std::string& title, const std::string& key, const RackEntry& entry) {
    (*parameter_panel_).show_effect(title, key, entry.effect);
    show_layer(parameter_panel_, title + " parameters");
}

// Bypass on when any of them plays, off when all are bypassed.
void HostRoot::bypass_selection() {
    const std::vector<NodeId> nodes = selected_effects();
    bool any_active = false;
    for (const NodeId node : nodes) {
        const RackEntry* const entry = rack_.find((*document_.graph().node(node)).key);
        any_active = any_active || (entry != nullptr && !(*entry).bypassed);
    }
    std::vector<ValueChange> changes{};
    for (const NodeId node : nodes) {
        changes.push_back(ValueChange{.key = (*document_.graph().node(node)).key, .kind = ValueKind::bypass,
                                      .after = any_active ? 1.0 : 0.0});
    }
    history_.record(document_.graph(), set_values(*this, std::move(changes)).made);
    update_commands();
}

// The parameter panel's control: a drag's movements are one step.
void HostRoot::on_parameter_set(const ValueChange& change, bool dragging) {
    ValuesSet set = set_values(*this, std::vector<ValueChange>{change});
    history_.record(document_.graph(), std::move(set.made), dragging);
    // A value the effect did not take shows the one it holds, and says so.
    (*parameter_panel_).refresh();
    if (!set.refused.empty()) {
        (*parameter_panel_).show_refused(change.after);
    }
    update_commands();
}

void HostRoot::on_parameter_drag_ended() { history_.end_drag(); }

void HostRoot::bypass_set(const RackEntry& entry) {
    static_cast<void>(session_.set_bypassed(entry.instance, entry.bypassed));
    refresh_notes();
    update_title();
}

// -- the tools ----------------------------------------------------------------------------

// The one guard of edits, by hand and by the tools: what a person would find
// in the way, in the window's own words. The parameter panel is in the way
// unless `beside_parameters`; a gesture on the canvas unless
// `gesture_allowed`, for a request the gesture itself makes.
std::string HostRoot::waiting_for(bool beside_parameters, bool gesture_allowed) const {
    if (window_ == nullptr) {
        return "The GUI Host window is closing.";
    }
    if (file_dialog_) {
        return "A file dialog of GUI Host is open.";
    }
    if (dialog_ != nullptr && (*dialog_).shown()) {
        return "GUI Host is asking a question in its window.";
    }
    const bool layered = layer_ != nullptr && (*layer_).is_shown();
    if (layered && !(beside_parameters && (*layer_).content() == parameter_panel_)) {
        return "A panel is open in the GUI Host window.";
    }
    if (!gesture_allowed && (*canvas_).gesture() != NodeCanvasGesture::none) {
        return "Someone is dragging on the patch.";
    }
    return std::string{};
}

// The tools edit beside the parameter panel, as Undo does; the panel follows.
std::string HostRoot::edits_refused() const { return waiting_for(true, false); }

std::string HostRoot::values_refused() const {
    if (session_.answering()) {
        return std::string{};
    }
    return "The effects are not answering. If that lasts, the one that hangs is taken out of the chain.";
}

// What a command's end does after a change to the graph.
void HostRoot::patch_edited(bool removed) {
    if (removed) {
        (*canvas_).clear_selection();
    }
    (*canvas_).refresh();
    after_edit();
}

void HostRoot::settings_changed() {
    (*parameter_panel_).refresh();
    update_title();
}

std::string_view HostRoot::audio_state() const noexcept {
    if (session_.running()) {
        return "playing";
    }
    if (restart_pending_) {
        return "restarting";
    }
    return "stopped";
}

void HostRoot::disconnect_selection() {
    const stxlib::Optional<LinkId> link = (*canvas_).selected_link();
    const std::vector<NodeId> nodes = selected_nodes();
    if (link.present()) {
        static_cast<void>(document_.disconnect(*link.value()));
        (*canvas_).clear_selection();
    } else {
        static_cast<void>(document_.disconnect(nodes));
    }
    (*canvas_).refresh();
    graph_edited_by_hand();
}

void HostRoot::remove_selection() {
    if ((*canvas_).selected_link().present()) {
        disconnect_selection();
        return;
    }
    const std::vector<NodeId> effects = selected_effects();
    (*canvas_).clear_selection();
    static_cast<void>(document_.remove_effects(effects));
    (*canvas_).refresh();
    graph_edited_by_hand();
}

// -- the patch ----------------------------------------------------------------------------

// The canvas's own gestures. Its undo and redo are not called: the list's
// are (run), and they form no step.
void HostRoot::on_graph_edited(const NodeGraphEdited& edited) {
    static_cast<void>(edited);
    graph_edited_by_hand();
}

void HostRoot::graph_edited_by_hand() {
    history_.record(document_.graph(), std::vector<ValueChange>{});
    after_edit();
}

// After every change to the graph: each effect node has its copy; then the
// audio, the notes and the commands follow.
void HostRoot::after_edit() {
    hold_effects(document_, rack_);
    follow_parameters();
    (*hint_).visible = document_.effect_count() == 0U;
    follow_route();
    refresh_notes();
    update_commands();
    update_title();
    show_status();
}

// The parameter panel, open beside an edit or an undo, shows its copy again,
// or closes when the node or its copy is gone.
void HostRoot::follow_parameters() {
    if (layer_ == nullptr || !(*layer_).is_shown() || (*layer_).content() != parameter_panel_) {
        return;
    }
    const std::string_view key = (*parameter_panel_).key();
    const NodeRecord* const record = document_.graph().node(document_.graph().find_node(key));
    const RackEntry* const entry = record != nullptr ? rack_.find(key) : nullptr;
    if (entry == nullptr || (*entry).effect.get() != (*parameter_panel_).effect() || !(*entry).given_up.empty()) {
        close_layer();
        return;
    }
    (*parameter_panel_).refresh();
}

NodeNote HostRoot::effect_note(const RackEntry& entry) const {
    if (entry.effect == nullptr) {
        return NodeNote{NodeNoteKind::missing, "Missing: " + entry.missing};
    }
    if (!entry.given_up.empty()) {
        return NodeNote{NodeNoteKind::failed, entry.given_up};
    }
    if (entry.failed) {
        return NodeNote{NodeNoteKind::failed, "Failed, and stopped the audio"};
    }
    if (entry.bypassed) {
        return NodeNote{NodeNoteKind::bypassed, "Bypassed"};
    }
    return NodeNote{NodeNoteKind::plain, "Stereo"};
}

void HostRoot::refresh_notes() {
    (*canvas_).clear_notes();
    (*canvas_).set_note(input_key, NodeNote{NodeNoteKind::plain, device_text(session_.settings().input)});
    (*canvas_).set_note(output_key, NodeNote{NodeNoteKind::plain, device_text(session_.settings().output)});
    for (const NodeRecord& node : document_.graph().node_slots()) {
        const RackEntry* const entry = node.live && node.kind == effect_kind ? rack_.find(node.key) : nullptr;
        if (entry != nullptr) {
            (*canvas_).set_note(node.key, effect_note(*entry));
        }
    }
}

void HostRoot::on_palette(const NodePaletteRequest& request) {
    if (!waiting_for(false, true).empty()) {
        return;
    }
    add_at_.set(request.world);
    add_from_ = request.from;
    static_cast<void>((*commands_.at(HostAction::add_effect)).execute("gui-host.patch"));
}

void HostRoot::on_link_refused(const LinkRefused& refused) {
    report(NoticeSeverity::warning, "That cable does not fit", std::string(link_refusal_text(refused.reason)));
}

// -- the layout file ----------------------------------------------------------------------

// Unsaved while what a file would keep differs from what was saved or
// opened, so undoing back to it is saved again.
bool HostRoot::changed() {
    const bool unsaved = document_.content_text(settings_of(document_, rack_)) != saved_content_;
    return unsaved;
}

void HostRoot::mark_saved() { saved_content_ = document_.content_text(settings_of(document_, rack_)); }

void HostRoot::update_title() {
    if (window_ != nullptr) {
        (*window_).text = layout_name_ + (changed() ? " *" : "") + "  \xE2\x80\x94  GUI_Host";
    }
}

void HostRoot::ask_to_replace(Replacement replacement) {
    if (!changed()) {
        replace_patch(replacement);
        return;
    }
    replacement_ = replacement;
    TaskDialogPage page{};
    page.caption = "GUI_Host";
    page.heading = "Save the layout of \xE2\x80\x9C" + layout_name_ + "\xE2\x80\x9D first?";
    page.text = "Its changes are lost if you do not. A layout keeps the nodes, the cables and the effects' "
                "settings, never sound or devices.";
    page.icon = TaskDialogIcon::warning;
    page.buttons = {make_button(save_button, "Save"), make_button(discard_button, "Don't save"),
                    make_button(cancel_button, "Cancel")};
    page.default_button = std::string(save_button);
    page.allow_cancel = true;
    ask(Question::unsaved, std::move(page));
}

void HostRoot::replace_patch(Replacement replacement) {
    if (replacement == Replacement::file) {
        open_file();
        return;
    }
    if (replacement != Replacement::opening_patch) {
        return;
    }
    clear_report();
    end_audio();
    (*canvas_).detach();
    static_cast<void>(document_.reset());
    history_.clear(document_.graph());
    rack_.clear();
    layout_path_.clear();
    layout_name_ = "Untitled";
    mark_saved();
    show_patch(nullptr);
    after_edit();
    (*canvas_).frame_all();
}

// The file is read and checked whole first; only then does anything change.
void HostRoot::open_file() {
    const std::shared_ptr<Control> kept = shared_from_this();
    OpenFileDialog dialog{};
    dialog.title = "Open layout";
    dialog.filter = std::string(layout_filter);
    file_dialog_ = true;
    const DialogResult result = dialog.show_dialog(*window_);
    file_dialog_ = false;
    if (window_ == nullptr) {
        return;
    }
    if (result != DialogResult::ok || dialog.file_names().empty()) {
        if (result == DialogResult::none) {
            report(NoticeSeverity::error, "The file dialog did not open", "This system did not show it.");
        }
        return;
    }
    const std::string path = dialog.file_names().front();
    const LayoutBytes file = read_layout_file(path);
    if (file.bytes() == nullptr) {
        report(NoticeSeverity::error, "The layout was not opened", std::string(file.reason()));
        return;
    }
    const LayoutCheck check = check_layout(*file.bytes());
    if (check.layout() == nullptr) {
        report(NoticeSeverity::error, "The layout was not opened", std::string(check.reason()));
        return;
    }
    const CheckedLayout& layout = *check.layout();
    clear_report();
    end_audio();
    (*canvas_).detach();
    if (!document_.adopt(layout)) {
        show_patch(nullptr);
        report(NoticeSeverity::error, "The layout was not opened", "The patch is being edited.");
        return;
    }
    history_.clear(document_.graph());
    rack_.clear();
    layout_path_ = path;
    layout_name_ = name_of(path);
    show_patch(&layout.view);
    after_edit();
    // Before any sound: every copy takes what the file kept. What was not
    // restored leaves the patch unsaved, as it now differs from its file. A
    // file of version 1 kept no settings: its effects start at their
    // defaults, saved, as they always did.
    const std::string unrestored = restore_settings(document_, rack_, layout.settings);
    if (unrestored.empty()) {
        mark_saved();
    } else {
        saved_content_ = document_.content_text(layout.settings);
    }
    refresh_notes();
    update_title();
    std::size_t missing = 0U;
    for (const NodeRecord& node : document_.graph().node_slots()) {
        const RackEntry* const entry = node.live ? rack_.find(node.key) : nullptr;
        if (entry != nullptr && (*entry).effect == nullptr) {
            ++missing;
        }
    }
    if (missing > 0U) {
        report(NoticeSeverity::warning, "Some effects are missing",
               std::to_string(missing) + " of this layout's effects are not found yet; their settings are kept. " +
                   (unrestored.empty() ? std::string("Edit one to look for it.") : unrestored));
    } else if (!unrestored.empty()) {
        report(NoticeSeverity::warning, "Some settings were not restored", unrestored);
    }
}

// Gives the canvas the document, afresh: what it remembered of the patch
// before names nothing in this one.
void HostRoot::show_patch(const SceneViewTransform* view) {
    (*canvas_).detach();
    (*canvas_).clear_notes();
    PatchCommands commands{};
    commands.edit = commands_.at(HostAction::edit);
    commands.remove = commands_.at(HostAction::remove);
    commands.undo = commands_.at(HostAction::undo);
    commands.redo = commands_.at(HostAction::redo);
    commands.fit = commands_.at(HostAction::fit);
    (*canvas_).attach(document_, std::move(commands));
    if (view != nullptr) {
        static_cast<void>((*canvas_).set_view(*view));
    }
}

bool HostRoot::save(bool ask_where) {
    const std::shared_ptr<Control> kept = shared_from_this();
    std::string path = layout_path_;
    if (ask_where || path.empty()) {
        SaveFileDialog dialog{};
        dialog.title = "Save layout (nodes, cables and effect settings; not sound or devices)";
        dialog.filter = std::string(layout_filter);
        dialog.default_ext = "guihost";
        dialog.file_name = layout_name_ + ".guihost";
        file_dialog_ = true;
        const DialogResult result = dialog.show_dialog(*window_);
        file_dialog_ = false;
        if (window_ == nullptr) {
            return false;
        }
        if (result != DialogResult::ok || dialog.file_names().empty()) {
            if (result == DialogResult::none) {
                report(NoticeSeverity::error, "The file dialog did not open", "This system did not show it.");
            }
            return false;
        }
        path = dialog.file_names().front();
    }
    const Outcome written =
        write_layout_file(path, document_.layout_text((*canvas_).view(), settings_of(document_, rack_)));
    if (!written.succeeded()) {
        report(NoticeSeverity::error, "The layout was not saved", std::string(written.reason()));
        return false;
    }
    layout_path_ = path;
    layout_name_ = name_of(path);
    mark_saved();
    update_title();
    return true;
}

// -- the audio ----------------------------------------------------------------------------

std::vector<std::string> HostRoot::route_keys() const {
    std::vector<std::string> keys{};
    const Chain chain = document_.chain();
    if (chain.effects() == nullptr) {
        // No key is empty, so a broken route equals no whole one.
        keys.emplace_back();
        return keys;
    }
    for (const NodeId node : *chain.effects()) {
        keys.push_back((*document_.graph().node(node)).key);
    }
    return keys;
}

Outcome HostRoot::chain_steps(std::vector<PlanStep>& steps) {
    const Chain chain = document_.chain();
    if (chain.effects() == nullptr) {
        return Outcome::refused(std::string(chain.reason()));
    }
    for (const NodeId node : *chain.effects()) {
        const NodeRecord& record = *document_.graph().node(node);
        const RackEntry& entry = rack_.hold(record.key, document_.identity(node));
        if (entry.effect == nullptr) {
            return Outcome::refused(record.title + " is missing, and the sound is not sent round it. Edit it to look "
                                                   "for it, or remove it and link its neighbours.");
        }
        // An effect that was given up is passed by, as its node says.
        if (!entry.given_up.empty()) {
            continue;
        }
        steps.push_back(PlanStep{entry.instance, entry.effect, entry.bypassed});
    }
    return Outcome::done();
}

void HostRoot::toggle_audio() {
    if (session_.running() || restart_pending_) {
        clear_report();
        end_audio();
        show_status();
        update_commands();
        return;
    }
    begin_audio();
}

// Asked for by a person: a microphone heard through speakers can howl, so
// that is said before the first sound.
void HostRoot::begin_audio() {
    if (session_.settings().input.kind == DeviceChoiceKind::none || feedback_accepted_) {
        start_now();
        return;
    }
    TaskDialogPage page{};
    page.caption = "GUI_Host";
    page.heading = "The input will be heard at the output";
    page.text = "If the input is a microphone near speakers, it can feed back into a loud howl. Use headphones, or "
                "turn the volume down first. F5 stops the audio at any time.";
    page.icon = TaskDialogIcon::warning;
    page.buttons = {make_button(accept_button, "Start"), make_button(cancel_button, "Cancel")};
    page.default_button = std::string(cancel_button);
    page.allow_cancel = true;
    ask(Question::feedback, std::move(page));
}

void HostRoot::start_now() {
    restart_pending_ = false;
    std::vector<PlanStep> steps{};
    Outcome started = chain_steps(steps);
    if (started.succeeded()) {
        const std::vector<PlanStep> again = steps;
        started = session_.start(std::move(steps));
        if (!started.succeeded() && fallback_.present()) {
            // New settings that do not start: back to those that did.
            std::string reason(started.reason());
            static_cast<void>(session_.adopt(*fallback_.value()));
            const Outcome recovered = session_.start(again);
            started = Outcome::refused(reason + (recovered.succeeded()
                                                     ? " The audio runs on with the settings from before."
                                                     : " The settings from before did not start either: " +
                                                           std::string(recovered.reason())));
        }
    }
    fallback_.reset();
    if (session_.running()) {
        for (const NodeRecord& node : document_.graph().node_slots()) {
            RackEntry* const entry = node.live ? rack_.find(node.key) : nullptr;
            if (entry != nullptr) {
                (*entry).failed = false;
            }
        }
        running_route_ = route_keys();
    }
    const std::string loss = settle_given_up();
    if (!loss.empty()) {
        report(NoticeSeverity::error, "An effect did not stop", loss);
    } else if (started.succeeded()) {
        clear_report();
    } else {
        report(NoticeSeverity::error, session_.running() ? "The new settings did not start" : "The audio is stopped",
               std::string(started.reason()));
    }
    run_timer();
    refresh_notes();
    show_status();
    update_commands();
}

std::string HostRoot::settle_given_up() {
    const stxlib::Optional<GivenUp> given_up = session_.take_given_up();
    if (!given_up.present()) {
        return std::string{};
    }
    const GivenUp& loss = *given_up.value();
    rack_.mark_given_up(loss.instance, loss.reason);
    std::string sentence = "The thread the effects run on was given up. " + loss.reason;
    for (const NodeRecord& node : document_.graph().node_slots()) {
        const RackEntry* const entry = node.live ? rack_.find(node.key) : nullptr;
        if (entry != nullptr && loss.instance != 0U && (*entry).instance == loss.instance) {
            sentence = node.title + " was taken out of the chain. " + loss.reason +
                       " Start the audio again to play without it.";
        }
    }
    refresh_notes();
    return sentence;
}

bool HostRoot::stop_session() {
    session_.stop();
    const std::string loss = settle_given_up();
    if (!loss.empty()) {
        report(NoticeSeverity::error, "An effect did not stop", loss);
    }
    return loss.empty();
}

void HostRoot::end_audio() { static_cast<void>(stop_audio()); }

bool HostRoot::stop_audio() {
    restart_pending_ = false;
    fallback_.reset();
    const bool whole = stop_session();
    running_route_.clear();
    show_levels(SessionReport{});
    return whole;
}

// An edit that changes what is heard stops the sound at once. The new route
// starts from the timer, once the gesture that is making it has ended.
void HostRoot::follow_route() {
    if (!session_.running() || route_keys() == running_route_) {
        return;
    }
    stop_to_restart();
    run_timer();
}

// No sound starts by itself after an effect was given up.
void HostRoot::stop_to_restart() {
    restart_pending_ = stop_session();
    running_route_.clear();
    show_levels(SessionReport{});
}

// Lets the effects that play show what they gave out. One that asks to be
// prepared again gets it: the sound stops, and the timer starts it.
void HostRoot::attend_effects() {
    const Chain chain = document_.chain();
    if (chain.effects() == nullptr) {
        return;
    }
    bool restart = false;
    for (const NodeId node : *chain.effects()) {
        const RackEntry* const entry = rack_.find((*document_.graph().node(node)).key);
        const bool playing = entry != nullptr && (*entry).effect != nullptr && (*entry).given_up.empty();
        if (playing && (*(*entry).effect).attend()) {
            restart = true;
        }
    }
    if (restart) {
        stop_to_restart();
    }
}

void HostRoot::on_tick() {
    if (searching_) {
        search_step();
    }
    if (restart_pending_ && (*canvas_).gesture() == NodeCanvasGesture::none) {
        start_now();
    }
    if (session_.running()) {
        const SessionReport polled = session_.poll();
        show_levels(polled);
        if (!polled.ended.empty()) {
            running_route_.clear();
            RackEntry* const culprit = rack_.find_instance(polled.plan.fault_instance);
            if (culprit != nullptr) {
                (*culprit).failed = true;
            }
            show_levels(SessionReport{});
            refresh_notes();
            update_commands();
            const std::string loss = settle_given_up();
            report(NoticeSeverity::error, "The audio stopped", loss.empty() ? polled.ended : loss);
        }
        const bool settings_shown = (*layer_).content() == audio_panel_;
        if (settings_shown) {
            (*audio_panel_).show_stream(stream_text(polled));
        }
        set_status(StatusItem::late, late_text(polled));
        if (session_.running() && polled.progressed) {
            attend_effects();
        }
        if (session_.running()) {
            set_status(StatusItem::rate, rate_text(polled.facts.output_rate));
            set_status(StatusItem::latency, "Lag " + std::to_string(polled.latency_frames) + " frames");
        } else {
            show_status();
        }
    }
    run_timer();
}

// The timer runs only while there is something to follow.
void HostRoot::run_timer() {
    if (timer_ == nullptr) {
        return;
    }
    const bool wanted = session_.running() || restart_pending_ || searching_;
    if (wanted && !(*timer_).enabled()) {
        (*timer_).start();
    } else if (!wanted && (*timer_).enabled()) {
        (*timer_).stop();
    }
}

void HostRoot::show_levels(const SessionReport& report) {
    if (input_lamp_ == nullptr || output_lamp_ == nullptr) {
        return;
    }
    show_lamp(*input_lamp_, lamp_for(report.plan.input_peak));
    show_lamp(*output_lamp_, lamp_for(report.plan.output_peak));
}

void HostRoot::set_status(StatusItem item, std::string text) {
    const std::size_t index = static_cast<std::size_t>(item);
    if (status_texts_[index] == text) {
        return;
    }
    status_texts_[index] = text;
    (*status_).set_item_text((*status_).items()[index].stable_id, std::move(text));
}

void HostRoot::show_status() {
    const AudioSettings& settings = session_.settings();
    const bool running = session_.running();
    set_status(StatusItem::state, running ? "Running" : "Stopped");
    if (!running) {
        set_status(StatusItem::rate, rate_text(settings.rate));
    }
    const bool heard = settings.input.kind != DeviceChoiceKind::none;
    set_status(StatusItem::input, heard ? channels_text("Input", bus_channels) : std::string("No input"));
    set_status(StatusItem::output, channels_text("Output", bus_channels));
    if (!running) {
        set_status(StatusItem::latency, std::string{});
        if (status_texts_[static_cast<std::size_t>(StatusItem::late)].empty()) {
            set_status(StatusItem::late, late_text(SessionReport{}));
        }
    }
}

std::string HostRoot::stream_text(const SessionReport& report) const {
    if (!session_.running()) {
        return "The audio is stopped. What the devices really give is shown here while it runs.";
    }
    const AudioStreamFacts& facts = report.facts;
    std::string text = "Running on ";
    text.append(audio_backend_name(facts.backend));
    text.append(".\nOutput: ");
    text.append(rate_text(facts.output_rate) + ", " + std::to_string(facts.output_channels) + " ch, latency " +
                latency_text(facts.output_latency) + ".");
    if (facts.input_channels > 0U) {
        text.append("\nInput: ");
        text.append(rate_text(facts.input_rate) + ", " + std::to_string(facts.input_channels) + " ch, latency " +
                    latency_text(facts.input_latency) + ".");
    }
    text.append("\nThe effects' thread adds " + std::to_string(report.latency_frames) + " frames, the effects' own lag "
                "included.");
    text.append("\nUnderflows: output " + std::to_string(report.counters.output_underflows) + ", input " +
                std::to_string(report.counters.input_underflows) + ". Input overflows: " +
                std::to_string(report.counters.input_overflows) + ".");
    return text;
}

void HostRoot::show_audio_settings() {
    // While the audio runs, the timer's next tick fills the stream's facts in.
    (*audio_panel_).show_settings(session_.settings(),
                                  session_.running() ? std::string{} : stream_text(SessionReport{}));
    show_layer(audio_panel_, "Audio Settings");
}

// What cannot be used is refused while the audio plays on. Then the audio
// stops, takes the new settings and starts again if it was running and
// stopped whole; if they do not start, it goes back to the ones before.
void HostRoot::apply_audio_settings() {
    const AudioSettings wanted = (*audio_panel_).edited();
    const Outcome usable = session_.check(wanted);
    if (!usable.succeeded()) {
        (*audio_panel_).show_problem(usable.reason());
        return;
    }
    const AudioSettings before = session_.settings();
    bool starts_again = session_.running() || restart_pending_;
    const bool same_devices = wanted.input == before.input && wanted.output == before.output;
    starts_again = stop_audio() && starts_again;
    const Outcome adopted = session_.adopt(wanted);
    if (!adopted.succeeded()) {
        (*audio_panel_).show_problem(adopted.reason());
        return;
    }
    feedback_accepted_ = feedback_accepted_ && same_devices;
    close_layer();
    refresh_notes();
    show_status();
    update_commands();
    if (starts_again) {
        fallback_.set(before);
        begin_audio();
    }
}

// -- the panels and dialogs ---------------------------------------------------------------

void HostRoot::show_layer(const std::shared_ptr<Panel>& panel, std::string_view name) {
    (*layer_).accessible_name = std::string(name);
    static_cast<void>((*layer_).show(canvas_, panel));
}

void HostRoot::close_layer() { static_cast<void>((*layer_).close(DialogResult::cancel)); }

void HostRoot::on_layer_closed() {
    searching_ = false;
    add_at_.reset();
    add_from_.reset();
    (*parameter_panel_).close_effect();
    run_timer();
}

void HostRoot::show_add_panel() {
    (*add_panel_).show_effects(rack_.catalogue().effects());
    (*add_panel_).show_searching(false);
    (*add_panel_).show_status("Looking for effects reads the description of each plug-in installed on this "
                              "system; none of their code runs.");
    show_layer(add_panel_, "Add effect");
}

void HostRoot::add_chosen_effect() {
    const EffectDescription* const chosen = (*add_panel_).chosen();
    if (chosen == nullptr) {
        return;
    }
    const EffectDescription description = *chosen;
    const Rect seen = (*canvas_).client_rectangle();
    WorldPoint at = (*canvas_).view().to_world(Point{seen.width / 2.0, seen.height / 2.0});
    if (add_at_.present()) {
        at = *add_at_.value();
    }
    const stxlib::Optional<PortRef> from = add_from_;
    close_layer();
    NodeId added{};
    const Outcome outcome = document_.add_effect(description, at, from, added);
    if (!outcome.succeeded()) {
        report(NoticeSeverity::error, "The effect was not added", std::string(outcome.reason()));
        return;
    }
    (*canvas_).refresh();
    graph_edited_by_hand();
    (*canvas_).select_only(added);
}

void HostRoot::toggle_search() {
    searching_ = !searching_;
    if (searching_) {
        rack_.catalogue().begin_search();
        (*add_panel_).show_status("Looking\xE2\x80\xA6");
    } else {
        (*add_panel_).show_status("Stopped looking.");
    }
    (*add_panel_).show_searching(searching_);
    run_timer();
}

// One plug-in a tick, so the window answers between them.
void HostRoot::search_step() {
    const SearchStep step = rack_.catalogue().search_next();
    if (!step.finished) {
        (*add_panel_).show_status(step.look.problem.empty() ? "Looked at " + step.look.looked_at + "."
                                                            : step.look.problem);
        return;
    }
    searching_ = false;
    (*add_panel_).show_status(rack_.catalogue().search_summary());
    (*add_panel_).show_effects(rack_.catalogue().effects());
    (*add_panel_).show_searching(false);
    for (const NodeRecord& node : document_.graph().node_slots()) {
        if (node.live && node.kind == effect_kind) {
            const NodeId id = document_.graph().find_node(node.key);
            static_cast<void>(rack_.repair(node.key, document_.identity(id)));
        }
    }
    refresh_notes();
}

void HostRoot::choose_effect_file() {
    if (rack_.catalogue().file_filter().empty()) {
        (*add_panel_).show_status("This build of GUI Host reads no plug-in files: it has only its built-in effects.");
        return;
    }
    const std::shared_ptr<Control> kept = shared_from_this();
    OpenFileDialog dialog{};
    dialog.title = "Choose a plug-in";
    dialog.filter = rack_.catalogue().file_filter();
    file_dialog_ = true;
    const DialogResult result = dialog.show_dialog(*window_);
    file_dialog_ = false;
    if (window_ == nullptr || result != DialogResult::ok || dialog.file_names().empty()) {
        return;
    }
    const Look added = rack_.catalogue().add_file(dialog.file_names().front());
    (*add_panel_).show_effects(rack_.catalogue().effects());
    (*add_panel_).show_status(added.refused == RefusalKind::none ? "The plug-in's effects are in the list."
                                                                 : added.problem);
}

void HostRoot::ask(Question question, TaskDialogPage page) {
    closed_dialog_ = std::move(dialog_);
    dialog_ = make_control<TaskDialog>(StableId("gui-host.dialog"));
    (*dialog_).set_page(std::move(page));
    on((*dialog_).closed(), *this, &HostRoot::on_answer);
    question_ = question;
    if (!(*dialog_).show(canvas_)) {
        question_ = Question::none;
        report(NoticeSeverity::error, "A question could not be shown", "Nothing was changed.");
    }
}

void HostRoot::tell(std::string heading, std::string text) {
    TaskDialogPage page{};
    page.caption = "GUI_Host";
    page.heading = std::move(heading);
    page.text = std::move(text);
    page.icon = TaskDialogIcon::information;
    page.allow_cancel = true;
    ask(Question::notice, std::move(page));
}

void HostRoot::on_answer(const TaskDialogResult& result) {
    const Question asked = question_;
    question_ = Question::none;
    if (window_ == nullptr) {
        return;
    }
    const std::string button(result.button_id.view());
    switch (asked) {
    case Question::feedback:
        if (button == accept_button) {
            feedback_accepted_ = true;
            start_now();
        } else {
            fallback_.reset();
        }
        break;
    case Question::unsaved: {
        const Replacement replacement = replacement_;
        replacement_ = Replacement::none;
        if (button == discard_button || (button == save_button && save(false))) {
            replace_patch(replacement);
        }
        break;
    }
    case Question::repair: repair_answered(button); break;
    default: break;
    }
}

void HostRoot::repair_answered(std::string_view button) {
    const NodeId node = document_.graph().find_node(repair_key_);
    const NodeRecord* const record = document_.graph().node(node);
    if (record == nullptr) {
        return;
    }
    if (button == remove_button) {
        (*canvas_).select_only(node);
        remove_selection();
        return;
    }
    if (button != look_button) {
        return;
    }
    if (rack_.repair((*record).key, document_.identity(node))) {
        refresh_notes();
        return;
    }
    if (rack_.catalogue().file_filter().empty()) {
        report(NoticeSeverity::warning, (*record).title + " is still missing",
               std::string((*rack_.find(repair_key_)).missing));
        return;
    }
    show_add_panel();
    toggle_search();
}

void HostRoot::report(NoticeSeverity severity, std::string title, std::string message) {
    (*banner_).severity = severity;
    (*banner_).title = std::move(title);
    (*banner_).message = std::move(message);
    (*banner_).visible = true;
}

void HostRoot::clear_report() { (*banner_).visible = false; }

} // namespace gui_forms::gui_host
