// SPDX-License-Identifier: MIT
#include "pump_station_desk.hpp"

#include "exhibit_parts.hpp"

#include <gui_forms/animation/animation_timer/animation_timer.hpp>
#include <gui_forms/controls/button.hpp>
#include <gui_forms/controls/check_box.hpp>
#include <gui_forms/controls/list_view.hpp>
#include <gui_forms/controls/numeric_up_down.hpp>
#include <gui_forms/controls/panel.hpp>
#include <gui_forms/controls/radio_button.hpp>
#include <gui_forms/controls/status_strip.hpp>
#include <gui_forms/controls/tool_strip.hpp>
#include <gui_forms/controls/track_bar.hpp>
#include <gui_forms/dirty.hpp>
#include <gui_forms/event/event/event.hpp>
#include <gui_forms/events/mouse_events/mouse_events.hpp>
#include <gui_forms/types/paint_marks/paint_marks.hpp>
#include <gui_forms/types/painter/painter.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace pocket_reference::exhibits {
namespace {

// -- the mimic's design ----------------------------------------------------------
//
// The mimic is drawn in design units on a 1008 x 440 board, scaled to fit
// the control and centred; text scales with it.
constexpr double board_width = 1008.0;
constexpr double board_height = 440.0;
constexpr double maximum_board_scale = 1.3;
// Real time per tick and station seconds per tick: twenty times real time.
constexpr std::chrono::milliseconds tick_interval{500};
constexpr double pump_station_seconds_per_tick = 10.0;

struct MimicFrame final {
    double scale{1.0};
    gf::Point origin{};

    [[nodiscard]] gf::Point at(double x, double y) const noexcept {
        const gf::Point point{origin.x + x * scale, origin.y + y * scale};
        return point;
    }
    [[nodiscard]] gf::Rect box(double x, double y, double width, double height) const noexcept {
        const gf::Rect rect{origin.x + x * scale, origin.y + y * scale, width * scale, height * scale};
        return rect;
    }
    [[nodiscard]] double size(double value) const noexcept { return value * scale; }
};

MimicFrame frame_for(gf::Rect client) noexcept {
    MimicFrame frame{};
    frame.scale = std::min({client.width / board_width, client.height / board_height, maximum_board_scale});
    if (!(frame.scale > 0.0))
        frame.scale = 1.0;
    frame.origin = gf::Point{client.x + (client.width - board_width * frame.scale) / 2.0,
                             client.y + (client.height - board_height * frame.scale) / 2.0};
    return frame;
}

// The equipment the operator can click, and where it is on the board.
struct EquipmentSpot final {
    Equipment equipment{Equipment::none};
    double x{};
    double y{};
    double width{};
    double height{};
};

constexpr std::array<EquipmentSpot, 8> equipment_spots{{
    {Equipment::v101, 42.0, 147.0, 32.0, 28.0},
    {Equipment::p101, 256.0, 331.0, 44.0, 44.0},
    {Equipment::v102, 328.0, 339.0, 32.0, 28.0},
    {Equipment::h101, 480.0, 342.0, 96.0, 30.0},
    {Equipment::m102, 506.0, 104.0, 44.0, 40.0},
    {Equipment::p102, 634.0, 338.0, 44.0, 44.0},
    {Equipment::v103, 702.0, 346.0, 32.0, 28.0},
    {Equipment::v104, 940.0, 346.0, 32.0, 28.0},
}};

gf::FontSpec board_font(const MimicFrame &frame, double size, std::uint16_t weight = 400,
                        gf::FontRole role = gf::FontRole::monospace) {
    gf::FontSpec font = drawn_font(role, std::max(6.0, frame.size(size)), weight);
    return font;
}

void centred_text(gf::Painter &painter, gf::Point centre_baseline, std::string_view text, gf::FontSpec font,
                  gf::Color colour) {
    const gf::Size measured = painter.measure_text_utf8(text, font);
    painter.draw_text_utf8(gf::Point{centre_baseline.x - measured.width / 2.0, centre_baseline.y}, text, font,
                           colour);
}

// A tag plate: two lines, the second in its state's colour.
void paint_tag(gf::Painter &painter, const MimicFrame &frame, gf::Rect design, std::string_view first,
               std::string_view second, gf::Color second_colour) {
    const gf::Rect plate = frame.box(design.x, design.y, design.width, design.height);
    painter.fill_rect(plate, gf::Color::rgba(244, 245, 247));
    painter.stroke_rect(plate, palette::frame, 1.0);
    const double middle = plate.x + plate.width / 2.0;
    centred_text(painter, gf::Point{middle, plate.y + frame.size(12.0)}, first, board_font(frame, 9.0, 700),
                 palette::ink);
    centred_text(painter, gf::Point{middle, plate.y + frame.size(25.0)}, second, board_font(frame, 10.0),
                 second_colour);
}

void paint_pipe(gf::Painter &painter, const MimicFrame &frame, std::span<const gf::Point> design, bool flowing) {
    std::vector<gf::Point> points{};
    points.reserve(design.size());
    for (const gf::Point &point : design)
        points.push_back(frame.at(point.x, point.y));
    gf::StrokeStyle outer{};
    outer.color = palette::steel_dark;
    outer.width = frame.size(10.0);
    outer.join = gf::StrokeJoin::round;
    painter.stroke_polyline(points, outer);
    gf::StrokeStyle inner{};
    inner.color = flowing ? palette::liquid : palette::steel_light;
    inner.width = frame.size(5.0);
    inner.join = gf::StrokeJoin::round;
    painter.stroke_polyline(points, inner);
}

void paint_tank(gf::Painter &painter, const MimicFrame &frame, const Tank &tank, gf::Rect body, gf::Rect gauge) {
    const gf::Rect shell = frame.box(body.x, body.y, body.width, body.height);
    const std::array<gf::GradientStop, 3> steel{{
        {0.0, palette::steel_dark},
        {0.38, palette::steel_light},
        {1.0, palette::steel_dark},
    }};
    painter.save();
    painter.clip_rounded_rect(shell, frame.size(20.0));
    painter.fill_linear_gradient(shell, gf::Point{shell.x, shell.y}, gf::Point{shell.x + shell.width, shell.y}, steel);
    painter.restore();
    painter.stroke_rounded_rect(shell, frame.size(20.0), palette::frame, 1.0);
    const gf::Rect tube = frame.box(gauge.x, gauge.y, gauge.width, gauge.height);
    painter.fill_rect(tube, palette::paper);
    const double filled = tube.height * std::clamp(tank.level, 0.0, 100.0) / 100.0;
    const gf::Rect liquid{tube.x, tube.y + tube.height - filled, tube.width, filled};
    const std::array<gf::GradientStop, 2> water{{{0.0, palette::liquid}, {1.0, palette::liquid_deep}}};
    painter.fill_linear_gradient(liquid, gf::Point{liquid.x, liquid.y}, gf::Point{liquid.x, liquid.y + liquid.height},
                                 water);
    painter.stroke_rect(tube, palette::frame, 1.0);
    // The scale: every 25 %, and the alarm limits in red.
    const gf::FontSpec scale_font = board_font(frame, 7.0);
    for (int step = 0; step <= 4; ++step) {
        const double y = tube.y + tube.height * (1.0 - static_cast<double>(step) / 4.0);
        painter.draw_line(gf::Point{tube.x - frame.size(5.0), y}, gf::Point{tube.x, y}, palette::soft_ink, 1.0);
        const std::string mark = std::to_string(step * 25);
        const gf::Size measured = painter.measure_text_utf8(mark, scale_font);
        painter.draw_text_utf8(gf::Point{tube.x - frame.size(7.0) - measured.width, y + frame.size(3.0)}, mark,
                               scale_font, palette::soft_ink);
    }
    for (const double limit : {tank.low_alarm, tank.high_alarm}) {
        const double y = tube.y + tube.height * (1.0 - limit / 100.0);
        painter.draw_line(gf::Point{tube.x + tube.width, y}, gf::Point{tube.x + tube.width + frame.size(6.0), y},
                          palette::tripped, frame.size(2.0));
    }
    const std::string level = one_decimal(tank.level) + " %";
    const gf::FontSpec level_font = board_font(frame, 13.0, 700);
    const gf::Size measured = painter.measure_text_utf8(level, level_font);
    const gf::Point centre{tube.x + tube.width / 2.0, tube.y + tube.height * 0.45};
    const gf::Rect plate{centre.x - measured.width / 2.0 - frame.size(4.0), centre.y - frame.size(14.0),
                         measured.width + frame.size(8.0), frame.size(20.0)};
    painter.fill_rect(plate, palette::paper);
    centred_text(painter, gf::Point{centre.x, centre.y}, level, level_font, palette::ink);
}

void paint_pump(gf::Painter &painter, const MimicFrame &frame, const Pump &pump, gf::Point design, bool selected) {
    const gf::Point centre = frame.at(design.x, design.y);
    const double radius = frame.size(20.0);
    const gf::Color body = pump.tripped ? palette::tripped : pump.running ? palette::running : palette::stopped;
    const gf::Rect disc{centre.x - radius, centre.y - radius, radius * 2.0, radius * 2.0};
    painter.fill_rect(gf::Rect{disc.x + radius * 0.2, disc.y + radius * 1.7, radius * 1.6, radius * 0.5},
                      palette::steel_dark);
    painter.fill_rounded_rect(disc, radius, body);
    painter.stroke_rounded_rect(disc, radius, palette::paper, frame.size(2.0));
    const std::array<gf::Point, 3> arrow{{
        gf::Point{centre.x - radius * 0.3, centre.y - radius * 0.45},
        gf::Point{centre.x + radius * 0.5, centre.y},
        gf::Point{centre.x - radius * 0.3, centre.y + radius * 0.45},
    }};
    painter.fill_polygon(arrow, palette::paper, gf::PolygonFillRule::nonzero);
    if (selected)
        painter.stroke_rect(gf::Rect{disc.x - frame.size(5.0), disc.y - frame.size(5.0), disc.width + frame.size(10.0),
                                     disc.height + frame.size(14.0)},
                            palette::accent, frame.size(2.0));
}

void paint_valve(gf::Painter &painter, const MimicFrame &frame, bool open, gf::Point design, bool selected) {
    const gf::Point centre = frame.at(design.x, design.y);
    const double half = frame.size(12.0);
    const gf::Color body = open ? palette::running : palette::tripped;
    const std::array<gf::Point, 3> left{{
        gf::Point{centre.x - half, centre.y - half * 0.8},
        gf::Point{centre.x, centre.y},
        gf::Point{centre.x - half, centre.y + half * 0.8},
    }};
    const std::array<gf::Point, 3> right{{
        gf::Point{centre.x + half, centre.y - half * 0.8},
        gf::Point{centre.x, centre.y},
        gf::Point{centre.x + half, centre.y + half * 0.8},
    }};
    painter.fill_polygon(left, body, gf::PolygonFillRule::nonzero);
    painter.fill_polygon(right, body, gf::PolygonFillRule::nonzero);
    painter.draw_line(centre, gf::Point{centre.x, centre.y - half * 1.3}, palette::soft_ink, frame.size(2.0));
    painter.fill_rounded_rect(gf::Rect{centre.x - half * 0.7, centre.y - half * 1.7, half * 1.4, half * 0.5},
                              frame.size(2.0), palette::steel_dark);
    if (selected)
        painter.stroke_rect(gf::Rect{centre.x - half - frame.size(4.0), centre.y - half * 1.9, half * 2.0 + frame.size(8.0),
                                     half * 2.9},
                            palette::accent, frame.size(2.0));
}

void paint_bubble(gf::Painter &painter, const MimicFrame &frame, gf::Point design, std::string_view first,
                  std::string_view second) {
    const gf::Point centre = frame.at(design.x, design.y);
    const double radius = frame.size(18.0);
    const gf::Rect disc{centre.x - radius, centre.y - radius, radius * 2.0, radius * 2.0};
    painter.fill_rounded_rect(disc, radius, palette::paper);
    painter.stroke_rounded_rect(disc, radius, palette::ink, frame.size(1.5));
    painter.draw_line(gf::Point{disc.x, centre.y}, gf::Point{disc.x + disc.width, centre.y}, palette::ink, 1.0);
    centred_text(painter, gf::Point{centre.x, centre.y - frame.size(4.0)}, first, board_font(frame, 8.0, 700),
                 palette::ink);
    centred_text(painter, gf::Point{centre.x, centre.y + frame.size(12.0)}, second, board_font(frame, 7.0),
                 palette::ink);
}

std::string pump_state(const Pump &pump) {
    if (pump.tripped)
        return "TRIP";
    if (!pump.running)
        return "STOP";
    const std::string text = std::to_string(static_cast<int>(std::lround(pump.speed))) + " % RUN";
    return text;
}

gf::Color pump_colour(const Pump &pump) {
    const gf::Color colour = pump.tripped ? palette::tripped : pump.running ? palette::running : palette::soft_ink;
    return colour;
}

// The mimic's listener: the station's root.
class PumpStationViewListener {
  public:
    virtual void pump_station_advanced() = 0;
    virtual void equipment_clicked(Equipment equipment) = 0;

  protected:
    ~PumpStationViewListener() = default;
};

// -- the mimic -------------------------------------------------------------------

class PumpStationMimic final : public gf::Control {
  public:
    PumpStationMimic(gf::StableId stable_id, std::shared_ptr<PumpStationModel> model)
        : gf::Control(std::move(stable_id)), model_(std::move(model)) {}

    void set_listener(PumpStationViewListener *listener) noexcept { listener_ = listener; }

    void set_selected(Equipment equipment) {
        if (selected_ == equipment)
            return;
        selected_ = equipment;
        invalidate(gf::Dirty::paint);
    }

    void on_attached_to_window() override {
        gf::Control::on_attached_to_window();
        const std::shared_ptr<PumpStationMimic> self = std::static_pointer_cast<PumpStationMimic>(shared_from_this());
        timer_.start(*this, tick_interval, Tick{self});
    }

    void on_detached_from_window() noexcept override {
        gf::Control::on_detached_from_window();
        timer_.stop();
    }

    [[nodiscard]] bool paint_depends_on_size() const noexcept override { return true; }

    void on_paint(gf::Painter &painter, gf::Rect local_damage) override {
        static_cast<void>(local_damage);
        timer_.note_painted();
        const gf::Rect client = client_rectangle();
        painter.fill_rect(client, palette::canvas);
        for (double x = client.x; x < client.x + client.width; x += 20.0)
            painter.draw_line(gf::Point{x, client.y}, gf::Point{x, client.y + client.height}, palette::grid, 1.0);
        for (double y = client.y; y < client.y + client.height; y += 20.0)
            painter.draw_line(gf::Point{client.x, y}, gf::Point{client.x + client.width, y}, palette::grid, 1.0);
        const MimicFrame frame = frame_for(client);
        paint_board(painter, frame);
    }

  protected:
    void on_mouse_down(gf::MouseEventArgs &arguments) override {
        gf::Control::on_mouse_down(arguments);
        if (arguments.button != gf::PointerButton::primary)
            return;
        const MimicFrame frame = frame_for(client_rectangle());
        for (const EquipmentSpot &spot : equipment_spots) {
            const gf::Rect hit = frame.box(spot.x, spot.y, spot.width, spot.height);
            if (arguments.location.x >= hit.x && arguments.location.x <= hit.x + hit.width &&
                arguments.location.y >= hit.y && arguments.location.y <= hit.y + hit.height) {
                if (listener_ != nullptr)
                    (*listener_).equipment_clicked(spot.equipment);
                arguments.handled = true;
                return;
            }
        }
    }

  private:
    struct Tick final {
        std::weak_ptr<PumpStationMimic> mimic;
        gf::AnimationTickResult operator()(gf::FrameTime now) const {
            static_cast<void>(now);
            const std::shared_ptr<PumpStationMimic> live = mimic.lock();
            if (!live)
                return gf::AnimationTickResult::unchanged;
            const gf::AnimationTickResult result = (*live).advance();
            return result;
        }
    };

    gf::AnimationTickResult advance() {
        (*model_).step(pump_station_seconds_per_tick);
        invalidate(gf::Dirty::paint);
        if (listener_ != nullptr)
            (*listener_).pump_station_advanced();
        return gf::AnimationTickResult::damaged;
    }

    void paint_board(gf::Painter &painter, const MimicFrame &frame) const {
        const PumpStationModel &model = *model_;
        const std::array<Tank, 3> &tanks = model.tanks();
        const std::array<Pump, 2> &pumps = model.pumps();
        const std::array<Valve, 4> &valves = model.valves();
        const double feed = model.feed_flow();
        const double transfer = model.transfer_flow();
        painter.draw_text_utf8(frame.at(14.0, 70.0), "LINE 2  ·  BATCH BLENDING  ·  OVERVIEW",
                               board_font(frame, 10.0, 700), palette::soft_ink);
        // Pipes first, under the equipment.
        const std::array<gf::Point, 2> supply{{gf::Point{5.0, 161.0}, gf::Point{113.0, 161.0}}};
        paint_pipe(painter, frame, supply, valves[0].open);
        const std::array<gf::Point, 6> feed_line{{gf::Point{219.0, 353.0}, gf::Point{398.0, 353.0},
                                                 gf::Point{398.0, 126.0}, gf::Point{494.0, 126.0},
                                                 gf::Point{494.0, 150.0}, gf::Point{494.0, 151.0}}};
        paint_pipe(painter, frame, feed_line, feed > 0.0);
        const std::array<gf::Point, 5> transfer_line{{gf::Point{600.0, 360.0}, gf::Point{762.0, 360.0},
                                                     gf::Point{762.0, 136.0}, gf::Point{840.0, 136.0},
                                                     gf::Point{840.0, 165.0}}};
        paint_pipe(painter, frame, transfer_line, transfer > 0.0);
        const std::array<gf::Point, 2> dispatch{{gf::Point{914.0, 360.0}, gf::Point{1003.0, 360.0}}};
        paint_pipe(painter, frame, dispatch, valves[3].open && tanks[2].level > suction_level);
        painter.draw_text_utf8(frame.at(8.0, 186.0), "FROM SUPPLY", board_font(frame, 8.0), palette::soft_ink);
        painter.draw_text_utf8(frame.at(918.0, 386.0), "TO DISPATCH", board_font(frame, 8.0), palette::soft_ink);

        // The tanks.
        paint_tank(painter, frame, tanks[0], gf::Rect{113.0, 142.0, 106.0, 238.0}, gf::Rect{145.0, 159.0, 42.0, 203.0});
        paint_tank(painter, frame, tanks[1], gf::Rect{456.0, 150.0, 144.0, 258.0}, gf::Rect{498.0, 168.0, 58.0, 200.0});
        paint_tank(painter, frame, tanks[2], gf::Rect{798.0, 164.0, 116.0, 240.0}, gf::Rect{834.0, 182.0, 44.0, 200.0});
        for (std::size_t index = 0U; index < tanks.size(); ++index) {
            static constexpr std::array<gf::Rect, 3> plates{{gf::Rect{128.0, 104.0, 76.0, 30.0},
                                                             gf::Rect{494.0, 412.0, 68.0, 30.0},
                                                             gf::Rect{812.0, 128.0, 90.0, 30.0}}};
            const std::string title = std::string(tanks[index].tag) + "  " + std::string(tanks[index].role);
            paint_tag(painter, frame, plates[index], title, one_decimal(tanks[index].temperature) + " °C",
                      palette::ink);
        }

        // The mix tank's agitator and heater.
        const bool agitating = model.agitator();
        painter.draw_line(frame.at(528.0, 133.0), frame.at(528.0, 330.0), palette::soft_ink, frame.size(3.0));
        painter.fill_rect(frame.box(512.0, 109.0, 32.0, 24.0), agitating ? palette::running : palette::stopped);
        painter.stroke_rect(frame.box(512.0, 109.0, 32.0, 24.0), palette::frame, 1.0);
        paint_tag(painter, frame, gf::Rect{574.0, 84.0, 44.0, 30.0}, "M-102", agitating ? "RUN" : "STOP",
                  agitating ? palette::running : palette::soft_ink);
        if (selected_ == Equipment::m102)
            painter.stroke_rect(frame.box(506.0, 104.0, 44.0, 34.0), palette::accent, frame.size(2.0));
        std::vector<gf::Point> coil{};
        coil.reserve(10U);
        for (int step = 0; step < 10; ++step)
            coil.push_back(frame.at(484.0 + 9.6 * static_cast<double>(step), step % 2 == 0 ? 364.0 : 348.0));
        gf::StrokeStyle heat{};
        heat.color = model.heater_output() > 0.5 ? palette::tripped : palette::stopped;
        heat.width = frame.size(2.5);
        heat.join = gf::StrokeJoin::round;
        painter.stroke_polyline(coil, heat);
        if (selected_ == Equipment::h101)
            painter.stroke_rect(frame.box(480.0, 342.0, 96.0, 30.0), palette::accent, frame.size(2.0));
        const std::string heater = std::to_string(static_cast<int>(std::lround(model.heater_output()))) + " % " +
                                   (model.automatic() ? "AUTO" : "MAN");
        paint_tag(painter, frame, gf::Rect{384.0, 410.0, 78.0, 30.0}, "H-101", heater, palette::warning);

        // Pumps, valves and instruments.
        paint_pump(painter, frame, pumps[0], gf::Point{278.0, 353.0}, selected_ == Equipment::p101);
        paint_tag(painter, frame, gf::Rect{242.0, 384.0, 72.0, 30.0}, pumps[0].tag, pump_state(pumps[0]),
                  pump_colour(pumps[0]));
        paint_pump(painter, frame, pumps[1], gf::Point{656.0, 360.0}, selected_ == Equipment::p102);
        paint_tag(painter, frame, gf::Rect{620.0, 392.0, 72.0, 30.0}, pumps[1].tag, pump_state(pumps[1]),
                  pump_colour(pumps[1]));
        static constexpr std::array<gf::Point, 4> valve_points{
            {gf::Point{58.0, 161.0}, gf::Point{344.0, 353.0}, gf::Point{718.0, 360.0}, gf::Point{956.0, 360.0}}};
        static constexpr std::array<gf::Rect, 4> valve_plates{{gf::Rect{30.0, 102.0, 56.0, 30.0},
                                                               gf::Rect{318.0, 294.0, 52.0, 30.0},
                                                               gf::Rect{692.0, 306.0, 52.0, 30.0},
                                                               gf::Rect{930.0, 306.0, 52.0, 30.0}}};
        static constexpr std::array<Equipment, 4> valve_equipment{
            {Equipment::v101, Equipment::v102, Equipment::v103, Equipment::v104}};
        for (std::size_t index = 0U; index < valves.size(); ++index) {
            paint_valve(painter, frame, valves[index].open, valve_points[index], selected_ == valve_equipment[index]);
            paint_tag(painter, frame, valve_plates[index], valves[index].tag, valves[index].open ? "OPEN" : "CLOSED",
                      valves[index].open ? palette::running : palette::tripped);
        }
        paint_tag(painter, frame, gf::Rect{310.0, 226.0, 70.0, 30.0}, "FT-101", one_decimal(feed) + " m3/h",
                  palette::ink);
        paint_tag(painter, frame, gf::Rect{676.0, 226.0, 70.0, 30.0}, "FT-102", one_decimal(transfer) + " m3/h",
                  palette::ink);
        painter.draw_line(frame.at(600.0, 274.0), frame.at(625.0, 274.0), palette::ink, 1.0);
        paint_bubble(painter, frame, gf::Point{643.0, 274.0}, "TIC", "102");
        paint_tag(painter, frame, gf::Rect{612.0, 300.0, 64.0, 30.0}, one_decimal(tanks[1].temperature) + " °C",
                  "SP " + one_decimal(model.setpoint()), palette::ink);
        painter.draw_line(frame.at(914.0, 222.0), frame.at(944.0, 222.0), palette::ink, 1.0);
        paint_bubble(painter, frame, gf::Point{962.0, 222.0}, "TI", "103");
        paint_tag(painter, frame, gf::Rect{930.0, 248.0, 64.0, 30.0}, one_decimal(tanks[2].temperature) + " °C",
                  "PRODUCT", palette::ink);
    }

    std::shared_ptr<PumpStationModel> model_;
    PumpStationViewListener *listener_{};
    Equipment selected_{Equipment::p102};
    gf::AnimationTimer timer_{};
};

// -- the trend -------------------------------------------------------------------

constexpr std::array<gf::Color, 4> trend_colours{{
    gf::Color::rgba(204, 153, 0),
    gf::Color::rgba(31, 119, 180),
    gf::Color::rgba(190, 60, 170),
    gf::Color::rgba(44, 160, 44),
}};
constexpr std::array<std::string_view, 4> trend_names{{"T-101 %", "T-102 %", "T-103 %", "T-102 °C"}};

class TrendChart final : public gf::Control {
  public:
    TrendChart(gf::StableId stable_id, std::shared_ptr<PumpStationModel> model)
        : gf::Control(std::move(stable_id)), model_(std::move(model)) {}

    // A sample was added: one repaint.
    void sample_added() { invalidate(gf::Dirty::paint); }

    [[nodiscard]] bool paint_depends_on_size() const noexcept override { return true; }

    void on_paint(gf::Painter &painter, gf::Rect local_damage) override {
        static_cast<void>(local_damage);
        const gf::Rect client = client_rectangle();
        painter.fill_rect(client, palette::paper);
        painter.stroke_rect(client, palette::frame, 1.0);
        const gf::Rect plot{client.x + 46.0, client.y + 30.0, std::max(10.0, client.width - 96.0),
                            std::max(10.0, client.height - 58.0)};
        const gf::FontSpec font = drawn_font(gf::FontRole::control, 10.5);
        // The legend.
        double legend_x = plot.x;
        for (std::size_t series = 0U; series < trend_colours.size(); ++series) {
            painter.fill_rect(gf::Rect{legend_x, client.y + 12.0, 14.0, 3.0}, trend_colours[series]);
            painter.draw_text_utf8(gf::Point{legend_x + 18.0, client.y + 17.0}, trend_names[series], font,
                                   palette::ink);
            legend_x += 26.0 + painter.measure_text_utf8(trend_names[series], font).width;
        }
        painter.draw_text_utf8(gf::Point{legend_x, client.y + 17.0}, "- - SP", font, palette::running);
        // The grid and the axes: 0 to 100 % on the left, 0 to 100 C on the
        // right, the last hour along the bottom.
        for (int step = 0; step <= 5; ++step) {
            const double y = plot.y + plot.height * (1.0 - static_cast<double>(step) / 5.0);
            painter.draw_line(gf::Point{plot.x, y}, gf::Point{plot.x + plot.width, y}, palette::grid, 1.0);
            const std::string left = std::to_string(step * 20) + " %";
            const std::string right = std::to_string(step * 20) + " °C";
            const double left_width = painter.measure_text_utf8(left, font).width;
            painter.draw_text_utf8(gf::Point{plot.x - 6.0 - left_width, y + 4.0}, left, font, palette::soft_ink);
            painter.draw_text_utf8(gf::Point{plot.x + plot.width + 6.0, y + 4.0}, right, font, palette::soft_ink);
        }
        const std::vector<TrendSample> &samples = (*model_).trend();
        const double last = samples.empty() ? opened_at : samples.back().time;
        const double end = std::ceil(last / 600.0) * 600.0;
        const double start = end - 3600.0;
        for (double tick = start; tick <= end + 0.5; tick += 600.0) {
            const double x = plot.x + plot.width * (tick - start) / 3600.0;
            painter.draw_line(gf::Point{x, plot.y}, gf::Point{x, plot.y + plot.height}, palette::grid, 1.0);
            const std::string label = clock_text(tick).substr(0U, 5U);
            const double width = painter.measure_text_utf8(label, font).width;
            painter.draw_text_utf8(gf::Point{x - width / 2.0, plot.y + plot.height + 16.0}, label, font,
                                   palette::soft_ink);
        }
        painter.stroke_rect(plot, palette::grid_strong, 1.0);
        // The setpoint, dashed.
        const double setpoint_y = plot.y + plot.height * (1.0 - (*model_).setpoint() / 100.0);
        gf::StrokeStyle dashed{};
        dashed.color = palette::soft_ink;
        dashed.width = 1.0;
        dashed.dashes[0] = 5.0;
        dashed.dashes[1] = 4.0;
        dashed.dash_count = 2U;
        const std::array<gf::Point, 2> setpoint{{gf::Point{plot.x, setpoint_y}, gf::Point{plot.x + plot.width, setpoint_y}}};
        painter.stroke_polyline(setpoint, dashed);
        if (samples.empty())
            return;
        points_.clear();
        for (std::size_t series = 0U; series < trend_colours.size(); ++series) {
            points_.clear();
            for (const TrendSample &sample : samples) {
                const double value = series < 3U ? sample.levels[series] : sample.mix_temperature;
                const double x = plot.x + plot.width * (sample.time - start) / 3600.0;
                const double y = plot.y + plot.height * (1.0 - std::clamp(value, 0.0, 100.0) / 100.0);
                points_.push_back(gf::Point{x, y});
            }
            gf::StrokeStyle line{};
            line.color = trend_colours[series];
            line.width = 1.75;
            line.join = gf::StrokeJoin::round;
            painter.stroke_polyline(points_, line);
        }
    }

  private:
    std::shared_ptr<PumpStationModel> model_;
    // The paint's points, refilled each paint (their capacity kept).
    std::vector<gf::Point> points_{};
};

// -- the station -----------------------------------------------------------------

// Sets a flag for its own lifetime: the panel's controls are being set by
// the program, so their change events are not the operator's.
class SyncScope final {
  public:
    explicit SyncScope(bool &flag) noexcept : flag_(flag) { flag_ = true; }
    ~SyncScope() { flag_ = false; }
    SyncScope(const SyncScope &) = delete;
    SyncScope &operator=(const SyncScope &) = delete;

  private:
    bool &flag_;
};

constexpr double side_width = 250.0;
constexpr double bar_height = 28.0;
constexpr double status_height = 24.0;
constexpr double bottom_height = 220.0;

std::string_view priority_name(AlarmPriority priority) {
    switch (priority) {
    case AlarmPriority::low:
        return "Low";
    case AlarmPriority::medium:
        return "Medium";
    case AlarmPriority::high:
        return "High";
    }
    return "Medium";
}

class PumpStationDesk final : public gf::Panel, public PumpStationViewListener {
  public:
    explicit PumpStationDesk(gf::StableId stable_id) : gf::Panel(std::move(stable_id)) {}

    void build() {
        const double width = pump_station_desk_size.width;
        const double height = pump_station_desk_size.height;
        model_ = std::make_shared<PumpStationModel>();

        toolbar_ = gf::make_control<gf::ToolStrip>(gf::StableId("operator.commands"));
        std::vector<gf::ToolStripItemSpec> commands;
        commands.push_back(tool_item("operator.start", gf::ToolStripItemKind::button, "Start line"));
        commands.push_back(tool_item("operator.stop", gf::ToolStripItemKind::button, "Stop all"));
        commands.push_back(tool_item("operator.acknowledge", gf::ToolStripItemKind::button, "Acknowledge alarms"));
        commands.push_back(tool_item("operator.separator", gf::ToolStripItemKind::separator, ""));
        commands.push_back(
            tool_item("operator.shift", gf::ToolStripItemKind::label, "Line 2 · operator: shift B (simulation)"));
        (*toolbar_).set_items(std::move(commands));
        (*toolbar_).anchor = anchor_top_wide;
        add_at(*this, toolbar_, gf::Rect{0.0, 0.0, width, bar_height});

        mimic_ = gf::make_control<PumpStationMimic>(gf::StableId("operator.mimic"), model_);
        (*mimic_).accessible_name = "Line 2 pump station mimic";
        (*mimic_).anchor = anchor_all;
        add_at(*this, mimic_, gf::Rect{0.0, bar_height, width - side_width, height - bar_height - status_height - bottom_height});

        const double bottom_y = height - status_height - bottom_height;
        const double half = (width - side_width) / 2.0;
        trend_ = gf::make_control<TrendChart>(gf::StableId("operator.trend"), model_);
        (*trend_).accessible_name = "Level and temperature trend";
        (*trend_).anchor = anchor_bottom_left;
        add_at(*this, trend_, gf::Rect{0.0, bottom_y, half, bottom_height});
        alarms_ = gf::make_control<gf::ListView>(gf::StableId("operator.alarms"));
        (*alarms_).accessible_name = "Alarms";
        (*alarms_).view = gf::ListViewView::details;
        (*alarms_).full_row_select = true;
        (*alarms_).set_columns({gf::ListViewColumn{"time", "Time", 70.0}, gf::ListViewColumn{"tag", "Tag", 64.0},
                                gf::ListViewColumn{"description", "Description", 200.0},
                                gf::ListViewColumn{"priority", "Priority", 64.0},
                                gf::ListViewColumn{"state", "State", 96.0}});
        (*alarms_).anchor = anchor_bottom_wide;
        add_at(*this, alarms_, gf::Rect{half, bottom_y, half, bottom_height});

        build_side(width, height);

        status_ = gf::make_control<gf::StatusStrip>(gf::StableId("operator.status"));
        std::vector<gf::ToolStripItemSpec> status;
        gf::ToolStripItemSpec station = tool_item("status.station", gf::ToolStripItemKind::label, "");
        station.spring = true;
        status.push_back(std::move(station));
        status.push_back(tool_item("status.batch", gf::ToolStripItemKind::label, ""));
        (*status_).set_items(std::move(status));
        (*status_).anchor = anchor_bottom_wide;
        add_at(*this, status_, gf::Rect{0.0, height - status_height, width, status_height});

        (*mimic_).set_listener(this);
        gf::on((*toolbar_).item_clicked(), *this, &PumpStationDesk::on_command);
        gf::on((*setpoint_).value_changed(), *this, &PumpStationDesk::on_setpoint);
        gf::on((*automatic_).checked_changed(), *this, &PumpStationDesk::on_automatic);
        gf::on((*feed_speed_).value_changed(), *this, &PumpStationDesk::on_feed_speed);
        gf::on((*transfer_speed_).value_changed(), *this, &PumpStationDesk::on_transfer_speed);
        gf::on((*agitator_).checked_changed(), *this, &PumpStationDesk::on_agitator);
        gf::on((*action_).clicked(), *this, &PumpStationDesk::on_action);
        refresh();
    }

    void pump_station_advanced() override { refresh(); }

    void equipment_clicked(Equipment equipment) override {
        if (equipment == selected_) {
            static_cast<void>((*model_).toggle(equipment));
            (*mimic_).invalidate(gf::Dirty::paint);
        } else {
            selected_ = equipment;
            (*mimic_).set_selected(equipment);
        }
        refresh();
    }

  protected:
    void on_dispose() noexcept override {
        if (mimic_)
            (*mimic_).set_listener(nullptr);
        gf::Panel::on_dispose();
    }

  private:
    static gf::ToolStripItemSpec tool_item(std::string id, gf::ToolStripItemKind kind, std::string text) {
        gf::ToolStripItemSpec item{};
        item.stable_id = std::move(id);
        item.kind = kind;
        item.text = std::move(text);
        return item;
    }

    void build_side(double width, double height) {
        side_ = gf::make_control<gf::Panel>(gf::StableId("operator.panel"));
        (*side_).anchor = anchor_right_tall;
        add_at(*this, side_, gf::Rect{width - side_width, bar_height, side_width, height - bar_height - status_height});
        gf::Panel &side = *side_;
        const double inner = side_width - 28.0;
        add_at(side, make_label("operator.panel.mix", "Mix temperature", 12.0, 700), gf::Rect{14.0, 12.0, inner, 20.0});
        setpoint_label_ = make_label("operator.setpoint.caption", "", 12.0);
        add_at(side, setpoint_label_, gf::Rect{14.0, 38.0, inner, 20.0});
        setpoint_ = gf::make_control<gf::TrackBar>(gf::StableId("operator.setpoint"));
        (*setpoint_).accessible_name = "Mix temperature setpoint";
        (*setpoint_).minimum = 40.0;
        (*setpoint_).maximum = 90.0;
        (*setpoint_).value = (*model_).setpoint();
        (*setpoint_).tick_frequency = 5.0;
        add_at(side, setpoint_, gf::Rect{10.0, 60.0, inner + 8.0, 32.0});
        automatic_ = gf::make_control<gf::RadioButton>(gf::StableId("operator.automatic"), "Automatic");
        (*automatic_).checked = true;
        add_at(side, automatic_, gf::Rect{14.0, 98.0, 110.0, 24.0});
        manual_ = gf::make_control<gf::RadioButton>(gf::StableId("operator.manual"), "Manual");
        add_at(side, manual_, gf::Rect{128.0, 98.0, 100.0, 24.0});
        heater_label_ = make_label("operator.heater", "", 11.0);
        add_at(side, heater_label_, gf::Rect{14.0, 126.0, inner, 20.0});

        add_at(side, make_label("operator.panel.pumps", "Pump speeds", 12.0, 700), gf::Rect{14.0, 160.0, inner, 20.0});
        add_at(side, make_label("operator.feed.caption", "P-101 feed (%)", 12.0), gf::Rect{14.0, 192.0, 116.0, 20.0});
        feed_speed_ = speed_box("operator.feed", "P-101 feed speed", (*model_).pumps()[0].speed);
        add_at(side, feed_speed_, gf::Rect{134.0, 188.0, inner - 120.0, 26.0});
        add_at(side, make_label("operator.transfer.caption", "P-102 transfer (%)", 12.0),
               gf::Rect{14.0, 226.0, 116.0, 20.0});
        transfer_speed_ = speed_box("operator.transfer", "P-102 transfer speed", (*model_).pumps()[1].speed);
        add_at(side, transfer_speed_, gf::Rect{134.0, 222.0, inner - 120.0, 26.0});
        agitator_ = gf::make_control<gf::CheckBox>(gf::StableId("operator.agitator"), "Agitator M-102 running");
        (*agitator_).checked = (*model_).agitator();
        add_at(side, agitator_, gf::Rect{14.0, 258.0, inner, 24.0});

        add_at(side, make_label("operator.panel.selected", "Selected equipment", 12.0, 700),
               gf::Rect{14.0, 300.0, inner, 20.0});
        selected_name_ = make_label("operator.selected.name", "", 12.0);
        add_at(side, selected_name_, gf::Rect{14.0, 328.0, inner, 20.0});
        selected_state_ = make_label("operator.selected.state", "", 12.0);
        add_at(side, selected_state_, gf::Rect{14.0, 352.0, inner, 20.0});
        action_ = gf::make_control<gf::Button>(gf::StableId("operator.selected.action"), "Stop");
        add_at(side, action_, gf::Rect{14.0, 380.0, 120.0, 30.0});
        add_at(side, make_label("operator.help.1", "Click a pump, valve, the heater or the", 11.0),
               gf::Rect{14.0, 424.0, inner, 18.0});
        add_at(side, make_label("operator.help.2", "agitator to select it; click again to toggle.", 11.0),
               gf::Rect{14.0, 442.0, inner, 18.0});
    }

    std::shared_ptr<gf::NumericUpDown> speed_box(std::string id, std::string name, double value) {
        std::shared_ptr<gf::NumericUpDown> box = gf::make_control<gf::NumericUpDown>(gf::StableId(std::move(id)));
        (*box).accessible_name = std::move(name);
        (*box).minimum = 0.0;
        (*box).maximum = 100.0;
        (*box).increment = 5.0;
        (*box).value = value;
        return box;
    }

    void on_command(const gf::ToolStripItemClick &click) {
        if (click.item_id == "operator.start")
            static_cast<void>((*model_).start_line());
        else if (click.item_id == "operator.stop")
            static_cast<void>((*model_).stop_all());
        else if (click.item_id == "operator.acknowledge")
            static_cast<void>((*model_).acknowledge_all());
        else
            return;
        (*mimic_).invalidate(gf::Dirty::paint);
        refresh();
    }

    void on_setpoint(double value) {
        if (syncing_)
            return;
        (*model_).set_setpoint(std::round(value));
        (*trend_).invalidate(gf::Dirty::paint);
        (*mimic_).invalidate(gf::Dirty::paint);
        refresh();
    }

    void on_automatic(bool checked) {
        if (syncing_)
            return;
        (*model_).set_automatic(checked);
        (*mimic_).invalidate(gf::Dirty::paint);
        refresh();
    }

    void on_feed_speed(double value) {
        if (syncing_)
            return;
        (*model_).set_pump_speed(0U, value);
        (*mimic_).invalidate(gf::Dirty::paint);
        refresh();
    }

    void on_transfer_speed(double value) {
        if (syncing_)
            return;
        (*model_).set_pump_speed(1U, value);
        (*mimic_).invalidate(gf::Dirty::paint);
        refresh();
    }

    void on_agitator(bool checked) {
        if (syncing_)
            return;
        (*model_).set_agitator(checked);
        (*mimic_).invalidate(gf::Dirty::paint);
        refresh();
    }

    void on_action(gf::ButtonBase &button) {
        static_cast<void>(button);
        if (selected_ == Equipment::none)
            return;
        static_cast<void>((*model_).toggle(selected_));
        (*mimic_).invalidate(gf::Dirty::paint);
        refresh();
    }

    // What the panel, the alarms, the trend and the status bar show, from
    // the pump station: each control is written only when its text changes, the
    // alarm rows when the list changed, the trend when a sample was added.
    void refresh() {
        const SyncScope syncing(syncing_);
        const PumpStationModel &model = *model_;
        set_text(*setpoint_label_, "Setpoint " + std::to_string(static_cast<int>(std::lround(model.setpoint()))) +
                                       " °C");
        set_text(*heater_label_, "Heater output " + one_decimal(model.heater_output()) + " %");
        if ((*agitator_).checked.read() != model.agitator())
            (*agitator_).checked = model.agitator();
        set_text(*selected_name_, model.equipment_name(selected_));
        set_text(*selected_state_, model.equipment_state(selected_));
        const std::string action = model.equipment_action(selected_);
        if ((*action_).text.read() != action)
            (*action_).text = action;
        if (model.alarm_revision() != alarm_revision_) {
            alarm_revision_ = model.alarm_revision();
            std::vector<gf::ListViewItem> rows;
            for (std::size_t index = 0U; index < model.alarms().size(); ++index) {
                const Alarm &alarm = model.alarms()[index];
                gf::ListViewItem row{};
                // A StableId segment is lowercase (tags read "TT-102"), and a tag can
                // be raised again while its earlier alarm is still listed.
                std::string tag_id = alarm.tag;
                for (char &character : tag_id)
                    if (character >= 'A' && character <= 'Z') character = static_cast<char>(character - 'A' + 'a');
                row.stable_id = "alarm." + std::to_string(index) + "." + tag_id;
                row.text = clock_text(alarm.raised);
                const std::string state = std::string(alarm.active ? "Active" : "Cleared") +
                                          (alarm.acknowledged ? ", acknowledged" : "");
                row.sub_items = {alarm.tag, alarm.description, std::string(priority_name(alarm.priority)), state};
                rows.push_back(std::move(row));
            }
            (*alarms_).set_items(std::move(rows));
        }
        if (model.trend_revision() != trend_revision_) {
            trend_revision_ = model.trend_revision();
            (*trend_).sample_added();
        }
        const std::size_t active = model.active_alarms();
        const std::size_t unacknowledged = model.unacknowledged_alarms();
        const std::string station = "Station time " + clock_text(model.time()) + "    " + std::to_string(active) +
                                  (active == 1U ? " active alarm, " : " active alarms, ") +
                                  std::to_string(unacknowledged) + " unacknowledged";
        if (station != pump_station_status_) {
            pump_station_status_ = station;
            (*status_).set_item_text("status.station", station);
        }
        const std::string batch = "Batch B-2611-07 · T-102 " + one_decimal(model.tanks()[1].temperature) + " °C";
        if (batch != batch_status_) {
            batch_status_ = batch;
            (*status_).set_item_text("status.batch", batch);
        }
    }

    static void set_text(gf::Label &label, const std::string &text) {
        if (label.text.read() != text)
            label.text = text;
    }

    std::shared_ptr<PumpStationModel> model_{};
    std::shared_ptr<gf::ToolStrip> toolbar_{};
    std::shared_ptr<PumpStationMimic> mimic_{};
    std::shared_ptr<TrendChart> trend_{};
    std::shared_ptr<gf::ListView> alarms_{};
    std::shared_ptr<gf::StatusStrip> status_{};
    std::shared_ptr<gf::Panel> side_{};
    std::shared_ptr<gf::Label> setpoint_label_{};
    std::shared_ptr<gf::TrackBar> setpoint_{};
    std::shared_ptr<gf::RadioButton> automatic_{};
    std::shared_ptr<gf::RadioButton> manual_{};
    std::shared_ptr<gf::Label> heater_label_{};
    std::shared_ptr<gf::NumericUpDown> feed_speed_{};
    std::shared_ptr<gf::NumericUpDown> transfer_speed_{};
    std::shared_ptr<gf::CheckBox> agitator_{};
    std::shared_ptr<gf::Label> selected_name_{};
    std::shared_ptr<gf::Label> selected_state_{};
    std::shared_ptr<gf::Button> action_{};
    Equipment selected_{Equipment::p102};
    std::uint64_t alarm_revision_{~std::uint64_t{0}};
    std::uint64_t trend_revision_{~std::uint64_t{0}};
    std::string pump_station_status_{};
    std::string batch_status_{};
    bool syncing_{};
};

} // namespace

std::unique_ptr<gf::Window> make_pump_station_desk() {
    std::shared_ptr<PumpStationDesk> root = gf::make_control<PumpStationDesk>(gf::StableId("operator.root"));
    (*root).build();
    std::unique_ptr<gf::Window> window = std::make_unique<gf::Window>(root, pump_station_desk_size);
    (*window).perform_layout();
    return window;
}

} // namespace pocket_reference::exhibits
