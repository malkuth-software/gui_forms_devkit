# GUI_Host

A patch of audio effects, played live from an input device to an output device. It is an
example shown inside Pocket Reference: the patch is GUI.Forms' `NodeCanvas` over a
`NodeGraph`, and the sound goes through `GUIForms::Audio`. The view is built only when the
SDK has the audio component.

## Using it

The patch opens with **Input** linked to **Output**, which passes the sound straight
through. **Start Audio** (F5) starts it, and nothing else does. With an input chosen, the
program first warns that a microphone near speakers can howl.

- **Add effect** (Ctrl+E, or a double-click on the canvas) adds an effect. A build with no
  effect format says so.
- Drag from an output to an input to run a cable. The patch is one chain: a port takes one
  cable, nothing is mixed or split, and nothing feeds itself. A cable that is refused says
  why above the patch.
- **Edit** (F2, or a double-click on a node) opens an effect's editor, or its parameters
  when it has none. On Input and Output it opens Audio Settings; on a missing effect, its
  repair.
- **Bypass** passes the sound round the selected effects and keeps their cables.
- A change to the route stops the sound at once and starts it again on the new route when
  that is whole. Moving a node changes nothing you hear.
- **Audio Settings** has separate output and input devices, the rate, the callback size and
  the buffering, and shows what the running stream really has. Apply returns to the settings
  before if the new ones do not start.

On a Mac, Command works for Control.

If a device goes, or the system moves the sound to another one, the audio stops and says
so. It never goes on with a device nobody chose.

## What a layout keeps

A `.guihost` file keeps the nodes with their places and names, which effect each stands for,
the cables and the view. It keeps no effect settings, sound, levels or devices, and never
the path of anything to load. A file is checked whole before it replaces the patch, and a
patch that was just opened is silent. An effect that is not found stays as a marked
placeholder with its cables.

## How it is made

| File | What it holds |
|---|---|
| `effect.hpp` | the effect interface, and the formats a build has |
| `patch_document` | the graph, its rules, its undo and the layout file |
| `effect_rack` | the running copy behind each effect node |
| `audio_plan` | what the audio thread runs, with all its buffers |
| `audio_session` | the devices, the open stream and the plan |
| `patch_canvas`, `patch_theme` | the canvas and its colours |
| `host_commands`, `host_root` | the commands, and the window they act on |

A plan is made on the UI thread while no stream is open, handed to the stream's handler
once, and let go after the stream has closed. A fault while it runs is silence from that
block on.

## Testing by hand

1. Open it: silent, Stopped, Input linked to Output. Read it in daylight and at night.
2. Start with an input: the warning comes first, and Cancel leaves it silent. Accept, and
   hear the input; the lamps follow. F5 is silent at once.
3. While it plays, move a node (nothing changes), then pull the cable off Output (silent),
   and put it back in the same drag (it plays again).
4. Drag Input's output, already linked, to another input: refused, with the reason.
5. Undo and redo each change, by key and by menu.
6. Save, start a new patch, and open the file: the same patch, silent. Open a file that is
   not a layout: refused, and the patch stays.
7. Unplug the chosen device while it plays: silent, with the reason. Change the system's
   default device while it plays: the same.
8. In Audio Settings, apply another device while it plays, and one that does not work.
9. Do 2 to 5 with the keyboard alone, then with a screen reader: every node, port and cable
   has a name.
10. Close the window, or leave the entry, while it plays: the sound stops and the program
    goes on.
