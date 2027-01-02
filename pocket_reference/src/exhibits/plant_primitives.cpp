// SPDX-License-Identifier: MIT
#include "plant_primitives.hpp"

#include <gui_forms/engine/part_generator/part_generator.hpp>
#include <gui_forms/types/engine_types/engine_types.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>

namespace pocket_reference::exhibits {
namespace {

namespace gf = gui_forms;

constexpr std::array<gf::PartRole, 1> liquid_roles{{gf::PartRole::fill}};

// The parameters, by position.
constexpr std::size_t meniscus_parameter = 0U;
constexpr std::size_t bands_parameter = 1U;
constexpr std::size_t shade_parameter = 2U;
constexpr std::size_t tint_parameter = 3U;
constexpr std::array<gf::PrimitiveParameterDeclaration, 4> liquid_parameters{{
    {.name = "meniscus", .kind = gf::PrimitiveParameterKind::number, .minimum = 0.0, .maximum = 8.0,
     .default_number = 2.0},
    {.name = "bands", .kind = gf::PrimitiveParameterKind::number, .minimum = 0.0, .maximum = 8.0,
     .default_number = 3.0},
    {.name = "shade", .kind = gf::PrimitiveParameterKind::number, .minimum = 0.0, .maximum = 0.6,
     .default_number = 0.18},
    {.name = "tint", .kind = gf::PrimitiveParameterKind::colour, .default_colour = gf::Color::rgba(127, 176, 220)},
}};

constexpr gf::PrimitiveDescriptor liquid_descriptor{
    .name = "liquid_surface",
    .introduced = gf::current_engine_version,
    .roles = liquid_roles,
    .states_read = {},
    .parameters = liquid_parameters,
    .cost = {.per_device_pixel = 48U, .fixed = 64U, .preparation_per_device_pixel = 0U},
    .outsets = {},
    .prepared_values = 0U,
    .inputs_read = {},
};

constexpr std::array<gf::PartRole, 1> lamp_roles{{gf::PartRole::indicator}};
constexpr std::size_t strength_parameter = 0U;
constexpr std::array<gf::PrimitiveParameterDeclaration, 1> lamp_parameters{{
    {.name = "strength", .kind = gf::PrimitiveParameterKind::number, .minimum = 0.0, .maximum = 1.0,
     .default_number = 1.0},
}};
// How far the engine's material primitive draws outside a part's box, in
// logical units, on every side: its raster and this one's are one shape.
constexpr double material_outset = 8.0;

constexpr gf::PrimitiveDescriptor lamp_descriptor{
    .name = "lamp_glow",
    .introduced = gf::current_engine_version,
    .roles = lamp_roles,
    .states_read = {},
    .parameters = lamp_parameters,
    .cost = {.per_device_pixel = 512U, .fixed = 64U, .preparation_per_device_pixel = 0U},
    .outsets = {material_outset, material_outset, material_outset, material_outset},
    .prepared_values = 0U,
    .inputs_read = {},
};

// The engine's material primitive, which draws the lamp's face, and its
// parameters: the part's family's recipe, in the material's own shape.
// The registry and its primitives live for the rest of the program.
const gf::EnginePrimitive &face_material() noexcept {
    static const gf::EnginePrimitive *const material = gf::builtin_primitive_registry().find("material");
    return *material;
}

const gf::PrimitiveParameterBlock &face_parameters() noexcept {
    static const gf::PrimitiveParameterBlock parameters = gf::default_parameters(face_material().descriptor());
    return parameters;
}

constexpr std::size_t bytes_per_pixel = 4U;
// How far the meniscus lightens the surface toward white, at its top.
constexpr double meniscus_lift = 0.45;

// One channel of `from` mixed toward `to` by `amount` in [0, 1].
double mixed(double from, double to, double amount) noexcept {
    const double value = from + (to - from) * amount;
    return value;
}

std::uint8_t byte_of(double unit) noexcept {
    const double clamped = std::clamp(unit, 0.0, 1.0);
    const std::uint8_t value = static_cast<std::uint8_t>(std::floor(clamped * 255.0 + 0.5));
    return value;
}

// Adds `primitive` to `registry`; a refusal is reported on stderr, and the
// rules naming it are then dropped when the packages compile.
void add_primitive(gf::PrimitiveRegistry &registry, const gf::EnginePrimitive &primitive) {
    const gf::RegistrationOutcome outcome = registry.register_primitive(primitive);
    if (outcome == gf::RegistrationOutcome::registered)
        return;
    const std::string name(primitive.descriptor().name);
    std::fprintf(stderr, "Plant equipment: %s not registered: %s\n", name.c_str(),
                 gf::registration_outcome_name(outcome));
}

gf::PrimitiveRegistry make_plant_primitive_registry() {
    static const LiquidSurfacePrimitive liquid{};
    static const LampGlowPrimitive lamp{};
    gf::PrimitiveRegistry registry = gf::builtin_primitive_registry();
    add_primitive(registry, liquid);
    add_primitive(registry, lamp);
    return registry;
}

} // namespace

const gf::PrimitiveDescriptor &LiquidSurfacePrimitive::descriptor() const noexcept { return liquid_descriptor; }

void LiquidSurfacePrimitive::derive(const gf::PrimitiveParameterBlock &parameters, const gf::PrimitiveTarget &target,
                                    std::span<double> values) const noexcept {
    // Nothing is derived: every row's colour is a few operations.
    static_cast<void>(parameters);
    static_cast<void>(target);
    static_cast<void>(values);
}

// Row by row: the row's colour is decided once (its band's shade and the
// meniscus's lift), then the row is filled with it; the inner loop is a
// store.
gf::FillOutcome LiquidSurfacePrimitive::fill(const gf::PrimitiveParameterBlock &parameters, const gf::PrimitiveTarget &target,
                                  std::span<const double> prepared, const gf::PartRasterView &destination) const noexcept {
    static_cast<void>(prepared);
    gf::Color colour = parameters.values[tint_parameter].colour;
    if (target.generator != nullptr) {
        const gf::Color *const given = (*target.generator).colour.value();
        if (given != nullptr)
            colour = *given;
    }
    const double meniscus = parameters.values[meniscus_parameter].number;
    const double bands = std::floor(parameters.values[bands_parameter].number + 0.5);
    const double shade = parameters.values[shade_parameter].number;
    const double height = target.logical_size.height;
    const double scale = target.scale.value;
    const double red = static_cast<double>(colour.red) / 255.0;
    const double green = static_cast<double>(colour.green) / 255.0;
    const double blue = static_cast<double>(colour.blue) / 255.0;
    const double alpha = static_cast<double>(colour.alpha) / 255.0;
    const std::size_t row_pixels = static_cast<std::size_t>(destination.extent.width);
    for (std::uint32_t row = 0U; row < destination.extent.height; ++row) {
        const double y = (static_cast<double>(row) + 0.5) / scale;
        const double depth = height > 0.0 ? std::clamp(y / height, 0.0, 1.0) : 0.0;
        // Continuous with no bands; else the band's lower edge.
        const double banded = bands > 0.0 ? std::min(bands, std::floor(depth * bands) + 1.0) / bands : depth;
        const double darken = shade * banded;
        const double lift = meniscus > 0.0 && y < meniscus ? meniscus_lift * (1.0 - y / meniscus) : 0.0;
        const double row_red = mixed(mixed(red, 0.0, darken), 1.0, lift);
        const double row_green = mixed(mixed(green, 0.0, darken), 1.0, lift);
        const double row_blue = mixed(mixed(blue, 0.0, darken), 1.0, lift);
        const std::array<std::uint8_t, bytes_per_pixel> pixel{
            {byte_of(row_blue * alpha), byte_of(row_green * alpha), byte_of(row_red * alpha), byte_of(alpha)}};
        std::uint8_t *const start = destination.pixels.data() + static_cast<std::size_t>(row) * destination.row_bytes;
        for (std::size_t column = 0U; column < row_pixels; ++column)
            std::copy(pixel.begin(), pixel.end(), start + column * bytes_per_pixel);
    }
    // Every pixel as asked: it works in the raster it is given and allocates nothing.
    return gf::FillOutcome::drawn;
}

const gf::PrimitiveDescriptor &LampGlowPrimitive::descriptor() const noexcept { return lamp_descriptor; }

bool LampGlowPrimitive::blank(const gf::PrimitiveParameterBlock &parameters) const noexcept {
    const bool out = parameters.values[strength_parameter].number <= 0.0;
    return out;
}

stxlib::Optional<gf::ControlVisualRole>
LampGlowPrimitive::theme_material(const gf::PrimitiveParameterBlock &parameters,
                                  gf::ControlVisualRole family) const noexcept {
    static_cast<void>(parameters);
    const stxlib::Optional<gf::ControlVisualRole> role = face_material().theme_material(face_parameters(), family);
    return role;
}

std::size_t LampGlowPrimitive::image_variants(const gf::PrimitiveParameterBlock &parameters,
                                              const gf::PrimitiveTarget &target,
                                              std::span<gf::ImageVariantRequest> requests) const noexcept {
    static_cast<void>(parameters);
    const std::size_t count = face_material().image_variants(face_parameters(), target, requests);
    return count;
}

bool LampGlowPrimitive::accepts(const gf::PrimitiveParameterBlock &parameters,
                                const gf::PrimitiveTarget &target) const noexcept {
    static_cast<void>(parameters);
    const bool accepted = face_material().accepts(face_parameters(), target);
    return accepted;
}

gf::MaterialDither LampGlowPrimitive::affordable_dither(const gf::PrimitiveParameterBlock &parameters,
                                                        const gf::PrimitiveTarget &target) const noexcept {
    static_cast<void>(parameters);
    const gf::MaterialDither dither = face_material().affordable_dither(face_parameters(), target);
    return dither;
}

void LampGlowPrimitive::derive(const gf::PrimitiveParameterBlock &parameters, const gf::PrimitiveTarget &target,
                               std::span<double> values) const noexcept {
    // Nothing is derived: the strength is one table a raster.
    static_cast<void>(parameters);
    static_cast<void>(target);
    static_cast<void>(values);
}

// The face as the material primitive draws it, then every premultiplied
// byte scaled by the strength, as compositing the face at that opacity
// scales it. A face the material does not draw leaves the raster clear.
gf::FillOutcome LampGlowPrimitive::fill(const gf::PrimitiveParameterBlock &parameters, const gf::PrimitiveTarget &target,
                             std::span<const double> prepared, const gf::PartRasterView &destination) const noexcept {
    static_cast<void>(prepared);
    const gf::EnginePrimitive &material = face_material();
    const gf::PrimitiveParameterBlock &face = face_parameters();
    gf::PrimitivePreparation preparation{};
    bool drawn = false;
    if (material.prepare(face, target, preparation) == gf::PreparationOutcome::prepared)
        drawn = material.rasterize(face, target, preparation, destination) == gf::RasterOutcome::painted;
    const double strength = drawn ? parameters.values[strength_parameter].number : 0.0;
    std::array<std::uint8_t, 256> scaled{};
    std::size_t level = 0U;
    for (std::uint8_t &entry : scaled) {
        entry = byte_of(strength * static_cast<double>(level) / 255.0);
        ++level;
    }
    const std::size_t row_length = static_cast<std::size_t>(destination.extent.width) * bytes_per_pixel;
    for (std::uint32_t row = 0U; row < destination.extent.height; ++row) {
        const std::span<std::uint8_t> bytes =
            destination.pixels.subspan(static_cast<std::size_t>(row) * destination.row_bytes, row_length);
        for (std::uint8_t &byte : bytes)
            byte = scaled[byte];
    }
    // Every pixel as asked: it works in the raster it is given and allocates nothing.
    return gf::FillOutcome::drawn;
}

const gf::PrimitiveRegistry &plant_primitive_registry() {
    static const gf::PrimitiveRegistry registry = make_plant_primitive_registry();
    return registry;
}

} // namespace pocket_reference::exhibits
