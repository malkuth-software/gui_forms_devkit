// SPDX-License-Identifier: MIT
#include "windows.hpp"
#include "nacre/studio.hpp"
namespace pocket_reference::materials {
namespace {
std::filesystem::path assets{"materials"};
}
void set_directory(const std::filesystem::path& path) { assets = path; }
const std::filesystem::path& directory() { return assets; }
SceneProbe probe(const gui_forms::Window& window) {
    const gui_forms::Control::Ptr root = window.root();
    const ProbedScene* scene = root ? dynamic_cast<const ProbedScene*>(root.get()) : nullptr;
    return scene ? (*scene).probe() : SceneProbe{};
}
std::unique_ptr<gui_forms::Window> make_nacre() {
    std::unique_ptr<gui_forms::Window> window =
        std::make_unique<gui_forms::Window>(marsh::studio(true), gui_forms::Size{1080, 720});
    gui_forms::PresentationSettings settings = (*window).presentation_settings();
    settings.pointer.menu_show_milliseconds = 110;
    (*window).set_presentation_settings(settings);
    (*window).perform_layout();
    return window;
}
} // namespace pocket_reference::materials
