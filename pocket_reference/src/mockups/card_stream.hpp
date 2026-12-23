// SPDX-License-Identifier: MIT
#pragma once
// Mockup card-stream: 100,000 cards scrolling past on
// gui_forms::VirtualRowsView, every frame. A mockup, not a program: the
// cards hold no data beyond their number. Each card is one sub-form, the
// CardTemplate: a header (icon, title, an Open/Closed badge, Open and Share
// buttons), a paragraph that wraps at the card's width, a nest of field
// groups `depth` levels deep (rows inside bordered columns inside rows),
// and a wrapping row of tags.
//
// The template is laid out once for a width and a depth and kept; every
// card the view shows is then painted from that one layout with its own
// number and badge. So scrolling, the per-frame work, lays out nothing:
// layout happens only when the width or the depth changes (retained mode),
// and the frame clock (frame_meter.hpp) only moves the scroll offset.
#include <gui_forms/control/control/control.hpp>
#include <gui_forms/types/geometry/geometry.hpp>
#include <gui_forms/types/paint_types/paint_types.hpp>
#include <gui_forms/window/window.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace gui_forms {
class Painter;
}

namespace pocket_reference::exhibits {

inline constexpr std::string_view card_stream_id = "card-stream";
inline constexpr gui_forms::Size card_stream_size{1180.0, 760.0};
inline constexpr std::size_t card_stream_rows = 100'000U;
inline constexpr std::uint32_t card_stream_max_depth = 6U;

// How the template measures text; the view's text measurement in the
// mockup, a fixed advance in tests.
class CardTextMeasure {
  public:
    CardTextMeasure() = default;
    CardTextMeasure(const CardTextMeasure &) = delete;
    CardTextMeasure &operator=(const CardTextMeasure &) = delete;
    CardTextMeasure(CardTextMeasure &&) = delete;
    CardTextMeasure &operator=(CardTextMeasure &&) = delete;
    [[nodiscard]] virtual double width(std::string_view text, const gui_forms::FontSpec &font) = 0;

  protected:
    ~CardTextMeasure() = default;
};

// One card's layout, made for a width and a nesting depth, painted for any
// card number.
class CardTemplate final {
  public:
    // Lays the card out at `width` (the card's own width) and `depth`
    // (0 to card_stream_max_depth). Returns whether anything changed.
    bool layout(double width, std::uint32_t depth, CardTextMeasure &measure);
    [[nodiscard]] double height() const noexcept { return height_; }
    [[nodiscard]] double width() const noexcept { return width_; }
    [[nodiscard]] std::uint32_t depth() const noexcept { return depth_; }
    // How many times layout did real work (for the statistics line).
    [[nodiscard]] std::uint64_t layouts() const noexcept { return layouts_; }
    // The parts one card is drawn from (tests count them).
    [[nodiscard]] std::size_t part_count() const noexcept { return parts_.size(); }
    // Card `number` with its top-left at `origin`.
    void paint(gui_forms::Painter &painter, gui_forms::Point origin, std::size_t number) const;

    // Whether card `number` is open (two in three are).
    [[nodiscard]] static bool open(std::size_t number) noexcept { return number % 3U != 0U; }

  private:
    enum class Kind : std::uint8_t { fill, outline, text, title, badge, badge_text };
    struct Part final {
        Kind kind{Kind::fill};
        gui_forms::Rect bounds{};
        gui_forms::Color colour{};
        double radius{};
        gui_forms::FontSpec font{};
        std::string text{};
    };
    struct Placed final {
        double width{};
        double height{};
    };

    Placed field(std::size_t index, std::uint32_t depth, gui_forms::Point at, CardTextMeasure &measure);
    Placed group(std::size_t index, std::uint32_t depth, gui_forms::Point at, CardTextMeasure &measure);
    void add_text(gui_forms::Point baseline, std::string text, const gui_forms::FontSpec &font,
                  gui_forms::Color colour, Kind kind = Kind::text);

    std::vector<Part> parts_{};
    double width_{-1.0};
    double height_{};
    std::uint32_t depth_{};
    std::uint64_t layouts_{};
};

// The mockup's control tree, for the window or place it is shown in.
[[nodiscard]] std::shared_ptr<gui_forms::Control> make_card_stream_root();
// The mockup's window, laid out at its size, its frame clock running.
[[nodiscard]] std::unique_ptr<gui_forms::Window> make_card_stream();

} // namespace pocket_reference::exhibits
