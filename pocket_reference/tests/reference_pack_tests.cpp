// SPDX-License-Identifier: MIT
// The built pack's figures (tools/pack_main.cpp, format 3), the class of
// figure fault: a book figure shipped as something the viewer cannot draw,
// or shipped as pixels when it could be a drawing. Over the reference.pack
// this build made from the docs:
//
// - every drawing figure decodes, reads with GUI.Forms' vector reader
//   holding no text (its text outlined at pack time, so no font is needed
//   and every platform draws the same pixels), and rasterizes at 1x and 2x
//   of its own size to an image with something painted in it;
// - no book figure (book_figures/<name>.svg) is held as PNGs while its
//   outlined SVG exists beside the page text, unless pocket-reference-figures
//   listed it in raster_figures.txt (text the outliner left);
// - every book figure the page text names is in the pack.
//
// No window, no host.
#include "reference_document.hpp"

#include <gui_forms/resources/vector_drawing/vector_drawing.hpp>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#ifndef POCKET_REFERENCE_PACK
#error "POCKET_REFERENCE_PACK names the built reference.pack"
#endif
#ifndef POCKET_REFERENCE_TEXT
#error "POCKET_REFERENCE_TEXT names the built reference.txt (book_figures/ is beside it)"
#endif
#ifndef POCKET_REFERENCE_FIGURES
#error "POCKET_REFERENCE_FIGURES names pocket-reference-figures' output folder"
#endif

namespace {

namespace gf = gui_forms;
using pocket_reference::Book;
using pocket_reference::FigureImage;

std::size_t failures = 0U;

void check(bool condition, const std::string &message) {
    if (condition)
        return;
    std::cerr << "reference_pack_tests: " << message << '\n';
    ++failures;
}

constexpr std::string_view book_prefix = "book_figures/";

bool book_figure(std::string_view id) { return id.starts_with(book_prefix) && id.ends_with(".svg"); }

// The lines of a listing file, each once.
std::set<std::string> lines_of(const std::filesystem::path &path) {
    std::set<std::string> lines;
    std::ifstream file(path, std::ios::binary);
    std::string line;
    while (std::getline(file, line)) {
        if (!line.empty())
            lines.insert(line);
    }
    return lines;
}

// The book figures the page text names on its image lines.
std::set<std::string> named_book_figures(const std::filesystem::path &text) {
    std::set<std::string> named;
    std::ifstream file(text, std::ios::binary);
    std::string line;
    while (std::getline(file, line)) {
        if (!line.starts_with("image\t"))
            continue;
        const std::size_t end = line.find('\t', 6U);
        const std::string target = line.substr(6U, end == std::string::npos ? std::string::npos : end - 6U);
        if (book_figure(target))
            named.insert(target);
    }
    return named;
}

// Whether `drawing` rasterizes at `scale` of its own size to pixels with
// something painted (a byte of alpha above zero).
bool paints_at(const gf::VectorDrawing &drawing, double scale) {
    const gf::Size size = drawing.intrinsic_size();
    const long width = std::lround(size.width * scale);
    const long height = std::lround(size.height * scale);
    if (width <= 0L || height <= 0L || width > static_cast<long>(gf::maximum_vector_raster_side) ||
        height > static_cast<long>(gf::maximum_vector_raster_side))
        return false;
    const std::uint32_t pixel_width = static_cast<std::uint32_t>(width);
    const std::uint32_t pixel_height = static_cast<std::uint32_t>(height);
    std::vector<std::byte> pixels(static_cast<std::size_t>(pixel_width) * pixel_height * 4U);
    if (!drawing.rasterize(pixel_width, pixel_height, gf::VectorColours{}, std::span<std::byte>(pixels)))
        return false;
    for (std::size_t alpha = 3U; alpha < pixels.size(); alpha += 4U) {
        if (pixels[alpha] != std::byte{0})
            return true;
    }
    return false;
}

void drawings_draw(const Book &book) {
    std::size_t drawings = 0U;
    for (const FigureImage &figure : book.figures()) {
        if (!figure.drawing())
            continue;
        ++drawings;
        const std::string svg = pocket_reference::figure_svg(figure);
        check(!svg.empty(), figure.id + ": its drawing does not decode");
        if (svg.empty())
            continue;
        const gf::VectorReadResult read =
            gf::VectorDrawing::read(std::as_bytes(std::span<const char>(svg.data(), svg.size())));
        check(read.drawing != nullptr, figure.id + ": the vector reader refuses it: " + read.error);
        if (read.drawing == nullptr)
            continue;
        check(!(*read.drawing).has_text(), figure.id + ": it still holds text, which would need a font");
        check(paints_at(*read.drawing, 1.0), figure.id + ": nothing painted at 1x");
        check(paints_at(*read.drawing, 2.0), figure.id + ": nothing painted at 2x");
    }
    check(drawings > 0U, "the pack holds no drawing figure");
}

void book_figures_are_drawings(const Book &book) {
    const std::filesystem::path text(POCKET_REFERENCE_TEXT);
    const std::filesystem::path beside = text.parent_path();
    const std::set<std::string> rasters = lines_of(std::filesystem::path(POCKET_REFERENCE_FIGURES) / "raster_figures.txt");
    std::set<std::string> held;
    for (const FigureImage &figure : book.figures()) {
        held.insert(figure.id);
        if (figure.drawing() || !book_figure(figure.id))
            continue;
        const bool source = std::filesystem::is_regular_file(beside / figure.id);
        check(!source || rasters.contains(figure.id),
              figure.id + ": held as a PNG while its outlined SVG exists and is not a listed raster figure");
    }
    for (const std::string &named : named_book_figures(text))
        check(held.contains(named), named + ": the page text names it and the pack lacks it");
}

} // namespace

int main() {
    try {
        const Book book = Book::open(std::filesystem::path(POCKET_REFERENCE_PACK));
        drawings_draw(book);
        book_figures_are_drawings(book);
    } catch (const std::exception &error) {
        std::cerr << "reference_pack_tests: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
    if (failures > 0U) {
        std::cerr << "reference_pack_tests: " << failures << " failed\n";
        return EXIT_FAILURE;
    }
    std::cout << "reference_pack_tests: passed\n";
    return EXIT_SUCCESS;
}
