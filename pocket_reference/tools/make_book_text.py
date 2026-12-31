#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""The book's pages for Pocket Reference: GUI.Forms' written documentation
(the user guide with how GUI.Forms works and the STXC rules, the generated
control pages, building, development, release notes and, when given, STXlib's
pages) in the reference markup that
make_reference_text.py writes and reference_document.cpp reads.

The sources are MyST markdown. What this importer understands:

    blocks      ATX and setext headings, paragraphs, bullet and numbered lists
                (nested, with continuation lines), block quotes, pipe tables,
                fenced code (``` and ~~~), HTML comments, (label)= targets,
                thematic breaks, front matter
    directives  note, tip, warning, caution, important, attention, danger,
                hint, seealso, admonition; toctree; include; image, figure,
                gf-preview; list-table; glossary; raw (a line saying the view is on
                the site); code-block, code, sourcecode
    inline      code spans, **bold**, *italic* and _italic_, links (to
                another page of the book, an anchor, or outside it),
                autolinks, backslash escapes, {{ substitutions }}, the roles
                {src}, {doc}, {ref} and {term}, and <span> tags (their text kept)

Anything else stops the import with an error naming the file and the line:
nothing is dropped in silence. The book's inline code, bold, italic and links
are kept as the markup's inline marks.

It also keeps the book's address space (Writer): one address for every page,
every section under a heading and every symbol, written as the @@addresses
table. A page's address is a dotted path (gui.forms.guide.painting-and-damage),
a section's the page's path and the heading's slug
(gui.forms.guide.painting-and-damage.the-frame), a symbol's its C++ qualified
name (gui_forms::LiveSurface::try_acquire_write). An address that would repeat
takes "-2", "-3", ... in reading order.
"""
from __future__ import annotations

import re
from dataclasses import dataclass, field
from html.parser import HTMLParser
from pathlib import Path

# A paragraph that is only an image: ![alt](target "title").
LONE_IMAGE = re.compile(r"\s*!\[([^\]]*)\]\(([^)\s]+)[^)]*\)\s*")
CODE_ON = "\x01"
CODE_OFF = "\x02"
LINK_ON = "\x03"
LINK_MID = "\x04"
LINK_OFF = "\x05"
BOLD = "\x06"
ITALIC = "\x07"

# The deepest a toctree may nest, and an include: a page tree deeper than
# this is refused rather than walked.
MAXIMUM_TOCTREE_DEPTH = 16
MAXIMUM_INCLUDE_DEPTH = 4


class BookError(Exception):
    """Something in a source the importer does not understand, with where it is."""

    def __init__(self, source: str, line: int, message: str) -> None:
        super().__init__(f"{source}:{line}: {message}")


def clean(text: str) -> str:
    """Text with no tabs, newlines or marks of its own."""
    text = text.replace("\t", " ").replace("\n", " ").replace("\r", " ")
    return re.sub(r'[\x00-\x08\x0b-\x1f\x7f]', "", text)


def plain(marked: str) -> str:
    """Marked inline text without its marks or link targets, as the reader's
    runs_text gives it."""
    out: list[str] = []
    in_target = False
    for c in marked:
        if in_target:
            if c == LINK_MID:
                in_target = False
            continue
        if c == LINK_ON:
            in_target = True
            continue
        if c in (CODE_ON, CODE_OFF, LINK_OFF, BOLD, ITALIC):
            continue
        out.append(c)
    return "".join(out)


def heading_slug(text: str) -> str:
    """A heading's anchor and address segment, as MyST's heading anchors are
    made (the GitHub rule): lower case, every character but letters, digits,
    '_', '-' and spaces dropped, each space a '-'."""
    text = re.sub(r"[^a-z0-9_\- ]", "", text.strip().lower()).replace(" ", "-")
    return text or "section"


def slug(text: str) -> str:
    """A heading's or a file's address segment: lower case, letters, digits
    and '_', other runs as one '-'."""
    text = re.sub(r"`", "", text.lower())
    text = re.sub(r"[^a-z0-9_]+", "-", text).strip("-")
    return text or "section"


# ---------------------------------------------------------------- the address space and the markup writer

@dataclass
class Section:
    """A section a page opens: its rank (a heading's level; a signature's
    10 + its nesting), its anchor in the page, kind, plain title and, for a
    symbol, its qualified name."""
    rank: int
    anchor: str
    kind: str
    title: str
    symbol: str = ""


@dataclass
class PageText:
    """One page of markup, before it is placed in the book."""
    id: str
    title: str
    source: str = ""
    crumbs: list[tuple[str, str]] = field(default_factory=list)
    body: list[str] = field(default_factory=list)
    sections: list[Section] = field(default_factory=list)
    anchors: set[str] = field(default_factory=set)

    def anchor(self, wanted: str) -> str:
        """`wanted`, or wanted-2, -3, ... when the page has it already."""
        made = wanted
        number = 2
        while made in self.anchors:
            made = f"{wanted}-{number}"
            number += 1
        self.anchors.add(made)
        return made


class Writer:
    """The text being written: the contents tree, the address table and the
    pages, in reading order. Pages are added in the order of the address
    space (a page, then its sections, then the pages under it), so a subtree
    of the table is one run of rows."""

    def __init__(self) -> None:
        self.tree: list[str] = []
        self.rows: list[str] = []
        self.pages: list[str] = []
        self.taken: set[str] = set()
        self.reserved: dict[str, str] = {}

    def reserve(self, address: str, page_id: str) -> None:
        """Keeps `address` for the page `page_id` (a type's own page keeps its
        type's name though a library topic documents the type earlier)."""
        self.reserved[address] = page_id

    def unique(self, address: str, page_id: str) -> str:
        made = address
        number = 2
        while made in self.taken or (made in self.reserved and self.reserved[made] != page_id):
            made = f"{address}-{number}"
            number += 1
        self.taken.add(made)
        return made

    def tree_row(self, depth: int, page_id: str, label: str, icon: str) -> None:
        self.tree.append(f"{depth}\t{page_id}\t{clean(label)}\t{icon}")

    def add_page(self, page: PageText, depth: int, address: str, kind: str, dotted: str,
                 symbol: str = "") -> str:
        """Writes `page` and its address rows; returns the page's address.
        `dotted` is the dotted path its headings' addresses extend (the
        page's own address, or for a type's page, which a qualified name
        addresses, gui.forms.types.<type>)."""
        self.pages.append(f"@@page\t{page.id}")
        self.pages.append(f"title\t{clean(page.title)}")
        if page.source:
            self.pages.append(f"source\t{clean(page.source)}")
        for crumb_id, crumb_label in page.crumbs:
            self.pages.append(f"crumb\t{crumb_id}\t{clean(crumb_label)}")
        self.pages.extend(page.body)
        placed = self.unique(address, page.id)
        self.address_row(depth, placed, page.id, "", kind, page.title, symbol)
        # Open sections: (rank, dotted path or "" for a symbol).
        stack: list[tuple[int, str]] = []
        for section in page.sections:
            while stack and stack[-1][0] >= section.rank:
                stack.pop()
            parent_dotted = dotted
            for _, path in reversed(stack):
                if path:
                    parent_dotted = path
                    break
            if section.symbol:
                where = self.unique(section.symbol, page.id)
                stack.append((section.rank, ""))
            else:
                where = self.unique(parent_dotted + "." + heading_slug(section.title), page.id)
                stack.append((section.rank, where))
            self.address_row(depth + len(stack), where, page.id, section.anchor, section.kind, section.title,
                             section.symbol)
        return placed

    def address_row(self, depth: int, address: str, page_id: str, anchor: str, kind: str, title: str,
                    symbol: str) -> None:
        self.rows.append("\t".join([str(depth), address, page_id, anchor, kind, clean(plain(title)), symbol]))


# ---------------------------------------------------------------- substitutions

def read_substitutions(root: Path) -> dict[str, str]:
    """The numbers the pages name as {{ name }}, read from the files that hold
    them; a number a root does not hold is left out, and a page naming it
    is refused."""
    found: dict[str, str] = {}
    cmake = root / "CMakeLists.txt"
    if cmake.is_file():
        match = re.search(r"^\s*project\s*\(\s*GUIForms\s+VERSION\s+(\d+)\.(\d+)", cmake.read_text(), re.M)
        if match is not None:
            found["gf_version"] = f"{match.group(1)}.{match.group(2)}"
    # The header that defines the version: gf_abi_basic.h, or gf_abi.h itself
    # in a GUI.Forms without it.
    abi = root / "include/gui_forms/c/gf_abi_basic.h"
    if not abi.is_file():
        abi = root / "include/gui_forms/c/gf_abi.h"
    if abi.is_file():
        text = abi.read_text()
        major = re.search(r"^#define\s+GF_ABI_MAJOR\s+(\d+)u?\b", text, re.M)
        minor = re.search(r"^#define\s+GF_ABI_MINOR\s+(\d+)u?\b", text, re.M)
        if major is not None and minor is not None:
            found["gf_c_abi"] = f"{major.group(1)}.{minor.group(1)}"
    host = root / "include/gui_forms/host/types/host_capabilities/host_capabilities.hpp"
    if host.is_file():
        table = re.search(r"host_protocol_revisions\s*\{(.*?)\}\s*\};", host.read_text(), re.S)
        if table is not None:
            revisions = re.findall(r"\{\s*(\d+)U\s*,", table.group(1))
            if revisions:
                found["gf_host_protocol"] = revisions[-1]
    drawing = root / "include/gui_forms/drawing_c_api.h"
    if drawing.is_file():
        text = drawing.read_text()
        newest: tuple[int, int] | None = None
        for match in re.finditer(r"^#define\s+GD_ABI_VERSION_(\d+)_(\d+)\b", text, re.M):
            before = text[:match.start()].rstrip()
            comment = before[before.rfind("/*"):] if before.endswith("*/") else ""
            if re.search(r"\bprovisional\b", comment, re.I):
                continue
            version = (int(match.group(1)), int(match.group(2)))
            if newest is None or version > newest:
                newest = version
        if newest is not None:
            found["gf_drawing_abi"] = f"{newest[0]}.{newest[1]}"
    return found


# ---------------------------------------------------------------- inline text

PUNCTUATION = set("!\"#$%&'()*+,-./:;<=>?@[\\]^_`{|}~")
ROLE_AT = re.compile(r"\{([a-z][a-z0-9:_-]*)\}(`+)")
# A link to a page only the site has (its _static/ tools).
SITE_LINK_AT = re.compile(r'<a href="[^"]*_static/[^"]*">(.*?)</a>')
AUTOLINK_AT = re.compile(r"<((?:https?|mailto):[^>\s]+)>")
TITLE_TARGET = re.compile(r"^(.*?)\s*<([^<>]+)>$", re.S)
STRONG = re.compile(r"\*\*(?!\s)(.+?)(?<!\s)\*\*|__(?!\s)(.+?)(?<!\s)__")
EMPHASIS = re.compile(r"(?<![\w*])\*(?!\s)(.+?)(?<!\s)\*(?![\w*])|(?<![\w_])_(?!\s)(.+?)(?<!\s)_(?![\w_])")
HOLD_ON = ""
HOLD_OFF = ""
HELD = re.compile("(\\d+)")


class Links:
    """Where a link goes. Built once every page is known: the book's pages
    by their source path, their anchors and labels, and the API pages."""

    def __init__(self) -> None:
        # docs-relative path without suffix ("user/install") -> page id
        self.pages: dict[str, str] = {}
        self.titles: dict[str, str] = {}
        # page id -> {anchor}
        self.anchors: dict[str, set[str]] = {}
        # (label) -> (page id, anchor, title)
        self.labels: dict[str, tuple[str, str, str]] = {}
        self.types: set[str] = set()
        self.topics: set[str] = set()
        # links that leave the book or name an anchor no page has, said at the end
        self.notes: list[str] = []

    def api_page(self, path: str) -> str:
        name = path.rsplit("/", 1)[-1]
        if path.startswith("api/generated/gui_forms."):
            stem = name[len("gui_forms."):]
            return f"type/{stem}" if stem in self.types else ""
        if path.startswith("api/library."):
            stem = name[len("library."):]
            return f"topic/{stem}" if stem in self.topics else ""
        if path in ("api/index", "api/library"):
            return "group/library"
        if path == "api/controls":
            return "group/controls"
        return ""

    def resolve(self, target: str, here: str, page_here: str, source: str, line: int) -> str:
        """The markup target of a link written in the file `here` (docs-relative
        path without suffix) on the page `page_here`."""
        if re.match(r"^(?:https?|mailto|ftp):", target):
            return target
        path, _, anchor = target.partition("#")
        if not path:
            page_id = page_here
        else:
            joined = (Path(here).parent / path).as_posix()
            parts: list[str] = []
            for part in joined.split("/"):
                if part in ("", "."):
                    continue
                if part == "..":
                    if parts:
                        parts.pop()
                    continue
                parts.append(part)
            normal = "/".join(parts)
            normal = re.sub(r"\.(md|rst|html|txt)$", "", normal)
            page_id = self.pages.get(normal, "") or self.api_page(normal)
            if not page_id:
                self.notes.append(f"{source}:{line}: a link outside the book: {target}")
                return "docs:" + normal + (("#" + anchor) if anchor else "")
        if anchor and anchor not in self.anchors.get(page_id, set()) and not page_id.startswith(("type/", "topic/")):
            self.notes.append(f"{source}:{line}: no anchor {anchor} on {page_id}; the link opens the page")
            return page_id
        return page_id + (("#" + anchor) if anchor else "")


class Inline:
    """Turns one paragraph's MyST inline text into marked inline text."""

    def __init__(self, links: Links, substitutions: dict[str, str], here: str, page_id: str, source: str,
                 line: int) -> None:
        self.links = links
        self.substitutions = substitutions
        self.here = here
        self.page_id = page_id
        self.source = source
        self.line = line
        self.held: list[str] = []

    def fail(self, message: str) -> BookError:
        return BookError(self.source, self.line, message)

    def hold(self, marked: str) -> str:
        self.held.append(marked)
        return f"{HOLD_ON}{len(self.held) - 1}{HOLD_OFF}"

    def link(self, target: str, label_marked: str) -> str:
        made = self.links.resolve(target, self.here, self.page_id, self.source, self.line)
        return self.hold(LINK_ON + made + LINK_MID + label_marked + LINK_OFF)

    def role(self, name: str, body: str) -> str:
        found = TITLE_TARGET.match(body)
        label = found.group(1) if found is not None else ""
        target = found.group(2) if found is not None else body
        if name in ("src", "cpp:class"):
            return self.hold(CODE_ON + clean(label or target) + CODE_OFF)
        if name == "doc":
            made = self.links.resolve(target, self.here, self.page_id, self.source, self.line)
            page_id = made.partition("#")[0]
            shown = label or self.links.titles.get(page_id, target)
            return self.hold(LINK_ON + made + LINK_MID + clean(shown) + LINK_OFF)
        if name == "ref":
            if target not in self.links.labels:
                raise self.fail(f"{{ref}} names no label {target}")
            page_id, anchor, title = self.links.labels[target]
            made = page_id + (("#" + anchor) if anchor else "")
            return self.hold(LINK_ON + made + LINK_MID + clean(label or title) + LINK_OFF)
        if name == "term":
            # A glossary term: its words, as the reader sees them in the sentence.
            return self.hold(clean(label or target))
        if name == "download":
            # A file the site serves; the book says where it is.
            return self.hold(clean(label or target) + " (on the documentation site)")
        raise self.fail(f"the role {{{name}}} is not one the importer understands")

    def bracket_end(self, text: str, start: int) -> int:
        """The index of the ']' closing the '[' at `start`, or -1."""
        depth = 0
        index = start
        while index < len(text):
            c = text[index]
            if c == "\\":
                index += 2
                continue
            if c == "`":
                run = len(text[index:]) - len(text[index:].lstrip("`"))
                close = text.find("`" * run, index + run)
                index = (close + run) if close >= 0 else index + run
                continue
            if c == "[":
                depth += 1
            elif c == "]":
                depth -= 1
                if depth == 0:
                    return index
            index += 1
        return -1

    def convert(self, text: str, in_link: bool = False) -> str:
        # A <span class="..."> only colors a cell on the site; its text is the content.
        text = re.sub(r"</?span\b[^>]*>", "", text)
        pieces: list[str] = []
        index = 0
        n = len(text)
        while index < n:
            c = text[index]
            if c == "\\" and index + 1 < n and text[index + 1] in PUNCTUATION:
                pieces.append(self.hold(text[index + 1]))
                index += 2
                continue
            if c == "`":
                run = len(text[index:]) - len(text[index:].lstrip("`"))
                close = text.find("`" * run, index + run)
                while close >= 0 and close + run < n and text[close + run] == "`":
                    close = text.find("`" * run, close + run + 1)
                if close < 0:
                    pieces.append(c * run)
                    index += run
                    continue
                code = text[index + run:close]
                if code.startswith(" ") and code.endswith(" ") and code.strip():
                    code = code[1:-1]
                pieces.append(self.hold(CODE_ON + clean(code) + CODE_OFF))
                index = close + run
                continue
            if text.startswith("{{", index):
                close = text.find("}}", index + 2)
                name = text[index + 2:close].strip() if close >= 0 else ""
                if close < 0 or not re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*", name):
                    raise self.fail("a {{ substitution }} that is not closed or names nothing")
                if name not in self.substitutions:
                    raise self.fail(f"the substitution {{{{ {name} }}}} has no value in this checkout")
                pieces.append(self.hold(clean(self.substitutions[name])))
                index = close + 2
                continue
            role = ROLE_AT.match(text, index) if c == "{" else None
            if role is not None:
                run = len(role.group(2))
                start = role.end()
                close = text.find("`" * run, start)
                if close < 0:
                    raise self.fail(f"the role {{{role.group(1)}}} is not closed")
                pieces.append(self.role(role.group(1), text[start:close]))
                index = close + run
                continue
            if c == "!" and index + 1 < n and text[index + 1] == "[":
                raise self.fail("an image inside a line of text (an image must stand in its own paragraph)")
            if c == "[" and not in_link:
                end = self.bracket_end(text, index)
                if end > 0 and end + 1 < n and text[end + 1] == "(":
                    close = text.find(")", end + 2)
                    if close < 0:
                        raise self.fail("a link whose target is not closed")
                    target = text[end + 2:close].strip()
                    if target.startswith("<") and ">" in target:
                        target = target[1:target.index(">")]
                    else:
                        target = target.split()[0] if target.split() else ""
                    label = self.convert(text[index + 1:end], in_link=True)
                    pieces.append(self.link(target, label))
                    index = close + 1
                    continue
            if text.startswith("<a ", index):
                site = SITE_LINK_AT.match(text, index)
                if site is None:
                    raise self.fail("a raw HTML link that is not to a page of the site's _static/")
                pieces.append(self.hold(self.convert(site.group(1).rstrip(" \u2192"), in_link=True)))
                pieces.append(" (on the documentation site)")
                index = site.end()
                continue
            auto = AUTOLINK_AT.match(text, index) if c == "<" else None
            if auto is not None and not in_link:
                pieces.append(self.link(auto.group(1), clean(auto.group(1))))
                index = auto.end()
                continue
            pieces.append(c)
            index += 1
        joined = clean(re.sub(r"\s+", " ", "".join(pieces)).strip())
        joined = STRONG.sub(self.strong, joined)
        joined = EMPHASIS.sub(self.emphasis, joined)
        return self.restore(joined)

    @staticmethod
    def strong(match: re.Match[str]) -> str:
        return BOLD + (match.group(1) or match.group(2)) + BOLD

    @staticmethod
    def emphasis(match: re.Match[str]) -> str:
        return ITALIC + (match.group(1) or match.group(2)) + ITALIC

    def restore(self, text: str) -> str:
        # Held pieces may hold pieces of their own (a link's label): restore
        # until none is left; each round removes one level, and labels hold
        # at most one.
        for _ in range(4):
            if HOLD_ON not in text:
                break
            text = HELD.sub(self.held_piece, text)
        if HOLD_ON in text:
            raise self.fail("inline marks nested too deeply")
        return text

    def held_piece(self, match: re.Match[str]) -> str:
        return self.held[int(match.group(1))]


# ---------------------------------------------------------------- blocks

@dataclass
class Raw:
    """One block of a source page before its inline text is converted."""
    kind: str
    line: int
    text: str = ""
    level: int = 0
    lines: list[str] = field(default_factory=list)
    rows: list[list[str]] = field(default_factory=list)
    head: bool = False
    name: str = ""
    entries: list[str] = field(default_factory=list)


FENCE = re.compile(r"^(\s*)(`{3,}|~{3,}|:{3,})\s*(\{[^}]*\}|[^\s`]*)\s*(.*)$")
HEADING = re.compile(r"^\s{0,3}(#{1,6})\s+(.*?)\s*#*\s*$")
LIST = re.compile(r"^(\s*)([-*+]|\d+[.)])(\s+)(.*)$")
TABLE_RULE = re.compile(r"^\s*\|?\s*:?-{2,}:?\s*(\|\s*:?-{2,}:?\s*)*\|?\s*$")
LABEL = re.compile(r"^\(([A-Za-z0-9_:.-]+)\)=\s*$")
THEMATIC = re.compile(r"^\s{0,3}([-*_])(\s*\1){2,}\s*$")
NOTE_KINDS = ("note", "tip", "warning", "caution", "important", "attention", "danger", "hint", "seealso",
              "admonition", "error")
CODE_DIRECTIVES = ("code-block", "code", "sourcecode")
IMAGE_DIRECTIVES = ("image", "figure")


HTML_BLOCK = re.compile(r"^<(div|span|table|p|br|img|details|summary|section)\b")


class HtmlBlock(HTMLParser):
    """A block of raw HTML a page may hold: a table (its cells' text, bold,
    italic, code and line breaks), or MathML, read by its aria-label."""

    MARKS = {"b": "**", "strong": "**", "i": "*", "em": "*"}
    PLAIN = ("div", "thead", "tbody", "wbr", "span")

    def __init__(self) -> None:
        super().__init__(convert_charrefs=True)
        self.open: list[str] = []
        self.tables: list[tuple[list[list[str]], bool]] = []
        self.formulas: list[str] = []
        self.cell: list[str] | None = None
        self.code: list[str] | None = None
        self.problem = ""

    def wrong(self, problem: str) -> None:
        self.problem = self.problem or problem

    def handle_starttag(self, tag: str, attrs: list[tuple[str, str | None]]) -> None:
        if tag not in ("br", "wbr"):
            self.open.append(tag)
        if "math" in self.open:
            if tag == "math":
                self.formulas.append(dict(attrs).get("aria-label") or "")
                if not self.formulas[-1]:
                    self.wrong("a formula with no aria-label")
        elif tag == "table":
            self.tables.append(([], False))
        elif tag == "tr" and self.tables:
            self.tables[-1][0].append([])
        elif tag in ("th", "td") and self.tables and self.tables[-1][0]:
            if dict(attrs).get("colspan") or dict(attrs).get("rowspan"):
                self.wrong("a table cell that spans others")
            if tag == "th" and "thead" in self.open:
                self.tables[-1] = (self.tables[-1][0], True)
            self.cell = []
        elif tag == "code" and self.cell is not None:
            self.code = []
        elif tag == "br" and self.cell is not None:
            # The verdict in bold, then how: one line of text here.
            said = "".join(self.cell).rstrip()
            self.cell = [said, ": " if said.endswith("**") else "; "]
        elif tag in self.MARKS and self.cell is not None:
            self.cell.append(self.MARKS[tag])
        elif tag not in self.PLAIN:
            self.wrong(f"the HTML tag <{tag}>")

    def handle_endtag(self, tag: str) -> None:
        if not self.open or self.open[-1] != tag:
            self.wrong(f"the HTML tag </{tag}>, which closes nothing")
            return
        self.open.pop()
        if tag == "code" and self.code is not None and self.cell is not None:
            self.cell.append("`" + "".join(self.code) + "`")
            self.code = None
        elif tag in self.MARKS and self.cell is not None:
            self.cell.append(self.MARKS[tag])
        elif tag in ("th", "td") and self.cell is not None:
            self.tables[-1][0][-1].append(re.sub(r"\s+", " ", "".join(self.cell)).strip())
            self.cell = None

    def handle_data(self, data: str) -> None:
        if "math" in self.open:
            return
        if self.code is not None:
            self.code.append(data)
        elif self.cell is not None:
            self.cell.append(re.sub(r"([\\`*_\[\]{}<])", r"\\\1", data))
        elif data.strip():
            self.wrong("text outside a table's cells")


def split_cells(row: str, source: str, line: int) -> list[str]:
    """A pipe table row's cells: split at '|' outside code spans and escapes."""
    text = row.strip()
    if text.startswith("|"):
        text = text[1:]
    if text.endswith("|") and not text.endswith("\\|"):
        text = text[:-1]
    cells: list[str] = []
    current: list[str] = []
    index = 0
    while index < len(text):
        c = text[index]
        if c == "\\" and index + 1 < len(text) and text[index + 1] == "|":
            current.append("|")
            index += 2
            continue
        if c == "`":
            run = len(text[index:]) - len(text[index:].lstrip("`"))
            close = text.find("`" * run, index + run)
            if close < 0:
                current.append(text[index:index + run])
                index += run
                continue
            current.append(text[index:close + run])
            index = close + run
            continue
        if c == "|":
            cells.append("".join(current).strip())
            current = []
            index += 1
            continue
        current.append(c)
        index += 1
    cells.append("".join(current).strip())
    return cells


class Source:
    """One markdown file: its path, its text with includes spliced in, and
    where each line came from."""

    def __init__(self, path: Path, docs: Path, display: str) -> None:
        self.path = path
        self.display = display
        self.lines: list[str] = []
        self.origins: list[tuple[str, int]] = []
        self.splice(path, display, 0)
        relative = path.relative_to(docs).with_suffix("") if path.is_relative_to(docs) else Path(path.stem)
        self.relative = relative.as_posix()

    def splice(self, path: Path, display: str, depth: int) -> None:
        text = path.read_text(encoding="utf-8")
        lines = text.replace("\r\n", "\n").split("\n")
        index = 0
        while index < len(lines):
            line = lines[index]
            found = FENCE.match(line)
            if found is not None and found.group(3) == "{include}":
                ticks = found.group(2)
                end = index + 1
                while end < len(lines) and not re.match(rf"^\s*{re.escape(ticks[0])}{{{len(ticks)},}}\s*$",
                                                          lines[end]):
                    end += 1
                if depth >= MAXIMUM_INCLUDE_DEPTH:
                    raise BookError(display, index + 1, "includes nested too deeply")
                included = (path.parent / found.group(4).strip()).resolve()
                if not included.is_file():
                    raise BookError(display, index + 1, f"the included file {found.group(4).strip()} is missing")
                self.splice(included, display + " > " + included.name, depth + 1)
                index = end + 1
                continue
            self.lines.append(line)
            self.origins.append((display, index + 1))
            index += 1

    def where(self, index: int) -> tuple[str, int]:
        return self.origins[index] if index < len(self.origins) else (self.display, len(self.origins))


def parse_blocks(source: Source) -> list[Raw]:
    """The blocks of one source, inline text unconverted."""
    lines = source.lines
    blocks: list[Raw] = []
    paragraph: list[str] = []
    paragraph_line = 0
    # Open list levels: the indents of their markers.
    list_indents: list[int] = []
    index = 0

    def fail(at: int, message: str) -> BookError:
        where = source.where(at)
        return BookError(where[0], where[1], message)

    def flush() -> None:
        if paragraph:
            blocks.append(Raw("para", paragraph_line, text=" ".join(paragraph)))
            paragraph.clear()

    if lines and lines[0].strip() == "---":
        close = next((k for k in range(1, len(lines)) if lines[k].strip() == "---"), -1)
        if close > 0:
            index = close + 1
    while index < len(lines):
        raw = lines[index]
        line = raw.rstrip()
        stripped = line.strip()
        fence = FENCE.match(line)
        if fence is not None:
            flush()
            indent, ticks, info, rest = fence.groups()
            body: list[str] = []
            start = index
            index += 1
            closing = re.compile(rf"^\s*{re.escape(ticks[0])}{{{len(ticks)},}}\s*$")
            while index < len(lines) and not closing.match(lines[index]):
                body.append(lines[index][len(indent):] if lines[index].startswith(indent) else lines[index].lstrip())
                index += 1
            if index >= len(lines):
                raise fail(start, f"the fence {ticks} is not closed")
            index += 1
            blocks.extend(directive_blocks(info, rest, body, source, start))
            continue
        if not stripped:
            flush()
            index += 1
            continue
        if stripped.startswith("<!--"):
            flush()
            while index < len(lines) and "-->" not in lines[index]:
                index += 1
            index += 1
            continue
        label = LABEL.match(stripped)
        if label is not None:
            flush()
            blocks.append(Raw("label", index, name=label.group(1)))
            index += 1
            continue
        heading = HEADING.match(line)
        if heading is not None:
            flush()
            list_indents.clear()
            blocks.append(Raw("heading", index, text=heading.group(2), level=len(heading.group(1))))
            index += 1
            continue
        if paragraph and re.match(r"^\s{0,3}(=+|-+)\s*$", line):
            level = 1 if stripped.startswith("=") else 2
            text = " ".join(paragraph)
            start = paragraph_line
            paragraph.clear()
            blocks.append(Raw("heading", start, text=text, level=level))
            index += 1
            continue
        if THEMATIC.match(line) and not paragraph:
            index += 1
            continue
        if stripped.startswith("|") and index + 1 < len(lines) and TABLE_RULE.match(lines[index + 1]):
            flush()
            start = index
            rows: list[list[str]] = []
            while index < len(lines) and lines[index].strip().startswith("|"):
                if index != start + 1:
                    rows.append(split_cells(lines[index], *source.where(index)))
                index += 1
            blocks.append(Raw("table", start, rows=rows, head=True))
            continue
        item = LIST.match(line)
        if item is not None and not (paragraph and not list_indents and item.group(2)[0].isdigit()
                                     and item.group(2) != "1." and item.group(2) != "1)"):
            flush()
            indent = len(item.group(1))
            while list_indents and list_indents[-1] > indent:
                list_indents.pop()
            if not list_indents or list_indents[-1] < indent:
                list_indents.append(indent)
            level = len(list_indents) - 1
            content_indent = indent + len(item.group(2)) + len(item.group(3))
            text = [item.group(4)]
            start = index
            index += 1
            while index < len(lines):
                following = lines[index]
                if not following.strip() or LIST.match(following) or FENCE.match(following) \
                        or HEADING.match(following) or following.strip().startswith("|"):
                    break
                text.append(following.strip())
                index += 1
            blocks.append(Raw("item", start, text=" ".join(text), level=level))
            # A paragraph indented under the item after a blank line belongs
            # to it: an item of its own at the same level would add a
            # bullet, so it continues the item's text.
            while index + 1 < len(lines) and not lines[index].strip():
                following = lines[index + 1]
                follow_indent = len(following) - len(following.lstrip())
                if not following.strip() or follow_indent < content_indent or LIST.match(following) \
                        or FENCE.match(following):
                    break
                more: list[str] = []
                index += 1
                while index < len(lines) and lines[index].strip() and not LIST.match(lines[index]) \
                        and not FENCE.match(lines[index]):
                    more.append(lines[index].strip())
                    index += 1
                blocks[-1].text += " " + " ".join(more)
            continue
        if list_indents and (len(line) - len(line.lstrip())) == 0:
            list_indents.clear()
        if stripped.startswith(">"):
            flush()
            start = index
            quoted: list[str] = []
            while index < len(lines) and lines[index].strip().startswith(">"):
                quoted.append(lines[index].strip()[1:].strip())
                index += 1
            text_lines: list[str] = []
            for part in quoted + [""]:
                if part:
                    text_lines.append(part)
                elif text_lines:
                    blocks.append(Raw("note", start, text=" ".join(text_lines), name="quote"))
                    text_lines = []
            continue
        if HTML_BLOCK.match(stripped):
            flush()
            start = index
            html = HtmlBlock()
            while index < len(lines):
                html.feed(lines[index] + "\n")
                index += 1
                if html.problem or not html.open:
                    break
            if html.problem or html.open or not (html.tables or html.formulas):
                why = html.problem or (f"<{html.open[-1]}> is not closed" if html.open else "no table or formula")
                raise fail(start, f"raw HTML, which the importer does not understand ({why})")
            for formula in html.formulas:
                blocks.append(Raw("note", start, text=re.sub(r"([\\`*_\[\]{}<])", r"\\\1", formula), name="quote"))
            for rows, head in html.tables:
                blocks.append(Raw("table", start, rows=rows, head=head))
            continue
        if not paragraph:
            paragraph_line = index
        paragraph.append(stripped)
        index += 1
    flush()
    return blocks


def directive_blocks(info: str, rest: str, body: list[str], source: Source, start: int) -> list[Raw]:
    """The blocks one fenced block makes."""
    def fail(message: str) -> BookError:
        where = source.where(start)
        return BookError(where[0], where[1], message)

    if not info.startswith("{"):
        return [Raw("code", start, lines=body, name=info)]
    name = info.strip("{}")
    options: dict[str, str] = {}
    content_at = 0
    while content_at < len(body):
        option = re.match(r"^\s*:([A-Za-z_-]+):\s*(.*)$", body[content_at])
        if option is None:
            break
        options[option.group(1)] = option.group(2).strip()
        content_at += 1
    content = body[content_at:]
    while content and not content[0].strip():
        content.pop(0)
    while content and not content[-1].strip():
        content.pop()
    if name == "toctree":
        known = {"caption", "maxdepth", "hidden", "titlesonly", "name", "numbered"}
        unknown = set(options) - known
        if unknown:
            raise fail(f"toctree option {sorted(unknown)[0]} is not one the importer understands")
        entries = [entry.strip() for entry in content if entry.strip()]
        return [Raw("toctree", start, name=options.get("caption", ""), entries=entries)]
    if name in NOTE_KINDS:
        if any(FENCE.match(line) or line.strip().startswith("|") for line in content):
            raise fail(f"a {name} holding code or a table, which a note cannot show")
        kind = name
        title = rest.strip()
        paragraphs: list[str] = []
        current: list[str] = []
        for line in content + [""]:
            if line.strip():
                current.append(line.strip())
            elif current:
                paragraphs.append(" ".join(current))
                current = []
        text = " ".join(paragraphs)
        if name == "admonition" and title:
            text = BOLD + title + BOLD + " " + text if text else BOLD + title + BOLD
        elif title:
            text = title + " " + text
        return [Raw("note", start, text=text.strip(), name=kind)]
    if name in IMAGE_DIRECTIVES:
        caption = " ".join(line.strip() for line in content if line.strip())
        return [Raw("image", start, name=rest.strip(), text=caption or options.get("alt", ""))]
    if name == "gf-preview":
        control = rest.strip().removeprefix("controls/")
        return [Raw("fig", start, name=control, text=options.get("alt", ""))]
    if name in CODE_DIRECTIVES:
        return [Raw("code", start, lines=content, name=rest.strip())]
    if name == "list-table":
        rows: list[list[str]] = []
        for line in content:
            text = line.strip()
            if text.startswith("* - ") or text == "* -":
                rows.append([text[4:]])
            elif (text.startswith("- ") or text == "-") and rows:
                rows[-1].append(text[2:])
            elif text and rows:
                rows[-1][-1] += " " + text
        return [Raw("table", start, rows=rows, head=options.get("header-rows", "0") != "0")]
    if name == "raw":
        # Raw HTML is a view the site draws (the code map's widget); the page says where it is.
        return [Raw("note", start, text="This view is interactive and is shown on the documentation site.",
                    name="note")]
    if name == "glossary":
        # A term on its own line at the left, its definition indented under it.
        entries: list[list[str]] = []
        for line in content:
            if line.strip() and not line[:1].isspace():
                entries.append([line.strip(), ""])
            elif line.strip() and entries:
                entries[-1][1] = (entries[-1][1] + " " + line.strip()).strip()
        return [Raw("glossary", start, rows=entries)]
    raise fail(f"the directive {{{name}}} is not one the importer understands")


# ---------------------------------------------------------------- the books

@dataclass
class BookPage:
    """A page of a book: its source, blocks, id, address and the pages a
    toctree puts under it."""
    source: Source
    blocks: list[Raw]
    book: str
    id: str = ""
    address: str = ""
    title: str = ""
    children: list["BookPage"] = field(default_factory=list)
    groups: list[tuple[str, list["BookPage"]]] = field(default_factory=list)
    anchors: dict[int, str] = field(default_factory=dict)


@dataclass
class BookSpec:
    key: str
    label: str
    folder: Path
    files: list[Path]


class Library:
    """Every book of written pages, parsed; written into a Writer in the
    contents' order by make_reference_text.py."""

    def __init__(self, docs: Path | None, stxlib: Path | None, substitutions: dict[str, str]) -> None:
        self.docs = docs
        # The book's SVG figures with their text as outlines (svg_outline.py),
        # by the file name they get beside the reference text, in book_figures/.
        self.outliner = None
        self.figures: dict[str, str] = {}
        self.links = Links()
        self.substitutions = substitutions
        self.books: dict[str, tuple[BookSpec, BookPage | None, list[BookPage]]] = {}
        self.notes: list[str] = []
        specs: list[BookSpec] = []
        if docs is not None:
            # The user guide holds how GUI.Forms works and the STXC rules as the
            # site does; the drafts (dev/how-it-works) and the maintainer's
            # record (integrity/STXC.md) are not the site's pages and stay out.
            specs.append(self.folder_spec("guide", "User guide", docs / "user"))
            # The generated control pages the guide's controls page lists:
            # by function, A to Z, members, what GUI.Forms does not cover.
            specs.append(self.folder_spec("controls", "Controls", docs / "controls/generated"))
        if stxlib is not None:
            specs.append(self.folder_spec("stxlib", "STXlib", stxlib))
        if docs is not None:
            specs.append(self.folder_spec("building", "Building", docs / "building"))
            specs.append(self.folder_spec("dev", "Development", docs / "dev", exclude=docs / "dev/how-it-works"))
            specs.append(self.folder_spec("release", "Release notes", docs / "release"))
        self.parse(specs)

    def figure_target(self, source: "Source", target: str) -> str:
        """The image line's target for `target` named on `source`'s page: an SVG
        figure of the docs becomes book_figures/<its docs path, dashed>.svg, its
        text outlined, so the pack carries it as a drawing that needs no font
        (pocket-reference-figures, tools/pack_main.cpp); anything else stays as
        written. A figure the outliner refuses is written as its source, with a
        note: its text is left, so pocket-reference-figures keeps it a PNG."""
        if self.outliner is None or self.docs is None or not target.endswith(".svg") or "://" in target:
            return target
        path = (source.path.parent / target).resolve()
        if not path.is_file() or not path.is_relative_to(self.docs):
            return target
        name = path.relative_to(self.docs).as_posix().replace("/", "-")
        if name not in self.figures:
            svg = path.read_text(encoding="utf-8")
            try:
                self.figures[name] = self.outliner.outline(svg, source.display)
            except ValueError as refusal:
                self.figures[name] = svg
                self.notes.append(f"{refusal}; book_figures/{name} is not outlined and stays a PNG")
        return "book_figures/" + name

    @staticmethod
    def folder_spec(key: str, label: str, folder: Path, exclude: Path | None = None) -> BookSpec:
        files: list[Path] = []
        if folder.is_dir():
            for path in sorted(found.resolve() for found in folder.rglob("*.md")):
                if exclude is not None and path.is_relative_to(exclude):
                    continue
                files.append(path)
        return BookSpec(key, label, folder, files)

    def display(self, path: Path) -> str:
        if self.docs is not None and path.is_relative_to(self.docs.parent):
            return path.relative_to(self.docs.parent).as_posix()
        return path.as_posix()

    def parse(self, specs: list[BookSpec]) -> None:
        parsed: dict[Path, BookPage] = {}
        for spec in specs:
            for path in spec.files:
                if path in parsed:
                    continue
                base = self.docs if (self.docs is not None and path.is_relative_to(self.docs)) else spec.folder
                source = Source(path, base, self.display(path))
                if base is spec.folder and spec.key == "stxlib":
                    source.relative = "stxlib/" + source.relative
                parsed[path] = BookPage(source, parse_blocks(source), spec.key)
        claimed: set[Path] = set()
        for spec in specs:
            if not spec.files:
                continue
            index_path = (spec.folder / "index.md").resolve()
            if spec.key == "stxc":
                index_path = spec.files[0]
            root = parsed.get(index_path)
            pages: list[BookPage] = []
            if root is not None and index_path not in claimed:
                claimed.add(index_path)
                self.walk(root, spec, parsed, claimed, root)
            for path in spec.files:
                if path in claimed or path not in parsed:
                    continue
                if spec.key == "stxc":
                    continue
                claimed.add(path)
                orphan = parsed[path]
                orphan.book = spec.key
                if path.name == "README.md":
                    self.notes.append(f"{self.display(path)}: a folder's README, not in any toctree: left out")
                    continue
                self.notes.append(f"{self.display(path)}: in no toctree; placed at the end of {spec.label}")
                self.walk(orphan, spec, parsed, claimed, root)
                pages.append(orphan)
            self.books[spec.key] = (spec, root, pages)
        self.name_pages()

    def walk(self, top: BookPage, spec: BookSpec, parsed: dict[Path, BookPage], claimed: set[Path],
             root: BookPage | None) -> None:
        """Puts under each page the pages its toctrees name, depth first, with
        an explicit stack and a depth limit. A captioned toctree of the book's
        index (`root`) makes a group of the book; any other is plain."""
        stack: list[tuple[BookPage, int]] = [(top, 0)]
        while stack:
            page, depth = stack.pop()
            page.book = spec.key
            if depth > MAXIMUM_TOCTREE_DEPTH:
                raise BookError(page.source.display, 1, "toctrees nested too deeply")
            opened: list[BookPage] = []
            for block in page.blocks:
                if block.kind != "toctree":
                    continue
                group: list[BookPage] = []
                for entry in block.entries:
                    found = TITLE_TARGET.match(entry)
                    target = found.group(2) if found is not None else entry
                    path = (page.source.path.parent / target).resolve()
                    if path.suffix != ".md":
                        path = path.with_name(path.name + ".md")
                    child = parsed.get(path)
                    if child is None:
                        where = page.source.where(block.line)
                        self.notes.append(f"{where[0]}:{where[1]}: toctree entry {target} is not in the book")
                        continue
                    if path in claimed:
                        continue
                    claimed.add(path)
                    group.append(child)
                    opened.append(child)
                if block.name and page is root and spec.key != "stxc":
                    page.groups.append((block.name, group))
                else:
                    page.children.extend(group)
            for child in reversed(opened):
                stack.append((child, depth + 1))

    def name_pages(self) -> None:
        """Gives every page its id, address, title and heading anchors, so
        links can be resolved before any page is written."""
        used_ids: set[str] = set()
        for key, (spec, root, orphans) in self.books.items():
            order: list[BookPage] = []
            if root is not None:
                order.append(root)
            order.extend(orphans)
            stack = list(reversed(order))
            while stack:
                page = stack.pop()
                if page is root and key == "stxc":
                    page.id = "doc/stxc"
                    page.address = "gui.forms.stxc"
                elif page is root:
                    page.id = f"group/{key}"
                    page.address = f"gui.forms.{key}"
                else:
                    stem = page.source.relative.split("/")
                    if key == "stxlib" and stem and stem[0] == "stxlib":
                        stem = stem[1:]
                    elif self.docs is not None and stem and stem[0] in ("user", "building", "dev", "release",
                                                                        "integrity"):
                        stem = stem[1:]
                        if stem and stem[0] == "how-it-works":
                            stem = stem[1:]
                    segments = [slug(part) for part in stem] or ["page"]
                    page.address = f"gui.forms.{key}." + ".".join(segments)
                    page.id = f"doc/{key}/" + "/".join(segments)
                base = page.id
                number = 2
                while page.id in used_ids:
                    page.id = f"{base}-{number}"
                    number += 1
                used_ids.add(page.id)
                self.links.pages[page.source.relative] = page.id
                # Anchors and labels, from the headings.
                anchors: set[str] = set()
                title = ""
                pending: list[str] = []
                for position, block in enumerate(page.blocks):
                    if block.kind == "label":
                        pending.append(block.name)
                        continue
                    if block.kind != "heading":
                        continue
                    where = page.source.where(block.line)
                    text = plain(Inline(Links(), self.substitutions, page.source.relative, page.id, where[0],
                                        where[1]).convert(block.text))
                    if not title and block.level == 1:
                        title = text
                        for name in pending:
                            self.links.labels[name] = (page.id, "", text)
                        pending = []
                        continue
                    wanted = heading_slug(text)
                    made = wanted
                    count = 2
                    while made in anchors:
                        made = f"{wanted}-{count}"
                        count += 1
                    anchors.add(made)
                    page.anchors[position] = made
                    for name in pending:
                        self.links.labels[name] = (page.id, made, text)
                    pending = []
                for name in pending:
                    self.links.labels[name] = (page.id, "", title)
                page.title = title or page.source.path.stem
                if page is root and key != "stxc":
                    page.title = spec.label
                self.links.titles[page.id] = page.title
                self.links.anchors[page.id] = anchors
                children = list(page.children)
                for _, group in page.groups:
                    children.extend(group)
                stack.extend(reversed(children))

    def keys(self) -> list[str]:
        return list(self.books)

    def has(self, key: str) -> bool:
        spec, root, orphans = self.books.get(key, (None, None, []))
        return root is not None or bool(orphans)

    def label(self, key: str) -> str:
        return self.books[key][0].label

    # ------------------------------------------------------------ writing

    def emit(self, key: str, writer: Writer, home: tuple[str, str]) -> None:
        """Writes the book `key`: its tree rows from depth 1, its pages and
        their addresses from depth 1 under gui.forms."""
        spec, root, orphans = self.books[key]
        if root is None and not orphans:
            return
        if key == "stxc" and root is not None:
            crumbs = [home, (root.id, "STXC")]
            writer.tree_row(1, root.id, "STXC", "page")
            self.write_page(root, writer, crumbs, 1, "page")
            return
        book_crumbs = [home, (f"group/{key}", spec.label)]
        writer.tree_row(1, f"group/{key}", spec.label, "book")
        top: list[BookPage] = []
        groups: list[tuple[str, list[BookPage]]] = []
        if root is not None:
            top = list(root.children)
            groups = list(root.groups)
        top_after = list(orphans)
        # The book's own page: its index's text, then a card for each
        # group or page under it.
        cards: list[str] = []
        for caption, group in groups:
            cards.append(f"card\tgroup/{key}/{slug(caption)}\t{clean(caption)}\t{len(group)} pages")
        for page in top + top_after:
            cards.append(f"card\t{page.id}\t{clean(page.title)}\t{clean(self.first_words(page))}")
        if root is not None:
            text = self.page_text(root, book_crumbs, cards)
            text.title = spec.label
        else:
            text = PageText(f"group/{key}", spec.label, crumbs=book_crumbs, body=[f"h1\t{clean(spec.label)}"] + cards)
        writer.add_page(text, 1, f"gui.forms.{key}", "book", f"gui.forms.{key}")
        for caption, group in groups:
            group_id = f"group/{key}/{slug(caption)}"
            writer.tree_row(2, group_id, caption, "book")
            group_crumbs = book_crumbs + [(group_id, caption)]
            body = [f"h1\t{clean(caption)}"]
            body.extend(f"card\t{page.id}\t{clean(page.title)}\t{clean(self.first_words(page))}" for page in group)
            group_page = PageText(group_id, caption, crumbs=group_crumbs, body=body)
            address = f"gui.forms.{key}.group.{slug(caption)}"
            writer.add_page(group_page, 2, address, "group", address)
            for page in group:
                self.write_tree(page, writer, group_crumbs, 3)
        for page in top + top_after:
            self.write_tree(page, writer, book_crumbs, 2)

    def write_tree(self, top: BookPage, writer: Writer, crumbs: list[tuple[str, str]], depth: int) -> None:
        stack: list[tuple[BookPage, list[tuple[str, str]], int]] = [(top, crumbs, depth)]
        while stack:
            page, above, at = stack.pop()
            writer.tree_row(at, page.id, page.title, "page")
            here = above + [(page.id, page.title)]
            self.write_page(page, writer, here, at, "page")
            children = list(page.children)
            for _, group in page.groups:
                children.extend(group)
            for child in reversed(children):
                stack.append((child, here, at + 1))

    def write_page(self, page: BookPage, writer: Writer, crumbs: list[tuple[str, str]], depth: int,
                   kind: str) -> None:
        text = self.page_text(page, crumbs, [])
        writer.add_page(text, depth, page.address, kind, page.address)

    def first_words(self, page: BookPage, limit: int = 110) -> str:
        for block in page.blocks:
            # A paragraph that is only an image (a figure) has no words to give.
            if block.kind == "para" and len(block.text) > 30 and LONE_IMAGE.fullmatch(block.text) is None:
                where = page.source.where(block.line)
                words = plain(Inline(self.links, self.substitutions, page.source.relative, page.id, where[0],
                                     where[1]).convert(block.text))
                return words[:limit] + ("…" if len(words) > limit else "")
        return ""

    def page_text(self, page: BookPage, crumbs: list[tuple[str, str]], cards: list[str]) -> PageText:
        """The page's markup and the sections its headings open."""
        source = page.source
        text = PageText(page.id, page.title, source=source.display, crumbs=crumbs)
        body = text.body
        titled = False
        children = list(page.children)
        for position, block in enumerate(page.blocks):
            where = source.where(block.line)
            inline = Inline(self.links, self.substitutions, source.relative, page.id, where[0], where[1])
            if block.kind == "label":
                continue
            if block.kind == "heading":
                marked = inline.convert(block.text)
                if not titled and block.level == 1:
                    titled = True
                    body.append(f"h1\t{marked}")
                    continue
                anchor = text.anchor(page.anchors.get(position, heading_slug(plain(marked))))
                level = max(2, block.level)
                body.append(f"{'h2' if level == 2 else 'h3'}\t{anchor}\t{marked}")
                text.sections.append(Section(level, anchor, "heading", plain(marked)))
                continue
            if block.kind == "para":
                lone = LONE_IMAGE.fullmatch(block.text)
                if lone is not None:
                    target = self.figure_target(source, lone.group(2))
                    body.append(f"image\t{clean(target)}\t{inline.convert(lone.group(1))}")
                    continue
                body.append(f"p\t{inline.convert(block.text)}")
                continue
            if block.kind == "item":
                body.append(f"li\t{block.level}\t{inline.convert(block.text)}")
                continue
            if block.kind == "note":
                body.append(f"note\t{block.name}\t{inline.convert(block.text)}")
                continue
            if block.kind == "code":
                for line in block.lines:
                    body.append("code\t" + re.sub(r'[\x00-\x08\x0b-\x1f\x7f]', "", line.replace("\t", "    ")))
                body.append("codeend")
                continue
            if block.kind == "table":
                for number, row in enumerate(block.rows):
                    tag = "th" if (block.head and number == 0) else "tr"
                    body.append("\t".join([tag] + [inline.convert(cell) for cell in row]))
                continue
            if block.kind == "glossary":
                for term, definition in block.rows:
                    body.append(f"dt\t{text.anchor(heading_slug(clean(term)))}\t{BOLD}{inline.convert(term)}{BOLD}")
                    body.append(f"dd\t{inline.convert(definition)}")
                continue
            if block.kind == "image":
                body.append(f"image\t{clean(self.figure_target(source, block.name))}\t{inline.convert(block.text)}")
                continue
            if block.kind == "fig":
                body.append(f"fig\t{clean(block.name)}\t{clean(block.text)}")
                continue
            if block.kind == "toctree":
                if page.book == "stxc":
                    continue
                if block.name and page.groups:
                    for caption, group in page.groups:
                        if caption == block.name:
                            body.append(f"card\tgroup/{page.book}/{slug(caption)}\t{clean(caption)}\t"
                                        f"{len(group)} pages")
                    continue
                # The pages this toctree put under the page: a card each.
                for entry in block.entries:
                    found = TITLE_TARGET.match(entry)
                    target = found.group(2) if found is not None else entry
                    path = (source.path.parent / target).resolve()
                    if path.suffix != ".md":
                        path = path.with_name(path.name + ".md")
                    for child in children:
                        if child.source.path == path:
                            body.append(f"card\t{child.id}\t{clean(child.title)}\t{clean(self.first_words(child))}")
                continue
            raise BookError(where[0], where[1], f"a block of kind {block.kind} the writer does not know")
        if not titled:
            body.insert(0, f"h1\t{clean(page.title)}")
        body.extend(card for card in cards if card not in body)
        return text
