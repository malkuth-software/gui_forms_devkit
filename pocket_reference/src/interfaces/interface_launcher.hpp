// SPDX-License-Identifier: MIT
#pragma once
// Opens the catalogue's interfaces (interface_catalogue.hpp) in their own
// windows during the run: from the Mockups menu, the Showcase layout, a page
// that opens another, and from the program's MCP
// through two tools, interface_list (the catalogue as --list-interfaces
// prints it) and interface_open {"id": ...}. Each window is owned by the
// run's main window and opens at the interface's default size.
//
// The launcher learns the run's windowing when the main window is ready
// (attach); until then, and after the run, open refuses. The reference
// opens only as the main window (it holds the pack and the browser).
#include <gui_forms/application/application.hpp>

#include <cstddef>
#include <string>
#include <string_view>

namespace pocket_reference {

struct InterfaceSpec;

class InterfaceLauncher final {
  public:
    // `main_id` is the main window's stable id, the owner of every window
    // the launcher opens.
    explicit InterfaceLauncher(std::string main_id);
    ~InterfaceLauncher();
    InterfaceLauncher(const InterfaceLauncher &) = delete;
    InterfaceLauncher &operator=(const InterfaceLauncher &) = delete;

    // The main window is ready: keeps its windowing and registers the
    // tools.
    void attach(gui_forms::ApplicationWindows windows);
    // Opens interface `id` in a new window, given `detail` (InterfacePlace).
    // Returns an empty string, or why it did not.
    [[nodiscard]] std::string open(std::string_view id, std::string_view detail = {});
    // As open, for a page that opens another; a refusal is written to
    // standard error, since the page has no place of its own to say it.
    void open_from_page(std::string_view id, std::string_view detail);
    [[nodiscard]] const std::string &main_id() const noexcept { return main_id_; }
    [[nodiscard]] std::size_t opened() const noexcept { return opened_; }

  private:
    void register_tools();

    std::string main_id_;
    gui_forms::ApplicationWindows windows_{};
    std::size_t opened_{};
    bool tools_registered_{};
};

// The ready callback of an interface's own window: calls the interface's
// ready hook (InterfaceSpec::ready), when it has one, with the stable id the
// window was opened with.
struct InterfaceReady final {
    const InterfaceSpec *spec{};
    std::string window_id{};
    void operator()(gui_forms::Window &window, gui_forms::ApplicationWindowHandle handle) const;
};

// The main window's ready callback: attaches the launcher, then calls the
// ready hook of `spec`, the interface --interface opened as the main window
// (null for the reference).
struct LauncherReady final {
    InterfaceLauncher *launcher{};
    const InterfaceSpec *spec{};
    void operator()(gui_forms::Window &window, gui_forms::ApplicationWindowHandle handle) const;
};

// The string member `key` of a flat JSON object (`{"id":"node-graph"}`),
// its escapes undone; empty when it is missing or not a string.
[[nodiscard]] std::string json_string_member(std::string_view json, std::string_view key);

} // namespace pocket_reference
