// SPDX-License-Identifier: MIT
#pragma once
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <gui_forms/live_surface.hpp>
#include <gui_forms/window.hpp>
#include <memory>
namespace pocket_reference::materials {
// Set once before constructing the interface catalogue's windows.
void set_directory(const std::filesystem::path& path);
const std::filesystem::path& directory();
std::unique_ptr<gui_forms::Window> make_euclid();
std::unique_ptr<gui_forms::Window> make_nacre();

// What a material scene shows, for tests and inspection: the device size of
// its live surface against its client rectangle, its lettering, and how
// many frames its pacer granted and it published.
struct SceneProbe {
    std::uint32_t device_width = 0, device_height = 0;
    gui_forms::Rect client{};
    std::shared_ptr<gui_forms::LiveSurface> surface{};
    std::shared_ptr<gui_forms::Control> lettering{};
    std::size_t labels = 0;
    std::size_t steps = 0;
    std::size_t published = 0;
    // Euclid: vertex A's centre in window coordinates.
    gui_forms::Point vertex{};
};
class ProbedScene {
  public:
    virtual ~ProbedScene() = default;
    [[nodiscard]] virtual SceneProbe probe() const = 0;
};
// The probe of the scene at `window`'s root; an empty probe for any other window.
[[nodiscard]] SceneProbe probe(const gui_forms::Window& window);
} // namespace pocket_reference::materials
