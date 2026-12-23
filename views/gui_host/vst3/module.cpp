#include "module.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace gui_forms::gui_host::vst3 {
namespace {

using Steinberg::int32;
using Steinberg::kResultOk;

// More classes than any plug-in file has; what comes after is not looked at.
constexpr int32 maximum_classes = 1024;

// Whether `list`, words between bars, has `word`: "Fx|Delay" has "Fx".
[[nodiscard]] bool has_word(std::string_view list, std::string_view word) noexcept {
    std::string_view rest = list;
    while (!rest.empty()) {
        const std::size_t bar = rest.find('|');
        if (rest.substr(0U, bar) == word) {
            return true;
        }
        rest = bar == std::string_view::npos ? std::string_view{} : rest.substr(bar + 1U);
    }
    return false;
}

// Whether what a class says it is can be played in this patch. Its buses
// decide in the end; a class that says nothing is offered.
[[nodiscard]] bool plays_here(std::string_view kinds) noexcept {
    if (has_word(kinds, "OnlyARA") || has_word(kinds, "OnlyOfflineProcess")) {
        return false;
    }
    const bool instrument = has_word(kinds, "Instrument") && !has_word(kinds, "Fx");
    return !instrument;
}

// One class in the newest form the factory answers in; empty when it is not
// an effect for this patch.
[[nodiscard]] std::optional<ModuleClass> read_class(Steinberg::IPluginFactory& factory,
                                                    const Held<Steinberg::IPluginFactory2>& second,
                                                    const Held<Steinberg::IPluginFactory3>& third, int32 index) {
    ModuleClass found{};
    std::string category{};
    std::string kinds{};
    Steinberg::PClassInfoW wide{};
    Steinberg::PClassInfo2 named{};
    Steinberg::PClassInfo plain{};
    if (third.present() && (*third).getClassInfoUnicode(index, &wide) == kResultOk) {
        std::copy(std::begin(wide.cid), std::end(wide.cid), std::begin(found.id.bytes));
        found.name = text_of(std::span<const char16_t>(wide.name));
        found.vendor = text_of(std::span<const char16_t>(wide.vendor));
        category = text_of(std::span<const char>(wide.category));
        kinds = text_of(std::span<const char>(wide.subCategories));
    } else if (second.present() && (*second).getClassInfo2(index, &named) == kResultOk) {
        std::copy(std::begin(named.cid), std::end(named.cid), std::begin(found.id.bytes));
        found.name = text_of(std::span<const char>(named.name));
        found.vendor = text_of(std::span<const char>(named.vendor));
        category = text_of(std::span<const char>(named.category));
        kinds = text_of(std::span<const char>(named.subCategories));
    } else if (factory.getClassInfo(index, &plain) == kResultOk) {
        std::copy(std::begin(plain.cid), std::end(plain.cid), std::begin(found.id.bytes));
        found.name = text_of(std::span<const char>(plain.name));
        category = text_of(std::span<const char>(plain.category));
    }
    if (category != kVstAudioEffectClass || !plays_here(kinds)) {
        return std::nullopt;
    }
    return found;
}

} // namespace

Module::~Module() {
    static_cast<void>(factory_.let_go());
    native_.close();
}

Outcome Module::open(const std::filesystem::path& bundle) {
    Outcome opened = native_.open(bundle);
    if (!opened.succeeded()) {
        return opened;
    }
    const GetFactoryProc get_factory = reinterpret_cast<GetFactoryProc>(native_.find("GetPluginFactory"));
    if (get_factory != nullptr) {
        factory_ = Held<Steinberg::IPluginFactory>::adopt(get_factory());
    }
    if (!factory_.present()) {
        native_.close();
        return Outcome::refused("It is not a VST3 plug-in: it offers nothing to make.");
    }
    const Held<Steinberg::IPluginFactory3> third =
        interface_of<Steinberg::IPluginFactory3>(*factory_, Steinberg::IPluginFactory3_iid);
    if (third.present()) {
        // A factory that has no use for the context may say so.
        static_cast<void>((*third).setHostContext(&context_));
    }
    return Outcome::done();
}

std::vector<ModuleClass> Module::effects() const {
    std::vector<ModuleClass> found{};
    if (given_up_ || !factory_.present()) {
        return found;
    }
    const Held<Steinberg::IPluginFactory2> second =
        interface_of<Steinberg::IPluginFactory2>(*factory_, Steinberg::IPluginFactory2_iid);
    const Held<Steinberg::IPluginFactory3> third =
        interface_of<Steinberg::IPluginFactory3>(*factory_, Steinberg::IPluginFactory3_iid);
    const int32 count = std::min((*factory_).countClasses(), maximum_classes);
    for (int32 index = 0; index < count; ++index) {
        std::optional<ModuleClass> next = read_class(*factory_, second, third, index);
        if (next.has_value()) {
            found.push_back(std::move(*next));
        }
    }
    return found;
}

} // namespace gui_forms::gui_host::vst3
