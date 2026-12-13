// SPDX-License-Identifier: MIT
#pragma once
// Every interface Pocket Reference opens: the reference itself, the
// exhibits (light programs with real behaviour), the mockups, and the
// devkit's showcase views. One list feeds --list-interfaces, --interface,
// --screenshots, the Mockups menu and the interface_* MCP tools, so none
// of them can name an interface the others do not.
//
// The views and the mockup factory are the devkit's view libraries; they
// are listed when the program is built in the devkit
// (POCKET_REFERENCE_DEVKIT_VIEWS), and absent from a standalone build.
#include <gui_forms/types/geometry/geometry.hpp>
#include <gui_forms/window/window.hpp>

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>

namespace pocket_reference {

enum class InterfaceGroup : std::uint8_t { reference, exhibits, mockups, views };

struct InterfaceSpec final {
    std::string_view id{};
    std::string_view title{};
    InterfaceGroup group{InterfaceGroup::exhibits};
    std::string_view summary{};
    gui_forms::Size size{};
    // Only the reference reads the book pack. Material scenes have their own resources.
    bool uses_pack{};
    // Makes the interface's window, laid out at `size`; null for the
    // reference, which main makes with its pack and browser.
    std::unique_ptr<gui_forms::Window> (*make)(){};
};

// The reference first, then the exhibits, the mockups and the views.
[[nodiscard]] std::span<const InterfaceSpec> interfaces() noexcept;
// The interface `id` names, or null.
[[nodiscard]] const InterfaceSpec *find_interface(std::string_view id) noexcept;
// "reference" and "Reference", "views" and "Showcase Views".
[[nodiscard]] std::string_view group_id(InterfaceGroup group) noexcept;
[[nodiscard]] std::string_view group_label(InterfaceGroup group) noexcept;
// {"interfaces":[{"id":...,"title":...,"group":...,"group_label":...,
// "summary":...,"default_width":...,"default_height":...,"uses_pack":...}]}
[[nodiscard]] std::string interfaces_json();
// `text` with JSON's string escapes (no quotes around it).
[[nodiscard]] std::string json_escaped(std::string_view text);

} // namespace pocket_reference
