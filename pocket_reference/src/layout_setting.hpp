// SPDX-License-Identifier: MIT
#pragma once
// The window's two layouts and the setting that remembers the one chosen
// from the View menu between runs (gui_forms::Settings, in the user's
// configuration directory).
#include <gui_forms/controls/settings.hpp>

#include <cstdint>
#include <optional>
#include <string_view>

namespace pocket_reference {

// The book (the default), or every exhibit, mockup and view beside a list
// of them (showcase_view.hpp).
enum class WindowLayout : std::uint8_t { reference, showcase };

// The layout --layout names: "reference" or "showcase".
[[nodiscard]] std::optional<WindowLayout> layout_named(std::string_view name) noexcept;

class LayoutSetting final {
  public:
    // The user's settings. When they cannot be opened, kept() is the
    // reference and keep() fails; the program runs without them.
    [[nodiscard]] static LayoutSetting open() noexcept;

    [[nodiscard]] WindowLayout kept() noexcept;
    // Writes `layout` for the next run; whether it was written.
    [[nodiscard]] bool keep(WindowLayout layout) noexcept;

  private:
    gui_forms::Settings settings_{};
};

} // namespace pocket_reference
