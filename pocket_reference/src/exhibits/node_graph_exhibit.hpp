// SPDX-License-Identifier: MIT
#pragma once
// Exhibit node-graph: a procedural dataflow on gui_forms::NodeCanvas, in
// the macOS-style familiar theme (owner, 2026-11-28: "use macos style for
// the fourth"). Time, values, oscillators, arithmetic and an HSV colour
// feed a colour output and a signal output (node_dataflow.hpp); the
// inspector shows the selected node, lets a value node's number change,
// previews both outputs, lists every node's value, and adds nodes.
//
// Behaviour: the canvas edits the graph (move, link, cut, delete, undo);
// each edit re-evaluates, sets the port lamps (red on an unlinked input and
// on outputs it starves) and marks the links that feed an output flowing.
// Playing, the preview's animation timer advances time thirty times a
// second; each frame re-evaluates and repaints the preview and the canvas
// (the node bodies show their values); the value list follows every tenth
// frame and only where a value's text changed. Nothing is laid out per
// frame.
#include <gui_forms/control/control/control.hpp>
#include <gui_forms/types/geometry/geometry.hpp>
#include <gui_forms/window/window.hpp>

#include <memory>
#include <string_view>

namespace pocket_reference::exhibits {

inline constexpr std::string_view node_graph_id = "node-graph";
inline constexpr gui_forms::Size node_graph_size{1180.0, 760.0};

// The exhibit's control tree, for the window or place it is shown in.
[[nodiscard]] std::shared_ptr<gui_forms::Control> make_node_graph_root();
// The exhibit's window, laid out at its size.
[[nodiscard]] std::unique_ptr<gui_forms::Window> make_node_graph();

} // namespace pocket_reference::exhibits
