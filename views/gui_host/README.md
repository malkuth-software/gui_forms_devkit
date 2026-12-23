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
  +12 dB) is built in. **Look for effects** reads the description of each plug-in in the
  system's VST3 folders, and **Choose file** reads one you pick; at the end it says how many
  it looked at and why each kind was refused. This version opens no plug-in (see below).
- Drag from an output to an input to run a cable. The patch is one chain: a port takes one
  cable, nothing is mixed or split, and nothing feeds itself. A cable that is refused says
  why above the patch.
- **Edit** (F2, or a double-click on a node) opens an effect's parameters. On Input and
  Output it opens Audio Settings; on a missing effect, why it is missing, with Remove and Keep.
- **Bypass** passes the sound round the selected effects and keeps their cables.
- **Undo** takes back the last change, to the patch or to an effect's values: a Bypass, or
  one parameter. A drag of a parameter's control is one change, and so are the steps of
  a key held on it, until it is let go, and a turn of the wheel (notches less than 0.6 s
  apart: the wheel has no end of its own). Undo of a value waits, saying why, while the
  effects do not answer. Undo and Redo work while an
  effect's parameters are open; the panel shows the value taken back, and closes when its
  effect goes. A value an effect refuses is shown as refused beside the one it holds.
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
| `gui_host_effects` | the effects that can be placed, and the plug-ins looked at and refused, with the kind and the reason, and the last search's summary |
| `gui_host_patch` | the patch as data: nodes with keys, instances, places, ports, bypass and state (and why), cables, the route, the audio's state, the undo depth |
| `gui_host_settings` | one effect's parameters by name, with unit, range and value |
| `gui_host_edit` | a list of changes (place, move, remove, connect, disconnect, bypass, set), applied as one undo step, or none of them when one is refused |

A change through `gui_host_edit` goes through the same calls as the same change by hand, so the
window shows it at once, Undo takes it back, and a refused cable gets the window's own reason.
Changes by hand and by a model are in one undo list, in the order they were made; a model's
list, its values with it, is one step, and a value an effect refuses refuses the whole list.
While the window is waiting for a person (a question, a panel other than an effect's
parameters, a file dialog, a drag), edits are refused and the reply says what is in the way,
in the window's own words. While the effects do not answer, values are neither set nor read,
with the sentence the window gives for opening an effect then.

## What a layout keeps

A `.guihost` file keeps the nodes with their places and names, which effect each stands for,
the cables, the view, and each effect's settings: its bypass, and each parameter's value under
the parameter's name, in its unit, as plain text. It keeps no sound, levels or devices, and
never the path of anything to load. A file is checked whole before it replaces the patch, and
a patch that was just opened is silent.

Opening a layout gives every effect what was saved before any sound plays. A parameter the
file lacks, a name the effect no longer has, a value in another unit or out of range, does not
refuse the file: that one setting starts at its default, and one sentence says which could not
be restored. An effect that is not found stays as a marked placeholder with its cables, and
keeps its saved settings, so saving again loses nothing. A new patch, or a file from an older
GUI_Host (version 1, which kept no settings), starts every effect at its own defaults, not
bypassed. Either way there is nothing to undo.

A changed value or bypass marks the patch unsaved, like a change to the graph, and undoing
back to what was saved marks it saved again. Files are version 2; a GUI_Host that reads only
version 1 refuses a version 2 file whole, saying a version it cannot read wrote it, and
changes nothing.

## VST3 effects

GUI_Host will play only VST3 effects made for it with the GUI.Forms plug-in kit, so that a
person, and any assistant they allow through the MCP, can see and control everything an effect
does. A plug-in is to be opened only once it has answered on the kit's port, asked for on a
contained run, and that is not built yet. So this version opens no plug-in at all: it reads
the description in each bundle (`Contents/Resources/moduleinfo.json`) and answers.

- A plug-in whose audio effects carry no sub category `GUI.Forms 1`, an ordinary VST3 effect
  among them, is refused with a sentence that says so and that it still works in other music
  programs.
- A plug-in with the mark is told that this version of GUI Host cannot open plug-ins yet.
- A layout that names a VST3 effect opens with it as a missing placeholder, saying why; Edit
  on it offers Remove and Keep.

None of a plug-in's code runs, so nothing of it can crash or hang this program. This is a
check of what a plug-in says of itself, not a protection: a file can claim anything.

The folders searched are the format's standard ones:

| System | Folders |
|---|---|
| Windows | `%LOCALAPPDATA%\Programs\Common\VST3`, `%CommonProgramFiles%\VST3` |
| macOS | `~/Library/Audio/Plug-Ins/VST3`, `/Library/Audio/Plug-Ins/VST3`, `/Network/Library/Audio/Plug-Ins/VST3` |
| Linux | `~/.vst3`, `/usr/local/lib64/vst3`, `/usr/local/lib/vst3`, `/usr/lib64/vst3`, `/usr/lib/vst3` |

The reading needs no Steinberg header. VST is a registered trademark of Steinberg Media
Technologies GmbH.

An effect's parameters are shown by GUI_Host itself, with their names, units and ranges.

## Effects that crash or hang

Effects are to be code this program did not write, so their audio runs on an STXlib
`ManagedThread`, one for the whole chain, and not in the audio device's callback, already
for the built-in ones. An effect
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

What this does not cover, for plug-ins once they are opened, is in
fix-5-6/plugin/DESIGN.md, section 3: the kit's contained run is what will hold their loading,
their interface and their parameters.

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
| `vst3/` | the VST3 format: the folders, the walk, and each bundle's answer, from its files |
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
   a node: three undos take them back, newest first. With the parameters open, turn the wheel
   over a parameter: one Ctrl+Z takes the whole turn back, and the panel shows it.
6. Set Trim's Gain to -20 dB and bypass it, save, start a new patch, and open the file: the
   same patch, silent, at -20 dB and bypassed; the first sound is not loud. Move the Gain and
   undo: the title loses its mark. Open a file that is
   not a layout: refused, and the patch stays.
7. Unplug the chosen device while it plays: silent, with the reason. Change the system's
   default device while it plays: the same.
8. In Audio Settings, apply another device while it plays, and one that does not work.
9. Do 2 to 5 with the keyboard alone, then with a screen reader: every node, port and cable
   has a name.
10. Add Trim, play through it and drag its Gain: no clicks, and one Undo takes the drag
    back. Stop and start, and pull a cable and put it back, with its Gain at -60 dB: no loud
    block. Add a second copy, bypass each, and take them out and undo it.
11. Choose a file that is not a plug-in, and an ordinary VST3 effect: each is refused with its
    reason, the ordinary one politely, by name. Look for effects with only ordinary ones
    installed: the end says how many, and that they keep working in other music programs.
12. Close the window, or leave the entry, while it plays: the sound stops and the program
    goes on.
13. Open an effect: its parameters are shown, with their units, and moving one is heard.
