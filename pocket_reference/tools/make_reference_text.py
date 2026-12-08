#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Writes Pocket Reference's text: the book of GUI.Forms.

Reads GUI.Forms' reference inputs, from either of two roots:

    a checkout       manifests/controls.json (the control registry),
                     docs/api/library.*.rst (the library topics) and
                     docs/api/generated/gui_forms.*.rst (one page a type);
                     the version from CMakeLists.txt, the commit from git;
                     and the written books under docs/ (make_book_text.py):
                     the user guide (docs/user), how GUI.Forms works
                     (docs/dev/how-it-works), building (docs/building),
                     development (docs/dev), the release notes
                     (docs/release) and the STXC proof (docs/integrity/STXC.md)
    an installed     share/GUIForms/ledgers/controls.json, and the same
    SDK prefix       pages under share/GUIForms/docs/api/; the version from
                     lib/cmake/GUIForms/GUIFormsConfigVersion.cmake, the
                     commit from share/GUIForms/docs/api/REVISION (an SDK
                     holds no written books: only the API pages)

--stxlib names a folder of STXlib's pages (an STXlib checkout's docs/) to
add as the book's STXlib part.

--version and --commit name the GUI.Forms build the program is built
against (the build passes the SDK's version and, in the devkit, the resolved
revision). The pages then name exactly that build, and a root that describes
another build is refused rather than packed under the wrong name.

Writes one UTF-8 file in the reference markup, which reference_document.cpp
and tools/reference_oracle.py read; pocket-reference-pack then codes it into
the pack. The markup is line-based: a keyword, a tab, then tab-separated
fields. The @@ sections come in this order, each until the next @@ line:

    @@pack <version> <commit>      the GUI.Forms release the pages describe
    @@tree                         the contents, one row a line:
      <depth> <page id> <label> <icon>
    @@addresses                    the address space, one row a section, in
      <depth> <address> <page id> <anchor> <kind> <title> <symbol>
                                   reading order (a section, then what is
                                   under it); a page's row has anchor "";
                                   symbol is a C++ qualified name or ""
    @@phrasing                     the phrasing table: the words people
      phrase <say> <address> <via>   bring, where GUI.Forms speaks of them
                                   and what says so
    @@page <id>                    a page, its blocks until the next @@page:
      title <text>, source <path>, crumb <id> <label> (root first)
      h1 <text>, h2 <anchor> <text>, h3 <anchor> <text>, p <inline>
      li <level> <inline>          (a list item; level 0 is the outermost)
      note <kind> <inline>         (note, tip, warning, ..., quote)
      image <file> <caption>       (a figure that is not a control specimen)
      sig <anchor> <code>, in, out   (a signature, the blocks it holds)
      dt <anchor> <inline>, dd <inline>
      code <line>  (consecutive lines are one block), codeend
      th <cells>, tr <cells>, fig <control id> <caption>, card <target> <title> <purpose>

Inline text marks spans with control characters: \\x01 code \\x02, \\x03
target \\x04 label \\x05 (a link), \\x06 bold \\x06, \\x07 italic \\x07. A link's
target is a page id, then "#anchor" or nothing; an address outside the book
is kept as it is ("https://...", or "docs:<path>" for a page of GUI.Forms'
docs the book does not hold).
"""
import argparse
import json
import re
import subprocess
import sys
from collections.abc import Callable
from pathlib import Path

from svg_outline import Outliner  # noqa: E402
from make_book_text import (BOLD, CODE_OFF, CODE_ON, ITALIC, LINK_MID, LINK_OFF, LINK_ON, BookError, Library,
                            PageText, Section, Writer, clean, heading_slug, plain, read_substitutions, slug)

ROLE = re.compile(r':(?:cpp:)?(\w+):`([^`]*)`')
STRONG = re.compile(r'\*\*(.+?)\*\*')
EMPHASIS = re.compile(r'(?<![\w*])\*(?!\s)(.+?)(?<!\s)\*(?![\w*])')
NAMESPACE = "gui_forms"
# A signature's section rank: below every heading, deeper as it nests.
SIGNATURE_RANK = 10


class Pages:
    """The page ids that exist, so links to missing pages stay plain."""

    def __init__(self) -> None:
        self.types: set[str] = set()


PAGES = Pages()


def role_text(match: re.Match[str]) -> str:
    role: str = match.group(1)
    body: str = match.group(2)
    label: str = body
    target: str = body
    inner: re.Match[str] | None = re.match(r'(.*?)\s*<([^>]*)>$', body, re.S)
    if inner is not None:
        label = inner.group(1)
        target = inner.group(2)
    if role in ("src", "ref", "doc"):
        return clean(label)
    parts: list[str] = [p for p in target.split("::") if p]
    if parts and parts[0] == NAMESPACE:
        parts = parts[1:]
    code: str = CODE_ON + clean(label) + CODE_OFF
    if not parts or parts[0] not in PAGES.types:
        return code
    anchor: str = ("#" + parts[1]) if len(parts) > 1 else ""
    return LINK_ON + "type/" + parts[0] + anchor + LINK_MID + code + LINK_OFF


def plain_rst(text: str) -> str:
    text = clean(text)
    text = STRONG.sub(BOLD + r"\1" + BOLD, text)
    text = EMPHASIS.sub(ITALIC + r"\1" + ITALIC, text)
    return text


def inline(text: str) -> str:
    pieces: list[str] = []
    position: int = 0
    for match in re.finditer(r'``.+?``|:(?:cpp:)?\w+:`[^`]*`', text):
        pieces.append(plain_rst(text[position:match.start()]))
        token: str = match.group(0)
        if token.startswith("``"):
            pieces.append(CODE_ON + clean(token[2:-2]) + CODE_OFF)
        else:
            pieces.append(ROLE.sub(role_text, token))
        position = match.end()
    pieces.append(plain_rst(text[position:]))
    return "".join(pieces)


def indent_of(line: str) -> int:
    return len(line) - len(line.lstrip(" "))


def symbol_of(signature: str, namespace: str, owner: str) -> str:
    """The qualified name a C++ domain signature declares, inside `owner`
    (a qualified name) or else `namespace`. From the design's working
    reference (work/reference/ref_import.py, MIT)."""
    s = re.sub(r"\[\[[^\]]*\]\]", " ", signature)
    s = re.split(r"\s*=\s*(?![=>])", s)[0] if "(" not in s else s
    head = s.split("(")[0].strip()
    head = re.sub(r"\s+(final|noexcept|const|override)\b.*$", "", head)
    head = head.split(" : ")[0].strip()
    words = head.split()
    name = words[-1] if words else head
    name = name.lstrip("*&~") if not name.startswith("operator") else name
    name = re.sub(r"<.*$", "", name) if not name.startswith("operator") else name
    if not name:
        return ""
    if "::" in name:
        return name if name.startswith(namespace.split("::")[0]) else (namespace + "::" + name if namespace else name)
    scope = owner or namespace
    return f"{scope}::{name}" if scope else name


class Page:
    """Converts one generated page. Walks lines once; each directive consumes
    the block indented under it. Records the sections it opens (headings,
    rubrics and signatures) for the address table; `symbol` is the type a
    type's page documents, whose own signature opens no section (the page is
    that type's)."""

    def __init__(self, text: str, symbol: str = "") -> None:
        self.lines: list[str] = text.split("\n")
        self.at: int = 0
        self.out: list[str] = []
        self.source: str = ""
        self.title: str = ""
        self.symbol: str = symbol
        self.kind: str = ""
        self.namespace: str = NAMESPACE
        self.text = PageText("", "")
        # The symbols of the signatures the current block is inside.
        self.owners: list[str] = []

    def emit(self, *fields: str) -> None:
        self.out.append("\t".join(fields))

    def heading(self, level: int, title: str) -> None:
        anchor = self.text.anchor(heading_slug(title))
        self.emit(f"h{level}", anchor, clean(title))
        self.text.sections.append(Section(level, anchor, "heading", plain(clean(title))))

    def block_end(self, start: int, base: int) -> int:
        index: int = start
        while index < len(self.lines):
            line: str = self.lines[index]
            if line.strip() and indent_of(line) <= base:
                return index
            index += 1
        return index

    def paragraph(self) -> None:
        collected: list[str] = []
        while self.at < len(self.lines):
            stripped: str = self.lines[self.at].strip()
            if not stripped or stripped.startswith(".. ") or re.match(r'^:[A-Za-z ]+:$', stripped):
                break
            collected.append(stripped)
            self.at += 1
        if collected and collected[0].startswith(("* ", "- ")):
            for item in " ".join(collected).split(" * " if collected[0].startswith("*") else " - "):
                self.emit("li", "0", inline(item.lstrip("*- ").strip()))
            return
        self.emit("p", inline(" ".join(collected)))

    def code_block(self, base: int) -> None:
        end: int = self.block_end(self.at, base)
        body: list[str] = self.lines[self.at:end]
        while body and not body[0].strip():
            body.pop(0)
        while body and not body[-1].strip():
            body.pop()
        depth: int = min((indent_of(l) for l in body if l.strip()), default=0)
        for line in body:
            self.emit("code", line[depth:].replace("\t", "    "))
        self.emit("codeend")
        self.at = end

    def signature(self, kind: str, text: str, base: int) -> None:
        owner = self.owners[-1] if self.owners else ""
        symbol = symbol_of(text, self.namespace, owner)
        nesting = len(self.owners)
        if nesting == 0 and not self.kind:
            self.kind = kind
        if symbol and nesting == 0 and symbol == self.symbol:
            self.emit("sig", "", clean(text))
        elif symbol:
            name = symbol.split("::")[-1]
            anchor = self.text.anchor(name)
            self.emit("sig", anchor, clean(text))
            self.text.sections.append(Section(SIGNATURE_RANK + nesting, anchor, kind, name, symbol))
        else:
            self.emit("sig", "", clean(text))
        end: int = self.block_end(self.at, base)
        if any(l.strip() for l in self.lines[self.at:end]):
            self.emit("in")
            self.owners.append(symbol or owner)
            self.walk(end)
            self.owners.pop()
            self.emit("out")
        self.at = end

    def field_list(self, name: str, base: int) -> None:
        end: int = self.block_end(self.at, base)
        self.heading(3, name)
        if name == "Inherited":
            self.walk(end)
            return
        while self.at < end:
            line: str = self.lines[self.at]
            entry: re.Match[str] | None = re.match(r'\s*\*\*(\w+)\*\*\s*:\s*(.*)$', line)
            if entry is None:
                self.at += 1
                continue
            item_indent: int = indent_of(line)
            self.at += 1
            self.emit("dt", entry.group(1), BOLD + entry.group(1) + BOLD + " : " + inline(entry.group(2)))
            description_end: int = self.block_end(self.at, item_indent)
            words: list[str] = [l.strip() for l in self.lines[self.at:description_end] if l.strip()]
            if words:
                self.emit("dd", inline(" ".join(words)))
            self.at = description_end
        self.at = end

    def list_table(self, base: int) -> None:
        end: int = self.block_end(self.at, base)
        header: bool = False
        rows: list[list[str]] = []
        for line in self.lines[self.at:end]:
            stripped: str = line.strip()
            if stripped.startswith(":header-rows:"):
                header = True
            elif stripped.startswith("* - ") or stripped == "* -":
                rows.append([stripped[4:]])
            elif (stripped.startswith("- ") or stripped == "-") and rows:
                # A cell with nothing in it ("-" and spaces, as the
                # library pages write a type with no summary) is an empty
                # cell, not a "-" on the end of the cell before.
                rows[-1].append(stripped[2:])
            elif stripped and rows and not stripped.startswith(":"):
                rows[-1][-1] += " " + stripped
        for index, row in enumerate(rows):
            self.emit("th" if header and index == 0 else "tr", *[inline(cell) for cell in row])
        self.at = end

    def see_also(self, base: int) -> None:
        end: int = self.block_end(self.at, base)
        self.heading(3, "See also")
        lines: list[str] = [l for l in self.lines[self.at:end] if l.strip()]
        top: int = min((indent_of(l) for l in lines), default=0)
        for line in lines:
            self.emit("dt" if indent_of(line) == top else "dd", *([""] if indent_of(line) == top else []),
                      inline(line.strip()))
        self.at = end

    def preview(self, argument: str, base: int) -> None:
        end: int = self.block_end(self.at, base)
        control: str = argument.strip().removeprefix("controls/")
        alt: str = ""
        for line in self.lines[self.at:end]:
            if line.strip().startswith(":alt:"):
                alt = line.strip()[5:].strip()
        self.emit("fig", control, clean(alt))
        self.at = end

    def walk(self, end: int) -> None:
        while self.at < end:
            line: str = self.lines[self.at]
            stripped: str = line.strip()
            base: int = indent_of(line)
            if not stripped:
                self.at += 1
                continue
            if (self.at + 1 < len(self.lines) and re.match(r'^[=#]+$', self.lines[self.at + 1].strip())
                    and base == 0):
                self.title = stripped
                self.emit("h1", clean(stripped))
                self.at += 2
                continue
            if re.match(r'^[=#*~^-]{3,}$', stripped):
                self.at += 1
                continue
            if self.at + 1 < len(self.lines) and re.match(r'^[-~^]{3,}$', self.lines[self.at + 1].strip()):
                self.heading(2, stripped)
                self.at += 2
                continue
            if stripped.startswith(":gf_source:"):
                self.source = stripped.split(":", 2)[2].strip()
                self.at += 1
                continue
            directive: re.Match[str] | None = re.match(r'\.\. ([\w:-]+)::\s*(.*)$', stripped)
            if directive is not None:
                name: str = directive.group(1)
                argument: str = directive.group(2)
                self.at += 1
                if name in ("code-block", "code"):
                    self.code_block(base)
                elif name == "cpp:namespace":
                    self.namespace = argument.strip() or NAMESPACE
                elif name.startswith("cpp:"):
                    self.signature(name[4:], argument, base)
                elif name == "rubric":
                    self.heading(2, argument)
                elif name == "list-table":
                    self.list_table(base)
                elif name == "seealso":
                    self.see_also(base)
                elif name == "gf-preview":
                    self.preview(argument, base)
                else:
                    self.at = self.block_end(self.at, base)
                continue
            if stripped.startswith(".. "):
                self.at = self.block_end(self.at + 1, base)
                continue
            field: re.Match[str] | None = re.match(r'^:([A-Za-z ]+):$', stripped)
            if field is not None:
                self.at += 1
                self.field_list(field.group(1), base)
                continue
            self.paragraph()

    def render(self) -> list[str]:
        self.walk(len(self.lines))
        return self.out


def topic_title(text: str, fallback: str) -> str:
    lines: list[str] = text.split("\n")
    for index, line in enumerate(lines[:-1]):
        if line.strip() and re.match(r'^[=#]+$', lines[index + 1].strip()):
            return line.strip()
    return fallback


COMMIT_LENGTH = 12


class Inputs:
    """Where one root keeps the reference inputs, and the build they describe."""

    def __init__(self, api: Path, registry: Path, version: str, commit: str, docs: Path | None) -> None:
        self.api: Path = api
        self.registry: Path = registry
        self.version: str = version
        self.commit: str = commit
        # The written books' docs/ folder, in a checkout.
        self.docs: Path | None = docs


def checkout_commit(root: Path) -> str:
    """The checkout's HEAD, or "" when the root is not a git checkout."""
    try:
        result = subprocess.run(["git", "-C", str(root), "rev-parse", "HEAD"], capture_output=True, text=True)
    except OSError:
        return ""
    return result.stdout.strip() if result.returncode == 0 else ""


def locate(root: Path) -> Inputs:
    """The inputs of a checkout or of an installed SDK prefix; raises SystemExit naming what is missing."""
    if (root / "manifests/controls.json").is_file() and (root / "docs/api").is_dir():
        found: re.Match[str] | None = None
        if (root / "CMakeLists.txt").is_file():
            found = re.search(r'project\(GUIForms VERSION ([\d.]+)', (root / "CMakeLists.txt").read_text())
        return Inputs(root / "docs/api", root / "manifests/controls.json",
                      found.group(1) if found is not None else "", checkout_commit(root), root / "docs")
    share: Path = root / "share/GUIForms"
    if (share / "ledgers/controls.json").is_file() and (share / "docs/api").is_dir():
        version: str = ""
        config: Path = root / "lib/cmake/GUIForms/GUIFormsConfigVersion.cmake"
        if config.is_file():
            match: re.Match[str] | None = re.search(r'set\(PACKAGE_VERSION "([\d.]+)"\)', config.read_text())
            version = match.group(1) if match is not None else ""
        revision: Path = share / "docs/api/REVISION"
        commit: str = revision.read_text().strip() if revision.is_file() else ""
        return Inputs(share / "docs/api", share / "ledgers/controls.json", version, commit, None)
    raise SystemExit(f"{root} holds no GUI.Forms reference inputs: neither a checkout (manifests/controls.json, "
                     "docs/api/) nor an installed SDK (share/GUIForms/ledgers/controls.json, share/GUIForms/docs/api/)")


def settle(found: str, requested: str, what: str, root: Path, same: Callable[[str, str], bool]) -> str:
    """The requested value when the root agrees with it (or cannot say), else the root's own."""
    if requested and found and not same(found, requested):
        raise SystemExit(f"{root} describes GUI.Forms {what} {found}, not the {requested} the program is built "
                         "against: point the build at the inputs of that build")
    value: str = requested or found
    if not value:
        raise SystemExit(f"{root} does not say its GUI.Forms {what}: pass --{what}")
    return value


# ---------------------------------------------------------------- the phrasing table

OTHERS = re.compile(r"windows forms|winforms|win32|wpf|\bqt\b|gtk|habit|need", re.I)
IDENT = re.compile(r"[A-Za-z_][A-Za-z0-9_]*(?:(?:\.|::)[A-Za-z_][A-Za-z0-9_]*)*(?:\(\))?")


class Phrasing:
    """The phrasing table: the words people bring and where GUI.Forms speaks
    of them. Nothing is computed from statistics: every entry is read from
    something a person wrote, a porting table in a page (a column for another
    toolkit beside a column for GUI.Forms) or the control registry's Windows
    Forms counterpart. From the design's working reference
    (work/reference/ref_phrasing.py, MIT)."""

    def __init__(self) -> None:
        self.rows: list[tuple[str, str, str]] = []
        self.seen: set[tuple[str, str]] = set()

    def add(self, say: str, means: str, via: str) -> None:
        say = clean(say.strip().strip("`").removesuffix("()").strip())
        key = (say.casefold(), means)
        if len(say) < 3 or key in self.seen:
            return
        self.seen.add(key)
        self.rows.append((say, means, clean(via)))

    def from_tables(self, text: str) -> None:
        sys.path.insert(0, str(Path(__file__).resolve().parent))
        try:
            import reference_oracle
        finally:
            sys.path.pop(0)
        model = reference_oracle.ReferenceText(text)
        for section in model.sections:
            head: list[str] | None = None
            for block in section.blocks:
                if block.kind != "row":
                    head = None
                    continue
                cells = [c.strip() for c in block.cells]
                if block.head:
                    head = cells if (len(cells) >= 2 and OTHERS.search(cells[0])
                                     and any("gui.forms" in c.lower() for c in cells[1:])) else None
                    continue
                if head is None or not cells or not cells[0]:
                    continue
                via = f"porting table, {section.title}"
                left = cells[0]
                for match in IDENT.finditer(left):
                    word = match.group()
                    if any(c.isupper() for c in word[1:]) or word.endswith("()") or "_" in word or "." in word \
                            or (word[0].isupper() and len(word) > 3 and word.lower() not in ("windows", "forms")):
                        self.add(word, section.address, via)
                if len(left.split()) <= 5:
                    self.add(left, section.address, via)

    def from_registry(self, registry: list[dict], symbols: set[str]) -> None:
        for entry in registry:
            target = f"{NAMESPACE}::{entry['type']}"
            counterpart = (entry.get("winforms") or "").strip()
            if target not in symbols or not counterpart or counterpart.lower() in ("none", "-", entry["type"].lower()):
                continue
            for name in re.split(r"[,/;]| and | or ", counterpart):
                name = name.strip()
                if IDENT.fullmatch(name):
                    self.add(name, target, "control registry: the Windows Forms counterpart of " + entry["type"])

    def lines(self) -> list[str]:
        return [f"phrase\t{say}\t{means}\t{via}" for say, means, via in self.rows]


# ---------------------------------------------------------------- the whole text

def write_text(inputs: Inputs, version: str, commit: str, stxlib: Path | None) -> tuple[str, list[str], dict[str, str]]:
    """The reference text, the notes worth saying (links leaving the book,
    pages in no toctree), and the book's figures with their text outlined, by
    file name (written to book_figures/ beside the text)."""
    registry: list[dict] = json.loads(inputs.registry.read_text())["controls"]
    api: Path = inputs.api
    generated: Path = api / "generated"
    type_files: list[Path] = sorted(generated.glob("gui_forms.*.rst"))
    PAGES.types.clear()
    for path in type_files:
        PAGES.types.add(path.stem.split(".", 1)[1])
    purposes: dict[str, str] = {e["type"]: e["purpose"] for e in registry}
    category_of: dict[str, str] = {e["type"]: e["category"] for e in registry if e["type"] in PAGES.types}
    categories: dict[str, list[str]] = {}
    for entry in registry:
        if entry["type"] in PAGES.types:
            categories.setdefault(entry["category"], []).append(entry["type"])
    topics: list[tuple[str, str, list[str]]] = []
    for path in sorted(api.glob("library.*.rst")):
        text: str = path.read_text()
        stem: str = path.stem.split(".", 1)[1]
        types: list[str] = [t for t in dict.fromkeys(re.findall(r'generated/gui_forms\.(\w+)', text))
                            if t in PAGES.types]
        topics.append((stem, topic_title(text, stem), types))

    docs = inputs.docs.resolve() if inputs.docs is not None else None
    substitutions = read_substitutions(docs.parent) if docs is not None else {}
    library = Library(docs, stxlib.resolve() if stxlib is not None else None, substitutions)
    fonts = docs.parent / "assets/fonts" if docs is not None else None
    if fonts is not None and (fonts / "Portsmouth.ttf").is_file():
        library.outliner = Outliner(fonts)
    library.links.types = set(PAGES.types)
    library.links.topics = {stem for stem, _, _ in topics}

    writer = Writer()
    for name in PAGES.types:
        writer.reserve(f"{NAMESPACE}::{name}", f"type/{name}")
    home_label: str = "GUI.Forms"
    home: tuple[str, str] = ("home", home_label)
    writer.tree_row(0, "home", home_label, "root")

    # Home: the book's parts, then the controls and the library.
    before_api = [key for key in ("guide", "how") if library.has(key)]
    after_api = [key for key in ("stxc", "stxlib", "building", "dev", "release") if library.has(key)]
    home_body: list[str] = [
        "h1\tThe book of GUI.Forms",
        "p\tThe user guide (how GUI.Forms works and the STXC rules among it), the controls, the API reference "
        "generated from the library's public headers, building, development and the release notes. Pick a part "
        "below or in the contents, or type a name, words or an address in the search field.",
    ]
    for key in before_api:
        home_body.append(f"card\tgroup/{key}\t{clean(library.label(key))}\t")
    home_body.append("card\tgroup/controls\tControls\tThe controls of the registry, by category")
    home_body.append("card\tgroup/library\tLibrary\tThe library's topics and the types they document")
    home_body.append("card\tgroup/all\tAll types, A to Z\tEvery type with a page of its own")
    for key in after_api:
        target = "doc/stxc" if key == "stxc" else f"group/{key}"
        home_body.append(f"card\t{target}\t{clean(library.label(key))}\t")
    home_body.append("h2\t\tControls")
    home_body.extend(f"card\tgroup/category/{c}\t{c}\t{len(categories[c])} controls" for c in sorted(categories))
    home_body.append("h2\t\tLibrary")
    home_body.extend(f"card\ttopic/{stem}\t{clean(title)}\t{len(types)} types" for stem, title, types in topics)
    # Its two headings have no anchor and open no section: the parts they
    # list have their own.
    home_page = PageText("home", home_label, crumbs=[home], body=home_body)
    writer.add_page(home_page, 0, "gui.forms", "book", "gui.forms")

    for key in before_api:
        library.emit(key, writer, home)

    def type_page(name: str, crumbs: list[tuple[str, str]], depth: int) -> None:
        symbol = f"{NAMESPACE}::{name}"
        converted = Page((generated / f"gui_forms.{name}.rst").read_text(), symbol)
        converted.text = PageText(f"type/{name}", name)
        body = converted.render()
        page = converted.text
        page.source = converted.source
        page.crumbs = crumbs + [(f"type/{name}", name)]
        page.body = body
        writer.add_page(page, depth, symbol, converted.kind or "type", f"gui.forms.types.{slug(name)}", symbol)

    # Controls: a page a category, each control's page under its category.
    controls_crumbs: list[tuple[str, str]] = [home, ("group/controls", "Controls")]
    writer.tree_row(1, "group/controls", "Controls", "book")
    writer.add_page(PageText("group/controls", "Controls", crumbs=controls_crumbs, body=[
        "h1\tControls",
        "p\tThe controls of the registry (controls.json), by category.",
        *[f"card\tgroup/category/{c}\t{c}\t{len(categories[c])} controls" for c in sorted(categories)],
    ]), 1, "gui.forms.controls", "group", "gui.forms.controls")
    for category in sorted(categories):
        writer.tree_row(2, f"group/category/{category}", category, "book")
        category_crumbs = controls_crumbs + [(f"group/category/{category}", category)]
        writer.add_page(PageText(f"group/category/{category}", category, crumbs=category_crumbs,
                                 body=[f"h1\t{category}",
                                       *[f"card\ttype/{t}\t{t}\t{clean(purposes.get(t, ''))}"
                                         for t in sorted(categories[category])]]),
                        2, f"gui.forms.controls.{slug(category)}", "group", f"gui.forms.controls.{slug(category)}")
        for name in sorted(categories[category]):
            writer.tree_row(3, f"type/{name}", name, "control")
            type_page(name, controls_crumbs + [(f"group/category/{category}", category)], 3)

    # The library's topics, each with the types it documents.
    library_crumbs: list[tuple[str, str]] = [home, ("group/library", "Library")]
    writer.tree_row(1, "group/library", "Library", "book")
    writer.add_page(PageText("group/library", "Library", crumbs=library_crumbs, body=[
        "h1\tLibrary",
        *[f"card\ttopic/{stem}\t{clean(title)}\t{len(types)} types" for stem, title, types in topics],
    ]), 1, "gui.forms.library", "group", "gui.forms.library")
    for stem, title, types in topics:
        writer.tree_row(2, f"topic/{stem}", title, "book")
        for name in types:
            writer.tree_row(3, f"type/{name}", name, "type")
        converted = Page((api / f"library.{stem}.rst").read_text())
        converted.text = PageText(f"topic/{stem}", title)
        body = converted.render()
        body.extend(f"card\ttype/{t}\t{t}\t{clean(purposes.get(t, ''))}" for t in types)
        page = converted.text
        page.crumbs = library_crumbs + [(f"topic/{stem}", title)]
        page.body = body
        writer.add_page(page, 2, f"gui.forms.library.{slug(stem)}", "topic", f"gui.forms.library.{slug(stem)}")

    # Every type, A to Z; the pages of the types that are not controls.
    all_crumbs: list[tuple[str, str]] = [home, ("group/all", "All types, A to Z")]
    writer.tree_row(1, "group/all", "All types, A to Z", "book")
    for name in sorted(PAGES.types, key=str.lower):
        writer.tree_row(2, f"type/{name}", name, "type")
    writer.add_page(PageText("group/all", "All types, A to Z", crumbs=all_crumbs, body=[
        "h1\tAll types, A to Z",
        *[f"card\ttype/{t}\t{t}\t{clean(purposes.get(t, ''))}" for t in sorted(PAGES.types, key=str.lower)],
    ]), 1, "gui.forms.types", "group", "gui.forms.types")
    for path in type_files:
        name: str = path.stem.split(".", 1)[1]
        if name not in category_of:
            type_page(name, all_crumbs, 2)

    for key in after_api:
        library.emit(key, writer, home)

    head: list[str] = [f"@@pack\t{version}\t{commit}", "@@tree", *writer.tree, "@@addresses", *writer.rows]
    pages_text = "\n".join(head + writer.pages) + "\n"
    phrasing = Phrasing()
    phrasing.from_tables(pages_text)
    symbols = {row.split("\t")[6] for row in writer.rows if row.split("\t")[6]}
    phrasing.from_registry(registry, symbols)
    text_out = "\n".join(head + ["@@phrasing", *phrasing.lines()] + writer.pages) + "\n"
    notes = list(dict.fromkeys(library.notes + library.links.notes))
    return text_out, notes, dict(library.figures)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--gui-forms", type=Path, required=True,
                        help="a GUI.Forms checkout or an installed GUI.Forms SDK prefix")
    parser.add_argument("--version", default="", help="the GUI.Forms version the program is built against")
    parser.add_argument("--commit", default="", help="the GUI.Forms commit the program is built against")
    parser.add_argument("--stxlib", type=Path, default=None, help="a folder of STXlib's pages (an STXlib docs/)")
    parser.add_argument("--out", type=Path, required=True)
    arguments = parser.parse_args()
    root: Path = arguments.gui_forms
    inputs: Inputs = locate(root)
    version: str = settle(inputs.version, arguments.version, "version", root, lambda a, b: a == b)
    commit: str = settle(inputs.commit, arguments.commit.lower(), "commit", root,
                         lambda a, b: a.startswith(b) or b.startswith(a))[:COMMIT_LENGTH]
    if arguments.stxlib is not None and not arguments.stxlib.is_dir():
        raise SystemExit(f"--stxlib {arguments.stxlib} is not a folder")
    try:
        text, notes, figures = write_text(inputs, version, commit, arguments.stxlib)
    except BookError as error:
        print(f"make_reference_text.py: {error}", file=sys.stderr)
        return 1
    for note in notes:
        print(f"note: {note}")
    arguments.out.parent.mkdir(parents=True, exist_ok=True)
    arguments.out.write_text(text, encoding="utf-8", newline="\n")
    figure_folder = arguments.out.parent / "book_figures"
    figure_folder.mkdir(exist_ok=True)
    for name, svg in figures.items():
        (figure_folder / name).write_text(svg, encoding="utf-8", newline="\n")
    pages = text.count("\n@@page\t")
    sections = text.split("\n@@addresses\n", 1)[1].split("\n@@phrasing\n", 1)[0].count("\n") + 1
    print(f"{arguments.out}: {len(text.encode()):,} bytes, {pages} pages, {sections} addresses")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
