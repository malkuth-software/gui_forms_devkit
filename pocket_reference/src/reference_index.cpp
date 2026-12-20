// SPDX-License-Identifier: MIT
#include "reference_index.hpp"

#include <limits>
#include <stdexcept>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace pocket_reference {
namespace {

using gui_forms::HelpIndexTextKind;

std::string join(const std::vector<std::string> &parts, std::string_view separator) {
    std::string joined;
    for (std::size_t index = 0U; index < parts.size(); ++index) {
        if (index > 0U)
            joined += separator;
        joined += parts[index];
    }
    return joined;
}

} // namespace

gui_forms::HelpIndexSource reference_index_source(const Book &book) {
    gui_forms::HelpIndexSource source{};
    source.generation = book.version() + "+" + book.commit();
    source.plural_suffixes.push_back("s");
    const std::vector<AddressRow> &rows = book.addresses();
    if (rows.size() >= static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max()))
        throw std::length_error("The book's address table is larger than the index can hold.");
    source.sections.reserve(rows.size());
    std::unordered_map<std::string, std::size_t> places;
    for (std::size_t k = 0U; k < rows.size(); ++k) {
        const AddressRow &row = rows[k];
        gui_forms::HelpIndexSectionRow section{};
        section.depth = row.depth;
        section.address = row.address;
        section.page = row.page;
        section.anchor = row.anchor;
        section.kind = row.kind;
        section.title = row.title;
        section.symbol = row.symbol;
        source.sections.push_back(std::move(section));
        // A later row of the same place takes it, as the oracle's table does.
        places[row.page + '\t' + row.anchor] = k;
    }
    // Every page's blocks, given to the section last opened in its page.
    for (const std::string &page_id : book.page_order()) {
        const Page page = book.page(page_id);
        const std::unordered_map<std::string, std::size_t>::const_iterator top = places.find(page_id + '\t');
        std::size_t at = top == places.end() ? no_section : (*top).second;
        for (const Block &block : page.blocks) {
            gui_forms::HelpIndexBlock made{};
            switch (block.kind) {
            case BlockKind::heading1:
            case BlockKind::card:
                continue;
            case BlockKind::heading2:
            case BlockKind::heading3: {
                const std::unordered_map<std::string, std::size_t>::const_iterator found =
                    block.anchor.empty() ? places.end() : places.find(page_id + '\t' + block.anchor);
                if (found != places.end()) {
                    at = (*found).second;
                    continue;
                }
                made.kind = HelpIndexTextKind::para;
                made.text = runs_text(block.runs);
                break;
            }
            case BlockKind::signature: {
                const std::unordered_map<std::string, std::size_t>::const_iterator found =
                    block.anchor.empty() ? places.end() : places.find(page_id + '\t' + block.anchor);
                if (found != places.end())
                    at = (*found).second;
                made.kind = HelpIndexTextKind::sig;
                made.text = block.lines.empty() ? std::string() : block.lines[0];
                break;
            }
            case BlockKind::paragraph:
            case BlockKind::definition:
                made.kind = HelpIndexTextKind::para;
                made.text = runs_text(block.runs);
                break;
            case BlockKind::list_item:
                made.kind = HelpIndexTextKind::item;
                made.name = std::to_string(block.level);
                made.text = runs_text(block.runs);
                break;
            case BlockKind::note:
                made.kind = HelpIndexTextKind::note;
                made.name = block.target;
                made.text = runs_text(block.runs);
                break;
            case BlockKind::figure:
            case BlockKind::image:
                made.kind = HelpIndexTextKind::figure;
                made.name = block.target;
                made.text = runs_text(block.runs);
                break;
            case BlockKind::term:
                made.kind = HelpIndexTextKind::member;
                made.name = block.anchor;
                made.text = runs_text(block.runs);
                break;
            case BlockKind::table_header:
            case BlockKind::table_row: {
                made.kind = HelpIndexTextKind::row;
                std::vector<std::string> cells;
                cells.reserve(block.cells.size());
                for (const std::vector<Run> &cell : block.cells)
                    cells.push_back(runs_text(cell));
                made.text = join(cells, " | ");
                break;
            }
            case BlockKind::code:
                made.kind = HelpIndexTextKind::code;
                made.text = join(block.lines, "\n");
                break;
            }
            if (at == no_section)
                continue;
            made.section = at;
            source.blocks.push_back(std::move(made));
        }
    }
    const std::vector<PhrasingRow> &phrasing = book.phrasing();
    source.phrasing.reserve(phrasing.size());
    for (const PhrasingRow &row : phrasing)
        source.phrasing.push_back(gui_forms::HelpPhrasingRow{row.say, row.means, row.via});
    return source;
}

ReferenceIndex build_reference_index(const Book &book) { return ReferenceIndex::build(reference_index_source(book)); }

} // namespace pocket_reference
