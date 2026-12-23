#include "standard_mark.hpp"

#include <stx_json/json.hpp>

#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace gui_forms::gui_host::vst3 {
namespace {

// A description larger than this is not one.
constexpr std::uintmax_t maximum_description_bytes = 1024U * 1024U;
// What every version of the mark starts with.
constexpr std::string_view mark_family = "GUI.Forms ";
// The VST3 category of an audio effect's processor.
constexpr std::string_view effect_category = "Audio Module Class";

// The most bytes of a plug-in's name a sentence quotes.
constexpr std::size_t maximum_name_bytes = 64U;
// A CID: 16 bytes as 32 hexadecimal digits.
constexpr std::size_t class_id_digits = 32U;

[[nodiscard]] std::string quoted(std::string_view name) {
    std::string text("\xE2\x80\x9C");
    text.append(name);
    text.append("\xE2\x80\x9D");
    return text;
}

// A name from a file, fit to quote: control characters become spaces, and
// a long one is cut at a character's start and ends in an ellipsis.
[[nodiscard]] std::string clean_name(std::string_view name) {
    std::string clean{};
    for (const char byte : name) {
        const unsigned char code = static_cast<unsigned char>(byte);
        clean.push_back(code < 0x20U || code == 0x7FU ? ' ' : byte);
    }
    if (clean.size() <= maximum_name_bytes) {
        return clean;
    }
    std::size_t cut = maximum_name_bytes;
    while (cut > 0U && (static_cast<unsigned char>(clean[cut]) & 0xC0U) == 0x80U) {
        --cut;
    }
    clean.resize(cut);
    clean.append("\xE2\x80\xA6");
    return clean;
}

[[nodiscard]] MarkCheck refusal(RefusalKind kind, std::string name) {
    MarkCheck check{};
    check.refused = kind;
    check.name = std::move(name);
    const std::string who = quoted(check.name);
    switch (kind) {
    case RefusalKind::ordinary:
        check.sentence = who + " can't be used in GUI Host. GUI Host plays only effects made for it with the "
                               "GUI.Forms plug-in kit, so that you, and any assistant you allow, can see and control "
                               "everything they do. This one is an ordinary VST3 effect. It will keep working in "
                               "your other music programs.";
        break;
    case RefusalKind::not_yet:
        check.sentence = who + " was made for GUI Host, but this version of GUI Host cannot open plug-ins yet.";
        break;
    case RefusalKind::other_version:
        check.sentence = who + " was made for another version of GUI Host. Its maker may have an update.";
        break;
    case RefusalKind::no_effect:
        check.sentence = who + " holds no audio effect that fits in this patch.";
        break;
    case RefusalKind::damaged:
    case RefusalKind::not_a_plug_in:
    case RefusalKind::none: check.sentence = who + " can't be used in GUI Host: its description can't be read."; break;
    }
    check.sentence.append(" Nothing of it was loaded.");
    return check;
}

[[nodiscard]] bool class_id_text(std::string_view text) noexcept {
    if (text.size() != class_id_digits) {
        return false;
    }
    for (const char digit : text) {
        const bool hex = (digit >= '0' && digit <= '9') || (digit >= 'A' && digit <= 'F') ||
                         (digit >= 'a' && digit <= 'f');
        if (!hex) {
            return false;
        }
    }
    return true;
}

// A member's text, or empty.
[[nodiscard]] std::string_view text_of(const stx_json::Document& document, stx_json::ValueRef object,
                                       std::string_view name) noexcept {
    const std::optional<stx_json::ValueRef> value = document.member(object, name);
    const std::optional<std::string_view> text = value.has_value() ? document.string(*value) : std::nullopt;
    return text.value_or(std::string_view{});
}

enum class DescriptionState : std::uint8_t {
    absent,
    unreadable,
    read,
};

struct Description final {
    DescriptionState state{DescriptionState::absent};
    std::string bytes{};
};

[[nodiscard]] Description read_description(const std::filesystem::path& bundle) {
    Description description{};
    try {
        const std::filesystem::path file = bundle / "Contents" / "Resources" / "moduleinfo.json";
        std::error_code error{};
        if (!std::filesystem::is_regular_file(file, error)) {
            return description;
        }
        description.state = DescriptionState::unreadable;
        const std::uintmax_t size = std::filesystem::file_size(file, error);
        if (error || size > maximum_description_bytes) {
            return description;
        }
        std::ifstream stream(file, std::ios::binary);
        if (!stream) {
            return description;
        }
        std::string bytes(static_cast<std::size_t>(size), '\0');
        stream.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        if (static_cast<std::size_t>(stream.gcount()) != bytes.size()) {
            return description;
        }
        description.bytes = std::move(bytes);
        description.state = DescriptionState::read;
    } catch (const std::exception&) {
        description.state = DescriptionState::unreadable;
    }
    return description;
}

} // namespace

MarkCheck check_standard_mark(const std::filesystem::path& bundle) {
    const std::u8string stem = bundle.stem().u8string();
    const std::string fallback = clean_name(std::string(stem.begin(), stem.end()));
    const Description description = read_description(bundle);
    if (description.state == DescriptionState::absent) {
        // A bundle of an older SDK, or one made without the kit.
        return refusal(RefusalKind::ordinary, fallback);
    }
    if (description.state == DescriptionState::unreadable) {
        return refusal(RefusalKind::damaged, fallback);
    }
    const stx_json::ReadResult result = stx_json::read(description.bytes);
    const stx_json::Document* const document = result.document();
    if (document == nullptr) {
        return refusal(RefusalKind::damaged, fallback);
    }
    const stx_json::ValueRef root = (*document).root();
    const std::string_view named = text_of(*document, root, "Name");
    const std::string name = named.empty() ? fallback : clean_name(named);
    const std::optional<stx_json::ValueRef> classes = (*document).member(root, "Classes");
    if (!classes.has_value() || !(*document).is(*classes, stx_json::Kind::array)) {
        return refusal(RefusalKind::damaged, name);
    }
    bool effects = false;
    bool another_version = false;
    std::vector<std::string> marked{};
    for (std::optional<stx_json::ValueRef> held = (*document).first(*classes); held.has_value();
         held = (*document).next(*held)) {
        if (text_of(*document, *held, "Category") != effect_category) {
            continue;
        }
        effects = true;
        bool mark = false;
        const std::optional<stx_json::ValueRef> kinds = (*document).member(*held, "Sub Categories");
        for (std::optional<stx_json::ValueRef> kind = kinds.has_value() ? (*document).first(*kinds) : std::nullopt;
             kind.has_value(); kind = (*document).next(*kind)) {
            const std::string_view seen = (*document).string(*kind).value_or(std::string_view{});
            if (seen == standard_mark) {
                mark = true;
            } else if (seen.starts_with(mark_family)) {
                another_version = true;
            }
        }
        const std::string_view id = text_of(*document, *held, "CID");
        if (mark && !class_id_text(id)) {
            // A class that claims the mark must name itself.
            return refusal(RefusalKind::damaged, name);
        }
        if (mark) {
            marked.emplace_back(id);
        }
    }
    if (!effects) {
        return refusal(RefusalKind::no_effect, name);
    }
    if (!marked.empty()) {
        // The port is not asked for yet, so nothing is opened (DESIGN.md,
        // section 3, step 2).
        MarkCheck check = refusal(RefusalKind::not_yet, name);
        check.class_ids = std::move(marked);
        return check;
    }
    return refusal(another_version ? RefusalKind::other_version : RefusalKind::ordinary, name);
}

} // namespace gui_forms::gui_host::vst3
