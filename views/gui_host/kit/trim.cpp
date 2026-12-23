#include "trim.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

namespace gui_forms::plug_in_kit::trim {
namespace {

constexpr std::uint32_t gain_id = 0U;

constexpr std::array<Parameter, 1> parameters{{
    Parameter{.id = gain_id, .name = "Gain", .unit = "dB", .minimum = -60.0, .maximum = 12.0, .initial = 0.0},
}};

[[nodiscard]] double factor_of(double decibels) noexcept {
    const double factor = std::pow(10.0, decibels / 20.0);
    return factor;
}

// A change of gain glides across the block it arrives in, so it does not
// click.
class Trim final : public Effect {
public:
    Trim() = default;

    bool prepare(const Setup& setup) override {
        factor_ = factor_of(setup.values.empty() ? parameters[0].initial : setup.values[0]);
        return true;
    }

    void process(const Block& block) noexcept override {
        const double target = factor_of(block.values[0]);
        const std::size_t frames = block.output[0].size();
        const double step = frames > 0U ? (target - factor_) / static_cast<double>(frames) : 0.0;
        for (std::size_t channel = 0U; channel < channels; ++channel) {
            const std::span<const float> input = block.input[channel];
            const std::span<float> output = block.output[channel];
            double factor = factor_;
            for (std::size_t frame = 0U; frame < frames; ++frame) {
                factor += step;
                output[frame] = static_cast<float>(static_cast<double>(input[frame]) * factor);
            }
        }
        factor_ = target;
    }

private:
    double factor_{1.0};
};

[[nodiscard]] std::unique_ptr<Effect> make() {
    std::unique_ptr<Effect> made = std::make_unique<Trim>();
    return made;
}

constexpr Description trim{
    .class_id = "trim", .name = "Trim", .vendor = "GUI.Forms", .parameters = parameters, .make = &make};

} // namespace

const Description& description() noexcept { return trim; }

} // namespace gui_forms::plug_in_kit::trim
