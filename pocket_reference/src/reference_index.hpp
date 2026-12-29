// SPDX-License-Identifier: MIT
#pragma once
// ReferenceIndex: the book's address space and search engine, and the four
// calls an agent makes on it (outline, read, search, symbol). It is
// GUI.Forms' HelpIndex (gui_forms/help/help_index), the engine Pocket
// Reference's own index became when it moved into the library (help plan
// stage 8): one engine for the help book, the help tools and Pocket
// Reference. This header names its types as Pocket Reference has always
// named them and builds its source from the imported help section's
// records, whose text the index views in place (the book's addresses and
// places give the rows).
//
// The section model is the one tools/reference_oracle.py reads from the same
// markup, and every reply must equal the oracle's (tests/
// reference_index_tests.cpp holds it to the oracle's golden replies):
//
// - a section is a row of the address table; its parent is the nearest row
//   above it one level up, so a section's subtree is one run of rows;
// - a page's blocks belong to the section last opened in it: the page's own,
//   then each h2, h3 or signature whose anchor has a row. A page's h1 and its
//   cards (navigation) are not indexed; a heading without a row is a
//   paragraph;
// - a figure is one block, named by the figure the book names (never by the
//   image the help body draws it with) and read as its caption. The caption
//   line under it on the page is not indexed: it says the same again, or that
//   the pack lacks the figure.
//
// A word and its plural with "s" are read as one word, the English rule the
// oracle keeps (the index's plural suffixes are {"s"}).
#include "reference_document.hpp"

#include <gui_forms/help/help_index/help_index.hpp>

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace pocket_reference {

using ReplyRow = gui_forms::HelpReplyRow;
using Reply = gui_forms::HelpReply;
using SearchGroup = gui_forms::HelpSearchGroup;
using SearchHit = gui_forms::HelpSearchHit;
using SearchRequest = gui_forms::HelpSearchRequest;
using SearchFound = gui_forms::HelpSearchFound;
using SearchRefusal = gui_forms::HelpSearchRefusal;
using SearchOutcome = gui_forms::HelpSearchOutcome;
using Place = gui_forms::HelpIndexPlace;
using ReferenceIndex = gui_forms::HelpIndex;

inline constexpr std::size_t search_group_count = gui_forms::help_search_group_count;
inline constexpr std::size_t no_section = gui_forms::help_no_section;
inline constexpr std::ptrdiff_t title_block = gui_forms::help_title_block;
inline constexpr std::size_t default_search_limit = gui_forms::help_default_search_limit;

// Whether the reply's last row is `ok`.
[[nodiscard]] inline bool reply_succeeded(const Reply &reply) noexcept {
    return gui_forms::help_reply_succeeded(reply);
}
// The reply as text: one line a row, fields joined by tabs, control bytes
// sealed so no text of the book begins a row.
[[nodiscard]] inline std::string reply_text(const Reply &reply) { return gui_forms::help_reply_text(reply); }
[[nodiscard]] inline std::string reply_json(const Reply &reply) { return gui_forms::help_reply_json(reply); }
[[nodiscard]] inline std::string_view search_group_id(SearchGroup group) noexcept {
    return gui_forms::help_search_group_id(group);
}
[[nodiscard]] inline std::string_view search_group_label(SearchGroup group) noexcept {
    return gui_forms::help_search_group_label(group);
}

// A name made a stable ID: lower case ASCII letters and digits, a '.'
// for each "::", '/' or '.', and every other run of characters (spaces,
// '_', punctuation, non-ASCII) one '-' inside a segment, so
// "gui_forms::LiveSurface" is "gui-forms.livesurface". A stable ID is
// itself. Empty when nothing of `name` is kept.
[[nodiscard]] std::string reference_record_id(std::string_view name);

// The stable ID of the program's own About page, which no page of a pack
// takes.
inline constexpr std::string_view reference_about_record = "pocket-reference.about";

// The stable ID of each page's help record (help plan 2.2: a record's
// stable ID is its address): reference_record_id of the address of the
// page's own row (the row without an anchor), or for a page without one of
// the page's id. When two pages would share an ID, the later in the address
// table, then in the book's order, takes "-2", "-3", and so on. Made once
// from the book; immutable after.
class ReferenceRecordIds final {
  public:
    [[nodiscard]] static ReferenceRecordIds make(const Book &book);

    // The record of page `page`; empty for a page the book does not hold.
    [[nodiscard]] std::string_view record_of(std::string_view page) const noexcept;
    // The page of record `record`; empty for a record no page has.
    [[nodiscard]] std::string_view page_of(std::string_view record) const noexcept;
    [[nodiscard]] std::size_t size() const noexcept { return by_page_.size(); }

  private:
    struct Pair final {
        std::string page;
        std::string record;
    };
    // Sorted by page, and by record.
    std::vector<Pair> by_page_;
    std::vector<Pair> by_record_;
};

// A figure as the help bodies name it: the figure's id (a control's, or a
// book figure's file), its image name ("<id as a stable ID>.png") and
// whether the pack holds its pixels.
struct ReferenceFigureName final {
    std::string figure;
    std::string image;
    bool held{};
};

// What the index of `book` is built from, once the book is a helpbook
// section (make_reference_content): its address table as sections, each
// placed on its page's record, its phrasing table, its generation
// "<version>+<commit>" and the plural "s"; and every page's blocks, read
// from its record in `section` as views of the record's text
// (gui_forms::add_help_index_blocks), each given to the section last opened
// in its page, and each figure's named by its id in `figures`. Copies the address and phrasing tables; keeps no reference to
// the book. The index made from it reads `section`'s records in place, so
// it is `section`'s own (HelpBookSection::index).
[[nodiscard]] gui_forms::HelpIndexSource reference_index_source(const Book &book, const ReferenceRecordIds &records,
                                                                const std::vector<ReferenceFigureName> &figures,
                                                                const gui_forms::HelpBookSection &section);

} // namespace pocket_reference
