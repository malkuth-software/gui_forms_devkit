// SPDX-License-Identifier: MIT
// Pocket Reference: the book of GUI.Forms, read from a pack, and the
// exhibits, mockups and showcase views its Mockups menu opens.
//
//   PocketReference [--pack <file>] [--page <id>] [--layout reference|showcase]
//   PocketReference --interface=<id>        (or --interface <id>)
//   PocketReference --list-interfaces
//   PocketReference --screenshots <dir> [--scale <s>]
//   PocketReference --capture <file.png> [--size <w>x<h>] [--scale <s>]
//                   [--page <place>] [--find <text>] [--index <keyword>]
//                   [--search <query>] [--layout reference|showcase]
//
// The reference is the default window; with it come the book's agent tools
// (reference_outline, reference_read, reference_search, reference_symbol;
// src/reference_tools.hpp) on the library's MCP doors. --interface opens
// another interface
// of the catalogue (src/interfaces/interface_catalogue.hpp) as the main
// window instead; --list-interfaces prints the catalogue as JSON and exits;
// --screenshots draws every interface off screen at its default size into
// <dir>/<id>.png and exits (the reference only when its pack opens). The
// library's own options (--mcp, --mcp-shared, --mcp-fcfs,
// --mcp-appearance-review, --model-directed, --mcp-socket <path>,
// --mcp-script <file>, --mcp-help [topic]) are left for the library, which
// reads them from the process; the program's MCP adds interface_list and
// interface_open.
//
// --layout shows the window as the reference (the default) or as the
// Showcase (src/showcase_view.hpp) for this run; the View menu's choice is
// the one remembered. A run that names a place of the book (--page, --find,
// --index, --search) shows the reference, and --capture draws it, unless
// --layout says otherwise.
//
// --page opens a place: a record's stable ID, a page id of the book or an
// address of its index (src/reference_browser.hpp). --index types a keyword
// in the Index tab; --search opens the results of a query.
//
// Without --pack, the pack beside the program (the bundle's Resources on
// macOS). --capture draws the window off screen into a PNG and exits.
#include "exhibits/plant_controls.hpp"
#include "exhibits/plant_effects.hpp"
#include "exhibits/plant_primitives.hpp"
#include "interfaces/interface_catalogue.hpp"
#include "interfaces/interface_launcher.hpp"
#include "layout_setting.hpp"
#include "pocket_reference_theme.hpp"  // generated from themes/pocket_reference
#include "reference_browser.hpp"
#include "reference_help.hpp"
#include "reference_tools.hpp"
#include "reference_window_form.hpp"  // generated from forms/reference_window.form

#include <gui_forms/capture/offscreen_raster/offscreen_raster.hpp>
#include <gui_forms/components/business_card/business_card.hpp>

#include <stxlib/threads.hpp>

#include <array>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

namespace gf = gui_forms;

namespace {

struct Options final {
    std::filesystem::path pack;
    std::filesystem::path capture;
    std::string page{"home"};
    std::optional<pocket_reference::WindowLayout> layout;
    // The command line names a place of the book.
    bool names_place{};
    std::string find;
    std::string index;
    std::string search;
    std::string interface_id;
    std::filesystem::path screenshots;
    gf::Size size{1180.0, 748.0};
    double scale{1.0};
    bool list_interfaces{};
};

// The main window's stable id: the owner of the windows the launcher opens.
constexpr std::string_view main_window_id = "pocket-reference.main";

// The library's options, read by the library from the process: these take
// no value, those one, and --mcp-help an optional topic.
constexpr std::array<std::string_view, 5> library_flags{
    {"--mcp", "--mcp-shared", "--mcp-fcfs", "--mcp-appearance-review", "--model-directed"}};
constexpr std::array<std::string_view, 2> library_options{{"--mcp-socket", "--mcp-script"}};
// The options that name a place of the book.
constexpr std::array<std::string_view, 4> place_options{{"--page", "--find", "--index", "--search"}};

bool listed(std::span<const std::string_view> names, std::string_view name) noexcept {
    for (const std::string_view each : names) {
        if (each == name)
            return true;
    }
    return false;
}

std::filesystem::path executable_directory(const char *argv0) {
#ifdef __APPLE__
    std::array<char, 4096> buffer{};
    std::uint32_t length = static_cast<std::uint32_t>(buffer.size());
    if (_NSGetExecutablePath(buffer.data(), &length) == 0)
        return std::filesystem::weakly_canonical(std::filesystem::path(buffer.data())).parent_path();
#endif
    return std::filesystem::absolute(std::filesystem::path(argv0)).parent_path();
}

std::filesystem::path default_pack(const char *argv0) {
    const std::filesystem::path here = executable_directory(argv0);
    const std::filesystem::path bundled = here / ".." / "Resources" / "reference.pack";
    if (std::filesystem::exists(bundled))
        return bundled;
    return here / "reference.pack";
}

Options read_options(int argc, char **argv) {
    Options options{};
    constexpr std::string_view interface_equals = "--interface=";
    for (int index = 1; index < argc; ++index) {
        const std::string_view name(argv[index]);
        if (name == "--list-interfaces") {
            options.list_interfaces = true;
            continue;
        }
        if (name.starts_with(interface_equals)) {
            options.interface_id = std::string(name.substr(interface_equals.size()));
            continue;
        }
        if (listed(library_flags, name))
            continue;
        if (name == "--mcp-help") {
            if (index + 1 < argc && !std::string_view(argv[index + 1]).starts_with("--"))
                ++index;
            continue;
        }
        if (index + 1 >= argc)
            throw std::runtime_error("Missing a value after " + std::string(name) + ".");
        const std::string value(argv[++index]);
        options.names_place = options.names_place || listed(place_options, name);
        if (listed(library_options, name))
            continue;
        if (name == "--pack")
            options.pack = value;
        else if (name == "--interface")
            options.interface_id = value;
        else if (name == "--screenshots")
            options.screenshots = value;
        else if (name == "--capture")
            options.capture = value;
        else if (name == "--page")
            options.page = value;
        else if (name == "--layout") {
            options.layout = pocket_reference::layout_named(value);
            if (!options.layout.has_value())
                throw std::runtime_error("--layout takes reference or showcase.");
        }
        else if (name == "--find")
            options.find = value;
        else if (name == "--index")
            options.index = value;
        else if (name == "--search")
            options.search = value;
        else if (name == "--scale")
            options.scale = std::stod(value);
        else if (name == "--size") {
            const std::size_t cross = value.find('x');
            if (cross == std::string::npos)
                throw std::runtime_error("--size takes <width>x<height>.");
            options.size = gf::Size{std::stod(value.substr(0U, cross)), std::stod(value.substr(cross + 1U))};
        } else
            throw std::runtime_error("Unknown option " + std::string(name) + ".");
    }
    if (!options.interface_id.empty() && pocket_reference::find_interface(options.interface_id) == nullptr)
        throw std::runtime_error("No interface " + options.interface_id + "; --list-interfaces lists them.");
    if (options.pack.empty())
        options.pack = default_pack(argv[0]);
    return options;
}

// Writes `picture` as a PNG to `path`.
void write_png(const gf::WindowCapture &picture, const std::filesystem::path &path) {
    std::vector<std::byte> png;
    if (!gf::encode_window_capture_png(picture, png))
        throw std::runtime_error("Cannot encode the capture.");
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    output.write(reinterpret_cast<const char *>(png.data()), static_cast<std::streamsize>(png.size()));
    if (!output)
        throw std::runtime_error("Cannot write " + path.string() + ".");
    std::cout << path.string() << '\n';
}

std::unique_ptr<gf::OffscreenRaster> make_raster() {
    gf::OffscreenRasterCreateResult made = gf::OffscreenRaster::create();
    std::unique_ptr<gf::OffscreenRaster> raster = made.take_raster();
    if (raster == nullptr)
        throw std::runtime_error("Cannot make the off-screen raster.");
    return raster;
}

// Draws `window` off screen at `size` and `scale` into a PNG at `path`.
void capture_window(gf::Window &window, gf::Size size, double scale, const std::filesystem::path &path) {
    std::unique_ptr<gf::OffscreenRaster> raster = make_raster();
    gf::OffscreenAttachment attached(*raster, window);
    window.resize(size);
    gf::OffscreenCaptureOptions capture_options{};
    capture_options.scale = scale;
    const std::optional<gf::WindowCapture> picture = attached.capture_window(capture_options);
    if (!picture.has_value())
        throw std::runtime_error("The capture of " + path.string() + " failed.");
    write_png(*picture, path);
}

// --screenshots: every interface at its default size into <dir>/<id>.png;
// the reference from `content` when its pack opened, skipped (and said)
// otherwise.
int capture_interfaces(gf::Application &application,
                       const std::shared_ptr<const pocket_reference::ReferenceContent> &content,
                       const Options &options) {
    std::filesystem::create_directories(options.screenshots);
    for (const pocket_reference::InterfaceSpec &spec : pocket_reference::interfaces()) {
        const std::filesystem::path path = options.screenshots / (std::string(spec.id) + ".png");
        if (!spec.uses_pack) {
            std::unique_ptr<gf::Window> window = pocket_reference::make_interface_window(spec);
            capture_window(*window, spec.size, options.scale, path);
            continue;
        }
        if (content == nullptr) {
            std::cerr << "Pocket Reference: " << spec.id << " skipped: no pack at " << options.pack.string() << '\n';
            continue;
        }
        std::unique_ptr<pocket_reference::ReferenceWindow> window =
            std::make_unique<pocket_reference::ReferenceWindow>(application);
        std::unique_ptr<pocket_reference::ReferenceBrowser> browser =
            std::make_unique<pocket_reference::ReferenceBrowser>(
                content, *(*window).reference_frame, *window,
                pocket_reference::ReferenceBrowser::WindowUse::own);
        (*browser).attach(options.page);
        capture_window(*window, spec.size, options.scale, path);
        browser.reset();
    }
    return 0;
}

// The pack opened and its index and helpbook section built on a worker (the start order:
// GUI.Forms' Application::create connects to the host meanwhile, and the
// host's start-up waits on the window server, not on this work). `failure`
// carries what the load threw, rethrown where the content is taken.
struct ContentLoad final {
    std::filesystem::path pack;
    std::shared_ptr<const pocket_reference::ReferenceContent> content;
    std::exception_ptr failure;

    void load() noexcept {
        try {
            content = pocket_reference::make_reference_content(pocket_reference::Book::open(pack));
        } catch (...) {
            failure = std::current_exception();
        }
    }

    static void run(const stxlib::StopSignal &, void *context) noexcept { (*static_cast<ContentLoad *>(context)).load(); }
};

// Starts `load` on a worker; when no thread can be started, loads it here.
// The thread is joined before the content is read (take_content).
stxlib::Thread start_content_load(ContentLoad &load) {
    stxlib::OperationResult<stxlib::Thread> started = stxlib::Thread::start(&ContentLoad::run, &load);
    if (started.failed()) {
        load.load();
        return stxlib::Thread{};
    }
    stxlib::Thread thread = static_cast<stxlib::OperationResult<stxlib::Thread> &&>(started).take_value();
    return thread;
}

// Joins the worker and gives the content, or rethrows what its load threw.
std::shared_ptr<const pocket_reference::ReferenceContent> take_content(ContentLoad &load, stxlib::Thread &worker) {
    static_cast<void>(worker.join());
    if (load.failure)
        std::rethrow_exception(load.failure);
    std::shared_ptr<const pocket_reference::ReferenceContent> content = std::move(load.content);
    return content;
}

// Runs `entries`; the result's exit code.
int run_windows(gf::Application &application, std::vector<gf::ApplicationWindow> entries) {
    const gf::ApplicationResult result = application.run(std::move(entries));
    if (result.callback_exception)
        std::rethrow_exception(result.callback_exception);
    return result.accepted() ? 0 : 1;
}

} // namespace

int main(int argc, char **argv) {
    try {
        const Options options = read_options(argc, argv);
        if (options.list_interfaces) {
            std::cout << pocket_reference::interfaces_json() << '\n';
            return 0;
        }
        const pocket_reference::InterfaceSpec *chosen =
            options.interface_id.empty() ? nullptr : pocket_reference::find_interface(options.interface_id);
        const bool reference_main = chosen == nullptr || (*chosen).uses_pack;
        // The identity the business card shows (the About page, Help >
        // About): Malkuthsoft's, as Plan Paint and PlaySuite give it, with
        // Pocket Reference's own licence line.
        gf::ProgramIdentity identity{};
        identity.product = "Pocket Reference";
        identity.version = POCKET_REFERENCE_VERSION;
        identity.vendor = "Malkuthsoft";
        identity.website = "https://malkuthsoft.com";
        identity.copyright = "Copyright (c) 2026 Malkuth Software";
        gf::set_program_identity(identity);
        // The start order: the pack opens and its index is built on a
        // worker, started first, while Application::create connects to the
        // host (AppKit, Win32 or X11 start-up, which waits on the window
        // server) and publishes the core fonts' decode to GUI.Forms' worker
        // pool. The content is joined before the reference window is made.
        // Needed for the reference; for --screenshots, the reference is
        // skipped without it.
        const bool needs_content = !options.screenshots.empty() || reference_main;
        ContentLoad content_load{};
        content_load.pack = options.pack;
        // Declared after content_load, which its entry borrows: joined first.
        stxlib::Thread content_worker = needs_content ? start_content_load(content_load) : stxlib::Thread{};
        // The application: its theme is GUI.Theme in Color (PROPOSAL,
        // claude/pr-control-bar-proposal: the browser bar's navigation keys
        // are GUI.Theme's) with Pocket Reference's package, which may name
        // the page's parts. A run
        // that draws off screen and exits (--screenshots, --capture) shows no
        // window, so it does not connect to the host.
        gf::ApplicationConfig config{};
        config.connect_host = options.screenshots.empty() && options.capture.empty();
        config.theme.base = gf::ThemeBase::gui_theme;
        config.theme.mode = gf::GuiThemeMode::color;
        config.theme.packages.push_back(pocket_reference::pocket_reference_theme());
        // The program's own control types: the plant-equipment exhibit's,
        // so the program's theme, and a user theme the program is started
        // with, may name them. The effects its sheets may name: the
        // built-in ones and the exhibit's.
        std::vector<gf::ControlAnatomy> controls;
        for (const gf::ControlAnatomy &plant : pocket_reference::exhibits::plant_control_anatomies())
            controls.push_back(plant);
        config.theme.controls = std::span<const gf::ControlAnatomy>(controls.data(), controls.size());
        config.theme.effects = &pocket_reference::exhibits::plant_effect_registry();
        // The primitives its sheets may name: the built-in ones and the
        // exhibit's liquid surface, installed too so a user theme and a
        // control's own sheet may name them.
        config.theme.primitives = &pocket_reference::exhibits::plant_primitive_registry();
        gf::install_primitive_registry(&pocket_reference::exhibits::plant_primitive_registry());
        gf::ApplicationCreateResult created = gf::Application::create(std::move(config));
        for (const gf::ThemeCompileDiagnostic &finding : created.findings)
            std::cerr << "Pocket Reference theme: " << finding.code << ' ' << finding.file << ':' << finding.line
                      << ':' << finding.column << ' ' << finding.detail << '\n';
        if (!created)
            throw std::runtime_error("Cannot create the application.");
        // The pack's content, from the worker.
        std::shared_ptr<const pocket_reference::ReferenceContent> content;
        if (!options.screenshots.empty()) {
            try {
                content = take_content(content_load, content_worker);
            } catch (const std::exception &e) {
                std::cerr << "Pocket Reference: " << e.what() << '\n';
            }
        } else if (reference_main) {
            content = take_content(content_load, content_worker);
        }
        // A page the help pass refused shows without its body: said, so a
        // pack that writes such a page is seen; so is a figure it lacks.
        if (content != nullptr) {
            for (const gf::HelpEntryRejection &refused : (*content).rejections)
                std::cerr << "Pocket Reference: the help pass refused " << refused.stable_id << ": "
                          << gf::help_entry_refusal_name(refused.reason) << ' ' << refused.detail << '\n';
            for (const pocket_reference::ReferenceFigureName &figure : (*content).figures) {
                if (!figure.held)
                    std::cerr << "Pocket Reference: the pack lacks the figure " << figure.figure << '\n';
            }
        }
        int exit_code = 1;
        {
            gf::Application &application = *created.application;
            // Outlives the run: the main window's ready callback attaches it,
            // and its destructor takes its MCP tools back.
            pocket_reference::InterfaceLauncher launcher{std::string(main_window_id)};
            if (!options.screenshots.empty()) {
                exit_code = capture_interfaces(application, content, options);
            } else if (!reference_main) {
                gf::ApplicationWindow entry{};
                entry.stable_id = std::string(main_window_id);
                entry.model = pocket_reference::make_interface_window(
                    *chosen, pocket_reference::InterfaceOpener::bind<
                                 pocket_reference::InterfaceLauncher,
                                 &pocket_reference::InterfaceLauncher::open_from_page>(launcher));
                entry.options.title = std::string((*chosen).title) + " \u2014 Pocket Reference";
                entry.options.initial_size = (*chosen).size;
                entry.options.minimum_size = gf::Size{480.0, 320.0};
                entry.options.ready = pocket_reference::LauncherReady{&launcher};
                std::vector<gf::ApplicationWindow> entries;
                entries.push_back(std::move(entry));
                exit_code = run_windows(application, std::move(entries));
            } else {
                std::unique_ptr<pocket_reference::ReferenceWindow> window =
                    std::make_unique<pocket_reference::ReferenceWindow>(application);
                std::unique_ptr<pocket_reference::ReferenceBrowser> browser =
                    std::make_unique<pocket_reference::ReferenceBrowser>(
                        content, *(*window).reference_frame, *window,
                        pocket_reference::ReferenceBrowser::WindowUse::own);
                content.reset();
                (*browser).set_launcher(&launcher);
                (*browser).attach(options.page);
                if (!options.search.empty())
                    static_cast<void>((*browser).navigate("search:" + options.search));
                if (!options.index.empty())
                    (*browser).show_index(options.index);
                if (!options.find.empty())
                    (*browser).show_find(options.find);
                // The remembered layout, for a window the user opened without
                // naming a layout or a place; a capture neither reads the
                // setting nor changes it.
                pocket_reference::LayoutSetting setting{};
                pocket_reference::WindowLayout layout =
                    options.layout.value_or(pocket_reference::WindowLayout::reference);
                if (options.capture.empty()) {
                    setting = pocket_reference::LayoutSetting::open();
                    (*browser).set_layout_setting(&setting);
                    if (!options.layout.has_value() && !options.names_place)
                        layout = setting.kept();
                }
                (*browser).set_layout(layout);
                if (!options.capture.empty()) {
                    capture_window(*window, options.size, options.scale, options.capture);
                    exit_code = 0;
                } else {
                    gf::ApplicationWindow entry{};
                    entry.stable_id = std::string(main_window_id);
                    entry.model = std::move(window);
                    entry.options.title = "Pocket Reference";
                    entry.options.ready = pocket_reference::LauncherReady{&launcher};
                    std::vector<gf::ApplicationWindow> entries;
                    entries.push_back(std::move(entry));
                    exit_code = run_windows(application, std::move(entries));
                }
                (*browser).set_launcher(nullptr);
                browser.reset();
            }
        }
        const gf::ApplicationResult ended = gf::Application::shutdown();
        static_cast<void>(ended);
        return exit_code;
    } catch (const std::exception &e) {
        std::cerr << "Pocket Reference: " << e.what() << '\n';
        return 1;
    }
}
