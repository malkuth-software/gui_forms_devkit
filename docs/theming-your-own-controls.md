# Theming your own controls

Pocket Reference's `plant-equipment` exhibit is the worked example. It
takes the operator station's plant and draws its tanks, pumps, valves and
pipes as four control types the program writes for itself, then themes
them with two packages the program ships: a daylight control room and a
night one, swapped from the exhibit's Room menu. The code is in
`pocket_reference/src/exhibits/plant_controls.*`, `plant_effects.*` and
`plant_equipment.*`; the packages in `pocket_reference/themes/plant_daylight`
and `plant_night`; the tests in `pocket_reference/tests/plant_equipment_tests.cpp`.

In Windows Forms terms: no `OnPaint` picks a `Brush`. The control is an
owner-drawn control whose drawing is split into named parts, like a WPF
`ControlTemplate`'s named elements, and whose states are a WPF
`VisualStateManager`'s, except that the states are data the control
publishes and the looks are CSS rules in a package, not XAML in the
control's assembly.

## What the program declares

Each type declares an anatomy (`gui_forms::ControlAnatomy`): its id, its
parts on the shared part roles, the standard states it shows and its own
custom states.

| Type | Parts (role) | Custom states | Keyboard |
|---|---|---|---|
| `process-tank` | `shell` (face), `liquid` (fill), `level-marks` (tick), `setpoint-mark` (marker), `heater` (indicator), `label`, `focus` | `high-level`, `low-level`, `heating` | none |
| `pump-symbol` | `casing` (face), `ports` (divider), `impeller` (glyph), `lamp` (indicator), `label`, `focus` | `running`, `tripped` | Space, Enter toggle |
| `valve-symbol` | `body` (face), `stem` (divider), `actuator` (actuator), `label`, `focus` | `open` | Space, Enter toggle |
| `pipe-run` | `wall` (well), `bore` (fill) | `flowing` | none |

Standard states: `normal`, `hot`, `focused`, `focus-visible`, `selected`,
`enabled`, `disabled` (a pipe: `normal`, `hot`, `enabled`, `disabled`).
Names are snake case in C++ and kebab case in a sheet.

```cpp
constexpr std::array<gf::CustomStateDeclaration, 2> pump_custom_states{{
    {.name = "running"}, {.name = "tripped"},
}};
constexpr gf::ControlAnatomy pump_anatomy_record{
    .control_id = "pump_symbol",
    .parts = pump_parts,                 // from a PartField table, one per Parts member
    .states = symbol_states_declared,
    .custom_states = pump_custom_states,
    .item_systems = {},
};
```

The program passes its types to every compile, beside the stock ones:

```cpp
config.theme.controls = /* ReferencePage's anatomy and plant_control_anatomies() */;
config.theme.effects = &pocket_reference::exhibits::plant_effect_registry();
```

and the exhibit compiles its own packages with `plant_compile_options()`:
the windows-professional base, `stock_control_anatomies()` followed by the
plant's, the effect registry, and the published value it reads.

A selector naming a type the compile was not given is warning W106 and
its rule is dropped: the package still compiles, and the rules for your
controls silently do nothing. The tests hold both packages to "valid with
the program's types, no W106" and "W106 for each type without them".

## What the control does

Four things, the same in every type:

1. **Lay out on change.** `arrange` computes the parts' rectangles from the
   size and keeps them. A reading (a level, a pump's state) changes values:
   the setter compares, then marks `invalidate(Dirty::paint)` when
   something drawn moved, or `invalidate_states()` when only a published
   state changed. A tick never arranges; the tests count layouts across
   forty ticks.
2. **Publish the parts.** `publish_part_geometry` writes one record per
   declared part (`write_parts` over the `PartField` table), with the
   control's states as each part's drawn states. `anatomy_states` adds
   the custom states to `base_anatomy_states()`.
3. **Paint the declaration.** `on_paint` reads `parts()` and paints each
   part with `paint_part`, its rectangle and states from `drawn_bounds()`
   and `drawn_state_set()`, its key the part's name. Repeated pieces (the
   level marks, the valve's two halves) are keyed `{part, piece, index}`
   inside the part's extent. The constructor declares both promises:

   ```cpp
   paint_declared_parts(typeid(PumpSymbol));
   follow_framework_states(typeid(PumpSymbol));
   ```

   Under `GUI_FORMS_PUBLISHED_CHECKING=1` an unkeyed part, or one drawn
   where its declaration does not publish it, stops the process; the tests
   draw every type in every state under it.
4. **Say what it is.** `semantic_descriptor`: a tank is a `meter` with its
   level as the value; a pump and a valve are `toggle_switch` with a
   `press` action and their state as the value, so the state never rests
   on colour.

No colour appears in the C++. `PartPaint` carries a role, a family (what a
theme without rules draws), bounds, states and a key, and the theme does
the rest.

## What the sheets say

```css
:root {
  color-roles: plant-running from success-on-paper, plant-tripped from invalid-ink-on-tint, ...;
  plant-running: #185c2a on #f2f4f5;
}
@media (prefers-color-scheme: dark) { :root { plant-running: #82b361 on #141a14; } }

/* By part role: reaches all three equipment types (each carries the class). */
.equipment::role(label) { color: role(plant-ink); }
.equipment::role(face):state(selected) { outline: 2px solid role(plant-ink foreground); }

/* By type and custom state: each type its own. */
pump-symbol::part(casing):state(tripped) { border-color: role(plant-tripped foreground); }
process-tank::part(liquid):state(high-level) { background: ...; }
```

- **Application colour roles** (`plant-running`, `plant-stopped`,
  `plant-tripped`, `plant-warning`, `plant-liquid`, and `plant-ink`,
  `plant-disabled` for text) replace the palette the operator station
  writes in `exhibit_parts.hpp`. Each falls back to a built-in role, so
  forced high contrast still knows what it means.
- **An application effect.** A tripped pump's lamp names one:

  ```css
  pump-symbol::part(lamp):state(tripped) {
    effect: trip-beacon; effect-primary: role(plant-tripped); effect-secondary: role(plant-tripped);
  }
  ```

  `TripBeacon` (`plant_effects.hpp`) is an effect program registered as the
  toolkit's are: `make_effect_entry<TripBeacon>()` added to a copy of
  `built_in_effect_registry()`. The pump asks `product::part_plan` for its
  lamp's `effect`, checks it with `check_effect_selection` against that
  registry, attaches it, and runs it on the window's motion clock only
  while motion is allowed; otherwise it draws the still pose. A theme may
  select only a verified effect: build the file with
  `gui_forms_verify_effects` under Clang 22 with the GUI.Forms plugin, or
  the lamp is drawn without it.
- **A published value.** The exhibit publishes the mix tank's temperature,
  `window.publish_value("mix-temperature", t)`, when it moves; the package
  lists it in its manifest (`"published_values": ["mix-temperature"]`) and
  reads it in an expression the engine evaluates per frame:

  ```css
  process-tank::part(heater):state(heating) {
    opacity: clamp(0.4, calc((var(--mix-temperature) - 20) / 60), 1);
  }
  ```

  Publishing repaints only the parts whose expressions read the value.

## Two packages, swapped at run time

Both packages are embedded with `gui_forms_add_theme` and compiled into the
window's resources once, when the exhibit is made. The Room menu shows one
with `SurfaceRoot::set_theme_override`, which reaches that window alone
(`Window::set_theme` would restyle every window sharing the resources,
the reference included). The night package declares `color-scheme: dark`
alone, so the exhibit sets the window's presentation to dark with it, and
the stock controls in the side pane take windows-professional's dark
records.

A user theme still layers over a theme given to a window this way: the
resolver takes the user theme's rules from the window whatever theme a
control is drawn in. It can name the plant's types because the program
passes them in `ApplicationThemeConfig::controls`.

## The side pane

Stock controls, refilled on a change of selection, room or the selected
symbol's states, never per tick:

- the parts: name, role, present;
- the rules of the active package that name the type or `.equipment`,
  read lexically from the package's sheet;
- what each part resolves to: the primitive that draws it (or the built-in
  recipe), its effect, and its text colour, from `product::part_plan` and
  `product::part_recipe`.
