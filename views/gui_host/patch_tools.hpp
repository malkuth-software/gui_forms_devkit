#pragma once

#include "gui_forms/controls/node_graph.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "effect_rack.hpp"
#include "patch_document.hpp"
#include "patch_history.hpp"

// What a model reads and changes of the patch through GUI_Host's MCP tools
// (host_tools.hpp registers them; fix-5-6/plugin/DESIGN.md, section 5). The
// replies are JSON text; no GUI.Forms automation type is named here, so a
// test drives the same functions the tools do.
//
// Every change goes through the calls the window's own gestures and commands
// use: PatchDocument's add_effect, remove_effects and disconnect, the rule
// link_refusal states for a cable, NodeGraph::move_nodes for a move, and
// set_values for Bypass and a parameter. A list of changes is one step of
// the patch's undo list (patch_history.hpp), and is applied whole or not at
// all. UI thread.
namespace gui_forms::gui_host {

// What the tools need of the window they act on: HostRoot, or a test's
// stand-in.
class PatchToolHost {
public:
    virtual ~PatchToolHost() = default;
    PatchToolHost(const PatchToolHost&) = delete;
    PatchToolHost& operator=(const PatchToolHost&) = delete;

    [[nodiscard]] virtual PatchDocument& tool_document() noexcept = 0;
    [[nodiscard]] virtual EffectRack& tool_rack() noexcept = 0;
    [[nodiscard]] virtual PatchHistory& tool_history() noexcept = 0;
    // Empty while the patch takes edits; otherwise the sentence that says
    // what the window is waiting for, as a person would find it.
    [[nodiscard]] virtual std::string edits_refused() const = 0;
    // Empty while the effects' values can be read and set; otherwise why
    // not, the sentence the window gives when an effect cannot be opened.
    [[nodiscard]] virtual std::string values_refused() const = 0;
    // After a change reached the graph, an undo and a redo included: what a
    // gesture's end does (each effect node gets its copy, the audio follows
    // the route, the notes, commands and title are shown again). `removed`
    // says nodes went.
    virtual void patch_edited(bool removed) = 0;
    // A copy's Bypass changed: the audio and the node's note follow it.
    virtual void bypass_set(const RackEntry& entry) = 0;
    // A parameter changed: whatever shows it reads it again.
    virtual void settings_changed() = 0;
    // "stopped", "playing" or "restarting".
    [[nodiscard]] virtual std::string_view audio_state() const noexcept = 0;

protected:
    PatchToolHost() = default;
};

// Each effect node gets its copy in the rack, made now if it has none, in
// slot order. What the window does after every edit.
void hold_effects(const PatchDocument& document, EffectRack& rack);

// What a patch file keeps of each effect node, in slot order: its bypass, and
// its copy's values, or a missing copy's kept ones.
[[nodiscard]] std::vector<EffectSettings> settings_of(const PatchDocument& document, EffectRack& rack);
// After a file replaced the patch and every effect node holds its copy, and
// before any sound: gives each copy what the file kept. One sentence naming
// the settings that could not be restored, now at their defaults; in a file
// that `keeps_settings`, an effect it has no line for counts each of its
// parameters. Empty when every one was restored. Names from the file are
// cleaned (outside_text).
[[nodiscard]] std::string restore_settings(const PatchDocument& document, EffectRack& rack,
                                           const std::vector<EffectSettings>& settings, bool keeps_settings);

// The kinds of failure, as the tools report them.
enum class PatchFault : std::uint8_t {
    none,
    // The arguments are not what the tool takes.
    invalid,
    // A node, port, link, effect or parameter that is not there.
    not_found,
    // The patch's own rules refused the change; the message is the window's.
    refused,
    // The window is waiting for a person.
    busy,
};

struct PatchReply final {
    PatchFault fault{PatchFault::none};
    // The structured reply when fault is none.
    std::string json{};
    std::string message{};
    std::string hint{};
};

// Each tool's reply to its arguments, a JSON object as text (empty for {}).
//
// gui_host_effects: the effects that can be placed, and the plug-ins that
// were looked at and refused, with the reason a person reads. No arguments.
[[nodiscard]] PatchReply effects_reply(PatchToolHost& host, std::string_view arguments);
// gui_host_patch: the nodes with their instances, ports, places, bypass
// and state, the cables, the route, the audio and the undo depth. No
// arguments.
[[nodiscard]] PatchReply patch_reply(PatchToolHost& host, std::string_view arguments);
// gui_host_settings: one effect's parameters by name, with unit, range and
// value. `arguments` is {"node": key}.
[[nodiscard]] PatchReply settings_reply(PatchToolHost& host, std::string_view arguments);
// gui_host_edit: {"changes": [...]}, applied in order as one undo step.
[[nodiscard]] PatchReply edit_reply(PatchToolHost& host, std::string_view arguments);

} // namespace gui_forms::gui_host
