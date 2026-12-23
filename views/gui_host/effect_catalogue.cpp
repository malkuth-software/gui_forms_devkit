#include "effect.hpp"

#include "built_in_format.hpp"
#include "vst3/plug_in_format.hpp"

#include <array>
#include <charconv>
#include <cstddef>
#include <memory>
#include <system_error>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace gui_forms::gui_host {

std::string outside_text(std::string_view text) {
    std::string clean{};
    for (const char byte : text) {
        const unsigned char code = static_cast<unsigned char>(byte);
        clean.push_back(code < 0x20U || code == 0x7FU ? ' ' : byte);
    }
    if (clean.size() <= maximum_outside_text_bytes) {
        return clean;
    }
    std::size_t cut = maximum_outside_text_bytes;
    while (cut > 0U && (static_cast<unsigned char>(clean[cut]) & 0xC0U) == 0x80U) {
        --cut;
    }
    clean.resize(cut);
    clean.append("\xE2\x80\xA6");
    return clean;
}

std::string value_text(double value) {
    std::array<char, 64> digits{};
    const std::to_chars_result written =
        std::to_chars(digits.data(), digits.data() + digits.size(), value, std::chars_format::fixed, 3);
    if (written.ec != std::errc{}) {
        return "?";
    }
    std::string text(digits.data(), written.ptr);
    while (text.ends_with('0')) {
        text.pop_back();
    }
    if (text.ends_with('.')) {
        text.pop_back();
    }
    if (text == "-0") {
        text = "0";
    }
    return text;
}

EffectCreation::EffectCreation(std::variant<std::shared_ptr<Effect>, std::string> state) : state_(std::move(state)) {}

EffectCreation EffectCreation::made(std::shared_ptr<Effect> effect) {
    if (effect == nullptr) {
        return refused("The effect could not be made.");
    }
    return EffectCreation(std::variant<std::shared_ptr<Effect>, std::string>(std::move(effect)));
}

EffectCreation EffectCreation::refused(std::string reason) {
    return EffectCreation(std::variant<std::shared_ptr<Effect>, std::string>(std::move(reason)));
}

std::shared_ptr<Effect> EffectCreation::effect() const noexcept {
    const std::shared_ptr<Effect>* const made = std::get_if<std::shared_ptr<Effect>>(&state_);
    if (made == nullptr) {
        return nullptr;
    }
    std::shared_ptr<Effect> shared = *made;
    return shared;
}

std::string_view EffectCreation::reason() const& noexcept {
    const std::string* const why = std::get_if<std::string>(&state_);
    if (why == nullptr) {
        return std::string_view{};
    }
    const std::string_view text(*why);
    return text;
}

void EffectCatalogue::add(std::unique_ptr<EffectFormat> format) {
    if (format != nullptr) {
        formats_.push_back(std::move(format));
    }
}

void EffectCatalogue::begin_search() {
    for (const std::unique_ptr<EffectFormat>& format : formats_) {
        (*format).begin_search();
    }
    searching_ = 0U;
    looked_ = 0U;
    refused_.fill(0U);
    searched_ = false;
}

SearchStep EffectCatalogue::search_next() {
    while (searching_ < formats_.size()) {
        SearchStep step = (*formats_[searching_]).search_next();
        if (!step.finished) {
            note(step.look);
            ++looked_;
            ++refused_[static_cast<std::size_t>(step.look.refused)];
            return step;
        }
        ++searching_;
    }
    searched_ = true;
    return SearchStep{.finished = true};
}

namespace {

static_assert(static_cast<std::size_t>(RefusalKind::not_a_plug_in) + 1U == 7U, "refused_ has one count per kind");

// "1 is an ordinary VST3 effect, which keeps working in your other music
// programs", and the like.
[[nodiscard]] std::string refused_part(RefusalKind kind, std::size_t count) {
    const bool one = count == 1U;
    std::string part = std::to_string(count) + " ";
    switch (kind) {
    case RefusalKind::ordinary:
        part += one ? "is an ordinary VST3 effect, which keeps" : "are ordinary VST3 effects, which keep";
        part += " working in your other music programs";
        break;
    case RefusalKind::not_yet:
        part += one ? "was" : "were";
        part += " made for GUI Host, which cannot open plug-ins yet";
        break;
    case RefusalKind::other_version:
        part += one ? "was" : "were";
        part += " made for another version of GUI Host";
        break;
    case RefusalKind::damaged:
        part += one ? "has a description that can't be read" : "have descriptions that can't be read";
        break;
    case RefusalKind::no_effect: part += one ? "holds no audio effect" : "hold no audio effect"; break;
    case RefusalKind::not_a_plug_in:
    case RefusalKind::none: part += one ? "is not a plug-in" : "are not plug-ins"; break;
    }
    return part;
}

} // namespace

std::string EffectCatalogue::search_summary() const {
    if (!searched_) {
        return std::string{};
    }
    if (looked_ == 0U) {
        return "No plug-ins were found in this system's plug-in folders.";
    }
    const std::size_t offered = refused_[static_cast<std::size_t>(RefusalKind::none)];
    const std::size_t refused = looked_ - offered;
    std::string summary = "Looked at " + std::to_string(looked_) + (looked_ == 1U ? " plug-in" : " plug-ins");
    if (refused == 0U) {
        return summary + ", and every one has effects to add.";
    }
    summary += refused == looked_ ? (looked_ == 1U ? ", and it can't be used here: " : ", and none can be used here: ")
                                  : "; " + std::to_string(refused) + " can't be used here: ";
    std::vector<std::string> parts{};
    for (std::size_t kind = 1U; kind < refused_.size(); ++kind) {
        if (refused_[kind] > 0U) {
            parts.push_back(refused_part(static_cast<RefusalKind>(kind), refused_[kind]));
        }
    }
    for (std::size_t index = 0U; index < parts.size(); ++index) {
        if (index > 0U) {
            summary += index + 1U == parts.size() ? " and " : ", ";
        }
        summary += parts[index];
    }
    summary += refused == 1U ? "; nothing of it was loaded." : "; nothing of them was loaded.";
    return summary;
}

std::string EffectCatalogue::file_filter() const {
    std::string filter{};
    for (const std::unique_ptr<EffectFormat>& format : formats_) {
        const std::string_view own = (*format).file_filter();
        if (own.empty()) {
            continue;
        }
        if (!filter.empty()) {
            filter.push_back('|');
        }
        filter.append(own);
    }
    return filter;
}

Look EffectCatalogue::add_file(const std::string& path) {
    Look last{.looked_at = path,
              .refused = RefusalKind::not_a_plug_in,
              .problem = "That file is not a plug-in GUI Host knows."};
    for (const std::unique_ptr<EffectFormat>& format : formats_) {
        last = (*format).add_file(path);
        if (last.refused != RefusalKind::not_a_plug_in) {
            break;
        }
    }
    note(last);
    return last;
}

// A look that offers effects takes a refusal back.
void EffectCatalogue::note(const Look& look) {
    std::vector<EffectRefusal>::iterator same = refusals_.begin();
    while (same != refusals_.end() && (*same).looked_at != look.looked_at) {
        ++same;
    }
    if (same != refusals_.end()) {
        refusals_.erase(same);
    }
    if (look.refused == RefusalKind::none) {
        return;
    }
    if (refusals_.size() >= maximum_effect_refusals) {
        refusals_.erase(refusals_.begin());
    }
    refusals_.push_back(EffectRefusal{.looked_at = look.looked_at, .kind = look.refused, .reason = look.problem});
}

std::vector<EffectDescription> EffectCatalogue::effects() const {
    std::vector<EffectDescription> every{};
    for (const std::unique_ptr<EffectFormat>& format : formats_) {
        std::vector<EffectDescription> found = (*format).effects();
        for (EffectDescription& description : found) {
            every.push_back(std::move(description));
        }
    }
    return every;
}

EffectCreation EffectCatalogue::make(const EffectIdentity& identity) const {
    for (const std::unique_ptr<EffectFormat>& format : formats_) {
        if ((*format).id() == identity.format) {
            EffectCreation made = (*format).make(identity.class_id);
            return made;
        }
    }
    return EffectCreation::refused("This build has no " + identity.format + " effects.");
}

EffectCatalogue built_in_effects() {
    EffectCatalogue catalogue{};
    // First, so a picked file's refusal is the last format's to read files.
    catalogue.add(make_built_in_format());
    catalogue.add(vst3::make_format(vst3::plug_in_folders()));
    return catalogue;
}

} // namespace gui_forms::gui_host
