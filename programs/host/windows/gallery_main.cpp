#include "gallery.hpp"
#include "gallery_application_run.hpp"
#include "gallery_headless_capture.hpp"
#include "gallery_materials.hpp"
#include "gallery_staging.hpp"
#include "gui_forms/platform/windows_host.hpp"
#include "program_options.hpp"

#include <cstdio>
#include <memory>
#include <optional>
#include <string>
#include <utility>

int main(int argc, char** argv) {
    const std::optional<gui_forms::demo::ProgramOptions> program =
        gui_forms::demo::parse_program_options(argc, argv);
    if (!program) return 2;
    const std::optional<gui_forms::ThemeBase> base = gui_forms::gallery::gallery_theme_base((*program).theme_base);
    if (!base) {
        std::fprintf(stderr, "unknown Gallery theme base: %s\n", (*program).theme_base.c_str());
        return 2;
    }
    // The program's application before any window (APP_WINDOW_RULES_DESIGN
    // A.5): the Gallery window joins it and takes the theme it sets.
    gui_forms::gallery::install_gallery_materials();
    const std::unique_ptr<gui_forms::Application> application =
        gui_forms::gallery::create_gallery_application(*base);
    gui_forms::host::WindowsHostOptions options;
    options.title = std::string(gui_forms::gallery::gallery_program_name);
    options.initial_size = gui_forms::gallery::gallery_default_size;
    options.minimum_size = gui_forms::gallery::gallery_minimum_size;
    gui_forms::demo::apply_program_options(*program, options);
    options.scale_override = (*program).scale_hint;
    std::unique_ptr<gui_forms::Window> window = gui_forms::gallery::make_gallery();
    const std::shared_ptr<void> comparison = gui_forms::gallery::attach_gallery_materials(*window);
    if (!gui_forms::gallery::apply_gallery_staging(*program, *window)) return 2;
    if ((*program).headless) return gui_forms::gallery::run_headless_gallery_capture(*program, *window);
    // An application run, so the Gallery gets its window's run handle
    // (gallery_application_run.hpp); a live --capture keeps the host run.
    if ((*program).capture_path.empty()) {
        return gui_forms::gallery::run_gallery_application(*program, *application, std::move(window));
    }
    const std::shared_ptr<gui_forms::demo::SmokeTest> smoke =
        gui_forms::demo::arm_smoke_test(*program, options, *window);
    return gui_forms::demo::smoke_test_result(
        smoke, gui_forms::host::run_windows(std::move(window), std::move(options)));
}
