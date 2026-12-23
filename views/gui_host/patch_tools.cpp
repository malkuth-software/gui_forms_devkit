#include "patch_tools.hpp"

#include <stxlib/json.hpp>
#include <stxlib/optional.hpp>
#include <stxlib/text.hpp>
#include <stxlib/text_view.hpp>

#include <array>
#include <cmath>
#include <cstdio>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace gui_forms::gui_host {
namespace {

using stxlib::JsonDocument;
using stxlib::JsonKind;
using stxlib::JsonRef;
using stxlib::Optional;
using stxlib::TextView;

// The most changes one call applies.
constexpr std::size_t maximum_changes = 256U;
constexpr std::string_view nothing_changed = " Nothing was changed.";

// `text` as STXlib text, or empty when it is not UTF-8.
[[nodiscard]] TextView view_of(std::string_view text) noexcept {
    const stxlib::OperationResult<TextView> checked = stxlib::validate_utf8(text.data(), text.size());
    const TextView view = checked.succeeded() ? *checked.value() : TextView();
    return view;
}

// A number as people write it: "-60", "0.5".
[[nodiscard]] std::string number_text(double value) {
    std::array<char, 32> buffer{};
    const int written = std::snprintf(buffer.data(), buffer.size(), "%g", value);
    std::string text = written > 0 ? std::string(buffer.data(), static_cast<std::size_t>(written)) : std::string{};
    return text;
}

[[nodiscard]] std::string string_of(const TextView text) {
    std::string copy(text.data(), text.count());
    return copy;
}

// JSON text written through STXlib's writer.
class Writer final {
public:
    Writer() : writer_(text_) {}
    Writer(const Writer&) = delete;
    Writer& operator=(const Writer&) = delete;

    [[nodiscard]] stxlib::JsonWriter& operator*() noexcept { return writer_; }
    [[nodiscard]] stxlib::JsonWriter* operator->() noexcept { return &writer_; }
    void text(std::string_view name, std::string_view value) noexcept {
        writer_.key(view_of(name));
        writer_.string(view_of(value));
    }
    [[nodiscard]] std::string finished() const {
        std::string json = writer_.complete() && !writer_.failed() ? string_of(text_.view()) : std::string{};
        return json;
    }

private:
    stxlib::Utf8String text_{};
    stxlib::JsonWriter writer_;
};

[[nodiscard]] PatchReply failure(PatchFault fault, std::string message, std::string hint) {
    PatchReply reply{};
    reply.fault = fault;
    reply.message = std::move(message);
    reply.hint = std::move(hint);
    return reply;
}

[[nodiscard]] PatchReply success(const Writer& writer) {
    PatchReply reply{};
    reply.json = writer.finished();
    if (reply.json.empty()) {
        return failure(PatchFault::invalid, "The reply could not be written.", std::string{});
    }
    return reply;
}

// The arguments as a document; a refusal when they are not one JSON object.
class Arguments final {
public:
    explicit Arguments(std::string_view text)
        : result_(JsonDocument::read(text.empty() ? TextView("{}") : view_of(text))) {}

    [[nodiscard]] const JsonDocument* document() const noexcept {
        const JsonDocument* const read = result_.document();
        if (read == nullptr || !(*read).is((*read).root(), JsonKind::object)) {
            return nullptr;
        }
        return read;
    }

private:
    stxlib::JsonReadResult result_;
};

[[nodiscard]] std::string member_string(const JsonDocument& document, JsonRef object, TextView name) {
    const Optional<TextView> text = document.member_text(object, name);
    std::string found = text.present() ? string_of(*text.value()) : std::string{};
    return found;
}

[[nodiscard]] Optional<double> member_number(const JsonDocument& document, JsonRef object, TextView name) {
    const Optional<JsonRef> value = document.member(object, name);
    if (!value.present()) {
        return Optional<double>{};
    }
    return document.number(*value.value());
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
    writer->begin_object();
    writer.text("node", node != nullptr ? std::string_view((*node).key) : std::string_view{});
    writer.text("port", record != nullptr ? std::string_view((*record).name) : std::string_view{});
    writer->end_object();
}

// -- the edits ----------------------------------------------------------------------------

// A change that is not the graph's: applied once the graph's changes are in.
struct Later final {
    enum class Kind : std::uint8_t { bypass, set };
    Kind kind{Kind::bypass};
    NodeId node{};
    bool bypassed{};
    std::string key{};
    std::uint32_t parameter{};
    double value{};
};

class Edit final {
public:
    Edit(PatchToolHost& host, const JsonDocument& document)
        : host_(host), document_(document), patch_(host.tool_document()), graph_(patch_.graph()) {}

    // One change; a refusal names what is wrong.
    [[nodiscard]] PatchReply apply(JsonRef change);

    [[nodiscard]] bool graph_changed() const noexcept { return graph_changed_; }
    [[nodiscard]] bool removed() const noexcept { return removed_; }
    [[nodiscard]] const std::vector<Later>& later() const noexcept { return later_; }
    [[nodiscard]] const std::vector<std::pair<std::string, std::string>>& placed() const noexcept { return placed_; }

private:
    [[nodiscard]] PatchReply node_of(JsonRef change, TextView name, NodeId& node) const;
    [[nodiscard]] PatchReply port_of(JsonRef change, TextView name, PortDirection direction, PortRef& port) const;
    [[nodiscard]] PatchReply effect_entry(NodeId node, RackEntry*& entry);
    [[nodiscard]] PatchReply place(JsonRef change);
    [[nodiscard]] PatchReply move(JsonRef change);
    [[nodiscard]] PatchReply remove(JsonRef change);
    [[nodiscard]] PatchReply connect(JsonRef change);
    [[nodiscard]] PatchReply disconnect(JsonRef change);
    [[nodiscard]] PatchReply bypass(JsonRef change);
    [[nodiscard]] PatchReply set(JsonRef change);

    PatchToolHost& host_;
    const JsonDocument& document_;
    PatchDocument& patch_;
    NodeGraph& graph_;
    std::map<std::string, NodeId, std::less<>> aliases_{};
    std::vector<std::pair<std::string, std::string>> placed_{};
    std::vector<Later> later_{};
    bool graph_changed_{};
    bool removed_{};
};

PatchReply Edit::node_of(JsonRef change, TextView name, NodeId& node) const {
    const std::string key = member_string(document_, change, name);
    if (key.empty()) {
        return failure(PatchFault::invalid, "It names no node.", "Give a node's key, as gui_host_patch lists them.");
    }
    const std::map<std::string, NodeId, std::less<>>::const_iterator alias = aliases_.find(key);
    node = alias != aliases_.end() ? (*alias).second : graph_.find_node(key);
    if (graph_.node(node) == nullptr) {
        return failure(PatchFault::not_found, "The patch has no node " + key + ".",
                       "gui_host_patch lists the nodes and their keys.");
    }
    return PatchReply{};
}

// {"node": key, "port": name}; without a name, the node's first port of
// `direction`.
PatchReply Edit::port_of(JsonRef change, TextView name, PortDirection direction, PortRef& port) const {
    const Optional<JsonRef> place = document_.member(change, name);
    if (!place.present() || !document_.is(*place.value(), JsonKind::object)) {
        return failure(PatchFault::invalid, "It names no port.", "A port is {\"node\": key, \"port\": name}.");
    }
    NodeId node{};
    const PatchReply found = node_of(*place.value(), "node", node);
    if (found.fault != PatchFault::none) {
        return found;
    }
    const NodeRecord& record = *graph_.node(node);
    const std::string wanted = member_string(document_, *place.value(), "port");
    for (std::size_t index = 0U; index < record.ports.size(); ++index) {
        const PortRecord& candidate = record.ports[index];
        const bool chosen = wanted.empty() ? candidate.direction == direction : candidate.name == wanted;
        if (chosen) {
            port = PortRef{node, PortIndex{static_cast<std::uint32_t>(index)}};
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
    const Optional<JsonRef> effect = document_.member(change, "effect");
    if (!effect.present() || !document_.is(*effect.value(), JsonKind::object)) {
        return failure(PatchFault::invalid, "It names no effect.",
                       "An effect is {\"format\", \"class_id\"}, as gui_host_effects lists them.");
    }
    const std::string format = member_string(document_, *effect.value(), "format");
    const std::string class_id = member_string(document_, *effect.value(), "class_id");
    const Optional<double> x = member_number(document_, change, "x");
    const Optional<double> y = member_number(document_, change, "y");
    if (!x.present() || !y.present() || !std::isfinite(*x.value()) || !std::isfinite(*y.value())) {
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
    stxlib::Optional<PortRef> from{};
    if (document_.member(change, "after").present()) {
        PortRef output{};
        const PatchReply found = port_of(change, "after", PortDirection::output, output);
        if (found.fault != PatchFault::none) {
            return found;
        }
        from.set(output);
    }
    NodeId added{};
    const Outcome outcome = patch_.add_effect(*chosen, WorldPoint{*x.value(), *y.value()}, from, added);
    if (!outcome.succeeded()) {
        return failure(PatchFault::refused, std::string(outcome.reason()), std::string{});
    }
    graph_changed_ = true;
    const std::string key = (*graph_.node(added)).key;
    const std::string alias = member_string(document_, change, "as");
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
    const Optional<double> x = member_number(document_, change, "x");
    const Optional<double> y = member_number(document_, change, "y");
    if (!x.present() || !y.present() || !std::isfinite(*x.value()) || !std::isfinite(*y.value())) {
        return failure(PatchFault::invalid, "It gives no place.", "A place is \"x\" and \"y\", in patch units.");
    }
    const WorldRect bounds = (*graph_.node(node)).bounds;
    const WorldPoint delta{*x.value() - bounds.x, *y.value() - bounds.y};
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
    const Optional<JsonRef> on = document_.member(change, "on");
    const Optional<bool> bypassed = on.present() ? document_.boolean(*on.value()) : Optional<bool>{};
    if (!bypassed.present()) {
        return failure(PatchFault::invalid, "It does not say whether to bypass.", "Give \"on\": true or false.");
    }
    Later next{};
    next.kind = Later::Kind::bypass;
    next.node = node;
    next.bypassed = *bypassed.value();
    later_.push_back(std::move(next));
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
    const std::string name = member_string(document_, change, "name");
    const Optional<double> value = member_number(document_, change, "value");
    if (name.empty() || !value.present()) {
        return failure(PatchFault::invalid, "It names no parameter or gives no value.",
                       "Give \"name\" and \"value\", as gui_host_settings lists them.");
    }
    for (const EffectParameter& parameter : (*(*entry).effect).parameters()) {
        if (parameter.name != name) {
            continue;
        }
        if (!(*value.value() >= parameter.minimum && *value.value() <= parameter.maximum)) {
            std::string range =
                name + " takes " + number_text(parameter.minimum) + " to " + number_text(parameter.maximum);
            if (!parameter.unit.empty()) {
                range.append(" " + parameter.unit);
            }
            return failure(PatchFault::refused, range + ".", std::string{});
        }
        Later next{};
        next.kind = Later::Kind::set;
        next.node = node;
        next.key = (*graph_.node(node)).key;
        next.parameter = parameter.id;
        next.value = *value.value();
        later_.push_back(std::move(next));
        return PatchReply{};
    }
    return failure(PatchFault::not_found, title + " has no parameter " + name + ".",
                   "gui_host_settings lists its parameters.");
}

PatchReply Edit::apply(JsonRef change) {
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

PatchReply effects_reply(EffectRack& rack) {
    Writer writer{};
    writer->begin_object();
    writer->key("effects");
    writer->begin_array();
    for (const EffectDescription& description : rack.catalogue().effects()) {
        writer->begin_object();
        writer.text("format", description.identity.format);
        writer.text("class_id", description.identity.class_id);
        writer.text("name", description.identity.name);
        writer.text("vendor", description.vendor);
        writer->end_object();
    }
    writer->end_array();
    writer->key("refused");
    writer->begin_array();
    for (const EffectRefusal& refusal : rack.catalogue().refusals()) {
        writer->begin_object();
        writer.text("looked_at", refusal.looked_at);
        writer.text("reason", refusal.reason);
        writer->end_object();
    }
    writer->end_array();
    writer->end_object();
    return success(writer);
}

PatchReply patch_reply(PatchToolHost& host) {
    const PatchDocument& patch = host.tool_document();
    const NodeGraph& graph = patch.graph();
    EffectRack& rack = host.tool_rack();
    const Chain chain = patch.chain();
    Writer writer{};
    writer->begin_object();
    writer->key("audio");
    writer->begin_object();
    writer.text("state", host.audio_state());
    writer->end_object();
    writer->key("route");
    writer->begin_object();
    writer->member_boolean("complete", chain.effects() != nullptr);
    if (chain.effects() == nullptr) {
        writer.text("why", chain.reason());
    } else {
        writer->key("effects");
        writer->begin_array();
        for (const NodeId node : *chain.effects()) {
            writer->string(view_of((*graph.node(node)).key));
        }
        writer->end_array();
    }
    writer->end_object();
    writer->key("nodes");
    writer->begin_array();
    for (const NodeRecord& node : graph.node_slots()) {
        if (!node.live) {
            continue;
        }
        const NodeId id = graph.find_node(node.key);
        writer->begin_object();
        writer.text("key", node.key);
        writer.text("kind", node.kind);
        writer.text("title", node.title);
        writer->member_number("x", node.bounds.x);
        writer->member_number("y", node.bounds.y);
        writer->key("ports");
        writer->begin_array();
        for (std::size_t index = 0U; index < node.ports.size(); ++index) {
            const PortRecord& port = node.ports[index];
            writer->begin_object();
            writer.text("name", port.name);
            writer.text("direction", port.direction == PortDirection::input ? "input" : "output");
            writer->end_object();
        }
        writer->end_array();
        if (node.kind == effect_kind) {
            const RackEntry* const entry = rack.find(node.key);
            const EffectIdentity identity = patch.identity(id);
            if (entry != nullptr) {
                writer->member_integer("instance", static_cast<std::int64_t>((*entry).instance));
                writer->member_boolean("bypassed", (*entry).bypassed);
            }
            writer->key("effect");
            writer->begin_object();
            writer.text("format", identity.format);
            writer.text("class_id", identity.class_id);
            writer->end_object();
            writer.text("state", state_of(entry));
            const std::string why = why_of(entry);
            if (!why.empty()) {
                writer.text("why", why);
            }
        }
        writer->end_object();
    }
    writer->end_array();
    writer->key("cables");
    writer->begin_array();
    for (const LinkRecord& link : graph.link_slots()) {
        if (!link.live) {
            continue;
        }
        writer->begin_object();
        writer.text("key", link.key);
        writer->key("from");
        write_port(writer, graph, link.from);
        writer->key("to");
        write_port(writer, graph, link.to);
        writer->end_object();
    }
    writer->end_array();
    writer->member_integer("undo_steps", static_cast<std::int64_t>(graph.undo_steps()));
    writer->member_integer("redo_steps", static_cast<std::int64_t>(graph.redo_steps()));
    writer->end_object();
    return success(writer);
}

PatchReply settings_reply(PatchToolHost& host, std::string_view arguments) {
    const Arguments read(arguments);
    const JsonDocument* const document = read.document();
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
    const Effect& effect = *(*entry).effect;
    Writer writer{};
    writer->begin_object();
    writer.text("node", key);
    writer->member_integer("instance", static_cast<std::int64_t>((*entry).instance));
    writer->key("parameters");
    writer->begin_array();
    for (const EffectParameter& parameter : effect.parameters()) {
        writer->begin_object();
        writer.text("name", parameter.name);
        writer.text("unit", parameter.unit);
        writer->member_number("minimum", parameter.minimum);
        writer->member_number("maximum", parameter.maximum);
        writer->member_number("initial", parameter.initial);
        writer->member_number("value", effect.parameter(parameter.id));
        writer->end_object();
    }
    writer->end_array();
    writer->end_object();
    return success(writer);
}

PatchReply edit_reply(PatchToolHost& host, std::string_view arguments) {
    const std::string waiting = host.edits_refused();
    if (!waiting.empty()) {
        return failure(PatchFault::busy, waiting, "Answer or close it in the window, then try again.");
    }
    const Arguments read(arguments);
    const JsonDocument* const document = read.document();
    if (document == nullptr) {
        return failure(PatchFault::invalid, "The arguments are not one JSON object.", "Give {\"changes\": [...]}.");
    }
    const Optional<JsonRef> changes = (*document).member((*document).root(), "changes");
    if (!changes.present() || !(*document).is(*changes.value(), JsonKind::array) ||
        (*document).child_count(*changes.value()) == 0U) {
        return failure(PatchFault::invalid, "There are no changes.", "Give {\"changes\": [...]}, one or more.");
    }
    if ((*document).child_count(*changes.value()) > maximum_changes) {
        return failure(PatchFault::invalid, "There are more changes than one call takes.",
                       "Give at most " + std::to_string(maximum_changes) + ".");
    }
    NodeGraph& graph = host.tool_document().graph();
    Edit edit(host, *document);
    graph.begin_undo_group();
    std::size_t index = 0U;
    for (Optional<JsonRef> change = (*document).first_child(*changes.value()); change.present();
         change = (*document).next_sibling(*change.value())) {
        ++index;
        PatchReply refused = edit.apply(*change.value());
        if (refused.fault != PatchFault::none) {
            static_cast<void>(graph.rollback_undo_group());
            refused.message = "Change " + std::to_string(index) + ": " + refused.message + std::string(nothing_changed);
            return refused;
        }
    }
    static_cast<void>(graph.end_undo_group());
    if (edit.graph_changed()) {
        host.patch_edited(edit.removed());
    }
    bool settings = false;
    for (const Later& next : edit.later()) {
        if (next.kind == Later::Kind::bypass) {
            const std::vector<NodeId> nodes{next.node};
            host.set_bypassed(nodes, next.bypassed);
            continue;
        }
        RackEntry* const entry = host.tool_rack().find(next.key);
        if (entry != nullptr && (*entry).effect != nullptr) {
            static_cast<void>((*(*entry).effect).set_parameter(next.parameter, next.value));
            settings = true;
        }
    }
    if (settings) {
        host.settings_changed();
    }
    Writer writer{};
    writer->begin_object();
    writer->member_integer("applied", static_cast<std::int64_t>(index));
    writer->key("placed");
    writer->begin_object();
    for (const std::pair<std::string, std::string>& placed : edit.placed()) {
        writer.text(placed.first, placed.second);
    }
    writer->end_object();
    writer->member_integer("undo_steps", static_cast<std::int64_t>(graph.undo_steps()));
    writer->end_object();
    return success(writer);
}

} // namespace gui_forms::gui_host
