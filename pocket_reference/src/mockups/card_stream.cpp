// SPDX-License-Identifier: MIT
#include "card_stream.hpp"

#include "../exhibits/exhibit_parts.hpp"
#include "frame_meter.hpp"
#include "speed_palette.hpp"

#include <gui_forms/controls/check_box.hpp>
#include <gui_forms/controls/numeric_up_down.hpp>
#include <gui_forms/controls/panel.hpp>
#include <gui_forms/controls/virtual_rows_view.hpp>
#include <gui_forms/event/delegate/delegate.hpp>
#include <gui_forms/event/event/event.hpp>
#include <gui_forms/types/painter/painter.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <stxlib/optional.hpp>
#include <utility>

namespace pocket_reference::exhibits {
namespace {

constexpr double card_padding = 14.0;
constexpr double section_gap = 9.0;
constexpr double field_height = 20.0;
constexpr double group_padding = 4.0;
constexpr double group_gap = 8.0;
constexpr double body_line = 18.0;
constexpr double chip_height = 20.0;
constexpr double header_height = 24.0;
constexpr double card_radius = 8.0;

constexpr std::string_view body_text =
    "A paragraph that wraps across the card, long enough to take two or three lines at most widths, "
    "so that measuring it depends on the width the card is given.";
constexpr std::array<std::string_view, 5> tags{{"design", "layout", "measure", "arrange", "render"}};

gf::FontSpec font(double size, std::uint16_t weight = 400) { return drawn_font(gf::FontRole::control, size, weight); }

} // namespace

void CardTemplate::add_text(gf::Point baseline, std::string text, const gf::FontSpec &spec, gf::Color colour,
                            Kind kind) {
    Part part{};
    part.kind = kind;
    part.bounds = gf::Rect{baseline.x, baseline.y, 0.0, 0.0};
    part.colour = colour;
    part.font = spec;
    part.text = std::move(text);
    parts_.push_back(std::move(part));
}

// One field: a square icon, "Field <index>" and "<n> items".
CardTemplate::Placed CardTemplate::field(std::size_t index, std::uint32_t depth, gf::Point at,
                                         CardTextMeasure &measure) {
    Part icon{};
    icon.kind = Kind::fill;
    icon.bounds = gf::Rect{at.x, at.y + 5.0, 10.0, 10.0};
    icon.colour = speed::accent;
    icon.radius = 2.0;
    parts_.push_back(std::move(icon));
    const gf::FontSpec spec = font(11.5);
    std::string name = "Field " + std::to_string(index);
    std::string count = std::to_string(index * 7U + depth) + " items";
    const double name_width = measure.width(name, spec);
    const double count_width = measure.width(count, spec);
    add_text(gf::Point{at.x + 15.0, at.y + 14.0}, std::move(name), spec, speed::ink_soft);
    add_text(gf::Point{at.x + 15.0 + name_width + 5.0, at.y + 14.0}, std::move(count), spec, speed::ink);
    return Placed{15.0 + name_width + 5.0 + count_width, field_height};
}

// A group: at depth 0 a field; otherwise a field and two groups one level
// shallower, side by side at odd depths and stacked in a bordered column at
// even ones.
CardTemplate::Placed CardTemplate::group(std::size_t index, std::uint32_t depth, gf::Point at,
                                         CardTextMeasure &measure) {
    if (depth == 0U)
        return field(index, depth, at, measure);
    const bool row = depth % 2U == 1U;
    const std::size_t outline_at = parts_.size();
    if (!row)
        parts_.push_back(Part{});
    // The children flow across (a row) or down (a column).
    struct Flow final {
        bool row{};
        double across{};
        double down{};
        void place(Placed placed) noexcept {
            if (row) {
                across += placed.width + group_gap;
                down = std::max(down, placed.height);
            } else {
                down += placed.height + group_gap;
                across = std::max(across, placed.width);
            }
        }
    };
    const gf::Point inner{at.x + group_padding, at.y + group_padding};
    Flow flow{row, 0.0, 0.0};
    flow.place(field(0U, depth, inner, measure));
    for (std::size_t child = 1U; child <= 2U; ++child) {
        const gf::Point next =
            row ? gf::Point{inner.x + flow.across, inner.y} : gf::Point{inner.x, inner.y + flow.down};
        flow.place(group(child, depth - 1U, next, measure));
    }
    if (row)
        flow.across -= group_gap;
    else
        flow.down -= group_gap;
    const Placed placed{flow.across + 2.0 * group_padding, flow.down + 2.0 * group_padding};
    if (!row) {
        Part &outline = parts_[outline_at];
        outline.kind = Kind::outline;
        outline.bounds = gf::Rect{at.x, at.y, placed.width, placed.height};
        outline.colour = speed::rule;
        outline.radius = 4.0;
    }
    return placed;
}

bool CardTemplate::layout(double width, std::uint32_t depth, CardTextMeasure &measure) {
    depth = std::min(depth, card_stream_max_depth);
    if (width == width_ && depth == depth_)
        return false;
    width_ = width;
    depth_ = depth;
    ++layouts_;
    parts_.clear();

    Part plate{};
    plate.kind = Kind::fill;
    plate.colour = speed::card;
    plate.radius = card_radius;
    parts_.push_back(plate);
    Part border{};
    border.kind = Kind::outline;
    border.colour = speed::rule;
    border.radius = card_radius;
    parts_.push_back(border);

    // The header: icon, "Card <n>" and the badge, which follows the title.
    double y = card_padding;
    Part icon{};
    icon.kind = Kind::fill;
    icon.bounds = gf::Rect{card_padding, y + 5.0, 14.0, 14.0};
    icon.colour = speed::accent;
    icon.radius = 3.0;
    parts_.push_back(icon);
    const gf::FontSpec title_font = font(13.0, 700);
    add_text(gf::Point{card_padding + 22.0, y + 17.0}, "Card ", title_font, speed::ink_strong, Kind::title);
    // Badge offsets are from the end of the title, which differs per card.
    const gf::FontSpec badge_font = font(10.0, 600);
    const double badge_width = std::max(measure.width("Open", badge_font), measure.width("Closed", badge_font)) + 16.0;
    Part badge{};
    badge.kind = Kind::badge;
    badge.bounds = gf::Rect{10.0, y + 3.0, badge_width, 18.0};
    badge.radius = 9.0;
    parts_.push_back(badge);
    add_text(gf::Point{18.0, y + 16.0}, std::string(), badge_font, speed::accent_ink, Kind::badge_text);
    // The buttons at the right.
    const gf::FontSpec button_font = font(11.5, 500);
    const double share_width = measure.width("Share", button_font) + 22.0;
    const double open_width = measure.width("Open", button_font) + 22.0;
    const double share_x = width - card_padding - share_width;
    const double open_x = share_x - 8.0 - open_width;
    Part open_face{};
    open_face.kind = Kind::fill;
    open_face.bounds = gf::Rect{open_x, y, open_width, header_height};
    open_face.colour = speed::panel_raised;
    open_face.radius = 4.0;
    parts_.push_back(open_face);
    Part open_edge = open_face;
    open_edge.kind = Kind::outline;
    open_edge.colour = speed::rule;
    parts_.push_back(open_edge);
    add_text(gf::Point{open_x + 11.0, y + 16.5}, "Open", button_font, speed::ink);
    Part share_face = open_face;
    share_face.bounds = gf::Rect{share_x, y, share_width, header_height};
    share_face.colour = speed::card;
    parts_.push_back(share_face);
    add_text(gf::Point{share_x + 11.0, y + 16.5}, "Share", button_font, speed::ink_soft);
    y += header_height + section_gap;

    // The paragraph, wrapped greedily at the card's inner width.
    const gf::FontSpec body_font = font(12.5);
    const double inner = std::max(80.0, width - 2.0 * card_padding);
    const double space = measure.width(" ", body_font);
    std::string line;
    double line_width = 0.0;
    std::size_t start = 0U;
    while (start < body_text.size()) {
        std::size_t end = body_text.find(' ', start);
        if (end == std::string_view::npos)
            end = body_text.size();
        const std::string_view word = body_text.substr(start, end - start);
        const double word_width = measure.width(word, body_font);
        if (!line.empty() && line_width + space + word_width > inner) {
            add_text(gf::Point{card_padding, y + 13.0}, std::move(line), body_font, speed::ink);
            y += body_line;
            line.clear();
            line_width = 0.0;
        }
        if (!line.empty()) {
            line.push_back(' ');
            line_width += space;
        }
        line.append(word);
        line_width += word_width;
        start = end + 1U;
    }
    if (!line.empty()) {
        add_text(gf::Point{card_padding, y + 13.0}, std::move(line), body_font, speed::ink);
        y += body_line;
    }
    y += section_gap - 4.0;

    // The nest of field groups.
    y += group(0U, depth, gf::Point{card_padding, y}, measure).height + section_gap;

    // The tags, wrapping.
    const gf::FontSpec tag_font = font(10.5, 500);
    double x = card_padding;
    for (const std::string_view tag : tags) {
        const double chip_width = measure.width(tag, tag_font) + 16.0;
        if (x > card_padding && x + chip_width > width - card_padding) {
            x = card_padding;
            y += chip_height + 6.0;
        }
        Part chip{};
        chip.kind = Kind::fill;
        chip.bounds = gf::Rect{x, y, chip_width, chip_height};
        chip.colour = speed::chip;
        chip.radius = chip_height / 2.0;
        parts_.push_back(chip);
        add_text(gf::Point{x + 8.0, y + 14.0}, std::string(tag), tag_font, speed::ink);
        x += chip_width + 6.0;
    }
    y += chip_height + card_padding;

    height_ = y;
    parts_[0].bounds = gf::Rect{0.0, 0.0, width, height_};
    parts_[1].bounds = parts_[0].bounds;
    return true;
}

void CardTemplate::paint(gf::Painter &painter, gf::Point origin, std::size_t number) const {
    std::array<char, 24> digits{};
    std::snprintf(digits.data(), digits.size(), "%zu", number);
    const std::string_view number_text(digits.data());
    const bool is_open = open(number);
    double title_end = 0.0;
    for (const Part &part : parts_) {
        gf::Rect bounds = part.bounds;
        bounds.x += origin.x;
        bounds.y += origin.y;
        switch (part.kind) {
        case Kind::fill:
            painter.fill_rounded_rect(bounds, part.radius, part.colour);
            break;
        case Kind::outline:
            painter.stroke_rounded_rect(bounds, part.radius, part.colour, 1.0);
            break;
        case Kind::text:
            painter.draw_text_utf8(gf::Point{bounds.x, bounds.y}, part.text, part.font, part.colour);
            break;
        case Kind::title: {
            painter.draw_text_utf8(gf::Point{bounds.x, bounds.y}, part.text, part.font, part.colour);
            const double prefix = painter.measure_text_utf8(part.text, part.font).width;
            painter.draw_text_utf8(gf::Point{bounds.x + prefix, bounds.y}, number_text, part.font, part.colour);
            title_end = bounds.x + prefix + painter.measure_text_utf8(number_text, part.font).width - origin.x;
            break;
        }
        case Kind::badge:
            bounds.x = origin.x + title_end + part.bounds.x;
            painter.fill_rounded_rect(bounds, part.radius, is_open ? speed::accent : speed::chip);
            break;
        case Kind::badge_text:
            painter.draw_text_utf8(gf::Point{origin.x + title_end + part.bounds.x, bounds.y},
                                   is_open ? std::string_view("Open") : std::string_view("Closed"), part.font,
                                   is_open ? speed::accent_ink : speed::ink);
            break;
        }
    }
}

namespace {

// Scrolling speed of the stream, logical units a second.
constexpr double scroll_speed = 640.0;
constexpr double card_margin_x = 14.0;
constexpr double card_margin_y = 6.0;
constexpr double toolbar_height = 40.0;
// The statistics line changes at most this often.
constexpr double statistics_interval = 0.5;

class CardStream final : public gf::Panel, public FrameStep, public CardTextMeasure {
  public:
    explicit CardStream(gf::StableId stable_id) : gf::Panel(std::move(stable_id)) {}

    void build() {
        const double width = card_stream_size.width;
        const double height = card_stream_size.height;
        meter_ = gf::make_control<FrameMeter>(gf::StableId("cards.meter"), "GUI.Forms");
        (*meter_).anchor = anchor_top_wide;
        add_at(*this, meter_, gf::Rect{0.0, 0.0, width, frame_meter_height});

        std::shared_ptr<gf::Panel> tools = gf::make_control<gf::Panel>(gf::StableId("cards.tools"));
        (*tools).anchor = anchor_top_wide;
        add_at(*this, tools, gf::Rect{0.0, frame_meter_height, width, toolbar_height});
        scroll_ = gf::make_control<gf::CheckBox>(gf::StableId("cards.scroll"), "Scroll");
        (*scroll_).checked = true;
        add_at(*tools, scroll_, gf::Rect{14.0, 8.0, 80.0, 24.0});
        add_at(*tools, make_label("cards.depth.caption", "Depth", 12.0), gf::Rect{110.0, 10.0, 44.0, 20.0});
        depth_ = gf::make_control<gf::NumericUpDown>(gf::StableId("cards.depth"));
        (*depth_).accessible_name = "Nesting depth of each card's field groups";
        (*depth_).minimum = 0.0;
        (*depth_).maximum = static_cast<double>(card_stream_max_depth);
        (*depth_).increment = 1.0;
        (*depth_).value = 2.0;
        add_at(*tools, depth_, gf::Rect{156.0, 6.0, 70.0, 26.0});
        statistics_ = make_label("cards.statistics", "", 11.5);
        (*statistics_).anchor = anchor_top_wide;
        add_at(*tools, statistics_, gf::Rect{246.0, 10.0, width - 260.0, 20.0});

        view_ = gf::make_control<gf::VirtualRowsView>(gf::StableId("cards.stream"));
        (*view_).accessible_name = "Cards";
        (*view_).anchor = anchor_all;
        (*view_).back_color = stxlib::Optional<gf::Color>::of(speed::ground);
        const double top = frame_meter_height + toolbar_height;
        add_at(*this, view_, gf::Rect{0.0, top, width, height - top});

        gf::VirtualRowsCallbacks callbacks{};
        callbacks.measure = gf::Delegate<gf::VirtualRowMeasure &>::bind<CardStream, &CardStream::measure_row>(*this);
        callbacks.paint = gf::Delegate<gf::VirtualRowPaint &>::bind<CardStream, &CardStream::paint_row>(*this);
        callbacks.describe =
            gf::Delegate<gf::VirtualRowDescription &>::bind<CardStream, &CardStream::describe_row>(*this);
        (*view_).set_row_callbacks(callbacks);
        (*view_).set_estimated_row_height(300.0);
        (*view_).reset_rows(card_stream_rows);

        gf::on((*depth_).value_changed(), *this, &CardStream::on_depth);
        (*meter_).set_step(this);
        show_statistics();
    }

    // CardTextMeasure: the view's own text measurement.
    double width(std::string_view text, const gf::FontSpec &spec) override {
        return (*view_).measure_text_extent_utf8(text, spec).logical_size.width;
    }

    void step(double seconds) override {
        statistics_clock_ += seconds;
        if (statistics_clock_ >= statistics_interval) {
            statistics_clock_ = 0.0;
            show_statistics();
        }
        if (!(*scroll_).checked.read())
            return;
        const double wanted = (*view_).scroll_offset() + scroll_speed * seconds;
        (*view_).scroll_to_offset(wanted);
        // At the end the offset stops short: start again from the top.
        if ((*view_).scroll_offset() + 1.0 < wanted)
            (*view_).scroll_to_offset(0.0);
    }

  protected:
    void on_dispose() noexcept override {
        if (meter_)
            (*meter_).set_step(nullptr);
        if (view_)
            (*view_).set_row_callbacks(gf::VirtualRowsCallbacks{});
        gf::Panel::on_dispose();
    }

  private:
    [[nodiscard]] std::uint32_t depth() const {
        return static_cast<std::uint32_t>(std::clamp(std::round((*depth_).value.read()), 0.0,
                                                     static_cast<double>(card_stream_max_depth)));
    }

    // Every card has the template's height; the template is laid out again
    // only when the width or the depth changed.
    void measure_row(gf::VirtualRowMeasure &measure) {
        template_.layout(std::max(120.0, measure.width - 2.0 * card_margin_x), depth(), *this);
        measure.height = template_.height() + 2.0 * card_margin_y;
    }

    void paint_row(gf::VirtualRowPaint &row) {
        if (row.painter == nullptr)
            return;
        template_.layout(std::max(120.0, row.bounds.width - 2.0 * card_margin_x), depth(), *this);
        template_.paint(*row.painter, gf::Point{row.bounds.x + card_margin_x, row.bounds.y + card_margin_y},
                        row.row.value);
    }

    void describe_row(gf::VirtualRowDescription &description) {
        description.name = "Card " + std::to_string(description.row.value);
        description.value = CardTemplate::open(description.row.value) ? "Open" : "Closed";
    }

    void on_depth(double value) {
        static_cast<void>(value);
        // A new depth changes every card's height: measure them again.
        const gf::VirtualRowIndex first = (*view_).first_visible_row();
        (*view_).reset_rows(card_stream_rows);
        (*view_).scroll_to_row(first, gf::VirtualRowAlignment::start);
        show_statistics();
    }

    void show_statistics() {
        std::array<char, 160> text{};
        std::snprintf(text.data(), text.size(),
                      "Card %zu of %zu  ·  one card template, %zu parts, laid out %llu times  ·  depth %u",
                      (*view_).first_visible_row().value, card_stream_rows, template_.part_count(),
                      static_cast<unsigned long long>(template_.layouts()), depth());
        const std::string_view shown(text.data());
        if ((*statistics_).text.read() != shown)
            (*statistics_).text = std::string(shown);
    }

    std::shared_ptr<FrameMeter> meter_{};
    std::shared_ptr<gf::CheckBox> scroll_{};
    std::shared_ptr<gf::NumericUpDown> depth_{};
    std::shared_ptr<gf::Label> statistics_{};
    std::shared_ptr<gf::VirtualRowsView> view_{};
    CardTemplate template_{};
    double statistics_clock_{};
};

} // namespace

std::unique_ptr<gf::Window> make_card_stream() {
    std::shared_ptr<CardStream> root = gf::make_control<CardStream>(gf::StableId("cards.root"));
    (*root).build();
    std::unique_ptr<gf::Window> window = std::make_unique<gf::Window>(root, card_stream_size);
    (*window).perform_layout();
    return window;
}

} // namespace pocket_reference::exhibits
