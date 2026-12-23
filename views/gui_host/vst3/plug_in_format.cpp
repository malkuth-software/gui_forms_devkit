#include "plug_in_format.hpp"

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "interfaces.hpp"
#include "module.hpp"
#include "native_module.hpp"
#include "plug_in.hpp"
#include "standard_mark.hpp"

namespace gui_forms::gui_host::vst3 {
namespace {

constexpr std::string_view format_id = "VST3";
constexpr std::string_view bundle_extension = ".vst3";
// How far the plug-in folders are walked.
constexpr int maximum_depth = 6;
constexpr std::size_t maximum_entries = 65536U;
constexpr std::size_t maximum_bundles = 4096U;

[[nodiscard]] std::string utf8_of(const std::filesystem::path& path) {
    const std::u8string text = path.u8string();
    return std::string(text.begin(), text.end());
}

[[nodiscard]] std::filesystem::path path_of(const std::string& utf8) {
    const std::u8string text(utf8.begin(), utf8.end());
    return std::filesystem::path(text);
}

// The bundle a picked file is in: some systems show a bundle as a folder, and
// a person then picks the file inside it. Any other path is itself.
[[nodiscard]] std::filesystem::path bundle_around(const std::filesystem::path& picked) {
    std::filesystem::path bundle = picked;
    std::filesystem::path place = picked;
    for (int step = 0; step < 4 && place.has_filename(); ++step) {
        if (place.extension() == bundle_extension) {
            bundle = place;
        }
        place = place.parent_path();
    }
    return bundle;
}

// Adds the bundles in `folder` and the folders in it to `bundles`.
void collect_bundles(const std::filesystem::path& folder, std::vector<std::filesystem::path>& bundles) {
    std::error_code error{};
    std::filesystem::recursive_directory_iterator place(
        folder,
        std::filesystem::directory_options::follow_directory_symlink |
            std::filesystem::directory_options::skip_permission_denied,
        error);
    const std::filesystem::recursive_directory_iterator end{};
    std::size_t entries = 0U;
    while (!error && place != end && entries < maximum_entries && bundles.size() < maximum_bundles) {
        const std::filesystem::path& found = (*place).path();
        const bool bundle = found.extension() == bundle_extension;
        if (bundle && std::find(bundles.begin(), bundles.end(), found) == bundles.end()) {
            bundles.push_back(found);
        }
        if (bundle || place.depth() >= maximum_depth) {
            place.disable_recursion_pending();
        }
        place.increment(error);
        ++entries;
    }
}

class Format final : public EffectFormat {
public:
    Format() = default;
    ~Format() override = default;

    [[nodiscard]] std::string_view id() const noexcept override { return format_id; }
    void begin_search() override;
    [[nodiscard]] SearchStep search_next() override;
    [[nodiscard]] std::string_view file_filter() const noexcept override;
    [[nodiscard]] Outcome add_file(const std::string& path) override;
    [[nodiscard]] std::vector<EffectDescription> effects() const override;
    [[nodiscard]] EffectCreation make(std::string_view class_id) override;

private:
    struct Found final {
        ClassId id{};
        EffectDescription description{};
        std::filesystem::path bundle{};
    };
    struct Loaded final {
        std::filesystem::path bundle{};
        std::weak_ptr<Module> module{};
    };

    // The module of `bundle`, loaded now if no effect uses it. Null when that
    // failed; `reason` then says why.
    [[nodiscard]] std::shared_ptr<Module> module_of(const std::filesystem::path& bundle, std::string& reason);
    // The module of `bundle` if it is loaded.
    [[nodiscard]] std::shared_ptr<Module> loaded_module(const std::filesystem::path& bundle) const noexcept;
    // Loads a bundle, notes the effects in it and unloads it again.
    [[nodiscard]] Outcome look_at(const std::filesystem::path& bundle, bool picked);

    std::vector<std::filesystem::path> waiting_{};
    std::size_t next_{};
    std::vector<Found> found_{};
    std::vector<Loaded> loaded_{};
};

void Format::begin_search() {
    waiting_.clear();
    next_ = 0U;
    for (const std::filesystem::path& folder : plug_in_folders()) {
        collect_bundles(folder, waiting_);
    }
}

SearchStep Format::search_next() {
    if (next_ >= waiting_.size()) {
        return SearchStep{.finished = true};
    }
    const std::filesystem::path& bundle = waiting_[next_];
    ++next_;
    const Outcome looked = look_at(bundle, false);
    SearchStep step{};
    step.looked_at = utf8_of(bundle.stem());
    step.problem = std::string(looked.reason());
    return step;
}

std::string_view Format::file_filter() const noexcept {
#if defined(__linux__)
    return "VST3 plug-ins|*.vst3;*.so";
#else
    return "VST3 plug-ins|*.vst3";
#endif
}

Outcome Format::add_file(const std::string& path) {
    Outcome looked = look_at(bundle_around(path_of(path)), true);
    return looked;
}

std::shared_ptr<Module> Format::loaded_module(const std::filesystem::path& bundle) const noexcept {
    for (const Loaded& loaded : loaded_) {
        if (loaded.bundle == bundle) {
            std::shared_ptr<Module> module = loaded.module.lock();
            return module;
        }
    }
    return nullptr;
}

std::shared_ptr<Module> Format::module_of(const std::filesystem::path& bundle, std::string& reason) {
    std::shared_ptr<Module> held = loaded_module(bundle);
    if (held != nullptr && (*held).given_up()) {
        reason = "This plug-in crashed or stopped answering. Restart the program to use it again.";
        return nullptr;
    }
    if (held != nullptr) {
        return held;
    }
    // Before any of its code runs: only plug-ins built to the standard load.
    const Outcome marked = check_standard_mark(bundle);
    if (!marked.succeeded()) {
        reason = std::string(marked.reason());
        return nullptr;
    }
    held = std::make_shared<Module>();
    const Outcome opened = (*held).open(bundle);
    if (!opened.succeeded()) {
        reason = std::string(opened.reason());
        return nullptr;
    }
    for (Loaded& loaded : loaded_) {
        if (loaded.bundle == bundle) {
            loaded.module = held;
            return held;
        }
    }
    loaded_.push_back(Loaded{.bundle = bundle, .module = held});
    return held;
}

// Of two files with the same effect the first one found is used, unless a
// person picks the other.
Outcome Format::look_at(const std::filesystem::path& bundle, bool picked) {
    std::string reason{};
    const std::shared_ptr<Module> module = module_of(bundle, reason);
    if (module == nullptr) {
        return Outcome::refused(std::move(reason));
    }
    const std::vector<ModuleClass> classes = (*module).effects();
    for (const ModuleClass& held : classes) {
        Found next{};
        next.id = held.id;
        next.description.identity =
            EffectIdentity{.format = std::string(format_id), .class_id = id_text(held.id.bytes), .name = held.name};
        next.description.vendor = held.vendor;
        next.bundle = bundle;
        Found* same = nullptr;
        for (Found& known : found_) {
            if (known.description.identity.class_id == next.description.identity.class_id) {
                same = &known;
            }
        }
        if (same == nullptr) {
            found_.push_back(std::move(next));
        } else if (picked || (*same).bundle == bundle) {
            *same = std::move(next);
        }
    }
    if (classes.empty()) {
        return Outcome::refused("It holds no audio effect that fits in this patch.");
    }
    return Outcome::done();
}

std::vector<EffectDescription> Format::effects() const {
    std::vector<EffectDescription> every{};
    for (const Found& found : found_) {
        const std::shared_ptr<Module> module = loaded_module(found.bundle);
        if (module == nullptr || !(*module).given_up()) {
            every.push_back(found.description);
        }
    }
    return every;
}

EffectCreation Format::make(std::string_view class_id) {
    for (const Found& found : found_) {
        if (found.description.identity.class_id != class_id) {
            continue;
        }
        std::string reason{};
        std::shared_ptr<Module> module = module_of(found.bundle, reason);
        if (module == nullptr) {
            return EffectCreation::refused(std::move(reason));
        }
        return PlugInEffect::make(std::move(module), found.id);
    }
    return EffectCreation::refused("This VST3 effect has not been found yet. Look for effects, or choose its file.");
}

} // namespace

std::unique_ptr<EffectFormat> make_format() { return std::make_unique<Format>(); }

} // namespace gui_forms::gui_host::vst3
