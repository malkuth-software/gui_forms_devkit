#include "gui_host.hpp"

#include <memory>
#include <string_view>

#include "host_root.hpp"

namespace gui_forms::gui_host {

std::unique_ptr<Window> make_gui_host() {
    const std::shared_ptr<HostRoot> root = make_control<HostRoot>(StableId("gui-host.root"));
    std::unique_ptr<Window> window =
        std::make_unique<Window>(root, gui_host_size, std::make_shared<ApplicationResources>());
    (*window).minimum_size = Size{640.0, 420.0};
    (*root).attach(*window);
    (*window).perform_layout();
    (*root).show_opening();
    return window;
}

void gui_host_ready(Window& window, const ApplicationWindowHandle& handle, std::string_view window_id) {
    const std::shared_ptr<HostRoot> root = std::dynamic_pointer_cast<HostRoot>(window.root());
    if (root != nullptr) {
        (*root).join_run(handle, window_id);
    }
}

} // namespace gui_forms::gui_host
