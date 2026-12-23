#pragma once

// A Gallery program run as an application (Application::run) on every host, so
// that the window's run handle reaches the Gallery (attach_gallery_window,
// GUI.Forms 1.0.7): the pages that open windows of their own do so, and
// docking-panels' Float opens a real floating window that the user moves,
// docks back and closes. A single-window host run (run_macos, run_windows,
// run_linux) gives no handle, and Float there only edits the layout.
//
// --smoke-test is carried over: the window's ready callback starts the
// smoke's UI timer, and the smoke closes the window through the run handle
// (ApplicationWindowHandle::request_close). --capture of a live window is a
// single-window host feature (it closes after its first presented frame),
// so each main keeps the host run for it; --headless never reaches here.

#include "gallery_program.hpp"
#include "program_options.hpp"
#include "gui_forms/application.hpp"
#include "gui_forms/window.hpp"

#include <chrono>
#include <memory>
#include <string>
#include <utility>

namespace gui_forms::gallery {

// The smoke's close request, through the run handle.
struct GalleryRunClose final {
    ApplicationWindowHandle handle;

    void operator()() const { static_cast<void>(handle.request_close()); }
};

// The Gallery window's ready callback: hands the window to the Gallery
// under the stable id Application::run(window, options) gives it, then arms
// the smoke when --smoke-test was given.
struct GalleryRunReady final {
    std::shared_ptr<demo::SmokeTest> smoke;

    void operator()(Window& window, ApplicationWindowHandle handle) const {
        static_cast<void>(attach_gallery_window(window, handle, "main"));
        if (!smoke) return;
        (*smoke).window = &window;
        (*smoke).request_close = GalleryRunClose{handle};
        (*smoke).started = FrameClock::now();
        const Control::Ptr root = window.root();
        const FrameInterval interval = std::chrono::milliseconds(50);
        (*smoke).timer =
            window.schedule_ui_timer(*root, interval, (*smoke).started + interval, demo::SmokeTestTick{smoke});
    }
};

// Runs `window`, made by make_gallery and staged, as the application's main
// window, titled and sized as the host runs did (--size sets the initial
// size). Returns the process exit code: the run's native exit code, 1 when
// the run was refused, and the smoke's verdict when --smoke-test was given.
[[nodiscard]] inline int run_gallery_application(const demo::ProgramOptions& program, Application& application,
                                                 std::unique_ptr<Window> window) {
    ApplicationWindowOptions options;
    options.title = std::string(gallery_program_name(this_gallery_program()));
    options.initial_size = program.capture_size.has_value() ? *program.capture_size : gallery_default_size;
    options.minimum_size = gallery_minimum_size;
    std::shared_ptr<demo::SmokeTest> smoke{};
    if (program.smoke_test) {
        smoke = std::make_shared<demo::SmokeTest>();
        options.print_metrics_on_close = true;
    }
    options.ready = GalleryRunReady{smoke};
    const ApplicationResult result = application.run(std::move(window), std::move(options));
    const int code = result.error == ApplicationError::none ? result.native_exit_code : 1;
    return demo::smoke_test_result(smoke, code);
}

} // namespace gui_forms::gallery
