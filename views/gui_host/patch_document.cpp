#include "patch_document.hpp"

#include <stx_json/json.hpp>
#include <stx_json/writer.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <ios>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <variant>
#include <vector>

namespace gui_forms::gui_host {
namespace {

// -- the nodes ----------------------------------------------------------------------------

constexpr double node_width = 180.0;
constexpr double node_height = 76.0;
constexpr double least_node_extent = 24.0;
constexpr double greatest_node_extent = 2000.0;
constexpr std::size_t maximum_title_bytes = 128U;
constexpr std::size_t maximum_identity_bytes = 512U;
constexpr std::string_view format_property = "format";
constexpr std::string_view class_property = "class";
constexpr std::string_view effect_prefix = "effect-";
// Every node that takes sound takes it at its first port; Input gives it at
// its first.
constexpr PortIndex input_port{0U};
constexpr PortIndex source_output_port{0U};

[[nodiscard]] PortRecord make_port(std::string name, PortDirection direction) {
    PortRecord port{};
    port.name = std::move(name);
    port.direction = direction;
    port.side = direction == PortDirection::input ? PortSide::left : PortSide::right;
    port.offset = 0.65;
    // The socket's type is its channel count, so only alike layouts link.
    port.socket_type = static_cast<std::uint16_t>(bus_channels);
    return port;
}

[[nodiscard]] WorldRect bounds_at(WorldPoint at) noexcept {
    const WorldRect bounds{at.x, at.y, node_width, node_height};
    return bounds;
}

[[nodiscard]] NodeSpec input_spec(WorldPoint at) {
    NodeSpec spec{};
    spec.key = input_key;
    spec.kind = input_kind;
    spec.title = "Input";
    spec.bounds = bounds_at(at);
    spec.ports.push_back(make_port("Main", PortDirection::output));
    return spec;
}

[[nodiscard]] NodeSpec output_spec(WorldPoint at) {
    NodeSpec spec{};
    spec.key = output_key;
    spec.kind = output_kind;
    spec.title = "Output";
    spec.bounds = bounds_at(at);
    spec.ports.push_back(make_port("Main", PortDirection::input));
    return spec;
}

[[nodiscard]] NodeSpec effect_spec(const EffectIdentity& identity, std::string key, WorldPoint at) {
    NodeSpec spec{};
    spec.key = std::move(key);
    spec.kind = effect_kind;
    spec.title = identity.name.empty() ? std::string("Effect") : identity.name;
    spec.bounds = bounds_at(at);
    spec.ports.push_back(make_port("Main in", PortDirection::input));
    spec.ports.push_back(make_port("Main out", PortDirection::output));
    spec.properties.push_back(NodeProperty{std::string(format_property), identity.format});
    spec.properties.push_back(NodeProperty{std::string(class_property), identity.class_id});
    return spec;
}

[[nodiscard]] bool same_port(const PortRecord& left, const PortRecord& right) noexcept {
    const bool same = left.name == right.name && left.direction == right.direction && left.side == right.side &&
                      left.offset == right.offset && left.socket_type == right.socket_type;
    return same;
}

// The number in an effect's key as this program writes it: decimal, from 1,
// with no leading zero. Nothing for any other key.
[[nodiscard]] std::optional<std::uint32_t> effect_number(std::string_view key) noexcept {
    if (!key.starts_with(effect_prefix)) {
        return std::nullopt;
    }
    const std::string_view digits = key.substr(effect_prefix.size());
    if (digits.empty() || digits.front() == '0') {
        return std::nullopt;
    }
    std::uint32_t number = 0U;
    const char* const end = digits.data() + digits.size();
    const std::from_chars_result parsed = std::from_chars(digits.data(), end, number);
    if (parsed.ec != std::errc{} || parsed.ptr != end) {
        return std::nullopt;
    }
    return number;
}

// -- walking the chain --------------------------------------------------------------------

[[nodiscard]] bool is_effect(const NodeRecord& node) noexcept {
    const bool effect = node.kind == effect_kind;
    return effect;
}

// The node whose cable feeds `node`; nothing when its input is free or it
// has none.
[[nodiscard]] std::optional<NodeId> feeder(const NodeGraph& graph, NodeId node) noexcept {
    const PortRef into{node, input_port};
    const PortRecord* const port = graph.port(into);
    if (port == nullptr || (*port).direction != PortDirection::input) {
        return std::nullopt;
    }
    const LinkRecord* const link = graph.link(graph.link_into(into));
    if (link == nullptr) {
        return std::nullopt;
    }
    const NodeId source = (*link).from.node;
    return source;
}

// Whether following the cables back from `start` reaches `sought`. Every
// node has one input, so the walk visits each node at most once before it
// ends or repeats; the count stops a repeat.
[[nodiscard]] bool fed_by(const NodeGraph& graph, NodeId start, NodeId sought) noexcept {
    std::optional<NodeId> at = feeder(graph, start);
    for (std::size_t visited = 0U; at.has_value() && visited < graph.node_count(); ++visited) {
        if (*at == sought) {
            return true;
        }
        at = feeder(graph, *at);
    }
    return false;
}

// -- checking a layout --------------------------------------------------------------------

constexpr std::string_view layout_word = "gui-host-layout ";
// 2 keeps the effects' settings; 1 kept none, and is still read. A GUI_Host
// that reads only 1 refuses a file of 2 whole, saying a newer version wrote
// it, and changes nothing.
constexpr std::string_view layout_version = "2";
constexpr std::string_view settingless_version = "1";
constexpr std::string_view view_word = "view ";
constexpr std::string_view settings_word = "settings ";
constexpr std::size_t maximum_unit_bytes = 64U;
// The view is written in whole thousandths.
constexpr double view_steps = 1000.0;
constexpr std::string_view damaged = "This is not a GUI_Host layout, or it is damaged.";

// Takes one line and its end from the front of `rest`, without a carriage
// return; nothing when no line end is left.
[[nodiscard]] std::optional<std::string_view> take_line(std::string_view& rest) noexcept {
    const std::size_t end = rest.find('\n');
    if (end == std::string_view::npos) {
        return std::nullopt;
    }
    std::string_view line = rest.substr(0U, end);
    rest.remove_prefix(end + 1U);
    if (line.ends_with('\r')) {
        line.remove_suffix(1U);
    }
    return line;
}

// The text between `word` and the closing semicolon; nothing when the line
// has neither.
[[nodiscard]] std::optional<std::string_view> statement_body(std::string_view line, std::string_view word) noexcept {
    if (!line.starts_with(word) || !line.ends_with(';')) {
        return std::nullopt;
    }
    std::string_view body = line.substr(word.size());
    body.remove_suffix(1U);
    return body;
}

// Reads "<x> <y> <zoom>" in thousandths, within the graph's own extent and
// the canvas's zoom.
[[nodiscard]] std::optional<SceneViewTransform> read_view(std::string_view body) noexcept {
    std::array<std::int64_t, 3> values{};
    const char* at = body.data();
    const char* const end = body.data() + body.size();
    for (std::size_t index = 0U; index < values.size(); ++index) {
        if (index > 0U) {
            if (at == end || *at != ' ') {
                return std::nullopt;
            }
            ++at;
        }
        const std::from_chars_result parsed = std::from_chars(at, end, values[index]);
        if (parsed.ec != std::errc{}) {
            return std::nullopt;
        }
        at = parsed.ptr;
    }
    if (at != end) {
        return std::nullopt;
    }
    SceneViewTransform view{};
    view.origin.x = static_cast<double>(values[0]) / view_steps;
    view.origin.y = static_cast<double>(values[1]) / view_steps;
    view.zoom = static_cast<double>(values[2]) / view_steps;
    const SceneZoomRange range{};
    const bool within = std::fabs(view.origin.x) <= maximum_graph_coordinate &&
                        std::fabs(view.origin.y) <= maximum_graph_coordinate && view.zoom >= range.minimum &&
                        view.zoom <= range.maximum;
    if (!within) {
        return std::nullopt;
    }
    return view;
}

// "<key> {"bypass": b, "values": [{"name", "unit", "value"}, ...]}": an
// effect's settings, its values as written, whatever the effect now takes.
[[nodiscard]] std::optional<EffectSettings> read_settings(std::string_view body) {
    const std::size_t space = body.find(' ');
    if (space == std::string_view::npos || space == 0U) {
        return std::nullopt;
    }
    EffectSettings settings{};
    settings.key.assign(body.substr(0U, space));
    const stx_json::ReadResult read = stx_json::read(body.substr(space + 1U));
    const stx_json::Document* const document = read.document();
    if (document == nullptr || !(*document).is((*document).root(), stx_json::Kind::object)) {
        return std::nullopt;
    }
    const stx_json::ValueRef root = (*document).root();
    const std::optional<stx_json::ValueRef> bypass = (*document).member(root, "bypass");
    const std::optional<bool> bypassed = bypass.has_value() ? (*document).boolean(*bypass) : std::nullopt;
    const std::optional<stx_json::ValueRef> values = (*document).member(root, "values");
    if (!bypassed.has_value() || !values.has_value() || !(*document).is(*values, stx_json::Kind::array) ||
        (*document).size(*values) > maximum_saved_values) {
        return std::nullopt;
    }
    settings.bypassed = *bypassed;
    for (std::optional<stx_json::ValueRef> held = (*document).first(*values); held.has_value();
         held = (*document).next(*held)) {
        const std::optional<stx_json::ValueRef> name = (*document).member(*held, "name");
        const std::optional<stx_json::ValueRef> unit = (*document).member(*held, "unit");
        const std::optional<stx_json::ValueRef> value = (*document).member(*held, "value");
        const std::optional<std::string_view> name_text = name.has_value() ? (*document).string(*name) : std::nullopt;
        const std::optional<std::string_view> unit_text = unit.has_value() ? (*document).string(*unit) : std::nullopt;
        const std::optional<double> number = value.has_value() ? (*document).number(*value) : std::nullopt;
        if (!name_text.has_value() || (*name_text).empty() || (*name_text).size() > maximum_title_bytes ||
            !unit_text.has_value() || (*unit_text).size() > maximum_unit_bytes || !number.has_value() ||
            !std::isfinite(*number)) {
            return std::nullopt;
        }
        settings.values.push_back(
            SavedValue{.name = std::string(*name_text), .unit = std::string(*unit_text), .value = *number});
    }
    return settings;
}

// Nothing when the writer refuses a value.
[[nodiscard]] std::optional<std::string> settings_line(const EffectSettings& settings) {
    std::string json{};
    stx_json::Writer writer(json);
    writer.begin_object();
    writer.member_boolean("bypass", settings.bypassed);
    writer.key("values");
    writer.begin_array();
    for (const SavedValue& value : settings.values) {
        writer.begin_object();
        writer.member_string("name", value.name);
        writer.member_string("unit", value.unit);
        writer.key("value");
        writer.number(value.value);
        writer.end_object();
    }
    writer.end_array();
    writer.end_object();
    if (writer.error() != stx_json::WriteError::none) {
        return std::nullopt;
    }
    return std::string(settings_word) + settings.key + " " + json + ";\n";
}

// Whether `node` is one this program makes: its ports as they are made here,
// its size sensible, and its properties the ones its kind has.
[[nodiscard]] bool node_as_made(const NodeRecord& node, const NodeSpec& made) noexcept {
    if (node.kind != made.kind || node.ports.size() != made.ports.size() ||
        node.properties.size() != made.properties.size()) {
        return false;
    }
    for (std::size_t index = 0U; index < node.ports.size(); ++index) {
        if (!same_port(node.ports[index], made.ports[index])) {
            return false;
        }
    }
    for (std::size_t index = 0U; index < node.properties.size(); ++index) {
        const NodeProperty& property = node.properties[index];
        if (property.name != made.properties[index].name || property.value.empty() ||
            property.value.size() > maximum_identity_bytes) {
            return false;
        }
    }
    const bool sized = node.bounds.width >= least_node_extent && node.bounds.width <= greatest_node_extent &&
                       node.bounds.height >= least_node_extent && node.bounds.height <= greatest_node_extent;
    const bool titled = !node.title.empty() && node.title.size() <= maximum_title_bytes;
    return sized && titled;
}

// Why the graph is not a patch of this program; empty when it is one.
// `last_effect` is given the largest effect number.
[[nodiscard]] std::string graph_problem(const NodeGraph& graph, std::uint32_t& last_effect) {
    const NodeSpec input = input_spec(WorldPoint{});
    const NodeSpec output = output_spec(WorldPoint{});
    const NodeSpec effect = effect_spec(EffectIdentity{}, std::string{}, WorldPoint{});
    std::size_t ends = 0U;
    std::size_t effects = 0U;
    const std::span<const NodeRecord> nodes = graph.node_slots();
    for (std::size_t slot = 0U; slot < nodes.size(); ++slot) {
        const NodeRecord& node = nodes[slot];
        if (!node.live) {
            continue;
        }
        if (node.key == input_key || node.key == output_key) {
            const bool is_input = node.key == input_key;
            if (!node_as_made(node, is_input ? input : output)) {
                return std::string("The layout's ") + (is_input ? "Input" : "Output") + " node is damaged.";
            }
            ++ends;
            continue;
        }
        const std::optional<std::uint32_t> number = effect_number(node.key);
        if (!number.has_value() || !node_as_made(node, effect)) {
            return "The layout has a node this program does not make.";
        }
        last_effect = std::max(last_effect, *number);
        ++effects;
        if (fed_by(graph, NodeId{static_cast<std::uint32_t>(slot), node.generation},
                   NodeId{static_cast<std::uint32_t>(slot), node.generation})) {
            return "The layout has a cable loop.";
        }
    }
    if (ends != 2U) {
        return "The layout has no Input or no Output.";
    }
    if (effects > maximum_effects) {
        return "The layout has more effects than this program shows.";
    }
    // Inputs take one cable by the graph's own rule; outputs by this
    // program's. A flag for each node: none has two outputs.
    std::vector<bool> given(nodes.size(), false);
    for (const LinkRecord& link : graph.link_slots()) {
        if (!link.live) {
            continue;
        }
        if (given[link.from.node.index]) {
            return "The layout splits one output into several cables, which this program does not do.";
        }
        given[link.from.node.index] = true;
    }
    return std::string{};
}

// -- the undo group -----------------------------------------------------------------------

// Several edits as one undo step; ended on every exit.
class UndoGroup final {
public:
    explicit UndoGroup(NodeGraph& graph) noexcept : graph_(graph) { graph_.begin_undo_group(); }
    ~UndoGroup() { static_cast<void>(graph_.end_undo_group()); }
    UndoGroup(const UndoGroup&) = delete;
    UndoGroup& operator=(const UndoGroup&) = delete;

private:
    NodeGraph& graph_;
};

// The graph's own document as text.
[[nodiscard]] std::string graph_text(const NodeGraph& graph) {
    const GraphSaveResult measured = graph.save(std::span<char>{});
    std::string text(measured.required, '\0');
    const GraphSaveResult written = graph.save(std::span<char>(text.data(), text.size()));
    text.resize(written.status == GraphSaveStatus::ok ? written.written : 0U);
    return text;
}

[[nodiscard]] std::filesystem::path path_of(const std::string& utf8) {
    const std::u8string encoded(utf8.begin(), utf8.end());
    std::filesystem::path path(encoded);
    return path;
}

} // namespace

// -- results ------------------------------------------------------------------------------

std::string_view link_refusal_text(LinkRefusal refusal) noexcept {
    switch (refusal) {
    case LinkRefusal::none: return "";
    case LinkRefusal::same_node: return "A node cannot feed itself.";
    case LinkRefusal::other_channels:
        return "The two ports have different channels, and nothing converts between them.";
    case LinkRefusal::input_taken:
        return "That input already has a cable, and cables are not mixed. Disconnect it first.";
    case LinkRefusal::output_taken:
        return "That output already feeds another node, and it is not split. Disconnect it first.";
    case LinkRefusal::cycle: return "That cable would feed the sound back into itself.";
    case LinkRefusal::wrong_ports: break;
    }
    return "A cable runs from an output to an input.";
}

Chain::Chain(std::variant<std::vector<NodeId>, std::string> state) : state_(std::move(state)) {}

Chain Chain::complete(std::vector<NodeId> effects) {
    return Chain(std::variant<std::vector<NodeId>, std::string>(std::move(effects)));
}

Chain Chain::broken(std::string reason) {
    return Chain(std::variant<std::vector<NodeId>, std::string>(std::move(reason)));
}

const std::vector<NodeId>* Chain::effects() const& noexcept {
    const std::vector<NodeId>* const route = std::get_if<std::vector<NodeId>>(&state_);
    return route;
}

std::string_view Chain::reason() const& noexcept {
    const std::string* const why = std::get_if<std::string>(&state_);
    if (why == nullptr) {
        return std::string_view{};
    }
    const std::string_view text(*why);
    return text;
}

LayoutCheck::LayoutCheck(std::variant<CheckedLayout, std::string> state) : state_(std::move(state)) {}

LayoutCheck LayoutCheck::accepted(CheckedLayout layout) {
    return LayoutCheck(std::variant<CheckedLayout, std::string>(std::move(layout)));
}

LayoutCheck LayoutCheck::refused(std::string reason) {
    return LayoutCheck(std::variant<CheckedLayout, std::string>(std::move(reason)));
}

const CheckedLayout* LayoutCheck::layout() const& noexcept {
    const CheckedLayout* const accepted = std::get_if<CheckedLayout>(&state_);
    return accepted;
}

std::string_view LayoutCheck::reason() const& noexcept {
    const std::string* const why = std::get_if<std::string>(&state_);
    if (why == nullptr) {
        return std::string_view{};
    }
    const std::string_view text(*why);
    return text;
}

LayoutBytes::LayoutBytes(std::variant<std::string, Failure> state) : state_(std::move(state)) {}

LayoutBytes LayoutBytes::read(std::string bytes) {
    return LayoutBytes(std::variant<std::string, Failure>(std::move(bytes)));
}

LayoutBytes LayoutBytes::failed(std::string reason) {
    return LayoutBytes(std::variant<std::string, Failure>(Failure{.reason = std::move(reason)}));
}

const std::string* LayoutBytes::bytes() const& noexcept {
    const std::string* const held = std::get_if<std::string>(&state_);
    return held;
}

std::string_view LayoutBytes::reason() const& noexcept {
    const Failure* const failure = std::get_if<Failure>(&state_);
    if (failure == nullptr) {
        return std::string_view{};
    }
    const std::string_view text((*failure).reason);
    return text;
}

// -- the layout ---------------------------------------------------------------------------

LayoutCheck check_layout(std::string_view text) {
    if (text.size() > maximum_layout_bytes) {
        return LayoutCheck::refused("The layout file is larger than this program reads.");
    }
    std::string_view rest = text;
    const std::optional<std::string_view> header = take_line(rest);
    if (!header.has_value()) {
        return LayoutCheck::refused(std::string(damaged));
    }
    const std::optional<std::string_view> version = statement_body(*header, layout_word);
    if (!version.has_value()) {
        return LayoutCheck::refused(std::string(damaged));
    }
    if (*version != layout_version && *version != settingless_version) {
        return LayoutCheck::refused("The layout was written by a version of GUI_Host this one cannot read.");
    }
    const std::optional<std::string_view> second = take_line(rest);
    if (!second.has_value()) {
        return LayoutCheck::refused(std::string(damaged));
    }
    const std::optional<std::string_view> numbers = statement_body(*second, view_word);
    if (!numbers.has_value()) {
        return LayoutCheck::refused(std::string(damaged));
    }
    const std::optional<SceneViewTransform> view = read_view(*numbers);
    if (!view.has_value()) {
        return LayoutCheck::refused(std::string(damaged));
    }

    std::vector<EffectSettings> settings{};
    std::size_t lines_before = 2U;
    for (;;) {
        std::string_view ahead = rest;
        const std::optional<std::string_view> line = take_line(ahead);
        if (!line.has_value() || !(*line).starts_with(settings_word)) {
            break;
        }
        const std::optional<std::string_view> body = statement_body(*line, settings_word);
        const std::optional<EffectSettings> read =
            body.has_value() && *version == layout_version ? read_settings(*body) : std::nullopt;
        if (!read.has_value()) {
            return LayoutCheck::refused("The layout is damaged at line " + std::to_string(lines_before + 1U) +
                                        " (its settings).");
        }
        settings.push_back(*read);
        rest = ahead;
        ++lines_before;
    }
    const std::unique_ptr<NodeGraph> scratch = std::make_unique<NodeGraph>();
    const GraphLoadResult loaded = (*scratch).load(rest);
    if (loaded.error != GraphLoadError::ok) {
        return LayoutCheck::refused("The layout is damaged at line " + std::to_string(loaded.line + lines_before) +
                                    " (" + std::string(graph_load_error_name(loaded.error)) + ").");
    }
    CheckedLayout layout{};
    std::string problem = graph_problem(*scratch, layout.last_effect);
    if (!problem.empty()) {
        return LayoutCheck::refused(std::move(problem));
    }
    // Each settings line is for an effect node of the graph, and only one.
    for (std::size_t index = 0U; index < settings.size(); ++index) {
        const NodeRecord* const node = (*scratch).node((*scratch).find_node(settings[index].key));
        bool repeated = false;
        for (std::size_t before = 0U; before < index; ++before) {
            repeated = repeated || settings[before].key == settings[index].key;
        }
        if (node == nullptr || (*node).kind != effect_kind || repeated) {
            return LayoutCheck::refused("The layout has settings for no effect of it, or twice for one.");
        }
    }
    layout.graph.assign(rest);
    layout.view = *view;
    layout.settings = std::move(settings);
    layout.keeps_settings = *version == layout_version;
    return LayoutCheck::accepted(std::move(layout));
}

// -- the document -------------------------------------------------------------------------

PatchDocument::PatchDocument() { static_cast<void>(reset()); }

// Built in a graph of its own and loaded as a file is, so replacing the
// patch has one path.
bool PatchDocument::reset() {
    const std::unique_ptr<NodeGraph> opening = std::make_unique<NodeGraph>();
    const GraphResult input = (*opening).add_node(input_spec(WorldPoint{0.0, 0.0}));
    const GraphResult output = (*opening).add_node(output_spec(WorldPoint{560.0, 0.0}));
    static_cast<void>(
        (*opening).connect(PortRef{input.node, source_output_port}, PortRef{output.node, input_port}));
    CheckedLayout layout{};
    layout.graph = graph_text(*opening);
    const bool replaced = adopt(layout);
    return replaced;
}

bool PatchDocument::adopt(const CheckedLayout& layout) {
    const GraphLoadResult loaded = graph_.load(layout.graph);
    if (loaded.error != GraphLoadError::ok) {
        return false;
    }
    last_effect_ = layout.last_effect;
    return true;
}

std::string PatchDocument::graph_document() const { return graph_text(graph_); }

std::optional<std::string> PatchDocument::layout_text(const SceneViewTransform& view,
                                                      const std::vector<EffectSettings>& settings) const {
    std::string text(layout_word);
    text.append(layout_version);
    text.append(";\n");
    text.append(view_word);
    text.append(std::to_string(std::llround(view.origin.x * view_steps)));
    text.push_back(' ');
    text.append(std::to_string(std::llround(view.origin.y * view_steps)));
    text.push_back(' ');
    // Up, so the smallest zoom still reads as within the canvas's range.
    text.append(std::to_string(static_cast<std::int64_t>(std::ceil(view.zoom * view_steps))));
    text.append(";\n");
    for (const EffectSettings& effect : settings) {
        const std::optional<std::string> line = settings_line(effect);
        if (!line.has_value()) {
            return std::nullopt;
        }
        text.append(*line);
    }
    text.append(graph_text(graph_));
    return text;
}

Outcome PatchDocument::add_effect(const EffectDescription& description, WorldPoint at,
                                  const stxlib::Optional<PortRef>& from, NodeId& added) {
    const EffectIdentity& identity = description.identity;
    if (identity.format.empty() || identity.format.size() > maximum_identity_bytes || identity.class_id.empty() ||
        identity.class_id.size() > maximum_identity_bytes || identity.name.size() > maximum_title_bytes) {
        return Outcome::refused("The effect names itself in a way a layout cannot keep.");
    }
    if (effect_count() >= maximum_effects) {
        return Outcome::refused("The patch has as many effects as it can hold.");
    }
    if (last_effect_ == std::numeric_limits<std::uint32_t>::max()) {
        return Outcome::refused("The patch has used every effect number. Save the layout and start a new one.");
    }
    const std::uint32_t number = last_effect_ + 1U;
    std::string key(effect_prefix);
    key.append(std::to_string(number));
    const UndoGroup group(graph_);
    const GraphResult result = graph_.add_node(effect_spec(identity, std::move(key), at));
    if (result.status != GraphStatus::ok) {
        return Outcome::refused("The effect could not be added (" + std::string(graph_status_name(result.status)) +
                                ").");
    }
    last_effect_ = number;
    added = result.node;
    const PortRef into{result.node, input_port};
    if (from.present() && link_refusal(*from.value(), into) == LinkRefusal::none) {
        static_cast<void>(graph_.connect(*from.value(), into));
    }
    return Outcome::done();
}

std::size_t PatchDocument::remove_effects(const std::vector<NodeId>& nodes) {
    const UndoGroup group(graph_);
    std::size_t removed = 0U;
    for (const NodeId node : nodes) {
        const NodeRecord* const record = graph_.node(node);
        if (record == nullptr || !is_effect(*record)) {
            continue;
        }
        if (graph_.remove_node(node).status == GraphStatus::ok) {
            ++removed;
        }
    }
    return removed;
}

std::size_t PatchDocument::disconnect(const std::vector<NodeId>& nodes) {
    std::vector<LinkId> cut{};
    const std::span<const LinkRecord> links = graph_.link_slots();
    for (std::size_t slot = 0U; slot < links.size(); ++slot) {
        const LinkRecord& link = links[slot];
        if (!link.live) {
            continue;
        }
        const bool touches = std::find(nodes.begin(), nodes.end(), link.from.node) != nodes.end() ||
                             std::find(nodes.begin(), nodes.end(), link.to.node) != nodes.end();
        if (touches) {
            cut.push_back(LinkId{static_cast<std::uint32_t>(slot), link.generation});
        }
    }
    const UndoGroup group(graph_);
    std::size_t removed = 0U;
    for (const LinkId link : cut) {
        if (graph_.disconnect(link).status == GraphStatus::ok) {
            ++removed;
        }
    }
    return removed;
}

bool PatchDocument::disconnect(LinkId link) {
    const bool cut = graph_.disconnect(link).status == GraphStatus::ok;
    return cut;
}

bool PatchDocument::output_linked(PortRef output) const noexcept {
    for (const LinkRecord& link : graph_.link_slots()) {
        if (link.live && link.from == output) {
            return true;
        }
    }
    return false;
}

LinkRefusal PatchDocument::link_refusal(PortRef from, PortRef to) const noexcept {
    const PortRecord* const source = graph_.port(from);
    const PortRecord* const target = graph_.port(to);
    const bool ports = source != nullptr && target != nullptr && (*source).direction == PortDirection::output &&
                       (*target).direction == PortDirection::input;
    if (!ports) {
        return LinkRefusal::wrong_ports;
    }
    if (from.node == to.node) {
        return LinkRefusal::same_node;
    }
    if ((*source).socket_type != (*target).socket_type) {
        return LinkRefusal::other_channels;
    }
    if (graph_.link(graph_.link_into(to)) != nullptr) {
        return LinkRefusal::input_taken;
    }
    if (output_linked(from)) {
        return LinkRefusal::output_taken;
    }
    if (fed_by(graph_, from.node, to.node)) {
        return LinkRefusal::cycle;
    }
    return LinkRefusal::none;
}

Chain PatchDocument::chain() const {
    const NodeId input = graph_.find_node(input_key);
    std::vector<NodeId> route{};
    NodeId at = graph_.find_node(output_key);
    for (std::size_t visited = 0U; visited < graph_.node_count(); ++visited) {
        const std::optional<NodeId> source = feeder(graph_, at);
        if (!source.has_value()) {
            const NodeRecord* const open = graph_.node(at);
            const std::string title = open != nullptr ? (*open).title : std::string("Output");
            return Chain::broken("Nothing feeds " + title + ". Run a cable from Input to Output.");
        }
        if (*source == input) {
            std::reverse(route.begin(), route.end());
            return Chain::complete(std::move(route));
        }
        route.push_back(*source);
        at = *source;
    }
    return Chain::broken("The cables run in a loop that never reaches Input.");
}

EffectIdentity PatchDocument::identity(NodeId node) const {
    EffectIdentity identity{};
    const NodeRecord* const record = graph_.node(node);
    if (record == nullptr || !is_effect(*record)) {
        return identity;
    }
    const NodeProperty* const format = graph_.property(node, format_property);
    const NodeProperty* const class_id = graph_.property(node, class_property);
    if (format != nullptr && class_id != nullptr) {
        identity.format = (*format).value;
        identity.class_id = (*class_id).value;
    }
    identity.name = (*record).title;
    return identity;
}

std::size_t PatchDocument::effect_count() const noexcept {
    std::size_t effects = 0U;
    for (const NodeRecord& node : graph_.node_slots()) {
        if (node.live && is_effect(node)) {
            ++effects;
        }
    }
    return effects;
}

// -- the file -----------------------------------------------------------------------------

LayoutBytes read_layout_file(const std::string& path) {
    try {
        const std::filesystem::path file = path_of(path);
        std::error_code error{};
        const std::uintmax_t size = std::filesystem::file_size(file, error);
        if (error) {
            return LayoutBytes::failed("The layout file could not be opened.");
        }
        if (size > maximum_layout_bytes) {
            return LayoutBytes::failed("The layout file is larger than this program reads.");
        }
        std::ifstream stream(file, std::ios::binary);
        if (!stream) {
            return LayoutBytes::failed("The layout file could not be opened.");
        }
        std::string bytes(static_cast<std::size_t>(size), '\0');
        stream.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        if (static_cast<std::size_t>(stream.gcount()) != bytes.size()) {
            return LayoutBytes::failed("The layout file could not be read to its end.");
        }
        return LayoutBytes::read(std::move(bytes));
    } catch (const std::exception&) {
        return LayoutBytes::failed("The layout file could not be read.");
    }
}

Outcome write_layout_file(const std::string& path, std::string_view text) {
    if (text.size() > maximum_layout_bytes) {
        return Outcome::refused("The layout is larger than this program reads back.");
    }
    try {
        const std::filesystem::path file = path_of(path);
        std::filesystem::path beside = file;
        beside += ".saving";
        std::ofstream stream(beside, std::ios::binary | std::ios::trunc);
        stream.write(text.data(), static_cast<std::streamsize>(text.size()));
        stream.close();
        std::error_code error{};
        if (!stream) {
            std::filesystem::remove(beside, error);
            return Outcome::refused("The layout could not be written there.");
        }
        std::filesystem::rename(beside, file, error);
        if (error) {
            std::error_code ignored{};
            std::filesystem::remove(beside, ignored);
            return Outcome::refused("The layout could not be put in place of the file that was there.");
        }
    } catch (const std::exception&) {
        return Outcome::refused("The layout could not be written.");
    }
    return Outcome::done();
}

} // namespace gui_forms::gui_host
