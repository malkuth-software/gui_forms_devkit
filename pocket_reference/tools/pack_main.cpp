// SPDX-License-Identifier: MIT
// pocket-reference-pack: codes the reference text and its figures into the
// pack the viewer reads.
// Usage: pocket-reference-pack <reference.txt> <figures.txt> <reference.pack>
//
// The pack, its words little-endian 32-bit: "PRPK", the format (3), the
// text's length and the code's length, the text's SHA-256, the code
// (pack_coder/lz_coder.hpp); then the figures: their section's length, its
// SHA-256, and the section.
//
// The section is the drawings' base, the images, then the names. The base
// (pack_coder/lz_coder.hpp, LzBase) is every glyph outline the drawings use,
// once: its text's length, its code's length and its code; every drawing is
// coded after it, so a glyph repeated across the diagrams is coded once
// (both lengths 0 when there are no drawings). The images: a count, then for
// each its kind (figure_png 1, figure_drawing 2), its density (1 or 2 for a
// PNG; 0 for a drawing, which is drawn at any scale), its length as the
// viewer uses it, the length stored and the bytes stored. A PNG is stored as
// it is (compressed already); a drawing is an outlined SVG (its text already
// glyph paths, tools/svg_outline.py), stored as its own LZ code after the
// base, so a page decodes only the drawings it shows. Identical images are stored once. The
// names: a count, then for each a figure id's length, the id and the index
// of its image; a figure has one name per density it is held at.
//
// figures.txt is pocket-reference-figures' listing: id, tab, density (1, 2
// or "svg"), tab, the file beside the listing.
#include "../pack_coder/lz_coder.hpp"
#include "../pack_coder/sha256.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

constexpr std::uint32_t pack_format = 3U;
constexpr std::uint32_t figure_png = 1U;
constexpr std::uint32_t figure_drawing = 2U;

void append_word(std::vector<std::uint8_t> &out, std::uint32_t value) {
    for (int shift = 0; shift < 32; shift += 8)
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
}

bool read_file(const std::filesystem::path &path, std::vector<std::uint8_t> &bytes) {
    std::ifstream input(path, std::ios::binary);
    if (!input)
        return false;
    bytes.assign(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
    return true;
}

// One image of the section, as stored.
struct StoredImage final {
    std::uint32_t kind{};
    std::uint32_t density{};
    std::uint32_t length{};
    std::vector<std::uint8_t> stored;
};

// One name of the section.
struct FigureName final {
    std::string id;
    std::uint32_t image{};
};

bool same_image(const StoredImage &left, const StoredImage &right) {
    return left.kind == right.kind && left.density == right.density && left.length == right.length &&
           left.stored == right.stored;
}

// The image `made`'s index among `images`, adding it unless an identical one
// is there (several controls share one specimen).
std::uint32_t image_index(std::vector<StoredImage> &images, StoredImage made) {
    for (std::size_t index = 0U; index < images.size(); ++index) {
        if (same_image(images[index], made))
            return static_cast<std::uint32_t>(index);
    }
    images.push_back(std::move(made));
    return static_cast<std::uint32_t>(images.size() - 1U);
}

// One line of the listing, its file read.
struct ListedFigure final {
    std::string id;
    bool drawing{};
    std::uint32_t density{};
    std::string file;
    std::vector<std::uint8_t> bytes;
};

// The glyph outlines svg_outline.py writes, each `<path transform="matrix(...)"
// d="<glyph>"/>`: every distinct glyph's path data of the drawings, in first
// use, each as `<path d="..."/>` on a line of its own. The drawings repeat
// these, so coded after them each glyph costs a reference.
std::vector<std::uint8_t> glyph_base(const std::vector<ListedFigure> &figures) {
    constexpr std::string_view glyph_open = "<path transform=\"matrix(";
    constexpr std::string_view data_open = "\" d=\"";
    std::vector<std::string_view> glyphs;
    for (const ListedFigure &figure : figures) {
        if (!figure.drawing)
            continue;
        const std::string_view svg(reinterpret_cast<const char *>(figure.bytes.data()), figure.bytes.size());
        std::size_t at = svg.find(glyph_open);
        while (at != std::string_view::npos) {
            const std::size_t data = svg.find(data_open, at + glyph_open.size());
            if (data == std::string_view::npos)
                break;
            const std::size_t begin = data + data_open.size();
            const std::size_t end = svg.find('"', begin);
            if (end == std::string_view::npos)
                break;
            const std::string_view glyph = svg.substr(begin, end - begin);
            if (std::find(glyphs.begin(), glyphs.end(), glyph) == glyphs.end())
                glyphs.push_back(glyph);
            at = svg.find(glyph_open, end);
        }
    }
    std::string base;
    for (const std::string_view glyph : glyphs) {
        base += "<path d=\"";
        base += glyph;
        base += "\"/>\n";
    }
    return std::vector<std::uint8_t>(base.begin(), base.end());
}

// A listed figure as stored: a PNG as it is, a drawing as its LZ code after
// `base` (or alone when there is none). False, with the reason on stderr,
// when the code does not decode back.
bool stored_image(const ListedFigure &figure, const pl::LzBase *base, StoredImage &made) {
    made.kind = figure.drawing ? figure_drawing : figure_png;
    made.density = figure.drawing ? 0U : figure.density;
    made.length = static_cast<std::uint32_t>(figure.bytes.size());
    if (!figure.drawing) {
        made.stored = figure.bytes;
        return true;
    }
    const std::span<const std::uint8_t> text(figure.bytes.data(), figure.bytes.size());
    std::vector<std::uint8_t> check;
    bool decoded = false;
    if (base != nullptr) {
        pl::lz_encode(text, made.stored, 48, *base);
        decoded = pl::lz_decode(std::span<const std::uint8_t>(made.stored.data(), made.stored.size()), text.size(),
                                check, *base);
    } else {
        pl::lz_encode(text, made.stored, 48);
        decoded = pl::lz_decode(std::span<const std::uint8_t>(made.stored.data(), made.stored.size()), text.size(),
                                check);
    }
    if (!decoded || check != figure.bytes) {
        std::cerr << "pocket-reference-pack: " << figure.file << "'s code does not decode to it\n";
        return false;
    }
    return true;
}

// The figures section from pocket-reference-figures' listing, or false
// with the reason on stderr.
bool figure_section(const std::filesystem::path &listing_path, std::vector<std::uint8_t> &section,
                    std::size_t &shared) {
    std::ifstream listing(listing_path, std::ios::binary);
    if (!listing) {
        std::cerr << "pocket-reference-pack: cannot read " << listing_path.string() << '\n';
        return false;
    }
    std::vector<ListedFigure> listed;
    std::string line;
    while (std::getline(listing, line)) {
        const std::size_t first = line.find('\t');
        const std::size_t second = first == std::string::npos ? first : line.find('\t', first + 1U);
        if (second == std::string::npos) {
            std::cerr << "pocket-reference-pack: a figure line without three fields: " << line << '\n';
            return false;
        }
        const std::string id = line.substr(0U, first);
        const std::string density_field = line.substr(first + 1U, second - first - 1U);
        const bool drawing = density_field == "svg";
        std::uint32_t density = 0U;
        if (density_field == "1")
            density = 1U;
        else if (density_field == "2")
            density = 2U;
        else if (!drawing) {
            std::cerr << "pocket-reference-pack: a figure density that is not 1, 2 or svg: " << line << '\n';
            return false;
        }
        ListedFigure figure;
        figure.id = id;
        figure.drawing = drawing;
        figure.density = density;
        figure.file = (listing_path.parent_path() / line.substr(second + 1U)).string();
        if (!read_file(figure.file, figure.bytes)) {
            std::cerr << "pocket-reference-pack: cannot read " << figure.file << '\n';
            return false;
        }
        listed.push_back(std::move(figure));
    }
    const std::vector<std::uint8_t> base_text = glyph_base(listed);
    std::vector<std::uint8_t> base_code;
    pl::LzBase base;
    if (!base_text.empty()) {
        pl::lz_encode_base(std::span<const std::uint8_t>(base_text.data(), base_text.size()), base_code, 48, base);
        pl::LzBase check;
        if (!pl::lz_decode_base(std::span<const std::uint8_t>(base_code.data(), base_code.size()), base_text.size(),
                                check) ||
            !std::equal(check.text().begin(), check.text().end(), base_text.begin(), base_text.end())) {
            std::cerr << "pocket-reference-pack: the drawings' base does not decode to itself\n";
            return false;
        }
    }
    std::vector<StoredImage> images;
    std::vector<FigureName> names;
    for (const ListedFigure &figure : listed) {
        StoredImage made;
        if (!stored_image(figure, base_text.empty() ? nullptr : &base, made))
            return false;
        const std::size_t before = images.size();
        const std::uint32_t index = image_index(images, std::move(made));
        if (images.size() == before)
            ++shared;
        names.push_back(FigureName{figure.id, index});
    }
    section.clear();
    append_word(section, static_cast<std::uint32_t>(base_text.size()));
    append_word(section, static_cast<std::uint32_t>(base_code.size()));
    section.insert(section.end(), base_code.begin(), base_code.end());
    append_word(section, static_cast<std::uint32_t>(images.size()));
    for (const StoredImage &image : images) {
        append_word(section, image.kind);
        append_word(section, image.density);
        append_word(section, image.length);
        append_word(section, static_cast<std::uint32_t>(image.stored.size()));
        section.insert(section.end(), image.stored.begin(), image.stored.end());
    }
    append_word(section, static_cast<std::uint32_t>(names.size()));
    for (const FigureName &name : names) {
        append_word(section, static_cast<std::uint32_t>(name.id.size()));
        section.insert(section.end(), name.id.begin(), name.id.end());
        append_word(section, name.image);
    }
    return true;
}

} // namespace

int main(int argc, char **argv) {
    if (argc != 4) {
        std::cerr << "usage: pocket-reference-pack <reference.txt> <figures.txt> <reference.pack>\n";
        return 2;
    }
    std::ifstream input(argv[1], std::ios::binary);
    if (!input) {
        std::cerr << "pocket-reference-pack: cannot read " << argv[1] << '\n';
        return 1;
    }
    const std::vector<std::uint8_t> text{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
    std::vector<std::uint8_t> code;
    pl::lz_encode(std::span<const std::uint8_t>(text.data(), text.size()), code, 48);
    std::vector<std::uint8_t> check;
    if (!pl::lz_decode(std::span<const std::uint8_t>(code.data(), code.size()), text.size(), check) || check != text) {
        std::cerr << "pocket-reference-pack: the code does not decode to the text\n";
        return 1;
    }
    pl::Sha256 hash;
    hash.update(std::span<const std::uint8_t>(text.data(), text.size()));
    const pl::Sha256Digest digest = hash.finish();
    std::vector<std::uint8_t> pack{'P', 'R', 'P', 'K'};
    append_word(pack, pack_format);
    append_word(pack, static_cast<std::uint32_t>(text.size()));
    append_word(pack, static_cast<std::uint32_t>(code.size()));
    pack.insert(pack.end(), digest.begin(), digest.end());
    pack.insert(pack.end(), code.begin(), code.end());
    std::vector<std::uint8_t> figures;
    std::size_t shared = 0U;
    if (!figure_section(argv[2], figures, shared))
        return 1;
    pl::Sha256 figures_hash;
    figures_hash.update(std::span<const std::uint8_t>(figures.data(), figures.size()));
    const pl::Sha256Digest figures_digest = figures_hash.finish();
    append_word(pack, static_cast<std::uint32_t>(figures.size()));
    pack.insert(pack.end(), figures_digest.begin(), figures_digest.end());
    pack.insert(pack.end(), figures.begin(), figures.end());
    std::ofstream output(argv[3], std::ios::binary | std::ios::trunc);
    output.write(reinterpret_cast<const char *>(pack.data()), static_cast<std::streamsize>(pack.size()));
    if (!output) {
        std::cerr << "pocket-reference-pack: cannot write " << argv[3] << '\n';
        return 1;
    }
    std::cout << argv[3] << ": " << text.size() << " bytes of text and " << figures.size() << " of figures in "
              << pack.size() << " (" << shared << " figure images shared with another)\n";
    return 0;
}
