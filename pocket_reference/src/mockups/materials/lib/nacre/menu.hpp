#pragma once
#include <gui_forms/window.hpp>
#include <string_view>
namespace nacre {
// Call just after a ContextMenu opens. The host still owns every row,
// its placement, scrolling, invocation, submenus, focus and dismissal.
bool dress_menu(gui_forms::Window& owner, std::string_view id, int depth = 0);
} // namespace nacre
