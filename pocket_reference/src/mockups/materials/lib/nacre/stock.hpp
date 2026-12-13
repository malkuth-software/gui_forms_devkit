#pragma once
#include "geometry.hpp"
namespace nacre {
void fibre(std::span<Color> grain);
void wash(std::span<Color> paper, int cy);
} // namespace nacre
