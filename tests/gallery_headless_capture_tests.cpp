// The Gallery's headless page capture (programs/shell/gallery_headless_capture.hpp,
// `--page <id> --capture <path.png> --headless`): the parsed options, a page
// staged and captured offscreen into a PNG of the requested size and scale
// with no host window, and the refusals (no --capture: exit 2; an unwritable
// path: exit 1, saved false), --check's staging of a page's check box, and
// the help-book page's captures (GAPS H5). Built once for each Gallery
// program: GUI.Forms Controls runs the theme, help-book and refusal checks,
// GUI.Forms Graphics the industrial-surfaces capture.

#include "gallery_headless_capture.hpp"
#include "gallery_program.hpp"
#include "gallery_staging.hpp"
#include "program_options.hpp"
#include "gui_forms/controls/check_box.hpp"
#include "gui_forms/window/window.hpp"
#include "support/unique_temporary_directory.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace {

using namespace gui_forms;

// Which program this suite was built for (tests/programs_tests.cmake).
#if defined(GUI_FORMS_GALLERY_GRAPHICS_SUITE)
constexpr bool graphics_suite = true;
#else
constexpr bool graphics_suite = false;
#endif

int failures = 0;

void require(bool condition, std::string_view message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        failures = failures + 1;
    }
}

// The options of `arguments`, parsed as a Gallery main parses them.
std::optional<demo::ProgramOptions> parsed(std::vector<std::string>& arguments) {
    std::vector<char*> pointers{};
    pointers.reserve(arguments.size());
    for (std::string& argument : arguments) pointers.push_back(argument.data());
    std::optional<demo::ProgramOptions> options =
        demo::parse_program_options(static_cast<int>(pointers.size()), pointers.data());
    return options;
}

// The file's first bytes, up to `count`.
std::vector<unsigned char> leading_bytes(const std::filesystem::path& path, std::size_t count) {
    std::vector<unsigned char> bytes(count, 0U);
    std::ifstream file(path, std::ios::binary);
    if (!file.is_open()) return {};
    file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(count));
    if (file.gcount() != static_cast<std::streamsize>(count)) return {};
    return bytes;
}

// A big-endian 32-bit word of `bytes` at `offset` (the PNG header's width
// and height).
std::uint32_t big_endian_word(const std::vector<unsigned char>& bytes, std::size_t offset) {
    std::uint32_t word = 0U;
    for (std::size_t index = 0U; index < 4U; ++index) {
        word = (word << 8U) | static_cast<std::uint32_t>(bytes[offset + index]);
    }
    return word;
}

void test_options() {
    std::vector<std::string> arguments{"gallery", "--page", "industrial-surfaces", "--capture", "page.png",
                                       "--headless", "--size", "640x400", "--scale", "2"};
    const std::optional<demo::ProgramOptions> options = parsed(arguments);
    require(options.has_value() && (*options).headless && (*options).page == "industrial-surfaces" &&
                (*options).capture_path == "page.png" && (*options).capture_size.has_value() &&
                (*options).scale_hint == 2.0,
            "--headless parses beside --page, --capture, --size and --scale");
    std::vector<std::string> plain{"gallery", "--page", "industrial-surfaces"};
    const std::optional<demo::ProgramOptions> windowed = parsed(plain);
    require(windowed.has_value() && !(*windowed).headless, "without --headless the Gallery shows its window");
}

// Staging and an interactive switch read the same palette. Check the
// actual window, including the distinction between the user's input
// and the chart colour that supplies the surface hues.
void test_theme_override() {
    // The house theme takes the staged accent; every other theme the
    // registry offers refuses one (Color and Depth are the house theme's).
    for (const BuiltInTheme& row : built_in_themes()) {
        const std::string_view id = row.id;
        std::vector<std::string> arguments{"gallery", "--page", "control-spectrum", "--accent", "#Dc376a",
                                           "--familiar-theme", std::string(id), "--scheme", "dark"};
        const std::optional<demo::ProgramOptions> options = parsed(arguments);
        if (id != "gui-theme") {
            require(!options.has_value(), "an accent belongs to the house theme only");
            continue;
        }
        require(options.has_value(), "a mixed-case hex accent can precede its theme");
        if (!options) {
            continue;
        }
        std::unique_ptr<Window> window = gallery::make_gallery(gallery::this_gallery_program());
        require(gallery::apply_gallery_staging(*options, *window), "the requested theme is available");
        const Theme& theme = (*window).theme();
        const bool current = id == "gui-theme";
        const std::string_view program_id = current ? std::string_view{"gallery"} : id;
        const ThemeAccentSeeding seeding = theme.definition().accent_seeding;
        require(theme.id() == program_id && !seeding.follows_host,
                "the Gallery keeps its program accent independently of the host");
        if (current) {
            require(seeding.derivation == ThemeAccentDerivation::gui_theme && seeding.mode == GuiThemeMode::color &&
                        theme.application_role("gallery-ink-on-paper", MediaFacts{}).present(),
                    "Color preserves the Gallery's project roles over the merged base");
        }
        require((*window).presentation_settings().colour_scheme == ColourScheme::dark,
                "a manual appearance reaches the Gallery");
        const stxlib::Optional<ThemeRoleColours> entered = theme.application_role("accent-input", MediaFacts{});
        const stxlib::Optional<ThemeRoleColours> chart = theme.application_role("accent-family", MediaFacts{});
        require(entered.present() && (*entered.value()).foreground == Color::rgba(220, 55, 106),
                "the swatch reports the precise input");
        require(chart.present() && (*chart.value()).foreground == Color::rgba(177, 69, 105),
                "the surfaces use Rose");
    }
    for (const std::string_view name : {"depth", "color"}) {
        std::vector<std::string> arguments{"gallery", "--appearance", std::string(name)};
        const std::optional<demo::ProgramOptions> options = parsed(arguments);
        require(options && (*options).familiar_theme == "gui-theme", "appearance names the merged theme");
        if (!options) continue;
        const std::unique_ptr<Window> window = gallery::make_gallery(gallery::this_gallery_program());
        require(gallery::apply_gallery_staging(*options, *window), "each treatment can be staged");
        const GuiThemeMode expected = name == "color" ? GuiThemeMode::color : GuiThemeMode::depth;
        require((*window).theme().definition().accent_seeding.mode == expected, "the requested mode reaches the theme");
    }
    std::vector<std::string> conflicting{"gallery", "--appearance", "depth", "--accent", "#661199"};
    require(!parsed(conflicting), "Depth admits no accent");
    std::vector<std::string> outlines{"gallery", "--familiar-theme", "gui-prototype", "--show-diagnostics"};
    const std::optional<demo::ProgramOptions> requested = parsed(outlines);
    const std::unique_ptr<Window> prototype = gallery::make_gallery(gallery::this_gallery_program());
    require(requested && gallery::apply_gallery_staging(*requested, *prototype) &&
                (*prototype).theme().id() == "gui-forms" &&
                (*prototype).theme().definition().dark_variant == ThemeDarkVariant::derived &&
                (*prototype).presentation_settings().show_diagnostics.value_or(false),
            "an explicit Prototype restores the compatibility build and accepts the layout mask");
    std::vector<std::string> wrong_mode{"gallery", "--appearance", "texture"};
    require(!parsed(wrong_mode), "unknown treatment is refused");
    std::vector<std::string> wrong_theme{"gallery", "--appearance", "depth", "--familiar-theme", "gui-prototype"};
    require(!parsed(wrong_theme), "a mode cannot silently select another theme");

    for (const std::string_view bad : {"#123", "12abcd", "#abcdex", "#001122ff", " "}) {
        std::vector<std::string> arguments{"gallery", "--familiar-theme", "gui-theme", "--accent",
                                           std::string(bad)};
        require(!parsed(arguments), "only #RRGGBB is a launch accent");
    }
    std::vector<std::string> unrelated{"gallery", "--familiar-theme", "classic", "--accent", "#ffffff"};
    require(!parsed(unrelated), "an unrelated theme cannot silently ignore an accent override");
    for (const std::string_view id : {"nacre", "euclid", "lodestone", "candy"}) {
        std::vector<std::string> arguments{"gallery", "--familiar-theme", std::string(id)};
        const std::optional<demo::ProgramOptions> options = parsed(arguments);
        std::unique_ptr<Window> window = gallery::make_gallery(gallery::this_gallery_program());
        require(options && !gallery::apply_gallery_staging(*options, *window),
                "the command line and the menu both omit retired entries");
    }
}

// A project explicitly based on Prototype keeps its feature sheet.
// Construct the application before the window, as the host does.
void test_compatibility_base() {
    std::vector<std::string> arguments{"gallery", "--theme-base", "gui-prototype", "--show-diagnostics"};
    const std::optional<demo::ProgramOptions> options = parsed(arguments);
    require(options.has_value(), "the compatibility base and mask parse");
    if (!options) return;
    const std::optional<ThemeBase> base = gallery::gallery_theme_base((*options).theme_base);
    require(base && *base == ThemeBase::gui_forms, "the compatibility base retains its earlier identity");
    if (!base) return;
    const std::unique_ptr<Application> app = gallery::create_gallery_application(*base);
    const std::unique_ptr<Window> window = gallery::make_gallery(gallery::this_gallery_program());
    require((*window).application() == app.get() && gallery::apply_gallery_staging(*options, *window),
            "the window inherits the requested program theme");
    const Theme& theme = (*window).theme();
    require(theme.id() == "gallery" && theme.definition().dark_variant == ThemeDarkVariant::derived &&
                theme.application_role("gallery-ink-on-paper", MediaFacts{}).present() &&
                (*window).presentation_settings().show_diagnostics.value_or(false),
            "the Prototype project sheet accepts the layout mask");
}

void test_capture() {
    const std::filesystem::path directory =
        test_support::make_unique_temporary_directory("gui_forms_gallery_headless");
    const std::filesystem::path png = directory / "industrial-surfaces.png";
    std::vector<std::string> arguments{"gallery", "--page", "industrial-surfaces", "--capture", png.string(),
                                       "--headless", "--size", "640x400", "--scale", "2",
                                       "--check", "gallery.industrial.theme"};
    const std::optional<demo::ProgramOptions> options = parsed(arguments);
    require(options.has_value(), "the options parse");
    if (!options) {
        test_support::remove_temporary_directory(directory);
        return;
    }
    std::unique_ptr<Window> window = gallery::make_gallery(gallery::this_gallery_program());
    require(gallery::apply_gallery_staging(*options, *window), "the page is staged");
    const std::shared_ptr<CheckBox> theme =
        std::dynamic_pointer_cast<CheckBox>((*window).find("gallery.industrial.theme"));
    require(theme != nullptr && (*theme).checked.read(), "--check sets the page's industrial theme check box");
    std::vector<std::string> unknown{"gallery", "--page", "industrial-surfaces", "--check", "gallery.no-such-box"};
    const std::optional<demo::ProgramOptions> refused = parsed(unknown);
    std::unique_ptr<Window> other = gallery::make_gallery(gallery::this_gallery_program());
    require(refused.has_value() && !gallery::apply_gallery_staging(*refused, *other),
            "--check of a control the page does not have is refused");
    const int code = gallery::run_headless_gallery_capture(*options, *window, GUI_FORMS_TEST_FONT_DIR);
    require(code == 0, "the headless capture saves the page");
    const std::vector<unsigned char> header = leading_bytes(png, 24U);
    const std::array<unsigned char, 8> signature{0x89U, 'P', 'N', 'G', 0x0DU, 0x0AU, 0x1AU, 0x0AU};
    bool is_png = header.size() == 24U;
    for (std::size_t index = 0U; is_png && index < signature.size(); ++index) {
        if (header[index] != signature[index]) is_png = false;
    }
    require(is_png, "the file is a PNG");
    if (is_png) {
        require(big_endian_word(header, 16U) == 1280U && big_endian_word(header, 20U) == 800U,
                "at the requested size and scale: 640 x 400 at 2");
    }
    require(window.get() != nullptr && (*window).client_size().width == 640.0, "the window took the --size");
    test_support::remove_temporary_directory(directory);
}

// GAPS H5: the help-book page captures, in both schemes at scales 1 and 2,
// written where tools/capture_help_book.sh writes the committed previews
// (here a temporary directory). Each is a PNG of the requested size.
void test_help_book_captures() {
    const std::filesystem::path directory =
        test_support::make_unique_temporary_directory("gui_forms_gallery_headless");
    std::error_code ignored{};
    const std::array<std::string_view, 2> schemes{"light", "dark"};
    const std::array<std::string_view, 2> scales{"1", "2"};
    for (const std::string_view scheme : schemes) {
        for (const std::string_view scale : scales) {
            const std::string name = "help-book-" + std::string(scheme) + "-" + std::string(scale) + "x.png";
            const std::filesystem::path png = directory / name;
            std::filesystem::remove(png, ignored);
            std::vector<std::string> arguments{"gallery",  "--page",  "help-book",          "--capture",
                                               png.string(), "--headless", "--size", "900x620",
                                               "--scale",  std::string(scale), "--scheme", std::string(scheme)};
            const std::optional<demo::ProgramOptions> options = parsed(arguments);
            require(options.has_value(), "the help-book options parse");
            if (!options) continue;
            std::unique_ptr<Window> window = gallery::make_gallery(gallery::this_gallery_program());
            require(gallery::apply_gallery_staging(*options, *window), "the help-book page is staged");
            const int code = gallery::run_headless_gallery_capture(*options, *window, GUI_FORMS_TEST_FONT_DIR);
            require(code == 0, "the help-book capture saves");
            const std::vector<unsigned char> header = leading_bytes(png, 24U);
            const std::uint32_t factor = scale == "2" ? 2U : 1U;
            require(header.size() == 24U && big_endian_word(header, 16U) == 900U * factor &&
                        big_endian_word(header, 20U) == 620U * factor,
                    "the help-book capture has the requested size and scale");
            std::filesystem::remove(png, ignored);
        }
    }
    test_support::remove_temporary_directory(directory);
}

void test_refusals() {
    std::vector<std::string> no_path{"gallery", "--headless"};
    const std::optional<demo::ProgramOptions> without = parsed(no_path);
    require(without.has_value(), "--headless alone parses");
    if (without) {
        std::unique_ptr<Window> window = gallery::make_gallery(gallery::this_gallery_program());
        require(gallery::run_headless_gallery_capture(*without, *window, GUI_FORMS_TEST_FONT_DIR) == 2,
                "--headless without --capture is a usage error");
    }
    const std::filesystem::path missing =
        std::filesystem::temp_directory_path() / "gui_forms_gallery_headless_no_such_directory" / "page.png";
    std::vector<std::string> unwritable{"gallery", "--capture", missing.string(), "--headless"};
    const std::optional<demo::ProgramOptions> options = parsed(unwritable);
    require(options.has_value(), "the options parse");
    if (options) {
        std::unique_ptr<Window> window = gallery::make_gallery(gallery::this_gallery_program());
        require(gallery::run_headless_gallery_capture(*options, *window, GUI_FORMS_TEST_FONT_DIR) == 1,
                "a path that cannot be written fails with exit 1");
    }
}

} // namespace

int main() {
    if (!graphics_suite) {
        test_options();
        test_theme_override();
        test_help_book_captures();
        test_refusals();
        test_compatibility_base();
    } else {
        test_capture();
    }
    if (failures != 0) {
        std::cerr << failures << " failure(s)\n";
        return EXIT_FAILURE;
    }
    std::cout << "Gallery headless capture tests passed\n";
    return EXIT_SUCCESS;
}
