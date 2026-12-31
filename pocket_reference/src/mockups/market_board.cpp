// SPDX-License-Identifier: MIT
#include "market_board.hpp"

#include "../exhibits/exhibit_parts.hpp"
#include "frame_meter.hpp"
#include "speed_palette.hpp"
#include "speed_stage.hpp"

#include <gui_forms/controls/numeric_up_down.hpp>
#include <gui_forms/controls/panel.hpp>
#include <gui_forms/surface_root/sub_surface/sub_surface_host.hpp>
#include <gui_forms/surface_root/surface_root.hpp>
#include <gui_forms/event/event/event.hpp>
#include <gui_forms/events/mouse_events/mouse_events.hpp>
#include <gui_forms/types/paint_marks/paint_marks.hpp>
#include <gui_forms/types/paint_path/paint_path.hpp>
#include <gui_forms/types/painter/painter.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <stxlib/optional.hpp>
#include <utility>
#include <vector>

namespace pocket_reference::exhibits {
namespace {

constexpr std::array<std::string_view, market_symbol_count> symbols{{
    "NVDA", "AAPL", "MSFT", "AMZN", "META", "GOOG", "TSLA", "AMD",  "AVGO", "NFLX", "ORCL",
    "CRM",  "INTC", "QCOM", "ADBE", "UBER", "BTC",  "ETH",  "SOL",  "LINK", "AVAX", "ARB",
    "SUI",  "DOGE", "IBM",  "CSCO", "SHOP", "PYPL", "SNOW", "PLTR", "COIN", "MU",
}};

// A new sparkline sample every 0.15 s; each symbol's price ticks about
// eight times a second; the ticker climbs 1.6 rows a second.
constexpr double spark_interval = 0.15;
constexpr double ticks_per_second = 8.0;
constexpr double ticker_rows_per_second = 1.6;
// Price volatility per square-root second, and the heatmap's drift.
constexpr double price_sigma = 0.018;
constexpr double heat_sigma = 1.4;

// The chance that something happening `per_second` times a second happens
// within `span` seconds (near enough for a frame's span).
double chance_in(double per_second, double span) noexcept { return std::min(1.0, per_second * span); }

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
        // A history that walks into today's price.
        // Stored in the ring's display order (spark() reads point p at
        // head + 2 + p), newest first, walking back from the start price.
        double walk = start;
        for (std::size_t point = market_spark_points - 1U; point-- > 0U;) {
            spark_[index][(spark_head_ + 2U + point) % market_spark_points] = walk;
            walk *= 1.0 + 0.012 * (next_unit() - 0.5);
        }
        spark_[index][(spark_head_ + 1U) % market_spark_points] = walk;
        since_tick_[index] = 1.0 + next_unit();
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
    // Each price ticks at random moments, about ticks_per_second times a
    // second, by a step sized to the time since its last tick.
    const double chance = chance_in(ticks_per_second, std::max(seconds, 0.0));
    for (std::size_t index = 0U; index < market_symbol_count; ++index) {
        since_tick_[index] += seconds;
        if (next_unit() >= chance)
            continue;
        // A sum of three uniforms is near enough to a normal draw here.
        const double draw = (next_unit() + next_unit() + next_unit() - 1.5) * 2.0;
        const double gap = std::sqrt(std::min(since_tick_[index], 1.0));
        const double before = price_[index];
        price_[index] = std::max(1.0, before * std::exp(price_sigma * gap * draw));
        ticked_up_[index] = price_[index] >= before;
        since_tick_[index] = 0.0;
    }
    spark_clock_ += seconds;
    while (spark_clock_ >= spark_interval) {
        spark_clock_ -= spark_interval;
        spark_head_ = (spark_head_ + 1U) % market_spark_points;
        for (std::size_t index = 0U; index < market_symbol_count; ++index)
            spark_[index][spark_head_] = price_[index];
    }
    ticker_offset_ = std::fmod(ticker_offset_ + seconds * ticker_rows_per_second,
                               static_cast<double>(market_symbol_count));

    // The rest change at random moments, each about as often as its rate
    // below, by a step sized to the gap, and say so for the board's damage.
    const double span = std::max(seconds, 0.0);
    book_moved_ = next_unit() < chance_in(1.0, span);
    if (book_moved_)
        mid_ = std::clamp(mid_ + 0.05 * (next_unit() < 0.5 ? -1.0 : 1.0), 120.0, 165.0);
    for (std::size_t level = 0U; level < market_book_levels; ++level) {
        ask_changed_[level] = next_unit() < chance_in(3.0, span);
        if (ask_changed_[level])
            ask_size_[level] = std::clamp(ask_size_[level] + 700.0 * (next_unit() - 0.5), 300.0, 3200.0);
        bid_changed_[level] = next_unit() < chance_in(3.0, span);
        if (bid_changed_[level])
            bid_size_[level] = std::clamp(bid_size_[level] + 700.0 * (next_unit() - 0.5), 300.0, 3200.0);
    }
    for (std::size_t cell = 0U; cell < heat_.size(); ++cell) {
        heat_changed_[cell] = next_unit() < chance_in(1.2, span);
        if (heat_changed_[cell])
            heat_[cell] = std::clamp(heat_[cell] + 1.2 * (next_unit() - 0.5), -6.0, 6.0);
    }
    for (std::size_t figure = 0U; figure < figure_changed_.size(); ++figure)
        figure_changed_[figure] = next_unit() < chance_in(2.0, span);
    if (figure_changed_[0])
        volume_ = std::max(1.0, volume_ + 0.12 * (next_unit() - 0.5));
    if (figure_changed_[1])
        orders_ = std::clamp(orders_ + 900.0 * (next_unit() - 0.5), 9000.0, 26000.0);
    if (figure_changed_[2])
        volatility_ = std::clamp(volatility_ + 0.5 * (next_unit() - 0.5), 8.0, 40.0);
    if (figure_changed_[3])
        spread_ = std::clamp(spread_ + 0.03 * (next_unit() - 0.5), 0.2, 1.2);
}

bool MarketModel::book_level_changed(std::size_t level, bool ask) const noexcept {
    return book_moved_ || (ask ? ask_changed_[level] : bid_changed_[level]);
}

std::string_view MarketModel::symbol(std::size_t index) const noexcept {
    return symbols[index % market_symbol_count];
}

double MarketModel::change(std::size_t index) const noexcept {
    return (price_[index] / open_[index] - 1.0) * 100.0;
}

double MarketModel::spark(std::size_t index, std::size_t point) const noexcept {
    if (point + 1U >= market_spark_points)
        return price_[index];
    return spark_[index][(spark_head_ + 2U + point) % market_spark_points];
}

double MarketModel::spark_phase() const noexcept { return std::clamp(spark_clock_ / spark_interval, 0.0, 1.0); }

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

// The toolbar's command to the board: its steps per second.
constexpr std::uint32_t market_rate = 1U;
constexpr double market_default_rate = 60.0;
// POCKET_MARKET_RATE starts the board at another rate (a comparison run).
double initial_market_rate() {
    // std-rules: allow(getenv) read once when the board is built
    const char *const value = std::getenv("POCKET_MARKET_RATE");
    const double rate = value != nullptr ? std::atof(value) : 0.0;
    return rate > 0.0 ? std::clamp(rate, 15.0, 400.0) : market_default_rate;
}
constexpr double market_toolbar_height = 40.0;

// The board: everything below the frame meter, drawn by one control.
// The board: everything below the frame meter, drawn by one control on the
// sub-surface's thread, which steps its model each frame.
class Board final : public SpeedStage {
  public:
    explicit Board(gf::StableId stable_id) : SpeedStage(std::move(stable_id)) {}

    [[nodiscard]] MarketModel &model() noexcept { return model_; }

    // The board fills its own ground: no themed surface material beneath it,
    // which the base would composite into every damaged rectangle each frame.
    void on_paint_background(gf::PaintEventArgs &arguments) override { static_cast<void>(arguments); }

    void command(std::uint32_t kind, double value) override {
        if (kind == market_rate)
            set_rate(value);
    }

  protected:
    void step(double seconds) override {
        model_.step(seconds);
        // The ticker moves every step; the rest only where the model says
        // it changed. Few items change in one step, so the damage stays
        // well under the window's 64 rectangles; the book's rows tile
        // exactly and join into one.
        const Areas areas = areas_of(client_rectangle());
        invalidate(areas.ticker);
        for (std::size_t index = 0U; index < 4U; ++index) {
            if (model_.figure_changed(index))
                invalidate(figure_tile(areas.figures, index));
        }
        for (std::size_t line = 0U; line < 2U * market_book_levels; ++line) {
            const bool ask = line < market_book_levels;
            const std::size_t level = ask ? market_book_levels - 1U - line : line - market_book_levels;
            if (model_.book_level_changed(level, ask))
                invalidate(book_row(areas.book, line));
        }
        for (std::size_t cell = 0U; cell < market_heat_rows * market_heat_columns; ++cell) {
            if (model_.heat_changed(cell))
                invalidate(heat_cell(areas.heat, cell));
        }
    }

  public:
    [[nodiscard]] bool paint_depends_on_size() const noexcept override { return true; }

    void on_paint(gf::Painter &painter, gf::Rect local_damage) override {
        static_cast<void>(local_damage);
        const gf::Rect client = client_rectangle();
        painter.fill_rect(client, speed::ground);
        const Areas areas = areas_of(client);
        paint_figures(painter, areas.figures);
        paint_ticker(painter, areas.ticker);
        paint_book(painter, areas.book);
        paint_heat(painter, areas.heat);
    }

    // The wheel scrolls the ticker when the pointer is over it.
    void on_mouse_wheel(gf::MouseEventArgs &arguments) override {
        const gf::Point at = arguments.location;
        const bool over = at.x >= rows_.x && at.x < rows_.x + rows_.width && at.y >= rows_.y &&
                          at.y < rows_.y + rows_.height;
        if (!over || arguments.wheel_delta.y == 0.0) {
            gf::Control::on_mouse_wheel(arguments);
            return;
        }
        const double rows = arguments.wheel_unit == gf::WheelDeltaUnit::pixels
                                ? arguments.wheel_delta.y / ticker_row_height
                                : arguments.wheel_delta.y * 3.0;
        wheel_rows_ -= rows;
        arguments.handled = true;
        invalidate(gf::Dirty::paint);
    }

  private:
    static constexpr double ticker_row_height = 26.0;

    // The four areas of the board at `client`, and each item's rectangle in
    // them: painting and damage use the same arithmetic.
    struct Areas final {
        gf::Rect figures{};
        gf::Rect ticker{};
        gf::Rect book{};
        gf::Rect heat{};
    };
    static Areas areas_of(gf::Rect client) {
        constexpr double pad = 10.0;
        constexpr double gap = 8.0;
        constexpr double figures_height = 50.0;
        Areas areas{};
        areas.figures = gf::Rect{pad, pad, client.width - 2.0 * pad, figures_height};
        const double top = areas.figures.y + areas.figures.height + gap;
        const double height = std::max(0.0, client.height - top - pad);
        const double left_width = std::floor((client.width - 2.0 * pad - gap) * 0.55);
        areas.ticker = gf::Rect{pad, top, left_width, height};
        const double right_x = pad + left_width + gap;
        const double right_width = client.width - pad - right_x;
        const double book_height = std::floor(height * 0.5);
        areas.book = gf::Rect{right_x, top, right_width, book_height};
        areas.heat = gf::Rect{right_x, top + book_height + gap, right_width, height - book_height - gap};
        return areas;
    }
    static gf::Rect figure_tile(gf::Rect area, std::size_t index) {
        constexpr double gap = 8.0;
        const double width = (area.width - 3.0 * gap) / 4.0;
        return gf::Rect{area.x + static_cast<double>(index) * (width + gap), area.y, width, area.height};
    }
    static gf::Rect book_row(gf::Rect area, std::size_t line) {
        const double row_height = std::max(8.0, (area.height - 34.0) / static_cast<double>(2U * market_book_levels));
        return gf::Rect{area.x, area.y + 28.0 + static_cast<double>(line) * row_height, area.width, row_height};
    }
    static gf::Rect heat_cell(gf::Rect area, std::size_t cell) {
        constexpr double gap = 3.0;
        const double cell_width = (area.width - 20.0 - gap * static_cast<double>(market_heat_columns - 1U)) /
                                  static_cast<double>(market_heat_columns);
        const double cell_height = (area.height - 36.0 - gap * static_cast<double>(market_heat_rows - 1U)) /
                                   static_cast<double>(market_heat_rows);
        const std::size_t row = cell / market_heat_columns;
        const std::size_t column = cell % market_heat_columns;
        return gf::Rect{area.x + 10.0 + static_cast<double>(column) * (cell_width + gap),
                        area.y + 28.0 + static_cast<double>(row) * (cell_height + gap), cell_width, cell_height};
    }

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
        Text value{};
        Text delta{};
        const std::array<std::string_view, 4> captions{{"24H VOLUME", "ORDERS / SEC", "VOLATILITY", "SPREAD BPS"}};
        for (std::size_t index = 0U; index < captions.size(); ++index) {
            const gf::Rect tile = figure_tile(area, index);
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

    // The ticker: a list that climbs by itself and also scrolls by the wheel.
    void paint_ticker(gf::Painter &painter, gf::Rect area) {
        panel(painter, area, "SYMBOL");
        const double right = area.x + area.width - 18.0;
        const double spark_x = area.x + 88.0;
        const double spark_width = std::clamp(area.width - 88.0 - 200.0, 80.0, 220.0);
        painter.draw_text_utf8(gf::Point{spark_x, area.y + 18.0}, "SPARKLINE", font(9.5, 600), speed::ink_soft);
        draw_right(painter, right - 78.0, area.y + 18.0, "PRICE", font(9.5, 600), speed::ink_soft);
        draw_right(painter, right, area.y + 18.0, "24H", font(9.5, 600), speed::ink_soft);

        const double rows_top = area.y + 28.0;
        rows_ = gf::Rect{area.x, rows_top, area.width, std::max(0.0, area.y + area.height - rows_top - 6.0)};
        painter.save();
        painter.clip_rect(rows_);
        const double count = static_cast<double>(market_symbol_count);
        double offset = std::fmod(model_.ticker_offset() + wheel_rows_, count);
        if (offset < 0.0)
            offset += count;
        const double whole = std::floor(offset);
        const double fraction = offset - whole;
        const std::size_t visible = static_cast<std::size_t>(rows_.height / ticker_row_height) + 2U;
        Text price{};
        Text change{};
        const gf::FontSpec symbol_font = font(11.0, 700);
        const gf::FontSpec number_font = font(11.0, 500);
        for (std::size_t slot = 0U; slot < visible; ++slot) {
            const std::size_t index = (static_cast<std::size_t>(whole) + slot) % market_symbol_count;
            const double y = rows_top + (static_cast<double>(slot) - fraction) * ticker_row_height;
            const gf::Color row_ground = index % 2U == 1U ? speed::stripe : speed::panel;
            if (index % 2U == 1U)
                painter.fill_rect(gf::Rect{area.x + 6.0, y, area.width - 18.0, ticker_row_height}, speed::stripe);
            const double baseline = y + 17.0;
            painter.draw_text_utf8(gf::Point{area.x + 14.0, baseline}, model_.symbol(index), symbol_font, speed::ink);
            paint_spark(painter, index, gf::Rect{spark_x, y + 4.0, spark_width, ticker_row_height - 8.0}, row_ground);
            // The price flashes in the tick's colour and fades over 0.6 s.
            const double flash = std::max(0.0, 1.0 - model_.since_tick(index) / 0.6);
            const gf::Color tick_colour = model_.ticked_up(index) ? speed::up : speed::down;
            std::snprintf(price.data(), price.size(), "$%.2f", model_.price(index));
            if (flash > 0.0) {
                const double width = painter.measure_text_utf8(price.data(), number_font).width;
                painter.fill_rounded_rect(gf::Rect{right - 78.0 - width - 5.0, y + 3.0, width + 10.0,
                                                   ticker_row_height - 6.0},
                                          3.0, gf::Color::rgba(tick_colour.red, tick_colour.green, tick_colour.blue,
                                                               static_cast<std::uint8_t>(70.0 * flash)));
            }
            draw_right(painter, right - 78.0, baseline, price.data(), number_font,
                       speed::mixed(speed::ink, tick_colour, 0.8 * flash));
            const double move = model_.change(index);
            std::snprintf(change.data(), change.size(), "%+.2f%%", move);
            draw_right(painter, right, baseline, change.data(), number_font, move >= 0.0 ? speed::up : speed::down);
        }
        painter.restore();
        // The scroll thumb: where the view stands in the 32 symbols.
        const gf::Rect track{area.x + area.width - 8.0, rows_.y + 2.0, 4.0, std::max(0.0, rows_.height - 4.0)};
        const double thumb = track.height * std::min(1.0, rows_.height / ticker_row_height / count);
        const double thumb_y = track.y + (track.height - thumb) * (offset / count);
        painter.fill_rounded_rect(gf::Rect{track.x, thumb_y, track.width, thumb}, 2.0, speed::track);
    }

    // A sparkline: the price as a smooth line sliding left between samples,
    // shaded beneath, with a bright dot at the live end.
    void paint_spark(gf::Painter &painter, std::size_t index, gf::Rect area, gf::Color ground) {
        double low = model_.spark(index, 0U);
        double high = low;
        for (std::size_t point = 1U; point < market_spark_points; ++point) {
            low = std::min(low, model_.spark(index, point));
            high = std::max(high, model_.spark(index, point));
        }
        const double span = std::max(high - low, high * 1e-4);
        const double step = area.width / static_cast<double>(market_spark_points - 2U);
        const double phase = model_.spark_phase();
        line_.clear();
        for (std::size_t point = 0U; point + 1U < market_spark_points; ++point) {
            const double x = area.x + (static_cast<double>(point) - phase) * step;
            line_.push_back(gf::Point{x, area.y + area.height * (1.0 - (model_.spark(index, point) - low) / span)});
        }
        const gf::Point lead{area.x + area.width,
                             area.y + area.height * (1.0 - (model_.spark(index, market_spark_points - 1U) - low) / span)};
        line_.push_back(lead);
        const bool rising = model_.spark(index, market_spark_points - 1U) >= model_.spark(index, 0U);
        const gf::Color colour = rising ? speed::up : speed::down;

        // The area under the line, as a path.
        verbs_.clear();
        outline_.clear();
        verbs_.push_back(gf::PaintPathVerb::move_to);
        outline_.push_back(gf::Point{line_.front().x, area.y + area.height});
        for (const gf::Point &point : line_) {
            verbs_.push_back(gf::PaintPathVerb::line_to);
            outline_.push_back(point);
        }
        verbs_.push_back(gf::PaintPathVerb::line_to);
        outline_.push_back(gf::Point{lead.x, area.y + area.height});
        verbs_.push_back(gf::PaintPathVerb::close);
        const gf::Rect shade_box{area.x, area.y - 3.0, area.width, area.height + 3.0};
        painter.save();
        painter.clip_rect(gf::Rect{area.x, area.y - 3.0, area.width + 6.0, area.height + 6.0});
        {
            // The shade without a clip (a path clip costs Skia an
            // anti-aliased mask per sparkline): the area filled solid, then
            // the row's own ground laid over it fading in towards the foot,
            // so the shade fades out as a gradient fill would.
            painter.fill_path(gf::PaintPathView{verbs_, outline_},
                              gf::Color::rgba(colour.red, colour.green, colour.blue, 110), gf::PolygonFillRule::nonzero);
            const std::array<gf::GradientStop, 2> fade{{
                gf::GradientStop{0.0, gf::Color::rgba(ground.red, ground.green, ground.blue, 0)},
                gf::GradientStop{1.0, ground},
            }};
            painter.fill_linear_gradient(shade_box, gf::Point{area.x, area.y}, gf::Point{area.x, area.y + area.height},
                                         fade);
        }
        gf::StrokeStyle stroke{};
        stroke.color = colour;
        stroke.width = 1.6;
        stroke.join = gf::StrokeJoin::round;
        stroke.cap = gf::StrokeCap::round;
        painter.stroke_polyline(line_, stroke);
        painter.restore();
        // The lead: a soft halo and a bright dot.
        painter.fill_rounded_rect(gf::Rect{lead.x - 4.5, lead.y - 4.5, 9.0, 9.0}, 4.5,
                                  gf::Color::rgba(colour.red, colour.green, colour.blue, 80));
        painter.fill_rounded_rect(gf::Rect{lead.x - 2.2, lead.y - 2.2, 4.4, 4.4}, 2.2,
                                  speed::mixed(colour, gf::Color::rgba(255, 255, 255), 0.6));
    }

    void paint_book(gf::Painter &painter, gf::Rect area) {
        panel(painter, area, "ORDER BOOK   NVDA / USD");
        const double depth_width = area.width * 0.45;
        const double right = area.x + area.width - 10.0;
        Text price{};
        Text size{};
        const gf::FontSpec number_font = font(10.0, 400);
        for (std::size_t line = 0U; line < 2U * market_book_levels; ++line) {
            const bool ask = line < market_book_levels;
            const std::size_t level = ask ? market_book_levels - 1U - line : line - market_book_levels;
            const gf::Rect row = book_row(area, line);
            const double y = row.y;
            const double row_height = row.height;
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
        Text change{};
        const gf::FontSpec name_font = font(9.5, 700);
        const gf::FontSpec number_font = font(8.5, 400);
        for (std::size_t row = 0U; row < market_heat_rows; ++row) {
            for (std::size_t column = 0U; column < market_heat_columns; ++column) {
                const std::size_t cell = row * market_heat_columns + column;
                const double move = model_.heat(cell);
                const double strength = std::min(std::abs(move) / 5.0, 1.0);
                const gf::Rect tile = heat_cell(area, cell);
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
    // The ticker's rows, kept from the last paint for the wheel, and how far
    // the wheel has moved it.
    gf::Rect rows_{};
    double wheel_rows_{};
    // The sparklines' scratch, kept so a frame allocates nothing once warm.
    std::vector<gf::Point> line_{};
    std::vector<gf::Point> outline_{};
    std::vector<gf::PaintPathVerb> verbs_{};
};

// Makes the board on the sub-surface's thread.
struct MakeBoard final {
    std::shared_ptr<SpeedStage> operator()() const {
        return gf::make_control<Board>(gf::StableId("market.board"));
    }
};

// The window's side: the frame meter, and the host the board's sub-surface
// is composed into.
class MarketBoard final : public gf::Panel, public FrameStep {
  public:
    explicit MarketBoard(gf::StableId stable_id) : gf::Panel(std::move(stable_id)) {}

    void build() {
        const double width = market_board_size.width;
        const double height = market_board_size.height;
        meter_ = gf::make_control<FrameMeter>(gf::StableId("market.meter"), "GUI.Forms");
        (*meter_).anchor = anchor_top_wide;
        add_at(*this, meter_, gf::Rect{0.0, 0.0, width, frame_meter_height});

        std::shared_ptr<gf::Panel> tools = gf::make_control<gf::Panel>(gf::StableId("market.tools"));
        (*tools).anchor = anchor_top_wide;
        add_at(*this, tools, gf::Rect{0.0, frame_meter_height, width, market_toolbar_height});
        add_at(*tools, make_label("market.rate.caption", "Rate", 12.0), gf::Rect{14.0, 10.0, 36.0, 20.0});
        rate_ = gf::make_control<gf::NumericUpDown>(gf::StableId("market.rate"));
        (*rate_).accessible_name = "Frames the board steps and publishes each second";
        (*rate_).minimum = 15.0;
        (*rate_).maximum = 400.0;
        (*rate_).increment = 15.0;
        (*rate_).value = initial_market_rate();
        add_at(*tools, rate_, gf::Rect{52.0, 6.0, 76.0, 26.0});
        add_at(*tools,
               make_label("market.rate.note",
                          "frames a second, stepped and published on the board's own thread whatever the window does",
                          11.5),
               gf::Rect{138.0, 10.0, width - 152.0, 20.0});

        const double top = frame_meter_height + market_toolbar_height;
        host_ = gf::make_control<gf::SubSurfaceHost>(gf::StableId("market.live"));
        (*host_).anchor = anchor_all;
        add_at(*this, host_, gf::Rect{0.0, top, width, height - top});
        gf::on((*rate_).value_changed(), *this, &MarketBoard::on_rate);
        (*meter_).set_host(host_);
        (*meter_).set_step(this);
    }

    // The sub-surface's content, given on the meter's first step, once the
    // window is on screen (see tile_sweep.cpp: the framebuffer arrives only
    // with the host's painter), with the rate the toolbar shows.
    void step(double seconds) override {
        static_cast<void>(seconds);
        if (content_started_)
            return;
        content_started_ = true;
        (*host_).set_content(std::make_unique<SpeedContent>(MakeBoard{}, slot_), true);
        post_stage_command((*host_).dispatcher(), slot_, market_rate, (*rate_).value.read());
    }

  protected:
    void on_dispose() noexcept override {
        if (meter_)
            (*meter_).set_step(nullptr);
        gf::Panel::on_dispose();
    }

  private:
    void on_rate(double value) { post_stage_command((*host_).dispatcher(), slot_, market_rate, value); }

    std::shared_ptr<FrameMeter> meter_{};
    std::shared_ptr<gf::NumericUpDown> rate_{};
    std::shared_ptr<gf::SubSurfaceHost> host_{};
    std::shared_ptr<StageSlot> slot_ = std::make_shared<StageSlot>();
    bool content_started_{};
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
