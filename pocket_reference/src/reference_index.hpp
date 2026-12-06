// SPDX-License-Identifier: MIT
#pragma once
// ReferenceIndex: the book's address space and search engine, and the four
// calls an agent makes on it (outline, read, search, symbol). Built once when
// the book is opened, from the book's address table, phrasing table and
// pages; never changed after, so it may be read from any thread.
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
//   paragraph.
//
// The search (REFERENCE_SYNTHESIS.md, "Search") has no relevance number.
// Names: the folded title of every section and the qualified and last names
// of every symbol, sorted, matched exactly, from the first letter, or one
// letter away. Words: an index from each folded word to the sections that
// hold it; which block holds all the words, the phrase and the snippet are
// then decided by reading those sections' own text. A word and its plural
// are read as one word; a word the text never uses is offered its one-letter
// neighbours. One-letter slips are a scan of the sorted names or words with a
// length filter and a linear check, no index. The phrasing table leads from
// the words people bring to where GUI.Forms speaks of them. Results come in
// labelled groups in document order, each hit saying why it is there, and a
// reply says what was searched, the count of each group and that it is
// complete.
//
// Folding is ASCII only (A-Z to a-z) and a word is a run of ASCII letters and
// digits, as the oracle's; one-letter slips count bytes; snippets and cuts
// count code points.
#include "reference_document.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace pocket_reference {

// One row of a reply: its kind, then its fields.
using ReplyRow = std::vector<std::string>;

// A reply of the agent calls: the first row `generation <version>+<commit>`,
// the last `ok <call>` or `error <message>`.
struct Reply final {
    std::vector<ReplyRow> rows;
};

[[nodiscard]] bool reply_succeeded(const Reply &reply) noexcept;
// The rows as text: fields joined by tabs, rows by newlines, every control
// byte inside a field (tab and newline among them) a space, so no text of the
// book can begin a row or forge a line of the protocol it travels in.
[[nodiscard]] std::string reply_text(const Reply &reply);
// The same rows as one JSON object, {"rows":[["generation","..."],...]}.
[[nodiscard]] std::string reply_json(const Reply &reply);

// The groups of a search's results, in the order a reply gives them.
enum class SearchGroup : std::uint8_t {
    address,
    name,
    name_begins,
    name_near,
    title,
    phrase,
    paragraph,
    section,
    phrasing,
};
inline constexpr std::size_t search_group_count = 9U;
// A group's id ("name-begins") and label ("name begins with it").
[[nodiscard]] std::string_view search_group_id(SearchGroup group) noexcept;
[[nodiscard]] std::string_view search_group_label(SearchGroup group) noexcept;

inline constexpr std::size_t no_section = static_cast<std::size_t>(-1);
// A hit's block when it was found in the section's title.
inline constexpr std::ptrdiff_t title_block = -1;

// One hit: its section, the block it was found in (title_block for the
// section's title), the word position its snippet starts from, and why it is
// there.
struct SearchHit final {
    std::size_t section{};
    std::ptrdiff_t block{title_block};
    std::size_t position{};
    std::string why;
};

inline constexpr std::size_t default_search_limit = 5U;

// What to search for. Empty scope, group and cursor mean none. A cursor is
// one a reply's `more` row gave; `names_only` (the window's as-you-type
// list) leaves out every group after the names.
struct SearchRequest final {
    std::string query;
    std::string scope;
    std::string group;
    std::string cursor;
    std::size_t limit{default_search_limit};
    bool names_only{};
};

// A search that ran: the query as searched, the sections it covered (first
// to last), every group's hits, the notes (a word read with its plural, a
// word not in the text) and where the cursor's group starts.
struct SearchFound final {
    std::string query;
    bool scoped{};
    std::size_t first{};
    std::size_t last{};
    std::array<std::vector<SearchHit>, search_group_count> groups;
    std::vector<std::string> notes;
    std::size_t cursor_start{};
};

// A search that was refused: why, and the addresses it might have meant.
struct SearchRefusal final {
    std::string message;
    std::vector<std::string> suggestions;
};

class SearchOutcome final {
  public:
    [[nodiscard]] static SearchOutcome found(SearchFound result);
    [[nodiscard]] static SearchOutcome refused(SearchRefusal refusal);
    [[nodiscard]] const SearchFound *found_result() const noexcept;
    [[nodiscard]] const SearchRefusal *refusal() const noexcept;

  private:
    explicit SearchOutcome(std::variant<SearchFound, SearchRefusal> state) : state_(std::move(state)) {}
    std::variant<SearchFound, SearchRefusal> state_;
};

// Where a section is shown: its page, and the anchor in it ("" for the
// page's top).
struct Place final {
    std::string page;
    std::string anchor;
};

class ReferenceIndex final {
  public:
    // The index of `book`. Copies what it reads; keeps no reference to the
    // book. Its storage is sized by the book, which the pack bounds.
    [[nodiscard]] static ReferenceIndex build(const Book &book);

    // The content's generation, "<version>+<commit>": every reply names it,
    // and a cursor of another generation is refused.
    [[nodiscard]] const std::string &generation() const noexcept { return generation_; }
    [[nodiscard]] std::size_t section_count() const noexcept { return sections_.size(); }

    // The section `address` names exactly; no_section when none does.
    [[nodiscard]] std::size_t section_at(std::string_view address) const noexcept;
    // The section `address` names: exactly, or a name only one section has.
    [[nodiscard]] std::size_t resolve(std::string_view address) const;
    [[nodiscard]] Place place(std::size_t section) const;
    [[nodiscard]] const std::string &address(std::size_t section) const { return sections_[section].address; }
    [[nodiscard]] const std::string &title(std::size_t section) const { return sections_[section].title; }
    // The titles from the book's top down to the section, the top left out.
    [[nodiscard]] std::string crumb(std::size_t section) const;
    // The text around a hit, at most snippet_width code points.
    [[nodiscard]] std::string snippet(const SearchHit &hit) const;

    // The four calls. Each reply's rows are the oracle's.
    [[nodiscard]] Reply outline(std::string_view address, std::int64_t depth) const;
    [[nodiscard]] Reply read(std::string_view address, std::int64_t offset, std::int64_t budget, bool deep) const;
    [[nodiscard]] Reply search(const SearchRequest &request) const;
    [[nodiscard]] Reply symbol(std::string_view name) const;
    // A refusal that is not a search's: the generation and `error message`.
    [[nodiscard]] Reply refuse(std::string message) const;

    // The search the window shows and search() puts in rows.
    [[nodiscard]] SearchOutcome find(const SearchRequest &request) const;

  private:
    // The kinds of block the index keeps, named as replies name them.
    enum class TextKind : std::uint8_t {
        para,
        item,
        row,
        code,
        sig,
        member,
        note,
        figure,
    };
    // A block's text is text_[begin, begin + length); `name` is a list item's
    // level, a note's kind, a figure's target or a member's name.
    struct IndexedBlock final {
        TextKind kind{TextKind::para};
        std::string name;
        std::size_t begin{};
        std::size_t length{};
    };
    struct IndexedSection final {
        std::size_t depth{};
        std::size_t parent{no_section};
        // The last section of its subtree.
        std::size_t end{};
        std::string address;
        std::string page;
        std::string anchor;
        std::string kind;
        std::string title;
        std::string symbol;
        std::size_t first_block{};
        std::size_t block_count{};
    };
    // A folded name or word and the sections that hold it, ascending.
    struct Postings final {
        std::string key;
        std::vector<std::uint32_t> sections;
    };
    struct AddressEntry final {
        std::string address;
        std::size_t section{};
    };
    struct PhrasingKey final {
        std::string key;
        std::size_t row{};
    };
    // One query word and what it is read as: itself, with its plural, or
    // its one-letter neighbours (`missing`).
    struct Term final {
        std::string word;
        std::vector<std::string> alternatives;
        bool missing{};
    };

    [[nodiscard]] std::string_view block_text(std::size_t block) const;
    [[nodiscard]] std::string_view text_of(std::size_t section, std::ptrdiff_t block) const;
    [[nodiscard]] static std::string_view kind_name(TextKind kind) noexcept;
    [[nodiscard]] const Postings *names_for(std::string_view key) const noexcept;
    [[nodiscard]] const Postings *words_for(std::string_view key) const noexcept;
    // The keys one letter away from `typed` among the sorted names or
    // words, in their order.
    [[nodiscard]] std::vector<std::string> near(std::string_view typed, bool names) const;
    [[nodiscard]] std::vector<std::string> suggest(std::string_view text) const;
    [[nodiscard]] std::vector<std::size_t> children(std::size_t section) const;
    [[nodiscard]] std::size_t subtree_bytes(std::size_t section) const noexcept;
    void lines_of(std::size_t section, std::vector<ReplyRow> &lines) const;
    void find_names(const std::vector<std::string> &words, std::string_view raw, SearchFound &found) const;
    void find_words(const std::vector<Term> &terms, std::size_t word_count, SearchFound &found) const;
    void find_phrasing(const std::vector<std::string> &words, SearchFound &found) const;
    [[nodiscard]] Reply done(std::string_view call, std::vector<ReplyRow> rows) const;
    [[nodiscard]] Reply fail(std::string message, const std::vector<std::string> &suggestions) const;

    std::string generation_;
    std::vector<IndexedSection> sections_;
    std::vector<IndexedBlock> blocks_;
    // Every block's text, end to end.
    std::string text_;
    // prefix_bytes_[k] is the text bytes of sections before k, so a
    // subtree's is a difference.
    std::vector<std::size_t> prefix_bytes_;
    std::vector<AddressEntry> addresses_;
    std::vector<Postings> names_;
    std::vector<Postings> words_;
    std::vector<PhrasingRow> phrasing_;
    std::vector<PhrasingKey> phrasing_keys_;
};

} // namespace pocket_reference
