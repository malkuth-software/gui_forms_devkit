// SPDX-License-Identifier: MIT
#pragma once
// Exhibit signal-analyser: a four-channel oscilloscope over synthetic
// signals (signal_model.hpp). The scope (graticule, traces, channel and
// trigger markers, time cursors A and B with their readout), the spectrum
// of one channel with its peaks, the measurements table, and the panel:
// Run/Stop, Single, Autoset; time base and position; trigger source, slope,
// level and mode; each channel shown or hidden and its scale; the cursors
// and the spectrum's source.
//
// Behaviour: running, the scope's animation timer takes ten acquisitions a
// second; each repaints the scope and the spectrum, and every fifth updates
// the measurement rows (only the rows whose text changed). Single takes one
// triggered acquisition and stops. The cursors drag along the graticule.
// A change in the panel repaints what it changes; nothing is laid out per
// acquisition.
#include <gui_forms/control/control/control.hpp>
#include <gui_forms/types/geometry/geometry.hpp>
#include <gui_forms/window/window.hpp>

#include <memory>
#include <string_view>

namespace pocket_reference::exhibits {

inline constexpr std::string_view signal_analyser_id = "signal-analyser";
inline constexpr gui_forms::Size signal_analyser_size{1120.0, 740.0};

// The exhibit's control tree, for the window or place it is shown in.
[[nodiscard]] std::shared_ptr<gui_forms::Control> make_signal_analyser_root();
// The exhibit's window, laid out at its size.
[[nodiscard]] std::unique_ptr<gui_forms::Window> make_signal_analyser();

} // namespace pocket_reference::exhibits
