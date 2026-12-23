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

constexpr const char* effects_name = "gui_host_effects";
constexpr const char* patch_name = "gui_host_patch";
constexpr const char* settings_name = "gui_host_settings";
constexpr const char* edit_name = "gui_host_edit";

// The window's patch, or null when the call's window is not a GUI_Host one.
[[nodiscard]] PatchToolHost* host_of(const automation::ModelToolCall& call) {
    if (call.window == nullptr) {
        return nullptr;
    }
    const std::shared_ptr<HostRoot> root = std::dynamic_pointer_cast<HostRoot>((*call.window).root());
    return root.get();
}

[[nodiscard]] std::string_view arguments_of(const automation::ModelToolCall& call) noexcept {
    if (call.arguments_json == nullptr) {
        return std::string_view{};
    }
    return std::string_view(call.arguments_json, call.arguments_bytes);
}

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

void answer(automation::ModelToolReply& reply, const PatchReply& patch) {
    if (patch.fault != PatchFault::none) {
        reply.fail(error_of(patch.fault), patch.message.c_str(), patch.hint.empty() ? nullptr : patch.hint.c_str());
        return;
    }
    static_cast<void>(reply.structured(patch.json.data(), patch.json.size()));
}

// Null, failing the call, when its window is not a GUI_Host window.
[[nodiscard]] PatchToolHost* host_or_fail(const automation::ModelToolCall& call, automation::ModelToolReply& reply) {
    PatchToolHost* const host = host_of(call);
    if (host == nullptr) {
        reply.fail(automation::ModelToolError::not_found, "That window is not a GUI Host window.",
                   "Name a GUI Host window with the \"window\" argument; the windows tool lists them.");
    }
    return host;
}

void effects_tool(void* context, const automation::ModelToolCall& call, automation::ModelToolReply& reply) {
    static_cast<void>(context);
    PatchToolHost* const host = host_or_fail(call, reply);
    if (host != nullptr) {
        answer(reply, effects_reply((*host).tool_rack()));
    }
}

void patch_tool(void* context, const automation::ModelToolCall& call, automation::ModelToolReply& reply) {
    static_cast<void>(context);
    PatchToolHost* const host = host_or_fail(call, reply);
    if (host != nullptr) {
        answer(reply, patch_reply(*host));
    }
}

void settings_tool(void* context, const automation::ModelToolCall& call, automation::ModelToolReply& reply) {
    static_cast<void>(context);
    PatchToolHost* const host = host_or_fail(call, reply);
    if (host != nullptr) {
        answer(reply, settings_reply(*host, arguments_of(call)));
    }
}

void edit_tool(void* context, const automation::ModelToolCall& call, automation::ModelToolReply& reply) {
    static_cast<void>(context);
    PatchToolHost* const host = host_or_fail(call, reply);
    if (host != nullptr) {
        answer(reply, edit_reply(*host, arguments_of(call)));
    }
}


struct Declared final {
    const char* name;
    const char* title;
    const char* description;
    const char* schema;
    automation::ModelToolAccess access;
    automation::ModelToolHandler handler;
};

const std::array<Declared, 4> declared{{
    {effects_name, "GUI Host: effects",
     "Lists the effects GUI Host can place (format, class_id, name, vendor), and the plug-ins it looked at and "
     "refused, each with the reason a person reads. GUI Host plays only effects made with the GUI.Forms plug-in "
     "kit.",
     "{\"type\":\"object\",\"properties\":{\"window\":{\"type\":\"string\"}}}", automation::ModelToolAccess::read_only,
     &effects_tool},
    {patch_name, "GUI Host: patch",
     "Reads the patch: each node's key, kind, title, place (x, y) and ports; for an effect its instance, its "
     "effect, whether it is bypassed and its state (ready, missing, failed, or out: it crashed or stopped "
     "answering), with why; the cables with their keys; the route from Input to Output, or where it breaks; the "
     "audio's state; and how many steps can be undone and redone.",
     "{\"type\":\"object\",\"properties\":{\"window\":{\"type\":\"string\"}}}", automation::ModelToolAccess::read_only,
     &patch_tool},
    {settings_name, "GUI Host: effect settings",
     "Reads one effect's parameters by name, each with its unit, range, initial value and value. Change them with "
     "gui_host_edit's set.",
     "{\"type\":\"object\",\"properties\":{\"window\":{\"type\":\"string\"},\"node\":{\"type\":\"string\"}},"
     "\"required\":[\"node\"]}",
     automation::ModelToolAccess::read_only, &settings_tool},
    {edit_name, "GUI Host: edit the patch",
     "Applies a list of changes in order, as one step that Undo takes back, or none of them when one is refused "
     "(the reply says which, with the window's own reason). Each change has \"op\": "
     "place {effect: {format, class_id}, x, y, after?: {node, port?}, as?: a name later changes may use for it}; "
     "move {node, x, y}; remove {node}; connect {from: {node, port?}, to: {node, port?}}; "
     "disconnect {link} or {node} (every cable of the node); bypass {node, on}; set {node, name, value}. "
     "Nodes are named by key, ports by name; a port left out is the node's first of the kind needed. A change to "
     "the route restarts the audio on the new route, as it does by hand. Bypass and set are not undo steps, as "
     "by hand.",
     "{\"type\":\"object\",\"properties\":{\"window\":{\"type\":\"string\"},\"changes\":{\"type\":\"array\","
     "\"items\":{\"type\":\"object\",\"properties\":{\"op\":{\"type\":\"string\",\"enum\":[\"place\",\"move\","
     "\"remove\",\"connect\",\"disconnect\",\"bypass\",\"set\"]}},\"required\":[\"op\"]},\"minItems\":1,"
     "\"maxItems\":256}},\"required\":[\"changes\"]}",
     automation::ModelToolAccess::acting, &edit_tool},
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
        const automation::ModelToolRegistration registered = automation::register_model_tool(spec, tool.handler, nullptr);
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
