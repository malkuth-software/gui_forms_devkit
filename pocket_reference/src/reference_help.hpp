// SPDX-License-Identifier: MIT
#pragma once
// The book as help (help plan stage 8): Pocket Reference's pages become the
// records of a helpbook section, which the window shows in GUI.Forms'
// HelpBookViewer, and its index is the one the viewer and the four agent
// tools search.
//
// The importer writes one record a page. Its stable ID is the page's
// address (ReferenceRecordIds), its text the page's title and its help body
// the page's blocks in the help dialect (gui_forms/help/help_page/
// help_page.hpp): headings, lists, notes as callouts or quotes, tables as
// pipe tables, code as fences, figures as images with captions under them
// (a figure the pack lacks as its caption, with a line saying it is missing),
// and the reference's own kinds (signatures, terms and definitions, cards)
// through block attribute lines, each anchor the page has as `{#anchor}`
// and each block inside a declaration indented by its depth. A link to a
// page of the book is a topic link to its record; any other link is
// external, which the window says and does not follow. The contents are the
// book's tree, then the About page; the Index tab lists each page's title
// and the titles of its sections under it.
//
// The records are the one copy of the book's text: the book is let go once
// it is imported, and the window and the tools read the section. The index
// is the book's own model (reference_index.hpp), its address table with
// every place on a record, its blocks read in place from the records, so
// the agent tools reply as before and the viewer opens each hit on its
// record. The section is compiled without an index of the help pass's own
// (HelpBookCompileOptions::make_index) and given this one.
#include "reference_document.hpp"
#include "reference_index.hpp"

#include <gui_forms/help/helpbook_section/helpbook_section.hpp>

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace pocket_reference {

// The names of the pack's figures, one a figure id, in the pack's order.
[[nodiscard]] std::vector<ReferenceFigureName> reference_figure_names(const Book &book);

// Adds to `figures` each figure `page` shows that is not among them: the
// book names it and the pack does not hold it (`held` false). Its image
// name is no other figure's.
void add_missing_figures(const Page &page, std::vector<ReferenceFigureName> &figures);

// The help body of `page`: its blocks in the help dialect, with links to
// the book's pages made topic links to `records`, figures named by
// `figures` and the first heading left out when it is the page's title,
// which the viewer shows itself. A figure the pack does not hold keeps its
// image, which the viewer shows as its alternative text (the caption), and
// the line under it says the pack lacks the figure, by name. `figures`
// names every figure of the page (add_missing_figures).
[[nodiscard]] std::string reference_page_body(const Page &page, const ReferenceRecordIds &records,
                                              const std::vector<ReferenceFigureName> &figures);

// The About page's body: Pocket Reference, this pack and Malkuthsoft.
[[nodiscard]] std::string reference_about_body(const Book &book, std::size_t addresses);

// Where a record's page came from (the source the status strip names).
struct ReferencePageSource final {
    std::string record;
    std::string source;
};

// What the window and the tools read: the book's records, index and
// section, its figures' pixels and its counts, made once when the pack is
// opened and never changed after; the book itself is let go. Shared: the
// tools hold it for the length of a call, which may outlast the window's
// hold on it. `index` is the section's index (help_section_index), which
// keeps the section alive.
struct ReferenceContent final {
    ReferenceRecordIds records;
    // The pack's figures, then those its pages name and it does not hold.
    std::vector<ReferenceFigureName> figures;
    // The figures (PNGs at each density, and drawings), moved out of the
    // book.
    std::vector<FigureImage> figure_images;
    // Sorted by record.
    std::vector<ReferencePageSource> sources;
    // The record of the book's top page; empty for an empty book.
    std::string home;
    std::size_t page_count{};
    std::shared_ptr<const ReferenceIndex> index;
    std::shared_ptr<const gui_forms::HelpBookSection> section;
    // What the help pass refused (a body that does not parse, a link to no
    // record): empty for a sound pack.
    std::vector<gui_forms::HelpEntryRejection> rejections;
};

// The source of record `record`'s page; empty for a record without one.
[[nodiscard]] std::string_view reference_page_source(const ReferenceContent &content, std::string_view record) noexcept;
// The title of record `record`; empty for a record the section lacks.
[[nodiscard]] std::string_view reference_record_title(const ReferenceContent &content, std::string_view record) noexcept;

// The book's records, index and section. Runs off the UI thread: everything
// it makes is its own until it returns. The book is let go before it does.
[[nodiscard]] std::shared_ptr<const ReferenceContent> make_reference_content(Book book);

} // namespace pocket_reference
