// SPDX-License-Identifier: MIT
#include "reference_help.hpp"

#include <gui_forms/help/help_contents/help_contents.hpp>
#include <gui_forms/help/help_records/help_records.hpp>
#include <stxlib/optional.hpp>

#include <algorithm>
#include <cstdint>
#include <span>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace gf = gui_forms;

namespace pocket_reference {
namespace {

bool outside_the_book(std::string_view target) noexcept {
    return target.starts_with("http://") || target.starts_with("https://") || target.starts_with("mailto:") ||
           target.starts_with("docs:");
}

// The ASCII punctuation markdown or the help dialect reads as markup
// anywhere in a line; each is written with a backslash before it.
bool marks_up(char c) noexcept {
    switch (c) {
    case '\\':
    case '`':
    case '*':
    case '_':
    case '[':
    case ']':
    case '<':
    case '>':
    case '!':
    case '|':
    case '{':
    case '}':
    case '~':
    case '&':
    case '#':
        return true;
    default:
        return false;
    }
}

// `text` as markdown text that reads back as itself: markup escaped, line
// ends and tabs as spaces (a block is one line).
void append_escaped(std::string &out, std::string_view text) {
    for (const char c : text) {
        if (c == '\n' || c == '\r' || c == '\t') {
            out.push_back(' ');
            continue;
        }
        if (marks_up(c))
            out.push_back('\\');
        out.push_back(c);
    }
}

std::string escaped(std::string_view text) {
    std::string out;
    append_escaped(out, text);
    return out;
}

// A code span holding `text`: fenced by one backtick more than its longest
// run of them, padded with a space each side when it begins or ends with a
// backtick or with a space at both ends (which the reader would strip).
std::string code_span(std::string_view text) {
    std::size_t longest = 0U;
    std::size_t run = 0U;
    std::string content;
    content.reserve(text.size());
    for (const char c : text) {
        run = c == '`' ? run + 1U : 0U;
        longest = std::max(longest, run);
        content.push_back(c == '\n' || c == '\r' ? ' ' : c);
    }
    const std::string fence(longest + 1U, '`');
    const bool pad = !content.empty() && (content.front() == '`' || content.back() == '`' ||
                                          (content.front() == ' ' && content.back() == ' ' &&
                                           content.find_first_not_of(' ') != std::string::npos));
    return pad ? fence + " " + content + " " + fence : fence + content + fence;
}

// A code fence for `lines`: three backticks, or one more than the longest
// run of them in the lines.
std::string code_fence(const std::vector<std::string> &lines) {
    std::size_t longest = 0U;
    for (const std::string &line : lines) {
        std::size_t run = 0U;
        for (const char c : line) {
            run = c == '`' ? run + 1U : 0U;
            longest = std::max(longest, run);
        }
    }
    return std::string(std::max<std::size_t>(3U, longest + 1U), '`');
}

// Where a link of the book goes: a page of the book is its record (an
// anchor kept); "#anchor" alone is in the page itself; a web address, a
// docs: link or a page the book does not hold is left as written, which
// the viewer passes on as an external link. In angle brackets, so any
// character but the brackets themselves reads back.
std::string link_destination(std::string_view target, const ReferenceRecordIds &records, std::string_view current) {
    std::string destination;
    if (outside_the_book(target)) {
        destination = std::string(target);
    } else {
        const std::size_t hash = target.find('#');
        const std::string_view page = target.substr(0U, hash);
        const std::string_view anchor = hash == std::string_view::npos ? std::string_view{} : target.substr(hash);
        const std::string_view record = page.empty() ? current : records.record_of(page);
        destination = record.empty() ? std::string(target) : std::string(record) + std::string(anchor);
    }
    std::string bracketed = "<";
    for (const char c : destination) {
        if (c == '<')
            bracketed += "%3C";
        else if (c == '>')
            bracketed += "%3E";
        else if (c == '\\')
            bracketed += "%5C";
        else if (c == '\n' || c == '\r')
            bracketed += "%20";
        else
            bracketed.push_back(c);
    }
    bracketed.push_back('>');
    return bracketed;
}

// One run as markdown: code as a code span, emphasis around the text with
// the spaces at its ends kept outside the marks (where they still read as
// emphasis).
std::string styled_run(const Run &run) {
    const std::string_view delimiter = run.bold && run.italic ? "***" : run.bold ? "**" : run.italic ? "*" : "";
    if (run.code) {
        const std::string span = code_span(run.text);
        return delimiter.empty() ? span : std::string(delimiter) + span + std::string(delimiter);
    }
    if (delimiter.empty())
        return escaped(run.text);
    const std::size_t first = run.text.find_first_not_of(" \t\n");
    if (first == std::string::npos)
        return escaped(run.text);
    const std::size_t last = run.text.find_last_not_of(" \t\n");
    std::string out(first, ' ');
    out += delimiter;
    append_escaped(out, std::string_view(run.text).substr(first, last + 1U - first));
    out += delimiter;
    out.append(run.text.size() - last - 1U, ' ');
    return out;
}

// What the help body's reader would take as the start of a block when a
// line begins with it ("- ", "+ ", "= ", "1. ", "1) ") is escaped; leading
// spaces, which could make a line code, are dropped.
void guard_line_start(std::string &line) {
    const std::size_t first = line.find_first_not_of(' ');
    line.erase(0U, first == std::string::npos ? line.size() : first);
    if (line.empty())
        return;
    if (line[0] == '-' || line[0] == '+' || line[0] == '=') {
        line.insert(line.begin(), '\\');
        return;
    }
    std::size_t digits = 0U;
    while (digits < line.size() && line[digits] >= '0' && line[digits] <= '9')
        ++digits;
    if (digits > 0U && digits < line.size() && (line[digits] == '.' || line[digits] == ')'))
        line.insert(line.begin() + static_cast<std::ptrdiff_t>(digits), '\\');
}

// Runs as one line of markdown; runs sharing a link are one link.
std::string inline_runs(const std::vector<Run> &runs, const std::vector<std::string> &links,
                        const ReferenceRecordIds &records, std::string_view current) {
    std::string out;
    std::size_t at = 0U;
    while (at < runs.size()) {
        const std::size_t link = runs[at].link;
        if (link == no_link || link >= links.size()) {
            out += styled_run(runs[at]);
            ++at;
            continue;
        }
        std::string text;
        while (at < runs.size() && runs[at].link == link) {
            text += styled_run(runs[at]);
            ++at;
        }
        out += "[";
        out += text;
        out += "](";
        out += link_destination(links[link], records, current);
        out += ")";
    }
    guard_line_start(out);
    return out;
}

// The image name of a figure that `figures` does not have: its id as a
// stable ID, with "-2", "-3" and so on when another figure's is the same.
std::string figure_image_name(const std::vector<ReferenceFigureName> &figures, std::string_view figure) {
    std::string base = reference_record_id(figure);
    if (base.empty())
        base = "figure";
    std::string name = base + ".png";
    std::size_t suffix = 2U;
    bool taken = true;
    while (taken) {
        taken = false;
        for (const ReferenceFigureName &each : figures)
            taken = taken || each.image == name;
        if (taken) {
            name = base + "-" + std::to_string(suffix) + ".png";
            ++suffix;
        }
    }
    return name;
}

// Whether any of `runs` is part of a link.
bool holds_link(const std::vector<Run> &runs) noexcept {
    for (const Run &run : runs) {
        if (run.link != no_link)
            return true;
    }
    return false;
}

const ReferenceFigureName *figure_named(const std::vector<ReferenceFigureName> &figures, std::string_view figure) {
    for (const ReferenceFigureName &each : figures) {
        if (each.figure == figure)
            return &each;
    }
    return nullptr;
}

// A block's attribute line: its tokens in braces, or nothing when it has
// none. An anchor holding a space or a brace, which a line cannot carry, is
// left out.
std::string attribute_line(std::string_view anchor, std::string_view kind, std::size_t indent, bool cpp) {
    std::vector<std::string> tokens;
    if (!anchor.empty() && anchor.find_first_of(" {}\t") == std::string_view::npos)
        tokens.push_back("#" + std::string(anchor));
    if (!kind.empty())
        tokens.push_back("kind=" + std::string(kind));
    if (indent > 0U)
        tokens.push_back("indent=" + std::to_string(std::min<std::size_t>(indent, 16U)));
    if (cpp)
        tokens.push_back("language=cpp");
    if (tokens.empty())
        return {};
    std::string line = "{";
    for (std::size_t index = 0U; index < tokens.size(); ++index) {
        if (index > 0U)
            line.push_back(' ');
        line += tokens[index];
    }
    line += "}\n";
    return line;
}

// The body being written: blocks separated by a blank line, list items of
// one list by a line end only.
class BodyWriter final {
  public:
    void block(std::string_view attributes, std::string_view text, bool list_item) {
        if (!body_.empty() && !(list_item && last_list_item_ && attributes.empty()))
            body_.push_back('\n');
        body_ += attributes;
        body_ += text;
        body_.push_back('\n');
        last_list_item_ = list_item;
    }
    [[nodiscard]] std::string take() { return std::move(body_); }

  private:
    std::string body_;
    bool last_list_item_{};
};

// A table's rows (the header first when it has one) as a pipe table; a
// table with no header row takes its first row as the header.
std::string pipe_table(const std::vector<const Block *> &rows, const std::vector<std::string> &links,
                       const ReferenceRecordIds &records, std::string_view current) {
    std::size_t columns = 1U;
    for (const Block *row : rows)
        columns = std::max(columns, (*row).cells.size());
    std::string table;
    for (std::size_t index = 0U; index < rows.size(); ++index) {
        const Block &row = *rows[index];
        table += "|";
        for (std::size_t column = 0U; column < columns; ++column) {
            table += " ";
            if (column < row.cells.size()) {
                std::string cell = inline_runs(row.cells[column], links, records, current);
                table += cell;
            }
            table += " |";
        }
        table += "\n";
        if (index == 0U) {
            table += "|";
            for (std::size_t column = 0U; column < columns; ++column)
                table += " --- |";
            table += "\n";
        }
    }
    if (!table.empty())
        table.pop_back();
    return table;
}

} // namespace

std::vector<ReferenceFigureName> reference_figure_names(const Book &book) {
    std::vector<ReferenceFigureName> names;
    for (const FigureImage &image : book.figures()) {
        if (figure_named(names, image.id) != nullptr)
            continue;
        std::string name = figure_image_name(names, image.id);
        names.push_back(ReferenceFigureName{image.id, std::move(name), true});
    }
    return names;
}

void add_missing_figures(const Page &page, std::vector<ReferenceFigureName> &figures) {
    for (const Block &block : page.blocks) {
        const bool shows = block.kind == BlockKind::figure || block.kind == BlockKind::image;
        if (!shows || figure_named(figures, block.target) != nullptr)
            continue;
        std::string name = figure_image_name(figures, block.target);
        figures.push_back(ReferenceFigureName{block.target, std::move(name), false});
    }
}

std::string reference_page_body(const Page &page, const ReferenceRecordIds &records,
                                const std::vector<ReferenceFigureName> &figures) {
    const std::string_view current = records.record_of(page.id);
    BodyWriter body;
    bool title_skipped = false;
    std::size_t list_level = 0U;
    bool in_list = false;
    std::size_t index = 0U;
    while (index < page.blocks.size()) {
        const Block &block = page.blocks[index];
        const bool list_item = block.kind == BlockKind::list_item;
        if (!list_item)
            in_list = false;
        switch (block.kind) {
        case BlockKind::heading1: {
            if (!title_skipped && runs_text(block.runs) == page.title) {
                title_skipped = true;
                break;
            }
            const std::string text = inline_runs(block.runs, page.links, records, current);
            if (!text.empty())
                body.block(attribute_line(block.anchor, {}, block.depth, false), "# " + text, false);
            break;
        }
        case BlockKind::heading2:
        case BlockKind::heading3: {
            const std::string text = inline_runs(block.runs, page.links, records, current);
            const std::string marks = block.kind == BlockKind::heading2 ? "## " : "### ";
            if (!text.empty())
                body.block(attribute_line(block.anchor, {}, block.depth, false), marks + text, false);
            break;
        }
        case BlockKind::paragraph: {
            const std::string text = inline_runs(block.runs, page.links, records, current);
            if (!text.empty())
                body.block(attribute_line(block.anchor, {}, block.depth, false), text, false);
            break;
        }
        case BlockKind::signature: {
            std::string text = escaped(block.lines.empty() ? std::string_view{} : std::string_view(block.lines[0]));
            guard_line_start(text);
            if (!text.empty())
                body.block(attribute_line(block.anchor, "signature", block.depth, true), text, false);
            break;
        }
        case BlockKind::term:
        case BlockKind::definition: {
            const std::string text = inline_runs(block.runs, page.links, records, current);
            const std::string_view kind = block.kind == BlockKind::term ? "term" : "definition";
            if (!text.empty())
                body.block(attribute_line(block.anchor, kind, block.depth, false), text, false);
            break;
        }
        case BlockKind::code: {
            const std::string fence = code_fence(block.lines);
            std::string text = fence + "\n";
            for (const std::string &line : block.lines) {
                text += line;
                text += "\n";
            }
            text += fence;
            body.block(attribute_line(block.anchor, {}, block.depth, true), text, false);
            break;
        }
        case BlockKind::table_header:
        case BlockKind::table_row: {
            std::vector<const Block *> rows;
            while (index < page.blocks.size() && (page.blocks[index].kind == BlockKind::table_header ||
                                                  page.blocks[index].kind == BlockKind::table_row)) {
                rows.push_back(&page.blocks[index]);
                ++index;
            }
            body.block({}, pipe_table(rows, page.links, records, current), false);
            continue;
        }
        case BlockKind::figure:
        case BlockKind::image: {
            const ReferenceFigureName *const figure = figure_named(figures, block.target);
            if (figure == nullptr)
                break;
            // An image is its alternative text to the help body's reader: one
            // without a caption is named by its figure, or it would be no
            // block at all.
            const std::string caption = runs_text(block.runs);
            const std::string alternative = caption.empty() ? block.target : caption;
            body.block(attribute_line(block.anchor, {}, block.depth, false),
                       "![" + escaped(alternative) + "](<" + (*figure).image + ">)", false);
            // The line under it: the caption, or for a figure the pack lacks
            // (whose alternative text is on the page in its place) that it is
            // missing, with the caption again only for the links it has.
            std::string line;
            if (!(*figure).held)
                line = "This figure is not in the pack: " + code_span(block.target);
            if ((*figure).held || holds_link(block.runs)) {
                const std::string text = inline_runs(block.runs, page.links, records, current);
                if (!line.empty() && !text.empty())
                    line += " \xC2\xB7 ";
                line += text;
            }
            if (!line.empty())
                body.block(attribute_line({}, "caption", block.depth, false), line, false);
            break;
        }
        case BlockKind::card: {
            std::string text = inline_runs(block.runs, page.links, records, current);
            if (!block.cells.empty() && !block.cells[0].empty()) {
                std::string line = inline_runs(block.cells[0], page.links, records, current);
                text += "\\\n";
                text += line;
            }
            if (!text.empty())
                body.block(attribute_line(block.anchor, "card", block.depth, false), text, false);
            break;
        }
        case BlockKind::list_item: {
            // A level the list has not reached is the next one down, so an
            // item never reads as code.
            const std::size_t level = in_list ? std::min(block.level, list_level + 1U) : 0U;
            const std::string text = inline_runs(block.runs, page.links, records, current);
            if (!text.empty()) {
                body.block(attribute_line(block.anchor, {}, 0U, false), std::string(level * 2U, ' ') + "- " + text,
                           true);
                list_level = level;
                in_list = true;
            }
            break;
        }
        case BlockKind::note: {
            const std::string text = inline_runs(block.runs, page.links, records, current);
            if (text.empty())
                break;
            if (block.target == "quote") {
                body.block(attribute_line(block.anchor, {}, block.depth, false), "> " + text, false);
                break;
            }
            const std::string callout = block.target == "warning" || block.target == "caution" ||
                                                block.target == "danger"
                                            ? "{callout=caution}\n"
                                        : block.target == "tip" ? "{callout=tip}\n"
                                                                : "{callout=note}\n";
            body.block(callout + attribute_line(block.anchor, {}, block.depth, false), text, false);
            break;
        }
        }
        ++index;
    }
    std::string written = body.take();
    return written;
}

std::string reference_about_body(const Book &book, std::size_t addresses) {
    // Every sentence here is one the devkit already says: its README (the
    // GUI.Forms family), Pocket Reference's README and LICENSE, and the
    // business card's own description of its gesture.
    std::string body =
        "Pocket Reference is the book of GUI.Forms as a desktop program: the user guide, how GUI.Forms works, the "
        "API reference, the STXC proof, STXlib's pages, building, development and the release notes, in one window "
        "and through four agent tools. It reads one file, `reference.pack`, made at build time from the docs of "
        "exactly the GUI.Forms build it links.\n\n";
    body += "This pack: GUI.Forms " + escaped(book.version()) + " \xC2\xB7 " + escaped(book.commit()) + " \xC2\xB7 " +
            std::to_string(book.page_count()) + " pages \xC2\xB7 " + std::to_string(addresses) + " addresses.\n\n";
    body += "## Malkuthsoft\n\n"
            "Pocket Reference is made by Malkuthsoft, with GUI.Forms, the toolkit it documents. Malkuthsoft "
            "publishes the GUI.Forms family as `malkuth-software` on GitHub:\n\n"
            "- `gui_forms`: the toolkit: controls, hosts, the CPU renderer, the C ABI and the SDK.\n"
            "- `gui_forms_devkit`: where applications are built: the devkit harness and app template, Pocket "
            "Reference, the two Gallery programs and the demonstrators.\n"
            "- `stxlib`: the boundary library between GUI.Forms and the host: platform services, algorithms and the "
            "allocator.\n"
            "- `stx`: small self-contained C++20 packages: zlib, PNG, the CPU Skia derivative and others.\n"
            "- `template_harness`: the shared build harness: the pinned toolchain, caches, checkers and reusable "
            "CI.\n"
            "- `gui_forms_tests`: GUI.Forms' tests, built against the test cache its CI publishes.\n"
            "- `pyguiforms`: Python over the C ABI.\n\n"
            "Pocket Reference is MIT licensed: Copyright (c) 2026 Malkuth Software.\n\n"
            "## The business card\n\n"
            "Beside this page lies Malkuthsoft's business card, the one every GUI.Forms program carries. Click it, "
            "or press Enter or Space on it, to hold it in the hand; there its website opens the Malkuthsoft site, "
            "and Escape puts it away. Holding D while pressing the secondary button on the card's vendor name turns "
            "the diagnostic overlay on, and again off: the invalidation outlines and the counters card over every "
            "window.\n";
    return body;
}

namespace {

struct SourceBefore final {
    bool operator()(const ReferencePageSource &left, const ReferencePageSource &right) const noexcept {
        return left.record < right.record;
    }
};

struct SourceBeforeRecord final {
    bool operator()(const ReferencePageSource &left, std::string_view right) const noexcept {
        return std::string_view(left.record) < right;
    }
};

} // namespace

std::string_view reference_page_source(const ReferenceContent &content, std::string_view record) noexcept {
    const std::vector<ReferencePageSource>::const_iterator found =
        std::lower_bound(content.sources.begin(), content.sources.end(), record, SourceBeforeRecord{});
    if (found == content.sources.end() || (*found).record != record)
        return {};
    return (*found).source;
}

std::string_view reference_record_title(const ReferenceContent &content, std::string_view record) noexcept {
    if (!content.section)
        return {};
    const stxlib::Optional<std::size_t> found = (*content.section).find(record);
    if (!found.present())
        return {};
    return (*content.section).records[*found.value()].title;
}

std::shared_ptr<const ReferenceContent> make_reference_content(Book book) {
    std::shared_ptr<ReferenceContent> made = std::make_shared<ReferenceContent>();
    ReferenceContent &content = *made;
    const Book &read = book;
    content.records = ReferenceRecordIds::make(read);
    content.figures = reference_figure_names(read);
    content.page_count = read.page_count();
    if (!read.contents().empty())
        content.home = std::string(content.records.record_of(read.contents().front().id));

    // The Index tab: each page's title, and under it each of its sections'.
    std::unordered_map<std::string, std::vector<std::string>> keywords;
    for (const AddressRow &row : read.addresses()) {
        if (row.title.empty() || row.title.find_first_of(";,") != std::string::npos || !read.has_page(row.page))
            continue;
        const std::string_view page_title = read.title_of(row.page);
        std::string keyword = row.title;
        if (!row.anchor.empty()) {
            if (page_title.empty() || page_title.find_first_of(";,") != std::string_view::npos)
                continue;
            keyword += ", " + std::string(page_title);
        }
        std::vector<std::string> &listed = keywords[row.page];
        if (std::find(listed.begin(), listed.end(), keyword) == listed.end())
            listed.push_back(std::move(keyword));
    }

    // The catalog runs on this thread only: it is made, compiled and ended
    // here, never shared.
    gf::HelpCatalog catalog;
    gf::HelpRecordLayer &layer = catalog.built_in();
    // Each page's trail, for a page the tree does not hold.
    std::unordered_map<std::string, std::vector<std::string>> trails;
    for (const std::string &page_id : read.page_order()) {
        const std::string_view record = content.records.record_of(page_id);
        if (record.empty())
            continue;
        const Page page = read.page(page_id);
        content.sources.push_back(ReferencePageSource{std::string(record), page.source});
        std::vector<std::string> &trail = trails[page_id];
        for (const Crumb &crumb : page.crumbs)
            trail.push_back(crumb.id);
        const std::string title = page.title.empty() ? page_id : page.title;
        add_missing_figures(page, content.figures);
        std::string body = reference_page_body(page, content.records, content.figures);
        // Every page of the contents has a body, so it is a page of the
        // section (a record without one is not).
        if (body.empty())
            body = escaped(title) + "\n";
        layer.set(record, gf::HelpField::title, title);
        layer.set(record, gf::HelpField::help, std::move(body));
        const std::unordered_map<std::string, std::vector<std::string>>::const_iterator listed =
            keywords.find(page_id);
        if (listed != keywords.end()) {
            std::string joined;
            for (const std::string &keyword : (*listed).second) {
                if (!joined.empty())
                    joined += "; ";
                joined += keyword;
            }
            layer.set(record, gf::HelpField::keywords, std::move(joined));
        }
    }
    layer.set(reference_about_record, gf::HelpField::title, "About Pocket Reference");
    layer.set(reference_about_record, gf::HelpField::help,
              reference_about_body(read, read.addresses().size()));

    // The contents: the book's tree, then the About page after its top.
    std::vector<gf::HelpSkeletonNode> skeleton;
    skeleton.reserve(read.contents().size());
    for (const ContentsRow &row : read.contents()) {
        const std::string_view record = content.records.record_of(row.id);
        std::string id = record.empty() ? reference_record_id(row.id) : std::string(record);
        if (id.empty())
            continue;
        gf::HelpSkeletonNode node{};
        node.stable_id = std::move(id);
        node.name = row.label;
        node.depth = static_cast<std::uint32_t>(row.depth);
        node.kind = row.depth == 0U ? gf::HelpSkeletonKind::window : gf::HelpSkeletonKind::group;
        skeleton.push_back(std::move(node));
    }
    // A page the tree does not hold (one only links reach) is placed under
    // the nearest page of its trail that is placed, else under the top, so
    // the viewer opens every page.
    std::vector<gf::HelpTopicPlacement> topics;
    std::unordered_set<std::string> placed;
    for (const gf::HelpSkeletonNode &node : skeleton)
        placed.insert(node.stable_id);
    for (const std::string &page_id : read.page_order()) {
        const std::string_view record = content.records.record_of(page_id);
        if (record.empty() || skeleton.empty() || placed.find(std::string(record)) != placed.end())
            continue;
        gf::HelpTopicPlacement topic{};
        topic.stable_id = std::string(record);
        topic.kind = gf::HelpPlaceKind::under;
        topic.anchor = skeleton.front().stable_id;
        const std::vector<std::string> &trail = trails[page_id];
        for (std::size_t at = trail.size(); at > 0U; --at) {
            const std::string_view above = content.records.record_of(trail[at - 1U]);
            if (!above.empty() && above != record && placed.find(std::string(above)) != placed.end()) {
                topic.anchor = std::string(above);
                break;
            }
        }
        placed.insert(topic.stable_id);
        topics.push_back(std::move(topic));
    }
    gf::HelpTopicPlacement about{};
    about.stable_id = std::string(reference_about_record);
    if (!skeleton.empty()) {
        about.kind = gf::HelpPlaceKind::after;
        about.anchor = skeleton.front().stable_id;
    }
    topics.push_back(std::move(about));

    std::vector<std::string> images;
    images.reserve(content.figures.size());
    for (const ReferenceFigureName &figure : content.figures)
        images.push_back(figure.image);
    const std::vector<std::string> plurals{"s"};
    gf::HelpBookCompileOptions options{};
    options.image_names = std::span<const std::string>(images.data(), images.size());
    options.plural_suffixes = std::span<const std::string>(plurals.data(), plurals.size());
    options.make_index = false;
    gf::HelpBookCompileResult compiled = gf::compile_helpbook_section(
        catalog, std::span<const gf::HelpSkeletonNode>(skeleton.data(), skeleton.size()),
        std::span<const gf::HelpTopicPlacement>(topics.data(), topics.size()), options);
    content.rejections = std::move(compiled.rejections);
    gf::HelpBookSection section = std::move(compiled.section);
    // The index reads the records in place; moving the section keeps them
    // where they are, so it stays the section's own.
    section.index = std::make_shared<const ReferenceIndex>(
        ReferenceIndex::build(reference_index_source(read, content.records, content.figures, section)));
    content.section = std::make_shared<const gf::HelpBookSection>(std::move(section));
    content.index = gf::help_section_index(content.section);
    std::sort(content.sources.begin(), content.sources.end(), SourceBefore{});
    // The book's text is the records' now; only its pixels are kept.
    content.figure_images = book.release_figures();
    std::shared_ptr<const ReferenceContent> shared = std::move(made);
    return shared;
}

} // namespace pocket_reference
