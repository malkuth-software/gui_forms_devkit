// SPDX-License-Identifier: MIT
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <gui_forms/live_surface.hpp>
#include <gui_forms/window.hpp>
#include <memory>
#include <vector>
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
    // Nacre: how many times its sheet was solved from rest (once per
    // structural change); each shown part's area as the sheet's grid laid
    // it out and as the part declares it, in paper units; and the frame the
    // grid's wells give: spine, lip, rim, bank, slot x and y, divider x
    // and y.
    std::size_t material_resets = 0;
    std::vector<gui_forms::Rect> laid_out{};
    std::vector<gui_forms::Rect> declared{};
    std::array<float, 8> frame{};
    // Nacre: pointer entries and exits on the studio's own surface.
    std::size_t pointer_entries = 0;
    std::size_t pointer_exits = 0;
};
class ProbedScene {
  public:
    virtual ~ProbedScene() = default;
    [[nodiscard]] virtual SceneProbe probe() const = 0;
};
// The probe of the scene at `window`'s root; an empty probe for any other window.
[[nodiscard]] SceneProbe probe(const gui_forms::Window& window);
} // namespace pocket_reference::materials
