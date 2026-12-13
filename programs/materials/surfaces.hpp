#pragma once
#include <gui_forms/window.hpp>
namespace atelier {
void install();
std::shared_ptr<void> attach(gui_forms::Window& w);
} // namespace atelier
