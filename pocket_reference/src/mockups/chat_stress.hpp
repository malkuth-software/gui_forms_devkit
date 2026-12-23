// SPDX-License-Identifier: MIT
#pragma once
// Mockup chat-stress: a 10,000,000-message chat timeline on
// gui_forms::VirtualRowsView. A mockup, not a program (owner, 2026-11-28):
// the channel list is fixed and nothing is sent anywhere. What is real is
// the timeline: every message is made from its row number (author, time and
// words from a hash), measured when it first comes into view with a greedy
// word wrap at the view's width, and drawn with its avatar; posting appends
// a row, and the view follows the tail while it is at the end.
//
// Behaviour: Jump to takes the timeline to any message; Follow new messages
// keeps the newest in view; Simulate incoming adds a message every 600 ms
// on a gui_forms::Timer; Send appends the composer's text. The statistics
// line follows each settled scroll and each append. Nothing is laid out
// per message beyond the view's own measuring of the rows it shows.
#include "../interfaces/interface_place.hpp"

#include <gui_forms/control/control/control.hpp>
#include <gui_forms/types/geometry/geometry.hpp>
#include <gui_forms/window/window.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace pocket_reference::exhibits {

inline constexpr std::string_view chat_stress_id = "chat-stress";
inline constexpr gui_forms::Size chat_stress_size{1080.0, 740.0};
inline constexpr std::size_t chat_history_rows = 10'000'000U;

// One generated message: its author (an index into the cast), the seconds
// before the newest history message it was sent, and its text.
struct ChatMessage final {
    std::size_t author{};
    std::uint64_t seconds_before_end{};
    std::string text{};
};

// The history message at `row` (0 is the oldest), the same on every call.
[[nodiscard]] ChatMessage chat_message(std::size_t row);
// The cast's names ("Ada Whitby") and their initials ("AW").
[[nodiscard]] std::string_view chat_author_name(std::size_t author) noexcept;
[[nodiscard]] std::string chat_author_initials(std::size_t author);
// The wrapped lines of `text` at `columns` characters per line: each a
// (start, length) span of the text, words kept whole unless a word alone
// is longer than a line.
struct ChatLine final {
    std::size_t start{};
    std::size_t length{};
};
void wrap_chat_text(std::string_view text, std::size_t columns, std::vector<ChatLine> &lines);

// The mockup's control tree for `place`, its timer on the place's window.
[[nodiscard]] std::shared_ptr<gui_forms::Control> show_chat_stress(const InterfacePlace &place);
// The mockup's window, laid out at its size, its timer attached.
[[nodiscard]] std::unique_ptr<gui_forms::Window> make_chat_stress();

} // namespace pocket_reference::exhibits
