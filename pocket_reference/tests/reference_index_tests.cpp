// SPDX-License-Identifier: MIT
// The book's engine and its four agent tools, held to the oracle.
//
// tests/fixtures/reference_fixture.txt is a few pages in the reference
// markup; tests/fixtures/reference_golden.txt is what tools/
// reference_oracle.py replies to a fixed list of calls over it, each class of
// result the engine could get wrong among them: an exact name, a name it
// begins, a name one letter away, words in a title, the phrase, all words in
// one paragraph, all words in one section, a word read with its plural, a
// word not in the text, the phrasing table, a scope, a typed address, a
// cursor that pages a group and one of other content refused, a read's
// budget and where its next piece starts, a symbol's overloads, and refused
// arguments. Every call here goes through the tools' own dispatch
// (call_reference_tool, after read_tool_arguments), and its reply must equal
// the oracle's as text and as JSON, byte for byte, from a pack that lacks
// the figures the book names and from one that holds them: a reply is the
// book's text, whatever pixels came with it.
//
// Beside the goldens: the reader of the markup (the new block kinds and the
// two tables), the argument reader's refusals, and that no reply's text holds
// a control byte inside a field. No window, no host, no pack.
#include "reference_document.hpp"
#include "reference_help.hpp"
#include "reference_index.hpp"
#include "reference_tools.hpp"

#include <cstddef>
#include <cstdint>
#include <exception>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#ifndef POCKET_REFERENCE_FIXTURES
#error "POCKET_REFERENCE_FIXTURES names the folder of the fixture and its golden replies"
#endif

namespace {

using pocket_reference::Block;
using pocket_reference::BlockKind;
using pocket_reference::Book;
using pocket_reference::Page;
using pocket_reference::ReferenceIndex;
using pocket_reference::Reply;
using pocket_reference::ToolArgument;
using pocket_reference::ToolArgumentsRead;

std::size_t failures = 0U;

void check(bool condition, std::string_view what) {
    if (condition)
        return;
    ++failures;
    std::cerr << "FAILED: " << what << '\n';
}

std::string read_file(const std::string &path) {
    std::ifstream input(path, std::ios::binary);
    if (!input)
        throw std::runtime_error("cannot read " + path);
    const std::string text{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
    return text;
}

// One golden call: the tool, its arguments as JSON, and the reply as text
// and as JSON.
struct GoldenCall final {
    std::string tool;
    std::string arguments;
    std::string text;
    std::string json;
};

std::vector<GoldenCall> read_golden(const std::string &text) {
    std::vector<GoldenCall> calls;
    std::size_t at = 0U;
    std::vector<std::string> reply_lines;
    while (at < text.size()) {
        std::size_t end = text.find('\n', at);
        if (end == std::string::npos)
            end = text.size();
        const std::string line = text.substr(at, end - at);
        at = end + 1U;
        if (line.starts_with("@@call\t")) {
            const std::size_t tab = line.find('\t', 7U);
            if (tab == std::string::npos)
                throw std::runtime_error("a golden @@call line without its arguments: " + line);
            GoldenCall call{};
            call.tool = line.substr(7U, tab - 7U);
            call.arguments = line.substr(tab + 1U);
            calls.push_back(std::move(call));
            reply_lines.clear();
            continue;
        }
        if (line.starts_with("@@json\t")) {
            if (calls.empty())
                throw std::runtime_error("a golden @@json line before any @@call");
            std::string joined;
            for (std::size_t k = 0U; k < reply_lines.size(); ++k) {
                if (k > 0U)
                    joined.push_back('\n');
                joined += reply_lines[k];
            }
            calls.back().text = std::move(joined);
            calls.back().json = line.substr(7U);
            continue;
        }
        reply_lines.push_back(line);
    }
    return calls;
}

void golden_replies(const ReferenceIndex &index, const std::string &golden_path, const std::string &pack) {
    const std::vector<GoldenCall> calls = read_golden(read_file(golden_path));
    check(!calls.empty(), "the golden file holds calls");
    for (const GoldenCall &call : calls) {
        const ToolArgumentsRead read = pocket_reference::read_tool_arguments(call.arguments);
        const std::vector<ToolArgument> *arguments = read.arguments();
        check(arguments != nullptr, "golden arguments read: " + call.arguments);
        if (arguments == nullptr)
            continue;
        const Reply reply = pocket_reference::call_reference_tool(index, call.tool, *arguments);
        const std::string text = pocket_reference::reply_text(reply);
        const std::string json = pocket_reference::reply_json(reply);
        if (text != call.text) {
            ++failures;
            std::cerr << "FAILED: " << pack << ": " << call.tool << ' ' << call.arguments << "\n--- oracle\n"
                      << call.text << "\n--- engine\n"
                      << text << "\n---\n";
        }
        check(json == call.json, pack + ": the JSON reply of " + call.tool + ' ' + call.arguments);
        // Protocol safety: inside the text, tabs separate fields and
        // newlines rows; no other control byte appears.
        for (const char c : text) {
            const unsigned char byte = static_cast<unsigned char>(c);
            if ((byte < 0x20U && c != '\t' && c != '\n') || byte == 0x7FU) {
                check(false, "no control byte in the reply of " + call.tool + ' ' + call.arguments);
                break;
            }
        }
        check(reply.rows.front().front() == "generation", "a reply begins with its generation");
        const std::string &last = reply.rows.back().front();
        check(last == "ok" || last == "error", "a reply ends ok or error");
    }
}

const Block *first_block(const Page &page, BlockKind kind) {
    for (const Block &block : page.blocks) {
        if (block.kind == kind)
            return &block;
    }
    return nullptr;
}

void reads_the_markup(const Book &book) {
    check(book.addresses().size() == 21U, "the fixture's address table has 21 rows");
    check(book.addresses()[3].address == "gui.forms.guide.painting-and-damage.the-frame", "an address row's address");
    check(book.addresses()[3].anchor == "the-frame", "an address row's anchor");
    check(book.addresses()[16].symbol == "gui_forms::LiveSurface::create", "an overload's row keeps its symbol");
    check(book.phrasing().size() == 3U, "the phrasing table has 3 rows");
    check(book.phrasing()[0].say == "Invalidate", "a phrasing row's words");
    check(book.page_order().size() == 9U && book.page_order()[0] == "home", "the pages in the text's order");
    const Page page = book.page("doc/guide/painting-and-damage");
    const Block *item = nullptr;
    for (const Block &block : page.blocks) {
        if (block.kind == BlockKind::list_item && block.level == 1U)
            item = &block;
    }
    check(item != nullptr, "a list item keeps its level");
    const Block *note = first_block(page, BlockKind::note);
    check(note != nullptr && (*note).target == "note", "a note keeps its kind");
    const Block *image = first_block(page, BlockKind::image);
    check(image != nullptr && (*image).target == "_static/frame.svg" &&
              pocket_reference::runs_text((*image).runs) == "The stages of one frame, from settle to draw.",
          "an image keeps its file and caption");
    const Block *subheading = first_block(page, BlockKind::heading3);
    check(subheading != nullptr && (*subheading).anchor == "presenting", "an h3 keeps its anchor");
}

void reads_arguments() {
    const ToolArgumentsRead good =
        pocket_reference::read_tool_arguments("{\"query\":\"a \\u00e9\\ud83d\\ude00\",\"limit\":-3,\"deep\":true,\"x\":null}");
    const std::vector<ToolArgument> *arguments = good.arguments();
    check(arguments != nullptr && (*arguments).size() == 3U, "strings, integers and booleans are read; null is left out");
    if (arguments != nullptr && (*arguments).size() == 3U) {
        const std::string *query = std::get_if<std::string>(&(*arguments)[0].value);
        check(query != nullptr && *query == "a \xC3\xA9\xF0\x9F\x98\x80", "escapes decode to UTF-8");
        const std::int64_t *limit = std::get_if<std::int64_t>(&(*arguments)[1].value);
        check(limit != nullptr && *limit == -3, "a negative integer");
    }
    check(pocket_reference::read_tool_arguments("").arguments() != nullptr, "no arguments is an empty object");
    check(pocket_reference::read_tool_arguments("{\"a\":{\"b\":1}}").refusal() != nullptr, "a nested value is refused");
    check(pocket_reference::read_tool_arguments("{\"a\":1.5}").refusal() != nullptr, "a fraction is refused");
    check(pocket_reference::read_tool_arguments("{\"a\":1,\"a\":2}").refusal() != nullptr, "a repeated name is refused");
    check(pocket_reference::read_tool_arguments("{\"a\":\"\\ud800\"}").refusal() != nullptr,
          "an unpaired surrogate is refused");
    check(pocket_reference::read_tool_arguments("{\"a\":1} x").refusal() != nullptr, "text after the object is refused");
    check(pocket_reference::read_tool_arguments("{\"a\":99999999999999999999}").refusal() != nullptr,
          "an integer past 64 bits is refused");
}

void index_lookups(const pocket_reference::ReferenceContent &content) {
    const ReferenceIndex &index = *content.index;
    const std::size_t frame = index.section_at("gui.forms.guide.painting-and-damage.the-frame");
    check(frame != pocket_reference::no_section, "an address names its section");
    const pocket_reference::Place place = index.place(frame);
    // A place names the page by its help record.
    check(content.records.page_of(place.page) == "doc/guide/painting-and-damage" && place.anchor == "the-frame",
          "a section's place");
    check(index.section_at("gui.forms.nowhere") == pocket_reference::no_section, "no section for no address");
    check(index.resolve("LiveSurface") == index.section_at("gui_forms::LiveSurface"), "a name one section has");
    check(index.generation() == "1.0.9+abcdef012345", "the generation is the pack's version and commit");
    pocket_reference::SearchRequest names{};
    names.query = "LiveSurf";
    names.names_only = true;
    const pocket_reference::SearchOutcome outcome = index.find(names);
    const pocket_reference::SearchFound *found = outcome.found_result();
    check(found != nullptr, "the names as typed are found");
    if (found != nullptr) {
        check((*found).groups[static_cast<std::size_t>(pocket_reference::SearchGroup::name_begins)].size() == 1U,
              "the names as typed: one name begins with it");
        check((*found).groups[static_cast<std::size_t>(pocket_reference::SearchGroup::paragraph)].empty(),
              "the names as typed search no words");
    }
}

} // namespace

int main() {
    try {
        const std::string fixtures = POCKET_REFERENCE_FIXTURES;
        const std::string markup = read_file(fixtures + "/reference_fixture.txt");
        const Book book = Book::from_text(markup);
        reads_the_markup(book);
        // The index as the window and the tools have it: read from the
        // book's records once the book is a helpbook section.
        const std::shared_ptr<const pocket_reference::ReferenceContent> content =
            pocket_reference::make_reference_content(Book::from_text(markup));
        const ReferenceIndex &index = *(*content).index;
        golden_replies(index, fixtures + "/reference_golden.txt", "without figures");
        const std::vector<pocket_reference::FigureImage> figures{
            pocket_reference::FigureImage{"_static/frame.svg", 1U, {}, {}, 0U, {}},
            pocket_reference::FigureImage{"drawing_surface", 1U, {}, {}, 0U, {}}};
        const std::shared_ptr<const pocket_reference::ReferenceContent> figured =
            pocket_reference::make_reference_content(Book::from_text(markup, figures));
        golden_replies(*(*figured).index, fixtures + "/reference_golden.txt", "with figures");
        reads_arguments();
        index_lookups(*content);
    } catch (const std::exception &error) {
        std::cerr << "reference_index_tests: " << error.what() << '\n';
        return 1;
    }
    if (failures > 0U) {
        std::cerr << failures << " failed\n";
        return 1;
    }
    std::cout << "reference_index_tests: passed\n";
    return 0;
}
