// SPDX-License-Identifier: MIT
#include "node_dataflow.hpp"

#include <gui_forms/controls/node_canvas.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <utility>

namespace pocket_reference::exhibits {
namespace gf = gui_forms;
namespace {

constexpr double two_pi = 6.283185307179586;
constexpr double node_width = 160.0;
constexpr double port_pitch = 24.0;
constexpr double body_height = 34.0;
constexpr std::size_t no_link = std::numeric_limits<std::size_t>::max();

constexpr std::array<FlowPort, 2> oscillator_inputs{{{"time", number_socket}, {"frequency", number_socket}}};
constexpr std::array<FlowPort, 2> pair_inputs{{{"a", number_socket}, {"b", number_socket}}};
constexpr std::array<FlowPort, 1> remap_inputs{{{"x", number_socket}}};
constexpr std::array<FlowPort, 3> hsv_inputs{
    {{"hue", number_socket}, {"saturation", number_socket}, {"value", number_socket}}};
constexpr std::array<FlowPort, 1> colour_output_inputs{{{"colour", colour_socket}}};
constexpr std::array<FlowPort, 1> signal_output_inputs{{{"signal", number_socket}}};

constexpr std::array<FlowKind, 9> kinds{{
    {"time", "Time", {}, "seconds", number_socket, {}},
    {"value", "Value", {}, "value", number_socket, "1.0"},
    {"oscillator", "Oscillator", oscillator_inputs, "out", number_socket, {}},
    {"multiply", "Multiply", pair_inputs, "out", number_socket, {}},
    {"add", "Add", pair_inputs, "out", number_socket, {}},
    {"remap", "Remap to 0..1", remap_inputs, "out", number_socket, {}},
    {"hsv", "HSV colour", hsv_inputs, "colour", colour_socket, {}},
    {"colour-output", "Colour output", colour_output_inputs, {}, colour_socket, {}},
    {"signal-output", "Signal output", signal_output_inputs, {}, number_socket, {}},
}};

double clamp_unit(double value) noexcept { return std::clamp(value, 0.0, 1.0); }
int channel_byte(double unit) noexcept { return static_cast<int>(std::lround(clamp_unit(unit) * 255.0)); }

} // namespace

std::span<const FlowKind> flow_kinds() noexcept { return kinds; }

const FlowKind *find_flow_kind(std::string_view kind) noexcept {
    for (const FlowKind &candidate : kinds) {
        if (candidate.kind == kind)
            return &candidate;
    }
    return nullptr;
}

bool is_output_kind(std::string_view kind) noexcept { return kind == "colour-output" || kind == "signal-output"; }

gf::NodeSpec flow_node(const FlowKind &kind, std::string key, double x, double y, std::string_view title,
                       std::string_view value) {
    gf::NodeSpec spec{};
    spec.key = std::move(key);
    spec.kind.assign(kind.kind);
    spec.title.assign(title.empty() ? kind.title : title);
    const std::size_t output_rows = kind.output.empty() ? std::size_t{0} : std::size_t{1};
    const std::size_t rows = std::max({std::size_t{1}, kind.inputs.size(), output_rows});
    const double height = gf::NodeCanvas::caption_height + port_pitch * static_cast<double>(rows) + body_height;
    spec.bounds = gf::WorldRect{x, y, node_width, height};
    for (std::size_t index = 0U; index < kind.inputs.size(); ++index) {
        gf::PortRecord port{};
        port.name.assign(kind.inputs[index].name);
        port.direction = gf::PortDirection::input;
        port.side = gf::PortSide::left;
        port.offset = (gf::NodeCanvas::caption_height + port_pitch * (static_cast<double>(index) + 0.5)) / height;
        port.socket_type = kind.inputs[index].socket;
        spec.ports.push_back(std::move(port));
    }
    if (!kind.output.empty()) {
        gf::PortRecord port{};
        port.name.assign(kind.output);
        port.direction = gf::PortDirection::output;
        port.side = gf::PortSide::right;
        port.offset = (gf::NodeCanvas::caption_height + port_pitch * 0.5) / height;
        port.socket_type = kind.output_socket;
        spec.ports.push_back(std::move(port));
    }
    if (kind.kind == "value") {
        gf::NodeProperty property{};
        property.name = "value";
        property.value.assign(value.empty() ? kind.default_value : value);
        spec.properties.push_back(std::move(property));
    }
    return spec;
}

double flow_node_number(const gf::NodeRecord &node) noexcept {
    for (const gf::NodeProperty &property : node.properties) {
        if (property.name != "value")
            continue;
        char *end = nullptr;
        const double parsed = std::strtod(property.value.c_str(), &end);
        if (end != property.value.c_str() && std::isfinite(parsed))
            return parsed;
    }
    return 0.0;
}

std::array<double, 3> hsv_to_rgb(double hue, double saturation, double value) noexcept {
    const double turn = hue - std::floor(hue);
    const double scaled = turn * 6.0;
    const double sector = std::floor(scaled);
    const double fraction = scaled - sector;
    const double s = clamp_unit(saturation);
    const double v = clamp_unit(value);
    const double p = v * (1.0 - s);
    const double q = v * (1.0 - fraction * s);
    const double t = v * (1.0 - (1.0 - fraction) * s);
    switch (static_cast<int>(sector) % 6) {
    case 0:
        return {v, t, p};
    case 1:
        return {q, v, p};
    case 2:
        return {p, v, t};
    case 3:
        return {p, q, v};
    case 4:
        return {t, p, v};
    default:
        return {v, p, q};
    }
}

FlowResult evaluate_flow(const gf::NodeGraph &graph, double time) {
    const std::span<const gf::NodeRecord> nodes = graph.node_slots();
    const std::span<const gf::LinkRecord> links = graph.link_slots();
    FlowResult result{};
    result.values.assign(nodes.size(), FlowValue{});
    result.flowing.assign(links.size(), false);
    // Each node's input links (by port) and outgoing links, from the live
    // link records.
    std::vector<std::vector<std::size_t>> inputs(nodes.size());
    std::vector<std::vector<std::size_t>> outgoing(nodes.size());
    std::vector<std::size_t> waiting(nodes.size(), 0U);
    for (std::size_t slot = 0U; slot < nodes.size(); ++slot) {
        if (nodes[slot].live)
            inputs[slot].assign(nodes[slot].ports.size(), no_link);
    }
    for (std::size_t slot = 0U; slot < links.size(); ++slot) {
        const gf::LinkRecord &link = links[slot];
        if (!link.live)
            continue;
        const std::size_t from = link.from.node.index;
        const std::size_t to = link.to.node.index;
        if (from >= nodes.size() || to >= nodes.size() || !nodes[from].live || !nodes[to].live)
            continue;
        if (link.to.port.value < inputs[to].size())
            inputs[to][link.to.port.value] = slot;
        outgoing[from].push_back(slot);
        ++waiting[to];
    }
    // Kahn's order: a node is computed once every link into it is.
    std::vector<std::size_t> ready;
    for (std::size_t slot = 0U; slot < nodes.size(); ++slot) {
        if (nodes[slot].live && waiting[slot] == 0U)
            ready.push_back(slot);
    }
    std::vector<bool> computed(nodes.size(), false);
    while (!ready.empty()) {
        const std::size_t slot = ready.back();
        ready.pop_back();
        computed[slot] = true;
        const gf::NodeRecord &node = nodes[slot];
        const FlowKind *kind = find_flow_kind(node.kind);
        std::array<FlowValue, 3> given{};
        bool complete = kind != nullptr;
        if (kind != nullptr) {
            for (std::size_t port = 0U; port < (*kind).inputs.size() && port < given.size(); ++port) {
                const std::size_t link = port < inputs[slot].size() ? inputs[slot][port] : no_link;
                if (link == no_link) {
                    ++result.unlinked_inputs;
                    complete = false;
                    continue;
                }
                given[port] = result.values[links[link].from.node.index];
                if (!given[port].valid)
                    complete = false;
            }
        }
        FlowValue value{};
        if (complete) {
            value.valid = true;
            const std::string_view name = (*kind).kind;
            if (name == "time") {
                value.number = time;
            } else if (name == "value") {
                value.number = flow_node_number(node);
            } else if (name == "oscillator") {
                value.number = std::sin(two_pi * given[1].number * given[0].number);
            } else if (name == "multiply") {
                value.number = given[0].number * given[1].number;
            } else if (name == "add") {
                value.number = given[0].number + given[1].number;
            } else if (name == "remap") {
                value.number = clamp_unit((given[0].number + 1.0) / 2.0);
            } else if (name == "hsv") {
                value.colour = true;
                value.rgb = hsv_to_rgb(given[0].number, given[1].number, given[2].number);
            } else {
                value = given[0];
            }
        }
        result.values[slot] = value;
        for (const std::size_t link : outgoing[slot]) {
            const std::size_t to = links[link].to.node.index;
            if (--waiting[to] == 0U)
                ready.push_back(to);
        }
    }
    for (std::size_t slot = 0U; slot < nodes.size(); ++slot) {
        if (nodes[slot].live && !computed[slot])
            ++result.cyclic_nodes;
    }
    // The links upstream of an output node, walked back with a stack.
    std::vector<bool> visited(nodes.size(), false);
    std::vector<std::size_t> pending;
    for (std::size_t slot = 0U; slot < nodes.size(); ++slot) {
        if (nodes[slot].live && is_output_kind(nodes[slot].kind)) {
            visited[slot] = true;
            pending.push_back(slot);
        }
    }
    while (!pending.empty()) {
        const std::size_t slot = pending.back();
        pending.pop_back();
        for (const std::size_t link : inputs[slot]) {
            if (link == no_link)
                continue;
            const std::size_t from = links[link].from.node.index;
            result.flowing[link] = result.values[from].valid;
            if (!visited[from]) {
                visited[from] = true;
                pending.push_back(from);
            }
        }
    }
    return result;
}

bool apply_flow_lamps(gf::NodeGraph &graph, const FlowResult &result) {
    // The lamps first, read; then written, so the records are not read
    // while the graph changes.
    struct LampWrite final {
        gf::PortRef port{};
        gf::PortLamp lamp{gf::PortLamp::off};
    };
    std::vector<LampWrite> writes;
    const std::span<const gf::NodeRecord> nodes = graph.node_slots();
    std::vector<std::vector<bool>> linked(nodes.size());
    for (std::size_t slot = 0U; slot < nodes.size(); ++slot)
        linked[slot].assign(nodes[slot].ports.size(), false);
    for (const gf::LinkRecord &link : graph.link_slots()) {
        if (link.live && link.to.node.index < nodes.size() && link.to.port.value < linked[link.to.node.index].size())
            linked[link.to.node.index][link.to.port.value] = true;
    }
    for (std::size_t slot = 0U; slot < nodes.size(); ++slot) {
        const gf::NodeRecord &node = nodes[slot];
        if (!node.live)
            continue;
        const bool valid = slot < result.values.size() && result.values[slot].valid;
        for (std::size_t port = 0U; port < node.ports.size(); ++port) {
            gf::PortLamp lamp = gf::PortLamp::off;
            if (node.ports[port].direction == gf::PortDirection::input)
                lamp = linked[slot][port] ? gf::PortLamp::off : gf::PortLamp::error;
            else
                lamp = valid ? gf::PortLamp::on : gf::PortLamp::error;
            if (node.ports[port].lamp != lamp) {
                const gf::NodeId id{static_cast<std::uint32_t>(slot), node.generation};
                writes.push_back(LampWrite{gf::PortRef{id, gf::PortIndex{static_cast<std::uint16_t>(port)}}, lamp});
            }
        }
    }
    for (const LampWrite &write : writes)
        static_cast<void>(graph.set_port_lamp(write.port, write.lamp));
    return !writes.empty();
}

std::string flow_value_text(const FlowValue &value) {
    if (!value.valid)
        return "-";
    std::array<char, 24> text{};
    if (value.colour) {
        std::snprintf(text.data(), text.size(), "#%02X%02X%02X", channel_byte(value.rgb[0]),
                      channel_byte(value.rgb[1]), channel_byte(value.rgb[2]));
    } else {
        std::snprintf(text.data(), text.size(), "%.2f", value.number);
    }
    return std::string(text.data());
}

} // namespace pocket_reference::exhibits
