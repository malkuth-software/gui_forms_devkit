# Making a theme

A GUI.Forms theme is a package of rules that any program loads at run time. It
draws every stock control and every program-declared part from the parts' names
and states, through the theme language and the engine's primitives. This page
is the contract for authoring one, for people and agents alike. The worked
example for program-declared parts is [Theming your own controls](theming-your-own-controls.md).
The language itself is described in GUI.Forms' User Guide (theme language,
properties, fills, surfaces, light maps, filters and masks, depth checks,
compilation).

In WPF terms: the package is a merged `ResourceDictionary` of control
templates and visual states. Unlike WPF, the package never names a control
class, and it never ships compiled code.

## Where a theme comes from

New looks usually start as an approved image mockup. The path from mockup to
shipping theme:

1. **A start.** A first implementation that follows this page: a package, any
   new primitive parameters it needs, a Gallery or Pocket Reference scene that
   shows it, and the measurements in "Acceptance" below.
2. **Inspection.** The GUI.Forms maintainers audit the start against this page
   and the design notes, and decide what is kept.
3. **Take-over.** The maintainers correct what the audit found and land it.

A start that breaks a rule below is not wasted. Say so in its notes, and it is
corrected at take-over. A start that hides a rule break costs more than one
that names it.

## The rules

### The theme knows no control

- A sheet selects by part name and state: `check-box::part(indicator):state(checked)`.
  It never selects by a control's class in code, a stable ID, or a number that
  stands for a control.
- No primitive switches on "which control am I". A primitive draws a shape
  (a ground, a raised plate, a well, a lamp, a dot, a mark) from the part's
  geometry, state and the sheet's parameters. If a look needs a new shape, add
  a general primitive or a parameter to an existing one.
- **Anti-pattern:** a C++ primitive with `relief: 0..14` where 11 means "radio
  dot" and 12 means "check mark". The sheet becomes a lookup table and the
  theme knows controls.

### Geometry belongs to the form, not to the theme

Some looks give specific controls addressable geometric objects: a sheet that
drapes over keys, a board with a drawn construction, a dial with a needle. That
geometry is declared lawfully in the form, where layout and accessibility
already see it, and the theme styles it by name.

- **A theme sets no lengths.** Gaps, insets, sizes and positions are the form's,
  written in px, em or rem; density follows the theme's root font size through
  rem. A sheet rule that sets a length is refused.
- **Registered geometry carries the shape.** The form declares named geometry
  objects that are not controls — wells, seams, folds, shelves, and relief on a
  control — placed only by relative references (grid areas, the outline around
  named controls, container edges). Relief depth is a form length on the object.
- **Themes style relation facts, for paint only.** At each layout pass a control
  records where it sits: inside which well and how deep, which edges touch a seam
  or join a neighbour, which shelf or fold it is on. Theme selectors match those
  facts to choose colour, texture, light and edge treatment, never geometry.
  This is how a control looks different beside a well without the theme knowing
  the control or setting a length.
- Until registered geometry ships, a theme start that needs a new kind of object
  lists it in its notes rather than drawing it with lengths of its own.
- **Never** reach into another program's control tree from outside: no lookup
  by stable ID, no `set_requested_bounds` with hard-coded pixels, no
  `dynamic_pointer_cast` to override a control's colours.
- If a stock control does not read a theme property it should (LinkLabel's
  colours were one such case), fix the control in GUI.Forms. Do not patch
  around it in a program.

### Run-time loadable, written in the sheet language

- The theme is a package (`theme.json` with its hash, compiled with
  `gui_forms_add_theme`) that any program can load through `--theme <dir>`.
  If a theme cannot be loaded at run time, the design is wrong.
- Derivations (palette steps, contrast pairs, seeds) are written in the sheet
  language: `oklch(from …)`, `contrast()`, seeds. No Python or C++ sheet
  generators.
- Baked data (stocks, height fields, light planes) is either baked at first
  use by GUI.Forms or shipped compact with a re-runnable baker, as the light
  planes are (packed binary16).

### Reuse before writing

GUI.Forms and STXlib already carry most of what a material look needs.
Extend these rather than writing a private copy:

| Need | Use |
|---|---|
| Height-field relief, dithered bulge, rise and dent | the `relief` and `bulge` primitives |
| Sheen, satin, lamp highlights | `sheen`, `light_map`, the light planes |
| Noise, fields, convolution | `stxlib::conv` (never a vendored copy) |
| Resampling | STXlib's and GUI.Forms' scaling |
| Text | GUI.Forms text (shaping, fallback, scale, localisation) |
| Sound | GUI.Forms Audio (`AudioClip`, `AudioEngine`) |
| Frames | the live-surface pacer and preview availability |

A second copy of an algorithm GUI.Forms owns (a resampler, a CONV, a lighting
model, a text stamper) is a finding, even when it works.

### Pixels

- **1:1 device pixels.** Render at the window's device size and scale. Never
  render at a fixed design size and resample to the window: text softens,
  grain aliases, and a non-matching aspect stretches the scene. A look is only
  judged at 1:1.
- **Text is text.** Labels go through GUI.Forms text, as controls or overlay
  text. No pre-rasterised glyph or lettering masks in the scene.
- **One continuous ground.** A material that runs under several parts is
  sampled in window device coordinates, so each part shows the window's ground
  at that place. Never map a whole bake into each part's rectangle; neighbours
  then show seams and small parts get the whole board squeezed in.
- **Output goes out opaque.** Window and live-surface buffers are opaque.
  Internal part blending is fine; handing the compositor blend-marked buffers
  is not.

### Motion and cost

- **Retained mode.** Lay out on change, never per event. A pointer move arms
  the pacer; it does not re-arrange a whole scene. Move the parts that moved.
- **Pacing.** Animated or interactive surfaces are paced by the live-surface
  pacer (or hold a publish need under preview availability). No private
  timers for frames.
- **Nothing before the application exists.** No static catalogues that bake,
  solve or decode at load time. Bake, solve and decode on first use, off the
  window's creation path, under the paint-first rule.
- **Assets on demand.** Fonts, masks and recordings load when first needed.

### Colour

- Follow GUI.Forms' colour rules: ground luminance, polarity, the contrast
  targets, the gold accent kept apart from user colour.
- Texture can carry legibility on darker grounds. If a look departs from the
  numeric targets, say so in the theme's notes with the reason; the
  maintainers rule on it.

### Portable and clean

- Every host: no macOS-only calls (`_NSGetExecutablePath`), no `#ifdef` for one
  host in a theme or its scene. Use GUI.Forms' host services.
- No personal or machine paths (`/Users/…`, a build host's name) in anything
  that lands, AGENTS.md and scripts included. Use the documented placeholders.
- No local build scripts that pin a private workspace.
- Assets carry their licences, and the licence must allow the destination's
  licence (Pocket Reference is MIT). Record provenance for third-party files.
- Commit the theme. An uncommitted theme in a lab folder can be lost.

## Acceptance

A start or a take-over is accepted with these recorded in its notes:

| Check | Figure |
|---|---|
| Loads at run time in two programs | yes, by `--theme` |
| Theme-knows-no-control | no control class, ID or control number in sheet or primitive |
| Pixels | rendered at device size; text through GUI.Forms text |
| Pointer move | arms the pacer; no layout |
| Hover and press frame | time on the M4, against the stated budget |
| Live resize | behaviour described and timed |
| First paint | within the paint-first rule; launch cost measured |
| Contrast | measured pairs, and any departure explained |
| Hosts | built and run on macOS, Windows and Linux |
| Tests | class tests for the new primitives or parameters |

## Lessons from the first material themes

Nacre (a creased pearl and paper sheet over keys) and Euclid (a chalk and slate
construction board) were the first starts to reach an art style close to the
theming principles. What made them good, and should be repeated:

- the sheet is solved, not drawn, and a press reuses stored shapes instead of
  solving again;
- only changed areas are re-lit and redrawn, and the live-surface lease's
  buffer-age protocol is used correctly;
- the solver's deliberately restricted form, a sheet that cannot fold over
  itself, is the right trade where self-folds cannot happen;
- the scenes use the pacer, GUI.Forms Audio and stock controls for input,
  focus and accessibility.

What had to be corrected at take-over: a fixed design size resampled to the
window, baked text masks, a vendored CONV and private lighting beside the
engine's, a primitive that switched on control numbers, a switcher that edited
the Gallery by stable ID and pixel bounds, generated sheets, a timer instead of
the pacer, start-up baking before the application existed, Mac-only calls, and
machine paths in the notes.
