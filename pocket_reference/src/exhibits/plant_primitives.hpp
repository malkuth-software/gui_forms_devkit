// SPDX-License-Identifier: MIT
#pragma once
// The plant-equipment exhibit's drawing primitives and the registry its
// themes select primitives from (theme extension, CONTRACT.md section 3).
//
// `liquid_surface` (written `liquid-surface` in a sheet) draws a tank's
// liquid: the liquid's colour, darkening in `bands` steps toward the
// bottom by up to `shade`, under a meniscus `meniscus` logical units deep
// that lightens toward the surface. The colour is the control's input
// (PartPaint::generator's colour: the tank's resolved --liquid-colour),
// else the `tint` parameter. A sheet selects it on the liquid part:
//
//   process-tank::part(liquid) { primitive: liquid-surface; meniscus: 2; bands: 3; shade: 0.18; }
//
// Cost, as the descriptor states it and the engine checks it: the work is
// per device row (a band, a meniscus mix, a premultiply: about forty
// operations) and per device pixel (one four-byte store and the loop: about
// six). Per device pixel that is at most 6 + 40 / width, so the declared
// bound of 48 holds for a part one device pixel wide and is about eight
// times the real cost for the exhibit's tanks. No preparation, no
// outsets, no engine inputs, no states read: the raster changes only with
// its parameters, its size, its scale and the colour input.
//
// `lamp_glow` (written `lamp-glow`) draws a lamp at a strength a published
// value may drive: the part's own material (the fills, border and corners
// the sheet's rules give it), as the engine's material primitive draws it,
// with every pixel scaled by `strength`. That is what `opacity` at the
// same value gives; `opacity` admits no value read per frame, and a
// primitive's parameter does. With no value published the strength is its
// default, 1. A sheet selects it on the heater:
//
//   process-tank::part(heater):state(heating) {
//     background: linear-gradient(to bottom, #ffd27a, #e8841a);
//     primitive: lamp-glow;
//     strength: clamp(0.4, calc((var(--mix-temperature) - 20) / 60), 1);
//   }
//
// Its cost is declared as the material primitive's own, the most a load
// check admits: the scaling adds a table read a byte, and the material's
// real work is bounded by its bake budget (accepts). Its outsets are the
// material's, for outer shadows and glows.
#include <gui_forms/engine/primitive_registry/primitive_registry.hpp>
#include <gui_forms/theme/types/theme_types.hpp>

#include <stxlib/optional.hpp>

#include <cstddef>
#include <span>

namespace pocket_reference::exhibits {

class LiquidSurfacePrimitive final : public gui_forms::EnginePrimitive {
  public:
    [[nodiscard]] const gui_forms::PrimitiveDescriptor &descriptor() const noexcept override;

  private:
    void derive(const gui_forms::PrimitiveParameterBlock &parameters, const gui_forms::PrimitiveTarget &target,
                std::span<double> values) const noexcept override;
    gui_forms::FillOutcome fill(const gui_forms::PrimitiveParameterBlock &parameters, const gui_forms::PrimitiveTarget &target,
              std::span<const double> prepared, const gui_forms::PartRasterView &destination) const noexcept override;
};

class LampGlowPrimitive final : public gui_forms::EnginePrimitive {
  public:
    [[nodiscard]] const gui_forms::PrimitiveDescriptor &descriptor() const noexcept override;
    [[nodiscard]] bool blank(const gui_forms::PrimitiveParameterBlock &parameters) const noexcept override;
    // The material's own answers, for the face it draws.
    [[nodiscard]] stxlib::Optional<gui_forms::ControlVisualRole>
    theme_material(const gui_forms::PrimitiveParameterBlock &parameters,
                   gui_forms::ControlVisualRole family) const noexcept override;
    [[nodiscard]] std::size_t image_variants(const gui_forms::PrimitiveParameterBlock &parameters,
                                             const gui_forms::PrimitiveTarget &target,
                                             std::span<gui_forms::ImageVariantRequest> requests) const noexcept override;
    [[nodiscard]] bool accepts(const gui_forms::PrimitiveParameterBlock &parameters,
                               const gui_forms::PrimitiveTarget &target) const noexcept override;
    [[nodiscard]] gui_forms::MaterialDither
    affordable_dither(const gui_forms::PrimitiveParameterBlock &parameters,
                      const gui_forms::PrimitiveTarget &target) const noexcept override;

  private:
    void derive(const gui_forms::PrimitiveParameterBlock &parameters, const gui_forms::PrimitiveTarget &target,
                std::span<double> values) const noexcept override;
    gui_forms::FillOutcome fill(const gui_forms::PrimitiveParameterBlock &parameters, const gui_forms::PrimitiveTarget &target,
              std::span<const double> prepared, const gui_forms::PartRasterView &destination) const noexcept override;
};

// The built-in primitives and the plant's, made once as a copy of
// builtin_primitive_registry() with the plant's registered after them.
// Static storage, never changed after it is made: it outlives every theme
// compiled against it.
[[nodiscard]] const gui_forms::PrimitiveRegistry &plant_primitive_registry();

} // namespace pocket_reference::exhibits
