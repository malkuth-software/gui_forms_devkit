// SPDX-License-Identifier: MIT
#include "market_board.hpp"

#include "../exhibits/exhibit_parts.hpp"
#include "frame_meter.hpp"
#include "speed_palette.hpp"

#include <gui_forms/controls/panel.hpp>
#include <gui_forms/types/painter/painter.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

namespace pocket_reference::exhibits {
namespace {

constexpr std::array<std::string_view, market_symbol_count> symbols{{
    "NVDA", "AAPL", "MSFT", "AMZN", "META", "GOOG", "TSLA", "AMD",  "AVGO", "NFLX", "ORCL",
    "CRM",  "INTC", "QCOM", "ADBE", "UBER", "BTC",  "ETH",  "SOL",  "LINK", "AVAX", "ARB",
    "SUI",  "DOGE", "IBM",  "CSCO", "SHOP", "PYPL", "SNOW", "PLTR", "COIN", "MU",
}};

// A new sparkline bar every quarter second; the ticker climbs 1.6 rows a
// second.
constexpr double spark_interval = 0.25;
constexpr double ticker_rows_per_second = 1.6;
// Price volatility per square-root second, and the heatmap's drift.
constexpr double price_sigma = 0.018;
constexpr double heat_sigma = 1.4;

std::uint64_t split_mix(std::uint64_t &state) noexcept {
    std::uint64_t value = (state += 0x9E3779B97F4A7C15ULL);
    value = (value ^ (value >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    value = (value ^ (value >> 27U)) * 0x94D049BB133111EBULL;
    return value ^ (value >> 31U);
}

} // namespace

MarketModel::MarketModel(std::uint64_t seed) : state_(seed) {
    for (std::size_t index = 0U; index < market_symbol_count; ++index) {
        const double start = 30.0 + 15.0 * static_cast<double>(index) + 40.0 * next_unit();
        price_[index] = start;
        open_[index] = start * (1.0 + 0.05 * (next_unit() - 0.5));
        double walk = start;
        for (double &bar : spark_[index]) {
            walk *= 1.0 + 0.02 * (next_unit() - 0.5);
            bar = walk;
        }
    }
    for (std::size_t level = 0U; level < market_book_levels; ++level) {
        ask_size_[level] = 600.0 + 2400.0 * next_unit();
        bid_size_[level] = 600.0 + 2400.0 * next_unit();
    }
    for (double &cell : heat_)
        cell = 9.0 * (next_unit() - 0.5);
}

double MarketModel::next_unit() noexcept {
    return static_cast<double>(split_mix(state_) >> 11U) * (1.0 / 9007199254740992.0);
}

void MarketModel::step(double seconds) {
    ++steps_;
    const double root = std::sqrt(std::max(seconds, 0.0));
    for (std::size_t index = 0U; index < market_symbol_count; ++index) {
        // A sum of three uniforms is near enough to a normal draw here.
        const double draw = (next_unit() + next_unit() + next_unit() - 1.5) * 2.0;
        price_[index] = std::max(1.0, price_[index] * std::exp(price_sigma * root * draw));
    }
    spark_clock_ += seconds;
    while (spark_clock_ >= spark_interval) {
        spark_clock_ -= spark_interval;
        spark_head_ = (spark_head_ + 1U) % market_spark_bars;
        for (std::size_t index = 0U; index < market_symbol_count; ++index)
            spark_[index][spark_head_] = price_[index];
    }
    ticker_offset_ = std::fmod(ticker_offset_ + seconds * ticker_rows_per_second,
                               static_cast<double>(market_symbol_count));

    mid_ = std::clamp(mid_ + 0.4 * root * (next_unit() - 0.5), 120.0, 165.0);
    for (std::size_t level = 0U; level < market_book_levels; ++level) {
        ask_size_[level] = std::clamp(ask_size_[level] + 900.0 * root * (next_unit() - 0.5), 300.0, 3200.0);
        bid_size_[level] = std::clamp(bid_size_[level] + 900.0 * root * (next_unit() - 0.5), 300.0, 3200.0);
    }
    for (double &cell : heat_)
        cell = std::clamp(cell + heat_sigma * root * (next_unit() - 0.5) * 2.0, -6.0, 6.0);
    volume_ = std::max(1.0, volume_ + 0.2 * root * (next_unit() - 0.5));
    orders_ = std::clamp(orders_ + 1600.0 * root * (next_unit() - 0.5), 9000.0, 26000.0);
    volatility_ = std::clamp(volatility_ + 0.8 * root * (next_unit() - 0.5), 8.0, 40.0);
    spread_ = std::clamp(spread_ + 0.05 * root * (next_unit() - 0.5), 0.2, 1.2);
}

std::string_view MarketModel::symbol(std::size_t index) const noexcept {
    return symbols[index % market_symbol_count];
}

double MarketModel::change(std::size_t index) const noexcept {
    return (price_[index] / open_[index] - 1.0) * 100.0;
}

double MarketModel::spark(std::size_t index, std::size_t bar) const noexcept {
    return spark_[index][(spark_head_ + 1U + bar) % market_spark_bars];
}

double MarketModel::book_price(std::size_t level, bool ask) const noexcept {
    const double tick = 0.05;
    const double step = tick * static_cast<double>(level + 1U);
    return ask ? mid_ + step : mid_ - step;
}

double MarketModel::book_size(std::size_t level, bool ask) const noexcept {
    return ask ? ask_size_[level] : bid_size_[level];
}

namespace {

using Text = std::array<char, 40>;

// The board: everything below the frame meter, drawn by one control.
class Board final : public gf::Control {
  public:
    explicit Board(gf::StableId stable_id) : gf::Control(std::move(stable_id)) {}

    [[nodiscard]] MarketModel &model() noexcept { return model_; }
    [[nodiscard]] bool paint_depends_on_size() const noexcept override { return true; }

    void on_paint(gf::Painter &painter, gf::Rect local_damage) override {
        static_cast<void>(local_damage);
        const gf::Rect client = client_rectangle();
        painter.fill_rect(client, speed::ground);
        constexpr double pad = 10.0;
        constexpr double gap = 8.0;
        constexpr double figures_height = 50.0;
        const gf::Rect figures{pad, pad, client.width - 2.0 * pad, figures_height};
        paint_figures(painter, figures);
        const double top = figures.y + figures.height + gap;
        const double height = std::max(0.0, client.height - top - pad);
        const double left_width = std::floor((client.width - 2.0 * pad - gap) * 0.55);
        paint_ticker(painter, gf::Rect{pad, top, left_width, height});
        const double right_x = pad + left_width + gap;
        const double right_width = client.width - pad - right_x;
        const double book_height = std::floor(height * 0.5);
        paint_book(painter, gf::Rect{right_x, top, right_width, book_height});
        paint_heat(painter, gf::Rect{right_x, top + book_height + gap, right_width, height - book_height - gap});
    }

  private:
    static gf::FontSpec font(double size, std::uint16_t weight = 400) {
        return drawn_font(gf::FontRole::control, size, weight);
    }

    // Text drawn so it ends at `right`.
    static void draw_right(gf::Painter &painter, double right, double baseline, std::string_view text,
                           const gf::FontSpec &spec, gf::Color colour) {
        const double width = painter.measure_text_utf8(text, spec).width;
        painter.draw_text_utf8(gf::Point{right - width, baseline}, text, spec, colour);
    }

    static void panel(gf::Painter &painter, gf::Rect area, std::string_view caption) {
        painter.fill_rounded_rect(area, 4.0, speed::panel);
        painter.draw_text_utf8(gf::Point{area.x + 12.0, area.y + 18.0}, caption, font(9.5, 600), speed::ink_soft);
    }

    void paint_figures(gf::Painter &painter, gf::Rect area) {
        constexpr double gap = 8.0;
        const double width = (area.width - 3.0 * gap) / 4.0;
        Text value{};
        Text delta{};
        const std::array<std::string_view, 4> captions{{"24H VOLUME", "ORDERS / SEC", "VOLATILITY", "SPREAD BPS"}};
        for (std::size_t index = 0U; index < captions.size(); ++index) {
            const gf::Rect tile{area.x + static_cast<double>(index) * (width + gap), area.y, width, area.height};
            painter.fill_rounded_rect(tile, 4.0, speed::panel);
            double change = 0.0;
            switch (index) {
            case 0U:
                std::snprintf(value.data(), value.size(), "$%.2fB", model_.volume());
                change = (model_.volume() / 46.0 - 1.0) * 100.0;
                break;
            case 1U:
                std::snprintf(value.data(), value.size(), "%.0f", model_.orders());
                change = (model_.orders() / 15500.0 - 1.0) * 100.0;
                break;
            case 2U:
                std::snprintf(value.data(), value.size(), "%.2f", model_.volatility());
                change = (model_.volatility() / 19.6 - 1.0) * 100.0;
                break;
            default:
                std::snprintf(value.data(), value.size(), "%.2f bp", model_.spread());
                change = (model_.spread() - 0.45) * 10.0;
                break;
            }
            std::snprintf(delta.data(), delta.size(), "%+.2f%%", change);
            painter.draw_text_utf8(gf::Point{tile.x + 10.0, tile.y + 16.0}, captions[index], font(8.5, 600),
                                   speed::ink_soft);
            painter.draw_text_utf8(gf::Point{tile.x + 10.0, tile.y + 38.0}, value.data(), font(15.0, 700),
                                   speed::ink_strong);
            draw_right(painter, tile.x + tile.width - 10.0, tile.y + 38.0, delta.data(), font(10.0, 600),
                       change >= 0.0 ? speed::up : speed::down);
        }
    }

    void paint_ticker(gf::Painter &painter, gf::Rect area) {
        panel(painter, area, "SYMBOL");
        const double right = area.x + area.width - 12.0;
        const double spark_x = area.x + 96.0;
        draw_right(painter, area.x + 96.0 + 120.0, area.y + 18.0, "SPARKLINE", font(9.5, 600), speed::ink_soft);
        draw_right(painter, right - 72.0, area.y + 18.0, "PRICE", font(9.5, 600), speed::ink_soft);
        draw_right(painter, right, area.y + 18.0, "24H", font(9.5, 600), speed::ink_soft);

        constexpr double row_height = 24.0;
        const double rows_top = area.y + 30.0;
        const gf::Rect rows{area.x, rows_top, area.width, std::max(0.0, area.y + area.height - rows_top - 6.0)};
        painter.save();
        painter.clip_rect(rows);
        const double offset = model_.ticker_offset();
        const double whole = std::floor(offset);
        const double fraction = offset - whole;
        const std::size_t visible = static_cast<std::size_t>(rows.height / row_height) + 2U;
        Text price{};
        Text change{};
        const gf::FontSpec symbol_font = font(11.0, 700);
        const gf::FontSpec number_font = font(11.0, 400);
        for (std::size_t slot = 0U; slot < visible; ++slot) {
            const std::size_t index = (static_cast<std::size_t>(whole) + slot) % market_symbol_count;
            const double y = rows_top + (static_cast<double>(slot) - fraction) * row_height;
            const double baseline = y + 16.0;
            painter.draw_text_utf8(gf::Point{area.x + 14.0, baseline}, model_.symbol(index), symbol_font,
                                   speed::ink);
            paint_spark(painter, index, gf::Rect{spark_x, y + 4.0, 120.0, row_height - 8.0});
            const double move = model_.change(index);
            std::snprintf(price.data(), price.size(), "$%.2f", model_.price(index));
            std::snprintf(change.data(), change.size(), "%+.2f%%", move);
            draw_right(painter, right - 72.0, baseline, price.data(), number_font, speed::ink);
            draw_right(painter, right, baseline, change.data(), number_font, move >= 0.0 ? speed::up : speed::down);
        }
        painter.restore();
    }

    void paint_spark(gf::Painter &painter, std::size_t index, gf::Rect area) {
        double low = model_.spark(index, 0U);
        double high = low;
        for (std::size_t bar = 1U; bar < market_spark_bars; ++bar) {
            low = std::min(low, model_.spark(index, bar));
            high = std::max(high, model_.spark(index, bar));
        }
        const double span = std::max(high - low, 1e-9);
        const double bar_width = area.width / static_cast<double>(market_spark_bars);
        const bool rising = model_.spark(index, market_spark_bars - 1U) >= model_.spark(index, 0U);
        const gf::Color colour = rising ? speed::up : speed::down;
        for (std::size_t bar = 0U; bar < market_spark_bars; ++bar) {
            const double level = 0.2 + 0.8 * (model_.spark(index, bar) - low) / span;
            const double height = area.height * level;
            painter.fill_rect(gf::Rect{area.x + static_cast<double>(bar) * bar_width,
                                       area.y + area.height - height, bar_width - 2.0, height},
                              colour);
        }
    }

    void paint_book(gf::Painter &painter, gf::Rect area) {
        panel(painter, area, "ORDER BOOK   NVDA / USD");
        const double rows_top = area.y + 28.0;
        const double row_height = std::max(8.0, (area.height - 34.0) / static_cast<double>(2U * market_book_levels));
        const double depth_width = area.width * 0.45;
        const double right = area.x + area.width - 10.0;
        Text price{};
        Text size{};
        const gf::FontSpec number_font = font(10.0, 400);
        for (std::size_t line = 0U; line < 2U * market_book_levels; ++line) {
            const bool ask = line < market_book_levels;
            const std::size_t level = ask ? market_book_levels - 1U - line : line - market_book_levels;
            const double y = rows_top + static_cast<double>(line) * row_height;
            const double amount = model_.book_size(level, ask);
            const double bar = depth_width * amount / 3200.0;
            painter.fill_rect(gf::Rect{right - bar, y + 1.0, bar, row_height - 2.0},
                              ask ? speed::down_deep : speed::up_deep);
            std::snprintf(price.data(), price.size(), "%.2f", model_.book_price(level, ask));
            std::snprintf(size.data(), size.size(), "%.0f", amount);
            const double baseline = y + row_height * 0.5 + 4.0;
            painter.draw_text_utf8(gf::Point{area.x + 12.0, baseline}, price.data(), number_font,
                                   ask ? speed::down : speed::up);
            painter.draw_text_utf8(gf::Point{area.x + 70.0, baseline}, size.data(), number_font, speed::ink_soft);
        }
    }

    void paint_heat(gf::Painter &painter, gf::Rect area) {
        panel(painter, area, "SECTOR HEATMAP");
        constexpr double gap = 3.0;
        const double grid_top = area.y + 28.0;
        const double cell_width =
            (area.width - 20.0 - gap * static_cast<double>(market_heat_columns - 1U)) / static_cast<double>(market_heat_columns);
        const double cell_height =
            (area.height - 36.0 - gap * static_cast<double>(market_heat_rows - 1U)) / static_cast<double>(market_heat_rows);
        Text change{};
        const gf::FontSpec name_font = font(9.5, 700);
        const gf::FontSpec number_font = font(8.5, 400);
        for (std::size_t row = 0U; row < market_heat_rows; ++row) {
            for (std::size_t column = 0U; column < market_heat_columns; ++column) {
                const std::size_t cell = row * market_heat_columns + column;
                const double move = model_.heat(cell);
                const double strength = std::min(std::abs(move) / 5.0, 1.0);
                const gf::Rect tile{area.x + 10.0 + static_cast<double>(column) * (cell_width + gap),
                                    grid_top + static_cast<double>(row) * (cell_height + gap), cell_width, cell_height};
                painter.fill_rect(tile, speed::mixed(speed::panel_raised, move >= 0.0 ? speed::up_deep : speed::down_deep,
                                                     0.35 + 0.65 * strength));
                painter.draw_text_utf8(gf::Point{tile.x + 6.0, tile.y + 14.0}, model_.symbol(cell), name_font,
                                       speed::ink_strong);
                std::snprintf(change.data(), change.size(), "%+.2f%%", move);
                painter.draw_text_utf8(gf::Point{tile.x + 6.0, tile.y + 27.0}, change.data(), number_font,
                                       move >= 0.0 ? speed::up : speed::down);
            }
        }
    }

    MarketModel model_{};
};

class MarketBoard final : public gf::Panel, public FrameStep {
  public:
    explicit MarketBoard(gf::StableId stable_id) : gf::Panel(std::move(stable_id)) {}

    void build() {
        const double width = market_board_size.width;
        const double height = market_board_size.height;
        meter_ = gf::make_control<FrameMeter>(gf::StableId("market.meter"), "GUI.Forms");
        (*meter_).anchor = anchor_top_wide;
        add_at(*this, meter_, gf::Rect{0.0, 0.0, width, frame_meter_height});
        board_ = gf::make_control<Board>(gf::StableId("market.board"));
        (*board_).anchor = anchor_all;
        add_at(*this, board_, gf::Rect{0.0, frame_meter_height, width, height - frame_meter_height});
        (*meter_).set_step(this);
    }

    void step(double seconds) override {
        (*board_).model().step(seconds);
        (*board_).invalidate(gf::Dirty::paint);
    }

  protected:
    void on_dispose() noexcept override {
        if (meter_)
            (*meter_).set_step(nullptr);
        gf::Panel::on_dispose();
    }

  private:
    std::shared_ptr<FrameMeter> meter_{};
    std::shared_ptr<Board> board_{};
};

} // namespace

std::unique_ptr<gf::Window> make_market_board() {
    std::shared_ptr<MarketBoard> root = gf::make_control<MarketBoard>(gf::StableId("market.root"));
    (*root).build();
    std::unique_ptr<gf::Window> window = std::make_unique<gf::Window>(root, market_board_size);
    (*window).perform_layout();
    return window;
}

} // namespace pocket_reference::exhibits
