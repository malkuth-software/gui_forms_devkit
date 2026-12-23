// SPDX-License-Identifier: MIT
#pragma once
// Every interface Pocket Reference opens: the reference itself, the
// exhibits (light programs with real behaviour), the mockups, and the
// devkit's showcase views. One list feeds --list-interfaces, --interface,
// --screenshots, the Mockups menu, the Showcase layout and the interface_*
// MCP tools, so none of them can name an interface the others do not.
//
// The views and the mockup factory are the devkit's view libraries; they
// are listed when the program is built in the devkit
// (POCKET_REFERENCE_DEVKIT_VIEWS), and absent when this folder is built alone. The
// GUI Host view is listed when its library is built
// (POCKET_REFERENCE_GUI_HOST). The bridge panels (POCKET_REFERENCE_BRIDGE_PANELS)
// and the World Map (POCKET_REFERENCE_WORLD_MAP) are always in the devkit's
// build, which requires the packages they read.
#include "interface_place.hpp"

#include <gui_forms/application/application.hpp>
#include <gui_forms/control/control/control.hpp>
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
    // The reference reads the pack; the others need nothing.
    bool uses_pack{};
    // Makes the interface's window, laid out at `size`. Null for the
    // reference, which main makes with its pack and browser, and for an
    // interface that is only a control tree (`show`).
    std::unique_ptr<gui_forms::Window> (*make)(){};
    // Makes the interface's control tree for a place. Null for an interface
    // that is a whole window: a view whose library gives only a window, or
    // one that themes its window. Those open in a window of their own.
    std::shared_ptr<gui_forms::Control> (*show)(const InterfacePlace &place){};
    // The tree scrolls itself when its place is smaller than `size`;
    // otherwise the place scrolls it.
    bool scrolls{};
    // Called when the interface's own window is ready in the run, with the
    // stable id it was opened with, for one that opens windows beside it.
    // Null for the rest.
    void (*ready)(gui_forms::Window &window, const gui_forms::ApplicationWindowHandle &handle,
                  std::string_view window_id){};
};

// The reference first, then the exhibits, the mockups and the views.
[[nodiscard]] std::span<const InterfaceSpec> interfaces() noexcept;
// The window of `spec`, laid out at its size: its own (`make`), or one
// around its tree (`show`), which may open others through `open` and is
// given `detail`. Null for the reference.
[[nodiscard]] std::unique_ptr<gui_forms::Window> make_interface_window(const InterfaceSpec &spec,
                                                                       const InterfaceOpener &open = {},
                                                                       std::string_view detail = {});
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
