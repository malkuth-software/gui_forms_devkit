#include "built_in_format.hpp"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "kit/plug_in_kit.hpp"
#include "kit/trim.hpp"

namespace gui_forms::gui_host {
namespace {

namespace kit = gui_forms::plug_in_kit;

static_assert(kit::channels == bus_channels);
// The run reads the values without a lock.
static_assert(std::atomic<double>::is_always_lock_free);
static_assert(std::atomic<bool>::is_always_lock_free);

// The kit's effects GUI_Host has, in the order they are offered.
[[nodiscard]] std::array<const kit::Description*, 1> built_in() noexcept {
    const std::array<const kit::Description*, 1> every{{&kit::trim::description()}};
    return every;
}

// A kit effect as the patch runs one. The kit keeps the values: the UI
// thread stores them, and each block reads them once, without a lock.
class KitEffect final : public Effect {
public:
    KitEffect(const kit::Description& description, std::unique_ptr<kit::Effect> effect)
        : description_(description), effect_(std::move(effect)), values_(description.parameters.size()),
          block_values_(description.parameters.size()) {
        for (std::size_t index = 0U; index < values_.size(); ++index) {
            values_[index].store(description.parameters[index].initial, std::memory_order_relaxed);
        }
    }

    // On the UI thread, while no run holds the effect: block_values_ is free.
    Outcome prepare(const EffectSetup& setup) override {
        for (std::size_t index = 0U; index < values_.size(); ++index) {
            block_values_[index] = values_[index].load(std::memory_order_relaxed);
        }
        const kit::Setup kit_setup{.rate = setup.rate, .maximum_frames = setup.maximum_frames, .values = block_values_};
        if (!(*effect_).prepare(kit_setup)) {
            return Outcome::refused(std::string(description_.name) + " cannot run at this rate and block size.");
        }
        return Outcome::done();
    }
    void release() noexcept override {}
    bool begin() noexcept override { return !given_up_.load(std::memory_order_acquire); }
    void end() noexcept override {}

    bool process(const EffectBlock& block) noexcept override {
        for (std::size_t index = 0U; index < values_.size(); ++index) {
            block_values_[index] = values_[index].load(std::memory_order_relaxed);
        }
        (*effect_).process(kit::Block{.input = block.input, .output = block.output, .values = block_values_});
        return true;
    }

    std::uint32_t latency_frames() const noexcept override { return 0U; }

    std::vector<EffectParameter> parameters() const override {
        std::vector<EffectParameter> every{};
        for (const kit::Parameter& parameter : description_.parameters) {
            every.push_back(EffectParameter{.id = parameter.id,
                                            .name = std::string(parameter.name),
                                            .unit = std::string(parameter.unit),
                                            .minimum = parameter.minimum,
                                            .maximum = parameter.maximum,
                                            .initial = parameter.initial});
        }
        return every;
    }

    double parameter(std::uint32_t id) const noexcept override {
        const std::size_t index = index_of(id);
        const double value = index < values_.size() ? values_[index].load(std::memory_order_relaxed) : 0.0;
        return value;
    }

    bool set_parameter(std::uint32_t id, double value) noexcept override {
        const std::size_t index = index_of(id);
        if (index >= values_.size()) {
            return false;
        }
        const kit::Parameter& parameter = description_.parameters[index];
        if (!(value >= parameter.minimum && value <= parameter.maximum)) {
            return false;
        }
        values_[index].store(value, std::memory_order_relaxed);
        return true;
    }

    bool attend() noexcept override { return false; }
    void give_up() noexcept override { given_up_.store(true, std::memory_order_release); }
    bool given_up() const noexcept override { return given_up_.load(std::memory_order_acquire); }

private:
    // The parameter's place in the description; past the end for none.
    [[nodiscard]] std::size_t index_of(std::uint32_t id) const noexcept {
        std::size_t index = 0U;
        while (index < description_.parameters.size() && description_.parameters[index].id != id) {
            ++index;
        }
        return index;
    }

    const kit::Description& description_;
    std::unique_ptr<kit::Effect> effect_;
    std::vector<std::atomic<double>> values_;
    // The run's copy for one block.
    std::vector<double> block_values_;
    // Written on the UI thread, read by the run.
    std::atomic<bool> given_up_{};
};

class BuiltInFormat final : public EffectFormat {
public:
    BuiltInFormat() = default;

    std::string_view id() const noexcept override { return built_in_format_id; }
    // There is nothing to look for: they are here from the start.
    void begin_search() override {}
    SearchStep search_next() override { return SearchStep{.finished = true}; }
    std::string_view file_filter() const noexcept override { return std::string_view{}; }
    Look add_file(const std::string& path) override {
        return Look{.looked_at = path, .refused = RefusalKind::not_a_plug_in, .problem = std::string{}};
    }

    std::vector<EffectDescription> effects() const override {
        std::vector<EffectDescription> every{};
        for (const kit::Description* const description : built_in()) {
            EffectDescription offered{};
            offered.identity = EffectIdentity{.format = std::string(built_in_format_id),
                                              .class_id = std::string((*description).class_id),
                                              .name = std::string((*description).name)};
            offered.vendor = std::string((*description).vendor);
            every.push_back(std::move(offered));
        }
        return every;
    }

    EffectCreation make(std::string_view class_id) override {
        for (const kit::Description* const description : built_in()) {
            if ((*description).class_id == class_id) {
                std::unique_ptr<kit::Effect> effect = (*description).make();
                if (effect == nullptr) {
                    return EffectCreation::refused(std::string((*description).name) + " could not be made.");
                }
                return EffectCreation::made(std::make_shared<KitEffect>(*description, std::move(effect)));
            }
        }
        return EffectCreation::refused("GUI Host has no built-in effect \xE2\x80\x9C" + std::string(class_id) +
                                       "\xE2\x80\x9D.");
    }
};

} // namespace

std::unique_ptr<EffectFormat> make_built_in_format() {
    std::unique_ptr<EffectFormat> format = std::make_unique<BuiltInFormat>();
    return format;
}

} // namespace gui_forms::gui_host
