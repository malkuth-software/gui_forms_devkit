#include "standard_mark.hpp"

#include <stxlib/json.hpp>
#include <stxlib/text.hpp>
#include <stxlib/text_view.hpp>

#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace gui_forms::gui_host::vst3 {
namespace {

// A description larger than this is not one.
constexpr std::uintmax_t maximum_description_bytes = 1024U * 1024U;
// What every version of the mark starts with.
constexpr std::string_view mark_family = "GUI.Forms ";
// The VST3 category of an audio effect's processor.
constexpr std::string_view effect_category = "Audio Module Class";

[[nodiscard]] std::string quoted(std::string_view name) {
    std::string text("\xE2\x80\x9C");
    text.append(name);
    text.append("\xE2\x80\x9D");
    return text;
}

[[nodiscard]] Outcome ordinary(std::string_view name) {
    return Outcome::refused(quoted(name) +
                            " can't be used in GUI Host. GUI Host plays only effects made for it with the GUI.Forms "
                            "plug-in kit, so that you, and any assistant you allow, can see and control everything "
                            "they do. This one is an ordinary VST3 effect. It will keep working in your other music "
                            "programs. Nothing of it was loaded.");
}

[[nodiscard]] Outcome damaged(std::string_view name) {
    return Outcome::refused(quoted(name) +
                            " can't be used in GUI Host: its description can't be read, so it was left alone. "
                            "Nothing of it was loaded.");
}

[[nodiscard]] Outcome other_version(std::string_view name) {
    return Outcome::refused(quoted(name) +
                            " was made for another version of GUI Host. Its maker may have an update. Nothing of it "
                            "was loaded.");
}

[[nodiscard]] std::string_view view_of(const stxlib::TextView text) noexcept {
    const std::string_view view(text.data(), text.count());
    return view;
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

Outcome check_standard_mark(const std::filesystem::path& bundle) {
    const std::u8string stem = bundle.stem().u8string();
    const std::string fallback(stem.begin(), stem.end());
    const Description description = read_description(bundle);
    if (description.state == DescriptionState::absent) {
        // A bundle of an older SDK, or one made without the kit.
        return ordinary(fallback);
    }
    if (description.state == DescriptionState::unreadable) {
        return damaged(fallback);
    }
    const stxlib::OperationResult<stxlib::TextView> text =
        stxlib::validate_utf8(description.bytes.data(), description.bytes.size());
    if (!text.succeeded()) {
        return damaged(fallback);
    }
    const stxlib::JsonReadResult result = stxlib::JsonDocument::read(*text.value());
    const stxlib::JsonDocument* const document = result.document();
    if (document == nullptr) {
        return damaged(fallback);
    }
    const stxlib::JsonRef root = (*document).root();
    const stxlib::Optional<stxlib::TextView> named = (*document).member_text(root, "Name");
    const std::string name = named.present() && !(*named.value()).empty() ? std::string(view_of(*named.value()))
                                                                         : fallback;
    const stxlib::Optional<stxlib::JsonRef> classes = (*document).member(root, "Classes");
    if (!classes.present() || !(*document).is(*classes.value(), stxlib::JsonKind::array)) {
        return damaged(name);
    }
    bool effects = false;
    bool every_marked = true;
    bool another_version = false;
    for (stxlib::Optional<stxlib::JsonRef> held = (*document).first_child(*classes.value()); held.present();
         held = (*document).next_sibling(*held.value())) {
        const stxlib::Optional<stxlib::TextView> category = (*document).member_text(*held.value(), "Category");
        if (!category.present() || view_of(*category.value()) != effect_category) {
            continue;
        }
        effects = true;
        bool marked = false;
        const stxlib::Optional<stxlib::JsonRef> kinds = (*document).member(*held.value(), "Sub Categories");
        if (kinds.present()) {
            for (stxlib::Optional<stxlib::JsonRef> kind = (*document).first_child(*kinds.value()); kind.present();
                 kind = (*document).next_sibling(*kind.value())) {
                const stxlib::Optional<stxlib::TextView> word = (*document).text(*kind.value());
                if (!word.present()) {
                    continue;
                }
                const std::string_view seen = view_of(*word.value());
                if (seen == standard_mark) {
                    marked = true;
                } else if (seen.starts_with(mark_family)) {
                    another_version = true;
                }
            }
        }
        every_marked = every_marked && marked;
    }
    if (!effects) {
        return Outcome::refused(quoted(name) + " holds no audio effect that fits in this patch. Nothing of it was "
                                               "loaded.");
    }
    if (every_marked) {
        return Outcome::done();
    }
    if (another_version) {
        return other_version(name);
    }
    return ordinary(name);
}

} // namespace gui_forms::gui_host::vst3
