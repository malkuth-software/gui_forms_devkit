#include "interfaces.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace gui_forms::gui_host::vst3 {
namespace {

constexpr std::uint32_t replacement = 0xFFFDU;

[[nodiscard]] bool leads(std::uint32_t unit) noexcept { return unit >= 0xD800U && unit < 0xDC00U; }
[[nodiscard]] bool trails(std::uint32_t unit) noexcept { return unit >= 0xDC00U && unit < 0xE000U; }

void append_character(std::string& text, std::uint32_t character) {
    if (character < 0x80U) {
        text.push_back(static_cast<char>(character));
        return;
    }
    if (character < 0x800U) {
        text.push_back(static_cast<char>(0xC0U | (character >> 6U)));
        text.push_back(static_cast<char>(0x80U | (character & 0x3FU)));
        return;
    }
    if (character < 0x10000U) {
        text.push_back(static_cast<char>(0xE0U | (character >> 12U)));
    } else {
        text.push_back(static_cast<char>(0xF0U | (character >> 18U)));
        text.push_back(static_cast<char>(0x80U | ((character >> 12U) & 0x3FU)));
    }
    text.push_back(static_cast<char>(0x80U | ((character >> 6U) & 0x3FU)));
    text.push_back(static_cast<char>(0x80U | (character & 0x3FU)));
}

// The order in which an id's bytes are read as text. Windows keeps the first
// eight as a GUID does, in the machine's order.
#if COM_COMPATIBLE
constexpr std::array<std::size_t, id_bytes> text_order{3, 2, 1, 0, 5, 4, 7, 6, 8, 9, 10, 11, 12, 13, 14, 15};
#else
constexpr std::array<std::size_t, id_bytes> text_order{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
#endif

} // namespace

std::string text_of(std::span<const char16_t> field) {
    std::string text{};
    std::size_t index = 0U;
    while (index < field.size() && field[index] != u'\0') {
        const std::uint32_t unit = field[index];
        ++index;
        if (leads(unit) && index < field.size() && trails(field[index])) {
            const std::uint32_t low = field[index];
            ++index;
            append_character(text, 0x10000U + ((unit - 0xD800U) << 10U) + (low - 0xDC00U));
        } else {
            append_character(text, leads(unit) || trails(unit) ? replacement : unit);
        }
    }
    return text;
}

std::string id_text(std::span<const char, id_bytes> id) {
    constexpr std::string_view digits = "0123456789ABCDEF";
    std::string text{};
    for (const std::size_t place : text_order) {
        const unsigned int byte = static_cast<unsigned char>(id[place]);
        text.push_back(digits[byte >> 4U]);
        text.push_back(digits[byte & 0x0FU]);
    }
    return text;
}

} // namespace gui_forms::gui_host::vst3
