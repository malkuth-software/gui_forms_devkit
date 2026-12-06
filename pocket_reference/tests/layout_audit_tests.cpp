// SPDX-License-Identifier: MIT
// Pocket Reference under the devkit's layout audit (harness/layout_audit):
// every page of the fixture book, shown in the reference page as the window
// shows it, is scrolled, hovered and resized, and no control's layout may run
// while its inputs are unchanged (GUI.Forms docs/user/retained-layout.md).
// A headless window measured by fixed per-character advances; no pack, no
// host.
#include "reference_document.hpp"
#include "reference_page.hpp"

#include "../../harness/layout_audit/layout_audit.hpp"

#include <gui_forms/typography/types/typography_types.hpp>
#include <gui_forms/window/window.hpp>

#include <cstddef>
#include <cstdlib>
#include <exception>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#ifndef POCKET_REFERENCE_FIXTURES
#error "POCKET_REFERENCE_FIXTURES names the folder of the fixture book"
#endif

namespace {

namespace gf = gui_forms;
using pocket_reference::Book;
using pocket_reference::ReferencePage;

// Prose and code at fixed advances per character, exact.
class FixedText final : public gf::TextMetricsProvider {
  public:
    gf::ResolvedTextLayout resolve_text_layout_utf8(std::string_view text, gf::FontSpec font) override {
        const bool code = font.role == gf::FontRole::monospace;
        gf::ResolvedTextLayout result;
        result.effective_font = font;
        result.primary_family = code ? "Cousine" : "Carlito";
        std::size_t characters = 0U;
        for (const char byte : text) {
            if ((static_cast<unsigned char>(byte) & 0xC0U) != 0x80U)
                ++characters;
        }
        result.ascent = font.size * 0.9;
        result.descent = font.size * 0.25;
        result.logical_size = {static_cast<double>(characters) * font.size * (code ? 0.6 : 0.5),
                               result.ascent + result.descent};
        result.status = gf::TextResolutionStatus::exact;
        result.runs.push_back({0U, text.size(), result.primary_family, font.weight, font.italic, false});
        return result;
    }
};

std::string read_file(const std::string &path) {
    std::ifstream file(path, std::ios::binary);
    if (!file)
        throw std::runtime_error("cannot read " + path);
    return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

// The book's pages, each shown in the one reference page.
class BookPages final : public devkit::layout_audit::Pages {
  public:
    BookPages(const Book &book, ReferencePage &page) : book_(book), page_(page) {}
    [[nodiscard]] std::size_t count() const override { return book_.page_order().size(); }
    [[nodiscard]] std::string name(std::size_t index) const override { return book_.page_order()[index]; }
    void show(std::size_t index) override { page_.set_page(book_.page(book_.page_order()[index])); }

  private:
    const Book &book_;
    ReferencePage &page_;
};

} // namespace

int main() {
    try {
        const std::string fixtures = POCKET_REFERENCE_FIXTURES;
        const Book book = Book::from_text(read_file(fixtures + "/reference_fixture.txt"));
        FixedText text;
        const std::shared_ptr<ReferencePage> page = gf::make_control<ReferencePage>(gf::StableId("page"));
        gf::Window window(page, gf::Size{640.0, 420.0});
        window.set_text_metrics_provider(&text);
        window.perform_layout();
        BookPages pages(book, *page);
        const std::vector<devkit::layout_audit::Finding> findings = devkit::layout_audit::audit(window, pages);
        for (const devkit::layout_audit::Finding &finding : findings)
            std::cerr << "pocket-reference-layout-audit: " << devkit::layout_audit::describe(finding) << '\n';
        if (!findings.empty() || pages.count() == 0U) {
            std::cerr << "pocket-reference-layout-audit: fail\n";
            return EXIT_FAILURE;
        }
        std::cout << "pocket-reference-layout-audit: pass (" << pages.count() << " pages)\n";
        return EXIT_SUCCESS;
    } catch (const std::exception &error) {
        std::cerr << "pocket-reference-layout-audit: fail: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
