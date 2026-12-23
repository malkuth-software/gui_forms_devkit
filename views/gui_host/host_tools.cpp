#include "host_tools.hpp"

#include "gui_forms/automation/tools/model_tools.hpp"
#include "gui_forms/window.hpp"

#include <array>
#include <cstddef>
#include <cstdio>
#include <memory>
#include <string>
#include <string_view>

#include "host_root.hpp"
#include "patch_tools.hpp"

namespace gui_forms::gui_host {
namespace {

namespace automation = gui_forms::automation;

// How many GUI_Host windows hold the tools. UI thread.
std::size_t holders = 0U;

[[nodiscard]] automation::ModelToolError error_of(PatchFault fault) noexcept {
    switch (fault) {
    case PatchFault::not_found: return automation::ModelToolError::not_found;
    case PatchFault::refused: return automation::ModelToolError::unsupported_action;
    case PatchFault::busy: return automation::ModelToolError::busy;
    case PatchFault::invalid:
    case PatchFault::none: break;
    }
    return automation::ModelToolError::invalid_arguments;
}

using ReplyOf = PatchReply (*)(PatchToolHost& host, std::string_view arguments);

struct Declared final {
    const char* name;
    const char* title;
    const char* description;
    const char* schema;
    automation::ModelToolAccess access;
    ReplyOf reply;
};

// Every tool: the call's window as a GUI_Host one, then the tool's reply.
// `context` is the tool's Declared entry.
void answer_tool(void* context, const automation::ModelToolCall& call, automation::ModelToolReply& reply) {
    const Declared& declared = *static_cast<const Declared*>(context);
    const std::shared_ptr<HostRoot> root =
        call.window != nullptr ? std::dynamic_pointer_cast<HostRoot>((*call.window).root()) : nullptr;
    if (root == nullptr) {
        reply.fail(automation::ModelToolError::not_found, "That window is not a GUI Host window.",
                   "Name a GUI Host window with the \"window\" argument; the windows tool lists them.");
        return;
    }
    const std::string_view arguments =
        call.arguments_json != nullptr ? std::string_view(call.arguments_json, call.arguments_bytes) : std::string_view{};
    const PatchReply answer = declared.reply(*root, arguments);
    if (answer.fault != PatchFault::none) {
        reply.fail(error_of(answer.fault), answer.message.c_str(), answer.hint.empty() ? nullptr : answer.hint.c_str());
        return;
    }
    static_cast<void>(reply.structured(answer.json.data(), answer.json.size()));
}

const std::array<Declared, 4> declared{{
    {"gui_host_effects", "GUI Host: effects",
     "Lists the effects GUI Host can place (format, class_id, name, vendor), and the plug-ins it looked at and "
     "refused, each with its kind (ordinary, not_yet, other_version, damaged, no_effect, not_a_plug_in) and the "
     "reason a person reads; last_search, after a search, is its summary in one sentence. GUI Host plays only "
     "effects made with the GUI.Forms plug-in kit, and this version opens no plug-in: one with the kit's mark is "
     "refused as not_yet.",
     "{\"type\":\"object\",\"properties\":{\"window\":{\"type\":\"string\"}}}", automation::ModelToolAccess::read_only,
     &effects_reply},
    {"gui_host_patch", "GUI Host: patch",
     "Reads the patch: each node's key, kind, title, place (x, y) and ports; for an effect its instance, its "
     "effect, whether it is bypassed and its state (ready, missing, failed, or out: it crashed or stopped "
     "answering), with why; the cables with their keys; the route from Input to Output, or where it breaks; the "
     "audio's state; and how many steps can be undone and redone.",
     "{\"type\":\"object\",\"properties\":{\"window\":{\"type\":\"string\"}}}", automation::ModelToolAccess::read_only,
     &patch_reply},
    {"gui_host_settings", "GUI Host: effect settings",
     "Reads one effect's parameters by name, each with its unit, range, initial value and value. Change them with "
     "gui_host_edit's set.",
     "{\"type\":\"object\",\"properties\":{\"window\":{\"type\":\"string\"},\"node\":{\"type\":\"string\"}},"
     "\"required\":[\"node\"]}",
     automation::ModelToolAccess::read_only, &settings_reply},
    {"gui_host_edit", "GUI Host: edit the patch",
     "Applies a list of changes in order, as one step that Undo takes back, or none of them when one is refused "
     "(the reply says which, with the window's own reason). Each change has \"op\": "
     "place {effect: {format, class_id}, x, y, as?: a name later changes may use for it, which is no node's key}; "
     "move {node, x, y}; remove {node}; connect {from: {node, port?}, to: {node, port?}}; "
     "disconnect {link} or {node} (every cable of the node); bypass {node, on}; set {node, name, value}. "
     "Nodes are named by key, ports by name; a port left out is the node's first of the kind needed. A change to "
     "the route restarts the audio on the new route, as it does by hand. Bypass and set are part of the step, "
     "and a value the effect refuses refuses the list; a layout file keeps neither. Edits are taken while an "
     "effect's parameters are open in the window, which then shows the change.",
     "{\"type\":\"object\",\"properties\":{\"window\":{\"type\":\"string\"},\"changes\":{\"type\":\"array\","
     "\"items\":{\"type\":\"object\",\"properties\":{\"op\":{\"type\":\"string\",\"enum\":[\"place\",\"move\","
     "\"remove\",\"connect\",\"disconnect\",\"bypass\",\"set\"]}},\"required\":[\"op\"]},\"minItems\":1,"
     "\"maxItems\":256}},\"required\":[\"changes\"]}",
     automation::ModelToolAccess::acting, &edit_reply},
}};

} // namespace

void hold_host_tools() {
    ++holders;
    if (holders != 1U) {
        return;
    }
    for (const Declared& tool : declared) {
        automation::ModelToolSpec spec{};
        spec.name = tool.name;
        spec.title = tool.title;
        spec.description = tool.description;
        spec.input_schema = tool.schema;
        spec.access = tool.access;
        spec.thread = automation::ModelToolThread::ui;
        spec.settles = tool.access == automation::ModelToolAccess::acting;
        const automation::ModelToolRegistration registered =
            automation::register_model_tool(spec, &answer_tool, const_cast<Declared*>(&tool));
        if (registered != automation::ModelToolRegistration::added) {
            std::fprintf(stderr, "GUI_Host: tool %s not registered: %s\n", tool.name,
                         automation::model_tool_registration_name(registered));
        }
    }
}

void release_host_tools() noexcept {
    if (holders == 0U) {
        return;
    }
    --holders;
    if (holders != 0U) {
        return;
    }
    for (const Declared& tool : declared) {
        static_cast<void>(automation::unregister_model_tool(tool.name));
    }
}

} // namespace gui_forms::gui_host
