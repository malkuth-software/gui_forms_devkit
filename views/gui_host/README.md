# GUI_Host

A patch of audio effects, played live from an input device to an output device. It is an
example shown inside Pocket Reference: the patch is GUI.Forms' `NodeCanvas` over a
`NodeGraph`, and the sound goes through `GUIForms::Audio`. The devkit's build of
Pocket Reference requires that component in the SDK.

## Using it

The patch opens with **Input** linked to **Output**, which passes the sound straight
through. **Start Audio** (F5) starts it, and nothing else does. With an input chosen, the
program first warns that a microphone near speakers can howl.

- **Add effect** (Ctrl+E, or a double-click on the canvas) adds an effect. **Look for
  effects** loads the plug-ins in the system's VST3 folders one by one to see what they hold,
  and **Choose file** loads one you pick; nothing is loaded before that. A build with no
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

## VST3 effects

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

### Editors

An effect's own editor opens in a window beside the patch, one for each effect; Edit again
raises it. The window holds a `ForeignView` and nothing else, and the plug-in's view lives in
the native parent it lends. A plug-in without an editor for the system shows its parameters
instead, and so does every plug-in in a build whose windows are not the system's own, or in a
program that does not call `gui_host_ready` from the window's `ready` callback.

The window takes the size the plug-in asks for, and follows a person's resizing as far as the
plug-in allows. Stopping the audio, taking the effect out, opening another patch and closing
GUI_Host close the editors first. A change to the route restarts the audio and leaves them
open, and so does a plug-in that asks for a restart itself, often from a control in its editor.

## Effects that crash or hang

Effects are code this program did not write, so their audio runs on an STXlib
`ManagedThread`, one for the whole chain, and not in the audio device's callback. An effect
that crashes there, or does not answer for two seconds, is taken out of the chain: the audio
stops, its node says what happened, and Start Audio plays the rest without it. It is not
called again while the program runs, and neither is any other effect of the same plug-in
file. Its editor's window goes with it (below). Each crash keeps a thread for the life of the
program. There are 8 unless the SDK was
built with another number, shared with other content; when none is left, starting the audio
says so.

The run asks the system for the priority of an audio thread and loses it the moment it is
given up. Where the system refuses, the effects play at normal priority, and Audio Settings
says so: it explains late blocks. The first start of the program can take some 200 ms.

The view such an effect leaves in its editor's window is not called again, not even to end
it. `ForeignView::abandon` gives it up with the place it was lent, and its window closes:

| System | What is left of it |
|---|---|
| Windows | Nothing: its windows get the system's own window procedure and are destroyed, and only what their own would have freed is lost. A view with windows of another thread or process is kept, hidden, until the program ends. |
| macOS | The system's window with everything in it, hidden, until the program ends. |
| X11 | Nothing: the X server destroys its windows. |

The price is delay: the output is at least one block behind the input, and more when the
device asks for several blocks at once. The status line shows it, and counts the blocks that
were not ready in time.

This does not cover everything. The program still ends, or goes wrong, when a plug-in

- crashes on the user interface's thread: while it loads, in its parameters or in its editor;
- crashes on a thread it made itself;
- calls `abort()` or lets a C++ exception escape;
- writes into memory that is not its own;
- goes on after its crash: its own threads, timers and hooks keep running, and so do windows
  it opened beside its editor;
- crashes while it holds a lock of the system, which then stays locked.

A plug-in that hangs on the user interface's thread hangs the whole program: nothing watches
that thread, and the plug-in is not taken out. Its editor, its parameters and its loading all
run there, and so does a wait for a lock that its crashed or hanging audio half holds.

## How it is made

| File | What it holds |
|---|---|
| `effect.hpp` | the effect interface, and the formats a build has |
| `patch_document` | the graph, its rules, its undo and the layout file |
| `effect_rack` | the running copy behind each effect node |
| `audio_plan` | the chain as it is played, with all its buffers |
| `chain_run` | the thread the chain plays on, and the hand-over to the device's callback |
| `audio_session` | the devices, the open stream and the run |
| `vst3/` | the VST3 adapter: finding and loading plug-ins, and one as an `Effect` |
| `vst3/native_editor` | an effect's editor in its window: lending, sizes and scale, and the end |
| `vst3/run_loop` | on X11, the plug-in's timers and descriptors on the window's loop |
| `vst3/native_view_*` | what differs between the systems for a view in a lent parent |
| `patch_canvas`, `patch_theme` | the canvas and its colours |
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
5. Undo and redo each change, by key and by menu.
6. Save, start a new patch, and open the file: the same patch, silent. Open a file that is
   not a layout: refused, and the patch stays.
7. Unplug the chosen device while it plays: silent, with the reason. Change the system's
   default device while it plays: the same.
8. In Audio Settings, apply another device while it plays, and one that does not work.
9. Do 2 to 5 with the keyboard alone, then with a screen reader: every node, port and cable
   has a name.
10. Look for effects, add one, and play through it. Move its parameters while it plays. Add a
    second copy, bypass each, and take them out and undo it.
11. Choose a file that is not a plug-in, an instrument, and a plug-in for another machine:
    each is refused with its reason.
12. Play through an effect that crashes, and one that hangs: the sound stops, the node says
    why, and Start Audio plays the rest. The program goes on.
13. Close the window, or leave the entry, while it plays: the sound stops and the program
    goes on.
14. Open an effect's editor, and Edit again: the same window comes forward. Open two effects'
    editors, and the editors of two copies of one effect. Turn a knob: it is heard.
15. Resize an editor that can be resized, and one that cannot. Have a plug-in change its own
    size. Move the editor to a screen of another scale.
16. With the editor open: stop the audio (the editor closes, then the sound), delete the
    effect and undo it, open another patch, and close GUI_Host. Close the editor itself while
    the sound plays: nothing is heard of it.
17. With the editor open, move a cable, and use a plug-in that changes its latency from its
    editor: the audio restarts and the editor stays.
18. With the editor open, have the effect crash, then hang: its window goes, the program goes
    on, and Edit says why there is no editor. Then close GUI_Host: Pocket Reference goes on.
19. On X11, watch an editor with moving meters and drop-down lists for a minute, close it, and
    open it again.
20. Open an effect that has no editor: its parameters are shown.
21. In Audio Settings while it plays, look for the line on normal priority: absent where the
    system gave the audio thread's.
