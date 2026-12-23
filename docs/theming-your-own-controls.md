# Theming your own controls

Pocket Reference's `pump-station-equipment` exhibit is the worked example.
It takes the pump station and draws its tanks, pumps, valves and pipes as
four control types the program writes for itself, then themes them with two
packages the program ships: a daylight control room and a night one, swapped
from the exhibit's Room menu. The code is in
`pocket_reference/src/exhibits/pump_station_controls.*`,
`pump_station_effects.*` and `pump_station_equipment.*`; the packages in
`pocket_reference/themes/pump_station_daylight` and `pump_station_night`;
the tests in `pocket_reference/tests/pump_station_equipment_tests.cpp`.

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
config.theme.controls = /* pump_station_control_anatomies() */;
config.theme.effects = &pocket_reference::exhibits::pump_station_effect_registry();
```

and the exhibit compiles its own packages with `pump_station_compile_options()`:
the windows-professional base, `stock_control_anatomies()` followed by the
pump station's, the effect registry, and the published value it reads.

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
   on color.

No color appears in the C++. `PartPaint` carries a role, a family (what a
theme without rules draws), bounds, states and a key, and the theme does
the rest.

## What the sheets say

```css
:root {
  color-roles: pump-station-running from success-on-paper, pump-station-tripped from invalid-ink-on-tint, ...;
  pump-station-running: #185c2a on #f2f4f5;
}
@media (prefers-color-scheme: dark) { :root { pump-station-running: #82b361 on #141a14; } }

/* By class and part: reaches all three equipment types (each carries the class). */
.equipment::part(label) { color: role(pump-station-ink); }
.equipment::part(selection-focus):state(selected) { outline: 2px solid role(pump-station-ink foreground); outline-offset: 2px; }

/* By type and custom state: each type its own. */
pump-symbol::part(casing):state(tripped) { border-color: role(pump-station-tripped foreground); }
process-tank::part(liquid):state(high-level) { background: ...; }
```

- **A text color names a part, and an outline a focus cue.** `color` on a
  role, or `outline` on a face, is dropped with warning W107. Each
  equipment type therefore declares a `selection-focus` part, the size of
  its face: a part whose name ends `-focus` is an inner focus cue, whose
  outline a sheet may set, and the routine paints it round the face while
  the equipment is selected.
- **Application color roles** (`pump-station-running`, `pump-station-stopped`,
  `pump-station-tripped`, `pump-station-warning`, `pump-station-liquid`, and `pump-station-ink`,
  `pump-station-disabled` for text) replace the palette the operator's desk
  writes in `exhibit_parts.hpp`. Each falls back to a built-in role, so
  forced high contrast still knows what it means.
- **An application effect.** A tripped pump's lamp names one:

  ```css
  pump-symbol::part(lamp):state(tripped) {
    effect: trip-beacon; effect-primary: role(pump-station-tripped); effect-secondary: role(pump-station-tripped);
  }
  ```

  `TripBeacon` (`pump_station_effects.hpp`) is an effect program registered as the
  toolkit's are: `make_effect_entry<TripBeacon>()` added to a copy of
  `built_in_effect_registry()`. The pump asks `product::part_plan` for its
  lamp's `effect`, checks it with `check_effect_selection` against that
  registry, attaches it, and runs it on the window's motion clock only
  while motion is allowed; otherwise it draws the still pose. A theme may
  select only a verified effect: build the file with
  `gui_forms_verify_effects` under Clang 23 with the GUI.Forms plugin, or
  the lamp is drawn without it.
- **A published value.** The exhibit publishes the mix tank's temperature,
  `window.publish_value("mix-temperature", t)`, when it moves; the package
  lists it in its manifest (`"published_values": ["mix-temperature"]`) and
  reads it in an expression the engine evaluates per frame:

  ```css
  process-tank::part(heater):state(heating) {
    background: linear-gradient(to bottom, #ffd27a, #e8841a);
    primitive: lamp-glow;
    strength: clamp(0.4, calc((var(--mix-temperature) - 20) / 60), 1);
  }
  ```

  A primitive's parameter takes such an expression; `opacity`, `scale` and
  `translate` refuse one (E405). `lamp-glow` (`pump_station_primitives.hpp`) is
  the program's own primitive: it draws the part's material as the engine
  does and scales it by `strength`, the look `opacity` gives.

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

A user theme layers over a theme given to a window this way: the
resolver takes the user theme's rules from the window whatever theme a
control is drawn in. It can name the pump station's types because the program
passes them in `ApplicationThemeConfig::controls`.

## Properties of your own, and a primitive (the theme extension)

The sheets above set only what GUI.Forms already defines. The theme
extension lets a type register typed custom properties, as CSS's
`@property` registers one, and a program register drawing primitives.

A type registers its properties in its anatomy:

```cpp
constexpr std::array<std::string_view, 3> head_shapes{{"flat", "dished", "cone"}};
constexpr std::array<gf::StylePropertyDeclaration, 4> tank_style_properties{{
    {.name = "--wall-thickness", .part = "shell", .kind = gf::StylePropertyKind::length,
     .minimum = 0.5, .maximum = 8.0, .initial_number = 1.5, .use = gf::StylePropertyUse::arrangement},
    {.name = "--level-marks", .part = "level_marks", .kind = gf::StylePropertyKind::integer,
     .minimum = 0.0, .maximum = 10.0, .initial_number = 4.0},
    {.name = "--head-shape", .part = "shell", .kind = gf::StylePropertyKind::choice,
     .choices = head_shapes, .initial_choice = 1U},
    {.name = "--liquid-colour", .part = "liquid", .kind = gf::StylePropertyKind::colour,
     .initial_colour = gf::Color::rgba(127, 176, 220), .animatable = true},
}};
// ControlAnatomy{..., .style_properties = tank_style_properties}
```

and its code reads the resolved value where it draws or lays out:

```cpp
const gf::StyleValue head = gf::product::part_value(*this, "shell", "--head-shape");
if (head.choice == cone_head) { /* clip the shell to a cone */ }
```

| Type | Property | Kind | Read in | Changes |
|---|---|---|---|---|
| `process-tank` | `--wall-thickness` | length, arrangement | `arrange` | where the liquid stands |
| | `--level-marks` | integer | `on_paint` | how many level marks |
| | `--head-shape` | `flat`, `dished`, `cone` | `on_paint` | the vessel's outline |
| | `--liquid-colour` | colour, animatable | `on_paint` | the liquid primitive's color |
| `pump-symbol` | `--symbol-standard` | `iso`, `isa` | `on_paint` | a tangential discharge nozzle (isa) |
| | `--line-weight` | length | publish, `on_paint` | the ports' thickness |
| `valve-symbol` | `--symbol-standard` | `iso`, `isa` | `on_paint` | a ball in the body (isa) |
| | `--line-weight` | length | publish, `on_paint` | the stem's thickness |

A sheet sets them as custom properties. A definition is typed only in a
rule that names the type and, for a part's property, the part by name
(`process-tank::part(liquid)`); there a value of the wrong kind (E402),
out of range (E403), in a unit the kind does not take (E404), or an
unknown keyword (E406) refuses the package. The same name in a rule by
class or role alone (`.equipment::role(face)`), or naming another type,
stays an untyped custom property and sets nothing the control reads. An
inline style's own declarations set only control-level properties; a
part's is set inline in a `::part()` block. A value that reads an engine
input or a published value is refused (E405): a registered value is
resolved with the control, not per frame. An `em` length is the ui
text em.

```css
process-tank::part(shell) { --wall-thickness: 3px; --head-shape: cone; }      /* night */
process-tank::part(liquid):state(high-level) { --liquid-colour: color-mix(...); }
process-tank::part(liquid) { transition: --liquid-colour 200ms ease-out; }
pump-symbol, valve-symbol { --symbol-standard: isa; }
```

A transition may name a registered property the type declares
`animatable` for that part; any other `--name` in a transition is refused
(E405). The curve is the last matching rule's in the states entered, as
CSS takes it. The move starts when the control's routine reads the value
with `part_value(*this, part, name)` (the published-states form) and it
answers a different value than last time; each step of the window's motion
clock marks the control's paint, and the move lands exactly on the new
value and leaves nothing on the clock. The first read never moves, reduced
motion lands at once, and the form taking explicit states always answers
the resolved value, never a moving one: a test that wants the resolved
value right after a change reads that form. Colours cross-fade in
premultiplied sRGB.

Under forced high contrast `part_value` answers the palette's color for a
registered color (from the role it was written with, `StyleValue::origin`,
as a primitive's color parameter is drawn), so the tank passes it on
unmapped. An effect's colors do not pass through `part_value`: the pump
maps them to the palette itself.

An `arrangement` property is defined only by rules naming no state, as
the font properties are; a change re-arranges the control. The rest owe a
repaint. Where no rule sets a property, `part_value` answers the
declaration's initial value with `authored` false; the daylight room
leaves `--symbol-standard` alone and draws ISO symbols.

The tank's liquid is drawn by the program's own primitive,
`liquid-surface` (`pump_station_primitives.hpp`), an `EnginePrimitive` registered
in a copy of `builtin_primitive_registry()` and passed as
`ThemeCompileOptions::primitives` and `ApplicationThemeConfig::primitives`
(and installed with `install_primitive_registry` for user themes):

```css
process-tank::part(liquid) { primitive: liquid-surface; meniscus: 2; bands: 3; shade: 0.16; }
```

The tank passes its resolved `--liquid-colour` as `PartPaint::generator`'s
color, so the liquid follows the theme's color and, over 200 ms when a
level alarm changes it, the transition's moving value. The primitive states its cost:
about six operations a device pixel and forty a row, declared as 48 a
pixel, a bound that holds for a part one pixel wide.

The types, the primitives, the effect and the published value are also
written as a control declarations file,
`pocket_reference/pump_station_equipment.controls`, the text
`write_control_declarations(source)` gives for a `ControlDeclarationsSource`
of the pump station's anatomies, its primitive registry, its effect registry less
`built_in_effect_registry()`, and `mix-temperature`; a test holds the
committed file equal to it and reads it back. The build checks each
package against it:

```cmake
gui_forms_add_theme_check(pocket_reference_interfaces themes/pump_station_night BASE windows-professional
                          CONTROLS pump_station_equipment.controls)
```

The check compiles the packages as the program does: the pump station's types
beside the stock ones, stand-ins of `liquid-surface` and `lamp-glow` checked
by name and parameter, `trip-beacon` beside the built-in effects (checked by name; it
registers unverified there, because verification is a record in the
program's binary, and the tool says so on standard error without a
finding), and `mix-temperature` as a published value.

So the night room is another drawing standard as well as another palette:
heavier walls, conical heads, a mark every 12.5 %, ISA symbols, heavier
lines, with no code in the program for either look.

## The side pane

Stock controls, refilled on a change of selection, room or the selected
symbol's states, never per tick. A symbol tells the exhibit when the pointer
crosses it or its focus changes, and the pane writes only what differs:

- the parts: name, role, present;
- the rules of the active package that name the type or `.equipment`,
  read lexically from the package's sheet;
- what each part resolves to: the primitive that draws it (or the built-in
  recipe), its effect, and its text color, from `product::part_plan` and
  `product::part_recipe`; then each style property the type registers, its
  value from `product::part_value`, and whether a rule authored it.
