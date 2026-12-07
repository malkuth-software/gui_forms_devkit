// SPDX-License-Identifier: MIT
#include "reference_index.hpp"

#include <algorithm>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <unordered_map>
#include <utility>

namespace pocket_reference {
namespace {

constexpr std::string_view crumb_separator = " › ";
constexpr std::string_view ellipsis = "…";
constexpr std::string_view arrow = " → ";
constexpr std::size_t snippet_width = 150U;
constexpr std::size_t snippet_lead = snippet_width / 3U;
constexpr std::size_t symbol_text_cut = 400U;
constexpr std::size_t symbols_shown = 8U;
constexpr std::size_t members_named = 14U;
constexpr std::size_t near_words_named = 6U;
constexpr std::size_t suggestions_shown = 5U;
constexpr std::int64_t minimum_budget = 200;
constexpr std::int64_t maximum_budget = 65536;
constexpr std::int64_t maximum_outline_depth = 64;
constexpr std::size_t maximum_limit = 50U;
// The longest cursor position read: more digits is no position a reply gave.
constexpr std::size_t maximum_cursor_digits = 18U;

constexpr std::array<std::string_view, search_group_count> group_ids{
    {"address", "name", "name-begins", "name-near", "title", "phrase", "paragraph", "section", "phrasing"}};
constexpr std::array<std::string_view, search_group_count> group_labels{
    {"the address typed", "exact name", "name begins with it", "name one letter away", "words in a title or heading",
     "the phrase in text", "all words in one paragraph", "all words in one section", "related by phrasing"}};

bool is_upper(char c) noexcept { return c >= 'A' && c <= 'Z'; }
bool is_lower(char c) noexcept { return c >= 'a' && c <= 'z'; }
bool is_digit(char c) noexcept { return c >= '0' && c <= '9'; }
bool is_word_byte(char c) noexcept { return is_upper(c) || is_lower(c) || is_digit(c); }
bool is_continuation(char c) noexcept { return (static_cast<unsigned char>(c) & 0xC0U) == 0x80U; }

// ASCII case folding: A-Z to a-z, every other byte as it is.
std::string fold(std::string_view text) {
    std::string folded(text);
    for (char &c : folded) {
        if (is_upper(c))
            c = static_cast<char>(c - 'A' + 'a');
    }
    return folded;
}

// The pieces of one run of ASCII letters and digits: a run of capitals not
// followed by a small letter, an optional capital and small letters, or
// digits (the oracle's [A-Z]+(?![a-z])|[A-Z]?[a-z]+|[0-9]+). The views point
// into `run`.
void run_pieces(std::string_view run, std::vector<std::string_view> &pieces) {
    pieces.clear();
    std::size_t at = 0U;
    while (at < run.size()) {
        std::size_t end = at;
        if (is_upper(run[at])) {
            while (end < run.size() && is_upper(run[end]))
                ++end;
            if (end < run.size() && is_lower(run[end])) {
                if (end - at >= 2U) {
                    // The capitals but the last, which starts the next piece.
                    end -= 1U;
                } else {
                    while (end < run.size() && is_lower(run[end]))
                        ++end;
                }
            }
        } else if (is_lower(run[at])) {
            while (end < run.size() && is_lower(run[end]))
                ++end;
        } else {
            while (end < run.size() && is_digit(run[end]))
                ++end;
        }
        pieces.push_back(run.substr(at, end - at));
        at = end;
    }
}

// One word position: its folded piece and, at the first piece of a
// CamelCase run, the run joined and folded (empty otherwise).
struct Token final {
    std::string piece;
    std::string joined;
};

// The folded words of `text` in order, one entry a position.
void tokenize(std::string_view text, std::vector<Token> &tokens) {
    tokens.clear();
    std::vector<std::string_view> pieces;
    std::size_t at = 0U;
    while (at < text.size()) {
        if (!is_word_byte(text[at])) {
            ++at;
            continue;
        }
        std::size_t end = at;
        while (end < text.size() && is_word_byte(text[end]))
            ++end;
        const std::string_view run = text.substr(at, end - at);
        run_pieces(run, pieces);
        const std::size_t first = tokens.size();
        for (const std::string_view piece : pieces)
            tokens.push_back(Token{fold(piece), std::string()});
        if (pieces.size() > 1U)
            tokens[first].joined = fold(run);
        at = end;
    }
}

bool token_is(const Token &token, std::string_view word) noexcept {
    return token.piece == word || (!token.joined.empty() && token.joined == word);
}

bool token_is_any(const Token &token, const std::vector<std::string> &words) noexcept {
    for (const std::string &word : words) {
        if (token_is(token, word))
            return true;
    }
    return false;
}

// True when `b` is `a` with one byte wrong, missing, extra, or two
// neighbours swapped. Linear, no matrix.
bool one_edit(std::string_view a, std::string_view b) noexcept {
    if (a == b)
        return false;
    const std::size_t la = a.size();
    const std::size_t lb = b.size();
    if ((la > lb ? la - lb : lb - la) > 1U)
        return false;
    std::size_t i = 0U;
    const std::size_t shorter = std::min(la, lb);
    while (i < shorter && a[i] == b[i])
        ++i;
    if (la == lb) {
        if (a.substr(i + 1U) == b.substr(i + 1U))
            return true;
        return i + 1U < la && a[i] == b[i + 1U] && a[i + 1U] == b[i] && a.substr(i + 2U) == b.substr(i + 2U);
    }
    if (la > lb)
        return a.substr(i + 1U) == b.substr(i);
    return a.substr(i) == b.substr(i + 1U);
}

std::string what_changed(std::string_view typed, std::string_view word) {
    if (typed.size() == word.size()) {
        std::size_t i = 0U;
        while (i < typed.size() && typed[i] == word[i])
            ++i;
        return typed.substr(i + 1U) != word.substr(i + 1U) ? "two letters swapped" : "one letter different";
    }
    return typed.size() < word.size() ? "one letter missing" : "one letter extra";
}

std::size_t code_points(std::string_view text) noexcept {
    std::size_t count = 0U;
    for (const char c : text) {
        if (!is_continuation(c))
            ++count;
    }
    return count;
}

// The byte offset of code point `index` in `text`; its size when `index` is
// at or past the end.
std::size_t byte_of_code_point(std::string_view text, std::size_t index) noexcept {
    std::size_t seen = 0U;
    for (std::size_t at = 0U; at < text.size(); ++at) {
        if (is_continuation(text[at]))
            continue;
        if (seen == index)
            return at;
        ++seen;
    }
    return text.size();
}

std::string_view cut_code_points(std::string_view text, std::size_t start, std::size_t count) noexcept {
    const std::size_t begin = byte_of_code_point(text, start);
    const std::string_view rest = text.substr(begin);
    return rest.substr(0U, byte_of_code_point(rest, count));
}

std::string_view trim(std::string_view text) noexcept {
    constexpr std::string_view space = " \t\n\r\f\v";
    const std::size_t first = text.find_first_not_of(space);
    if (first == std::string_view::npos)
        return {};
    const std::size_t last = text.find_last_not_of(space);
    return text.substr(first, last - first + 1U);
}

std::string join(const std::vector<std::string> &parts, std::string_view separator) {
    std::string joined;
    for (std::size_t index = 0U; index < parts.size(); ++index) {
        if (index > 0U)
            joined += separator;
        joined += parts[index];
    }
    return joined;
}

void add_unique(std::vector<std::string> &list, std::string value) {
    if (std::find(list.begin(), list.end(), value) == list.end())
        list.push_back(std::move(value));
}

bool hit_before(const SearchHit &left, const SearchHit &right) {
    if (left.section != right.section)
        return left.section < right.section;
    if (left.block != right.block)
        return left.block < right.block;
    if (left.position != right.position)
        return left.position < right.position;
    return left.why < right.why;
}

bool hit_same(const SearchHit &left, const SearchHit &right) {
    return left.section == right.section && left.block == right.block && left.position == right.position &&
           left.why == right.why;
}

// Sorted by section, block, position and why, each hit once (the oracle's
// sorted set).
void sort_unique(std::vector<SearchHit> &hits) {
    std::sort(hits.begin(), hits.end(), hit_before);
    hits.erase(std::unique(hits.begin(), hits.end(), hit_same), hits.end());
}

// Sorted ascending, each section once.
std::vector<std::uint32_t> merge_unique(const std::vector<std::uint32_t> &left,
                                        const std::vector<std::uint32_t> &right) {
    std::vector<std::uint32_t> merged;
    merged.reserve(left.size() + right.size());
    std::set_union(left.begin(), left.end(), right.begin(), right.end(), std::back_inserter(merged));
    return merged;
}

std::vector<std::uint32_t> intersect(const std::vector<std::uint32_t> &left,
                                     const std::vector<std::uint32_t> &right) {
    std::vector<std::uint32_t> both;
    std::set_intersection(left.begin(), left.end(), right.begin(), right.end(), std::back_inserter(both));
    return both;
}

ReplyRow row_of(std::initializer_list<std::string_view> fields) {
    ReplyRow row;
    row.reserve(fields.size());
    for (const std::string_view field : fields)
        row.emplace_back(field);
    return row;
}

std::size_t row_bytes(const ReplyRow &row) noexcept {
    std::size_t bytes = row.size();
    for (const std::string &field : row)
        bytes += field.size();
    return bytes;
}

struct NamePair final {
    std::string key;
    std::uint32_t section{};
};

bool name_pair_before(const NamePair &left, const NamePair &right) {
    if (left.key != right.key)
        return left.key < right.key;
    return left.section < right.section;
}

} // namespace

// ---------------------------------------------------------------- replies

bool reply_succeeded(const Reply &reply) noexcept {
    return !reply.rows.empty() && !reply.rows.back().empty() && reply.rows.back()[0] == "ok";
}

std::string reply_text(const Reply &reply) {
    std::string text;
    for (std::size_t row = 0U; row < reply.rows.size(); ++row) {
        if (row > 0U)
            text.push_back('\n');
        const ReplyRow &fields = reply.rows[row];
        for (std::size_t index = 0U; index < fields.size(); ++index) {
            if (index > 0U)
                text.push_back('\t');
            for (const char c : fields[index]) {
                const unsigned char byte = static_cast<unsigned char>(c);
                text.push_back(byte < 0x20U || byte == 0x7FU ? ' ' : c);
            }
        }
    }
    return text;
}

std::string reply_json(const Reply &reply) {
    constexpr std::string_view hex = "0123456789abcdef";
    std::string json = "{\"rows\":[";
    for (std::size_t row = 0U; row < reply.rows.size(); ++row) {
        if (row > 0U)
            json.push_back(',');
        json.push_back('[');
        const ReplyRow &fields = reply.rows[row];
        for (std::size_t index = 0U; index < fields.size(); ++index) {
            if (index > 0U)
                json.push_back(',');
            json.push_back('"');
            for (const char c : fields[index]) {
                const unsigned char byte = static_cast<unsigned char>(c);
                if (c == '"') {
                    json += "\\\"";
                } else if (c == '\\') {
                    json += "\\\\";
                } else if (c == '\n') {
                    json += "\\n";
                } else if (c == '\r') {
                    json += "\\r";
                } else if (c == '\t') {
                    json += "\\t";
                } else if (c == '\b') {
                    json += "\\b";
                } else if (c == '\f') {
                    json += "\\f";
                } else if (byte < 0x20U) {
                    json += "\\u00";
                    json.push_back(hex[byte >> 4U]);
                    json.push_back(hex[byte & 0x0FU]);
                } else {
                    json.push_back(c);
                }
            }
            json.push_back('"');
        }
        json.push_back(']');
    }
    json += "]}";
    return json;
}

std::string_view search_group_id(SearchGroup group) noexcept { return group_ids[static_cast<std::size_t>(group)]; }

std::string_view search_group_label(SearchGroup group) noexcept {
    return group_labels[static_cast<std::size_t>(group)];
}

SearchOutcome SearchOutcome::found(SearchFound result) {
    SearchOutcome outcome{std::variant<SearchFound, SearchRefusal>(std::in_place_type<SearchFound>, std::move(result))};
    return outcome;
}

SearchOutcome SearchOutcome::refused(SearchRefusal refusal) {
    SearchOutcome outcome{
        std::variant<SearchFound, SearchRefusal>(std::in_place_type<SearchRefusal>, std::move(refusal))};
    return outcome;
}

const SearchFound *SearchOutcome::found_result() const noexcept { return std::get_if<SearchFound>(&state_); }

const SearchRefusal *SearchOutcome::refusal() const noexcept { return std::get_if<SearchRefusal>(&state_); }

// ---------------------------------------------------------------- building

ReferenceIndex ReferenceIndex::build(const Book &book) {
    ReferenceIndex index;
    index.generation_ = book.version() + "+" + book.commit();
    const std::vector<AddressRow> &rows = book.addresses();
    if (rows.size() >= static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max()))
        throw std::length_error("The book's address table is larger than the index can hold.");
    index.sections_.reserve(rows.size());
    std::vector<std::size_t> open;
    std::unordered_map<std::string, std::size_t> places;
    for (std::size_t k = 0U; k < rows.size(); ++k) {
        const AddressRow &row = rows[k];
        while (!open.empty() && index.sections_[open.back()].depth >= row.depth)
            open.pop_back();
        IndexedSection section{};
        section.depth = row.depth;
        section.parent = open.empty() ? no_section : open.back();
        section.end = k;
        section.address = row.address;
        section.page = row.page;
        section.anchor = row.anchor;
        section.kind = row.kind;
        section.title = row.title;
        section.symbol = row.symbol;
        index.sections_.push_back(std::move(section));
        open.push_back(k);
        // A later row of the same place takes it, as the oracle's table does.
        places[row.page + '\t' + row.anchor] = k;
        index.addresses_.push_back(AddressEntry{row.address, k});
    }
    for (std::size_t k = index.sections_.size(); k > 0U; --k) {
        const IndexedSection &section = index.sections_[k - 1U];
        if (section.parent != no_section)
            index.sections_[section.parent].end = std::max(index.sections_[section.parent].end, section.end);
    }
    struct AddressBefore final {
        bool operator()(const AddressEntry &left, const AddressEntry &right) const {
            if (left.address != right.address)
                return left.address < right.address;
            return left.section < right.section;
        }
    };
    std::sort(index.addresses_.begin(), index.addresses_.end(), AddressBefore{});
    // A repeated address keeps its last section, as the oracle's table does.
    std::vector<AddressEntry> unique_addresses;
    unique_addresses.reserve(index.addresses_.size());
    for (std::size_t k = 0U; k < index.addresses_.size(); ++k) {
        if (k + 1U < index.addresses_.size() && index.addresses_[k + 1U].address == index.addresses_[k].address)
            continue;
        unique_addresses.push_back(std::move(index.addresses_[k]));
    }
    index.addresses_ = std::move(unique_addresses);

    // Every page's blocks, given to the section last opened in its page.
    struct PendingBlock final {
        std::size_t section{};
        TextKind kind{TextKind::para};
        std::string name;
        std::string text;
    };
    struct PendingBefore final {
        bool operator()(const PendingBlock &left, const PendingBlock &right) const {
            return left.section < right.section;
        }
    };
    std::vector<PendingBlock> pending;
    for (const std::string &page_id : book.page_order()) {
        const Page page = book.page(page_id);
        const std::unordered_map<std::string, std::size_t>::const_iterator top = places.find(page_id + '\t');
        std::size_t at = top == places.end() ? no_section : (*top).second;
        for (const Block &block : page.blocks) {
            PendingBlock made{};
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
                made.kind = TextKind::para;
                made.text = runs_text(block.runs);
                break;
            }
            case BlockKind::signature: {
                const std::unordered_map<std::string, std::size_t>::const_iterator found =
                    block.anchor.empty() ? places.end() : places.find(page_id + '\t' + block.anchor);
                if (found != places.end())
                    at = (*found).second;
                made.kind = TextKind::sig;
                made.text = block.lines.empty() ? std::string() : block.lines[0];
                break;
            }
            case BlockKind::paragraph:
            case BlockKind::definition:
                made.kind = TextKind::para;
                made.text = runs_text(block.runs);
                break;
            case BlockKind::list_item:
                made.kind = TextKind::item;
                made.name = std::to_string(block.level);
                made.text = runs_text(block.runs);
                break;
            case BlockKind::note:
                made.kind = TextKind::note;
                made.name = block.target;
                made.text = runs_text(block.runs);
                break;
            case BlockKind::figure:
            case BlockKind::image:
                made.kind = TextKind::figure;
                made.name = block.target;
                made.text = runs_text(block.runs);
                break;
            case BlockKind::term:
                made.kind = TextKind::member;
                made.name = block.anchor;
                made.text = runs_text(block.runs);
                break;
            case BlockKind::table_header:
            case BlockKind::table_row: {
                made.kind = TextKind::row;
                std::vector<std::string> cells;
                cells.reserve(block.cells.size());
                for (const std::vector<Run> &cell : block.cells)
                    cells.push_back(runs_text(cell));
                made.text = join(cells, " | ");
                break;
            }
            case BlockKind::code:
                made.kind = TextKind::code;
                made.text = join(block.lines, "\n");
                break;
            }
            if (at == no_section)
                continue;
            made.section = at;
            pending.push_back(std::move(made));
        }
    }
    // A section's blocks all come from its own page, in reading order, which
    // a stable sort keeps.
    std::stable_sort(pending.begin(), pending.end(), PendingBefore{});
    std::size_t text_bytes = 0U;
    for (const PendingBlock &block : pending)
        text_bytes += block.text.size();
    index.text_.reserve(text_bytes);
    index.blocks_.reserve(pending.size());
    for (PendingBlock &block : pending) {
        IndexedSection &section = index.sections_[block.section];
        if (section.block_count == 0U)
            section.first_block = index.blocks_.size();
        ++section.block_count;
        index.blocks_.push_back(IndexedBlock{block.kind, std::move(block.name), index.text_.size(), block.text.size()});
        index.text_ += block.text;
    }
    pending.clear();
    index.prefix_bytes_.assign(index.sections_.size() + 1U, 0U);
    for (std::size_t k = 0U; k < index.sections_.size(); ++k) {
        std::size_t bytes = 0U;
        const IndexedSection &section = index.sections_[k];
        for (std::size_t b = 0U; b < section.block_count; ++b)
            bytes += index.blocks_[section.first_block + b].length;
        index.prefix_bytes_[k + 1U] = index.prefix_bytes_[k] + bytes;
    }

    // Names: every section's folded title, and a symbol's qualified and last
    // names, each once a section.
    std::vector<NamePair> name_pairs;
    name_pairs.reserve(index.sections_.size() * 2U);
    for (std::size_t k = 0U; k < index.sections_.size(); ++k) {
        const IndexedSection &section = index.sections_[k];
        std::vector<std::string> keys;
        keys.push_back(fold(section.title));
        if (!section.symbol.empty()) {
            add_unique(keys, fold(section.symbol));
            const std::size_t last = section.symbol.rfind("::");
            add_unique(keys, fold(last == std::string::npos ? std::string_view(section.symbol)
                                                            : std::string_view(section.symbol).substr(last + 2U)));
        }
        for (std::string &key : keys)
            name_pairs.push_back(NamePair{std::move(key), static_cast<std::uint32_t>(k)});
    }
    std::sort(name_pairs.begin(), name_pairs.end(), name_pair_before);
    for (NamePair &pair : name_pairs) {
        if (index.names_.empty() || index.names_.back().key != pair.key)
            index.names_.push_back(Postings{std::move(pair.key), {}});
        index.names_.back().sections.push_back(pair.section);
    }

    // Words: each folded word (and CamelCase run) to the sections whose title
    // or text holds it.
    std::unordered_map<std::string, std::vector<std::uint32_t>> words;
    std::vector<Token> tokens;
    for (std::size_t k = 0U; k < index.sections_.size(); ++k) {
        const IndexedSection &section = index.sections_[k];
        const std::uint32_t at = static_cast<std::uint32_t>(k);
        for (std::size_t b = 0U; b <= section.block_count; ++b) {
            const std::string_view text =
                b == 0U ? std::string_view(section.title) : index.block_text(section.first_block + b - 1U);
            tokenize(text, tokens);
            for (const Token &token : tokens) {
                std::vector<std::uint32_t> &piece = words[token.piece];
                if (piece.empty() || piece.back() != at)
                    piece.push_back(at);
                if (!token.joined.empty()) {
                    std::vector<std::uint32_t> &joined = words[token.joined];
                    if (joined.empty() || joined.back() != at)
                        joined.push_back(at);
                }
            }
        }
    }
    index.words_.reserve(words.size());
    for (std::unordered_map<std::string, std::vector<std::uint32_t>>::iterator entry = words.begin();
         entry != words.end(); ++entry)
        index.words_.push_back(Postings{(*entry).first, std::move((*entry).second)});
    words.clear();
    struct PostingsBefore final {
        bool operator()(const Postings &left, const Postings &right) const { return left.key < right.key; }
    };
    std::sort(index.words_.begin(), index.words_.end(), PostingsBefore{});

    // The phrasing table, by the words of what people say.
    index.phrasing_ = book.phrasing();
    for (std::size_t k = 0U; k < index.phrasing_.size(); ++k) {
        tokenize(index.phrasing_[k].say, tokens);
        std::vector<std::string> said;
        said.reserve(tokens.size());
        for (const Token &token : tokens)
            said.push_back(token.piece);
        index.phrasing_keys_.push_back(PhrasingKey{join(said, " "), k});
    }
    struct PhrasingBefore final {
        bool operator()(const PhrasingKey &left, const PhrasingKey &right) const { return left.key < right.key; }
    };
    std::stable_sort(index.phrasing_keys_.begin(), index.phrasing_keys_.end(), PhrasingBefore{});
    return index;
}

// ---------------------------------------------------------------- lookups

std::string_view ReferenceIndex::block_text(std::size_t block) const {
    const IndexedBlock &held = blocks_[block];
    return std::string_view(text_).substr(held.begin, held.length);
}

std::string_view ReferenceIndex::text_of(std::size_t section, std::ptrdiff_t block) const {
    if (block == title_block)
        return sections_[section].title;
    return block_text(sections_[section].first_block + static_cast<std::size_t>(block));
}

std::string_view ReferenceIndex::kind_name(TextKind kind) noexcept {
    switch (kind) {
    case TextKind::para:
        return "para";
    case TextKind::item:
        return "item";
    case TextKind::row:
        return "row";
    case TextKind::code:
        return "code";
    case TextKind::sig:
        return "sig";
    case TextKind::member:
        return "member";
    case TextKind::note:
        return "note";
    case TextKind::figure:
        return "figure";
    }
    return "para";
}

namespace {

struct KeyBefore final {
    template <typename Entry> bool operator()(const Entry &entry, std::string_view key) const {
        return std::string_view(entry.key) < key;
    }
};

struct AddressKeyBefore final {
    template <typename Entry> bool operator()(const Entry &entry, std::string_view key) const {
        return std::string_view(entry.address) < key;
    }
};

} // namespace

const ReferenceIndex::Postings *ReferenceIndex::names_for(std::string_view key) const noexcept {
    const std::vector<Postings>::const_iterator found = std::lower_bound(names_.begin(), names_.end(), key, KeyBefore{});
    if (found == names_.end() || (*found).key != key)
        return nullptr;
    return &*found;
}

const ReferenceIndex::Postings *ReferenceIndex::words_for(std::string_view key) const noexcept {
    const std::vector<Postings>::const_iterator found = std::lower_bound(words_.begin(), words_.end(), key, KeyBefore{});
    if (found == words_.end() || (*found).key != key)
        return nullptr;
    return &*found;
}

std::size_t ReferenceIndex::section_at(std::string_view address) const noexcept {
    const std::vector<AddressEntry>::const_iterator found =
        std::lower_bound(addresses_.begin(), addresses_.end(), address, AddressKeyBefore{});
    if (found == addresses_.end() || (*found).address != address)
        return no_section;
    return (*found).section;
}

std::size_t ReferenceIndex::resolve(std::string_view address) const {
    const std::size_t exact = section_at(address);
    if (exact != no_section)
        return exact;
    const Postings *named = names_for(fold(address));
    if (named == nullptr || (*named).sections.size() != 1U)
        return no_section;
    return (*named).sections[0];
}

Place ReferenceIndex::place(std::size_t section) const {
    Place where{sections_[section].page, sections_[section].anchor};
    return where;
}

std::string ReferenceIndex::crumb(std::size_t section) const {
    std::vector<std::string> chain;
    std::size_t at = section;
    while (at != no_section) {
        chain.push_back(sections_[at].title);
        at = sections_[at].parent;
    }
    if (chain.size() <= 1U)
        return chain.empty() ? std::string() : chain[0];
    chain.pop_back();
    std::reverse(chain.begin(), chain.end());
    return join(chain, crumb_separator);
}

std::vector<std::string> ReferenceIndex::near(std::string_view typed, bool names) const {
    const std::vector<Postings> &pool = names ? names_ : words_;
    std::vector<std::string> found;
    const std::size_t n = typed.size();
    for (const Postings &entry : pool) {
        const std::size_t length = entry.key.size();
        if (length + 1U < n || length > n + 1U)
            continue;
        if (one_edit(typed, entry.key))
            found.push_back(entry.key);
    }
    return found;
}

std::vector<std::string> ReferenceIndex::suggest(std::string_view text) const {
    std::string_view last = text;
    const std::size_t dot = last.rfind('.');
    if (dot != std::string_view::npos)
        last = last.substr(dot + 1U);
    const std::size_t colons = last.rfind("::");
    if (colons != std::string_view::npos)
        last = last.substr(colons + 2U);
    const std::string key = fold(last);
    std::vector<std::string> suggestions;
    if (key.size() < 4U)
        return suggestions;
    const std::vector<std::string> near_names = near(key, true);
    for (std::size_t k = 0U; k < near_names.size() && k < suggestions_shown; ++k) {
        const Postings *named = names_for(near_names[k]);
        suggestions.push_back(sections_[(*named).sections[0]].address);
    }
    return suggestions;
}

std::vector<std::size_t> ReferenceIndex::children(std::size_t section) const {
    std::vector<std::size_t> kids;
    const std::size_t depth = sections_[section].depth;
    for (std::size_t k = section + 1U; k <= sections_[section].end; ++k) {
        if (sections_[k].parent == section)
            kids.push_back(k);
        if (sections_[k].depth <= depth)
            break;
    }
    return kids;
}

std::size_t ReferenceIndex::subtree_bytes(std::size_t section) const noexcept {
    return prefix_bytes_[sections_[section].end + 1U] - prefix_bytes_[section];
}

std::string ReferenceIndex::snippet(const SearchHit &hit) const {
    const std::string_view text = text_of(hit.section, hit.block);
    // The run holding word position `position`: walk the runs counting
    // their pieces.
    std::vector<std::string_view> pieces;
    std::size_t count = 0U;
    std::size_t at_byte = 0U;
    std::size_t scan = 0U;
    while (scan < text.size()) {
        if (!is_word_byte(text[scan])) {
            ++scan;
            continue;
        }
        std::size_t end = scan;
        while (end < text.size() && is_word_byte(text[end]))
            ++end;
        run_pieces(text.substr(scan, end - scan), pieces);
        if (count + pieces.size() > hit.position) {
            at_byte = scan;
            break;
        }
        count += pieces.size();
        scan = end;
    }
    const std::size_t at = code_points(text.substr(0U, at_byte));
    const std::size_t start = at > snippet_lead ? at - snippet_lead : 0U;
    std::string cut(cut_code_points(text, start, snippet_width));
    std::replace(cut.begin(), cut.end(), '\n', ' ');
    std::string shown;
    if (start > 0U)
        shown += ellipsis;
    shown += cut;
    if (start + snippet_width < code_points(text))
        shown += ellipsis;
    return shown;
}

// ---------------------------------------------------------------- replies of the calls

Reply ReferenceIndex::done(std::string_view call, std::vector<ReplyRow> rows) const {
    Reply reply;
    reply.rows.reserve(rows.size() + 2U);
    reply.rows.push_back(row_of({"generation", generation_}));
    for (ReplyRow &row : rows)
        reply.rows.push_back(std::move(row));
    reply.rows.push_back(row_of({"ok", call}));
    return reply;
}

Reply ReferenceIndex::fail(std::string message, const std::vector<std::string> &suggestions) const {
    Reply reply;
    reply.rows.push_back(row_of({"generation", generation_}));
    for (const std::string &suggestion : suggestions)
        reply.rows.push_back(row_of({"did-you-mean", suggestion}));
    reply.rows.push_back(row_of({"error", message}));
    return reply;
}

Reply ReferenceIndex::refuse(std::string message) const { return fail(std::move(message), {}); }

Reply ReferenceIndex::outline(std::string_view address, std::int64_t depth) const {
    const std::size_t at = resolve(address);
    if (at == no_section)
        return fail("no such address: " + std::string(address), suggest(address));
    const std::size_t levels = static_cast<std::size_t>(std::clamp<std::int64_t>(depth, 1, maximum_outline_depth));
    std::vector<ReplyRow> rows;
    rows.push_back(row_of({"at", sections_[at].address, sections_[at].title, crumb(at)}));
    for (std::size_t k = at + 1U; k <= sections_[at].end; ++k) {
        const std::size_t down = sections_[k].depth - sections_[at].depth;
        if (down > levels)
            continue;
        rows.push_back(row_of({"child", std::to_string(down), sections_[k].address, sections_[k].title,
                               std::to_string(sections_[k].end - k), std::to_string(subtree_bytes(k))}));
    }
    return done("outline", std::move(rows));
}

void ReferenceIndex::lines_of(std::size_t section, std::vector<ReplyRow> &lines) const {
    const IndexedSection &held = sections_[section];
    lines.push_back(row_of({"h", std::to_string(held.depth), held.address, held.title}));
    for (std::size_t b = 0U; b < held.block_count; ++b) {
        const IndexedBlock &block = blocks_[held.first_block + b];
        const std::string_view text = block_text(held.first_block + b);
        switch (block.kind) {
        case TextKind::para:
            lines.push_back(row_of({"p", text}));
            break;
        case TextKind::item:
            lines.push_back(row_of({"-", block.name, text}));
            break;
        case TextKind::row:
            lines.push_back(row_of({"|", text}));
            break;
        case TextKind::code: {
            std::size_t begin = 0U;
            while (true) {
                const std::size_t newline = text.find('\n', begin);
                if (newline == std::string_view::npos) {
                    lines.push_back(row_of({"code", text.substr(begin)}));
                    break;
                }
                lines.push_back(row_of({"code", text.substr(begin, newline - begin)}));
                begin = newline + 1U;
            }
            break;
        }
        case TextKind::sig:
            lines.push_back(row_of({"sig", text}));
            break;
        case TextKind::member:
            lines.push_back(row_of({"member", block.name, text}));
            break;
        case TextKind::note:
            lines.push_back(row_of({"note", block.name, text}));
            break;
        case TextKind::figure:
            lines.push_back(row_of({"figure", block.name, text}));
            break;
        }
    }
}

Reply ReferenceIndex::read(std::string_view address, std::int64_t offset, std::int64_t budget, bool deep) const {
    const std::size_t at = resolve(address);
    if (at == no_section)
        return fail("no such address: " + std::string(address), suggest(address));
    const std::size_t allowed = static_cast<std::size_t>(std::clamp<std::int64_t>(budget, minimum_budget, maximum_budget));
    const std::size_t from = offset > 0 ? static_cast<std::size_t>(offset) : 0U;
    std::vector<ReplyRow> lines;
    const std::size_t last = deep ? sections_[at].end : at;
    for (std::size_t k = at; k <= last; ++k)
        lines_of(k, lines);
    std::size_t total = 0U;
    for (const ReplyRow &line : lines)
        total += row_bytes(line);
    std::vector<ReplyRow> rows;
    rows.push_back(row_of({"at", sections_[at].address, sections_[at].title, crumb(at)}));
    std::size_t position = 0U;
    std::size_t used = 0U;
    bool more = false;
    std::size_t next = total;
    for (ReplyRow &line : lines) {
        const std::size_t size = row_bytes(line);
        if (position >= from) {
            if (used > 0U && used + size > allowed) {
                more = true;
                next = position;
                break;
            }
            rows.push_back(std::move(line));
            used += size;
        }
        position += size;
    }
    if (!deep) {
        for (const std::size_t kid : children(at))
            rows.push_back(row_of({"below", sections_[kid].address, sections_[kid].title}));
    }
    rows.push_back(row_of({"extent", std::to_string(from), std::to_string(next), std::to_string(total),
                           more ? "more" : "end"}));
    return done("read", std::move(rows));
}

Reply ReferenceIndex::symbol(std::string_view name) const {
    const std::string key = fold(name);
    std::vector<std::size_t> hits;
    const Postings *named = names_for(key);
    if (named != nullptr) {
        for (const std::uint32_t section : (*named).sections) {
            if (!sections_[section].symbol.empty())
                hits.push_back(section);
        }
    }
    if (hits.empty())
        return fail("no symbol named " + std::string(name), suggest(name));
    if (hits.size() > 1U) {
        std::vector<std::size_t> exact;
        for (const std::size_t section : hits) {
            if (fold(sections_[section].symbol) == key)
                exact.push_back(section);
        }
        if (!exact.empty())
            hits = std::move(exact);
    }
    std::vector<ReplyRow> rows;
    for (std::size_t h = 0U; h < hits.size() && h < symbols_shown; ++h) {
        const std::size_t at = hits[h];
        const IndexedSection &held = sections_[at];
        rows.push_back(row_of({"symbol", held.symbol, held.kind, held.address, crumb(at)}));
        for (std::size_t b = 0U; b < held.block_count && b < 3U; ++b) {
            const IndexedBlock &block = blocks_[held.first_block + b];
            if (block.kind != TextKind::sig && block.kind != TextKind::para)
                continue;
            const std::string_view text = cut_code_points(block_text(held.first_block + b), 0U, symbol_text_cut);
            rows.push_back(row_of({block.kind == TextKind::sig ? "sig" : "p", text}));
        }
        const std::vector<std::size_t> kids = children(at);
        if (!kids.empty()) {
            std::vector<std::string> titles;
            for (std::size_t k = 0U; k < kids.size() && k < members_named; ++k)
                titles.push_back(sections_[kids[k]].title);
            std::string named_members = join(titles, ", ");
            if (kids.size() > members_named)
                named_members += ellipsis;
            rows.push_back(row_of({"members", std::to_string(kids.size()), named_members}));
        }
    }
    if (hits.size() > symbols_shown)
        rows.push_back(row_of({"note", std::to_string(hits.size() - symbols_shown) +
                                           " more share this name; give the qualified name"}));
    return done("symbol", std::move(rows));
}

// ---------------------------------------------------------------- search

void ReferenceIndex::find_names(const std::vector<std::string> &words, std::string_view raw,
                                SearchFound &found) const {
    const std::string key = fold(raw);
    const std::string joined = join(words, "");
    const std::string colons = join(words, "::");
    const std::string unders = join(words, "_");
    const std::size_t lo = found.first;
    const std::size_t hi = found.last;
    std::vector<std::string> exact_keys;
    add_unique(exact_keys, key);
    add_unique(exact_keys, joined);
    add_unique(exact_keys, colons);
    add_unique(exact_keys, unders);
    std::vector<std::size_t> exact;
    for (const std::string &each : exact_keys) {
        const Postings *named = names_for(each);
        if (named == nullptr)
            continue;
        for (const std::uint32_t section : (*named).sections) {
            if (section >= lo && section <= hi)
                exact.push_back(section);
        }
    }
    std::sort(exact.begin(), exact.end());
    exact.erase(std::unique(exact.begin(), exact.end()), exact.end());
    std::vector<SearchHit> &name_hits = found.groups[static_cast<std::size_t>(SearchGroup::name)];
    for (const std::size_t section : exact) {
        const IndexedSection &held = sections_[section];
        name_hits.push_back(
            SearchHit{section, title_block, 0U, "its name is " + (held.symbol.empty() ? held.title : held.symbol)});
    }
    if (joined.size() >= 2U) {
        std::vector<std::string> probes;
        add_unique(probes, key);
        add_unique(probes, joined);
        add_unique(probes, unders);
        std::vector<SearchHit> &begins = found.groups[static_cast<std::size_t>(SearchGroup::name_begins)];
        for (const std::string &probe : probes) {
            std::vector<Postings>::const_iterator at = std::lower_bound(names_.begin(), names_.end(),
                                                                        std::string_view(probe), KeyBefore{});
            for (; at != names_.end() && (*at).key.starts_with(probe); ++at) {
                if ((*at).key == probe)
                    continue;
                for (const std::uint32_t section : (*at).sections) {
                    if (section < lo || section > hi || std::binary_search(exact.begin(), exact.end(), section))
                        continue;
                    begins.push_back(SearchHit{section, title_block, 0U, "name begins " + probe});
                }
            }
        }
        sort_unique(begins);
    }
    if (exact.empty() && joined.size() >= 4U) {
        std::vector<std::string> typed_forms;
        add_unique(typed_forms, unders);
        add_unique(typed_forms, joined);
        add_unique(typed_forms, colons);
        std::vector<SearchHit> &near_hits = found.groups[static_cast<std::size_t>(SearchGroup::name_near)];
        for (const std::string &typed : typed_forms) {
            for (const std::string &word : near(typed, true)) {
                const Postings *named = names_for(word);
                for (const std::uint32_t section : (*named).sections) {
                    if (section < lo || section > hi)
                        continue;
                    near_hits.push_back(SearchHit{section, title_block, 0U,
                                                  typed + std::string(arrow) + word + ": " + what_changed(typed, word)});
                }
            }
        }
        sort_unique(near_hits);
    }
}

void ReferenceIndex::find_words(const std::vector<Term> &terms, std::size_t word_count, SearchFound &found) const {
    for (const Term &term : terms) {
        if (term.alternatives.empty())
            return;
    }
    std::vector<std::string> near_used;
    for (const Term &term : terms) {
        if (term.missing)
            near_used.push_back(term.word + std::string(arrow) + term.alternatives[0]);
    }
    const std::string why_near = near_used.empty() ? std::string() : " (near spelling: " + join(near_used, "; ") + ")";
    // The sections that hold every word: the word index, then the text.
    std::vector<std::uint32_t> candidates;
    for (std::size_t k = 0U; k < terms.size(); ++k) {
        std::vector<std::uint32_t> any;
        for (const std::string &alternative : terms[k].alternatives) {
            const Postings *held = words_for(alternative);
            if (held != nullptr)
                any = merge_unique(any, (*held).sections);
        }
        candidates = k == 0U ? std::move(any) : intersect(candidates, any);
    }
    std::vector<SearchHit> &title_hits = found.groups[static_cast<std::size_t>(SearchGroup::title)];
    std::vector<SearchHit> &phrase_hits = found.groups[static_cast<std::size_t>(SearchGroup::phrase)];
    std::vector<SearchHit> &paragraph_hits = found.groups[static_cast<std::size_t>(SearchGroup::paragraph)];
    std::vector<SearchHit> &section_hits = found.groups[static_cast<std::size_t>(SearchGroup::section)];
    std::vector<Token> tokens;
    std::vector<std::size_t> first_word;
    for (const std::uint32_t candidate : candidates) {
        const std::size_t section = candidate;
        if (section < found.first || section > found.last)
            continue;
        const IndexedSection &held = sections_[section];
        bool titled = false;
        bool blocked = false;
        bool first_seen = false;
        std::ptrdiff_t first_block = 0;
        std::size_t first_position = 0U;
        for (std::ptrdiff_t b = title_block; b < static_cast<std::ptrdiff_t>(held.block_count); ++b) {
            tokenize(text_of(section, b), tokens);
            // The first word's positions, in the oracle's order: those of its
            // first reading, then those of its plural or next neighbour.
            first_word.clear();
            for (const std::string &alternative : terms[0].alternatives) {
                for (std::size_t p = 0U; p < tokens.size(); ++p) {
                    if (token_is(tokens[p], alternative))
                        first_word.push_back(p);
                }
            }
            if (first_word.empty())
                continue;
            const std::size_t lowest = *std::min_element(first_word.begin(), first_word.end());
            if (!first_seen) {
                first_seen = true;
                first_block = b;
                first_position = lowest;
            }
            bool every = true;
            for (std::size_t k = 1U; k < terms.size() && every; ++k) {
                bool present = false;
                for (std::size_t p = 0U; p < tokens.size() && !present; ++p)
                    present = token_is_any(tokens[p], terms[k].alternatives);
                every = present;
            }
            if (!every)
                continue;
            bool phrase = false;
            std::size_t phrase_at = 0U;
            if (word_count > 1U) {
                for (const std::size_t p : first_word) {
                    bool follows = true;
                    for (std::size_t k = 1U; k < terms.size() && follows; ++k)
                        follows = p + k < tokens.size() && token_is_any(tokens[p + k], terms[k].alternatives);
                    if (follows) {
                        phrase = true;
                        phrase_at = p;
                        break;
                    }
                }
            }
            if (b == title_block) {
                titled = true;
                title_hits.push_back(SearchHit{section, b, lowest,
                                               std::string(phrase ? "the phrase" : "all words") + " in the title" +
                                                   why_near});
            } else if (phrase) {
                blocked = true;
                const IndexedBlock &block = blocks_[held.first_block + static_cast<std::size_t>(b)];
                phrase_hits.push_back(
                    SearchHit{section, b, phrase_at, "the phrase, in a " + std::string(kind_name(block.kind)) + why_near});
            } else {
                blocked = true;
                const IndexedBlock &block = blocks_[held.first_block + static_cast<std::size_t>(b)];
                paragraph_hits.push_back(
                    SearchHit{section, b, lowest, "all words in one " + std::string(kind_name(block.kind)) + why_near});
            }
        }
        if (!titled && !blocked && first_seen)
            section_hits.push_back(
                SearchHit{section, first_block, first_position, "all words in this section, apart" + why_near});
    }
}

void ReferenceIndex::find_phrasing(const std::vector<std::string> &words, SearchFound &found) const {
    const std::string probe = join(words, " ");
    struct PhrasingKeyBefore final {
        bool operator()(const PhrasingKey &entry, std::string_view key) const { return std::string_view(entry.key) < key; }
    };
    std::vector<PhrasingKey>::const_iterator at =
        std::lower_bound(phrasing_keys_.begin(), phrasing_keys_.end(), std::string_view(probe), PhrasingKeyBefore{});
    std::vector<SearchHit> &hits = found.groups[static_cast<std::size_t>(SearchGroup::phrasing)];
    std::vector<std::string> seen;
    for (; at != phrasing_keys_.end() && (*at).key == probe; ++at) {
        const PhrasingRow &row = phrasing_[(*at).row];
        const std::size_t section = section_at(row.means);
        if (section == no_section || section < found.first || section > found.last)
            continue;
        const std::string mark = std::to_string(section) + '\t' + row.via;
        if (std::find(seen.begin(), seen.end(), mark) != seen.end())
            continue;
        seen.push_back(mark);
        hits.push_back(SearchHit{section, title_block, 0U,
                                 "“" + row.say + "” is spoken of here (" + row.via + ")"});
    }
}

SearchOutcome ReferenceIndex::find(const SearchRequest &request) const {
    SearchFound found{};
    found.first = 0U;
    found.last = sections_.empty() ? 0U : sections_.size() - 1U;
    if (sections_.empty())
        return SearchOutcome::refused(SearchRefusal{"the book has no sections", {}});
    if (!request.scope.empty()) {
        const std::size_t scope = resolve(request.scope);
        if (scope == no_section)
            return SearchOutcome::refused(SearchRefusal{"no such scope: " + request.scope, suggest(request.scope)});
        found.scoped = true;
        found.first = scope;
        found.last = sections_[scope].end;
    }
    if (!request.group.empty() &&
        std::find(group_ids.begin(), group_ids.end(), std::string_view(request.group)) == group_ids.end())
        return SearchOutcome::refused(SearchRefusal{"no such group: " + request.group, {}});
    if (!request.cursor.empty()) {
        const std::size_t colon = request.cursor.find(':');
        if (colon == std::string::npos || std::string_view(request.cursor).substr(0U, colon) != generation_)
            return SearchOutcome::refused(SearchRefusal{"that cursor belongs to other content; search again", {}});
        const std::string_view digits = std::string_view(request.cursor).substr(colon + 1U);
        bool valid = !digits.empty() && digits.size() <= maximum_cursor_digits;
        std::size_t start = 0U;
        for (const char c : digits) {
            if (!is_digit(c)) {
                valid = false;
                break;
            }
            start = start * 10U + static_cast<std::size_t>(c - '0');
        }
        if (!valid)
            return SearchOutcome::refused(SearchRefusal{"that cursor is not one this reference gave", {}});
        found.cursor_start = start;
    }
    const std::string_view raw = trim(request.query);
    found.query = std::string(raw);
    std::vector<Token> tokens;
    tokenize(raw, tokens);
    std::vector<std::string> words;
    words.reserve(tokens.size());
    for (const Token &token : tokens)
        words.push_back(token.piece);
    if (words.empty())
        return SearchOutcome::refused(SearchRefusal{"nothing to search for", {}});
    // An address goes to its place and is not searched.
    const std::size_t addressed = section_at(raw);
    if (addressed != no_section && addressed >= found.first && addressed <= found.last) {
        found.groups[static_cast<std::size_t>(SearchGroup::address)].push_back(
            SearchHit{addressed, title_block, 0U, "address"});
        return SearchOutcome::found(std::move(found));
    }
    find_names(words, raw, found);
    if (request.names_only)
        return SearchOutcome::found(std::move(found));
    std::vector<Term> terms;
    terms.reserve(words.size());
    for (const std::string &word : words) {
        Term term{};
        term.word = word;
        if (words_for(word) != nullptr) {
            const std::string other =
                word.ends_with('s') ? word.substr(0U, word.size() - 1U) : word + "s";
            term.alternatives.push_back(word);
            if (word.size() >= 4U && words_for(other) != nullptr) {
                term.alternatives.push_back(other);
                found.notes.push_back(word + " also read as " + other);
            }
        } else {
            term.missing = true;
            if (word.size() >= 4U)
                term.alternatives = near(word, false);
            std::string note = word + " is not in the text";
            if (!term.alternatives.empty()) {
                std::vector<std::string> named;
                for (std::size_t k = 0U; k < term.alternatives.size() && k < near_words_named; ++k)
                    named.push_back(term.alternatives[k]);
                note += "; near: " + join(named, ", ");
            }
            found.notes.push_back(std::move(note));
        }
        terms.push_back(std::move(term));
    }
    find_words(terms, words.size(), found);
    find_phrasing(words, found);
    return SearchOutcome::found(std::move(found));
}

Reply ReferenceIndex::search(const SearchRequest &request) const {
    const SearchOutcome outcome = find(request);
    const SearchRefusal *refusal = outcome.refusal();
    if (refusal != nullptr)
        return fail((*refusal).message, (*refusal).suggestions);
    const SearchFound &found = *outcome.found_result();
    std::vector<ReplyRow> rows;
    rows.push_back(row_of({"query", found.query,
                           "scope " + (found.scoped ? sections_[found.first].address : std::string("everything"))}));
    const std::size_t limit = std::clamp<std::size_t>(request.limit, 1U, maximum_limit);
    std::vector<std::string> counts;
    for (std::size_t g = 0U; g < search_group_count; ++g) {
        const std::vector<SearchHit> &items = found.groups[g];
        if (!items.empty())
            counts.push_back(std::string(group_ids[g]) + " " + std::to_string(items.size()));
        if (!request.group.empty() && request.group != group_ids[g])
            continue;
        if (items.empty())
            continue;
        const std::size_t start = (!request.cursor.empty() && request.group == group_ids[g]) ? found.cursor_start : 0U;
        rows.push_back(row_of({"group", group_ids[g], group_labels[g], std::to_string(items.size())}));
        for (std::size_t k = start; k < items.size() && k < start + limit; ++k) {
            const SearchHit &hit = items[k];
            rows.push_back(row_of({"hit", sections_[hit.section].address, sections_[hit.section].title,
                                   crumb(hit.section), snippet(hit), hit.why}));
        }
        if (start + limit < items.size())
            rows.push_back(row_of({"more", group_ids[g], generation_ + ":" + std::to_string(start + limit),
                                   std::to_string(items.size() - start - limit)}));
    }
    for (const std::string &note : found.notes)
        rows.push_back(row_of({"note", note}));
    rows.push_back(row_of({"searched", std::to_string(found.last - found.first + 1U) + " sections",
                           counts.empty() ? std::string("nothing found") : join(counts, ", "), "complete"}));
    return done("search", std::move(rows));
}

} // namespace pocket_reference
