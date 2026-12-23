#pragma once

#include "gui_forms/application/application.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/window.hpp"

#include <memory>
#include <string_view>

// GUI_Host: a patch of audio effects on a node canvas, played live from an
// input device to an output device. The audio starts only when a person
// starts it, and stops before the window lets go of anything it uses.
namespace gui_forms::gui_host {

inline constexpr std::string_view gui_host_id = "gui-host.window";
inline constexpr Size gui_host_size{1120.0, 720.0};

// The window, laid out, silent, with Input linked to Output.
[[nodiscard]] std::unique_ptr<Window> make_gui_host();

// For the program that opens the window, from its ready callback: says which
// run it is in, so that an effect's own editor can open in a window beside
// it. `window_id` is the stable id it was opened with. Without this call an
// effect shows its parameters instead. Nothing for another window.
void gui_host_ready(Window& window, const ApplicationWindowHandle& handle, std::string_view window_id);

} // namespace gui_forms::gui_host
