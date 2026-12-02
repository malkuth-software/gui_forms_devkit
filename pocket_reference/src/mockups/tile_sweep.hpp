// SPDX-License-Identifier: MIT
#pragma once
// Mockup tile-sweep: 10,000 boxes with text, recoloured every frame. A
// mockup, not a program. The boxes flow left to right and wrap, each as
// wide as its number, two points apart, like a run of inline elements;
// every box keeps a hue of its own, and runs of lit boxes sweep along the
// flow, through the sectors, so the whole wall changes every frame and a
// dropped frame shows as a jolt in the runs.
//
// The flow (where each box sits) is worked out only when the width or the
// box count changes; a frame recolours and repaints the boxes in view, one
// control drawing them all, stepped by the frame clock (frame_meter.hpp).
#include <gui_forms/types/geometry/geometry.hpp>
#include <gui_forms/types/paint_types/paint_types.hpp>
#include <gui_forms/window/window.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string_view>

namespace pocket_reference::exhibits {

inline constexpr std::string_view tile_sweep_id = "tile-sweep";
inline constexpr gui_forms::Size tile_sweep_size{1280.0, 720.0};
inline constexpr std::size_t tile_sweep_default_boxes = 10'000U;
// A lit run is this many boxes long.
inline constexpr std::size_t tile_run_length = 4U;

// Whether box `index` is lit when the runs have travelled `travel` boxes
// along the flow. The same on every call.
[[nodiscard]] bool tile_lit(std::size_t index, double travel) noexcept;
// Box `index`'s colour, lit or not.
[[nodiscard]] gui_forms::Color tile_colour(std::size_t index, bool lit) noexcept;

// The mockup's window, laid out at its size, its frame clock running.
[[nodiscard]] std::unique_ptr<gui_forms::Window> make_tile_sweep();

} // namespace pocket_reference::exhibits
