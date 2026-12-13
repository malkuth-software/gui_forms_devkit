#pragma once
#include "geometry.hpp"
#include <gui_forms/live_surface.hpp>
namespace nacre {
// Publishes a device-resolution frame to a live surface. The scene is drawn
// at the surface's device pixels, so nothing is resampled: each design-unit
// change is the device box it covers under the view. The lease's
// buffer-age protocol repairs what the held buffer missed from a short
// history of published damage.
class Transfer final {
    Viewport view{};
    struct Record {
        std::uint64_t generation = 0;
        Changes changed;
    };
    std::array<Record, 8> history{};

  public:
    void resize(const Viewport& v);
    // Copies the repairs from `pixels` (view.width x view.height) and
    // publishes `changes`. A repair of the whole page copies the whole
    // surface, the paper beyond the page included.
    bool present(gui_forms::LiveSurface& surface, const Changes& changes, std::span<const Color> pixels,
                 Stats& stats);
};
} // namespace nacre
