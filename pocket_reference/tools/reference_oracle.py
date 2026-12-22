#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""The reference oracle: Pocket Reference's four agent calls over a reference
text, in Python, slow and exhaustive. The C++ engine (src/reference_index.cpp)
must agree with it reply for reply; tests/reference_index_tests.cpp holds it
to the golden replies this oracle writes.

    reference_oracle.py outline <text> [address] [--depth N]
    reference_oracle.py read <text> <address> [--offset N] [--budget N] [--deep]
    reference_oracle.py search <text> <words...> [--scope A] [--group G] [--cursor C] [--limit N]
    reference_oracle.py symbol <text> <name>
    reference_oracle.py golden <text> <out>      write the golden replies of GOLDEN_CALLS
    reference_oracle.py check <text> <golden>    exit 1 when the golden replies are stale
    (--json gives a reply's rows as JSON)

Adapted from the working reference of the design (work/reference/ref.py,
MIT): the same calls, rows and search, over the section model both readers
take from the markup (make_reference_text.py documents it):

- a section is a row of @@addresses (depth, address, page, anchor, kind,
  title, symbol), its parent the nearest row above it one level up;
- a page's lines give blocks to the section last opened in it: the page's
  own (anchor ""), then each h2, h3 or sig whose anchor has a row. h1 and
  cards (navigation) give none; a heading without a row is a paragraph.

Where it differs from ref.py, so that the C++ engine can agree exactly:
folding is ASCII only (A-Z to a-z; other bytes unchanged) and words are runs
of ASCII letters and digits; one-letter slips and their length filter count
UTF-8 bytes; snippets and cuts count code points; sizes are bytes; a reply
states no time; an address given to search goes to its place and is not
searched; a cursor of other content is refused whatever group it names.
"""
from __future__ import annotations

import bisect
import json
import re
import sys
from dataclasses import dataclass, field
from pathlib import Path

GROUPS = [("address", "the address typed"), ("name", "exact name"), ("name-begins", "name begins with it"),
          ("name-near", "name one letter away"), ("title", "words in a title or heading"),
          ("phrase", "the phrase in text"), ("paragraph", "all words in one paragraph"),
          ("section", "all words in one section"), ("phrasing", "related by phrasing")]
GROUP_NAMES = [g for g, _ in GROUPS]

LINK_ON = "\x03"
LINK_MID = "\x04"
MARKS = "\x01\x02\x05\x06\x07"
CRUMB_SEPARATOR = " › "
ELLIPSIS = "…"
SNIPPET_WIDTH = 150
DEFAULT_BUDGET = 4000
MINIMUM_BUDGET = 200
MAXIMUM_BUDGET = 65536
DEFAULT_LIMIT = 5
MAXIMUM_LIMIT = 50
MAXIMUM_DEPTH = 64


def runs_text(marked: str) -> str:
    """Inline text without marks or link targets: what the C++ reader's
    runs_text(parse_inline(...)) gives."""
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
        if c in MARKS or c == LINK_MID:
            continue
        out.append(c)
    return "".join(out)


def fold(text: str) -> str:
    """ASCII case folding: A-Z to a-z, everything else as it is."""
    return "".join(chr(ord(c) + 32) if "A" <= c <= "Z" else c for c in text)


RUN = re.compile(r"[A-Za-z0-9]+")
PIECE = re.compile(r"[A-Z]+(?![a-z])|[A-Z]?[a-z]+|[0-9]+")


def tokens(text: str) -> list[list[str]]:
    """Folded words in order, one entry a position. A CamelCase run gives its
    pieces and, at the first piece's place, the run joined."""
    out: list[list[str]] = []
    for match in RUN.finditer(text):
        parts = PIECE.findall(match.group())
        at = len(out)
        out.extend([fold(p)] for p in parts)
        if len(parts) > 1:
            out[at].append(fold(match.group()))
    return out


def one_edit(a: bytes, b: bytes) -> bool:
    """True when b is a with one byte wrong, missing, extra, or two
    neighbours swapped. Linear, no matrix."""
    if a == b:
        return False
    la, lb = len(a), len(b)
    if abs(la - lb) > 1:
        return False
    i = 0
    while i < min(la, lb) and a[i] == b[i]:
        i += 1
    if la == lb:
        return a[i + 1:] == b[i + 1:] or (i + 1 < la and a[i] == b[i + 1] and a[i + 1] == b[i]
                                           and a[i + 2:] == b[i + 2:])
    return a[i + 1:] == b[i:] if la > lb else a[i:] == b[i + 1:]


def what_changed(q: bytes, w: bytes) -> str:
    if len(q) == len(w):
        i = next(k for k in range(len(q)) if q[k] != w[k])
        return "two letters swapped" if q[i + 1:] != w[i + 1:] else "one letter different"
    return "one letter missing" if len(q) < len(w) else "one letter extra"


@dataclass
class Block:
    kind: str
    text: str
    name: str = ""
    head: bool = False
    cells: list[str] = field(default_factory=list)


@dataclass
class Section:
    depth: int
    address: str
    page: str
    anchor: str
    kind: str
    title: str
    symbol: str
    parent: int
    blocks: list[Block] = field(default_factory=list)


class ReferenceText:
    """The section model of one reference text."""

    def __init__(self, text: str) -> None:
        self.version = ""
        self.commit = ""
        self.sections: list[Section] = []
        self.phrasing: list[tuple[str, str, str]] = []
        pages: dict[str, list[str]] = {}
        order: list[str] = []
        state = ""
        current: list[str] | None = None
        stack: list[int] = []
        for line in text.split("\n"):
            if line.startswith("@@"):
                fields = line.split("\t")
                state = fields[0]
                current = None
                if state == "@@pack":
                    self.version = fields[1] if len(fields) > 1 else ""
                    self.commit = fields[2] if len(fields) > 2 else ""
                elif state == "@@page":
                    page_id = fields[1] if len(fields) > 1 else ""
                    if page_id not in pages:
                        pages[page_id] = []
                        order.append(page_id)
                    current = pages[page_id]
                continue
            if state == "@@addresses":
                fields = line.split("\t")
                if len(fields) < 7:
                    continue
                depth = int(fields[0])
                while stack and self.sections[stack[-1]].depth >= depth:
                    stack.pop()
                parent = stack[-1] if stack else -1
                self.sections.append(Section(depth, fields[1], fields[2], fields[3], fields[4], fields[5], fields[6],
                                             parent))
                stack.append(len(self.sections) - 1)
            elif state == "@@phrasing":
                fields = line.split("\t")
                if len(fields) >= 4 and fields[0] == "phrase":
                    self.phrasing.append((fields[1], fields[2], fields[3]))
            elif current is not None:
                current.append(line)
        self.generation = f"{self.version}+{self.commit}"
        self.by_addr = {s.address: i for i, s in enumerate(self.sections)}
        self.by_place = {(s.page, s.anchor): i for i, s in enumerate(self.sections)}
        for page_id in order:
            self.read_page(page_id, pages[page_id])

    def read_page(self, page_id: str, lines: list[str]) -> None:
        at = self.by_place.get((page_id, ""), -1)
        code: list[str] | None = None
        code_at = -1
        for line in lines:
            fields = line.split("\t")
            key = fields[0]
            if key == "code":
                if code is None:
                    code = []
                    code_at = at
                code.append(line[5:])
                continue
            if code is not None:
                self.add(code_at, Block("code", "\n".join(code)))
                code = None
            def f(k: int) -> str:
                return fields[k] if k < len(fields) else ""
            if key in ("h2", "h3"):
                found = self.by_place.get((page_id, f(1)))
                if found is not None and f(1):
                    at = found
                else:
                    self.add(at, Block("para", runs_text(f(2))))
            elif key == "sig":
                found = self.by_place.get((page_id, f(1)))
                if found is not None and f(1):
                    at = found
                self.add(at, Block("sig", f(2)))
            elif key in ("p", "dd"):
                self.add(at, Block("para", runs_text(f(1))))
            elif key == "li":
                self.add(at, Block("item", runs_text(f(2)), name=f(1)))
            elif key == "note":
                self.add(at, Block("note", runs_text(f(2)), name=f(1)))
            elif key in ("image", "fig"):
                # A figure without a caption reads as its own name.
                self.add(at, Block("figure", runs_text(f(2)) or f(1), name=f(1)))
            elif key == "dt":
                self.add(at, Block("member", runs_text(f(2)), name=f(1)))
            elif key in ("th", "tr"):
                cells = [runs_text(c) for c in fields[1:]]
                self.add(at, Block("row", " | ".join(cells), head=key == "th", cells=cells))
        if code is not None:
            self.add(code_at, Block("code", "\n".join(code)))

    def add(self, at: int, block: Block) -> None:
        if at >= 0:
            self.sections[at].blocks.append(block)


class Reference:
    """The four calls over one reference text."""

    RENDER = {"para": "p", "item": "-", "row": "|", "code": "code", "sig": "sig", "member": "member",
              "note": "note", "figure": "figure"}

    def __init__(self, text: str) -> None:
        model = ReferenceText(text)
        self.model = model
        self.generation = model.generation
        self.S = model.sections
        self.by_addr = model.by_addr
        n = len(self.S)
        self.kids: list[list[int]] = [[] for _ in range(n)]
        for i, s in enumerate(self.S):
            if s.parent >= 0:
                self.kids[s.parent].append(i)
        self.end = list(range(n))
        for i in range(n - 1, -1, -1):
            if self.kids[i]:
                self.end[i] = self.end[self.kids[i][-1]]
        self.text_bytes = [sum(len(b.text.encode()) for b in s.blocks) for s in self.S]
        self.prefix = [0]
        for size in self.text_bytes:
            self.prefix.append(self.prefix[-1] + size)
        self.names: dict[str, list[int]] = {}
        for i, s in enumerate(self.S):
            keys = [fold(s.title)]
            if s.symbol:
                keys.append(fold(s.symbol))
                keys.append(fold(s.symbol.split("::")[-1]))
            for k in dict.fromkeys(keys):
                self.names.setdefault(k, []).append(i)
        self.name_keys = sorted(self.names, key=lambda k: k.encode())
        self.post: dict[str, list[tuple[int, int, int]]] = {}
        for i, s in enumerate(self.S):
            texts = [(-1, s.title)] + [(k, b.text) for k, b in enumerate(s.blocks)]
            for b, text in texts:
                for pos, forms in enumerate(tokens(text)):
                    for t in forms:
                        self.post.setdefault(t, []).append((i, b, pos))
        self.vocabulary = sorted(self.post, key=lambda k: k.encode())
        self.phrase_keys: dict[str, list[int]] = {}
        for k, (say, _, _) in enumerate(model.phrasing):
            self.phrase_keys.setdefault(" ".join(t[0] for t in tokens(say)), []).append(k)

    # ---------------------------------------------------------- the one-letter channel
    def near(self, word: str, names: bool) -> list[str]:
        pool = self.name_keys if names else self.vocabulary
        typed = word.encode()
        n = len(typed)
        out = []
        for w in pool:
            encoded = w.encode()
            if n - 1 <= len(encoded) <= n + 1 and one_edit(typed, encoded):
                out.append(w)
        return out

    # ---------------------------------------------------------- outline and read
    def crumb(self, i: int) -> str:
        chain = []
        while i >= 0:
            chain.append(self.S[i].title)
            i = self.S[i].parent
        return CRUMB_SEPARATOR.join(reversed(chain[:-1])) if len(chain) > 1 else chain[0]

    def resolve(self, addr: str) -> int | None:
        if addr in self.by_addr:
            return self.by_addr[addr]
        hits = self.names.get(fold(addr), [])
        return hits[0] if len(hits) == 1 else None

    def outline(self, addr: str = "gui.forms", depth: int = 1) -> list[tuple[str, ...]]:
        i = self.resolve(addr)
        if i is None:
            return self.fail(f"no such address: {addr}", self.suggest(addr))
        depth = max(1, min(depth, MAXIMUM_DEPTH))
        rows: list[tuple[str, ...]] = [("at", self.S[i].address, self.S[i].title, self.crumb(i))]
        for k in range(i + 1, self.end[i] + 1):
            d = self.S[k].depth - self.S[i].depth
            if d > depth:
                continue
            under = self.end[k] - k
            size = self.prefix[self.end[k] + 1] - self.prefix[k]
            rows.append(("child", str(d), self.S[k].address, self.S[k].title, str(under), str(size)))
        return self.done("outline", rows)

    def lines_of(self, i: int) -> list[tuple[str, ...]]:
        s = self.S[i]
        out: list[tuple[str, ...]] = [("h", str(s.depth), s.address, s.title)]
        for b in s.blocks:
            tag = self.RENDER[b.kind]
            if b.kind in ("member", "note", "figure"):
                out.append((tag, b.name, b.text))
            elif b.kind == "item":
                out.append((tag, b.name, b.text))
            elif b.kind == "code":
                out.extend((tag, line) for line in b.text.split("\n"))
            else:
                out.append((tag, b.text))
        return out

    def read(self, addr: str, offset: int = 0, budget: int = DEFAULT_BUDGET, deep: bool = False):
        i = self.resolve(addr)
        if i is None:
            return self.fail(f"no such address: {addr}", self.suggest(addr))
        budget = max(MINIMUM_BUDGET, min(int(budget), MAXIMUM_BUDGET))
        offset = max(0, int(offset))
        lines: list[tuple[str, ...]] = []
        for k in range(i, (self.end[i] if deep else i) + 1):
            lines.extend(self.lines_of(k))
        total = sum(sum(len(f.encode()) for f in row) + len(row) for row in lines)
        rows: list[tuple[str, ...]] = [("at", self.S[i].address, self.S[i].title, self.crumb(i))]
        pos, used = 0, 0
        nxt = None
        for row in lines:
            size = sum(len(f.encode()) for f in row) + len(row)
            if pos >= offset:
                if used and used + size > budget:
                    nxt = pos
                    break
                rows.append(row)
                used += size
            pos += size
        if not deep and self.kids[i]:
            rows.extend(("below", self.S[k].address, self.S[k].title) for k in self.kids[i])
        rows.append(("extent", str(offset), str(nxt if nxt is not None else total), str(total),
                     "more" if nxt is not None else "end"))
        return self.done("read", rows)

    # ---------------------------------------------------------- search
    def snippet(self, i: int, b: int, pos: int) -> str:
        text = self.S[i].title if b < 0 else self.S[i].blocks[b].text
        count = 0
        at = 0
        for match in RUN.finditer(text):
            n = len(PIECE.findall(match.group()))
            if count + n > pos:
                at = match.start()
                break
            count += n
        start = max(0, at - SNIPPET_WIDTH // 3)
        cut = text[start:start + SNIPPET_WIDTH].replace("\n", " ")
        return (ELLIPSIS if start else "") + cut + (ELLIPSIS if start + SNIPPET_WIDTH < len(text) else "")

    def search(self, query: str, scope: str | None = None, group: str | None = None, cursor: str | None = None,
               limit: int = DEFAULT_LIMIT):
        lo, hi = 0, len(self.S) - 1
        if scope:
            r = self.resolve(scope)
            if r is None:
                return self.fail(f"no such scope: {scope}", self.suggest(scope))
            lo, hi = r, self.end[r]
        if group and group not in GROUP_NAMES:
            return self.fail(f"no such group: {group}", [])
        start_at = 0
        if cursor:
            gen, colon, n = cursor.partition(":")
            if not colon or gen != self.generation:
                return self.fail("that cursor belongs to other content; search again", [])
            if not n.isdigit():
                return self.fail("that cursor is not one this reference gave", [])
            start_at = int(n)

        def inside(i: int) -> bool:
            return lo <= i <= hi

        raw = query.strip()
        words = [t[0] for t in tokens(raw)]
        if not words:
            return self.fail("nothing to search for", [])
        found: dict[str, list[tuple[int, int, int, str]]] = {g: [] for g in GROUP_NAMES}
        notes: list[str] = []
        if raw in self.by_addr and inside(self.by_addr[raw]):
            found["address"].append((self.by_addr[raw], -1, 0, "address"))
            return self.reply(raw, scope, lo, hi, found, notes, group, cursor, start_at, limit)
        key = fold(raw)
        joined = "".join(words)
        exact_set: set[int] = set()
        for k in {key, joined, "::".join(words), "_".join(words)}:
            exact_set.update(self.names.get(k, []))
        exact = sorted(i for i in exact_set if inside(i))
        found["name"] = [(i, -1, 0, "its name is " + (self.S[i].symbol or self.S[i].title)) for i in exact]
        if len(joined.encode()) >= 2:
            begins: set[tuple[int, int, int, str]] = set()
            for probe in {key, joined, "_".join(words)}:
                at = bisect.bisect_left([k.encode() for k in self.name_keys], probe.encode())
                while at < len(self.name_keys) and self.name_keys[at].startswith(probe):
                    if self.name_keys[at] != probe:
                        for i in self.names[self.name_keys[at]]:
                            if inside(i) and i not in exact_set:
                                begins.add((i, -1, 0, "name begins " + probe))
                    at += 1
            found["name-begins"] = sorted(begins, key=self.hit_order)
        if not exact and len(joined.encode()) >= 4:
            near: set[tuple[int, int, int, str]] = set()
            for typed in dict.fromkeys(["_".join(words), joined, "::".join(words)]):
                for w in self.near(typed, True):
                    for i in self.names[w]:
                        if inside(i):
                            near.add((i, -1, 0, f"{typed} → {w}: {what_changed(typed.encode(), w.encode())}"))
            found["name-near"] = sorted(near, key=self.hit_order)
        terms: list[tuple[str, list[str], str | None]] = []
        for w in words:
            if w in self.post:
                other = w[:-1] if w.endswith("s") else w + "s"
                if len(w) >= 4 and other in self.post:
                    terms.append((w, [w, other], None))
                    notes.append(f"{w} also read as {other}")
                else:
                    terms.append((w, [w], None))
            else:
                alt = self.near(w, False) if len(w) >= 4 else []
                note = f"{w} is not in the text" + (f"; near: {', '.join(alt[:6])}" if alt else "")
                terms.append((w, alt, note))
                notes.append(note)
        lists = [[p for a in alts for p in self.post[a]] for _, alts, _ in terms]
        near_used = "; ".join(f"{w} → {alts[0]}" for w, alts, n in terms if n and alts)
        why_near = (" (near spelling: " + near_used + ")") if near_used else ""
        if all(lists):
            sets = [set(lst) for lst in lists]
            by_block = [set((i, b) for i, b, _ in lst) for lst in lists]
            by_section = [set(i for i, _, _ in lst) for lst in lists]
            phrase_at: dict[tuple[int, int], int] = {}
            if len(words) > 1:
                for i, b, p in lists[0]:
                    if all((i, b, p + k) in sets[k] for k in range(1, len(words))):
                        phrase_at.setdefault((i, b), p)
            both = set.intersection(*by_block)
            for (i, b) in sorted(both):
                if not inside(i):
                    continue
                p = phrase_at.get((i, b))
                first = min(pp for ii, bb, pp in lists[0] if (ii, bb) == (i, b))
                if b < 0:
                    found["title"].append((i, b, first, ("the phrase" if p is not None else "all words")
                                           + " in the title" + why_near))
                elif p is not None:
                    found["phrase"].append((i, b, p, "the phrase, in a " + self.S[i].blocks[b].kind + why_near))
                else:
                    found["paragraph"].append((i, b, first, "all words in one " + self.S[i].blocks[b].kind
                                               + why_near))
            titled = {i for i, _, _, _ in found["title"]}
            blocked = {i for g in ("phrase", "paragraph") for i, _, _, _ in found[g]}
            for i in sorted(set.intersection(*by_section)):
                if inside(i) and i not in blocked and i not in titled:
                    b, p = min((bb, pp) for ii, bb, pp in lists[0] if ii == i)
                    found["section"].append((i, b, p, "all words in this section, apart" + why_near))
        probe = " ".join(words)
        seen: set[tuple[int, str]] = set()
        for k in self.phrase_keys.get(probe, []):
            say, means, via = self.model.phrasing[k]
            i = self.by_addr.get(means)
            if i is not None and inside(i) and (i, via) not in seen:
                seen.add((i, via))
                found["phrasing"].append((i, -1, 0, f"“{say}” is spoken of here ({via})"))
        return self.reply(raw, scope, lo, hi, found, notes, group, cursor, start_at, limit)

    @staticmethod
    def hit_order(hit: tuple[int, int, int, str]) -> tuple[int, int, int, bytes]:
        return (hit[0], hit[1], hit[2], hit[3].encode())

    def reply(self, raw, scope, lo, hi, found, notes, group, cursor, start_at, limit):
        rows: list[tuple[str, ...]] = [("query", raw, "scope " + (self.S[lo].address if scope else "everything"))]
        limit = max(1, min(int(limit), MAXIMUM_LIMIT))
        for g, label in GROUPS:
            items = found[g]
            if group and g != group:
                continue
            if not items:
                continue
            start = start_at if (cursor and group == g) else 0
            rows.append(("group", g, label, str(len(items))))
            for i, b, p, why in items[start:start + limit]:
                s = self.S[i]
                rows.append(("hit", s.address, s.title, self.crumb(i), self.snippet(i, b, p), why))
            if start + limit < len(items):
                rows.append(("more", g, f"{self.generation}:{start + limit}", str(len(items) - start - limit)))
        for n in notes:
            rows.append(("note", n))
        counts = ", ".join(f"{g} {len(found[g])}" for g in GROUP_NAMES if found[g]) or "nothing found"
        rows.append(("searched", f"{hi - lo + 1} sections", counts, "complete"))
        return self.done("search", rows)

    # ---------------------------------------------------------- symbol
    def symbol(self, name: str):
        hits = [i for i in self.names.get(fold(name), []) if self.S[i].symbol]
        if not hits:
            return self.fail(f"no symbol named {name}", self.suggest(name))
        rows: list[tuple[str, ...]] = []
        if len(hits) > 1:
            exact = [i for i in hits if fold(self.S[i].symbol) == fold(name)]
            if exact:
                hits = exact
        for i in hits[:8]:
            s = self.S[i]
            rows.append(("symbol", s.symbol, s.kind, s.address, self.crumb(i)))
            for b in s.blocks[:3]:
                if b.kind in ("sig", "para"):
                    rows.append((self.RENDER[b.kind], b.text[:400]))
            if self.kids[i]:
                titles = ", ".join(self.S[k].title for k in self.kids[i][:14])
                rows.append(("members", str(len(self.kids[i])), titles + (ELLIPSIS if len(self.kids[i]) > 14 else "")))
        if len(hits) > 8:
            rows.append(("note", f"{len(hits) - 8} more share this name; give the qualified name"))
        return self.done("symbol", rows)

    # ---------------------------------------------------------- replies
    def suggest(self, text: str) -> list[str]:
        key = fold(text.split(".")[-1].split("::")[-1])
        near = self.near(key, True)[:5] if len(key.encode()) >= 4 else []
        return [self.S[self.names[w][0]].address for w in near]

    def done(self, call: str, rows):
        return [("generation", self.generation)] + rows + [("ok", call)]

    def fail(self, message: str, suggestions: list[str]):
        return [("generation", self.generation)] + [("did-you-mean", s) for s in suggestions] + [("error", message)]


def render(rows, as_json: bool) -> str:
    if as_json:
        return json.dumps({"rows": [list(row) for row in rows]}, ensure_ascii=False, separators=(",", ":"))
    return "\n".join("\t".join(re.sub(r"[\x00-\x1f\x7f]", " ", f) for f in row) for row in rows)


TOOLS = {
    "reference_outline": ("address", "depth"),
    "reference_read": ("address", "offset", "budget", "deep"),
    "reference_search": ("query", "scope", "group", "cursor", "limit"),
    "reference_symbol": ("name",),
}
REQUIRED = {"reference_read": "address", "reference_search": "query", "reference_symbol": "name"}
TYPES = {"address": str, "depth": int, "offset": int, "budget": int, "deep": bool, "query": str, "scope": str,
         "group": str, "cursor": str, "limit": int, "name": str}
TYPE_WORDS = {str: "a string", int: "an integer", bool: "true or false"}


def call(ref: Reference, name: str, a: dict):
    """One tool call, as the program's tool dispatch makes it: an argument
    given as null is one not given; an argument the tool does not take, or
    of the wrong type, is refused."""
    if name not in TOOLS:
        return ref.fail("no such tool: " + name, [])
    a = {k: v for k, v in a.items() if v is not None}
    for k, v in a.items():
        if k not in TOOLS[name]:
            return ref.fail(f"no argument {k}; {name} takes {', '.join(TOOLS[name])}", [])
        wanted = TYPES[k]
        if (wanted is bool) != isinstance(v, bool) or not isinstance(v, wanted):
            return ref.fail(f"the argument {k} must be {TYPE_WORDS[wanted]}", [])
    needed = REQUIRED.get(name)
    if needed is not None and not a.get(needed):
        return ref.fail(f"the argument {needed} is required", [])
    if name == "reference_outline":
        return ref.outline(a.get("address") or "gui.forms", int(a.get("depth", 1)))
    if name == "reference_read":
        return ref.read(a["address"], int(a.get("offset", 0)), int(a.get("budget", DEFAULT_BUDGET)),
                        bool(a.get("deep", False)))
    if name == "reference_search":
        return ref.search(a["query"], a.get("scope") or None, a.get("group") or None, a.get("cursor") or None,
                          int(a.get("limit", DEFAULT_LIMIT)))
    return ref.symbol(a["name"])


# The calls the golden replies hold, one or more for each class of fault the
# engine could have. tests/reference_index_tests.cpp runs every one.
GOLDEN_CALLS: list[tuple[str, dict]] = [
    ("reference_outline", {}),
    ("reference_outline", {"address": "gui.forms.guide", "depth": 2}),
    ("reference_outline", {"address": "LiveSurface"}),
    ("reference_outline", {"address": "gui.forms.nowhere"}),
    ("reference_read", {"address": "gui.forms.guide.painting-and-damage.the-frame"}),
    ("reference_read", {"address": "gui.forms.guide.painting-and-damage", "deep": True, "budget": 600}),
    ("reference_read", {"address": "gui.forms.guide.painting-and-damage", "deep": True, "budget": 600,
                        "offset": 555}),
    ("reference_read", {"address": "gui_forms::LiveSurface", "budget": 10}),
    ("reference_read", {"address": "gui_forms::LiveSurface", "deep": True}),
    ("reference_read", {"address": "gui.forms.stxc"}),
    ("reference_read", {"address": "LiveSurfase"}),
    ("reference_read", {}),
    ("reference_read", {"address": "gui.forms", "budget": "large"}),
    ("reference_symbol", {"name": "LiveSurface", "deep": True}),
    ("reference_outline", {"address": None, "depth": 1}),
    ("reference_search", {"query": "LiveSurface"}),
    ("reference_search", {"query": "gui_forms::LiveSurface::try_acquire_write"}),
    ("reference_search", {"query": "gui.forms.guide.painting-and-damage.the-frame"}),
    ("reference_search", {"query": "LiveSurf"}),
    ("reference_search", {"query": "try_acquire"}),
    ("reference_search", {"query": "LiveSurfase"}),
    ("reference_search", {"query": "DrawingSurfcae"}),
    ("reference_search", {"query": "painting damage"}),
    ("reference_search", {"query": "live surface"}),
    ("reference_search", {"query": "frame present"}),
    ("reference_search", {"query": "lease frame"}),
    ("reference_search", {"query": "surfaces"}),
    ("reference_search", {"query": "pacnig"}),
    ("reference_search", {"query": "Invalidate"}),
    ("reference_search", {"query": "OnPaint"}),
    ("reference_search", {"query": "surface", "scope": "gui.forms.guide"}),
    ("reference_search", {"query": "surface", "scope": "gui.forms.nowhere"}),
    ("reference_search", {"query": "surface", "group": "paragraph", "limit": 2}),
    ("reference_search", {"query": "surface", "group": "paragraph", "limit": 2, "cursor": "GENERATION:2"}),
    ("reference_search", {"query": "surface", "group": "paragraph", "cursor": "0.0.0+000000000000:2"}),
    ("reference_search", {"query": "surface", "group": "nonsense"}),
    ("reference_search", {"query": "zzzz qqqq"}),
    ("reference_search", {"query": "  "}),
    ("reference_symbol", {"name": "LiveSurface"}),
    ("reference_symbol", {"name": "gui_forms::LiveSurface::create"}),
    ("reference_symbol", {"name": "create"}),
    ("reference_symbol", {"name": "LiveSurfase"}),
    ("reference_symbol", {"name": "try_acquire_write"}),
]


def golden_calls(ref: Reference) -> list[tuple[str, dict]]:
    """GOLDEN_CALLS with the fixture's own generation put into a cursor that
    names it."""
    out = []
    for name, arguments in GOLDEN_CALLS:
        made = dict(arguments)
        if isinstance(made.get("cursor"), str):
            made["cursor"] = made["cursor"].replace("GENERATION", ref.generation)
        out.append((name, made))
    return out


def golden_text(ref: Reference) -> str:
    """The golden replies: for each call a line `@@call <tool> <arguments as
    JSON>`, the reply's rows as text, and a line `@@json <rows as JSON>`."""
    parts: list[str] = []
    for name, arguments in golden_calls(ref):
        rows = call(ref, name, arguments)
        parts.append("@@call\t" + name + "\t" + json.dumps(arguments, ensure_ascii=False, separators=(",", ":")))
        parts.append(render(rows, False))
        parts.append("@@json\t" + render(rows, True))
    return "\n".join(parts) + "\n"


def main(argv: list[str]) -> int:
    if len(argv) < 2:
        print(__doc__)
        return 2
    as_json = "--json" in argv
    argv = [a for a in argv if a != "--json"]
    command, text_path = argv[0], Path(argv[1])
    ref = Reference(text_path.read_text(encoding="utf-8"))
    if command == "golden":
        Path(argv[2]).write_text(golden_text(ref), encoding="utf-8", newline="\n")
        return 0
    if command == "check":
        current = Path(argv[2]).read_text(encoding="utf-8")
        if current != golden_text(ref):
            print(f"{argv[2]} is stale: run reference_oracle.py golden {argv[1]} {argv[2]}", file=sys.stderr)
            return 1
        return 0
    opts: dict[str, str | bool] = {}
    words: list[str] = []
    k = 2
    while k < len(argv):
        if argv[k].startswith("--"):
            name = argv[k][2:]
            if name == "deep":
                opts[name] = True
            else:
                opts[name] = argv[k + 1]
                k += 1
        else:
            words.append(argv[k])
        k += 1
    if command == "outline":
        rows = call(ref, "reference_outline", {"address": words[0] if words else "", "depth": int(opts.get("depth", 1))})
    elif command == "read":
        rows = call(ref, "reference_read", {"address": words[0] if words else "", "offset": int(opts.get("offset", 0)),
                                            "budget": int(opts.get("budget", DEFAULT_BUDGET)),
                                            "deep": bool(opts.get("deep"))})
    elif command == "search":
        rows = call(ref, "reference_search", {"query": " ".join(words), "scope": opts.get("scope", ""),
                                              "group": opts.get("group", ""), "cursor": opts.get("cursor", ""),
                                              "limit": int(opts.get("limit", DEFAULT_LIMIT))})
    elif command == "symbol":
        rows = call(ref, "reference_symbol", {"name": words[0] if words else ""})
    else:
        rows = ref.fail("no such call: " + command, [])
    print(render(rows, as_json))
    return 0 if rows[-1][0] == "ok" else 1


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
