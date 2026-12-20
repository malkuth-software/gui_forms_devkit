# Designing an app for models

Every GUI.Forms program can be driven over MCP. A model sees the windows as
an outline of nodes with stable IDs, acts on them semantically, waits for
the program to settle, and reads captures and inspection sections. The
built-in tools work the same in every program. This page is about the part
that differs per program: what the program tells a model about itself, and
how to make that good. Plan Paint, a raster editor built with GUI.Forms, is
the worked example throughout.

In UI Automation terms, the outline is the control view, stable IDs are
`AutomationId`s, and semantic actions are control patterns. Unlike UIA, the
program also describes its own domain, and GUI.Forms serves that
description as an MCP skill.

## What GUI.Forms generates

Each MCP session serves two skills (the `io.modelcontextprotocol/skills`
extension), generated when the session starts:

| Skill | Files | Made from |
|---|---|---|
| `skill://gui-forms/gui-forms-interface` | `SKILL.md`, `tools.md`, `inspect.md`, `controls/<family>.md` | the built-in tools' specs and help, the inspect sections, the control registry |
| `skill://<identity>/<name>` | `SKILL.md`, `commands.md`, `tools.md`, `tasks/<topic>.md` | the program's note, its commands, its own tools, its help topics |

`<identity>` is the program's MCP identity (`set_mcp_identity`, or
`app.<vendor>.<product>` from the program identity), and `<name>` is that
identity's last segment. A program cannot name another program's prefix or
`gui-forms/`. Nothing is read from disk at run time. The same inputs give
the same bytes, with no dates, stamps or paths, so a host that approves a
skill by its digests keeps that approval from run to run.

The program's skill has no registry of its own. Each file comes from
something the program already declares for its users and for the MCP
session:

- `SKILL.md`: the frontmatter comes from the identity, and the body is the
  note from `set_model_app_note`. The same note is the server's
  instructions and the `gui://app/note` resource.
- `commands.md`: every live `Command` by stable ID, as its
  `command_<id>` tool, with its marks.
- `tools.md`: each tool from `register_model_tool`, with its help and an
  example call taken from its schema.
- `tasks/<topic>.md`: one file per declared `HelpTopic`, holding the
  topic's prose and the commands and controls behind the stable IDs it
  links.

Content that belongs to no command, tool or topic goes in a static skill.
`register_model_skill` takes a name, a description, a body and files the
program embeds at build time. The skill is served under the program's own
prefix.

The five rules below make those files worth loading.

## 1. One note about the app's world

Write the note about the program's world, not a list of its tools. Its
units and coordinates, its objects and their states, and what an act
leaves behind. The tools describe themselves in `tools.md`. The note says
what a model cannot learn from any one tool. The note becomes the skill's
`SKILL.md`, the first file a model reads.

Plan Paint's note opens with its world:

> Plan Paint is a raster editor: one picture, a flat grid of RGBA pixels,
> in one window.

It then has one paragraph for each part of that world: the two coordinate
spaces (picture pixels and window points) and the conversion between
them, Primary and Alt, what an undo step is, what floats until committed,
which commands are destructive, and how to finish safely. A floating
shape is also named in every reply through `set_model_pending_state`. A
line that only routes to a tool belongs in `tools.md`.

## 2. Every dialog operation has a dialog-free route; every command is marked

A model cannot read a modal dialog's meaning from its pixels. Mark each
command that opens a dialog with `set_opens_dialog`. The snapshot and
`commands.md` then say so, and the model reads the dialog with `dialogs`
and answers it with `dialog_answer`. Where the operation takes arguments
(a size, a file name), also register a tool that does it without the
dialog. Plan Paint has `plan_paint_resize_image`, `plan_paint_new_image` and
`plan_paint_save` beside Resize, New and Save as.

Mark every command that discards work, replaces the document, writes
files or changes the system as destructive (`Command::set_declared_destructive`).
The first destructive act of a launch asks the user once. Mark a step
that only the user can take with `require_user_step`. Plan Paint keeps its
destructive list in one table and marks each `Command` as it is made
(`mark_command`), so a new command cannot miss the policy.

## 3. Domain tools carry their meaning in their schemas

A domain tool's description and schema are its documentation. They are
copied into `tools.md` word for word. State the units, the ranges and what
the call leaves behind. Make each call one undo step, so a model's mistake
costs one Undo. Make tools composable through `batch`: a whole drawing
can be one call of up to 512 steps. Each step can carry `expect` guards, so
the batch stops at the first step whose precondition fails.

Plan Paint's `plan_paint_draw` names every shape it draws in its schema's
enum. Its `plan_paint_sample` reads colours back, so a model can check a
drawing without a capture.

## 4. Help references stable IDs

Each `HelpTopic` becomes `tasks/<topic>.md`. A link whose destination is a
stable ID, `[Pencil](tool-2)`, resolves in that file to the command's tool
and marks, or to a control to find by ID. A topic without links still
becomes a task file, but a model must hunt for every control it names. Link
the commands and controls each topic talks about. The help stays the only
source: users read the same topic.

Plan Paint's help book keeps its prose and adds, for each topic, a stable
ID and a list of links. These are declared as `HelpTopic`s, and the book
shows only the prose:

```cpp
{"1. Make your first picture",
 "Click Pencil in Home, then hold the mouse button and move it on the white paper. …", true,
 "help.first-picture",
 "[Pencil](tool-2), [Brushes](brushes-gallery), [Palette](palette-gallery), [Undo](undo), "
 "[Redo](redo)"},
```

## 5. Dogfood with a field report

Hand a model the running program and a prompt that asks for a field report
rather than a verdict. The report should cover what it did, how the program
compared with other tool interfaces, where it hesitated or retried (with
the call and the response), what it missed, and where the documentation
disagreed with the server. For the skills, it should also cover how it
found them, which it loaded, and where a task file fell short. Plan Paint's
prompt is `packaging/mcp-kit/REVIEW_PROMPT.md`. Each round's reports
change the note, the marks, the tools or the help, never the built-in tools
for one program.

## Checklist

- [ ] The note describes the world: units, objects, states, what an act
      leaves behind.
- [ ] Every dialog-opening command is marked, and each argument-taking one
      has a dialog-free tool.
- [ ] Every command that loses work or writes outside the program is
      destructive, and every user-only step is marked.
- [ ] Every domain tool states its units and ranges and is one undo step.
- [ ] Every help topic links the stable IDs it talks about.
- [ ] A field report covers the skills, and its findings are folded back.
