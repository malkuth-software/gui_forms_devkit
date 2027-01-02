// SPDX-License-Identifier: MIT
// The book as help (src/reference_help.hpp), the class of import fault: a
// page's text, anchor or link lost or changed on the way from the pack's
// markup to a help record. Over the fixture book and a page made of the
// characters markdown and the help dialect read as markup:
//
// - the help pass takes every page whole (no rejection), and every page is
//   a page of the section's contents, the About page too;
// - every block's text reads back from the record's page as the book has
//   it (escaping, emphasis, code spans, tables, cards, signatures), a
//   figure's caption whether or not the pack holds the figure, and a page
//   names each figure the pack lacks;
// - every address of the index is placed on a record, at an anchor the
//   record's page has;
// - every link to a page of the book is a topic link to its record, and
//   every other is external;
// - record IDs are stable IDs, one a page, and the section's index is the
//   book's.
//
// No window, no host, no pack.
#include "reference_document.hpp"
#include "../pack_coder/lz_coder.hpp"
#include "../pack_coder/sha256.hpp"
#include "reference_help.hpp"
#include "reference_index.hpp"

#include <gui_forms/control/stable_id/stable_id.hpp>
#include <gui_forms/help/help_page/help_page.hpp>
#include <gui_forms/help/help_records/help_records.hpp>

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

#ifndef POCKET_REFERENCE_FIXTURES
#error "POCKET_REFERENCE_FIXTURES names the folder of the fixture book"
#endif

namespace {

namespace gf = gui_forms;
using pocket_reference::Block;
using pocket_reference::BlockKind;
using pocket_reference::Book;
using pocket_reference::Page;
using pocket_reference::ReferenceContent;
using pocket_reference::Run;

std::size_t failures = 0U;

void check(bool condition, const std::string &message) {
    if (condition)
        return;
    std::cerr << "reference_help_tests: " << message << '\n';
    ++failures;
}

std::string read_file(const std::string &path) {
    std::ifstream file(path, std::ios::binary);
    if (!file)
        throw std::runtime_error("cannot read " + path);
    return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

// Every run of white space one space, none at the ends.
std::string squeezed(std::string_view text) {
    std::string out;
    bool space = false;
    for (const char c : text) {
        if (c == ' ' || c == '\n' || c == '\t' || c == '\r') {
            space = !out.empty();
            continue;
        }
        if (space)
            out.push_back(' ');
        space = false;
        out.push_back(c);
    }
    return out;
}

std::string runs_of(const gf::HelpPageModel &page, std::size_t first, std::size_t count) {
    std::string text;
    for (std::size_t run = first; run < first + count && run < page.runs.size(); ++run)
        text += page.runs[run].line_break ? std::string(" ") : page.runs[run].text;
    return text;
}

// The text of every block and cell of a page, a line each.
std::string page_text(const gf::HelpPageModel &page) {
    std::string text = page.title + "\n";
    for (const gf::HelpPageBlock &block : page.blocks) {
        text += runs_of(page, block.first_run, block.run_count) + "\n";
        for (std::size_t cell = block.first_cell; cell < block.first_cell + block.cell_count; ++cell)
            text += runs_of(page, page.cells[cell].first_run, page.cells[cell].run_count) + "\n";
    }
    return squeezed(text);
}

// The texts a book block shows: its runs, its cells, its lines.
std::vector<std::string> block_texts(const Block &block) {
    std::vector<std::string> texts;
    if (!block.runs.empty())
        texts.push_back(pocket_reference::runs_text(block.runs));
    for (const std::vector<Run> &cell : block.cells)
        texts.push_back(pocket_reference::runs_text(cell));
    for (const std::string &line : block.lines)
        texts.push_back(line);
    return texts;
}

// Record `record`'s page, built as the viewer builds it.
bool built_page(const ReferenceContent &content, std::string_view record, gf::HelpPageModel &page) {
    const gf::HelpBookSection &section = *content.section;
    const stxlib::Optional<std::size_t> found = section.find(record);
    if (!found.present())
        return false;
    return gf::build_help_page(section, *found.value(), page).succeeded();
}

void imports_the_book(const Book &book, const ReferenceContent &content, const std::string &name) {
    const gf::HelpBookSection &section = *content.section;
    for (const gf::HelpEntryRejection &refused : content.rejections)
        check(false, name + ": the help pass refused " + refused.stable_id + ": " +
                         std::string(gf::help_entry_refusal_name(refused.reason)) + " " + refused.detail);
    check(section.index.get() == content.index.get(), name + ": the section's index is the book's");
    check(content.page_count == book.page_count(), name + ": the content counts the book's pages");
    for (const std::string &page_id : book.page_order()) {
        const std::string_view record = content.records.record_of(page_id);
        check(pocket_reference::reference_page_source(content, record) == book.page(page_id).source,
              name + ": " + page_id + " keeps its source");
        check(pocket_reference::reference_record_title(content, record) ==
                  (book.title_of(page_id).empty() ? std::string_view(page_id) : book.title_of(page_id)),
              name + ": " + page_id + " keeps its title");
    }
    check(section.contents.find(pocket_reference::reference_about_record) != gf::help_no_parent,
          name + ": the About page is in the contents");

    // Record IDs: stable IDs, one a page, each page's its own.
    std::unordered_set<std::string> records;
    for (const std::string &page_id : book.page_order()) {
        const std::string record(content.records.record_of(page_id));
        check(gf::valid_stable_id(record), name + ": " + page_id + " has the record ID '" + record + "'");
        check(records.insert(record).second, name + ": two pages share the record " + record);
        check(content.records.page_of(record) == page_id, name + ": " + record + " leads back to " + page_id);
        check(section.contents.find(record) != gf::help_no_parent, name + ": " + page_id + " is not in the contents");
    }

    // The text of every block reads back from its record's page.
    for (const std::string &page_id : book.page_order()) {
        const Page page = book.page(page_id);
        gf::HelpPageModel model;
        if (!built_page(content, content.records.record_of(page_id), model)) {
            check(false, name + ": " + page_id + "'s record does not build");
            continue;
        }
        const std::string shown = page_text(model);
        for (const Block &block : page.blocks) {
            if (block.kind == BlockKind::figure || block.kind == BlockKind::image) {
                bool held = false;
                for (const pocket_reference::FigureImage &image : content.figure_images)
                    held = held || image.id == block.target;
                const std::string missing = "This figure is not in the pack: " + block.target;
                check((shown.find(missing) == std::string::npos) == held,
                      name + ": " + page_id +
                          (held ? " says it lacks the figure " : " does not say it lacks the figure ") + block.target);
            }
            for (const std::string &text : block_texts(block)) {
                const std::string wanted = squeezed(text);
                check(wanted.empty() || shown.find(wanted) != std::string::npos,
                      name + ": " + page_id + " lost the text '" + wanted + "'");
            }
        }
    }

    // Every address is placed on a record, at an anchor of its page.
    const pocket_reference::ReferenceIndex &index = *content.index;
    for (std::size_t at = 0U; at < index.section_count(); ++at) {
        const pocket_reference::Place place = index.place(at);
        gf::HelpPageModel model;
        if (!built_page(content, place.page, model)) {
            check(false, name + ": " + index.address(at) + " is placed on " + place.page + ", no record");
            continue;
        }
        check(place.anchor.empty() || model.find_anchor(place.anchor).present(),
              name + ": " + index.address(at) + " is placed at #" + place.anchor + ", which " + place.page +
                  " does not have");
    }

    // A link to a page of the book is a topic link; no other is.
    for (const gf::HelpLinkEntry &link : section.links) {
        if (link.kind == gf::HelpLinkKind::topic) {
            check(section.find(link.target).present(), name + ": a topic link to no record: " + link.target);
            continue;
        }
        if (link.kind != gf::HelpLinkKind::external)
            continue;
        const std::string_view target(link.target);
        check(!book.has_page(target.substr(0U, target.find('#'))),
              name + ": a link to the page " + link.target + " was left external");
    }
}

// A page of every character the readers take as markup, in prose, a list
// item, a signature, a term and its definition, a table, a card and code.
std::string marked_book() {
    std::string text;
    text += "@@pack\t1.0.0\tabc\n";
    text += "@@tree\n";
    text += "0\tx/Top\tTop\troot\n";
    text += "1\tx/Other_Page\tOther\tpage\n";
    text += "@@addresses\n";
    text += "0\tx.top\tx/Top\t\tpage\tTop\t\n";
    text += "1\tx.top.marks\tx/Top\tmarks\theading\tMarks\t\n";
    text += "1\tns::Thing::make\tx/Top\tmake_it\tfunction\tmake\tns::Thing::make\n";
    text += "1\tx.top.term\tx/Top\tterm_a\tmember\tterm\t\n";
    text += "0\tx::Other_Page\tx/Other_Page\t\tpage\tOther\t\n";
    text += "@@page\tx/Top\n";
    text += "title\tTop\n";
    text += "crumb\tx/Top\tTop\n";
    text += "h1\tTop\n";
    text += "h2\tmarks\tMarks *and* _more_\n";
    text += "p\t*stars* _under_ [brackets](x) <angle> `ticks` | pipe # hash {kind=card} ~~strike~~ &amp; "
            "back\\slash !bang\n";
    text += "p\t- a dash first\n";
    text += "p\t1. a number first\n";
    text += "p\t+ a plus first\n";
    text += "p\t\x06" "bold\x06 and \x07italic\x07 and \x01" "co`de\x02 then \x03x/Other_Page#x\x04the link\x05\n";
    text += "li\t0\t- an item\n";
    text += "li\t2\ta level the list has not reached\n";
    text += "sig\tmake_it\tstd::vector<int*> make(int &r, char c = '|') // {x}\n";
    text += "in\n";
    text += "dt\tterm_a\tterm_name : T*\n";
    text += "dd\tits | definition\n";
    text += "out\n";
    text += "th\tA|B\tC\n";
    text += "tr\t\x01" "c|d\x02\te * f\n";
    text += "card\tx/Other_Page\tOther [page]\tGoes *there*\n";
    text += "note\twarning\tMind the {gap}.\n";
    text += "note\tquote\t> quoted\n";
    text += "code\tint main() { return 0; } // ```\n";
    text += "code\t    | indented\n";
    text += "codeend\n";
    text += "image\tart/[a]_b.svg\tA *figure* with \x03x/Other_Page\x04" "a link\x05\n";
    text += "fig\tno_caption\t\n";
    text += "@@page\tx/Other_Page\n";
    text += "title\tOther\n";
    text += "crumb\tx/Top\tTop\n";
    text += "crumb\tx/Other_Page\tOther\n";
    text += "p\tBack to \x03x/Top#marks\x04the marks\x05 or \x03https://example.com/a_b\x04the web\x05.\n";
    text += "@@page\tx/Unlisted\n";
    text += "title\tUnlisted\n";
    text += "crumb\tx/Top\tTop\n";
    text += "crumb\tx/Other_Page\tOther\n";
    text += "p\tA page only links reach.\n";
    return text;
}

// A pack file as tools/pack_main.cpp writes it: the header, the code, and an empty figures
// section, with `stated` in place of the text's length.
void put_word(std::vector<std::uint8_t> &pack, std::uint32_t value) {
    for (int k = 0; k < 4; ++k)
        pack.push_back(static_cast<std::uint8_t>(value >> (8 * k)));
}

std::vector<std::uint8_t> pack_of(const std::string &text, std::uint32_t stated) {
    const std::span<const std::uint8_t> bytes(reinterpret_cast<const std::uint8_t *>(text.data()), text.size());
    std::vector<std::uint8_t> code;
    pl::lz_encode(bytes, code);
    std::vector<std::uint8_t> pack = {'P', 'R', 'P', 'K'};
    put_word(pack, pocket_reference::pack_format);
    put_word(pack, stated);
    put_word(pack, static_cast<std::uint32_t>(code.size()));
    const pl::Sha256Digest digest = pl::sha256(bytes);
    pack.insert(pack.end(), digest.begin(), digest.end());
    pack.insert(pack.end(), code.begin(), code.end());
    // No figures: the drawings' base (text and code lengths 0), no images, no names.
    const std::vector<std::uint8_t> figures(16U, 0U);
    put_word(pack, static_cast<std::uint32_t>(figures.size()));
    const pl::Sha256Digest figures_digest = pl::sha256(figures);
    pack.insert(pack.end(), figures_digest.begin(), figures_digest.end());
    pack.insert(pack.end(), figures.begin(), figures.end());
    return pack;
}

bool pack_opens(const std::filesystem::path &folder, const std::vector<std::uint8_t> &pack, const char *name) {
    const std::filesystem::path path = folder / name;
    {
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char *>(pack.data()), static_cast<std::streamsize>(pack.size()));
    }
    try {
        static_cast<void>(Book::open(path));
        return true;
    } catch (const std::runtime_error &) {
        return false;
    }
}

// Admission at the reader, the class: a number the pack states about itself (a text length, a
// contents depth) is admitted where it is read. The negative controls are the honest pack and
// the book's own tree, which open.
void admits_what_it_reads() {
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / "pocket-reference-admission";
    std::filesystem::create_directories(folder);
    const std::string text = marked_book();
    check(pack_opens(folder, pack_of(text, static_cast<std::uint32_t>(text.size())), "honest.pack"),
          "an honest pack opens (control)");
    check(!pack_opens(folder, pack_of(text, 0xFFFFFFFFU), "four-gigabytes.pack"),
          "a pack that states more text than its code can hold is refused");
    check(!pack_opens(folder, pack_of(text, static_cast<std::uint32_t>(text.size()) + 1U), "one-more.pack"),
          "a pack whose code runs out before its stated length is refused");
    bool skipped = false;
    try {
        static_cast<void>(Book::from_text("@@pack\t1\tx\n@@tree\n0\tx/Top\tTop\troot\n999999999\tx/Deep\tDeep\tpage\n"));
    } catch (const std::runtime_error &) {
        skipped = true;
    }
    check(skipped, "a contents row more than one level below the row before it is refused");
    std::filesystem::remove_all(folder);
}

void record_ids() {
    check(pocket_reference::reference_record_id("gui_forms::LiveSurface::create-2") == "gui-forms.livesurface.create-2",
          "a C++ name is made a stable ID");
    check(pocket_reference::reference_record_id("gui.forms.guide.the-frame") == "gui.forms.guide.the-frame",
          "a stable ID is itself");
    check(pocket_reference::reference_record_id("doc//A  B__C/") == "doc.a-b-c", "runs of other characters are one dash");
    check(pocket_reference::reference_record_id("::").empty(), "nothing kept is empty");
}

} // namespace

int main() {
    try {
        record_ids();
        admits_what_it_reads();
        const std::string fixtures = POCKET_REFERENCE_FIXTURES;
        // The content lets its book go; the checks read their own copy.
        const std::string fixture_text = read_file(fixtures + "/reference_fixture.txt");
        const std::shared_ptr<const ReferenceContent> fixture =
            pocket_reference::make_reference_content(Book::from_text(fixture_text));
        imports_the_book(Book::from_text(fixture_text), *fixture, "fixture");
        const std::shared_ptr<const ReferenceContent> marked =
            pocket_reference::make_reference_content(Book::from_text(marked_book()));
        imports_the_book(Book::from_text(marked_book()), *marked, "marked");
        // The same book from a pack that holds every figure it names.
        const std::vector<pocket_reference::FigureImage> figures{
            pocket_reference::FigureImage{"art/[a]_b.svg", 1U, {}, {}, 0U, {}},
            pocket_reference::FigureImage{"no_caption", 1U, {}, {}, 0U, {}}};
        const std::shared_ptr<const ReferenceContent> figured =
            pocket_reference::make_reference_content(Book::from_text(marked_book(), figures));
        imports_the_book(Book::from_text(marked_book()), *figured, "marked, with its figures");
        const gf::HelpBookSection &section = *(*marked).section;
        const std::string unlisted((*marked).records.record_of("x/Unlisted"));
        const std::uint32_t node = section.contents.find(unlisted);
        check(node != gf::help_no_parent &&
                  section.contents.nodes[node].parent == section.contents.find((*marked).records.record_of("x/Other_Page")),
              "a page the tree lacks is placed under the nearest page of its trail");
    } catch (const std::exception &error) {
        std::cerr << "reference_help_tests: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
    if (failures > 0U) {
        std::cerr << "reference_help_tests: " << failures << " failed\n";
        return EXIT_FAILURE;
    }
    std::cout << "reference_help_tests: passed\n";
    return EXIT_SUCCESS;
}
