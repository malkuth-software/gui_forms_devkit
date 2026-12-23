// SPDX-License-Identifier: MIT
#pragma once
// Mockup market-board: a trading dashboard repainted every frame. A mockup,
// not a program: every number is a random walk made here, and nothing is
// fetched. What is real is the speed: four figures, a ticker of 32 symbols
// scrolling up the left (and by the wheel) with sparklines, prices and changes, an order book
// with depth bars and a sector heatmap all change every frame, drawn by one
// control from a model stepped by the frame clock (frame_meter.hpp). Values
// change per frame; nothing is laid out per frame.
#include <gui_forms/control/control/control.hpp>
#include <gui_forms/types/geometry/geometry.hpp>
#include <gui_forms/window/window.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string_view>

namespace pocket_reference::exhibits {

inline constexpr std::string_view market_board_id = "market-board";
inline constexpr gui_forms::Size market_board_size{1280.0, 720.0};
inline constexpr std::size_t market_symbol_count = 32U;
inline constexpr std::size_t market_spark_points = 48U;
inline constexpr std::size_t market_book_levels = 10U;
inline constexpr std::size_t market_heat_rows = 6U;
inline constexpr std::size_t market_heat_columns = 8U;

// The model the board draws, stepped once a frame. Deterministic from its
// seed, so a capture or a test sees the same board.
class MarketModel final {
  public:
    explicit MarketModel(std::uint64_t seed = 0x5EED5EEDULL);
    void step(double seconds);

    [[nodiscard]] std::string_view symbol(std::size_t index) const noexcept;
    [[nodiscard]] double price(std::size_t index) const noexcept { return price_[index]; }
    // Percent change from the symbol's opening price.
    [[nodiscard]] double change(std::size_t index) const noexcept;
    // The sparkline's point `point` (0 oldest), a price; the newest point is
    // the live price.
    [[nodiscard]] double spark(std::size_t index, std::size_t point) const noexcept;
    // How far (0 to 1) the sparkline has moved towards its next sample, so
    // the line slides left smoothly between samples.
    [[nodiscard]] double spark_phase() const noexcept;
    // Seconds since the symbol's price last ticked, for the price's flash;
    // and whether that tick was up.
    [[nodiscard]] double since_tick(std::size_t index) const noexcept { return since_tick_[index]; }
    [[nodiscard]] bool ticked_up(std::size_t index) const noexcept { return ticked_up_[index]; }
    // Rows the ticker has scrolled, fractional.
    [[nodiscard]] double ticker_offset() const noexcept { return ticker_offset_; }
    [[nodiscard]] double book_price(std::size_t level, bool ask) const noexcept;
    [[nodiscard]] double book_size(std::size_t level, bool ask) const noexcept;
    [[nodiscard]] double heat(std::size_t cell) const noexcept { return heat_[cell]; }
    [[nodiscard]] double volume() const noexcept { return volume_; }
    [[nodiscard]] double orders() const noexcept { return orders_; }
    [[nodiscard]] double volatility() const noexcept { return volatility_; }
    [[nodiscard]] double spread() const noexcept { return spread_; }
    [[nodiscard]] std::uint64_t steps() const noexcept { return steps_; }
    // What changed in the last step, so the board damages only that: the
    // figure tiles, the order book's levels (all of them when the mid price
    // moved) and the heatmap cells. The ticker moves every step.
    [[nodiscard]] bool figure_changed(std::size_t index) const noexcept { return figure_changed_[index]; }
    [[nodiscard]] bool book_level_changed(std::size_t level, bool ask) const noexcept;
    [[nodiscard]] bool book_moved() const noexcept { return book_moved_; }
    [[nodiscard]] bool heat_changed(std::size_t cell) const noexcept { return heat_changed_[cell]; }

  private:
    double next_unit() noexcept;

    std::uint64_t state_;
    std::array<double, market_symbol_count> price_{};
    std::array<double, market_symbol_count> open_{};
    std::array<std::array<double, market_spark_points>, market_symbol_count> spark_{};
    std::array<double, market_symbol_count> since_tick_{};
    std::array<bool, market_symbol_count> ticked_up_{};
    std::size_t spark_head_{};
    double spark_clock_{};
    double ticker_offset_{};
    double mid_{142.5};
    std::array<double, market_book_levels> ask_size_{};
    std::array<double, market_book_levels> bid_size_{};
    std::array<double, market_heat_rows * market_heat_columns> heat_{};
    std::array<bool, 4> figure_changed_{};
    std::array<bool, market_book_levels> ask_changed_{};
    std::array<bool, market_book_levels> bid_changed_{};
    std::array<bool, market_heat_rows * market_heat_columns> heat_changed_{};
    bool book_moved_{};
    double volume_{46.85};
    double orders_{17200.0};
    double volatility_{19.3};
    double spread_{0.48};
    std::uint64_t steps_{};
};

// The mockup's control tree, for the window or place it is shown in.
[[nodiscard]] std::shared_ptr<gui_forms::Control> make_market_board_root();
// The mockup's window, laid out at its size, its frame clock running.
[[nodiscard]] std::unique_ptr<gui_forms::Window> make_market_board();

} // namespace pocket_reference::exhibits
