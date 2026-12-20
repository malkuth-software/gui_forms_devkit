// SPDX-License-Identifier: MIT
#include "reference_index.hpp"

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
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

char lower_ascii(char c) noexcept { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

bool kept_byte(char c) noexcept {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

} // namespace

std::string reference_record_id(std::string_view name) {
    std::string id;
    bool dash = false;
    for (std::size_t at = 0U; at < name.size(); ++at) {
        const char c = name[at];
        const bool scope = c == ':' && at + 1U < name.size() && name[at + 1U] == ':';
        if (scope || c == '/' || c == '.') {
            if (scope)
                ++at;
            dash = false;
            if (!id.empty() && id.back() != '.')
                id.push_back('.');
            continue;
        }
        if (!kept_byte(c)) {
            dash = true;
            continue;
        }
        if (dash && !id.empty() && id.back() != '.')
            id.push_back('-');
        dash = false;
        id.push_back(lower_ascii(c));
    }
    while (!id.empty() && id.back() == '.')
        id.pop_back();
    return id;
}

ReferenceRecordIds ReferenceRecordIds::make(const Book &book) {
    ReferenceRecordIds ids{};
    std::unordered_set<std::string> taken;
    taken.insert(std::string(reference_about_record));
    std::vector<std::string> order;
    // Each page's name: its own row's address, else its id.
    std::unordered_map<std::string, std::string> names;
    for (const AddressRow &row : book.addresses()) {
        if (row.anchor.empty() && book.has_page(row.page) && names.find(row.page) == names.end()) {
            names[row.page] = row.address;
            order.push_back(row.page);
        }
    }
    for (const std::string &page : book.page_order()) {
        if (names.find(page) == names.end()) {
            names[page] = page;
            order.push_back(page);
        }
    }
    for (const std::string &page : order) {
        std::string base = reference_record_id(names[page]);
        if (base.empty())
            base = "page";
        std::string id = base;
        for (std::size_t suffix = 2U; taken.find(id) != taken.end(); ++suffix)
            id = base + "-" + std::to_string(suffix);
        taken.insert(id);
        ids.by_page_.push_back(Pair{page, id});
    }
    ids.by_record_ = ids.by_page_;
    struct PageOrder final {
        bool operator()(const Pair &left, const Pair &right) const noexcept { return left.page < right.page; }
    };
    struct RecordOrder final {
        bool operator()(const Pair &left, const Pair &right) const noexcept { return left.record < right.record; }
    };
    std::sort(ids.by_page_.begin(), ids.by_page_.end(), PageOrder{});
    std::sort(ids.by_record_.begin(), ids.by_record_.end(), RecordOrder{});
    return ids;
}

std::string_view ReferenceRecordIds::record_of(std::string_view page) const noexcept {
    std::size_t low = 0U;
    std::size_t high = by_page_.size();
    while (low < high) {
        const std::size_t middle = low + (high - low) / 2U;
        if (std::string_view(by_page_[middle].page) < page)
            low = middle + 1U;
        else
            high = middle;
    }
    if (low < by_page_.size() && by_page_[low].page == page)
        return by_page_[low].record;
    return {};
}

std::string_view ReferenceRecordIds::page_of(std::string_view record) const noexcept {
    std::size_t low = 0U;
    std::size_t high = by_record_.size();
    while (low < high) {
        const std::size_t middle = low + (high - low) / 2U;
        if (std::string_view(by_record_[middle].record) < record)
            low = middle + 1U;
        else
            high = middle;
    }
    if (low < by_record_.size() && by_record_[low].record == record)
        return by_record_[low].page;
    return {};
}

gui_forms::HelpIndexSource reference_index_source(const Book &book, const ReferenceRecordIds *records) {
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
        const std::string_view record = records != nullptr ? (*records).record_of(row.page) : std::string_view{};
        section.page = record.empty() ? row.page : std::string(record);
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

ReferenceIndex build_reference_index(const Book &book, const ReferenceRecordIds *records) {
    return ReferenceIndex::build(reference_index_source(book, records));
}

} // namespace pocket_reference
