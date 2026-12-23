// SPDX-License-Identifier: MIT
#include "signal_analyser.hpp"

#include "exhibit_parts.hpp"
#include "signal_model.hpp"

#include <gui_forms/animation/animation_timer/animation_timer.hpp>
#include <gui_forms/controls/button.hpp>
#include <gui_forms/controls/check_box.hpp>
#include <gui_forms/controls/combo_box.hpp>
#include <gui_forms/controls/list_view.hpp>
#include <gui_forms/controls/numeric_up_down.hpp>
#include <gui_forms/controls/panel.hpp>
#include <gui_forms/controls/radio_button.hpp>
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
#include <stxlib/optional.hpp>
#include <utility>
#include <vector>

namespace pocket_reference::exhibits {
namespace {

constexpr std::chrono::milliseconds acquisition_interval{100};
// The measurement rows follow every fifth acquisition (twice a second).
constexpr std::uint64_t measurement_period = 5U;

constexpr std::array<gf::Color, channel_count> channel_colours{{
    gf::Color::rgba(196, 146, 0),
    gf::Color::rgba(0, 128, 168),
    gf::Color::rgba(176, 48, 158),
    gf::Color::rgba(46, 146, 46),
}};
constexpr std::array<std::string_view, channel_count> channel_names{{"CH1", "CH2", "CH3", "CH4"}};
constexpr std::array<std::string_view, time_bases.size()> time_base_names{{"50 µs", "100 µs", "200 µs",
                                                                           "500 µs", "1 ms"}};
constexpr std::array<std::string_view, volt_scales.size()> scale_names{
    {"50 mV", "100 mV", "200 mV", "500 mV", "1 V", "2 V", "5 V", "10 V"}};
constexpr gf::Color scope_ink = gf::Color::rgba(60, 66, 74);

gf::FontSpec mono(double size, std::uint16_t weight = 400) { return drawn_font(gf::FontRole::monospace, size, weight); }

// A small badge: `text` in white on `colour`, its left edge at `x`, its
// baseline at `baseline`. Returns its right edge.
double badge(gf::Painter &painter, double x, double baseline, std::string_view text, gf::Color colour) {
    const gf::FontSpec font = mono(10.0, 700);
    const gf::Size measured = painter.measure_text_utf8(text, font);
    const gf::Rect plate{x, baseline - 11.0, measured.width + 10.0, 15.0};
    painter.fill_rounded_rect(plate, 2.0, colour);
    painter.draw_text_utf8(gf::Point{x + 5.0, baseline}, text, font, palette::paper);
    return plate.x + plate.width;
}

double text_at(gf::Painter &painter, double x, double baseline, std::string_view text, gf::FontSpec font,
               gf::Color colour) {
    painter.draw_text_utf8(gf::Point{x, baseline}, text, font, colour);
    return x + painter.measure_text_utf8(text, font).width;
}

std::vector<std::string> names_of(std::span<const std::string_view> names) {
    std::vector<std::string> made;
    made.reserve(names.size());
    for (const std::string_view name : names)
        made.emplace_back(name);
    return made;
}

class AcquisitionListener {
  public:
    virtual void acquired() = 0;

  protected:
    ~AcquisitionListener() = default;
};

// -- the scope -------------------------------------------------------------------

class Scope final : public gf::Control {
  public:
    Scope(gf::StableId stable_id, std::shared_ptr<SignalModel> model)
        : gf::Control(std::move(stable_id)), model_(std::move(model)) {}

    void set_listener(AcquisitionListener *listener) noexcept { listener_ = listener; }
    [[nodiscard]] bool running() const noexcept { return running_; }

    // Starts or stops acquiring.
    void set_running(bool running) {
        if (running_ == running)
            return;
        running_ = running;
        if (running_)
            start_timer();
        else
            timer_.stop();
        invalidate(gf::Dirty::paint);
    }

    void set_cursors_shown(bool shown) {
        if (cursors_shown_ == shown)
            return;
        cursors_shown_ = shown;
        invalidate(gf::Dirty::paint);
    }
    [[nodiscard]] double cursor(std::size_t which) const noexcept { return which == 0U ? cursor_a_ : cursor_b_; }

    void on_attached_to_window() override {
        gf::Control::on_attached_to_window();
        if (running_)
            start_timer();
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
        painter.fill_rect(client, palette::paper);
        const SignalModel &model = *model_;
        paint_header(painter, client, model);
        const gf::Rect grid = graticule();
        paint_graticule(painter, grid);
        painter.save();
        painter.clip_rect(grid);
        for (std::size_t channel = channel_count; channel-- > 0U;) {
            if (model.channel(channel).shown)
                paint_trace(painter, grid, model, channel);
        }
        painter.restore();
        paint_markers(painter, grid, model);
        if (cursors_shown_)
            paint_cursors(painter, grid, model);
        paint_legend(painter, client, grid, model);
    }

  protected:
    void on_mouse_down(gf::MouseEventArgs &arguments) override {
        gf::Control::on_mouse_down(arguments);
        if (arguments.button != gf::PointerButton::primary || !cursors_shown_)
            return;
        const gf::Rect grid = graticule();
        if (arguments.location.y < grid.y || arguments.location.y > grid.y + grid.height)
            return;
        const double division = grid.width / divisions_across;
        const double a = grid.x + cursor_a_ * division;
        const double b = grid.x + cursor_b_ * division;
        const double to_a = std::fabs(arguments.location.x - a);
        const double to_b = std::fabs(arguments.location.x - b);
        if (std::min(to_a, to_b) > 6.0)
            return;
        dragging_ = to_a <= to_b ? 1 : 2;
        arguments.handled = true;
    }

    void on_mouse_move(gf::MouseEventArgs &arguments) override {
        gf::Control::on_mouse_move(arguments);
        if (dragging_ == 0)
            return;
        const gf::Rect grid = graticule();
        const double at =
            std::clamp((arguments.location.x - grid.x) / (grid.width / divisions_across), 0.0, divisions_across);
        double &moved = dragging_ == 1 ? cursor_a_ : cursor_b_;
        if (moved == at)
            return;
        moved = at;
        invalidate(gf::Dirty::paint);
    }

    void on_mouse_up(gf::MouseEventArgs &arguments) override {
        gf::Control::on_mouse_up(arguments);
        dragging_ = 0;
    }

  private:
    struct Tick final {
        std::weak_ptr<Scope> scope;
        gf::AnimationTickResult operator()(gf::FrameTime now) const {
            static_cast<void>(now);
            const std::shared_ptr<Scope> live = scope.lock();
            if (!live)
                return gf::AnimationTickResult::unchanged;
            const gf::AnimationTickResult result = (*live).acquire();
            return result;
        }
    };

    void start_timer() {
        if (attached_window() == nullptr)
            return;
        const std::shared_ptr<Scope> self = std::static_pointer_cast<Scope>(shared_from_this());
        timer_.start(*this, acquisition_interval, Tick{self});
    }

    gf::AnimationTickResult acquire() {
        SignalModel &model = *model_;
        if (!model.acquire())
            return gf::AnimationTickResult::unchanged;
        if (model.mode() == TriggerMode::single) {
            running_ = false;
            timer_.stop();
        }
        invalidate(gf::Dirty::paint);
        if (listener_ != nullptr)
            (*listener_).acquired();
        return gf::AnimationTickResult::damaged;
    }

    [[nodiscard]] gf::Rect graticule() const noexcept {
        const gf::Rect client = client_rectangle();
        const gf::Rect grid{client.x + 46.0, client.y + 28.0, std::max(20.0, client.width - 92.0),
                            std::max(20.0, client.height - 28.0 - 34.0)};
        return grid;
    }

    void paint_header(gf::Painter &painter, gf::Rect client, const SignalModel &model) const {
        const double baseline = client.y + 18.0;
        std::string_view state = "STOP";
        gf::Color state_colour = palette::tripped;
        if (running_) {
            state = model.mode() == TriggerMode::single ? "SINGLE" : "RUN";
            state_colour = palette::running;
        }
        double x = badge(painter, client.x + 46.0, baseline, state, state_colour) + 12.0;
        const gf::FontSpec font = mono(11.0);
        x = text_at(painter, x, baseline,
                    std::string(time_base_names[model.time_base()]) + "/div", font, palette::ink) +
            18.0;
        x = text_at(painter, x, baseline, engineering(1.0 / model.sample_interval(), "Sa/s"), font, palette::soft_ink) +
            14.0;
        static_cast<void>(text_at(painter, x, baseline, "1.00 kpts", font, palette::soft_ink));
        std::string trigger = "Trig " + std::string(channel_names[model.trigger_source()]) +
                              (model.slope() == TriggerSlope::rising ? " ↑ " : " ↓ ") +
                              engineering(model.trigger_level(), "V");
        if (!model.triggered())
            trigger += "  (auto)";
        const double width = painter.measure_text_utf8(trigger, font).width;
        painter.draw_text_utf8(gf::Point{client.x + client.width - 46.0 - width, baseline}, trigger, font,
                               channel_colours[model.trigger_source()]);
    }

    void paint_graticule(gf::Painter &painter, gf::Rect grid) const {
        const double across = grid.width / divisions_across;
        const double down = grid.height / divisions_down;
        for (int column = 1; column < static_cast<int>(divisions_across); ++column) {
            const double x = grid.x + across * column;
            painter.draw_line(gf::Point{x, grid.y}, gf::Point{x, grid.y + grid.height}, palette::grid, 1.0);
        }
        for (int row = 1; row < static_cast<int>(divisions_down); ++row) {
            const double y = grid.y + down * row;
            painter.draw_line(gf::Point{grid.x, y}, gf::Point{grid.x + grid.width, y}, palette::grid, 1.0);
        }
        // The centre lines carry the fifth-division ticks.
        const double centre_x = grid.x + grid.width / 2.0;
        const double centre_y = grid.y + grid.height / 2.0;
        painter.draw_line(gf::Point{centre_x, grid.y}, gf::Point{centre_x, grid.y + grid.height}, palette::grid_strong,
                          1.0);
        painter.draw_line(gf::Point{grid.x, centre_y}, gf::Point{grid.x + grid.width, centre_y}, palette::grid_strong,
                          1.0);
        for (int tick = 1; tick < static_cast<int>(divisions_across) * 5; ++tick) {
            const double x = grid.x + across * tick / 5.0;
            painter.draw_line(gf::Point{x, centre_y - 3.0}, gf::Point{x, centre_y + 3.0}, palette::grid_strong, 1.0);
        }
        for (int tick = 1; tick < static_cast<int>(divisions_down) * 5; ++tick) {
            const double y = grid.y + down * tick / 5.0;
            painter.draw_line(gf::Point{centre_x - 3.0, y}, gf::Point{centre_x + 3.0, y}, palette::grid_strong, 1.0);
        }
        painter.stroke_rect(grid, palette::frame, 1.0);
    }

    [[nodiscard]] static double level_y(gf::Rect grid, const ChannelSettings &settings, double volts) noexcept {
        const double down = grid.height / divisions_down;
        return grid.y + grid.height / 2.0 - (volts / volt_scales[settings.scale] + settings.offset) * down;
    }

    void paint_trace(gf::Painter &painter, gf::Rect grid, const SignalModel &model, std::size_t channel) {
        const std::vector<double> &samples = model.samples(channel);
        if (samples.size() < 2U)
            return;
        const ChannelSettings &settings = model.channel(channel);
        points_.clear();
        const double step = grid.width / static_cast<double>(samples.size() - 1U);
        for (std::size_t index = 0U; index < samples.size(); ++index)
            points_.push_back(gf::Point{grid.x + step * static_cast<double>(index), level_y(grid, settings, samples[index])});
        gf::StrokeStyle line{};
        line.color = channel_colours[channel];
        line.width = 1.4;
        line.join = gf::StrokeJoin::round;
        painter.stroke_polyline(points_, line);
    }

    void paint_markers(gf::Painter &painter, gf::Rect grid, const SignalModel &model) const {
        for (std::size_t channel = 0U; channel < channel_count; ++channel) {
            const ChannelSettings &settings = model.channel(channel);
            if (!settings.shown)
                continue;
            const double y = std::clamp(level_y(grid, settings, 0.0), grid.y + 8.0, grid.y + grid.height - 8.0);
            const std::string number = std::to_string(channel + 1U);
            static_cast<void>(badge(painter, grid.x - 24.0, y + 4.0, number, channel_colours[channel]));
        }
        // The trigger: its time above the graticule, its level at the right.
        const double across = grid.width / divisions_across;
        const double x = grid.x + (divisions_across / 2.0 + model.position()) * across;
        static_cast<void>(badge(painter, x - 8.0, grid.y - 4.0, "T", palette::accent));
        const ChannelSettings &source = model.channel(model.trigger_source());
        const double y =
            std::clamp(level_y(grid, source, model.trigger_level()), grid.y + 8.0, grid.y + grid.height - 8.0);
        static_cast<void>(badge(painter, grid.x + grid.width + 4.0, y + 4.0, "T", channel_colours[model.trigger_source()]));
    }

    void paint_cursors(gf::Painter &painter, gf::Rect grid, const SignalModel &model) const {
        const double across = grid.width / divisions_across;
        gf::StrokeStyle dashed{};
        dashed.color = scope_ink;
        dashed.width = 1.0;
        dashed.dashes[0] = 4.0;
        dashed.dashes[1] = 3.0;
        dashed.dash_count = 2U;
        const gf::FontSpec font = mono(10.5, 700);
        const std::array<double, 2> cursors{{cursor_a_, cursor_b_}};
        const std::array<std::string_view, 2> names{{"A", "B"}};
        for (std::size_t which = 0U; which < cursors.size(); ++which) {
            const double x = grid.x + cursors[which] * across;
            const std::array<gf::Point, 2> line{{gf::Point{x, grid.y}, gf::Point{x, grid.y + grid.height}}};
            painter.stroke_polyline(line, dashed);
            painter.draw_text_utf8(gf::Point{x + 4.0, grid.y + 14.0}, names[which], font, scope_ink);
        }
        // The readout: each cursor's time from the trigger, their
        // difference and its reciprocal.
        const double trigger = divisions_across / 2.0 + model.position();
        const double a = (cursor_a_ - trigger) * model.seconds_per_division();
        const double b = (cursor_b_ - trigger) * model.seconds_per_division();
        const double delta = std::fabs(b - a);
        const std::string first = "A " + engineering(a, "s") + "   B " + engineering(b, "s");
        const std::string second =
            "ΔT " + engineering(delta, "s") + "   1/ΔT " + (delta > 0.0 ? engineering(1.0 / delta, "Hz") : "-");
        const gf::FontSpec readout = mono(10.5);
        const double width = std::max(painter.measure_text_utf8(first, readout).width,
                                      painter.measure_text_utf8(second, readout).width) +
                             16.0;
        const gf::Rect box{grid.x + grid.width - width - 8.0, grid.y + 8.0, width, 38.0};
        painter.fill_rounded_rect(box, 3.0, palette::paper);
        painter.stroke_rounded_rect(box, 3.0, palette::frame, 1.0);
        painter.draw_text_utf8(gf::Point{box.x + 8.0, box.y + 15.0}, first, readout, palette::ink);
        painter.draw_text_utf8(gf::Point{box.x + 8.0, box.y + 31.0}, second, readout, palette::ink);
    }

    void paint_legend(gf::Painter &painter, gf::Rect client, gf::Rect grid, const SignalModel &model) const {
        const double baseline = grid.y + grid.height + 22.0;
        const double slot = grid.width / static_cast<double>(channel_count);
        const gf::FontSpec font = mono(10.5);
        for (std::size_t channel = 0U; channel < channel_count; ++channel) {
            const ChannelSettings &settings = model.channel(channel);
            const gf::Color colour = settings.shown ? channel_colours[channel] : palette::stopped;
            const double x = grid.x + slot * static_cast<double>(channel);
            const double after = badge(painter, x, baseline, std::to_string(channel + 1U), colour);
            const std::string scale = engineering(volt_scales[settings.scale], "V") + "/div   DC";
            painter.draw_text_utf8(gf::Point{after + 8.0, baseline}, scale, font,
                                   settings.shown ? palette::ink : palette::stopped);
        }
        static_cast<void>(client);
    }

    std::shared_ptr<SignalModel> model_;
    AcquisitionListener *listener_{};
    gf::AnimationTimer timer_{};
    std::vector<gf::Point> points_{};
    double cursor_a_{3.0};
    double cursor_b_{5.5};
    int dragging_{};
    bool running_{true};
    bool cursors_shown_{true};
};

// -- the spectrum ----------------------------------------------------------------

constexpr double spectrum_top = 20.0;
constexpr double spectrum_bottom = -100.0;

class Spectrum final : public gf::Control {
  public:
    Spectrum(gf::StableId stable_id, std::shared_ptr<SignalModel> model)
        : gf::Control(std::move(stable_id)), model_(std::move(model)) {}

    [[nodiscard]] bool paint_depends_on_size() const noexcept override { return true; }

    void on_paint(gf::Painter &painter, gf::Rect local_damage) override {
        static_cast<void>(local_damage);
        const gf::Rect client = client_rectangle();
        painter.fill_rect(client, palette::paper);
        const SignalModel &model = *model_;
        const std::size_t source = model.spectrum_source();
        const gf::FontSpec font = mono(10.5);
        const std::string title = "FFT   " + std::string(channel_names[source]) + "   Hann   " +
                                  engineering(SignalModel::bin_width(), "Hz") + "/bin   0 - " +
                                  engineering(spectrum_rate / 2.0, "Hz");
        painter.draw_text_utf8(gf::Point{client.x + 56.0, client.y + 15.0}, title, font, channel_colours[source]);
        const gf::Rect plot{client.x + 56.0, client.y + 24.0, std::max(20.0, client.width - 102.0),
                            std::max(20.0, client.height - 24.0 - 26.0)};
        painter.fill_rect(plot, palette::canvas);
        for (int step = 0; step <= 6; ++step) {
            const double y = plot.y + plot.height * static_cast<double>(step) / 6.0;
            painter.draw_line(gf::Point{plot.x, y}, gf::Point{plot.x + plot.width, y}, palette::grid, 1.0);
            const int decibels = static_cast<int>(spectrum_top) - step * 20;
            const std::string label = (decibels > 0 ? "+" : "") + std::to_string(decibels) + " dB";
            const double width = painter.measure_text_utf8(label, font).width;
            painter.draw_text_utf8(gf::Point{plot.x - 6.0 - width, y + 4.0}, label, font, palette::soft_ink);
        }
        const double top_frequency = spectrum_rate / 2.0;
        for (int step = 0; step <= 5; ++step) {
            const double x = plot.x + plot.width * static_cast<double>(step) / 5.0;
            painter.draw_line(gf::Point{x, plot.y}, gf::Point{x, plot.y + plot.height}, palette::grid, 1.0);
            const std::string label = engineering(top_frequency * static_cast<double>(step) / 5.0, "Hz");
            const double width = painter.measure_text_utf8(label, font).width;
            painter.draw_text_utf8(gf::Point{x - width / 2.0, plot.y + plot.height + 16.0}, label, font,
                                   palette::soft_ink);
        }
        const std::vector<double> &levels = model.spectrum();
        if (levels.size() >= 2U) {
            const double step = plot.width / static_cast<double>(levels.size() - 1U);
            points_.clear();
            points_.push_back(gf::Point{plot.x, plot.y + plot.height});
            for (std::size_t bin = 0U; bin < levels.size(); ++bin)
                points_.push_back(gf::Point{plot.x + step * static_cast<double>(bin), level_y(plot, levels[bin])});
            points_.push_back(gf::Point{plot.x + plot.width, plot.y + plot.height});
            gf::Color fill = channel_colours[source];
            fill.alpha = 40;
            painter.fill_polygon(points_, fill, gf::PolygonFillRule::nonzero);
            gf::StrokeStyle line{};
            line.color = channel_colours[source];
            line.width = 1.2;
            line.join = gf::StrokeJoin::round;
            painter.stroke_polyline(std::span<const gf::Point>(points_).subspan(1U, levels.size()), line);
            for (const SpectrumPeak &peak : model.peaks()) {
                const double x = plot.x + plot.width * peak.frequency / top_frequency;
                const double y = level_y(plot, peak.level);
                painter.fill_rounded_rect(gf::Rect{x - 3.0, y - 3.0, 6.0, 6.0}, 3.0, palette::ink);
                const std::string label = engineering(peak.frequency, "Hz") + "  " + one_decimal_db(peak.level);
                painter.draw_text_utf8(gf::Point{x + 6.0, std::max(plot.y + 12.0, y - 4.0)}, label, font,
                                       palette::ink);
            }
        }
        painter.stroke_rect(plot, palette::frame, 1.0);
    }

  private:
    [[nodiscard]] static double level_y(gf::Rect plot, double decibels) noexcept {
        const double clamped = std::clamp(decibels, spectrum_bottom, spectrum_top);
        return plot.y + plot.height * (spectrum_top - clamped) / (spectrum_top - spectrum_bottom);
    }

    [[nodiscard]] static std::string one_decimal_db(double decibels) {
        const double rounded = std::round(decibels * 10.0) / 10.0;
        std::string text = std::to_string(rounded);
        const std::size_t point = text.find('.');
        if (point != std::string::npos && point + 2U < text.size())
            text.resize(point + 2U);
        return text + " dB";
    }

    std::shared_ptr<SignalModel> model_;
    std::vector<gf::Point> points_{};
};

// -- the analyser ----------------------------------------------------------------

class SyncScope final {
  public:
    explicit SyncScope(bool &flag) noexcept : flag_(flag) { flag_ = true; }
    ~SyncScope() { flag_ = false; }
    SyncScope(const SyncScope &) = delete;
    SyncScope &operator=(const SyncScope &) = delete;

  private:
    bool &flag_;
};

constexpr double panel_width = 270.0;
constexpr double scope_height = 430.0;
constexpr double spectrum_height = 160.0;

constexpr std::array<std::string_view, 7> measurement_names{
    {"Frequency", "Period", "Peak to peak", "RMS", "Mean", "Rise time", "Duty cycle"}};

std::string measurement_text(const Measurements &measured, std::size_t row) {
    switch (row) {
    case 0U:
        return measured.periodic ? engineering(measured.frequency, "Hz") : "-";
    case 1U:
        return measured.periodic ? engineering(measured.period, "s") : "-";
    case 2U:
        return engineering(measured.peak_to_peak, "V");
    case 3U:
        return engineering(measured.rms, "V");
    case 4U:
        return engineering(measured.mean, "V");
    case 5U:
        return measured.rise_time >= 0.0 ? engineering(measured.rise_time, "s") : "-";
    case 6U: {
        if (measured.duty < 0.0)
            return "-";
        const double percent = std::round(measured.duty * 1000.0) / 10.0;
        std::string text = std::to_string(percent);
        const std::size_t point = text.find('.');
        if (point != std::string::npos && point + 2U < text.size())
            text.resize(point + 2U);
        return text + " %";
    }
    default:
        return "-";
    }
}

class SignalAnalyser final : public gf::Panel, public AcquisitionListener {
  public:
    explicit SignalAnalyser(gf::StableId stable_id) : gf::Panel(std::move(stable_id)) {}

    void build() {
        const double width = signal_analyser_size.width;
        const double height = signal_analyser_size.height;
        model_ = std::make_shared<SignalModel>();
        const double left_width = width - panel_width;

        scope_ = gf::make_control<Scope>(gf::StableId("analyser.scope"), model_);
        (*scope_).accessible_name = "Oscilloscope";
        (*scope_).anchor = anchor_all;
        add_at(*this, scope_, gf::Rect{0.0, 0.0, left_width, scope_height});
        spectrum_ = gf::make_control<Spectrum>(gf::StableId("analyser.spectrum"), model_);
        (*spectrum_).accessible_name = "Spectrum";
        (*spectrum_).anchor = anchor_bottom_wide;
        add_at(*this, spectrum_, gf::Rect{0.0, scope_height, left_width, spectrum_height});
        table_ = gf::make_control<gf::ListView>(gf::StableId("analyser.measurements"));
        (*table_).accessible_name = "Measurements";
        (*table_).view = gf::ListViewView::details;
        (*table_).full_row_select = true;
        std::vector<gf::ListViewColumn> columns;
        columns.push_back(gf::ListViewColumn{"measurement", "Measurement", 150.0, gf::ListViewAlignment::left});
        for (std::size_t channel = 0U; channel < channel_count; ++channel)
            columns.push_back(gf::ListViewColumn{"ch" + std::to_string(channel + 1U), std::string(channel_names[channel]),
                                                 150.0, gf::ListViewAlignment::right});
        (*table_).set_columns(std::move(columns));
        (*table_).anchor = anchor_bottom_wide;
        add_at(*this, table_, gf::Rect{0.0, scope_height + spectrum_height, left_width,
                                       height - scope_height - spectrum_height});
        build_panel(width, height);

        (*scope_).set_listener(this);
        gf::on((*run_).clicked(), *this, &SignalAnalyser::on_run);
        gf::on((*single_).clicked(), *this, &SignalAnalyser::on_single);
        gf::on((*autoset_).clicked(), *this, &SignalAnalyser::on_autoset);
        gf::on((*time_base_).selected_index_changed(), *this, &SignalAnalyser::on_time_base);
        gf::on((*position_).value_changed(), *this, &SignalAnalyser::on_position);
        gf::on((*source_).selected_index_changed(), *this, &SignalAnalyser::on_source);
        gf::on((*slope_).selected_index_changed(), *this, &SignalAnalyser::on_slope);
        gf::on((*level_).value_changed(), *this, &SignalAnalyser::on_level);
        gf::on((*automatic_).checked_changed(), *this, &SignalAnalyser::on_mode);
        gf::on((*normal_).checked_changed(), *this, &SignalAnalyser::on_mode);
        gf::on((*single_mode_).checked_changed(), *this, &SignalAnalyser::on_mode);
        for (std::size_t channel = 0U; channel < channel_count; ++channel) {
            gf::on((*shown_[channel]).checked_changed(), *this, &SignalAnalyser::on_shown);
            gf::on((*scales_[channel]).selected_index_changed(), *this, &SignalAnalyser::on_scale);
        }
        gf::on((*cursors_).checked_changed(), *this, &SignalAnalyser::on_cursors);
        gf::on((*fft_source_).selected_index_changed(), *this, &SignalAnalyser::on_fft_source);
        update_measurements();
    }

    void acquired() override {
        sync_run_button();
        (*spectrum_).invalidate(gf::Dirty::paint);
        if ((*model_).acquisitions() % measurement_period == 0U || !(*scope_).running())
            update_measurements();
    }

  protected:
    void on_dispose() noexcept override {
        if (scope_)
            (*scope_).set_listener(nullptr);
        gf::Panel::on_dispose();
    }

  private:
    std::shared_ptr<gf::ComboBox> combo(std::string id, std::string name, std::vector<std::string> items,
                                        std::size_t selected) {
        std::shared_ptr<gf::ComboBox> made = gf::make_control<gf::ComboBox>(gf::StableId(std::move(id)));
        (*made).accessible_name = std::move(name);
        (*made).drop_down_style = gf::ComboBoxStyle::drop_down_list;
        (*made).items = std::move(items);
        (*made).selected_index = stxlib::Optional<std::size_t>::of(selected);
        return made;
    }

    void build_panel(double width, double height) {
        panel_ = gf::make_control<gf::Panel>(gf::StableId("analyser.panel"));
        (*panel_).anchor = anchor_right_tall;
        add_at(*this, panel_, gf::Rect{width - panel_width, 0.0, panel_width, height});
        gf::Panel &panel = *panel_;
        const SignalModel &model = *model_;
        const SyncScope syncing(syncing_);
        const double left = 14.0;
        const double field_x = 104.0;
        const double field_width = panel_width - field_x - 14.0;

        run_ = gf::make_control<gf::Button>(gf::StableId("analyser.run"), "Stop");
        add_at(panel, run_, gf::Rect{left, 12.0, 76.0, 30.0});
        single_ = gf::make_control<gf::Button>(gf::StableId("analyser.single"), "Single");
        add_at(panel, single_, gf::Rect{left + 82.0, 12.0, 76.0, 30.0});
        autoset_ = gf::make_control<gf::Button>(gf::StableId("analyser.autoset"), "Autoset");
        add_at(panel, autoset_, gf::Rect{left + 164.0, 12.0, 76.0, 30.0});

        add_at(panel, make_label("analyser.horizontal", "Horizontal", 12.0, 700), gf::Rect{left, 56.0, 200.0, 20.0});
        add_at(panel, make_label("analyser.time.caption", "Time/div", 12.0), gf::Rect{left, 84.0, 86.0, 20.0});
        time_base_ = combo("analyser.time", "Time per division", names_of(time_base_names), model.time_base());
        add_at(panel, time_base_, gf::Rect{field_x, 80.0, field_width, 26.0});
        add_at(panel, make_label("analyser.position.caption", "Position", 12.0), gf::Rect{left, 116.0, 86.0, 20.0});
        position_ = gf::make_control<gf::TrackBar>(gf::StableId("analyser.position"));
        (*position_).accessible_name = "Trigger position";
        (*position_).minimum = -5.0;
        (*position_).maximum = 5.0;
        (*position_).value = model.position();
        add_at(panel, position_, gf::Rect{field_x - 4.0, 110.0, field_width + 8.0, 30.0});

        add_at(panel, make_label("analyser.trigger", "Trigger", 12.0, 700), gf::Rect{left, 150.0, 200.0, 20.0});
        add_at(panel, make_label("analyser.source.caption", "Source", 12.0), gf::Rect{left, 178.0, 86.0, 20.0});
        source_ = combo("analyser.source", "Trigger source", names_of(channel_names), model.trigger_source());
        add_at(panel, source_, gf::Rect{field_x, 174.0, field_width, 26.0});
        add_at(panel, make_label("analyser.slope.caption", "Slope", 12.0), gf::Rect{left, 210.0, 86.0, 20.0});
        slope_ = combo("analyser.slope", "Trigger slope", {"Rising", "Falling"}, 0U);
        add_at(panel, slope_, gf::Rect{field_x, 206.0, field_width, 26.0});
        add_at(panel, make_label("analyser.level.caption", "Level (V)", 12.0), gf::Rect{left, 242.0, 86.0, 20.0});
        level_ = gf::make_control<gf::NumericUpDown>(gf::StableId("analyser.level"));
        (*level_).accessible_name = "Trigger level";
        (*level_).minimum = -10.0;
        (*level_).maximum = 10.0;
        (*level_).increment = 0.1;
        (*level_).decimal_places = 2;
        (*level_).value = model.trigger_level();
        add_at(panel, level_, gf::Rect{field_x, 238.0, 100.0, 26.0});
        automatic_ = gf::make_control<gf::RadioButton>(gf::StableId("analyser.mode.auto"), "Auto");
        (*automatic_).checked = true;
        add_at(panel, automatic_, gf::Rect{left, 272.0, 76.0, 24.0});
        normal_ = gf::make_control<gf::RadioButton>(gf::StableId("analyser.mode.normal"), "Normal");
        add_at(panel, normal_, gf::Rect{left + 80.0, 272.0, 84.0, 24.0});
        single_mode_ = gf::make_control<gf::RadioButton>(gf::StableId("analyser.mode.single"), "Single");
        add_at(panel, single_mode_, gf::Rect{left + 168.0, 272.0, 80.0, 24.0});

        add_at(panel, make_label("analyser.channels", "Channels", 12.0, 700), gf::Rect{left, 308.0, 200.0, 20.0});
        for (std::size_t channel = 0U; channel < channel_count; ++channel) {
            const double y = 334.0 + 32.0 * static_cast<double>(channel);
            const std::string number = std::to_string(channel + 1U);
            shown_[channel] = gf::make_control<gf::CheckBox>(gf::StableId("analyser.ch" + number + ".shown"),
                                                             std::string(channel_names[channel]));
            (*shown_[channel]).checked = model.channel(channel).shown;
            add_at(panel, shown_[channel], gf::Rect{left, y + 1.0, 86.0, 24.0});
            scales_[channel] = combo("analyser.ch" + number + ".scale", std::string(channel_names[channel]) + " scale",
                                     names_of(scale_names), model.channel(channel).scale);
            add_at(panel, scales_[channel], gf::Rect{field_x, y, field_width, 26.0});
        }

        add_at(panel, make_label("analyser.analysis", "Analysis", 12.0, 700), gf::Rect{left, 470.0, 200.0, 20.0});
        cursors_ = gf::make_control<gf::CheckBox>(gf::StableId("analyser.cursors"), "Time cursors A and B");
        (*cursors_).checked = true;
        add_at(panel, cursors_, gf::Rect{left, 496.0, 220.0, 24.0});
        add_at(panel, make_label("analyser.fft.caption", "FFT source", 12.0), gf::Rect{left, 532.0, 86.0, 20.0});
        fft_source_ = combo("analyser.fft", "Spectrum source", names_of(channel_names), model.spectrum_source());
        add_at(panel, fft_source_, gf::Rect{field_x, 528.0, field_width, 26.0});
        add_at(panel, make_label("analyser.help", "Drag a cursor along the graticule.", 11.0),
               gf::Rect{left, 568.0, panel_width - 28.0, 18.0});
    }

    // After the panel changed something the display shows: a stopped scope
    // takes one acquisition so the display follows; a running one shows it
    // on its next.
    void settings_changed() {
        if (!(*scope_).running())
            static_cast<void>((*model_).acquire());
        (*scope_).invalidate(gf::Dirty::paint);
        (*spectrum_).invalidate(gf::Dirty::paint);
        update_measurements();
    }

    void sync_run_button() {
        const std::string text = (*scope_).running() ? "Stop" : "Run";
        if ((*run_).text.read() != text)
            (*run_).text = text;
    }

    void on_run(gf::ButtonBase &button) {
        static_cast<void>(button);
        if (!(*scope_).running() && (*model_).mode() == TriggerMode::single)
            select_mode(TriggerMode::automatic);
        (*scope_).set_running(!(*scope_).running());
        sync_run_button();
    }

    void on_single(gf::ButtonBase &button) {
        static_cast<void>(button);
        select_mode(TriggerMode::single);
        (*scope_).set_running(true);
        sync_run_button();
    }

    void on_autoset(gf::ButtonBase &button) {
        static_cast<void>(button);
        (*model_).autoset();
        const SignalModel &model = *model_;
        {
            const SyncScope syncing(syncing_);
            (*time_base_).selected_index = stxlib::Optional<std::size_t>::of(model.time_base());
            (*position_).value = model.position();
            (*level_).value = model.trigger_level();
            (*automatic_).checked = true;
            for (std::size_t channel = 0U; channel < channel_count; ++channel)
                (*scales_[channel]).selected_index = stxlib::Optional<std::size_t>::of(model.channel(channel).scale);
        }
        settings_changed();
    }

    void select_mode(TriggerMode mode) {
        (*model_).set_mode(mode);
        const SyncScope syncing(syncing_);
        (*automatic_).checked = mode == TriggerMode::automatic;
        (*normal_).checked = mode == TriggerMode::normal;
        (*single_mode_).checked = mode == TriggerMode::single;
    }

    void on_time_base(stxlib::Optional<std::size_t> index) {
        if (syncing_ || !index.present())
            return;
        (*model_).set_time_base(*index.value());
        settings_changed();
    }

    void on_position(double divisions) {
        if (syncing_)
            return;
        (*model_).set_position(divisions);
        settings_changed();
    }

    void on_source(stxlib::Optional<std::size_t> index) {
        if (syncing_ || !index.present())
            return;
        (*model_).set_trigger_source(*index.value());
        settings_changed();
    }

    void on_slope(stxlib::Optional<std::size_t> index) {
        if (syncing_ || !index.present())
            return;
        (*model_).set_slope(*index.value() == 0U ? TriggerSlope::rising : TriggerSlope::falling);
        settings_changed();
    }

    void on_level(double volts) {
        if (syncing_)
            return;
        (*model_).set_trigger_level(volts);
        settings_changed();
    }

    void on_mode(bool checked) {
        if (syncing_ || !checked)
            return;
        TriggerMode mode = TriggerMode::automatic;
        if ((*normal_).checked.read())
            mode = TriggerMode::normal;
        else if ((*single_mode_).checked.read())
            mode = TriggerMode::single;
        (*model_).set_mode(mode);
        (*scope_).invalidate(gf::Dirty::paint);
    }

    void on_shown(bool checked) {
        static_cast<void>(checked);
        if (syncing_)
            return;
        for (std::size_t channel = 0U; channel < channel_count; ++channel)
            (*model_).set_shown(channel, (*shown_[channel]).checked.read());
        (*scope_).invalidate(gf::Dirty::paint);
    }

    void on_scale(stxlib::Optional<std::size_t> index) {
        static_cast<void>(index);
        if (syncing_)
            return;
        for (std::size_t channel = 0U; channel < channel_count; ++channel) {
            const stxlib::Optional<std::size_t> chosen = (*scales_[channel]).selected_index.read();
            if (chosen.present())
                (*model_).set_scale(channel, *chosen.value());
        }
        (*scope_).invalidate(gf::Dirty::paint);
    }

    void on_cursors(bool checked) {
        if (syncing_)
            return;
        (*scope_).set_cursors_shown(checked);
    }

    void on_fft_source(stxlib::Optional<std::size_t> index) {
        if (syncing_ || !index.present())
            return;
        (*model_).set_spectrum_source(*index.value());
        settings_changed();
    }

    // The measurement rows from the last record; written only when a
    // cell's text changed.
    void update_measurements() {
        std::array<Measurements, channel_count> measured{};
        for (std::size_t channel = 0U; channel < channel_count; ++channel)
            measured[channel] = (*model_).measure(channel);
        std::vector<std::string> texts;
        texts.reserve(measurement_names.size() * channel_count);
        for (std::size_t row = 0U; row < measurement_names.size(); ++row) {
            for (std::size_t channel = 0U; channel < channel_count; ++channel)
                texts.push_back(measurement_text(measured[channel], row));
        }
        if (texts == shown_texts_)
            return;
        std::vector<gf::ListViewItem> rows;
        for (std::size_t row = 0U; row < measurement_names.size(); ++row) {
            gf::ListViewItem item{};
            item.stable_id = "measurement." + std::to_string(row);
            item.text = std::string(measurement_names[row]);
            for (std::size_t channel = 0U; channel < channel_count; ++channel)
                item.sub_items.push_back(texts[row * channel_count + channel]);
            rows.push_back(std::move(item));
        }
        (*table_).set_items(std::move(rows));
        shown_texts_ = std::move(texts);
    }

    std::shared_ptr<SignalModel> model_{};
    std::shared_ptr<Scope> scope_{};
    std::shared_ptr<Spectrum> spectrum_{};
    std::shared_ptr<gf::ListView> table_{};
    std::shared_ptr<gf::Panel> panel_{};
    std::shared_ptr<gf::Button> run_{};
    std::shared_ptr<gf::Button> single_{};
    std::shared_ptr<gf::Button> autoset_{};
    std::shared_ptr<gf::ComboBox> time_base_{};
    std::shared_ptr<gf::TrackBar> position_{};
    std::shared_ptr<gf::ComboBox> source_{};
    std::shared_ptr<gf::ComboBox> slope_{};
    std::shared_ptr<gf::NumericUpDown> level_{};
    std::shared_ptr<gf::RadioButton> automatic_{};
    std::shared_ptr<gf::RadioButton> normal_{};
    std::shared_ptr<gf::RadioButton> single_mode_{};
    std::array<std::shared_ptr<gf::CheckBox>, channel_count> shown_{};
    std::array<std::shared_ptr<gf::ComboBox>, channel_count> scales_{};
    std::shared_ptr<gf::CheckBox> cursors_{};
    std::shared_ptr<gf::ComboBox> fft_source_{};
    std::vector<std::string> shown_texts_{};
    bool syncing_{};
};

} // namespace

std::shared_ptr<gf::Control> make_signal_analyser_root() {
    std::shared_ptr<SignalAnalyser> root = gf::make_control<SignalAnalyser>(gf::StableId("analyser.root"));
    (*root).build();
    return root;
}

std::unique_ptr<gf::Window> make_signal_analyser() {
    const std::shared_ptr<gf::Control> root = make_signal_analyser_root();
    std::unique_ptr<gf::Window> window = std::make_unique<gf::Window>(root, signal_analyser_size);
    (*window).perform_layout();
    return window;
}

} // namespace pocket_reference::exhibits
