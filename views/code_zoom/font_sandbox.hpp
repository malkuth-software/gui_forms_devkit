#pragma once

// The code-zoom font sandbox (owner, 2026-11-28: "the code zoom merged into
// the pocket ref needs a setting to try different fonts in our package
// out"; earlier, "a font sandbox with controls to look at the text in
// different fonts that we ship with"). The code sheet (code_sheet.hpp) under
// a bar of pickers:
// - Family: every family the GUI.Forms SDK bundles, read from the library's
//   family registry (gui_forms/typography/font_families, the table of the
//   font pack compiled into every program), never a list of our own;
// - Face: the family's faces, by weight and slant;
// - Size: the face's size at zoom 1;
// - Sample: text of one's own to read in the face; while it is empty the
//   sheet shows the embedded source (owner's "optionally, sample text that
//   can be edited", 2026-11-28);
// - the face's file, its licence and its copyright line, from the SDK's
//   font notices (OFL-<name>.txt, LICENSE-<name>.txt in share/GUIForms/fonts,
//   embedded at build time by embed_font_notices.cmake).
// A choice sets the sheet's typeface once (CodeSheet::set_typeface): the
// text is laid out again on that change only, and the zoom stays. An edit of
// the sample loads it into the sheet once (CodeSheet::load_source lexes it
// and gives the model the new extent); emptying the box loads the source
// again. Nothing is laid out or measured per paint or per pointer event.
//
// Demo code over public GUI.Forms vocabulary: no host, renderer or platform
// type appears here.

#include "code_sheet.hpp"

#include "gui_forms/controls/combo_box.hpp"
#include "gui_forms/controls/label.hpp"
#include "gui_forms/controls/numeric_up_down.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/controls/text_box.hpp"
#include "gui_forms/events/key_events/key_events.hpp"
#include "gui_forms/typography/font_families/font_families.hpp"
#include "gui_forms/window/window.hpp"

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <stxlib/optional.hpp>
#include <vector>

namespace gui_forms::code_zoom {

inline constexpr std::string_view sandbox_id = "code-zoom.sandbox";
// Two rows: the pickers and the sample, then the face's notice.
inline constexpr double sandbox_bar_height = 72.0;
// The name the sample loads under (C++ highlighting, as the sheet gives a
// name that selects no language).
inline constexpr std::string_view sample_source_name = "Sample";
inline constexpr double minimum_sandbox_size = 6.0;
inline constexpr double maximum_sandbox_size = 48.0;

// A licence notice the SDK ships beside its faces: `name` is the notice
// file's name after its OFL- or LICENSE- prefix ("Arimo",
// "PortsmouthRapids").
struct FontNotice final {
    std::string_view name{};
    std::string_view licence{};
    std::string_view copyright{};
};

// The notices embedded at build time, without the table's empty end.
[[nodiscard]] std::vector<FontNotice> shipped_font_notices();

// The notice of `family`: the one whose name is the longest prefix of the
// family's name with its spaces taken out ("Selawik Semibold" takes
// Selawik's), else the one sharing at least the family's first word
// ("Portsmouth Mono" takes PortsmouthRapids'); none when no notice matches.
[[nodiscard]] stxlib::Optional<FontNotice> notice_for_family(std::string_view family,
                                                             const std::vector<FontNotice>& notices);

// A face's name in the Face picker: "Regular", "Bold", "Italic",
// "Semibold Italic", ..., then its weight ("Bold · 700").
[[nodiscard]] std::string face_label(const FontFamilyFace& face);

// The sandbox's root: the picker bar over the sheet.
class FontSandbox final : public Panel {
public:
    explicit FontSandbox(StableId stable_id);

    // Builds the bar and loads the embedded source into the sheet. Once.
    void build();

    [[nodiscard]] const std::shared_ptr<CodeSheet>& sheet() const& noexcept { return sheet_; }
    const std::shared_ptr<CodeSheet>& sheet() const&& = delete;
    [[nodiscard]] const std::shared_ptr<ComboBox>& family_picker() const& noexcept { return family_; }
    const std::shared_ptr<ComboBox>& family_picker() const&& = delete;
    [[nodiscard]] const std::shared_ptr<ComboBox>& face_picker() const& noexcept { return face_; }
    const std::shared_ptr<ComboBox>& face_picker() const&& = delete;
    [[nodiscard]] const std::shared_ptr<NumericUpDown>& size_picker() const& noexcept { return size_; }
    const std::shared_ptr<NumericUpDown>& size_picker() const&& = delete;
    [[nodiscard]] const std::shared_ptr<TextBox>& sample_box() const& noexcept { return sample_; }
    const std::shared_ptr<TextBox>& sample_box() const&& = delete;
    // Whether the sheet shows the sample (else the embedded source).
    [[nodiscard]] bool showing_sample() const noexcept { return showing_sample_; }
    // The face's file, licence and copyright as shown.
    [[nodiscard]] std::string notice_text() const;

    // Chooses the family at `index` in bundled_font_families (its first
    // face) or the face at `index` of the chosen family, as the pickers do;
    // false for a position past the end.
    bool choose_family(std::size_t index);
    bool choose_face(std::size_t index);

    // The window's key_down: the sheet's zoom and scroll keys, unless the
    // focus is in the bar (where they edit the pickers).
    void window_key_down(KeyEventArgs& arguments);

private:
    void on_family_changed(stxlib::Optional<std::size_t> index);
    void on_face_changed(stxlib::Optional<std::size_t> index);
    void on_size_changed(double size);
    void on_sample_changed(const std::string& text);
    void fill_faces();
    void apply();

    std::shared_ptr<CodeSheet> sheet_{};
    std::shared_ptr<Panel> bar_{};
    std::shared_ptr<ComboBox> family_{};
    std::shared_ptr<ComboBox> face_{};
    std::shared_ptr<NumericUpDown> size_{};
    std::shared_ptr<TextBox> sample_{};
    std::shared_ptr<Label> notice_{};
    std::vector<FontNotice> notices_{};
    std::size_t family_index_{};
    std::size_t face_index_{};
    bool showing_sample_{};
    // Set while the pickers are filled by the program, so their change
    // events do not apply a half-made choice.
    bool filling_{};
};

// The sandbox's window over the embedded source, laid out, its keys
// subscribed: what Pocket Reference's code-zoom interface opens.
[[nodiscard]] std::unique_ptr<Window> make_code_zoom_sandbox();

// The window's sandbox; null when `window` holds none.
[[nodiscard]] std::shared_ptr<FontSandbox> find_font_sandbox(const Window& window);

} // namespace gui_forms::code_zoom
