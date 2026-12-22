#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Tests make_reference_text.py over the two roots it reads: a GUI.Forms
checkout and an installed SDK prefix, each a small fixture. The pack names the
GUI.Forms build the program is built against, and docs of another build are
refused. A checkout's written books come in whole: each kind of block and
inline mark, the contents' order, the address space and the phrasing table,
and an error, naming the file and line, for what the importer does not
understand."""
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

TOOL = Path(__file__).resolve().parent / "make_reference_text.py"
BOLD = "\x06"
ITALIC = "\x07"
CODE_ON = "\x01"
CODE_OFF = "\x02"
LINK_ON = "\x03"
LINK_MID = "\x04"
LINK_OFF = "\x05"

REGISTRY = '{"controls": [{"type": "button", "category": "Commands", "purpose": "Runs a command."}]}\n'
TOPIC = "Commands\n========\n\nThe command types.\n\n- :doc:`generated/gui_forms.button`\n"
BUTTON = "button\n======\n\n:gf_source: include/gui_forms/button.hpp\n\nA push button.\n"


def write_pages(api: Path) -> None:
    (api / "generated").mkdir(parents=True)
    (api / "library.commands.rst").write_text(TOPIC)
    (api / "generated/gui_forms.button.rst").write_text(BUTTON)


def run(root: Path, out: Path, *extra: str) -> subprocess.CompletedProcess[str]:
    return subprocess.run([sys.executable, "-B", str(TOOL), "--gui-forms", str(root), "--out", str(out), *extra],
                          capture_output=True, text=True)


def pack_line(out: Path) -> list[str]:
    return out.read_text(encoding="utf-8").splitlines()[0].split("\t")


class CheckoutRoot(unittest.TestCase):
    def setUp(self) -> None:
        self.directory = Path(tempfile.mkdtemp())
        self.root = self.directory / "gui_forms"
        write_pages(self.root / "docs/api")
        (self.root / "manifests").mkdir()
        (self.root / "manifests/controls.json").write_text(REGISTRY)
        (self.root / "CMakeLists.txt").write_text("project(GUIForms VERSION 1.0.5 LANGUAGES C CXX)\n")
        git = ["git", "-C", str(self.root), "-c", "user.name=test", "-c", "user.email=test@example.invalid"]
        subprocess.run(git[:3] + ["init", "-q"], check=True)
        subprocess.run(git + ["add", "-A"], check=True)
        subprocess.run(git + ["commit", "-q", "-m", "fixture"], check=True)
        self.commit = subprocess.run(git[:3] + ["rev-parse", "HEAD"], check=True, capture_output=True,
                                     text=True).stdout.strip()
        self.out = self.directory / "reference.txt"

    def tearDown(self) -> None:
        shutil.rmtree(self.directory, ignore_errors=True)

    def test_names_the_checkout_build(self) -> None:
        result = run(self.root, self.out)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(pack_line(self.out), ["@@pack", "1.0.5", self.commit[:12]])
        text = self.out.read_text(encoding="utf-8")
        self.assertIn("The book of GUI.Forms\n", text)
        self.assertNotIn("The book of GUI.Forms 1.0.5", text)
        self.assertIn("@@page\ttype/button", text)
        self.assertIn("@@page\ttopic/commands", text)

    def test_accepts_the_build_it_describes(self) -> None:
        result = run(self.root, self.out, "--version", "1.0.5", "--commit", self.commit)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(pack_line(self.out), ["@@pack", "1.0.5", self.commit[:12]])

    def test_refuses_another_version(self) -> None:
        result = run(self.root, self.out, "--version", "1.0.6")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("1.0.6", result.stderr)
        self.assertFalse(self.out.exists())

    def test_refuses_another_commit(self) -> None:
        other = "0" * 40 if not self.commit.startswith("0") else "1" * 40
        result = run(self.root, self.out, "--commit", other)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("commit", result.stderr)
        self.assertFalse(self.out.exists())


class SdkRoot(unittest.TestCase):
    COMMIT = "66a57f2d662d8189762dd96db55a2816b32843a9"

    def setUp(self) -> None:
        self.directory = Path(tempfile.mkdtemp())
        self.root = self.directory / "gui-forms-sdk"
        share = self.root / "share/GUIForms"
        write_pages(share / "docs/api")
        (share / "ledgers").mkdir(parents=True)
        (share / "ledgers/controls.json").write_text(REGISTRY)
        config = self.root / "lib/cmake/GUIForms"
        config.mkdir(parents=True)
        (config / "GUIFormsConfigVersion.cmake").write_text('set(PACKAGE_VERSION "1.0.5")\n')
        self.out = self.directory / "reference.txt"

    def tearDown(self) -> None:
        shutil.rmtree(self.directory, ignore_errors=True)

    def test_reads_the_installed_docs(self) -> None:
        (self.root / "share/GUIForms/docs/api/REVISION").write_text(self.COMMIT + "\n")
        result = run(self.root, self.out, "--version", "1.0.5")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(pack_line(self.out), ["@@pack", "1.0.5", self.COMMIT[:12]])
        self.assertIn("@@page\ttype/button", self.out.read_text(encoding="utf-8"))

    def test_takes_the_commit_from_the_build(self) -> None:
        result = run(self.root, self.out, "--commit", self.COMMIT)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(pack_line(self.out), ["@@pack", "1.0.5", self.COMMIT[:12]])

    def test_without_a_commit_says_so(self) -> None:
        result = run(self.root, self.out)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("--commit", result.stderr)

    def test_refuses_an_sdk_of_another_version(self) -> None:
        result = run(self.root, self.out, "--version", "1.0.4", "--commit", self.COMMIT)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("1.0.4", result.stderr)

    def test_refuses_a_root_without_inputs(self) -> None:
        result = run(self.directory, self.out, "--commit", self.COMMIT)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("no GUI.Forms reference inputs", result.stderr)


class ListTables(unittest.TestCase):
    """A list-table row whose cell is only "-" (a type with no summary on a
    library page) gives an empty cell: the name before it keeps no "-"."""

    def test_an_empty_cell_stays_empty(self) -> None:
        sys.path.insert(0, str(TOOL.parent))
        try:
            import make_reference_text
        finally:
            sys.path.pop(0)
        text = ("Related types\n-------------\n\n.. list-table::\n   :class: autosummary longtable\n"
                "   :widths: 35 65\n\n"
                "   * - ``ApplicationConfig``\n     - Everything an application is made with.\n"
                "   * - ``ApplicationResult``\n     -  \n"
                "   * - ``ApplicationWindow``\n     -\n\n")
        rows = [line.split("\t") for line in make_reference_text.Page(text).render() if line.startswith("tr\t")]
        self.assertEqual(len(rows), 3)
        self.assertEqual(rows[0][2], "Everything an application is made with.")
        for row in rows[1:]:
            self.assertEqual(len(row), 3)
            self.assertFalse(row[1].rstrip().endswith("-"), row)
            self.assertEqual(row[2], "")


# ---------------------------------------------------------------- the book

GUIDE_INDEX = """(user)=
# GUI.Forms user guide

This guide is an overview; details are in the [API reference](../api/index).

```{toctree}
:caption: Getting started
:maxdepth: 1

first-window
```

```{toctree}
:caption: Advanced usage
:maxdepth: 1

painting
```
"""

FIRST_WINDOW = """# Your first window

A window is a form. Version {{ gf_version }} names it.

## Make the form

Write `form.xml` with **bold** words, *italic* words and a [link to painting](painting.md#the-frame).
See {doc}`painting` and {ref}`frame-label`, the file {src}`include/gui_forms/window.hpp`, and
[the site](https://example.invalid/page).

- one
  continued
  - nested
- two

1. first
2. second

```{note}
A form is data.
```

```{warning}
Do not relayout per event.
```

> Quoted words.

```{figure} ../_static/stages.svg
:alt: The stages
:width: 100%

The stages of a frame.
```

![A lone image](diagram.svg)

```{gf-preview} controls/button
:alt: A button.
```

| Windows Forms | GUI.Forms |
|---|---|
| `Control.Invalidate()` | `invalidate(Dirty::paint)` with `a|b` kept |
| `OnPaint` | a paint routine |

```{list-table}
:header-rows: 1

* - Name
  - Meaning
* - one
  - the first
```

```cpp
int main() {
\treturn 0;
}
```
"""

PAINTING = """# Painting

(frame-label)=
## The frame

The frame turns marks into pixels.

### Presenting

Copies to the screen.

## The frame

A second heading of the same name.
"""

STXC = "# STXC integrity: the proof\n\nWhat GUI.Forms claims.\n\n## Claims\n\nNone without a mechanism.\n"
BUILDING = "# Build from source\n\n```{toctree}\n:hidden:\n\nfast-builds\n```\n"
FAST = "# Fast builds\n\nUse the cache.\n"
RELEASE = "# Release notes\n\n```{toctree}\n:maxdepth: 1\n\nunreleased\n```\n"
UNRELEASED = "# Unreleased\n\n```{include} ../../NOTES.md\n```\n"
NOTES = "Included notes.\n"
DEV = "# Contributing\n\nHow to contribute.\n"
TYPE_PAGE = """gui_forms::Window
=================

:gf_source: include/gui_forms/window.hpp

.. cpp:namespace:: gui_forms

.. cpp:class:: Window final

   A window.

   .. rubric:: Methods

   .. cpp:function:: void show()

      Shows it.

   .. cpp:function:: void show(bool focused)

      Shows it, focused or not.
"""
BOOK_REGISTRY = ('{"controls": [{"type": "Window", "category": "Windows", "purpose": "A window.", '
                 '"winforms": "Form"}]}\n')


class Book(unittest.TestCase):
    """The written books: what the importer brings from docs/, the contents
    in their order, the inline marks kept, the address space, the phrasing
    table, and an error for whatever it does not understand."""

    def setUp(self) -> None:
        self.directory = Path(tempfile.mkdtemp())
        self.root = self.directory / "gui_forms"
        docs = self.root / "docs"
        (docs / "api/generated").mkdir(parents=True)
        (docs / "api/library.windows.rst").write_text("Windows\n=======\n\nThe window types.\n")
        (docs / "api/generated/gui_forms.Window.rst").write_text(TYPE_PAGE)
        files = {"user/index.md": GUIDE_INDEX, "user/first-window.md": FIRST_WINDOW, "user/painting.md": PAINTING,
                 "integrity/STXC.md": STXC, "building/index.md": BUILDING, "building/fast-builds.md": FAST,
                 "release/index.md": RELEASE, "release/unreleased.md": UNRELEASED, "dev/index.md": DEV}
        for name, text in files.items():
            (docs / name).parent.mkdir(parents=True, exist_ok=True)
            (docs / name).write_text(text)
        (self.root / "NOTES.md").write_text(NOTES)
        (self.root / "manifests").mkdir()
        (self.root / "manifests/controls.json").write_text(BOOK_REGISTRY)
        (self.root / "CMakeLists.txt").write_text("project(GUIForms VERSION 1.0.9 LANGUAGES C CXX)\n")
        self.out = self.directory / "reference.txt"

    def tearDown(self) -> None:
        shutil.rmtree(self.directory, ignore_errors=True)

    def write(self, *extra: str) -> str:
        result = run(self.root, self.out, "--commit", "0123456789ab", *extra)
        self.assertEqual(result.returncode, 0, result.stderr)
        return self.out.read_text(encoding="utf-8")

    def section(self, text: str, name: str) -> list[str]:
        body = text.split(f"\n{name}\n", 1)[1]
        return body.split("\n@@", 1)[0].split("\n")

    def page(self, text: str, page_id: str) -> list[str]:
        body = text.split(f"\n@@page\t{page_id}\n", 1)[1]
        return body.split("\n@@page\t", 1)[0].split("\n")

    def test_contents_in_the_books_order(self) -> None:
        text = self.write()
        tops = [row.split("\t")[2] for row in self.section(text, "@@tree") if row.split("\t")[0] in ("0", "1")]
        self.assertEqual(tops, ["GUI.Forms", "User guide", "Controls", "Library", "All types, A to Z",
                                "Building", "Development", "Release notes"])
        rows = self.section(text, "@@tree")
        guide = rows.index("1\tgroup/guide\tUser guide\tbook")
        self.assertEqual(rows[guide + 1], "2\tgroup/guide/getting-started\tGetting started\tbook")
        self.assertEqual(rows[guide + 2], "3\tdoc/guide/first-window\tYour first window\tpage")
        self.assertIn("2\tdoc/building/fast-builds\tFast builds\tpage", rows)

    def test_lists_notes_and_figures(self) -> None:
        lines = self.page(self.write(), "doc/guide/first-window")
        self.assertIn("li\t0\tone continued", lines)
        self.assertIn("li\t1\tnested", lines)
        self.assertIn("li\t0\tfirst", lines)
        self.assertIn("note\tnote\tA form is data.", lines)
        self.assertIn("note\twarning\tDo not relayout per event.", lines)
        self.assertIn("note\tquote\tQuoted words.", lines)
        self.assertIn("image\t../_static/stages.svg\tThe stages of a frame.", lines)
        self.assertIn("image\tdiagram.svg\tA lone image", lines)
        self.assertIn("fig\tbutton\tA button.", lines)
        self.assertIn("code\t    return 0;", lines)

    def test_inline_marks_are_kept(self) -> None:
        lines = self.page(self.write(), "doc/guide/first-window")
        paragraph = next(line for line in lines if line.startswith("p\tWrite "))
        self.assertIn(CODE_ON + "form.xml" + CODE_OFF, paragraph)
        self.assertIn(BOLD + "bold" + BOLD, paragraph)
        self.assertIn(ITALIC + "italic" + ITALIC, paragraph)
        self.assertIn(LINK_ON + "doc/guide/painting#the-frame" + LINK_MID + "link to painting" + LINK_OFF, paragraph)
        self.assertIn(LINK_ON + "doc/guide/painting" + LINK_MID + "Painting" + LINK_OFF, paragraph)
        self.assertIn(LINK_ON + "doc/guide/painting#the-frame" + LINK_MID + "The frame" + LINK_OFF, paragraph)
        self.assertIn(CODE_ON + "include/gui_forms/window.hpp" + CODE_OFF, paragraph)
        self.assertIn(LINK_ON + "https://example.invalid/page" + LINK_MID + "the site" + LINK_OFF, paragraph)
        self.assertIn("p\tA window is a form. Version 1.0 names it.", lines)
        self.assertIn("tr\t" + CODE_ON + "Control.Invalidate()" + CODE_OFF + "\t" + CODE_ON
                      + "invalidate(Dirty::paint)" + CODE_OFF + " with " + CODE_ON + "a|b" + CODE_OFF + " kept", lines)
        self.assertIn("th\tName\tMeaning", lines)
        self.assertIn("p\tIncluded notes.", self.page(self.write(), "doc/release/unreleased"))

    def test_one_address_for_every_page_section_and_symbol(self) -> None:
        text = self.write()
        rows = [row.split("\t") for row in self.section(text, "@@addresses")]
        by_address = {row[1]: row for row in rows}
        self.assertEqual(len(by_address), len(rows), "an address repeats")
        self.assertEqual(by_address["gui.forms.guide.first-window"][2:4], ["doc/guide/first-window", ""])
        self.assertEqual(by_address["gui.forms.guide.painting.the-frame"][2:4], ["doc/guide/painting", "the-frame"])
        self.assertEqual(by_address["gui.forms.guide.painting.the-frame.presenting"][3], "presenting")
        self.assertEqual(by_address["gui.forms.guide.painting.the-frame-2"][3], "the-frame-2")
        self.assertEqual(by_address["gui_forms::Window"][2:7], ["type/Window", "", "class", "Window",
                                                                 "gui_forms::Window"])
        self.assertEqual(by_address["gui_forms::Window::show"][3], "show")
        self.assertEqual(by_address["gui_forms::Window::show-2"][3:7], ["show-2", "function", "show",
                                                                         "gui_forms::Window::show"])
        self.assertNotIn("gui.forms.stxc.claims", by_address)
        # Every page has its row, and every heading or signature with an
        # anchor has one, so the reader puts every block in a section.
        places = {(row[2], row[3]) for row in rows}
        page_id = ""
        for line in text.split("\n@@page\t", 1)[1].split("\n"):
            fields = line.split("\t")
            if line.startswith("@@page\t"):
                page_id = fields[1]
                self.assertIn((page_id, ""), places)
            elif not page_id:
                page_id = fields[0]
                self.assertIn((page_id, ""), places)
            elif fields[0] in ("h2", "h3", "sig") and len(fields) > 1 and fields[1]:
                self.assertIn((page_id, fields[1]), places, line)

    def test_phrasing_from_porting_tables_and_the_registry(self) -> None:
        rows = self.section(self.write(), "@@phrasing")
        self.assertIn("phrase\tControl.Invalidate\tgui.forms.guide.first-window.make-the-form\t"
                      "porting table, Make the form", rows)
        self.assertIn("phrase\tForm\tgui_forms::Window\tcontrol registry: the Windows Forms counterpart of Window",
                      rows)

    def test_stxlib_pages_when_given(self) -> None:
        stxlib = self.directory / "stxlib_docs"
        stxlib.mkdir()
        (stxlib / "index.md").write_text("# STXlib documentation\n\n- [Modules](modules.md)\n")
        (stxlib / "modules.md").write_text("# Modules\n\nThe modules.\n")
        text = self.write("--stxlib", str(stxlib))
        self.assertIn("1\tgroup/stxlib\tSTXlib\tbook", self.section(text, "@@tree"))
        self.assertIn(LINK_ON + "doc/stxlib/modules" + LINK_MID + "Modules" + LINK_OFF,
                      "\n".join(self.page(text, "group/stxlib")))

    def refused(self, name: str, text: str, wanted: str) -> None:
        (self.root / "docs/user" / name).write_text(text)
        result = run(self.root, self.out, "--commit", "0123456789ab")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn(wanted, result.stderr)
        self.assertFalse(self.out.exists())

    def test_glossary_term_role_spans_and_raw(self) -> None:
        (self.root / "docs/user/painting.md").write_text(
            PAINTING + "\n```{glossary}\nsettle\n  The step that decides each control once.\n```\n\n"
            "The {term}`settle` runs first; <span class=\"proof-gate\">Gate</span> stays as text.\n\n"
            "```{raw} html\n<div id=\"map\"></div>\n```\n")
        lines = self.page(self.write(), "doc/guide/painting")
        self.assertIn("dt\tsettle\t" + BOLD + "settle" + BOLD, lines)
        self.assertIn("dd\tThe step that decides each control once.", lines)
        self.assertIn("p\tThe settle runs first; Gate stays as text.", lines)
        self.assertIn("note\tnote\tThis view is interactive and is shown on the documentation site.", lines)

    def test_html_tables_and_formulas(self) -> None:
        (self.root / "docs/user/painting.md").write_text(
            PAINTING + '\n<div class="c" tabindex="0">\n<table>\n<thead><tr><th scope="col">Task</th><th>A &amp; B</th></tr>'
            '</thead>\n<tbody>\n<tr><th scope="row">Loads a_b*?</th><td class="cost"><b>Yes</b><br><code>Load<wbr>er</code>'
            ' runs</td></tr>\n</tbody></table></div>\n\nAfter the table.\n\n'
            '<div style="x"><math aria-label="One less two."><mn>1</mn></math></div>\n\nThe\n<a href="../_static/x.html">widget list</a> has two.\n\n'
            'A {cpp:class}`gui_forms::Window` and {download}`the samples <../_static/r.csv>`.\n')
        lines = self.page(self.write(), "doc/guide/painting")
        self.assertIn("th\tTask\tA & B", lines)
        self.assertIn(f"tr\tLoads a_b*?\t{BOLD}Yes{BOLD}: {CODE_ON}Loader{CODE_OFF} runs", lines)
        self.assertIn("p\tAfter the table.", lines)
        self.assertIn("note\tquote\tOne less two.", lines)
        self.assertIn("p\tThe widget list (on the documentation site) has two.", lines)
        self.assertIn(f"p\tA {CODE_ON}gui_forms::Window{CODE_OFF} and the samples (on the documentation site).", lines)

    def test_html_it_does_not_know_is_an_error(self) -> None:
        self.refused("painting.md", PAINTING + "\n<details><summary>x</summary></details>\n", "the HTML tag <details>")

    def test_a_figure_after_a_short_first_paragraph(self) -> None:
        # A page whose first long paragraph is a lone figure: the figure is an
        # image line, and the page's card takes its words from the paragraphs.
        (self.root / "docs/user/painting.md").write_text(PAINTING.replace(
            "# Painting\n", "# Painting\n\nShort lead line here.\n\n![The frame, step by step](diagrams/frame.svg)\n", 1))
        text = self.write()
        lines = self.page(text, "doc/guide/painting")
        self.assertIn("image\tdiagrams/frame.svg\tThe frame, step by step", lines)

    def test_an_unknown_directive_names_its_file_and_line(self) -> None:
        self.refused("painting.md", PAINTING + "\n```{mermaid}\ngraph\n```\n", "docs/user/painting.md:16")

    def test_an_unknown_role_is_an_error(self) -> None:
        self.refused("painting.md", PAINTING + "\nSee {kbd}`Ctrl`.\n", "the role {kbd}")

    def test_an_inline_image_is_an_error(self) -> None:
        self.refused("painting.md", PAINTING + "\nText ![x](y.svg) more.\n", "an image inside a line")

    def test_an_unknown_substitution_is_an_error(self) -> None:
        self.refused("painting.md", PAINTING + "\nThe {{ gf_nothing }} number.\n", "gf_nothing")


if __name__ == "__main__":
    unittest.main()
