# SPDX-License-Identifier: MIT
"""A figure's text as glyph outlines, so GUI.Forms' SVG reader can draw it.

GUI.Forms reads SVG with VectorDrawing, which draws shapes and skips text.
The book's figures (GUI.Forms' docs/user/diagrams) are mostly labels, so
before a figure reaches pocket-reference-figures every <text> element is
replaced by the outlines of its glyphs, taken from GUI.Forms' bundled faces
(assets/fonts): Portsmouth for text, Portsmouth Bold for weights of 600 and
up, Portsmouth Mono where the element names a Mono family, and Arimo for a
character those faces lack (the Greek letters of the control-flow ports).

The figures the generator writes use plain <text> elements: x, y,
font-size, font-weight, font-family, text-anchor (start, middle, end) and
fill, and a transform (kept on the outlines' group), with no tspans; this
reads that shape and refuses markup inside a <text> (a ValueError naming the
element), so nothing is dropped in silence.
Advances come from hmtx; there is no kerning, as the generator measures
without it. Standard library only.
"""
from __future__ import annotations

import html
import re
import struct
from dataclasses import dataclass, field
from pathlib import Path

TEXT = re.compile(r"<text\b([^>]*)>(.*?)</text>", re.S)
ATTRIBUTE = re.compile(r'([\w:-]+)\s*=\s*"([^"]*)"')
ROOT_FAMILY = re.compile(r'<svg\b[^>]*\bfont-family="([^"]*)"')


@dataclass
class Face:
    """One TrueType face: its character map, advances and outlines."""
    units: int = 1000
    cmap: dict[int, int] = field(default_factory=dict)
    advances: list[int] = field(default_factory=list)
    data: bytes = b""
    loca: list[int] = field(default_factory=list)
    glyf: int = 0
    cache: dict[int, str] = field(default_factory=dict)

    @staticmethod
    def read(path: Path) -> "Face":
        data = path.read_bytes()
        count = struct.unpack(">H", data[4:6])[0]
        tables: dict[str, tuple[int, int]] = {}
        for index in range(count):
            tag, _checksum, offset, length = struct.unpack(">4sIII", data[12 + 16 * index:28 + 16 * index])
            tables[tag.decode("latin-1")] = (offset, length)
        face = Face(data=data)
        head = tables["head"][0]
        face.units = struct.unpack(">H", data[head + 18:head + 20])[0]
        long_offsets = struct.unpack(">h", data[head + 50:head + 52])[0] == 1
        glyphs = struct.unpack(">H", data[tables["maxp"][0] + 4:tables["maxp"][0] + 6])[0]
        metrics = struct.unpack(">H", data[tables["hhea"][0] + 34:tables["hhea"][0] + 36])[0]
        hmtx = tables["hmtx"][0]
        advances = [struct.unpack(">H", data[hmtx + 4 * i:hmtx + 4 * i + 2])[0] for i in range(metrics)]
        face.advances = advances + [advances[-1]] * (glyphs - metrics)
        loca = tables["loca"][0]
        if long_offsets:
            face.loca = [struct.unpack(">I", data[loca + 4 * i:loca + 4 * i + 4])[0] for i in range(glyphs + 1)]
        else:
            face.loca = [2 * struct.unpack(">H", data[loca + 2 * i:loca + 2 * i + 2])[0] for i in range(glyphs + 1)]
        face.glyf = tables["glyf"][0]
        face.cmap = Face.read_cmap(data, tables["cmap"][0])
        return face

    @staticmethod
    def read_cmap(data: bytes, base: int) -> dict[int, int]:
        count = struct.unpack(">H", data[base + 2:base + 4])[0]
        best: tuple[int, int] | None = None
        for index in range(count):
            platform, encoding, offset = struct.unpack(">HHI", data[base + 4 + 8 * index:base + 12 + 8 * index])
            form = struct.unpack(">H", data[base + offset:base + offset + 2])[0]
            if (platform, encoding) in ((3, 10), (0, 4), (0, 6)) and form == 12:
                best = (offset, 12)
                break
            if (platform, encoding) in ((3, 1), (0, 3)) and form == 4 and best is None:
                best = (offset, 4)
        mapping: dict[int, int] = {}
        if best is None:
            return mapping
        table = base + best[0]
        if best[1] == 12:
            groups = struct.unpack(">I", data[table + 12:table + 16])[0]
            for index in range(groups):
                first, last, glyph = struct.unpack(">III", data[table + 16 + 12 * index:table + 28 + 12 * index])
                for code in range(first, last + 1):
                    mapping[code] = glyph + code - first
            return mapping
        segments = struct.unpack(">H", data[table + 6:table + 8])[0] // 2
        ends = table + 14
        starts = ends + 2 * segments + 2
        deltas = starts + 2 * segments
        ranges = deltas + 2 * segments
        for index in range(segments):
            end = struct.unpack(">H", data[ends + 2 * index:ends + 2 * index + 2])[0]
            start = struct.unpack(">H", data[starts + 2 * index:starts + 2 * index + 2])[0]
            delta = struct.unpack(">h", data[deltas + 2 * index:deltas + 2 * index + 2])[0]
            offset = struct.unpack(">H", data[ranges + 2 * index:ranges + 2 * index + 2])[0]
            for code in range(start, end + 1):
                if code == 0xFFFF:
                    continue
                if offset == 0:
                    glyph = (code + delta) & 0xFFFF
                else:
                    at = ranges + 2 * index + offset + 2 * (code - start)
                    glyph = struct.unpack(">H", data[at:at + 2])[0]
                    glyph = (glyph + delta) & 0xFFFF if glyph else 0
                if glyph:
                    mapping[code] = glyph
        return mapping

    def contours(self, glyph: int, depth: int = 0) -> list[list[tuple[float, float, bool]]]:
        """The glyph's contours in font units: (x, y, on-curve) points."""
        start, end = self.loca[glyph], self.loca[glyph + 1]
        if start == end or depth > 8:
            return []
        at = self.glyf + start
        data = self.data
        number = struct.unpack(">h", data[at:at + 2])[0]
        if number >= 0:
            ends = list(struct.unpack(f">{number}H", data[at + 10:at + 10 + 2 * number]))
            points = ends[-1] + 1 if ends else 0
            cursor = at + 10 + 2 * number
            instructions = struct.unpack(">H", data[cursor:cursor + 2])[0]
            cursor += 2 + instructions
            flags: list[int] = []
            while len(flags) < points:
                flag = data[cursor]
                cursor += 1
                flags.append(flag)
                if flag & 8:
                    repeat = data[cursor]
                    cursor += 1
                    flags.extend([flag] * repeat)
            xs: list[int] = []
            value = 0
            for flag in flags:
                if flag & 2:
                    step = data[cursor]
                    cursor += 1
                    value += step if flag & 16 else -step
                elif not flag & 16:
                    value += struct.unpack(">h", data[cursor:cursor + 2])[0]
                    cursor += 2
                xs.append(value)
            ys: list[int] = []
            value = 0
            for flag in flags:
                if flag & 4:
                    step = data[cursor]
                    cursor += 1
                    value += step if flag & 32 else -step
                elif not flag & 32:
                    value += struct.unpack(">h", data[cursor:cursor + 2])[0]
                    cursor += 2
                ys.append(value)
            result: list[list[tuple[float, float, bool]]] = []
            first = 0
            for last in ends:
                result.append([(float(xs[i]), float(ys[i]), bool(flags[i] & 1)) for i in range(first, last + 1)])
                first = last + 1
            return result
        # A composite: its components, each moved (and scaled) into place.
        cursor = at + 10
        result = []
        while True:
            flags_word, component = struct.unpack(">HH", data[cursor:cursor + 4])
            cursor += 4
            if flags_word & 1:
                dx, dy = struct.unpack(">hh", data[cursor:cursor + 4])
                cursor += 4
            else:
                dx, dy = struct.unpack(">bb", data[cursor:cursor + 2])
                cursor += 2
            a = d = 1.0
            b = c = 0.0
            if flags_word & 8:
                a = d = struct.unpack(">h", data[cursor:cursor + 2])[0] / 16384.0
                cursor += 2
            elif flags_word & 0x40:
                a, d = (v / 16384.0 for v in struct.unpack(">hh", data[cursor:cursor + 4]))
                cursor += 4
            elif flags_word & 0x80:
                a, b, c, d = (v / 16384.0 for v in struct.unpack(">hhhh", data[cursor:cursor + 8]))
                cursor += 8
            for contour in self.contours(component, depth + 1):
                result.append([(a * x + c * y + dx, b * x + d * y + dy, on) for x, y, on in contour])
            if not flags_word & 0x20:
                break
        return result

    def path(self, glyph: int) -> str:
        """The glyph's outline as SVG path data in font units, y up."""
        if glyph in self.cache:
            return self.cache[glyph]
        parts: list[str] = []
        for contour in self.contours(glyph):
            if not contour:
                continue
            # Start on an on-curve point (or the midpoint of two off-curve ones).
            points = contour[:]
            if not points[0][2]:
                if points[-1][2]:
                    points = [points[-1]] + points[:-1]
                else:
                    mid = ((points[0][0] + points[-1][0]) / 2, (points[0][1] + points[-1][1]) / 2, True)
                    points = [mid] + points
            parts.append(f"M{points[0][0]:g} {points[0][1]:g}")
            index = 1
            count = len(points)
            while index <= count:
                point = points[index % count]
                if point[2]:
                    parts.append(f"L{point[0]:g} {point[1]:g}")
                    index += 1
                    continue
                following = points[(index + 1) % count]
                if following[2]:
                    end = following
                    index += 2
                else:
                    end = ((point[0] + following[0]) / 2, (point[1] + following[1]) / 2, True)
                    index += 1
                parts.append(f"Q{point[0]:g} {point[1]:g} {end[0]:g} {end[1]:g}")
            parts.append("Z")
        self.cache[glyph] = "".join(parts)
        return self.cache[glyph]


class Outliner:
    """Replaces the text of the book's figures with outlines."""

    def __init__(self, fonts: Path) -> None:
        self.regular = Face.read(fonts / "Portsmouth.ttf")
        self.bold = Face.read(fonts / "Portsmouth-Bold.ttf")
        self.mono = Face.read(fonts / "PortsmouthMono.ttf")
        fallback = fonts / "Arimo-Regular.ttf"
        self.fallback = Face.read(fallback) if fallback.is_file() else None

    def face(self, family: str, weight: str) -> Face:
        if "mono" in family.lower():
            return self.mono
        try:
            heavy = int(weight) >= 600
        except ValueError:
            heavy = weight.strip().lower() in ("bold", "bolder")
        return self.bold if heavy else self.regular

    def outline(self, svg: str, where: str) -> str:
        """`svg` with every <text> element replaced by a <path> of its glyphs."""
        root = ROOT_FAMILY.search(svg)
        root_family = root.group(1) if root is not None else "Portsmouth"

        def replace(match: re.Match[str]) -> str:
            attributes = dict(ATTRIBUTE.findall(match.group(1)))
            body = match.group(2)
            if "<" in body:
                raise ValueError(f"{where}: a <text> holds markup ({body[:40]!r}); the outliner reads plain text")
            text = html.unescape(body)
            size = float(attributes.get("font-size", "16"))
            face = self.face(attributes.get("font-family", root_family), attributes.get("font-weight", "400"))
            glyphs: list[tuple[Face, int, float]] = []
            width = 0.0
            for char in text:
                chosen = face
                glyph = face.cmap.get(ord(char), 0)
                if glyph == 0 and self.fallback is not None and ord(char) in self.fallback.cmap:
                    chosen = self.fallback
                    glyph = self.fallback.cmap[ord(char)]
                scale = size / chosen.units
                glyphs.append((chosen, glyph, scale))
                width += chosen.advances[glyph] * scale
            x = float(attributes.get("x", "0"))
            y = float(attributes.get("y", "0"))
            anchor = attributes.get("text-anchor", "start")
            if anchor == "middle":
                x -= width / 2.0
            elif anchor == "end":
                x -= width
            pieces: list[str] = []
            pen = x
            for chosen, glyph, scale in glyphs:
                data = chosen.path(glyph)
                if data:
                    pieces.append(f'<path transform="matrix({scale:g} 0 0 {-scale:g} {pen:.2f} {y:.2f})" d="{data}"/>')
                pen += chosen.advances[glyph] * scale
            fill = attributes.get("fill", "#000000")
            classes = attributes.get("class", "")
            klass = f' class="{classes}"' if classes else ""
            # A transform on the text (a rotated label) moves its outlines the same way.
            moved = attributes.get("transform", "")
            transform = f' transform="{moved}"' if moved else ""
            return f'<g fill="{fill}"{klass}{transform}>' + "".join(pieces) + "</g>"

        return TEXT.sub(replace, svg)
