// SPDX-License-Identifier: MIT
#pragma once
// The shore photographs four pages show: one view in three lights
// (assets/snapshots).
#include "mockup_page.hpp"

#include <array>
#include <string_view>

namespace pocket_reference::mockups {

struct ShorePictures final {
    ImageId sunset{};
    ImageId morning{};
    ImageId evening{};
};

// The three lights in ShorePictures' order, as the snapshot studio names one
// to the print workshop.
inline constexpr std::array<std::string_view, 3> shore_lights{"sunset", "morning", "evening"};

[[nodiscard]] ShorePictures load_shore_pictures(PagePictures& pictures);

} // namespace pocket_reference::mockups
