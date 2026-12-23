#pragma once

#include "gui_forms/application/application.hpp"
#include "gui_forms/basic_controls.hpp"
#include "gui_forms/components/timer/timer.hpp"
#include "gui_forms/controls/indicator_lamp.hpp"
#include "gui_forms/controls/info_banner.hpp"
#include "gui_forms/controls/label.hpp"
#include "gui_forms/controls/menu_strip.hpp"
#include "gui_forms/controls/modal_layer.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/controls/status_strip.hpp"
#include "gui_forms/controls/task_dialog.hpp"
#include "gui_forms/controls/tool_strip.hpp"
#include "gui_forms/window.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <stxlib/optional.hpp>

#include "audio_session.hpp"
#include "audio_settings_panel.hpp"
#include "effect_panels.hpp"
#include "effect_rack.hpp"
#include "host_commands.hpp"
#include "patch_canvas.hpp"
#include "patch_document.hpp"
#include "patch_history.hpp"
#include "patch_tools.hpp"

// The window's whole content and what its commands do, and the patch its
// MCP tools act on (host_tools.hpp). UI thread.
namespace gui_forms::gui_host {

class HostRoot final : public Panel, public PatchToolHost {
public:
    explicit HostRoot(StableId stable_id);
    ~HostRoot() override;
    HostRoot(const HostRoot&) = delete;
    HostRoot& operator=(const HostRoot&) = delete;

    // Once, after the window that has this root is made.
    void attach(Window& window);
    // Shows the whole patch; once the window has laid out.
    void show_opening();

    // -- what the tools act on (patch_tools.hpp)
    [[nodiscard]] PatchDocument& tool_document() noexcept override { return document_; }
    [[nodiscard]] EffectRack& tool_rack() noexcept override { return rack_; }
    [[nodiscard]] PatchHistory& tool_history() noexcept override { return history_; }
    [[nodiscard]] std::string edits_refused() const override;
    [[nodiscard]] std::string values_refused() const override;
    void patch_edited(bool removed) override;
    void bypass_set(const RackEntry& entry) override;
    void settings_changed() override;
    [[nodiscard]] std::string_view audio_state() const noexcept override;

protected:
    void on_detaching_from_window(SurfaceRoot& former_window) noexcept override;
    void on_dispose() noexcept override;

private:
    // What the task dialog on show is asking.
    enum class Question : std::uint8_t { none, notice, feedback, unsaved, repair };
    // What replaces the patch once its changes are dealt with.
    enum class Replacement : std::uint8_t { none, opening_patch, file };
    // The status line's items, in order.
    enum class StatusItem : std::uint8_t { state, rate, input, output, latency, late, count };
    static constexpr std::size_t status_item_count = static_cast<std::size_t>(StatusItem::count);

    // -- building
    void build();
    void build_status();
    void build_level_row();
    void connect();

    // -- the commands
    void run(HostAction action);
    void update_commands();
    void walk_history(bool back);
    void add_effect();
    void edit_selection();
    void edit_effect(NodeId node);
    void show_parameters(const std::string& title, const std::string& key, const RackEntry& entry);
    void bypass_selection();
    void disconnect_selection();
    void remove_selection();
    [[nodiscard]] std::vector<NodeId> selected_nodes() const;
    [[nodiscard]] std::vector<NodeId> selected_effects() const;

    // -- the patch
    void after_edit();
    void follow_parameters();
    void refresh_notes();
    [[nodiscard]] NodeNote effect_note(const RackEntry& entry) const;
    void on_graph_edited(const NodeGraphEdited& edited);
    // A hand's change to the graph: its step goes in the undo list, then
    // what every edit's end does.
    void graph_edited_by_hand();
    void on_parameter_set(const ValueChange& change, bool dragging);
    void on_parameter_drag_ended();
    void on_palette(const NodePaletteRequest& request);
    void on_link_refused(const LinkRefused& refused);

    // -- the layout file
    [[nodiscard]] bool changed();
    // The patch as it is now is what a file holds, with these settings.
    void mark_saved(std::vector<EffectSettings> settings);
    void ask_to_replace(Replacement replacement);
    void replace_patch(Replacement replacement);
    void open_file();
    bool save(bool ask_where);
    void show_patch(const SceneViewTransform* view);
    void update_title();

    // -- the audio
    // The plan's steps from the patch, or why it cannot sound.
    [[nodiscard]] Outcome chain_steps(std::vector<PlanStep>& steps);
    [[nodiscard]] std::vector<std::string> route_keys() const;
    void toggle_audio();
    void begin_audio();
    void start_now();
    bool stop_audio();
    // Stops for good, not to start again at once.
    void end_audio();
    // Stops the sound and has the timer start it again.
    void stop_to_restart();
    void follow_route();
    void show_audio_settings();
    void apply_audio_settings();
    [[nodiscard]] std::string stream_text(const SessionReport& report) const;
    void show_levels(const SessionReport& report);
    void show_status();
    // Marks the effect a stop had to give up, if one was. Returns the
    // sentence that says so, or an empty one.
    [[nodiscard]] std::string settle_given_up();
    // Each returns whether the effects all stopped: false when one had to be
    // given up, which is then on show.
    bool stop_session();
    void set_status(StatusItem item, std::string text);
    void on_tick();
    void run_timer();

    // -- the panels and dialogs
    [[nodiscard]] std::string waiting_for(bool beside_parameters, bool gesture_allowed) const;
    void show_layer(const std::shared_ptr<Panel>& panel, std::string_view name);
    void close_layer();
    void on_layer_closed();
    void show_add_panel();
    void add_chosen_effect();
    void toggle_search();
    void search_step();
    void choose_effect_file();
    void ask(Question question, TaskDialogPage page);
    void tell(std::string heading, std::string text);
    void on_answer(const TaskDialogResult& result);
    void repair_answered(std::string_view button);
    void report(NoticeSeverity severity, std::string title, std::string message);
    void clear_report();

    // Everything the window took is given back, in the one safe order.
    void let_go() noexcept;

    // Before the session, which is destroyed first: it runs the rack's
    // effects.
    EffectRack rack_;
    PatchDocument document_{};
    PatchHistory history_{};
    AudioSession session_{};
    HostCommands commands_{};

    std::shared_ptr<MenuStrip> menu_{};
    std::shared_ptr<ToolStrip> strip_{};
    std::shared_ptr<InfoBanner> banner_{};
    std::shared_ptr<StatusStrip> status_{};
    std::shared_ptr<PatchCanvas> canvas_{};
    std::shared_ptr<Label> hint_{};
    std::shared_ptr<IndicatorLamp> input_lamp_{};
    std::shared_ptr<IndicatorLamp> output_lamp_{};
    std::shared_ptr<ModalLayer> layer_{};
    std::shared_ptr<AudioSettingsPanel> audio_panel_{};
    std::shared_ptr<AddEffectPanel> add_panel_{};
    std::shared_ptr<ParameterPanel> parameter_panel_{};
    std::shared_ptr<TaskDialog> dialog_{};
    // The dialog before, kept while its closing is still being told.
    std::shared_ptr<TaskDialog> closed_dialog_{};

    Window* window_{};
    std::unique_ptr<Timer> timer_{};
    std::vector<AcceleratorToken> shortcuts_{};
    std::array<std::string, status_item_count> status_texts_{};

    std::string layout_path_{};
    std::string layout_name_{"Untitled"};
    // What a file kept of the patch when it was last saved or opened: the
    // graph's document and the effects' settings. The graph's text is built
    // again only when its revision moved, so a dragged value compares
    // values alone.
    std::string saved_graph_{};
    std::vector<EffectSettings> saved_settings_{};
    std::uint64_t compared_revision_{};
    bool graph_as_saved_{true};
    // Where the next effect goes, and the output that feeds it.
    stxlib::Optional<WorldPoint> add_at_{};
    stxlib::Optional<PortRef> add_from_{};
    Question question_{Question::none};
    Replacement replacement_{Replacement::none};
    std::string repair_key_{};
    // The keys of the effects the running plan was made from.
    std::vector<std::string> running_route_{};
    // The settings that last worked, while new ones are being tried.
    stxlib::Optional<AudioSettings> fallback_{};
    // Whether an edit stopped the audio and its new route is to start.
    bool restart_pending_{};
    // Whether the feedback warning was accepted for the devices chosen.
    bool feedback_accepted_{};
    bool searching_{};
    // Whether the system's own file dialog is on show.
    bool file_dialog_{};
    // Whether this window holds the MCP tools (host_tools.hpp).
    bool tools_held_{};
};

} // namespace gui_forms::gui_host
