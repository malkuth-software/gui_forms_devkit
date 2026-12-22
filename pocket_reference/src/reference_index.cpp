// SPDX-License-Identifier: MIT
#include "reference_index.hpp"

#include <gui_forms/help/help_page/help_page.hpp>
#include <stxlib/optional.hpp>

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace pocket_reference {
namespace {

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

gui_forms::HelpIndexSource reference_index_source(const Book &book, const ReferenceRecordIds &records,
                                                  const std::vector<ReferenceFigureName> &figures,
                                                  const gui_forms::HelpBookSection &section) {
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
        gui_forms::HelpIndexSectionRow made{};
        made.depth = row.depth;
        made.address = row.address;
        const std::string_view record = records.record_of(row.page);
        made.page = record.empty() ? row.page : std::string(record);
        made.anchor = row.anchor;
        made.kind = row.kind;
        made.title = row.title;
        made.symbol = row.symbol;
        source.sections.push_back(std::move(made));
        // A later row of the same place takes it, as the oracle's table does.
        places[row.page + '\t' + row.anchor] = k;
    }
    // Every page's blocks, read from its record, given to the section last
    // opened in its page: the page's own, then each h2, h3 or signature
    // whose anchor has a row. A page's h1 is not indexed (the oracle's
    // model; the record's body holds no title heading), nor are its cards,
    // nor the caption line under a figure, whose text is the figure's.
    std::unordered_map<std::string, std::string> figure_ids;
    for (const ReferenceFigureName &figure : figures)
        figure_ids[figure.image] = figure.figure;
    gui_forms::HelpPageModel page{};
    std::vector<std::size_t> opens;
    for (const std::string &page_id : book.page_order()) {
        const stxlib::Optional<std::size_t> record = section.find(records.record_of(page_id));
        if (!record.present())
            continue;
        if (!gui_forms::build_help_page(section, *record.value(), page).succeeded())
            continue;
        const std::unordered_map<std::string, std::size_t>::const_iterator top = places.find(page_id + '\t');
        const std::size_t page_section = top == places.end() ? no_section : (*top).second;
        opens.assign(page.blocks.size(), no_section);
        bool after_image = false;
        for (std::size_t b = 0U; b < page.blocks.size(); ++b) {
            const gui_forms::HelpPageBlock &block = page.blocks[b];
            const bool heading = block.kind == gui_forms::HelpPageBlockKind::heading;
            if (heading && block.level <= 1U) {
                opens[b] = gui_forms::help_index_skip_block;
                continue;
            }
            const bool captions = block.kind == gui_forms::HelpPageBlockKind::caption && after_image;
            after_image = block.kind == gui_forms::HelpPageBlockKind::image;
            if (captions) {
                opens[b] = gui_forms::help_index_skip_block;
                continue;
            }
            const bool opening = (heading && block.level <= 3U) || block.kind == gui_forms::HelpPageBlockKind::signature;
            if (!opening || block.anchor.empty())
                continue;
            const std::unordered_map<std::string, std::size_t>::const_iterator found =
                places.find(page_id + '\t' + block.anchor);
            if (found != places.end())
                opens[b] = (*found).second;
        }
        const std::size_t first_block = source.blocks.size();
        gui_forms::add_help_index_blocks(page, page_section, opens, source);
        // The body names a figure by its image; the book, and so a reply, by
        // its id.
        for (std::size_t b = first_block; b < source.blocks.size(); ++b) {
            gui_forms::HelpIndexBlock &block = source.blocks[b];
            if (block.kind != gui_forms::HelpIndexTextKind::figure)
                continue;
            const std::unordered_map<std::string, std::string>::const_iterator id = figure_ids.find(block.name);
            if (id != figure_ids.end())
                block.name = (*id).second;
        }
    }
    const std::vector<PhrasingRow> &phrasing = book.phrasing();
    source.phrasing.reserve(phrasing.size());
    for (const PhrasingRow &row : phrasing)
        source.phrasing.push_back(gui_forms::HelpPhrasingRow{row.say, row.means, row.via});
    return source;
}

} // namespace pocket_reference
