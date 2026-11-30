// The code-zoom font sandbox: see font_sandbox.hpp.

#include "font_sandbox.hpp"

#include "code_zoom.hpp"

#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/event/event/event.hpp"
#include "gui_forms/resources/application_resources/application_resources.hpp"
#include "gui_forms/types/paint_types/paint_types.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace gui_forms::code_zoom {
namespace {

// font_notices.inc (embed_font_notices.cmake) defines font_notices, one
// entry per notice file and an empty entry at the end.
#include "font_notices.inc"

constexpr double bar_padding = 8.0;
constexpr Color bar_background = Color::rgba(36, 39, 46);
constexpr Color bar_ink = Color::rgba(214, 219, 228);

// Sets a flag for its own lifetime, so a fill that throws still clears it.
class FillingScope final {
public:
    explicit FillingScope(bool& flag) noexcept : flag_(flag) { flag_ = true; }
    ~FillingScope() { flag_ = false; }
    FillingScope(const FillingScope&) = delete;
    FillingScope& operator=(const FillingScope&) = delete;

private:
    bool& flag_;
};

[[nodiscard]] std::string without_spaces(std::string_view text) {
    std::string kept{};
    kept.reserve(text.size());
    for (const char letter : text) {
        if (letter != ' ') kept.push_back(letter);
    }
    return kept;
}

[[nodiscard]] std::size_t common_prefix(std::string_view left, std::string_view right) noexcept {
    std::size_t length = 0U;
    while (length < left.size() && length < right.size() && left[length] == right[length]) ++length;
    return length;
}

// The family name's first word's length, in the name without spaces.
[[nodiscard]] std::size_t first_word_length(std::string_view family) noexcept {
    const std::size_t space = family.find(' ');
    const std::size_t length = space == std::string_view::npos ? family.size() : space;
    return length;
}

template <typename Child>
void add_at(Control& parent, const std::shared_ptr<Child>& child, Rect bounds) {
    (*child).set_requested_bounds(bounds);
    parent.add_child(child);
}

[[nodiscard]] std::shared_ptr<Label> bar_label(std::string id, std::string text) {
    std::shared_ptr<Label> made = make_control<Label>(StableId(std::move(id)), std::move(text));
    (*made).fore_color = stxlib::Optional<Color>::of(bar_ink);
    return made;
}

} // namespace

std::vector<FontNotice> shipped_font_notices() {
    std::vector<FontNotice> notices{};
    for (const FontNotice& notice : font_notices) {
        if (notice.name.empty()) continue;
        notices.push_back(notice);
    }
    return notices;
}

stxlib::Optional<FontNotice> notice_for_family(std::string_view family, const std::vector<FontNotice>& notices) {
    const std::string joined = without_spaces(family);
    const std::size_t word = first_word_length(family);
    std::size_t best_length = 0U;
    stxlib::Optional<FontNotice> best = stxlib::Optional<FontNotice>::none();
    for (const FontNotice& notice : notices) {
        const std::size_t shared = common_prefix(joined, notice.name);
        // A whole notice name that begins the family, or at least the
        // family's first word in common.
        const bool whole = shared == notice.name.size();
        if (!whole && shared < word) continue;
        const std::size_t score = whole ? shared + joined.size() : shared;
        if (score > best_length) {
            best_length = score;
            best = stxlib::Optional<FontNotice>::of(notice);
        }
    }
    return best;
}

std::string face_label(const FontFamilyFace& face) {
    std::string label{};
    if (face.weight <= 300U) {
        label = "Light";
    } else if (face.weight < 500U) {
        label = face.italic ? "" : "Regular";
    } else if (face.weight < 650U) {
        label = "Semibold";
    } else {
        label = "Bold";
    }
    if (face.italic) label = label.empty() ? std::string("Italic") : label + " Italic";
    label.append(" · ");
    label.append(std::to_string(face.weight));
    return label;
}

FontSandbox::FontSandbox(StableId stable_id) : Panel(std::move(stable_id)) {}

void FontSandbox::build() {
    notices_ = shipped_font_notices();
    sheet_ = make_control<CodeSheet>(StableId(sheet_id));
    static_cast<void>((*sheet_).load_source(embedded_source_name(), embedded_source_text()));
    (*sheet_).dock = DockStyle::fill;
    bar_ = make_control<Panel>(StableId("code-zoom.fonts"));
    (*bar_).dock = DockStyle::top;
    (*bar_).back_color = stxlib::Optional<Color>::of(bar_background);
    (*bar_).set_requested_bounds(Rect{0.0, 0.0, window_size.width, sandbox_bar_height});
    const double row = 9.0;
    const double second_row = row + 26.0 + 6.0;
    add_at(*bar_, bar_label("code-zoom.fonts.family.caption", "Font"), Rect{bar_padding, row + 4.0, 40.0, 20.0});
    family_ = make_control<ComboBox>(StableId("code-zoom.fonts.family"));
    (*family_).accessible_name = "Font family";
    (*family_).drop_down_style = ComboBoxStyle::drop_down_list;
    add_at(*bar_, family_, Rect{bar_padding + 44.0, row, 190.0, 26.0});
    face_ = make_control<ComboBox>(StableId("code-zoom.fonts.face"));
    (*face_).accessible_name = "Face";
    (*face_).drop_down_style = ComboBoxStyle::drop_down_list;
    add_at(*bar_, face_, Rect{bar_padding + 242.0, row, 170.0, 26.0});
    add_at(*bar_, bar_label("code-zoom.fonts.size.caption", "Size"), Rect{bar_padding + 422.0, row + 4.0, 36.0, 20.0});
    size_ = make_control<NumericUpDown>(StableId("code-zoom.fonts.size"));
    (*size_).accessible_name = "Size at zoom 1";
    (*size_).minimum = minimum_sandbox_size;
    (*size_).maximum = maximum_sandbox_size;
    (*size_).increment = 1.0;
    (*size_).value = base_font_size;
    add_at(*bar_, size_, Rect{bar_padding + 460.0, row, 70.0, 26.0});
    add_at(*bar_, bar_label("code-zoom.fonts.sample.caption", "Sample"), Rect{bar_padding + 542.0, row + 4.0, 56.0, 20.0});
    sample_ = make_control<TextBox>(StableId("code-zoom.fonts.sample"));
    (*sample_).accessible_name = "Sample text";
    (*sample_).placeholder_text = "Type to read your own text; empty shows this file";
    (*sample_).anchor = AnchorStyles::top | AnchorStyles::left | AnchorStyles::right;
    add_at(*bar_, sample_, Rect{bar_padding + 600.0, row, window_size.width - 600.0 - 2.0 * bar_padding, 26.0});
    notice_ = bar_label("code-zoom.fonts.notice", "");
    (*notice_).anchor = AnchorStyles::top | AnchorStyles::left | AnchorStyles::right;
    add_at(*bar_, notice_, Rect{bar_padding, second_row, window_size.width - 2.0 * bar_padding, 22.0});
    // Dock order: the last child added docks first, so the fill goes in
    // first and the bar after it.
    add_child(sheet_);
    add_child(bar_);

    std::vector<std::string> families{};
    families.reserve(bundled_font_families.size());
    for (const FontFamilyRecord& record : bundled_font_families) families.emplace_back(record.name);
    // The monospace role's family first: the sheet's look before the
    // sandbox.
    const FontFamilyId monospace = role_font_family(FontRole::monospace);
    for (std::size_t index = 0U; index < bundled_font_families.size(); ++index) {
        if (bundled_font_families[index].id == monospace) family_index_ = index;
    }
    {
        const FillingScope filling(filling_);
        (*family_).items = std::move(families);
        (*family_).selected_index = stxlib::Optional<std::size_t>::of(family_index_);
    }
    fill_faces();
    on((*family_).selected_index_changed(), *this, &FontSandbox::on_family_changed);
    on((*face_).selected_index_changed(), *this, &FontSandbox::on_face_changed);
    on((*size_).value_changed(), *this, &FontSandbox::on_size_changed);
    on((*sample_).text_changed(), *this, &FontSandbox::on_sample_changed);
    apply();
}

std::string FontSandbox::notice_text() const {
    const std::string text = (*notice_).text.read();
    return text;
}

bool FontSandbox::choose_family(std::size_t index) {
    if (index >= bundled_font_families.size()) return false;
    {
        // The change event would apply it too; the choice is made here once.
        const FillingScope filling(filling_);
        (*family_).selected_index = stxlib::Optional<std::size_t>::of(index);
    }
    family_index_ = index;
    fill_faces();
    apply();
    return true;
}

bool FontSandbox::choose_face(std::size_t index) {
    const FontFamilyRecord& record = bundled_font_families[family_index_];
    if (index >= record.faces.size()) return false;
    {
        const FillingScope filling(filling_);
        (*face_).selected_index = stxlib::Optional<std::size_t>::of(index);
    }
    face_index_ = index;
    apply();
    return true;
}

void FontSandbox::window_key_down(KeyEventArgs& arguments) {
    const Window* const owner = attached_window();
    if (owner != nullptr) {
        const Control::Ptr focused = (*owner).focused_control();
        if (focused != nullptr && (*bar_).contains(*focused)) return;
    }
    (*sheet_).window_key_down(arguments);
}

void FontSandbox::on_family_changed(stxlib::Optional<std::size_t> index) {
    if (filling_ || !index.present()) return;
    const std::size_t chosen = *index.value();
    if (chosen >= bundled_font_families.size()) return;
    family_index_ = chosen;
    fill_faces();
    apply();
}

void FontSandbox::on_face_changed(stxlib::Optional<std::size_t> index) {
    if (filling_ || !index.present()) return;
    const std::size_t chosen = *index.value();
    if (chosen >= bundled_font_families[family_index_].faces.size()) return;
    face_index_ = chosen;
    apply();
}

void FontSandbox::on_size_changed(double size) {
    static_cast<void>(size);
    if (filling_) return;
    apply();
}

// An edit of the sample: the sheet takes it (one load, its extent given to
// the zoom model once); an empty box gives the sheet the source back, and
// edits that leave it empty load nothing. A sample past the sheet's limit
// leaves the sheet as it was.
void FontSandbox::on_sample_changed(const std::string& text) {
    if (text.empty()) {
        if (!showing_sample_) return;
        showing_sample_ = false;
        static_cast<void>((*sheet_).load_source(embedded_source_name(), embedded_source_text()));
        return;
    }
    if ((*sheet_).load_source(sample_source_name, text)) showing_sample_ = true;
}

// The chosen family's faces into the Face picker, its regular face (the
// nearest to 400 upright) chosen.
void FontSandbox::fill_faces() {
    const FontFamilyRecord& record = bundled_font_families[family_index_];
    std::vector<std::string> faces{};
    faces.reserve(record.faces.size());
    for (const FontFamilyFace& face : record.faces) faces.push_back(face_label(face));
    face_index_ = nearest_font_family_face(record, 400U, false);
    const FillingScope filling(filling_);
    (*face_).items = std::move(faces);
    (*face_).selected_index = stxlib::Optional<std::size_t>::of(face_index_);
}

// One change: the sheet's typeface (laid out again once, zoom kept) and the
// notice line.
void FontSandbox::apply() {
    const FontFamilyRecord& record = bundled_font_families[family_index_];
    const FontFamilyFace& face = record.faces[face_index_];
    SheetTypeface typeface{};
    typeface.family = record.id;
    typeface.weight = face.weight;
    typeface.italic = face.italic;
    typeface.size = std::clamp((*size_).value.read(), minimum_sandbox_size, maximum_sandbox_size);
    static_cast<void>((*sheet_).set_typeface(typeface));
    std::string text = std::string(record.name) + " · " + std::string(face.file_name);
    const stxlib::Optional<FontNotice> notice = notice_for_family(record.name, notices_);
    if (notice.present()) {
        const FontNotice& found = *notice.value();
        text.append(" · ");
        text.append(found.licence);
        if (!found.copyright.empty()) {
            text.append(" \u00B7 ");
            text.append(found.copyright);
        }
    } else {
        text.append(" · no licence notice found among the SDK's fonts");
    }
    (*notice_).text = std::move(text);
}

std::unique_ptr<Window> make_code_zoom_sandbox() {
    std::shared_ptr<FontSandbox> sandbox = make_control<FontSandbox>(StableId(sandbox_id));
    (*sandbox).build();
    std::unique_ptr<Window> window =
        std::make_unique<Window>(sandbox, window_size, std::make_shared<ApplicationResources>());
    on((*window).key_down(), *sandbox, &FontSandbox::window_key_down);
    (*window).perform_layout();
    return window;
}

std::shared_ptr<FontSandbox> find_font_sandbox(const Window& window) {
    const std::shared_ptr<FontSandbox> sandbox = std::dynamic_pointer_cast<FontSandbox>(window.find(sandbox_id));
    return sandbox;
}

} // namespace gui_forms::code_zoom
