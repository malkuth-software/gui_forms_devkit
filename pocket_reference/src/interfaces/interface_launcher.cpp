// SPDX-License-Identifier: MIT
#include "interface_launcher.hpp"

#include "interface_catalogue.hpp"

#include <gui_forms/automation/tools/model_tools.hpp>

#include <cstdio>
#include <memory>
#include <utility>

namespace pocket_reference {
namespace {

namespace gf = gui_forms;
namespace automation = gui_forms::automation;

constexpr const char *list_tool_name = "interface_list";
constexpr const char *open_tool_name = "interface_open";
constexpr gf::Size minimum_interface_size{480.0, 320.0};

void reply_text(automation::ModelToolReply &reply, const std::string &text) {
    static_cast<void>(reply.text(text.data(), text.size()));
}

void list_tool(void *context, const automation::ModelToolCall &call, automation::ModelToolReply &reply) {
    static_cast<void>(context);
    static_cast<void>(call);
    reply_text(reply, interfaces_json());
}

void open_tool(void *context, const automation::ModelToolCall &call, automation::ModelToolReply &reply) {
    InterfaceLauncher &launcher = *static_cast<InterfaceLauncher *>(context);
    const std::string id = json_string_member(std::string_view(call.arguments_json, call.arguments_bytes), "id");
    if (find_interface(id) == nullptr) {
        reply.fail(automation::ModelToolError::not_found, "No interface has that id.",
                   "interface_list lists the ids.");
        return;
    }
    const std::string refusal = launcher.open(id);
    if (!refusal.empty()) {
        reply.fail(automation::ModelToolError::unsupported_action, refusal.c_str(),
                   "Open an exhibit, a mockup or a view; the reference is the main window.");
        return;
    }
    reply_text(reply, "opened " + id);
}

} // namespace

InterfaceLauncher::InterfaceLauncher(std::string main_id) : main_id_(std::move(main_id)) {}

InterfaceLauncher::~InterfaceLauncher() {
    if (tools_registered_) {
        static_cast<void>(automation::unregister_model_tool(list_tool_name));
        static_cast<void>(automation::unregister_model_tool(open_tool_name));
    }
}

void InterfaceLauncher::attach(gf::ApplicationWindows windows) {
    windows_ = windows;
    register_tools();
}

void InterfaceLauncher::register_tools() {
    if (tools_registered_)
        return;
    automation::ModelToolSpec list{};
    list.name = list_tool_name;
    list.title = "List interfaces";
    list.description = "Lists every interface Pocket Reference opens (the reference, the exhibits, the mockups and "
                       "the showcase views) with its id, title, group, summary and default size.";
    list.input_schema = "{\"type\":\"object\",\"properties\":{}}";
    list.access = automation::ModelToolAccess::read_only;
    list.thread = automation::ModelToolThread::ui;
    automation::ModelToolSpec open{};
    open.name = open_tool_name;
    open.title = "Open an interface";
    open.description = "Opens the interface with that id (from interface_list) in its own window at its default "
                       "size. The reference is the main window and is not opened again.";
    open.input_schema = "{\"type\":\"object\",\"properties\":{\"id\":{\"type\":\"string\"}},\"required\":[\"id\"]}";
    open.access = automation::ModelToolAccess::acting;
    open.thread = automation::ModelToolThread::ui;
    open.settles = true;
    const automation::ModelToolRegistration listed = automation::register_model_tool(list, &list_tool, this);
    const automation::ModelToolRegistration opening = automation::register_model_tool(open, &open_tool, this);
    if (listed != automation::ModelToolRegistration::added)
        std::fprintf(stderr, "Pocket Reference: tool %s not registered: %s\n", list_tool_name,
                     automation::model_tool_registration_name(listed));
    if (opening != automation::ModelToolRegistration::added)
        std::fprintf(stderr, "Pocket Reference: tool %s not registered: %s\n", open_tool_name,
                     automation::model_tool_registration_name(opening));
    tools_registered_ = true;
}

void InterfaceLauncher::open_from_page(std::string_view id, std::string_view detail) {
    const std::string refusal = open(id, detail);
    if (!refusal.empty())
        std::fprintf(stderr, "Pocket Reference: %s\n", refusal.c_str());
}

std::string InterfaceLauncher::open(std::string_view id, std::string_view detail) {
    const InterfaceSpec *spec = find_interface(id);
    if (spec == nullptr)
        return "No interface has the id " + std::string(id) + ".";
    if ((*spec).uses_pack)
        return "The reference opens only as the main window.";
    if (!windows_.active())
        return "The run's windows are not available yet.";
    gf::ApplicationWindow entry{};
    ++opened_;
    entry.stable_id = "pocket-reference." + std::string((*spec).id) + "." + std::to_string(opened_);
    entry.owner_id = main_id_;
    entry.model = make_interface_window(
        *spec, InterfaceOpener::bind<InterfaceLauncher, &InterfaceLauncher::open_from_page>(*this), detail);
    entry.options.title = std::string((*spec).title) + " — Pocket Reference";
    entry.options.initial_size = (*spec).size;
    entry.options.minimum_size = minimum_interface_size;
    entry.options.ready = InterfaceReady{spec, entry.stable_id};
    const gf::ApplicationWindowOpenResult result = windows_.open_window(std::move(entry));
    if (!result.status.accepted())
        return "The window for " + std::string(id) + " was refused.";
    return {};
}

void InterfaceReady::operator()(gf::Window &window, gf::ApplicationWindowHandle handle) const {
    if (spec != nullptr && (*spec).ready != nullptr)
        (*spec).ready(window, handle, window_id);
}

void LauncherReady::operator()(gf::Window &window, gf::ApplicationWindowHandle handle) const {
    if (launcher == nullptr)
        return;
    (*launcher).attach(handle.windows());
    InterfaceReady{spec, (*launcher).main_id()}(window, handle);
}

std::string json_string_member(std::string_view json, std::string_view key) {
    const std::string quoted = "\"" + std::string(key) + "\"";
    std::size_t at = json.find(quoted);
    if (at == std::string_view::npos)
        return {};
    at += quoted.size();
    while (at < json.size() && (json[at] == ' ' || json[at] == '\t' || json[at] == '\n' || json[at] == '\r'))
        ++at;
    if (at >= json.size() || json[at] != ':')
        return {};
    ++at;
    while (at < json.size() && (json[at] == ' ' || json[at] == '\t' || json[at] == '\n' || json[at] == '\r'))
        ++at;
    if (at >= json.size() || json[at] != '"')
        return {};
    std::string value;
    for (++at; at < json.size() && json[at] != '"'; ++at) {
        if (json[at] == '\\' && at + 1U < json.size()) {
            ++at;
            const char escaped = json[at];
            value.push_back(escaped == 'n' ? '\n' : escaped == 't' ? '\t' : escaped);
        } else {
            value.push_back(json[at]);
        }
    }
    return value;
}

} // namespace pocket_reference
