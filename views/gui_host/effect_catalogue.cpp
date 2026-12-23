#include "effect.hpp"

#include "built_in_format.hpp"

#if defined(GUI_HOST_WITH_VST3)
#include "vst3/plug_in_format.hpp"
#endif

#include <array>
#include <charconv>
#include <memory>
#include <system_error>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace gui_forms::gui_host {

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
}

SearchStep EffectCatalogue::search_next() {
    while (searching_ < formats_.size()) {
        SearchStep step = (*formats_[searching_]).search_next();
        if (!step.finished) {
            note(step.looked_at, step.problem);
            return step;
        }
        ++searching_;
    }
    return SearchStep{.finished = true};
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

Outcome EffectCatalogue::add_file(const std::string& path) {
    Outcome last = Outcome::refused("This build has no effect format to read that file.");
    for (const std::unique_ptr<EffectFormat>& format : formats_) {
        last = (*format).add_file(path);
        if (last.succeeded()) {
            note(path, std::string_view{});
            return last;
        }
    }
    note(path, last.reason());
    return last;
}

// An empty reason takes a refusal back: the plug-in is offered now.
void EffectCatalogue::note(std::string looked_at, std::string_view reason) {
    std::vector<EffectRefusal>::iterator same = refusals_.begin();
    while (same != refusals_.end() && (*same).looked_at != looked_at) {
        ++same;
    }
    if (same != refusals_.end()) {
        refusals_.erase(same);
    }
    if (reason.empty()) {
        return;
    }
    if (refusals_.size() >= maximum_effect_refusals) {
        refusals_.erase(refusals_.begin());
    }
    refusals_.push_back(EffectRefusal{.looked_at = std::move(looked_at), .reason = std::string(reason)});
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
#if defined(GUI_HOST_WITH_VST3)
    catalogue.add(vst3::make_format());
#endif
    return catalogue;
}

} // namespace gui_forms::gui_host
