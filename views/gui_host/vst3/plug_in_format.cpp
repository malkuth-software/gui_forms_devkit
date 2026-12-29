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

[[nodiscard]] Look look_of(const std::filesystem::path& bundle) {
    const MarkCheck check = check_standard_mark(bundle);
    Look look{};
    look.looked_at = utf8_of(bundle);
    look.refused = check.refused;
    look.problem = check.sentence;
    return look;
}

class Format final : public EffectFormat {
public:
    explicit Format(std::vector<std::filesystem::path> folders) : folders_(std::move(folders)) {}
    ~Format() override = default;

    [[nodiscard]] std::string_view id() const noexcept override { return format_id; }

    void begin_search() override {
        waiting_.clear();
        next_ = 0U;
        for (const std::filesystem::path& folder : folders_) {
            collect_bundles(folder, waiting_);
        }
    }

    [[nodiscard]] SearchStep search_next() override {
        if (next_ >= waiting_.size()) {
            return SearchStep{.finished = true};
        }
        const std::filesystem::path& bundle = waiting_[next_];
        ++next_;
        return SearchStep{.finished = false, .look = look_of(bundle)};
    }

    [[nodiscard]] std::string_view file_filter() const noexcept override {
#if defined(__linux__)
        return "VST3 plug-ins|*.vst3;*.so";
#else
        return "VST3 plug-ins|*.vst3";
#endif
    }

    [[nodiscard]] Look add_file(const std::string& path) override {
        const std::filesystem::path bundle = bundle_around(path_of(path));
        if (bundle.extension() != bundle_extension) {
            return Look{.looked_at = path,
                        .refused = RefusalKind::not_a_plug_in,
                        .problem = "That file is not a VST3 plug-in."};
        }
        return look_of(bundle);
    }

    // None in this version: nothing is opened.
    [[nodiscard]] std::vector<EffectDescription> effects() const override { return {}; }

    [[nodiscard]] EffectCreation make(std::string_view class_id) override {
        static_cast<void>(class_id);
        return EffectCreation::refused("This version of GUI Host cannot open VST3 plug-ins yet.");
    }

private:
    std::vector<std::filesystem::path> folders_;
    std::vector<std::filesystem::path> waiting_{};
    std::size_t next_{};
};

} // namespace

std::unique_ptr<EffectFormat> make_format(std::vector<std::filesystem::path> folders) {
    return std::make_unique<Format>(std::move(folders));
}

} // namespace gui_forms::gui_host::vst3
