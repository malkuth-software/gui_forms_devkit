# {{title}}: instructions for agents

{{title}} is a GUI.Forms application built against the prebuilt GUI.Forms
SDK with gui_forms_devkit (the commit `harness.lock` pins, checked out at
`.devkit/`).

## House style

Read `.devkit/HOUSE_STYLE.md` in full before writing code: it is the house
style GUI.Forms itself is written in, sections ordered by importance.
`python3 build.py check` checks the mechanical part; where a check and
HOUSE_STYLE.md disagree, HOUSE_STYLE.md wins.

## Building on GUI.Forms

Follow house style. GUI.Forms and the programs built on it are retained mode. Keep
immediate-mode paradigms to the situations where their use is obvious and
sensible, such as games that must update constantly. Most programs should
follow the behaviour of the reference application code, GUI.Forms'
`LinkPage`: the SDK installs its sources at
`.sdk/gui-forms-sdk/share/GUIForms/reference/link_page/`, and
`tests/interaction_tests.cpp` holds its checks.

- **Search first.** Before writing a control, look for one that already does
  the job: the GUI.Forms guide's control pages and API reference, and
  `include/gui_forms/controls/` in the SDK (`.sdk/gui-forms-sdk`).
- **The guide:** GUI.Forms `docs/user/custom-controls.md` ("Custom
  controls").
- **Animation and live content:** GUI.Forms `docs/user/animation-and-live-content.md`
  ("Animation and live content") says when to use an `AnimationTimer`, a
  `SubSurfaceHost` or a raw `LiveSurface`, and how. Worked examples: the
  devkit's Pocket Reference speed mockups, `pocket_reference/src/mockups/`
  (`speed_stage.hpp` is the smallest sub-surface pattern).
- **Paint planes are per control.** A child does not take its parent's
  plane. A child of an overlay-plane control (`PaintPlane::overlay`) that
  sets no plane draws in the content plane, beneath its parent: call
  `set_paint_plane` on every control that belongs above.
- **Over live content,** put what must stay visible (a toolbar, a help
  mark, a heads-up display over a game) in the overlay plane. A new live
  frame is copied to the window without repainting the content plane.
- **Size a live surface when its size changes, not on every arrange.**
  `arrange` runs again when a child is shown or hidden. Compare the device
  size before calling `LiveSurface::reconfigure`: it replaces the buffers
  and starts the frame generations again.
- **Layout sums must not go negative.** GUI.Forms stops the program on
  child bounds that are negative or not finite; it does not repair them.
  Clamp a subtraction from the available size at zero, and give the window
  a `minimum_size` the layout works at.
- **Look at a running program through its MCP** (launch it with
  `GUI_FORMS_MCP=shared`; GUI.Forms `docs/user/talk-to-a-program.md`),
  never by driving the screen. Measure with the invalidation overlay off
  and no MCP session holding the window.
- **Memory errors and undefined behaviour are defects,** tests included.

## Commands

| What | Command |
|---|---|
| Build and test | `python3 build.py --jobs 4` |
| Configure only (IDEs, compile commands) | `python3 build.py --configure-only` |
| Move to the newest green GUI.Forms in the pin | `python3 build.py --resolve` |
| Static checks (devkit.toml `[checks]` profile) | `python3 build.py check` |
| Python tests | `python3 -B -m unittest discover -s . -p "test_*.py"` |

Never pass `--allow-full-build` to get past the build guard: fix what it
names instead.
