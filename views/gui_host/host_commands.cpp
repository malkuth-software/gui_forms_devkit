#include "host_commands.hpp"

#include "gui_forms/components/context_menu/context_menu.hpp"
#include "gui_forms/events/input_events/input_events.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace gui_forms::gui_host {
namespace {

struct ActionText final {
    HostAction action{};
    std::string_view id{};
    std::string_view text{};
    std::string_view shortcut{};
    std::string_view description{};
};

constexpr std::array<ActionText, host_action_count> texts{{
    {HostAction::new_patch, "gui-host.new", "New", "Ctrl+N", "Start again with Input linked to Output"},
    {HostAction::open, "gui-host.open", "Open layout\xE2\x80\xA6", "Ctrl+O", "Open a saved patch layout"},
    {HostAction::save, "gui-host.save", "Save layout", "Ctrl+S",
     "Save the patch's nodes and cables. Effect settings, sound and devices are not saved"},
    {HostAction::save_as, "gui-host.save-as", "Save layout as\xE2\x80\xA6", "Ctrl+Shift+S",
     "Save the layout to another file"},
    {HostAction::undo, "gui-host.undo", "Undo", "Ctrl+Z", "Undo the last change to the patch"},
    {HostAction::redo, "gui-host.redo", "Redo", "Ctrl+Y", "Do the last undone change again"},
    {HostAction::add_effect, "gui-host.add-effect", "Add effect\xE2\x80\xA6", "Ctrl+E", "Add an effect to the patch"},
    {HostAction::edit, "gui-host.edit", "Edit", "F2", "Open the selected node's editor or settings"},
    {HostAction::bypass, "gui-host.bypass", "Bypass", "Ctrl+B", "Pass the sound round the selected effects"},
    {HostAction::disconnect, "gui-host.disconnect", "Disconnect", "Ctrl+D", "Take the cables off the selection"},
    {HostAction::remove, "gui-host.remove", "Remove", "Delete", "Remove the selected effects or cable"},
    {HostAction::audio_settings, "gui-host.audio-settings", "Audio Settings\xE2\x80\xA6", "Ctrl+,",
     "Choose the audio devices, rate and buffering"},
    {HostAction::start_stop, "gui-host.start-stop", "Start Audio", "F5", "Start or stop the live audio"},
    {HostAction::fit, "gui-host.fit", "Fit", "Home", "Show the whole patch"},
    {HostAction::frame_selection, "gui-host.frame-selection", "Show selection", "Ctrl+F", "Show the selected nodes"},
    {HostAction::keyboard, "gui-host.keyboard", "Keyboard", "F1", "List the keys"},
    {HostAction::about, "gui-host.about", "About GUI_Host", "", "What this is"},
}};

[[nodiscard]] MenuItemSpec separator(std::string_view id) {
    return MenuItemSpec(std::string(id), MenuItemKind::separator);
}

struct BoundKey final {
    HostAction action{};
    std::uint32_t key{};
    bool shifted{};
};

// The comma key's USB HID usage.
constexpr std::uint32_t comma_key = 0x36U;

constexpr std::array<BoundKey, 12> keys{{
    {HostAction::new_patch, PhysicalKey::n, false},
    {HostAction::open, PhysicalKey::o, false},
    {HostAction::save, PhysicalKey::s, false},
    {HostAction::save_as, PhysicalKey::s, true},
    {HostAction::undo, PhysicalKey::z, false},
    {HostAction::redo, PhysicalKey::z, true},
    {HostAction::redo, PhysicalKey::y, false},
    {HostAction::add_effect, PhysicalKey::e, false},
    {HostAction::bypass, PhysicalKey::b, false},
    {HostAction::disconnect, PhysicalKey::d, false},
    {HostAction::frame_selection, PhysicalKey::f, false},
    {HostAction::audio_settings, comma_key, false},
}};

} // namespace

HostCommands::HostCommands() {
    for (const ActionText& text : texts) {
        const std::shared_ptr<Command> command =
            std::make_shared<Command>(std::string(text.id), std::string(text.text));
        (*command).set_declared_description(std::string(text.description));
        if (!text.shortcut.empty()) {
            (*command).set_declared_shortcut(std::string(text.shortcut));
        }
        commands_[static_cast<std::size_t>(text.action)] = command;
    }
}

std::vector<MenuStripItemSpec> HostCommands::menus() const {
    // A menu item's own id, under its menu, for a command.
    struct Item final {
        const HostCommands& commands;
        [[nodiscard]] MenuItemSpec operator()(HostAction action) const {
            const std::shared_ptr<Command>& command = commands.at(action);
            std::string id("gui-host.menu.");
            id.append((*command).stable_id().substr(std::string_view("gui-host.").size()));
            return MenuItemSpec(std::move(id), MenuItemKind::command, command);
        }
    };
    const Item item{*this};
    std::vector<MenuStripItemSpec> menus{};
    menus.push_back(MenuStripItemSpec{
        .stable_id = "gui-host.menu.file",
        .text = "&File",
        .items = {item(HostAction::new_patch), item(HostAction::open), separator("gui-host.menu.file-line"),
                  item(HostAction::save), item(HostAction::save_as)}});
    menus.push_back(MenuStripItemSpec{
        .stable_id = "gui-host.menu.edit-menu",
        .text = "&Edit",
        .items = {item(HostAction::undo), item(HostAction::redo), separator("gui-host.menu.undo-line"),
                  item(HostAction::add_effect), item(HostAction::edit), item(HostAction::bypass),
                  item(HostAction::disconnect), separator("gui-host.menu.edit-line"), item(HostAction::remove)}});
    menus.push_back(MenuStripItemSpec{.stable_id = "gui-host.menu.audio",
                                      .text = "&Audio",
                                      .items = {item(HostAction::start_stop), item(HostAction::audio_settings)}});
    menus.push_back(MenuStripItemSpec{.stable_id = "gui-host.menu.view",
                                      .text = "&View",
                                      .items = {item(HostAction::fit), item(HostAction::frame_selection)}});
    menus.push_back(MenuStripItemSpec{.stable_id = "gui-host.menu.help",
                                      .text = "&Help",
                                      .items = {item(HostAction::keyboard), item(HostAction::about)}});
    return menus;
}

// Start and stop sits at the end and never moves to the overflow menu: the
// way to silence is always in sight.
std::vector<ToolStripItemSpec> HostCommands::strip() const {
    std::vector<ToolStripItemSpec> items{};
    items.push_back(ToolStripItemSpec{.stable_id = "gui-host.strip.add-effect",
                                      .command = at(HostAction::add_effect),
                                      .overflow = ToolStripOverflow::never});
    items.push_back(ToolStripItemSpec{.stable_id = "gui-host.strip.audio-settings",
                                      .command = at(HostAction::audio_settings)});
    items.push_back(ToolStripItemSpec{.stable_id = "gui-host.strip.fit", .command = at(HostAction::fit)});
    items.push_back(ToolStripItemSpec{.stable_id = "gui-host.strip.start-stop",
                                      .command = at(HostAction::start_stop),
                                      .placement = ToolStripItemPlacement::end,
                                      .overflow = ToolStripOverflow::never});
    return items;
}

std::vector<AcceleratorToken> HostCommands::bind(Window& window) const {
    std::vector<AcceleratorToken> tokens{};
    constexpr std::array<Modifier, 2> held{Modifier::control, Modifier::meta};
    for (const BoundKey& bound : keys) {
        for (const Modifier modifier : held) {
            const Modifier modifiers = bound.shifted ? modifier | Modifier::shift : modifier;
            tokens.push_back((*at(bound.action)).bind_shortcut(window, KeyGesture{bound.key, modifiers}));
        }
    }
    tokens.push_back((*at(HostAction::start_stop)).bind_shortcut(window, KeyGesture{PhysicalKey::f5, Modifier::none}));
    tokens.push_back((*at(HostAction::keyboard)).bind_shortcut(window, KeyGesture{PhysicalKey::f1, Modifier::none}));
    return tokens;
}

} // namespace gui_forms::gui_host
