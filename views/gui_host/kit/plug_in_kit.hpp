#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string_view>

// The GUI.Forms plug-in kit's author interface, at its smallest
// (fix-5-6/plugin/DESIGN.md, section 2). An effect's author writes one class
// against this header and nothing else: its description, its parameters,
// prepare and process. The kit does the rest. Inside GUI_Host that is the
// built-in format (built_in_format.hpp); as a VST3 bundle it will be the
// factory, processor, controller and port. Until the kit exists this header
// lives here, and the effects written against it (Trim) move to the kit
// unchanged, to become bundles of their own.
namespace gui_forms::plug_in_kit {

// One bus in, one bus out, both stereo.
inline constexpr std::size_t channels = 2U;

struct Parameter final {
    // Stable for the life of the effect: a host keeps values by it.
    std::uint32_t id{};
    std::string_view name{};
    std::string_view unit{};
    double minimum{};
    double maximum{1.0};
    double initial{};
};

struct Setup final {
    std::uint32_t rate{};
    // The most frames one block holds.
    std::uint32_t maximum_frames{};
    // Each parameter's value now, in the order of the description's
    // parameters: what the first block is to sound like, so that a start,
    // a restart and a change of route play on without a jump. Valid only
    // during the call.
    std::span<const double> values{};
};

// One block: input and output never overlap, and every channel has the
// block's frames. `values` holds each parameter's value as the block
// began, in the order of the description's parameters. Valid only during
// the call.
struct Block final {
    std::span<const std::span<const float>, channels> input;
    std::span<const std::span<float>, channels> output;
    std::span<const double> values;
};

class Effect {
public:
    virtual ~Effect() = default;
    Effect(const Effect&) = delete;
    Effect& operator=(const Effect&) = delete;

    // Allocates everything process needs. False when it cannot run so.
    [[nodiscard]] virtual bool prepare(const Setup& setup) = 0;
    // Fills the output from the input, with no allocation, wait, lock, log
    // or call into the user interface.
    virtual void process(const Block& block) noexcept = 0;

protected:
    Effect() = default;
};

// What the kit knows of an effect before one is made.
struct Description final {
    // Never given to another effect of the vendor's.
    std::string_view class_id{};
    std::string_view name{};
    std::string_view vendor{};
    std::span<const Parameter> parameters{};
    std::unique_ptr<Effect> (*make)(){};
};

} // namespace gui_forms::plug_in_kit
