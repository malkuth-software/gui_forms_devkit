#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Tests the reference oracle (reference_oracle.py) over the checked-in
fixture (tests/fixtures/reference_fixture.txt): the section model both
readers take from the markup, the words and the one-letter check, each group
of the search, the reads' budgets and cursors, and that the golden replies
the C++ tests hold the engine to are the oracle's current replies."""
import json
import sys
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import reference_oracle as oracle  # noqa: E402

FIXTURE = HERE.parent / "tests/fixtures/reference_fixture.txt"
GOLDEN = HERE.parent / "tests/fixtures/reference_golden.txt"


def load() -> oracle.Reference:
    return oracle.Reference(FIXTURE.read_text(encoding="utf-8"))


def groups(rows) -> dict[str, list[tuple[str, ...]]]:
    """The hits of a search reply by group."""
    out: dict[str, list[tuple[str, ...]]] = {}
    current = ""
    for row in rows:
        if row[0] == "group":
            current = row[1]
            out[current] = []
        elif row[0] == "hit":
            out[current].append(row)
    return out


class Words(unittest.TestCase):
    def test_camel_case_gives_pieces_and_the_run(self) -> None:
        self.assertEqual(oracle.tokens("LiveSurface"), [["live", "livesurface"], ["surface"]])
        self.assertEqual(oracle.tokens("HTTPServer x2"), [["http", "httpserver"], ["server"], ["x", "x2"], ["2"]])
        self.assertEqual(oracle.tokens("try_acquire_write"), [["try"], ["acquire"], ["write"]])

    def test_folding_is_ascii_only(self) -> None:
        self.assertEqual(oracle.fold("LiveSurface Café É"), "livesurface café É")

    def test_one_letter_away(self) -> None:
        self.assertTrue(oracle.one_edit(b"pacnig", b"pacing"))
        self.assertTrue(oracle.one_edit(b"surfase", b"surface"))
        self.assertTrue(oracle.one_edit(b"surface", b"surfaces"))
        self.assertTrue(oracle.one_edit(b"surfaces", b"surface"))
        self.assertFalse(oracle.one_edit(b"surface", b"surface"))
        self.assertFalse(oracle.one_edit(b"pcanig", b"pacing"))
        self.assertEqual(oracle.what_changed(b"pacnig", b"pacing"), "two letters swapped")
        self.assertEqual(oracle.what_changed(b"surfase", b"surface"), "one letter different")
        self.assertEqual(oracle.what_changed(b"surfac", b"surface"), "one letter missing")


class SectionModel(unittest.TestCase):
    def setUp(self) -> None:
        self.ref = load()

    def section(self, address: str) -> oracle.Section:
        return self.ref.S[self.ref.by_addr[address]]

    def test_parents_come_from_depth(self) -> None:
        frame = self.ref.by_addr["gui.forms.guide.painting-and-damage.the-frame"]
        self.assertEqual(self.ref.S[self.ref.S[frame].parent].address, "gui.forms.guide.painting-and-damage")
        self.assertEqual(self.ref.end[self.ref.by_addr["gui.forms.guide"]],
                         self.ref.by_addr["gui.forms.guide.live-surfaces.choose-a-pacing"])

    def test_headings_open_sections_and_blocks_follow_them(self) -> None:
        page = self.section("gui.forms.guide.painting-and-damage")
        self.assertEqual([b.kind for b in page.blocks], ["para"])
        frame = self.section("gui.forms.guide.painting-and-damage.the-frame")
        self.assertEqual([b.kind for b in frame.blocks], ["para", "item", "item", "item", "note", "figure", "code"])
        self.assertEqual(frame.blocks[2].name, "1")
        self.assertEqual(frame.blocks[6].text, "window.request_frame();\n    window.paint();")
        self.assertEqual(frame.blocks[3].text, "Draw. The window draws what the frame collected; see Choose a pacing.")

    def test_signatures_open_symbol_sections(self) -> None:
        live = self.section("gui_forms::LiveSurface")
        self.assertEqual(live.blocks[0].kind, "sig")
        overload = self.section("gui_forms::LiveSurface::create-2")
        self.assertEqual(overload.symbol, "gui_forms::LiveSurface::create")
        self.assertIn("std::uint32_t width", overload.blocks[0].text)

    def test_cards_and_page_headings_give_no_blocks(self) -> None:
        home = self.section("gui.forms")
        self.assertEqual([b.text for b in home.blocks],
                         ["The guide, the API reference and the STXC proof of GUI.Forms 1.0.9."])

    def test_phrasing_is_read(self) -> None:
        self.assertEqual(len(self.ref.model.phrasing), 3)
        self.assertEqual(self.ref.generation, "1.0.9+abcdef012345")


class Search(unittest.TestCase):
    """One test a class of result the engine can get wrong."""

    def setUp(self) -> None:
        self.ref = load()

    def search(self, query: str, **options):
        rows = self.ref.search(query, **options)
        self.assertEqual(rows[0], ("generation", self.ref.generation))
        return rows

    def test_exact_name(self) -> None:
        found = groups(self.search("LiveSurface"))
        self.assertEqual([h[1] for h in found["name"]], ["gui_forms::LiveSurface"])

    def test_name_begins(self) -> None:
        found = groups(self.search("try_acquire"))
        self.assertEqual([h[1] for h in found["name-begins"]], ["gui_forms::LiveSurface::try_acquire_write"])

    def test_name_one_letter_away(self) -> None:
        found = groups(self.search("DrawingSurfcae"))
        self.assertEqual(found["name-near"][0][5], "drawingsurfcae → drawingsurface: two letters swapped")

    def test_words_in_a_title(self) -> None:
        found = groups(self.search("painting damage"))
        self.assertEqual([h[1] for h in found["title"]], ["gui.forms.guide.painting-and-damage"])
        self.assertEqual(found["title"][0][5], "all words in the title")

    def test_the_phrase(self) -> None:
        found = groups(self.search("live surface"))
        self.assertEqual(found["phrase"][0][5], "the phrase, in a note")

    def test_all_words_in_one_paragraph(self) -> None:
        found = groups(self.search("frame present"))
        self.assertEqual([h[1] for h in found["paragraph"]],
                         ["gui.forms.guide.painting-and-damage.the-frame", "gui.forms.guide.live-surfaces"])

    def test_all_words_in_one_section(self) -> None:
        found = groups(self.search("lease frame"))
        self.assertEqual([h[1] for h in found["section"]], ["gui_forms::LiveSurface::try_acquire_write"])

    def test_a_word_and_its_plural(self) -> None:
        rows = self.search("surfaces")
        self.assertIn(("note", "surfaces also read as surface"), rows)

    def test_a_missing_word_takes_its_neighbours(self) -> None:
        rows = self.search("pacnig")
        self.assertIn(("note", "pacnig is not in the text; near: pacing"), rows)
        self.assertTrue(groups(rows)["title"][0][5].endswith("(near spelling: pacnig → pacing)"))

    def test_phrasing(self) -> None:
        found = groups(self.search("Invalidate"))
        self.assertEqual(found["phrasing"][0][1], "gui.forms.guide.painting-and-damage.for-windows-forms-developers")

    def test_scope(self) -> None:
        rows = self.search("surface", scope="gui.forms.guide")
        self.assertEqual(rows[1], ("query", "surface", "scope gui.forms.guide"))
        for hit in (row for row in rows if row[0] == "hit"):
            self.assertTrue(hit[1].startswith("gui.forms.guide"), hit)

    def test_an_address_is_not_a_search(self) -> None:
        found = groups(self.search("gui.forms.guide.painting-and-damage.the-frame"))
        self.assertEqual(list(found), ["address"])

    def test_every_reply_says_what_it_searched(self) -> None:
        rows = self.search("zzzz qqqq")
        self.assertEqual(rows[-2], ("searched", "21 sections", "nothing found", "complete"))
        self.assertEqual(rows[-1], ("ok", "search"))

    def test_a_cursor_pages_a_group(self) -> None:
        first = self.search("surface", group="paragraph", limit=2)
        more = next(row for row in first if row[0] == "more")
        second = self.search("surface", group="paragraph", limit=2, cursor=more[2])
        self.assertNotEqual(groups(first)["paragraph"], groups(second)["paragraph"])

    def test_a_cursor_of_other_content_is_refused(self) -> None:
        rows = self.search("surface", group="paragraph", cursor="0.0.0+000000000000:2")
        self.assertEqual(rows[-1], ("error", "that cursor belongs to other content; search again"))
        rows = self.search("surface", cursor="0.0.0+000000000000:2")
        self.assertEqual(rows[-1][0], "error")


class Reads(unittest.TestCase):
    def setUp(self) -> None:
        self.ref = load()

    def test_a_budget_says_where_the_next_piece_starts(self) -> None:
        rows = self.ref.read("gui.forms.guide.painting-and-damage", budget=600, deep=True)
        extent = rows[-2]
        self.assertEqual(extent[0], "extent")
        self.assertEqual(extent[4], "more")
        following = self.ref.read("gui.forms.guide.painting-and-damage", offset=int(extent[2]), budget=600,
                                  deep=True)
        self.assertEqual(following[-2][1], extent[2])
        shown = [row for row in rows[2:-2]] + [row for row in following[2:-2]]
        whole = self.ref.read("gui.forms.guide.painting-and-damage", budget=65536, deep=True)
        self.assertEqual(whole[-2][4], "end")
        self.assertEqual(whole[2:-2][:len(shown)], shown)

    def test_a_budget_below_the_least_is_raised(self) -> None:
        rows = self.ref.read("gui_forms::LiveSurface", budget=10)
        self.assertEqual(rows[-2][2], "112")

    def test_an_unknown_address_suggests(self) -> None:
        rows = self.ref.read("LiveSurfase")
        self.assertEqual(rows[1], ("did-you-mean", "gui_forms::LiveSurface"))
        self.assertEqual(rows[-1][0], "error")

    def test_symbol_answers_from_the_pack(self) -> None:
        rows = self.ref.symbol("create")
        self.assertEqual([row[3] for row in rows if row[0] == "symbol"],
                         ["gui_forms::LiveSurface::create", "gui_forms::LiveSurface::create-2"])


class Replies(unittest.TestCase):
    def test_text_has_no_control_bytes(self) -> None:
        text = oracle.render([("p", "a\x01b\tc\nd\x7f")], False)
        self.assertEqual(text, "p\ta b c d ")

    def test_json_rows(self) -> None:
        self.assertEqual(oracle.render([("p", "a\"\\\n\x01é")], True), '{"rows":[["p","a\\"\\\\\\n\\u0001é"]]}')
        self.assertEqual(json.loads(oracle.render([("ok", "read")], True)), {"rows": [["ok", "read"]]})

    def test_a_required_argument(self) -> None:
        self.assertEqual(oracle.call(load(), "reference_read", {})[-1], ("error", "the argument address is required"))

    def test_the_golden_replies_are_current(self) -> None:
        self.assertEqual(GOLDEN.read_text(encoding="utf-8"), oracle.golden_text(load()),
                         "run tools/reference_oracle.py golden tests/fixtures/reference_fixture.txt "
                         "tests/fixtures/reference_golden.txt")


if __name__ == "__main__":
    unittest.main()
