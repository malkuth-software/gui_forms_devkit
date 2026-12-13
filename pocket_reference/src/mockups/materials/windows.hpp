// SPDX-License-Identifier: MIT
#pragma once
#include <filesystem>
#include <gui_forms/window.hpp>
namespace pocket_reference::materials {
// Set once before constructing the interface catalogue's windows.
void set_directory(const std::filesystem::path& path);
const std::filesystem::path& directory();
std::unique_ptr<gui_forms::Window> make_euclid();
std::unique_ptr<gui_forms::Window> make_nacre();
} // namespace pocket_reference::materials
