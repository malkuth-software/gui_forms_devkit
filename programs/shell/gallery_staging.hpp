#pragma once

// The Gallery's capture staging from the shared command line
// (program_options.hpp): --page, --reveal, --open-menu, --check and --scheme, applied
// to the Gallery window after make_gallery and before the host shows it, so
// the first presented (and captured) frame shows them. Every host's Gallery
// main calls this one function, so the options mean the same on Windows,
// macOS and Linux.

#include "gallery.hpp"
#include "gui_forms/controls/color_value_editor.hpp"
#include "program_options.hpp"
#include "gui_forms/theme/familiar_themes/familiar_themes.hpp"
#include "gui_forms/window.hpp"

#include <cstddef>
#include <cstdio>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>

namespace gui_forms::gallery {

// Applies the staging options of `program` to `window` in this order: page,
// reveal, menu, check box, familiar theme, colour scheme. Returns false after printing the refused
// option to stderr; the window then keeps the staging applied before it, and
// main exits 2 without showing it.
[[nodiscard]] inline bool apply_gallery_staging(const demo::ProgramOptions& program, Window& window) {
    if (!program.page.empty() && !select_gallery_page(window, program.page)) {
        std::fprintf(stderr, "unknown Gallery page: %s\n", program.page.c_str());
        return false;
    }
    if (!program.reveal.empty() && !reveal_gallery_control(window, program.reveal)) {
        std::fprintf(stderr, "cannot reveal Gallery control: %s\n", program.reveal.c_str());
        return false;
    }
    if (!program.open_menu.empty()) {
        // <control>[/<item>]: the item is empty when no slash is given.
        const std::string& request = program.open_menu;
        const std::size_t slash = request.find('/');
        const std::string control = request.substr(0U, slash);
        const std::string item = slash == std::string::npos ? std::string() : request.substr(slash + 1U);
        if (!open_gallery_menu(window, control, item)) {
            std::fprintf(stderr, "cannot open Gallery menu: %s\n", request.c_str());
            return false;
        }
    }
    if (!program.check.empty() && !check_gallery_control(window, program.check)) {
        std::fprintf(stderr, "cannot check Gallery control: %s\n", program.check.c_str());
        return false;
    }
    if (!program.familiar_theme.empty()) {
        // The every-window choice of the Theme settings page: the program
        // theme of the window's resources. A refused theme (an inline style
        // that does not compile against it) leaves the Gallery's own.
        const BuiltInTheme* const entry = built_in_theme_named(program.familiar_theme);
        if (entry == nullptr) {
            std::fprintf(stderr, "unknown familiar theme: %s\n", program.familiar_theme.c_str());
            return false;
        }
        const std::shared_ptr<ApplicationResources> resources = window.resources();
        try {
            const std::string_view id = (*entry).id;
            if (id != "gui-theme" && id != "gui-professional" && id != "gui-material") {
                // A program launched on the compatibility base already
                // has its project sheet. Otherwise this is an explicit
                // request for the original stock theme.
                const bool on_prototype = program.theme_base == "gui-forms" ||
                                          program.theme_base == "gui-prototype";
                if (id != "gui-forms" || !on_prototype || (*resources).program_theme().id() != "gallery") {
                    (*resources).set_theme(built_in_theme_build(*entry).theme);
                }
            } else {
                // Capture staging is reproducible across machines. System
                // accent tracking remains available in the live selector.
                const bool professional = id == "gui-professional";
                Color accent = GuiThemeSeed{}.accent;
                if (professional) {
                    accent = GuiProfessionalSeed{}.accent;
                } else if (id == "gui-material") {
                    accent = GuiMaterialSeed{}.accent;
                }
                if (!program.theme_accent.empty()) {
                    const stxlib::Optional<Color> color = ColorValueEditor::parse_value(program.theme_accent);
                    if (color.absent()) {
                        std::fprintf(stderr, "invalid Gallery accent: %s\n", program.theme_accent.c_str());
                        return false;
                    }
                    accent = *color.value();
                }
                PerceptualThemeBuild chosen{};
                if (id == "gui-theme") {
                    const GuiThemeMode mode = program.appearance == "color" ? GuiThemeMode::color : GuiThemeMode::depth;
                    const ThemeCompileResult made =
                        compile_gallery_theme(*resources, {.accent = accent, .follows_host = false, .mode = mode});
                    chosen.build.theme = made.theme();
                    const std::span<const ThemeCompileDiagnostic> diagnostics = made.diagnostics();
                    chosen.build.diagnostics.assign(diagnostics.begin(), diagnostics.end());
                } else if (professional) {
                    chosen = build_gui_professional_theme({.accent = accent, .follows_host = false});
                } else {
                    chosen = build_gui_material_theme({.accent = accent, .follows_host = false});
                }
                if (!chosen.build.diagnostics.empty() || !chosen.build.theme) {
                    for (const ThemeCompileDiagnostic& diagnostic : chosen.build.diagnostics) {
                        std::fprintf(stderr, "%s %s %s(%u) %s %s %s\n", diagnostic.code.c_str(),
                                     diagnostic.name.c_str(), diagnostic.file.c_str(), diagnostic.line,
                                     diagnostic.rule.c_str(), diagnostic.property.c_str(), diagnostic.detail.c_str());
                    }
                    std::fprintf(stderr, "Gallery accent refused: %s\n", chosen.report.c_str());
                    return false;
                }
                (*resources).set_theme(chosen.build.theme);
            }
        } catch (const std::invalid_argument& refusal) {
            std::fprintf(stderr, "familiar theme %s refused: %s\n", program.familiar_theme.c_str(), refusal.what());
            return false;
        }
    }
    if (!program.scheme.empty() || program.show_diagnostics) {
        PresentationOverrides overrides{};
        if (const PresentationOverrides* const current = window.presentation_overrides()) {
            overrides = *current;
        }
        if (!program.scheme.empty()) {
            overrides.colour_scheme.set(program.scheme == "dark" ? ColourScheme::dark : ColourScheme::light);
        }
        if (program.show_diagnostics) {
            overrides.show_diagnostics.set(true);
        }
        window.set_presentation_overrides(overrides);
    }
    return true;
}

}  // namespace gui_forms::gallery
