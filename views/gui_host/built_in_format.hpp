#pragma once

#include <memory>
#include <string_view>

#include "effect.hpp"

// The effects built into GUI_Host. Each is written against the plug-in
// kit's author interface (kit/plug_in_kit.hpp) exactly as a kit plug-in is,
// and is made here without a bundle; this file is the kit's part. Layout
// files name them with the format "Built-in".
namespace gui_forms::gui_host {

inline constexpr std::string_view built_in_format_id = "Built-in";

[[nodiscard]] std::unique_ptr<EffectFormat> make_built_in_format();

} // namespace gui_forms::gui_host
