#pragma once
#include "geometry.hpp"
namespace nacre {
// The paper's stock at the device pixels of `view`: a fibre grain at device
// pitch, screen-stationary, under broad clouds and a tint that follow the
// design page. `grain` is view.width x view.height.
void fibre(std::span<Color> grain, const Viewport& view);
// The stock of the page at 1:1 (the identity view).
inline void fibre(std::span<Color> grain) { fibre(grain, Viewport{}); }
// The stain behind the selected recording, centred on design row cy.
void wash(std::span<Color> paper, int cy, const Viewport& view);
inline void wash(std::span<Color> paper, int cy) { wash(paper, cy, Viewport{}); }
} // namespace nacre
