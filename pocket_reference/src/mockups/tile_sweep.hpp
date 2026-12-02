// SPDX-License-Identifier: MIT
#pragma once
// Mockup tile-sweep: a wall of numbered tiles, every one recoloured every
// frame. A mockup, not a program. The tiles fill the window (about 1,500 at
// the default size); each belongs to a sector of eight, each sector takes a
// hue that drifts along the wall, and a bright band sweeps across it
// diagonally, so every tile changes colour every frame and the eye can see
// a dropped frame as a jolt in the band.
//
// The grid (columns, rows and the number strings) is made only when the
// size or the tile width changes; a frame recolours and repaints, one
// control drawing every tile, stepped by the frame clock (frame_meter.hpp).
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
inline constexpr std::size_t tile_sector_size = 8U;

// The colour of tile `index` at sweep phase `phase` (0 to 1, a full turn of
// the band) on a wall `columns` wide: its sector's hue, lit where the band
// passes. The same on every call.
[[nodiscard]] gui_forms::Color tile_colour(std::size_t index, std::size_t columns, double phase) noexcept;

// The mockup's window, laid out at its size, its frame clock running.
[[nodiscard]] std::unique_ptr<gui_forms::Window> make_tile_sweep();

} // namespace pocket_reference::exhibits
