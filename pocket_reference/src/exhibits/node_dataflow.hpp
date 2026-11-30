// SPDX-License-Identifier: MIT
#pragma once
// The node-graph exhibit's dataflow: the node kinds it offers, how to make
// one as a gui_forms::NodeSpec, and the evaluation of a NodeGraph of them
// at a time. No control appears here; node_graph_exhibit.hpp shows the
// graph on a NodeCanvas and calls evaluate on each change and each frame.
//
// Every kind has at most one output, its last port. A number socket
// carries a double, a colour socket an RGB triple. Evaluation orders the
// live nodes by their links (Kahn's algorithm, no recursion): a node whose
// inputs are all linked to valid outputs computes its value; one with an
// unlinked input, or downstream of one, or on a cycle, is invalid. The
// result also says which links feed an output node (the canvas shows
// those flowing) and which inputs are unlinked (their lamps show the
// error).
#include <gui_forms/controls/node_graph.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace pocket_reference::exhibits {

inline constexpr std::uint16_t number_socket = 1U;
inline constexpr std::uint16_t colour_socket = 2U;

struct FlowPort final {
    std::string_view name{};
    std::uint16_t socket{number_socket};
};

struct FlowKind final {
    std::string_view kind{};
    std::string_view title{};
    std::span<const FlowPort> inputs{};
    // Empty for an output node, which has no output port.
    std::string_view output{};
    std::uint16_t output_socket{number_socket};
    // A value node's number, as text; empty for the others.
    std::string_view default_value{};
};

// The kinds, in the order the Add node list offers them.
[[nodiscard]] std::span<const FlowKind> flow_kinds() noexcept;
// The kind named `kind`, or null.
[[nodiscard]] const FlowKind *find_flow_kind(std::string_view kind) noexcept;
// Whether nodes of `kind` are outputs (their inputs are what the graph is
// for: links upstream of them flow).
[[nodiscard]] bool is_output_kind(std::string_view kind) noexcept;

// A node of `kind` keyed `key` at the world point (x, y), titled `title`
// (the kind's title when empty), its value `value` (value nodes only;
// the kind's default when empty).
[[nodiscard]] gui_forms::NodeSpec flow_node(const FlowKind &kind, std::string key, double x, double y,
                                            std::string_view title = {}, std::string_view value = {});

struct FlowValue final {
    bool valid{};
    bool colour{};
    double number{};
    std::array<double, 3> rgb{};
};

struct FlowResult final {
    // Per node slot (NodeGraph::node_slots()); invalid for a free slot.
    std::vector<FlowValue> values{};
    // Per link slot: whether the link feeds an output node from a valid
    // source.
    std::vector<bool> flowing{};
    // Inputs with no link, and nodes on a cycle.
    std::size_t unlinked_inputs{};
    std::size_t cyclic_nodes{};
};

// Evaluates `graph` at `time` seconds.
[[nodiscard]] FlowResult evaluate_flow(const gui_forms::NodeGraph &graph, double time);
// Sets each port's lamp from `result`: an unlinked input's to error, a
// valid output's to on, an invalid output's to error, the rest off.
// Returns whether any lamp changed.
bool apply_flow_lamps(gui_forms::NodeGraph &graph, const FlowResult &result);
// "0.42", "-1.00", "#3FA2C8"; "-" for an invalid value.
[[nodiscard]] std::string flow_value_text(const FlowValue &value);
// A value node's number (its "value" property), 0 when unreadable.
[[nodiscard]] double flow_node_number(const gui_forms::NodeRecord &node) noexcept;
// HSV (hue in turns, wrapped) to RGB, each 0 to 1.
[[nodiscard]] std::array<double, 3> hsv_to_rgb(double hue, double saturation, double value) noexcept;

} // namespace pocket_reference::exhibits
