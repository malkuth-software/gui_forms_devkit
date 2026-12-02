// SPDX-License-Identifier: MIT
#pragma once
// The dark surfaces and inks of Pocket Reference's speed mockups (market
// board, card stream, tile sweep), drawn by the mockups themselves so the
// three read as one set whatever theme the window runs.
#include <gui_forms/types/paint_types/paint_types.hpp>

#include <array>
#include <cstdint>

namespace pocket_reference::exhibits::speed {

namespace gf = gui_forms;

inline constexpr gf::Color ground = gf::Color::rgba(14, 17, 23);
inline constexpr gf::Color panel = gf::Color::rgba(30, 32, 36);
inline constexpr gf::Color panel_raised = gf::Color::rgba(38, 41, 46);
inline constexpr gf::Color stripe = gf::Color::rgba(35, 38, 43);
inline constexpr gf::Color card = gf::Color::rgba(34, 36, 40);
inline constexpr gf::Color rule = gf::Color::rgba(56, 60, 66);
inline constexpr gf::Color track = gf::Color::rgba(70, 74, 80);
inline constexpr gf::Color marker = gf::Color::rgba(41, 128, 235);
inline constexpr gf::Color ink_strong = gf::Color::rgba(240, 242, 245);
inline constexpr gf::Color ink = gf::Color::rgba(214, 218, 224);
inline constexpr gf::Color ink_soft = gf::Color::rgba(146, 152, 162);
inline constexpr gf::Color ink_faint = gf::Color::rgba(110, 116, 126);
inline constexpr gf::Color up = gf::Color::rgba(46, 170, 90);
inline constexpr gf::Color up_deep = gf::Color::rgba(22, 92, 52);
inline constexpr gf::Color down = gf::Color::rgba(222, 60, 60);
inline constexpr gf::Color down_deep = gf::Color::rgba(112, 30, 34);
inline constexpr gf::Color accent = gf::Color::rgba(28, 110, 200);
inline constexpr gf::Color accent_ink = gf::Color::rgba(255, 255, 255);
inline constexpr gf::Color chip = gf::Color::rgba(56, 60, 66);

// Eight saturated tile hues for the tile sweep.
inline constexpr std::array<gf::Color, 8> tile_hues{{
    gf::Color::rgba(46, 116, 196), gf::Color::rgba(126, 82, 196), gf::Color::rgba(40, 150, 120),
    gf::Color::rgba(200, 120, 32), gf::Color::rgba(186, 64, 92), gf::Color::rgba(92, 140, 52),
    gf::Color::rgba(32, 140, 176), gf::Color::rgba(160, 96, 60),
}};

// `from` moved `amount` (0 to 1) of the way to `to`.
[[nodiscard]] constexpr gf::Color mixed(gf::Color from, gf::Color to, double amount) noexcept {
    const double keep = 1.0 - amount;
    return gf::Color::rgba(static_cast<std::uint8_t>(from.red * keep + to.red * amount + 0.5),
                           static_cast<std::uint8_t>(from.green * keep + to.green * amount + 0.5),
                           static_cast<std::uint8_t>(from.blue * keep + to.blue * amount + 0.5));
}

} // namespace pocket_reference::exhibits::speed
