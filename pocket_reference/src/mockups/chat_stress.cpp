// SPDX-License-Identifier: MIT
#include "chat_stress.hpp"

#include "../exhibits/exhibit_parts.hpp"

#include <gui_forms/controls/button.hpp>
#include <gui_forms/controls/check_box.hpp>
#include <gui_forms/controls/list_view.hpp>
#include <gui_forms/controls/numeric_up_down.hpp>
#include <gui_forms/controls/panel.hpp>
#include <gui_forms/controls/text_box.hpp>
#include <gui_forms/controls/virtual_rows_view.hpp>
#include <gui_forms/event/delegate/delegate.hpp>
#include <gui_forms/event/event/event.hpp>
#include <gui_forms/timer/timer/timer.hpp>
#include <gui_forms/types/painter/painter.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <stxlib/optional.hpp>
#include <utility>
#include <vector>

namespace pocket_reference::exhibits {
namespace {

constexpr std::array<std::string_view, 12> cast{{
    "Ada Whitby", "Bram Okafor", "Chen Liu", "Dara Haddad", "Elif Kaya", "Femi Adeyemi",
    "Greta Lind", "Hugo Marsh", "Ines Duarte", "Jonas Berg", "Kiri Tane", "Lena Vogel",
}};
constexpr std::string_view poster_name = "You";

constexpr std::array<std::string_view, 72> words{{
    "the",      "build",    "is",       "green",    "again",    "after",     "we",       "moved",
    "layout",   "out",      "of",       "paint",    "and",      "now",       "scrolling", "a",
    "million",  "rows",     "costs",    "nothing",  "can",      "someone",   "review",   "my",
    "branch",   "before",   "lunch",    "theme",    "tokens",   "look",      "right",    "on",
    "macOS",    "but",      "Windows",  "needs",    "one",      "more",      "pass",     "font",
    "fallback", "for",      "emoji",    "still",    "picks",    "wrong",     "face",     "I",
    "will",     "pair",     "with",     "you",      "after",    "standup",   "release",  "notes",
    "are",      "drafted",  "tests",    "flaky",    "on",       "CI",        "retrying", "fixed",
    "it",       "thanks",   "virtual",  "rows",     "measure",  "lazily",    "so",       "startup",
}};

constexpr std::array<gf::Color, cast.size()> avatar_colours{{
    gf::Color::rgba(0, 120, 215),  gf::Color::rgba(16, 124, 16),  gf::Color::rgba(202, 80, 16),
    gf::Color::rgba(135, 100, 184), gf::Color::rgba(0, 153, 188), gf::Color::rgba(194, 57, 179),
    gf::Color::rgba(73, 130, 5),    gf::Color::rgba(232, 17, 35), gf::Color::rgba(0, 99, 177),
    gf::Color::rgba(142, 86, 46),   gf::Color::rgba(0, 120, 110), gf::Color::rgba(107, 105, 214),
}};

// The newest history message is at 09:41 today.
constexpr std::uint64_t newest_second_of_day = 9U * 3600U + 41U * 60U;

// Row geometry, logical units.
constexpr double row_top = 8.0;
constexpr double header_line = 20.0;
constexpr double text_line = 19.0;
constexpr double row_bottom = 10.0;
constexpr double avatar_size = 34.0;
constexpr double text_left = 62.0;
constexpr double text_right = 20.0;
constexpr double body_size = 13.0;

constexpr double sidebar_width = 240.0;
constexpr double header_height = 56.0;
constexpr double tools_height = 38.0;
constexpr double composer_height = 60.0;
constexpr std::chrono::milliseconds traffic_interval{600};

std::uint64_t mix(std::uint64_t value) noexcept {
    value += 0x9E3779B97F4A7C15ULL;
    value = (value ^ (value >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    value = (value ^ (value >> 27U)) * 0x94D049BB133111EBULL;
    return value ^ (value >> 31U);
}

// "12,345,678".
std::string grouped(std::size_t value) {
    const std::string digits = std::to_string(value);
    std::string text;
    for (std::size_t index = 0U; index < digits.size(); ++index) {
        if (index > 0U && (digits.size() - index) % 3U == 0U)
            text.push_back(',');
        text.push_back(digits[index]);
    }
    return text;
}

// "09:41", "Yesterday 18:02", "3 days ago 14:05".
std::string when_text(std::uint64_t seconds_before_end) {
    const std::uint64_t day_seconds = 86400U;
    const std::uint64_t back = seconds_before_end + (day_seconds - newest_second_of_day);
    const std::uint64_t days = back / day_seconds;
    const std::uint64_t second = day_seconds - 1U - (back % day_seconds);
    std::array<char, 40> text{};
    if (days == 0U)
        std::snprintf(text.data(), text.size(), "%02u:%02u", static_cast<unsigned>(second / 3600U),
                      static_cast<unsigned>(second / 60U % 60U));
    else if (days == 1U)
        std::snprintf(text.data(), text.size(), "Yesterday %02u:%02u", static_cast<unsigned>(second / 3600U),
                      static_cast<unsigned>(second / 60U % 60U));
    else
        std::snprintf(text.data(), text.size(), "%llu days ago %02u:%02u", static_cast<unsigned long long>(days),
                      static_cast<unsigned>(second / 3600U), static_cast<unsigned>(second / 60U % 60U));
    return std::string(text.data());
}

} // namespace

ChatMessage chat_message(std::size_t row) {
    ChatMessage message{};
    const std::uint64_t hash = mix(static_cast<std::uint64_t>(row));
    message.author = static_cast<std::size_t>(hash % cast.size());
    const std::size_t newer = chat_history_rows - 1U - std::min(row, chat_history_rows - 1U);
    message.seconds_before_end = static_cast<std::uint64_t>(newer) * 37U + (hash >> 40U) % 30U;
    // Mostly short messages, now and then a long one.
    std::size_t count = 3U + static_cast<std::size_t>((hash >> 8U) % 14U);
    if ((hash >> 20U) % 11U == 0U)
        count += 30U + static_cast<std::size_t>((hash >> 24U) % 40U);
    std::uint64_t state = hash;
    for (std::size_t index = 0U; index < count; ++index) {
        state = mix(state);
        if (index > 0U)
            message.text.push_back(' ');
        message.text.append(words[static_cast<std::size_t>(state % words.size())]);
    }
    if (!message.text.empty() && message.text.front() >= 'a' && message.text.front() <= 'z')
        message.text.front() = static_cast<char>(message.text.front() - 'a' + 'A');
    message.text.push_back((hash >> 33U) % 5U == 0U ? '?' : '.');
    return message;
}

std::string_view chat_author_name(std::size_t author) noexcept {
    return author < cast.size() ? cast[author] : poster_name;
}

std::string chat_author_initials(std::size_t author) {
    const std::string_view name = chat_author_name(author);
    std::string initials;
    bool start = true;
    for (const char c : name) {
        if (start && c != ' ')
            initials.push_back(c);
        start = c == ' ';
    }
    return initials;
}

void wrap_chat_text(std::string_view text, std::size_t columns, std::vector<ChatLine> &lines) {
    lines.clear();
    const std::size_t width = std::max<std::size_t>(columns, 8U);
    std::size_t start = 0U;
    while (start < text.size()) {
        while (start < text.size() && text[start] == ' ')
            ++start;
        if (start >= text.size())
            break;
        if (text.size() - start <= width) {
            lines.push_back(ChatLine{start, text.size() - start});
            break;
        }
        // The last space within the line; a word longer than a line is cut
        // at a character boundary.
        std::size_t end = start + width;
        std::size_t space = text.rfind(' ', end);
        if (space == std::string_view::npos || space <= start) {
            while (end > start + 1U && (static_cast<unsigned char>(text[end]) & 0xC0U) == 0x80U)
                --end;
            lines.push_back(ChatLine{start, end - start});
            start = end;
        } else {
            lines.push_back(ChatLine{start, space - start});
            start = space + 1U;
        }
    }
    if (lines.empty())
        lines.push_back(ChatLine{0U, 0U});
}

namespace {

struct ChatPost final {
    std::size_t author{};
    std::string text{};
};

class ChatStress final : public gf::Panel {
  public:
    explicit ChatStress(gf::StableId stable_id) : gf::Panel(std::move(stable_id)) {}

    void build() {
        const double width = chat_stress_size.width;
        const double height = chat_stress_size.height;
        const double main_width = width - sidebar_width;
        build_sidebar(height);

        std::shared_ptr<gf::Panel> header = gf::make_control<gf::Panel>(gf::StableId("chat.header"));
        (*header).anchor = anchor_top_wide;
        add_at(*this, header, gf::Rect{sidebar_width, 0.0, main_width, header_height});
        add_at(*header, make_label("chat.title", "# general", 15.0, 700), gf::Rect{20.0, 8.0, 400.0, 22.0});
        statistics_ = make_label("chat.statistics", "", 11.5);
        add_at(*header, statistics_, gf::Rect{20.0, 32.0, main_width - 40.0, 18.0});

        std::shared_ptr<gf::Panel> tools = gf::make_control<gf::Panel>(gf::StableId("chat.tools"));
        (*tools).anchor = anchor_top_wide;
        add_at(*this, tools, gf::Rect{sidebar_width, header_height, main_width, tools_height});
        add_at(*tools, make_label("chat.jump.caption", "Jump to message", 12.0), gf::Rect{20.0, 9.0, 110.0, 20.0});
        jump_ = gf::make_control<gf::NumericUpDown>(gf::StableId("chat.jump"));
        (*jump_).accessible_name = "Message number to jump to";
        (*jump_).minimum = 1.0;
        (*jump_).maximum = static_cast<double>(chat_history_rows);
        (*jump_).increment = 1000.0;
        (*jump_).value = 5'000'000.0;
        add_at(*tools, jump_, gf::Rect{134.0, 5.0, 120.0, 26.0});
        go_ = gf::make_control<gf::Button>(gf::StableId("chat.jump.go"), "Go");
        add_at(*tools, go_, gf::Rect{262.0, 4.0, 60.0, 28.0});
        follow_ = gf::make_control<gf::CheckBox>(gf::StableId("chat.follow"), "Follow new messages");
        (*follow_).checked = true;
        add_at(*tools, follow_, gf::Rect{344.0, 6.0, 170.0, 24.0});
        traffic_ = gf::make_control<gf::CheckBox>(gf::StableId("chat.traffic"), "Simulate incoming");
        add_at(*tools, traffic_, gf::Rect{520.0, 6.0, 160.0, 24.0});

        view_ = gf::make_control<gf::VirtualRowsView>(gf::StableId("chat.timeline"));
        (*view_).accessible_name = "Messages in general";
        (*view_).anchor = anchor_all;
        (*view_).back_color = stxlib::Optional<gf::Color>::of(gf::Color::rgba(255, 255, 255));
        add_at(*this, view_, gf::Rect{sidebar_width, header_height + tools_height, main_width,
                                      height - header_height - tools_height - composer_height});

        std::shared_ptr<gf::Panel> composer = gf::make_control<gf::Panel>(gf::StableId("chat.composer"));
        (*composer).anchor = anchor_bottom_wide;
        add_at(*this, composer, gf::Rect{sidebar_width, height - composer_height, main_width, composer_height});
        draft_ = gf::make_control<gf::TextBox>(gf::StableId("chat.draft"));
        (*draft_).accessible_name = "Message";
        (*draft_).placeholder_text = "Message #general";
        (*draft_).anchor = anchor_bottom_wide;
        add_at(*composer, draft_, gf::Rect{16.0, 14.0, main_width - 140.0, 30.0});
        send_ = gf::make_control<gf::Button>(gf::StableId("chat.send"), "Send");
        (*send_).anchor = anchor_bottom_right;
        add_at(*composer, send_, gf::Rect{main_width - 112.0, 14.0, 96.0, 30.0});

        gf::VirtualRowsCallbacks callbacks{};
        callbacks.measure = gf::Delegate<gf::VirtualRowMeasure &>::bind<ChatStress, &ChatStress::measure_row>(*this);
        callbacks.paint = gf::Delegate<gf::VirtualRowPaint &>::bind<ChatStress, &ChatStress::paint_row>(*this);
        callbacks.describe =
            gf::Delegate<gf::VirtualRowDescription &>::bind<ChatStress, &ChatStress::describe_row>(*this);
        (*view_).set_row_callbacks(callbacks);
        (*view_).set_estimated_row_height(row_top + header_line + text_line * 2.0 + row_bottom);
        (*view_).reset_rows(chat_history_rows);
        (*view_).set_follow_tail(true);
        (*view_).scroll_to_row(gf::VirtualRowIndex{chat_history_rows - 1U}, gf::VirtualRowAlignment::end);

        gf::on((*go_).clicked(), *this, &ChatStress::on_go);
        gf::on((*follow_).checked_changed(), *this, &ChatStress::on_follow);
        gf::on((*traffic_).checked_changed(), *this, &ChatStress::on_traffic);
        gf::on((*send_).clicked(), *this, &ChatStress::on_send);
        gf::on((*view_).scrolled(), *this, &ChatStress::on_scrolled);
        show_statistics();
    }

    // Makes the traffic timer, which needs the window.
    void attach(gf::Window &window) {
        traffic_timer_ = std::make_unique<gf::Timer>(window, traffic_interval);
        gf::on((*traffic_timer_).tick(), *this, &ChatStress::on_traffic_tick);
    }

  protected:
    void on_dispose() noexcept override {
        if (traffic_timer_)
            (*traffic_timer_).stop();
        if (view_)
            (*view_).set_row_callbacks(gf::VirtualRowsCallbacks{});
        gf::Panel::on_dispose();
    }

  private:
    void build_sidebar(double height) {
        std::shared_ptr<gf::Panel> sidebar = gf::make_control<gf::Panel>(gf::StableId("chat.sidebar"));
        (*sidebar).anchor = gf::AnchorStyles::top | gf::AnchorStyles::bottom | gf::AnchorStyles::left;
        (*sidebar).back_color = stxlib::Optional<gf::Color>::of(gf::Color::rgba(243, 242, 241));
        add_at(*this, sidebar, gf::Rect{0.0, 0.0, sidebar_width, height});
        add_at(*sidebar, make_label("chat.workspace", "Line 2 engineering", 13.0, 700), gf::Rect{16.0, 14.0, 208.0, 20.0});
        add_at(*sidebar, make_label("chat.workspace.note", "Mockup: nothing is sent", 11.0), gf::Rect{16.0, 36.0, 208.0, 18.0});
        std::shared_ptr<gf::ListView> channels = gf::make_control<gf::ListView>(gf::StableId("chat.channels"));
        (*channels).accessible_name = "Channels";
        (*channels).view = gf::ListViewView::details;
        (*channels).full_row_select = true;
        (*channels).set_columns({gf::ListViewColumn{"channel", "Channel", 130.0, gf::ListViewAlignment::left},
                                 gf::ListViewColumn{"messages", "Messages", 76.0, gf::ListViewAlignment::right}});
        std::vector<gf::ListViewItem> rows;
        const std::array<std::pair<std::string_view, std::string_view>, 6> listed{{
            {"# general", "10,000,000"},
            {"# design", "48,210"},
            {"# releases", "1,902"},
            {"# ci-alerts", "731,554"},
            {"# random", "88,017"},
            {"Ada Whitby", "412"},
        }};
        for (std::size_t index = 0U; index < listed.size(); ++index) {
            gf::ListViewItem row{};
            row.stable_id = "channel." + std::to_string(index);
            row.text = std::string(listed[index].first);
            row.sub_items = {std::string(listed[index].second)};
            rows.push_back(std::move(row));
        }
        (*channels).set_items(std::move(rows));
        (*channels).anchor = gf::AnchorStyles::top | gf::AnchorStyles::bottom | gf::AnchorStyles::left;
        add_at(*sidebar, channels, gf::Rect{12.0, 64.0, sidebar_width - 24.0, height - 80.0});
    }

    [[nodiscard]] std::size_t row_total() const noexcept { return chat_history_rows + posts_.size(); }

    // The row's author, time and text.
    void message_at(std::size_t row, std::size_t &author, std::string &when, std::string &text) const {
        if (row < chat_history_rows) {
            ChatMessage message = chat_message(row);
            author = message.author;
            when = when_text(message.seconds_before_end);
            text = std::move(message.text);
            return;
        }
        const ChatPost &post = posts_[row - chat_history_rows];
        author = post.author;
        when = "Now";
        text = post.text;
    }

    // Characters per line at `width`, from the body font's mean advance
    // (measured once).
    [[nodiscard]] std::size_t columns_at(double width) {
        if (!(character_width_ > 0.0)) {
            constexpr std::string_view sample = "the quick brown fox jumps over a lazy dog";
            const double measured = (*view_).measure_text_extent_utf8(sample, body_font()).logical_size.width;
            character_width_ = measured > 0.0 ? measured / static_cast<double>(sample.size()) : 7.0;
        }
        const double usable = std::max(40.0, width - text_left - text_right);
        return static_cast<std::size_t>(usable / character_width_);
    }

    static gf::FontSpec body_font() { return drawn_font(gf::FontRole::control, body_size); }

    void measure_row(gf::VirtualRowMeasure &measure) {
        std::size_t author = 0U;
        message_at(measure.row.value, author, when_, text_);
        wrap_chat_text(text_, columns_at(measure.width), lines_);
        measure.height = row_top + header_line + text_line * static_cast<double>(lines_.size()) + row_bottom;
    }

    void paint_row(gf::VirtualRowPaint &row) {
        if (row.painter == nullptr)
            return;
        gf::Painter &painter = *row.painter;
        std::size_t author = 0U;
        message_at(row.row.value, author, when_, text_);
        wrap_chat_text(text_, columns_at(row.bounds.width), lines_);
        const gf::Rect bounds = row.bounds;
        // The avatar: a disc in the author's colour with the initials.
        const gf::Rect disc{bounds.x + 14.0, bounds.y + row_top + 2.0, avatar_size, avatar_size};
        const gf::Color colour =
            author < avatar_colours.size() ? avatar_colours[author] : gf::Color::rgba(96, 96, 96);
        painter.fill_rounded_rect(disc, avatar_size / 2.0, colour);
        const std::string initials = chat_author_initials(author);
        const gf::FontSpec initials_font = drawn_font(gf::FontRole::control, 12.0, 700);
        const gf::Size initials_size = painter.measure_text_utf8(initials, initials_font);
        painter.draw_text_utf8(gf::Point{disc.x + (disc.width - initials_size.width) / 2.0, disc.y + 22.0}, initials,
                               initials_font, gf::Color::rgba(255, 255, 255));
        // The name and the time.
        const double left = bounds.x + text_left;
        const gf::FontSpec name_font = drawn_font(gf::FontRole::control, 13.0, 700);
        const std::string_view name = chat_author_name(author);
        painter.draw_text_utf8(gf::Point{left, bounds.y + row_top + 14.0}, name, name_font, row.foreground);
        const double name_width = painter.measure_text_utf8(name, name_font).width;
        painter.draw_text_utf8(gf::Point{left + name_width + 10.0, bounds.y + row_top + 14.0}, when_,
                               drawn_font(gf::FontRole::control, 11.0), gf::Color::rgba(110, 110, 115));
        // The text, a line at a time.
        const gf::FontSpec font = body_font();
        double baseline = bounds.y + row_top + header_line + 14.0;
        const std::string_view text = text_;
        for (const ChatLine &line : lines_) {
            painter.draw_text_utf8(gf::Point{left, baseline}, text.substr(line.start, line.length), font,
                                   row.foreground);
            baseline += text_line;
        }
    }

    void describe_row(gf::VirtualRowDescription &description) {
        std::size_t author = 0U;
        message_at(description.row.value, author, when_, text_);
        description.name.assign(chat_author_name(author));
        description.name.append(", ");
        description.name.append(when_);
        description.value = text_;
    }

    void show_statistics() {
        const gf::VirtualRowsStatistics counts = (*view_).statistics();
        const std::size_t first = (*view_).first_visible_row().value + 1U;
        std::string text = "Message " + grouped(first) + " of " + grouped(row_total()) + "  ·  " +
                           grouped(counts.index_measured) + " rows measured, " + grouped(counts.rows_painted) +
                           " painted";
        if ((*view_).following_tail())
            text += "  ·  following";
        if ((*statistics_).text.read() != text)
            (*statistics_).text = std::move(text);
    }

    void append(std::size_t author, std::string text) {
        posts_.push_back(ChatPost{author, std::move(text)});
        (*view_).insert_rows(gf::VirtualRowIndex{row_total() - 1U}, 1U);
        show_statistics();
    }

    void on_go(gf::ButtonBase &button) {
        static_cast<void>(button);
        const double wanted = std::clamp(std::round((*jump_).value.read()), 1.0, static_cast<double>(row_total()));
        const gf::VirtualRowIndex row{static_cast<std::size_t>(wanted) - 1U};
        if ((*follow_).checked.read())
            (*follow_).checked = false;
        (*view_).set_follow_tail(false);
        (*view_).scroll_to_row(row, gf::VirtualRowAlignment::center);
        (*view_).set_selected_row(stxlib::Optional<gf::VirtualRowIndex>::of(row));
        show_statistics();
    }

    void on_follow(bool checked) {
        if (syncing_)
            return;
        (*view_).set_follow_tail(checked);
        if (checked)
            (*view_).scroll_to_row(gf::VirtualRowIndex{row_total() - 1U}, gf::VirtualRowAlignment::end);
        show_statistics();
    }

    void on_traffic(bool checked) {
        if (!traffic_timer_)
            return;
        if (checked)
            (*traffic_timer_).start();
        else
            (*traffic_timer_).stop();
    }

    void on_traffic_tick() {
        ++incoming_;
        ChatMessage message = chat_message(static_cast<std::size_t>(mix(incoming_) % chat_history_rows));
        append(message.author, std::move(message.text));
    }

    void on_send(gf::ButtonBase &button) {
        static_cast<void>(button);
        std::string text = (*draft_).text.read();
        if (text.empty())
            return;
        (*draft_).text = std::string();
        append(cast.size(), std::move(text));
    }

    void on_scrolled(const gf::VirtualRowScroll &scroll) {
        if ((*follow_).checked.read() != scroll.following_tail) {
            syncing_ = true;
            (*follow_).checked = scroll.following_tail;
            syncing_ = false;
        }
        show_statistics();
    }

    std::shared_ptr<gf::Label> statistics_{};
    std::shared_ptr<gf::NumericUpDown> jump_{};
    std::shared_ptr<gf::Button> go_{};
    std::shared_ptr<gf::CheckBox> follow_{};
    std::shared_ptr<gf::CheckBox> traffic_{};
    std::shared_ptr<gf::VirtualRowsView> view_{};
    std::shared_ptr<gf::TextBox> draft_{};
    std::shared_ptr<gf::Button> send_{};
    std::unique_ptr<gf::Timer> traffic_timer_{};
    std::vector<ChatPost> posts_{};
    // The callbacks' scratch, kept so a row costs no allocation once warm.
    std::vector<ChatLine> lines_{};
    std::string text_{};
    std::string when_{};
    double character_width_{};
    std::uint64_t incoming_{};
    bool syncing_{};
};

} // namespace

std::shared_ptr<gf::Control> show_chat_stress(const InterfacePlace &place) {
    std::shared_ptr<ChatStress> root = gf::make_control<ChatStress>(gf::StableId("chat.root"));
    (*root).build();
    (*root).attach(place.window);
    return root;
}

std::unique_ptr<gf::Window> make_chat_stress() {
    std::shared_ptr<ChatStress> root = gf::make_control<ChatStress>(gf::StableId("chat.root"));
    (*root).build();
    std::unique_ptr<gf::Window> window = std::make_unique<gf::Window>(root, chat_stress_size);
    (*root).attach(*window);
    (*window).perform_layout();
    return window;
}

} // namespace pocket_reference::exhibits
