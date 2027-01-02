// SPDX-License-Identifier: MIT
#pragma once
// Pocket Reference's pages: the book of pages a pack holds, and one page
// parsed into blocks and runs, which the importer writes as a help record
// (src/reference_help.hpp). The markup is written by
// tools/make_reference_text.py, which documents it.
//
// A Book is immutable once made: every member is const and keeps no cache,
// so one book may be read from several threads at once (the agent tools
// read it off the UI thread, src/reference_tools.hpp).
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace pl {
class LzBase;
} // namespace pl

namespace pocket_reference {

// A stretch of text in one style. `link` indexes the page's links, or is
// no_link.
inline constexpr std::size_t no_link = static_cast<std::size_t>(-1);
struct Run final {
    std::string text;
    bool code{};
    bool bold{};
    bool italic{};
    std::size_t link{no_link};
};

enum class BlockKind : std::uint8_t {
    heading1,
    heading2,
    heading3,
    paragraph,
    signature,
    term,
    definition,
    code,
    table_header,
    table_row,
    figure,
    card,
    list_item,
    note,
    image,
};

// One block. `depth` is how many signatures hold it. A signature's or a
// code block's text is in `lines` (a signature has one line); a table row's
// cells and a card's purpose are in `cells`; a card's title is `runs` and
// its page `target`. A list item's `level` is how deep its list nests (0
// outermost); a note's kind (note, tip, warning, quote, ...) and an image's
// file are its `target`, an image's caption its `runs`.
struct Block final {
    BlockKind kind{BlockKind::paragraph};
    std::size_t depth{};
    std::size_t level{};
    std::string anchor;
    std::vector<Run> runs;
    std::vector<std::vector<Run>> cells;
    std::vector<std::string> lines;
    // A card's page, a figure's control id, a note's kind or an image's
    // file.
    std::string target;
};

// A figure from the pack (tools/pack_main.cpp): a PNG at one density (1 or
// 2), or a drawing, held at density 0: its outlined SVG, kept as its LZ code
// (`svg_code`, `svg_length` bytes once decoded, coded after the pack's glyph
// base `svg_base`, which every drawing shares) until a page shows it
// (figure_svg).
struct FigureImage final {
    std::string id;
    std::uint32_t density{};
    std::vector<std::uint8_t> png;
    std::vector<std::uint8_t> svg_code;
    std::size_t svg_length{};
    std::shared_ptr<const pl::LzBase> svg_base;
    [[nodiscard]] bool drawing() const noexcept { return density == 0U; }
};

// The pack format Book::open reads; a pack of any other is refused.
inline constexpr std::uint32_t pack_format = 3U;
// The largest outlined SVG a drawing figure may decode to.
inline constexpr std::size_t maximum_figure_svg_bytes = static_cast<std::size_t>(16) * 1024U * 1024U;

// A drawing figure's outlined SVG, decoded; empty for a PNG figure or a code
// that does not decode.
[[nodiscard]] std::string figure_svg(const FigureImage &figure);

struct Crumb final {
    std::string id;
    std::string label;
};

struct Page final {
    std::string id;
    std::string title;
    std::string source;
    std::vector<Crumb> crumbs;
    std::vector<Block> blocks;
    // Each link's target: a page id, then "#anchor" or nothing.
    std::vector<std::string> links;
};

// A row of the contents: its depth, the page it opens, its label and the
// image key of its icon.
struct ContentsRow final {
    std::size_t depth{};
    std::string id;
    std::string label;
    std::string icon;
};

// A row of the address table (@@addresses): one section of the book, in
// reading order. A page's row has no anchor; `symbol` is the C++ qualified
// name a symbol's section documents, empty for any other section. Its
// parent is the nearest row above it whose depth is one less.
struct AddressRow final {
    std::size_t depth{};
    std::string address;
    std::string page;
    std::string anchor;
    std::string kind;
    std::string title;
    std::string symbol;
};

// A row of the phrasing table (@@phrasing): words people bring, the address
// where GUI.Forms speaks of them, and what says so.
struct PhrasingRow final {
    std::string say;
    std::string means;
    std::string via;
};

// The pages of one pack, held as their markup; a page is parsed when it is
// asked for.
class Book final {
  public:
    // Reads a pack (tools/pack_main.cpp). Throws std::runtime_error, saying
    // why, when the file is missing or damaged.
    [[nodiscard]] static Book open(const std::filesystem::path &pack);
    // Reads markup that is not packed (a test, or a pack's own text).
    [[nodiscard]] static Book from_text(std::string text);
    // The same with the figures a pack would hold beside it.
    [[nodiscard]] static Book from_text(std::string text, std::vector<FigureImage> figures);

    [[nodiscard]] const std::string &version() const noexcept { return version_; }
    [[nodiscard]] const std::string &commit() const noexcept { return commit_; }
    [[nodiscard]] const std::vector<ContentsRow> &contents() const noexcept { return contents_; }
    [[nodiscard]] const std::vector<AddressRow> &addresses() const noexcept { return addresses_; }
    [[nodiscard]] const std::vector<PhrasingRow> &phrasing() const noexcept { return phrasing_; }
    // The page ids in the order the text holds them.
    [[nodiscard]] const std::vector<std::string> &page_order() const noexcept { return page_order_; }
    [[nodiscard]] std::size_t page_count() const noexcept { return entries_.size(); }
    [[nodiscard]] std::size_t text_size() const noexcept { return text_.size(); }
    [[nodiscard]] bool has_page(std::string_view id) const noexcept;
    [[nodiscard]] std::string_view title_of(std::string_view id) const noexcept;
    // The page `id`, parsed; a page saying it is missing when there is none.
    [[nodiscard]] Page page(std::string_view id) const;
    // The figures: each control id's PNG at densities 1 and 2, and each book
    // figure's drawing (or, for one the outliner refused, its PNGs).
    [[nodiscard]] const std::vector<FigureImage> &figures() const noexcept { return figures_; }
    // Moves the figures' images out (make_reference_content keeps the
    // pixels when it lets the book go); figures() is empty after.
    [[nodiscard]] std::vector<FigureImage> release_figures() noexcept { return std::move(figures_); }

  private:
    struct Entry final {
        std::string id;
        std::string title;
        std::size_t begin{};
        std::size_t end{};
    };
    void index();
    [[nodiscard]] const Entry *find(std::string_view id) const noexcept;
    std::string text_;
    std::string version_;
    std::string commit_;
    std::vector<ContentsRow> contents_;
    std::vector<AddressRow> addresses_;
    std::vector<PhrasingRow> phrasing_;
    std::vector<std::string> page_order_;
    std::vector<FigureImage> figures_;
    // Sorted by id.
    std::vector<Entry> entries_;
};

// Parses inline markup into runs, adding link targets to `links`.
void parse_inline(std::string_view text, std::vector<Run> &runs, std::vector<std::string> &links);
// The plain text of runs, without marks.
[[nodiscard]] std::string runs_text(const std::vector<Run> &runs);

} // namespace pocket_reference
