#pragma once

#include "gui_forms/commands/command/command.hpp"
#include "gui_forms/controls/menu_strip.hpp"
#include "gui_forms/controls/tool_strip.hpp"
#include "gui_forms/window.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

// Everything GUI_Host can be asked to do, once. The menus, the strip, the
// canvas's keys, the shortcuts and an assistant all execute these commands.
namespace gui_forms::gui_host {

enum class HostAction : std::uint8_t {
    new_patch,
    open,
    save,
    save_as,
    undo,
    redo,
    add_effect,
    edit,
    bypass,
    disconnect,
    remove,
    audio_settings,
    start_stop,
    fit,
    frame_selection,
    keyboard,
    about,
    count,
};

inline constexpr std::size_t host_action_count = static_cast<std::size_t>(HostAction::count);

class HostCommands final {
public:
    HostCommands();

    [[nodiscard]] const std::shared_ptr<Command>& at(HostAction action) const& noexcept {
        return commands_[static_cast<std::size_t>(action)];
    }
    const std::shared_ptr<Command>& at(HostAction action) const&& = delete;

    [[nodiscard]] std::vector<MenuStripItemSpec> menus() const;
    [[nodiscard]] std::vector<ToolStripItemSpec> strip() const;
    // The window's shortcuts, with Control and with Command. They last as
    // long as the tokens.
    [[nodiscard]] std::vector<AcceleratorToken> bind(Window& window) const;

private:
    std::array<std::shared_ptr<Command>, host_action_count> commands_{};
};

} // namespace gui_forms::gui_host
