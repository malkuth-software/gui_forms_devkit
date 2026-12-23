# GUI_Host

A patch of audio effects, played live from an input device to an output device. It is an
example shown inside Pocket Reference: the patch is GUI.Forms' `NodeCanvas` over a
`NodeGraph`, and the sound goes through `GUIForms::Audio`. The devkit's build of
Pocket Reference requires that component in the SDK.

## Using it

The patch opens with **Input** linked to **Output**, which passes the sound straight
through. **Start Audio** (F5) starts it, and nothing else does. With an input chosen, the
program first warns that a microphone near speakers can howl.

- **Add effect** (Ctrl+E, or a double-click on the canvas) adds an effect. **Trim** (-60 to
  +12 dB) is built in. **Look for effects** loads the plug-ins in the system's VST3 folders
  one by one to see what they hold, and **Choose file** loads one you pick; nothing is loaded
  before that. A build with no plug-in format offers only Trim, and says so.
- Drag from an output to an input to run a cable. The patch is one chain: a port takes one
  cable, nothing is mixed or split, and nothing feeds itself. A cable that is refused says
  why above the patch.
- **Edit** (F2, or a double-click on a node) opens an effect's parameters. On Input and
  Output it opens Audio Settings; on a missing effect, its repair.
- **Bypass** passes the sound round the selected effects and keeps their cables.
- **Undo** takes back the last change, to the patch or to an effect's values: a Bypass, or
  one parameter. A drag of a parameter's control is one change.
- A change to the route stops the sound at once and starts it again on the new route when
  that is whole. Moving a node changes nothing you hear.
- **Audio Settings** has separate output and input devices, the rate, the callback size and
  the buffering, and shows what the running stream really has. Apply returns to the settings
  before if the new ones do not start.

On a Mac, Command works for Control.

If a device goes, or the system moves the sound to another one, the audio stops and says
so. It never goes on with a device nobody chose.

## Through the MCP

While a GUI_Host window is open, Pocket Reference's MCP has four tools of GUI_Host's own, beside
the ones every GUI.Forms program has. Each acts on the GUI_Host window it names, else the active
one.

| Tool | What it does |
|---|---|
| `gui_host_effects` | the effects that can be placed, and the plug-ins looked at and refused, with the reason |
| `gui_host_patch` | the patch as data: nodes with keys, instances, places, ports, bypass and state (and why), cables, the route, the audio's state, the undo depth |
| `gui_host_settings` | one effect's parameters by name, with unit, range and value |
| `gui_host_edit` | a list of changes (place, move, remove, connect, disconnect, bypass, set), applied as one undo step, or none of them when one is refused |

A change through `gui_host_edit` goes through the same calls as the same change by hand, so the
window shows it at once, Undo takes it back, and a refused cable gets the window's own reason.
Changes by hand and by a model are in one undo list, in the order they were made; a model's
list, its values with it, is one step. While the window is
waiting for a person (a question, a panel, a file dialog, a drag), edits are refused and the
reply says what is in the way.

## What a layout keeps

A `.guihost` file keeps the nodes with their places and names, which effect each stands for,
the cables and the view. It keeps no effect settings, sound, levels or devices, and never
the path of anything to load. A file is checked whole before it replaces the patch, and a
patch that was just opened is silent. An effect that is not found stays as a marked
placeholder with its cables. Opening a layout, or a new patch, starts every effect at its own
initial values, not bypassed, with nothing to undo.

## VST3 effects

GUI_Host plays only VST3 effects made for it with the GUI.Forms plug-in kit, so that a person,
and any assistant they allow through the MCP, can see and control everything an effect does.
Before any of a plug-in's code runs, GUI_Host reads the description in its bundle
(`Contents/Resources/moduleinfo.json`): every audio effect in it must carry the sub category
`GUI.Forms 1`. Any other plug-in, an ordinary VST3 effect among them, is refused with a
sentence that says so and that it still works in other music programs. This is a check of
what a plug-in says of itself, not a protection: a file can claim anything.

Mono and stereo effects that take 32-bit samples. A mono effect hears the mean of both
channels and is heard in both. Side-chain inputs get silence. Instruments, MIDI and saved
plug-in settings are not supported, and an effect that does not fit is refused with the
reason. An effect starts with its own default settings each time.

The folders searched are the format's standard ones:

| System | Folders |
|---|---|
| Windows | `%LOCALAPPDATA%\Programs\Common\VST3`, `%CommonProgramFiles%\VST3` |
| macOS | `~/Library/Audio/Plug-Ins/VST3`, `/Library/Audio/Plug-Ins/VST3`, `/Network/Library/Audio/Plug-Ins/VST3` |
| Linux | `~/.vst3`, `/usr/local/lib64/vst3`, `/usr/local/lib/vst3`, `/usr/lib64/vst3`, `/usr/lib/vst3` |

The adapter in `vst3/` compiles against Steinberg's `vst3_pluginterfaces` headers alone,
which the build fetches at a fixed commit. `GUI_FORMS_DEVKIT_VST3_PLUGINTERFACES_DIR` names a
copy to use instead, for a build without a network, and `GUI_FORMS_DEVKIT_VST3=OFF` builds
without the adapter. VST is a registered trademark of Steinberg Media Technologies GmbH.

An effect's parameters are shown by GUI_Host itself, with their names, units and ranges. A
plug-in's own editor window is not opened.

## Effects that crash or hang

Effects are code this program did not write, so their audio runs on an STXlib
`ManagedThread`, one for the whole chain, and not in the audio device's callback. An effect
that crashes there, or does not answer for two seconds, is taken out of the chain: the audio
stops, its node says what happened, and Start Audio plays the rest without it. It is not
called again while the program runs, and neither is any other effect of the same plug-in
file. Each crash keeps a thread for the life of the
program. There are 8 unless the SDK was
built with another number, shared with other content; when none is left, starting the audio
says so.

The run plays at the system's normal priority, the same on every system. A block it does not
finish in time is silence, is counted on the status line, and lengthens the delay by one block;
a larger buffering in Audio Settings makes that rarer.

The price is delay: the output is at least one block behind the input, and more when the
device asks for several blocks at once. The status line shows it, and counts the blocks that
were not ready in time.

This does not cover everything. The program still ends, or goes wrong, when a plug-in

- crashes on the user interface's thread: while it loads or in its parameters;
- crashes on a thread it made itself;
- calls `abort()` or lets a C++ exception escape;
- writes into memory that is not its own;
- goes on after its crash: its own threads, timers and hooks keep running;
- crashes while it holds a lock of the system, which then stays locked.

A plug-in that hangs on the user interface's thread hangs the whole program: nothing watches
that thread, and the plug-in is not taken out. Its parameters and its loading both run
there, and so does a wait for a lock that its crashed or hanging audio half holds.

## How it is made

| File | What it holds |
|---|---|
| `effect.hpp` | the effect interface, and the formats a build has |
| `kit/` | the plug-in kit's author interface at its smallest, and Trim, written against it once |
| `built_in_format` | the kit's part inside GUI_Host: its effects made without a bundle |
| `patch_document` | the graph, its rules and the layout file |
| `patch_history` | the one undo list: the graph's steps and the effects' values, in order |
| `effect_rack` | the running copy behind each effect node |
| `audio_plan` | the chain as it is played, with all its buffers |
| `chain_run` | the thread the chain plays on, and the hand-over to the device's callback |
| `audio_session` | the devices, the open stream and the run |
| `vst3/` | the VST3 adapter: finding and loading plug-ins, and one as an `Effect` |
| `vst3/standard_mark` | whether a bundle says it was made with the GUI.Forms kit, read from its files alone |
| `patch_canvas`, `patch_theme` | the canvas and its colours |
| `patch_tools`, `host_tools` | the MCP tools' replies and edits, and their registration |
| `host_commands`, `host_root` | the commands, and the window they act on |

A plan is made on the UI thread while no stream is open, and its run is handed to the
stream's handler once. To stop, the stream closes first, then the run leaves the effects, and
only then is the plan let go. A fault while it plays is silence from that block on. The
callback never waits, locks or allocates.

## Testing by hand

1. Open it: silent, Stopped, Input linked to Output. Read it in daylight and at night.
2. Start with an input: the warning comes first, and Cancel leaves it silent. Accept, and
   hear the input; the lamps follow. F5 is silent at once.
3. While it plays, move a node (nothing changes), then pull the cable off Output (silent),
   and put it back in the same drag (it plays again).
4. Drag Input's output, already linked, to another input: refused, with the reason.
5. Undo and redo each change, by key and by menu. Drag a parameter, bypass an effect, move
   a node: three undos take them back, newest first.
6. Save, start a new patch, and open the file: the same patch, silent. Open a file that is
   not a layout: refused, and the patch stays.
7. Unplug the chosen device while it plays: silent, with the reason. Change the system's
   default device while it plays: the same.
8. In Audio Settings, apply another device while it plays, and one that does not work.
9. Do 2 to 5 with the keyboard alone, then with a screen reader: every node, port and cable
   has a name.
10. Add Trim, play through it and drag its Gain: no clicks, and one Undo takes the drag
    back. Look for effects, add one, and play through it. Move its parameters while it plays. Add a
    second copy, bypass each, and take them out and undo it.
11. Choose a file that is not a plug-in, an instrument, a plug-in for another machine, and an
    ordinary VST3 effect: each is refused with its reason, and the ordinary one politely, by
    name, before any of its code runs.
12. Play through an effect that crashes, and one that hangs: the sound stops, the node says
    why, and Start Audio plays the rest. The program goes on.
13. Close the window, or leave the entry, while it plays: the sound stops and the program
    goes on.
14. Open an effect: its parameters are shown, with their units, and moving one is heard.
