#pragma once

#include "plug_in_kit.hpp"

// Trim: the sound made louder or quieter, from -60 to +12 dB. An effect of
// the plug-in kit, built into GUI_Host for now.
namespace gui_forms::plug_in_kit::trim {

[[nodiscard]] const Description& description() noexcept;

} // namespace gui_forms::plug_in_kit::trim
