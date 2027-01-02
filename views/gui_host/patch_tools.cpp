#include "patch_tools.hpp"

#include <stx_json/json.hpp>
#include <stx_json/writer.hpp>

#include <stxlib/optional.hpp>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace gui_forms::gui_host {
namespace {

using Document = stx_json::Document;
using JsonKind = stx_json::Kind;
using JsonRef = stx_json::ValueRef;
using Writer = stx_json::Writer;

// The most changes one call applies.
constexpr std::size_t maximum_changes = 256U;
constexpr std::string_view nothing_changed = " Nothing was changed.";

[[nodiscard]] PatchReply failure(PatchFault fault, std::string message, std::string hint) {
    PatchReply reply{};
    reply.fault = fault;
    reply.message = std::move(message);
    reply.hint = std::move(hint);
    return reply;
}

// `json` once `writer` closed it without a failure.
[[nodiscard]] PatchReply success(const Writer& writer, std::string& json) {
    if (writer.error() != stx_json::WriteError::none) {
        return failure(PatchFault::invalid, "The reply could not be written.", std::string{});
    }
    PatchReply reply{};
    reply.json = std::move(json);
    return reply;
}

// The arguments' document when they are one JSON object, else null.
[[nodiscard]] const Document* object_of(const stx_json::ReadResult& read) noexcept {
    const Document* const document = read.document();
    if (document == nullptr || !(*document).is((*document).root(), JsonKind::object)) {
        return nullptr;
    }
    return document;
}

[[nodiscard]] std::string member_string(const Document& document, JsonRef object, std::string_view name) {
    const std::optional<JsonRef> value = document.member(object, name);
    const std::optional<std::string_view> text = value.has_value() ? document.string(*value) : std::nullopt;
    std::string found(text.value_or(std::string_view{}));
    return found;
}

// A finite number, or none.
[[nodiscard]] std::optional<double> member_number(const Document& document, JsonRef object, std::string_view name) {
    const std::optional<JsonRef> value = document.member(object, name);
    const std::optional<double> number = value.has_value() ? document.number(*value) : std::nullopt;
    if (!number.has_value() || !std::isfinite(*number)) {
        return std::nullopt;
    }
    return number;
}

// {"x", "y"} of a change, in patch units.
[[nodiscard]] std::optional<WorldPoint> place_of(const Document& document, JsonRef change) {
    const std::optional<double> x = member_number(document, change, "x");
    const std::optional<double> y = member_number(document, change, "y");
    if (!x.has_value() || !y.has_value()) {
        return std::nullopt;
    }
    return WorldPoint{*x, *y};
}

[[nodiscard]] std::string_view state_of(const RackEntry* entry) noexcept {
    if (entry == nullptr || (*entry).effect == nullptr) {
        return "missing";
    }
    if (!(*entry).given_up.empty()) {
        return "out";
    }
    if ((*entry).failed) {
        return "failed";
    }
    return "ready";
}

[[nodiscard]] std::string why_of(const RackEntry* entry) {
    if (entry == nullptr) {
        return "It has not been made yet.";
    }
    if ((*entry).effect == nullptr) {
        return (*entry).missing;
    }
    if (!(*entry).given_up.empty()) {
        return (*entry).given_up;
    }
    if ((*entry).failed) {
        return "It failed, and stopped the audio.";
    }
    return std::string{};
}

void write_port(Writer& writer, const NodeGraph& graph, PortRef port) {
    const NodeRecord* const node = graph.node(port.node);
    const PortRecord* const record = graph.port(port);
    writer.begin_object();
    writer.member_string("node", node != nullptr ? std::string_view((*node).key) : std::string_view{});
    writer.member_string("port", record != nullptr ? std::string_view((*record).name) : std::string_view{});
    writer.end_object();
}

// key() then number(), which the writer has no member call for.
void member_number(Writer& writer, std::string_view name, double value) noexcept {
    writer.key(name);
    writer.number(value);
}

// -- the edits ----------------------------------------------------------------------------

class Edit final {
public:
    Edit(PatchToolHost& host, const Document& document)
        : host_(host), document_(document), patch_(host.tool_document()), graph_(patch_.graph()) {}

    // One change; a refusal names what is wrong.
    [[nodiscard]] PatchReply apply(JsonRef change);

    [[nodiscard]] bool graph_changed() const noexcept { return graph_changed_; }
    [[nodiscard]] bool removed() const noexcept { return removed_; }
    // Bypass and parameter values, made once the graph's changes are in,
    // and the number of the change each came from, from 1.
    [[nodiscard]] std::vector<ValueChange>& values() noexcept { return values_; }
    [[nodiscard]] const std::vector<std::size_t>& value_changes() const noexcept { return value_changes_; }
    // Lets go of the copies made for the effects placed: the list was
    // taken back.
    void forget_placed() noexcept;
    [[nodiscard]] const std::vector<std::pair<std::string, std::string>>& placed() const noexcept { return placed_; }

private:
    [[nodiscard]] PatchReply node_of(JsonRef change, std::string_view name, NodeId& node) const;
    [[nodiscard]] PatchReply port_of(JsonRef change, std::string_view name, PortDirection direction, PortRef& port) const;
    [[nodiscard]] PatchReply effect_entry(NodeId node, RackEntry*& entry);
    [[nodiscard]] PatchReply place(JsonRef change);
    [[nodiscard]] PatchReply move(JsonRef change);
    [[nodiscard]] PatchReply remove(JsonRef change);
    [[nodiscard]] PatchReply connect(JsonRef change);
    [[nodiscard]] PatchReply disconnect(JsonRef change);
    [[nodiscard]] PatchReply bypass(JsonRef change);
    [[nodiscard]] PatchReply set(JsonRef change);

    PatchToolHost& host_;
    const Document& document_;
    PatchDocument& patch_;
    NodeGraph& graph_;
    std::map<std::string, NodeId, std::less<>> aliases_{};
    std::vector<std::pair<std::string, std::string>> placed_{};
    std::vector<ValueChange> values_{};
    std::vector<std::size_t> value_changes_{};
    std::size_t index_{};
    bool graph_changed_{};
    bool removed_{};
};

void Edit::forget_placed() noexcept {
    for (const std::pair<std::string, std::string>& placed : placed_) {
        host_.tool_rack().forget(placed.second);
    }
}

PatchReply Edit::node_of(JsonRef change, std::string_view name, NodeId& node) const {
    const std::string key = member_string(document_, change, name);
    if (key.empty()) {
        return failure(PatchFault::invalid, "It names no node.", "Give a node's key, as gui_host_patch lists them.");
    }
    node = graph_.find_node(key);
    const std::map<std::string, NodeId, std::less<>>::const_iterator alias = aliases_.find(key);
    if (graph_.node(node) == nullptr && alias != aliases_.end()) {
        node = (*alias).second;
    }
    if (graph_.node(node) == nullptr) {
        return failure(PatchFault::not_found, "The patch has no node " + key + ".",
                       "gui_host_patch lists the nodes and their keys.");
    }
    return PatchReply{};
}

// {"node": key, "port": name}; without a name, the node's first port of
// `direction`.
PatchReply Edit::port_of(JsonRef change, std::string_view name, PortDirection direction, PortRef& port) const {
    const std::optional<JsonRef> place = document_.member(change, name);
    if (!place.has_value() || !document_.is(*place, JsonKind::object)) {
        return failure(PatchFault::invalid, "It names no port.", "A port is {\"node\": key, \"port\": name}.");
    }
    NodeId node{};
    const PatchReply found = node_of(*place, "node", node);
    if (found.fault != PatchFault::none) {
        return found;
    }
    const NodeRecord& record = *graph_.node(node);
    const std::string wanted = member_string(document_, *place, "port");
    for (std::size_t index = 0U; index < record.ports.size(); ++index) {
        const PortRecord& candidate = record.ports[index];
        const bool chosen = wanted.empty() ? candidate.direction == direction : candidate.name == wanted;
        if (chosen) {
            // A node holds at most maximum_node_ports ports (the graph refuses
            // more), which PortIndex's 16 bits hold.
            port = PortRef{node, PortIndex{static_cast<std::uint16_t>(index)}};
            return PatchReply{};
        }
    }
    return failure(PatchFault::not_found,
                   record.title + " has no port " + (wanted.empty() ? std::string("of that kind") : wanted) + ".",
                   "gui_host_patch lists each node's ports.");
}

PatchReply Edit::effect_entry(NodeId node, RackEntry*& entry) {
    const NodeRecord& record = *graph_.node(node);
    if (record.kind != effect_kind) {
        return failure(PatchFault::refused, record.title + " is not an effect.", std::string{});
    }
    entry = &host_.tool_rack().hold(record.key, patch_.identity(node));
    return PatchReply{};
}

PatchReply Edit::place(JsonRef change) {
    const std::optional<JsonRef> effect = document_.member(change, "effect");
    if (!effect.has_value() || !document_.is(*effect, JsonKind::object)) {
        return failure(PatchFault::invalid, "It names no effect.",
                       "An effect is {\"format\", \"class_id\"}, as gui_host_effects lists them.");
    }
    const std::string format = member_string(document_, *effect, "format");
    const std::string class_id = member_string(document_, *effect, "class_id");
    const std::optional<WorldPoint> at = place_of(document_, change);
    if (!at.has_value()) {
        return failure(PatchFault::invalid, "It gives no place.", "A place is \"x\" and \"y\", in patch units.");
    }
    const std::vector<EffectDescription> effects = host_.tool_rack().catalogue().effects();
    const EffectDescription* chosen = nullptr;
    for (const EffectDescription& description : effects) {
        if (description.identity.format == format && description.identity.class_id == class_id) {
            chosen = &description;
        }
    }
    if (chosen == nullptr) {
        return failure(PatchFault::not_found, "That effect is not among those found.",
                       "gui_host_effects lists the effects that can be placed.");
    }
    const std::string alias = member_string(document_, change, "as");
    if (!alias.empty() && (aliases_.contains(alias) || graph_.node(graph_.find_node(alias)) != nullptr)) {
        return failure(PatchFault::invalid, "The name " + alias + " is taken.",
                       "Give each placed effect a name of its own, which is no node's key.");
    }
    NodeId added{};
    const Outcome outcome = patch_.add_effect(*chosen, *at, stxlib::Optional<PortRef>{}, added);
    if (!outcome.succeeded()) {
        return failure(PatchFault::refused, std::string(outcome.reason()), std::string{});
    }
    graph_changed_ = true;
    const std::string key = (*graph_.node(added)).key;
    if (!alias.empty()) {
        aliases_.insert_or_assign(alias, added);
    }
    placed_.emplace_back(alias.empty() ? key : alias, key);
    return PatchReply{};
}

PatchReply Edit::move(JsonRef change) {
    NodeId node{};
    const PatchReply found = node_of(change, "node", node);
    if (found.fault != PatchFault::none) {
        return found;
    }
    const std::optional<WorldPoint> at = place_of(document_, change);
    if (!at.has_value()) {
        return failure(PatchFault::invalid, "It gives no place.", "A place is \"x\" and \"y\", in patch units.");
    }
    const WorldRect bounds = (*graph_.node(node)).bounds;
    const WorldPoint delta{(*at).x - bounds.x, (*at).y - bounds.y};
    const std::span<const NodeId> moved(&node, 1U);
    if (graph_.move_nodes(moved, delta).status != GraphStatus::ok) {
        return failure(PatchFault::refused, "The node could not be moved there.", std::string{});
    }
    graph_changed_ = true;
    return PatchReply{};
}

PatchReply Edit::remove(JsonRef change) {
    NodeId node{};
    const PatchReply found = node_of(change, "node", node);
    if (found.fault != PatchFault::none) {
        return found;
    }
    if ((*graph_.node(node)).kind != effect_kind) {
        return failure(PatchFault::refused, "Input and Output stay in the patch.", std::string{});
    }
    const std::vector<NodeId> nodes{node};
    static_cast<void>(patch_.remove_effects(nodes));
    graph_changed_ = true;
    removed_ = true;
    return PatchReply{};
}

PatchReply Edit::connect(JsonRef change) {
    PortRef from{};
    PortRef to{};
    PatchReply found = port_of(change, "from", PortDirection::output, from);
    if (found.fault == PatchFault::none) {
        found = port_of(change, "to", PortDirection::input, to);
    }
    if (found.fault != PatchFault::none) {
        return found;
    }
    const LinkRefusal refusal = patch_.link_refusal(from, to);
    if (refusal != LinkRefusal::none) {
        return failure(PatchFault::refused, std::string(link_refusal_text(refusal)), std::string{});
    }
    if (graph_.connect(from, to).status != GraphStatus::ok) {
        return failure(PatchFault::refused, "The cable could not be made.", std::string{});
    }
    graph_changed_ = true;
    return PatchReply{};
}

// {"link": key} cuts one cable; {"node": key} every cable of the node, as
// Disconnect does.
PatchReply Edit::disconnect(JsonRef change) {
    const std::string link_key = member_string(document_, change, "link");
    if (!link_key.empty()) {
        const LinkId link = graph_.find_link(link_key);
        if (graph_.link(link) == nullptr) {
            return failure(PatchFault::not_found, "The patch has no cable " + link_key + ".",
                           "gui_host_patch lists the cables and their keys.");
        }
        static_cast<void>(patch_.disconnect(link));
        graph_changed_ = true;
        return PatchReply{};
    }
    NodeId node{};
    const PatchReply found = node_of(change, "node", node);
    if (found.fault != PatchFault::none) {
        return found;
    }
    const std::vector<NodeId> nodes{node};
    if (patch_.disconnect(nodes) == 0U) {
        return failure(PatchFault::refused, (*graph_.node(node)).title + " has no cable.", std::string{});
    }
    graph_changed_ = true;
    return PatchReply{};
}

PatchReply Edit::bypass(JsonRef change) {
    NodeId node{};
    PatchReply found = node_of(change, "node", node);
    RackEntry* entry = nullptr;
    if (found.fault == PatchFault::none) {
        found = effect_entry(node, entry);
    }
    if (found.fault != PatchFault::none) {
        return found;
    }
    const std::optional<JsonRef> on = document_.member(change, "on");
    const std::optional<bool> bypassed = on.has_value() ? document_.boolean(*on) : std::nullopt;
    if (!bypassed.has_value()) {
        return failure(PatchFault::invalid, "It does not say whether to bypass.", "Give \"on\": true or false.");
    }
    values_.push_back(ValueChange{.key = (*graph_.node(node)).key, .kind = ValueKind::bypass,
                                  .after = *bypassed ? 1.0 : 0.0});
    value_changes_.push_back(index_);
    return PatchReply{};
}

PatchReply Edit::set(JsonRef change) {
    NodeId node{};
    PatchReply found = node_of(change, "node", node);
    RackEntry* entry = nullptr;
    if (found.fault == PatchFault::none) {
        found = effect_entry(node, entry);
    }
    if (found.fault != PatchFault::none) {
        return found;
    }
    const std::string title = (*graph_.node(node)).title;
    if ((*entry).effect == nullptr || !(*entry).given_up.empty()) {
        return failure(PatchFault::refused, title + " cannot be set: " + why_of(entry), std::string{});
    }
    const std::string waiting = host_.values_refused();
    if (!waiting.empty()) {
        return failure(PatchFault::busy, title + " cannot be set now. " + waiting, "Try again in a moment.");
    }
    const std::string name = member_string(document_, change, "name");
    const std::optional<double> value = member_number(document_, change, "value");
    if (name.empty() || !value.has_value()) {
        return failure(PatchFault::invalid, "It names no parameter or gives no value.",
                       "Give \"name\" and \"value\", as gui_host_settings lists them.");
    }
    for (const EffectParameter& parameter : (*(*entry).effect).parameters()) {
        if (parameter.name != name) {
            continue;
        }
        if (!(*value >= parameter.minimum && *value <= parameter.maximum)) {
            std::string range =
                name + " takes " + value_text(parameter.minimum) + " to " + value_text(parameter.maximum);
            if (!parameter.unit.empty()) {
                range.append(" " + parameter.unit);
            }
            return failure(PatchFault::refused, range + ".", std::string{});
        }
        values_.push_back(ValueChange{.key = (*graph_.node(node)).key, .kind = ValueKind::parameter,
                                      .parameter = parameter.id, .after = *value});
        value_changes_.push_back(index_);
        return PatchReply{};
    }
    return failure(PatchFault::not_found, title + " has no parameter " + name + ".",
                   "gui_host_settings lists its parameters.");
}

PatchReply Edit::apply(JsonRef change) {
    ++index_;
    if (!document_.is(change, JsonKind::object)) {
        return failure(PatchFault::invalid, "It is not an object.", std::string{});
    }
    const std::string op = member_string(document_, change, "op");
    if (op == "place") return place(change);
    if (op == "move") return move(change);
    if (op == "remove") return remove(change);
    if (op == "connect") return connect(change);
    if (op == "disconnect") return disconnect(change);
    if (op == "bypass") return bypass(change);
    if (op == "set") return set(change);
    return failure(PatchFault::invalid, "\"" + op + "\" is no change this tool makes.",
                   "\"op\" is place, move, remove, connect, disconnect, bypass or set.");
}

} // namespace

void hold_effects(const PatchDocument& document, EffectRack& rack) {
    for (const NodeRecord& node : document.graph().node_slots()) {
        if (node.live && node.kind == effect_kind) {
            const NodeId id = document.graph().find_node(node.key);
            static_cast<void>(rack.hold(node.key, document.identity(id)));
        }
    }
}

namespace {

[[nodiscard]] std::string_view refusal_kind_name(RefusalKind kind) noexcept {
    switch (kind) {
    case RefusalKind::none: return "none";
    case RefusalKind::ordinary: return "ordinary";
    case RefusalKind::not_yet: return "not_yet";
    case RefusalKind::other_version: return "other_version";
    case RefusalKind::damaged: return "damaged";
    case RefusalKind::no_effect: return "no_effect";
    case RefusalKind::not_a_plug_in: return "not_a_plug_in";
    }
    return "damaged";
}

} // namespace

std::vector<EffectSettings> settings_of(const PatchDocument& document, EffectRack& rack) {
    std::vector<EffectSettings> every{};
    for (const NodeRecord& node : document.graph().node_slots()) {
        RackEntry* const entry = node.live && node.kind == effect_kind ? rack.find(node.key) : nullptr;
        if (entry == nullptr) {
            continue;
        }
        EffectSettings settings{.key = node.key, .bypassed = (*entry).bypassed, .values = {}};
        if ((*entry).effect == nullptr) {
            settings.values = (*entry).kept;
        } else {
            for (const EffectParameter& parameter : (*(*entry).effect).parameters()) {
                settings.values.push_back(SavedValue{.name = parameter.name,
                                                     .unit = parameter.unit,
                                                     .value = (*(*entry).effect).parameter(parameter.id)});
            }
        }
        every.push_back(std::move(settings));
    }
    return every;
}

std::string restore_settings(const PatchDocument& document, EffectRack& rack,
                             const std::vector<EffectSettings>& settings, bool keeps_settings) {
    constexpr std::size_t named_at_most = 8U;
    std::vector<std::string> unrestored{};
    for (const EffectSettings& saved : settings) {
        const NodeId node = document.graph().find_node(saved.key);
        const NodeRecord* const record = document.graph().node(node);
        if (record == nullptr) {
            continue;
        }
        RackEntry& entry = rack.hold(saved.key, document.identity(node));
        entry.bypassed = saved.bypassed;
        for (const std::string& name : restore_values(entry, saved.values)) {
            unrestored.push_back(outside_text(name) + " of " + outside_text((*record).title));
        }
    }
    // A file that keeps settings but has no line for an effect lost them:
    // each of its parameters is one more not restored.
    for (const NodeRecord& node : document.graph().node_slots()) {
        bool listed = !keeps_settings || !node.live || node.kind != effect_kind;
        for (const EffectSettings& saved : settings) {
            listed = listed || saved.key == node.key;
        }
        if (!listed) {
            RackEntry& entry = rack.hold(node.key, document.identity(document.graph().find_node(node.key)));
            for (const std::string& name : restore_values(entry, {})) {
                unrestored.push_back(outside_text(name) + " of " + outside_text(node.title));
            }
        }
    }
    if (unrestored.empty()) {
        return std::string{};
    }
    std::string sentence = unrestored.size() == 1U ? "One setting could not be restored and is at its default: "
                                                   : std::to_string(unrestored.size()) +
                                                         " settings could not be restored and are at their defaults: ";
    for (std::size_t index = 0U; index < unrestored.size() && index < named_at_most; ++index) {
        sentence += (index == 0U ? "" : ", ") + unrestored[index];
    }
    if (unrestored.size() > named_at_most) {
        sentence += ", and " + std::to_string(unrestored.size() - named_at_most) + " more";
    }
    sentence.push_back('.');
    return sentence;
}

PatchReply effects_reply(PatchToolHost& host, std::string_view arguments) {
    static_cast<void>(arguments);
    EffectRack& rack = host.tool_rack();
    std::string json{};
    Writer writer(json);
    writer.begin_object();
    writer.key("effects");
    writer.begin_array();
    for (const EffectDescription& description : rack.catalogue().effects()) {
        writer.begin_object();
        writer.member_string("format", description.identity.format);
        writer.member_string("class_id", description.identity.class_id);
        writer.member_string("name", description.identity.name);
        writer.member_string("vendor", description.vendor);
        writer.end_object();
    }
    writer.end_array();
    writer.key("refused");
    writer.begin_array();
    for (const EffectRefusal& refusal : rack.catalogue().refusals()) {
        writer.begin_object();
        writer.member_string("looked_at", refusal.looked_at);
        writer.member_string("kind", refusal_kind_name(refusal.kind));
        writer.member_string("reason", refusal.reason);
        writer.end_object();
    }
    writer.end_array();
    const std::string summary = rack.catalogue().search_summary();
    if (!summary.empty()) {
        writer.member_string("last_search", summary);
    }
    writer.end_object();
    return success(writer, json);
}

PatchReply patch_reply(PatchToolHost& host, std::string_view arguments) {
    static_cast<void>(arguments);
    const PatchDocument& patch = host.tool_document();
    const NodeGraph& graph = patch.graph();
    EffectRack& rack = host.tool_rack();
    const Chain chain = patch.chain();
    std::string json{};
    Writer writer(json);
    writer.begin_object();
    writer.key("audio");
    writer.begin_object();
    writer.member_string("state", host.audio_state());
    writer.end_object();
    writer.key("route");
    writer.begin_object();
    writer.member_boolean("complete", chain.effects() != nullptr);
    if (chain.effects() == nullptr) {
        writer.member_string("why", chain.reason());
    } else {
        writer.key("effects");
        writer.begin_array();
        for (const NodeId node : *chain.effects()) {
            writer.string((*graph.node(node)).key);
        }
        writer.end_array();
    }
    writer.end_object();
    writer.key("nodes");
    writer.begin_array();
    for (const NodeRecord& node : graph.node_slots()) {
        if (!node.live) {
            continue;
        }
        const NodeId id = graph.find_node(node.key);
        writer.begin_object();
        writer.member_string("key", node.key);
        writer.member_string("kind", node.kind);
        writer.member_string("title", node.title);
        member_number(writer, "x", node.bounds.x);
        member_number(writer, "y", node.bounds.y);
        writer.key("ports");
        writer.begin_array();
        for (std::size_t index = 0U; index < node.ports.size(); ++index) {
            const PortRecord& port = node.ports[index];
            writer.begin_object();
            writer.member_string("name", port.name);
            writer.member_string("direction", port.direction == PortDirection::input ? "input" : "output");
            writer.end_object();
        }
        writer.end_array();
        if (node.kind == effect_kind) {
            const RackEntry* const entry = rack.find(node.key);
            const EffectIdentity identity = patch.identity(id);
            if (entry != nullptr) {
                writer.member_integer("instance", static_cast<std::int64_t>((*entry).instance));
                writer.member_boolean("bypassed", (*entry).bypassed);
            }
            writer.key("effect");
            writer.begin_object();
            writer.member_string("format", identity.format);
            writer.member_string("class_id", identity.class_id);
            writer.end_object();
            writer.member_string("state", state_of(entry));
            const std::string why = why_of(entry);
            if (!why.empty()) {
                writer.member_string("why", why);
            }
        }
        writer.end_object();
    }
    writer.end_array();
    writer.key("cables");
    writer.begin_array();
    for (const LinkRecord& link : graph.link_slots()) {
        if (!link.live) {
            continue;
        }
        writer.begin_object();
        writer.member_string("key", link.key);
        writer.key("from");
        write_port(writer, graph, link.from);
        writer.key("to");
        write_port(writer, graph, link.to);
        writer.end_object();
    }
    writer.end_array();
    writer.member_integer("undo_steps", static_cast<std::int64_t>(host.tool_history().undo_steps()));
    writer.member_integer("redo_steps", static_cast<std::int64_t>(host.tool_history().redo_steps()));
    writer.end_object();
    return success(writer, json);
}

PatchReply settings_reply(PatchToolHost& host, std::string_view arguments) {
    const stx_json::ReadResult read = stx_json::read(arguments.empty() ? std::string_view("{}") : arguments);
    const Document* const document = object_of(read);
    if (document == nullptr) {
        return failure(PatchFault::invalid, "The arguments are not one JSON object.", "Give {\"node\": key}.");
    }
    const PatchDocument& patch = host.tool_document();
    const std::string key = member_string(*document, (*document).root(), "node");
    const NodeId node = patch.graph().find_node(key);
    const NodeRecord* const record = patch.graph().node(node);
    if (record == nullptr) {
        return failure(PatchFault::not_found, "The patch has no node " + key + ".",
                       "gui_host_patch lists the nodes and their keys.");
    }
    if ((*record).kind != effect_kind) {
        return failure(PatchFault::refused, (*record).title + " is not an effect: it has no settings.",
                       "Audio Settings holds the devices.");
    }
    const RackEntry* const entry = host.tool_rack().find(key);
    if (entry == nullptr || (*entry).effect == nullptr || !(*entry).given_up.empty()) {
        return failure(PatchFault::refused, (*record).title + " has no settings to read: " + why_of(entry),
                       std::string{});
    }
    const std::string waiting = host.values_refused();
    if (!waiting.empty()) {
        return failure(PatchFault::busy, (*record).title + "'s settings cannot be read now. " + waiting,
                       "Try again in a moment.");
    }
    const Effect& effect = *(*entry).effect;
    std::string json{};
    Writer writer(json);
    writer.begin_object();
    writer.member_string("node", key);
    writer.member_integer("instance", static_cast<std::int64_t>((*entry).instance));
    writer.key("parameters");
    writer.begin_array();
    for (const EffectParameter& parameter : effect.parameters()) {
        writer.begin_object();
        writer.member_string("name", parameter.name);
        writer.member_string("unit", parameter.unit);
        member_number(writer, "minimum", parameter.minimum);
        member_number(writer, "maximum", parameter.maximum);
        member_number(writer, "initial", parameter.initial);
        member_number(writer, "value", effect.parameter(parameter.id));
        writer.end_object();
    }
    writer.end_array();
    writer.end_object();
    return success(writer, json);
}

namespace {

// After a list was rolled back: the undo list follows the graph's, and the
// reply's end says what changed, which is nothing unless the graph's redo
// steps went with the list's first change.
[[nodiscard]] std::string rolled_back(PatchToolHost& host, std::size_t redo_before) {
    host.tool_history().reconcile(host.tool_document().graph());
    if (host.tool_history().redo_steps() < redo_before) {
        return " Nothing in the patch was changed, but what Undo had taken back can no longer be redone.";
    }
    return std::string(nothing_changed);
}

} // namespace

PatchReply edit_reply(PatchToolHost& host, std::string_view arguments) {
    const std::string waiting = host.edits_refused();
    if (!waiting.empty()) {
        return failure(PatchFault::busy, waiting, "Answer or close it in the window, then try again.");
    }
    const stx_json::ReadResult read = stx_json::read(arguments.empty() ? std::string_view("{}") : arguments);
    const Document* const document = object_of(read);
    if (document == nullptr) {
        return failure(PatchFault::invalid, "The arguments are not one JSON object.", "Give {\"changes\": [...]}.");
    }
    const std::optional<JsonRef> changes = (*document).member((*document).root(), "changes");
    if (!changes.has_value() || !(*document).is(*changes, JsonKind::array) ||
        (*document).size(*changes) == 0U) {
        return failure(PatchFault::invalid, "There are no changes.", "Give {\"changes\": [...]}, one or more.");
    }
    if ((*document).size(*changes) > maximum_changes) {
        return failure(PatchFault::invalid, "There are more changes than one call takes.",
                       "Give at most " + std::to_string(maximum_changes) + ".");
    }
    NodeGraph& graph = host.tool_document().graph();
    const std::size_t redo_before = host.tool_history().redo_steps();
    Edit edit(host, *document);
    graph.begin_undo_group();
    std::size_t index = 0U;
    for (std::optional<JsonRef> change = (*document).first(*changes); change.has_value();
         change = (*document).next(*change)) {
        ++index;
        PatchReply refused = edit.apply(*change);
        if (refused.fault != PatchFault::none) {
            static_cast<void>(graph.rollback_undo_group());
            edit.forget_placed();
            refused.message = "Change " + std::to_string(index) + ": " + refused.message +
                              rolled_back(host, redo_before);
            return refused;
        }
    }
    // The values go in before the group closes, so that one the effect
    // refuses takes the whole list back.
    const std::vector<ValueChange> asked = edit.values();
    ValuesSet set = set_values(host, std::move(edit.values()));
    if (!set.refused.empty()) {
        static_cast<void>(graph.rollback_undo_group());
        static_cast<void>(set_values(host, reverted(set.made)));
        edit.forget_placed();
        const std::string after = rolled_back(host, redo_before);
        const std::size_t first = set.refused.front();
        const ValueChange& value = asked[first];
        const NodeRecord* const record = graph.node(graph.find_node(value.key));
        const std::string title = record != nullptr ? (*record).title : value.key;
        return failure(PatchFault::refused,
                       "Change " + std::to_string(edit.value_changes()[first]) + ": " + title +
                           " did not take the value " + value_text(value.after) + "." + after,
                       "gui_host_settings lists what it holds.");
    }
    static_cast<void>(graph.end_undo_group());
    if (edit.graph_changed()) {
        host.patch_edited(edit.removed());
    }
    host.tool_history().record(graph, std::move(set.made));
    std::string json{};
    Writer writer(json);
    writer.begin_object();
    writer.member_integer("applied", static_cast<std::int64_t>(index));
    writer.key("placed");
    writer.begin_object();
    for (const std::pair<std::string, std::string>& placed : edit.placed()) {
        writer.member_string(placed.first, placed.second);
    }
    writer.end_object();
    writer.member_integer("undo_steps", static_cast<std::int64_t>(host.tool_history().undo_steps()));
    writer.end_object();
    return success(writer, json);
}

} // namespace gui_forms::gui_host
