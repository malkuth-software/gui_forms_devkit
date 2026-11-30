// The code-zoom font sandbox (owner, 2026-11-28; views/code_zoom/
// font_sandbox.hpp): its Family picker lists every family the SDK bundles
// (the library's registry, bundled_font_families), each family's Face
// picker lists every face, every family finds its licence among the SDK's
// font notices, a change of family changes the text's measured width
// while the zoom stays, and the Sample box puts text of one's own on the
// sheet in the chosen face until it is emptied. The widths are the window's text engine's: the
// window is attached to an off-screen raster, as the hosts attach theirs.

#include "code_sheet.hpp"
#include "font_sandbox.hpp"

#include "gui_forms/capture/offscreen_raster/offscreen_raster.hpp"
#include "gui_forms/controls/text_box.hpp"
#include "gui_forms/typography/font_families/font_families.hpp"
#include "gui_forms/window/window.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

using namespace gui_forms;
using gui_forms::code_zoom::CodeSheet;
using gui_forms::code_zoom::FontSandbox;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

[[nodiscard]] std::size_t family_index(FontFamilyId family) {
    for (std::size_t index = 0U; index < bundled_font_families.size(); ++index) {
        if (bundled_font_families[index].id == family) return index;
    }
    throw std::runtime_error("the registry lacks a family it numbers");
}

void test_pickers_list_every_shipped_face(FontSandbox& sandbox) {
    const ComboBox& families = *sandbox.family_picker();
    require(families.items.read().size() == bundled_font_families.size(),
            "the Family picker lists every bundled family");
    for (std::size_t index = 0U; index < bundled_font_families.size(); ++index) {
        const FontFamilyRecord& record = bundled_font_families[index];
        require(families.items.read()[index] == std::string(record.name),
                "the Family picker names " + std::string(record.name));
        require(sandbox.choose_family(index), "a listed family can be chosen");
        const ComboBox& faces = *sandbox.face_picker();
        require(faces.items.read().size() == record.faces.size(),
                std::string(record.name) + ": the Face picker lists every face");
        for (std::size_t face = 0U; face < record.faces.size(); ++face) {
            require(faces.items.read()[face] == code_zoom::face_label(record.faces[face]),
                    std::string(record.name) + ": a face is listed by its weight and slant");
            require(sandbox.choose_face(face), "a listed face can be chosen");
            const code_zoom::SheetTypeface& shown = (*sandbox.sheet()).typeface();
            require(shown.family == record.id && shown.weight == record.faces[face].weight &&
                        shown.italic == record.faces[face].italic,
                    std::string(record.name) + ": the chosen face is the sheet's");
        }
        const std::string notice = sandbox.notice_text();
        require(notice.find(record.name) != std::string::npos, "the notice names the family");
        require(notice.find("no licence notice") == std::string::npos,
                std::string(record.name) + ": its licence is among the SDK's font notices");
    }
    require(!sandbox.choose_family(bundled_font_families.size()), "a family past the end is refused");
}

void test_switching_changes_the_measured_width(FontSandbox& sandbox) {
    CodeSheet& sheet = *sandbox.sheet();
    // Cousine is fixed pitch at 0.6 em; Tinos' digits are half an em: ten
    // digits at 13 differ by about 13 logical units.
    require(sandbox.choose_family(family_index(cousine_font_family)), "Cousine can be chosen");
    const double zoom = sheet.zoom_model().zoom();
    const double cousine = sheet.measure_sample_width();
    require(sandbox.choose_family(family_index(tinos_font_family)), "Tinos can be chosen");
    const double tinos = sheet.measure_sample_width();
    require(cousine > 0.0 && tinos > 0.0, "the sample measures");
    require(std::fabs(cousine - tinos) > 2.0,
            "switching family changes the measured width (" + std::to_string(cousine) + " and " +
                std::to_string(tinos) + ")");
    require(sheet.zoom_model().zoom() == zoom, "the zoom stays as it was");
    (*sandbox.size_picker()).value = 26.0;
    require(sheet.typeface().size == 26.0, "the size picker sets the face's size");
    const double doubled = sheet.measure_sample_width();
    require(std::fabs(doubled - 2.0 * tinos) < 2.0, "twice the size measures about twice as wide");
}

void test_sample_text_replaces_the_source(FontSandbox& sandbox) {
    CodeSheet& sheet = *sandbox.sheet();
    TextBox& sample = *sandbox.sample_box();
    const std::string source_name(sheet.source_name());
    const std::size_t source_lines = sheet.line_count();
    require(!sandbox.showing_sample() && source_lines > 1U, "the sheet starts on the embedded source");
    const code_zoom::SheetTypeface face = sheet.typeface();
    const double zoom = sheet.zoom_model().zoom();
    sample.text = std::string("Sphinx of black quartz, judge my vow: 0O 1lI");
    require(sandbox.showing_sample(), "typing a sample shows it");
    require(sheet.source_name() == code_zoom::sample_source_name, "the sheet holds the sample");
    require(sheet.line_count() == 1U, "a one-line sample is one line");
    std::string shown{};
    const code_zoom::SheetLine& line = sheet.lines()[0];
    // The first run is the line number; the rest are the sample's text.
    for (std::uint32_t run = line.first_run + 1U; run < line.first_run + line.run_count; ++run) {
        shown.append(sheet.run_text(sheet.runs()[run]));
    }
    require(shown.find("Sphinx") != std::string::npos && shown.find("1lI") != std::string::npos,
            "the sheet's runs are the sample's text");
    require(sheet.typeface().family == face.family && sheet.typeface().size == face.size,
            "the sample keeps the chosen face");
    require(sheet.zoom_model().zoom() == zoom, "the sample keeps the zoom");
    require(sandbox.choose_family(family_index(tinos_font_family)), "a family can be chosen over the sample");
    require(sandbox.showing_sample() && sheet.source_name() == code_zoom::sample_source_name,
            "choosing a family keeps the sample");
    sample.text = std::string();
    require(!sandbox.showing_sample(), "emptying the box leaves the sample");
    require(sheet.source_name() == source_name && sheet.line_count() == source_lines,
            "emptying the box gives the sheet the source back");
}

void test_sandbox() {
    std::unique_ptr<Window> window = code_zoom::make_code_zoom_sandbox();
    const std::shared_ptr<FontSandbox> sandbox = code_zoom::find_font_sandbox(*window);
    require(sandbox != nullptr, "the window holds the sandbox");
    require(!code_zoom::shipped_font_notices().empty(), "the SDK's font notices are embedded");
    OffscreenRasterCreateResult made = OffscreenRaster::create();
    std::unique_ptr<OffscreenRaster> raster = made.take_raster();
    require(raster != nullptr, "cannot make the off-screen raster");
    {
        OffscreenAttachment attached(*raster, *window);
        (*window).perform_layout();
        test_pickers_list_every_shipped_face(*sandbox);
        test_switching_changes_the_measured_width(*sandbox);
        test_sample_text_replaces_the_source(*sandbox);
    }
    window.reset();
    raster.reset();
}

} // namespace

int main() {
    try {
        test_sandbox();
    } catch (const std::exception& error) {
        std::cerr << "gui_forms_code_zoom_font_tests failed: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
    std::cout << "gui_forms_code_zoom_font_tests passed\n";
    return EXIT_SUCCESS;
}
