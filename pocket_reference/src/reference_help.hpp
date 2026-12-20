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
// pipe tables, code as fences, figures as images with captions under them,
// and the reference's own kinds (signatures, terms and definitions, cards)
// through block attribute lines, each anchor the page has as `{#anchor}`
// and each block inside a declaration indented by its depth. A link to a
// page of the book is a topic link to its record; any other link is
// external, which the window says and does not follow. The contents are the
// book's tree, then the About page; the Index tab lists each page's title
// and the titles of its sections under it.
//
// The index is the book's own (reference_index.hpp), built from the address
// table with every place on a record, so the agent tools reply as before and
// the viewer opens each hit on its record. The section is compiled without
// an index of its records (HelpBookCompileOptions::make_index) and given
// this one.
#include "reference_document.hpp"
#include "reference_index.hpp"

#include <gui_forms/help/helpbook_section/helpbook_section.hpp>

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace pocket_reference {

// A figure of the pack as the bodies name it: the figure's id (a control's,
// or a book figure's file) and its image name ("<id as a stable ID>.png").
struct ReferenceFigureName final {
    std::string figure;
    std::string image;
};

// The names of the pack's figures, one a figure id, in the pack's order.
[[nodiscard]] std::vector<ReferenceFigureName> reference_figure_names(const Book &book);

// The help body of `page`: its blocks in the help dialect, with links to
// the book's pages made topic links to `records`, figures named by
// `figures` (a figure not among them is left out) and the first heading
// left out when it is the page's title, which the viewer shows itself.
[[nodiscard]] std::string reference_page_body(const Page &page, const ReferenceRecordIds &records,
                                              const std::vector<ReferenceFigureName> &figures);

// The About page's body: Pocket Reference, this pack and Malkuthsoft.
[[nodiscard]] std::string reference_about_body(const Book &book, std::size_t addresses);

// What the window and the tools read: the book, its records, its index and
// its section, made once when the pack is opened and never changed after.
// Shared: the tools hold it for the length of a call, which may outlast the
// window's hold on it. The section's index is `index`.
struct ReferenceContent final {
    Book book;
    ReferenceRecordIds records;
    std::vector<ReferenceFigureName> figures;
    std::shared_ptr<const ReferenceIndex> index;
    std::shared_ptr<const gui_forms::HelpBookSection> section;
    // What the help pass refused (a body that does not parse, a link to no
    // record, an image that is not a figure): empty for a sound pack.
    std::vector<gui_forms::HelpEntryRejection> rejections;
};

// The book's records, index and section. Runs off the UI thread: everything
// it makes is its own until it returns.
[[nodiscard]] std::shared_ptr<const ReferenceContent> make_reference_content(Book book);

} // namespace pocket_reference
