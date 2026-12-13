// SPDX-License-Identifier: MIT
// Pocket Reference's material scenes (Nacre's studio and Euclid's desk),
// three classes:
// - no asset of a theme or a material scene is a baked raster at a fixed
//   scale: every file under the scenes' assets and theme packages is
//   vector, text, audio or font, and none carries a raster's signature;
// - each scene renders at 100%, 150% and 200%: its live surface is the
//   client rectangle in device pixels, and every label is GUI.Forms text,
//   drawn by the painter's text call at a logical size that does not
//   depend on the scale;
// - Euclid's frames are paced by its surface's pacer and run only while
//   frames are shown: input with no frame shown publishes at most one
//   frame, each shown frame grants at most one more, and with nothing
//   pending a shown frame publishes nothing.
#include "mockups/materials/windows.hpp"

#include <lettering/lettering.hpp>

#include <gui_forms/application/application.hpp>
#include <gui_forms/live_surface.hpp>
#include <gui_forms/types/painter/painter.hpp>
#include <gui_forms/window/window.hpp>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace gf = gui_forms;
namespace fs = std::filesystem;
namespace pm = pocket_reference::materials;

void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

// -- no baked rasters -------------------------------------------------------------------

// What a scene or a theme may ship: vector drawings, text (licences,
// sheets, manifests), audio, fonts and the package's own scripts.
const std::set<std::string> allowed_extensions{".svg", ".txt", ".md",  ".css", ".json", ".ogg",
                                               ".wav", ".flac", ".ttf", ".otf", ".py"};

// The leading bytes of the raster formats a baked image would come in.
bool raster_signature(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    std::array<unsigned char, 12> head{};
    in.read(reinterpret_cast<char*>(head.data()), static_cast<std::streamsize>(head.size()));
    const std::size_t got = static_cast<std::size_t>(in.gcount());
    struct Magic {
        std::array<unsigned char, 4> bytes;
        std::size_t length;
    };
    const std::array<Magic, 7> magics{{{{0x89, 'P', 'N', 'G'}, 4},
                                       {{0xFF, 0xD8, 0xFF, 0}, 3},
                                       {{'G', 'I', 'F', '8'}, 4},
                                       {{'B', 'M', 0, 0}, 2},
                                       {{'I', 'I', 0x2A, 0}, 3},
                                       {{'M', 'M', 0, 0x2A}, 4},
                                       {{'R', 'I', 'F', 'F'}, 4}}};
    for (const Magic& m : magics) {
        if (got < m.length) {
            continue;
        }
        bool same = true;
        for (std::size_t i = 0; i < m.length; ++i) {
            same = same && head[i] == m.bytes[i];
        }
        // RIFF is WebP only with its form type; a RIFF WAVE is audio.
        if (same && m.bytes[0] == 'R') {
            same = got >= 12 && head[8] == 'W' && head[9] == 'E' && head[10] == 'B' && head[11] == 'P';
        }
        if (same) {
            return true;
        }
    }
    return false;
}

void test_no_asset_is_a_baked_raster() {
    const fs::path root(POCKET_REFERENCE_SOURCE_DIR);
    const std::array<fs::path, 2> folders{{root / "assets" / "materials", root / "themes"}};
    std::size_t seen = 0;
    for (const fs::path& folder : folders) {
        require(fs::is_directory(folder), folder.string() + ": the folder exists");
        for (const fs::directory_entry& entry : fs::recursive_directory_iterator(folder)) {
            if (!entry.is_regular_file()) {
                continue;
            }
            ++seen;
            const fs::path& file = entry.path();
            const std::string name = file.lexically_relative(root).generic_string();
            require(allowed_extensions.contains(file.extension().string()),
                    name + ": a theme or scene asset is vector, text, audio or font, never a baked bitmap or mask");
            require(!raster_signature(file), name + ": carries a raster image's signature");
        }
    }
    require(seen > 0, "the asset folders hold files");
}

// -- device pixels and GUI.Forms text ---------------------------------------------------

// A painter that records what is drawn: text through the text call, and
// any image (a baked label would arrive as one).
class CountingPainter final : public gf::Painter {
  public:
    std::size_t texts = 0, images = 0;
    std::vector<double> sizes;
    void save() override {}
    void restore() override {}
    void translate(gf::Point) override {}
    void clip_rect(gf::Rect) override {}
    void fill_rect(gf::Rect, gf::Color) override {}
    void stroke_rect(gf::Rect, gf::Color, double) override {}
    void draw_line(gf::Point, gf::Point, gf::Color, double) override {}
    void draw_text_utf8(gf::Point, std::string_view text, gf::FontSpec font, gf::Color) override {
        require(!text.empty(), "a label draws text");
        ++texts;
        sizes.push_back(font.size);
    }
    void draw_image(gf::ImageId, gf::Rect, double) override { ++images; }
    [[nodiscard]] gf::SizeF measure(std::string_view, const gf::FontSnapshot&,
                                    const gf::StringFormatSnapshot&) const override {
        return gf::SizeF{};
    }
};

// A new scale and a new size, so the whole tree is arranged again.
void relayout(gf::Window& window, double scale) {
    window.set_scale(scale);
    window.resize(gf::Size{1200, 800});
    window.perform_layout();
    static_cast<void>(window.drain_posted_work());
}

void test_scene_renders_at_device_pixels(const char* name, std::unique_ptr<gf::Window> (*make)()) {
    const std::array<double, 3> scales{{1.0, 1.5, 2.0}};
    std::vector<double> first;
    for (const double scale : scales) {
        std::unique_ptr<gf::Window> window = make();
        require(window != nullptr, std::string(name) + ": the window is made");
        relayout(*window, scale);
        const pm::SceneProbe probe = pm::probe(*window);
        const std::string at = std::string(name) + " at " + std::to_string(int(scale * 100)) + "%";
        require(probe.surface != nullptr && probe.lettering != nullptr, at + ": a scene with a surface and lettering");
        const std::uint32_t w = std::uint32_t(std::lround(probe.client.width * scale));
        const std::uint32_t h = std::uint32_t(std::lround(probe.client.height * scale));
        require(probe.device_width == w && probe.device_height == h,
                at + ": the surface is the client rectangle in device pixels (" + std::to_string(probe.device_width) +
                    " x " + std::to_string(probe.device_height) + " for " + std::to_string(w) + " x " +
                    std::to_string(h) + ")");
        require(probe.labels >= 12, at + ": the scene is lettered");
        material_text::Lettering& lettering = static_cast<material_text::Lettering&>(*probe.lettering);
        CountingPainter painter;
        lettering.on_paint(painter, lettering.client_rectangle());
        require(painter.images == 0, at + ": no label is an image");
        require(painter.texts == probe.labels && lettering.drawn() == probe.labels,
                at + ": every label is drawn by the text engine");
        // Logical sizes: the window's scale reaches text through the text
        // engine, never through the label's size.
        if (first.empty()) {
            first = painter.sizes;
        } else {
            require(painter.sizes.size() == first.size(), at + ": the same labels at every scale");
            for (std::size_t i = 0; i < first.size(); ++i) {
                require(std::abs(painter.sizes[i] - first[i]) < 1e-9, at + ": label sizes are logical");
            }
        }
        window.reset();
    }
}

// -- Euclid's pacing ----------------------------------------------------------------------

// Stands in for the window's presenter: takes the newest frame and reports
// it shown, which wakes the pacer.
void show_frame(gf::LiveSurface& surface, gf::Window& window, const void* presenter) {
    const gf::LiveSurfaceFrame frame = surface.acquire_for_presentation(presenter);
    if (frame) {
        surface.notify_presented(frame.generation(), gf::LiveDisplayTiming{});
    }
    static_cast<void>(window.drain_posted_work());
}

void pointer(gf::Window& window, gf::PointerAction action, gf::Point at) {
    gf::PointerEvent e{};
    e.action = action;
    e.button = action == gf::PointerAction::move ? gf::PointerButton::none : gf::PointerButton::primary;
    e.position = at;
    e.click_count = action == gf::PointerAction::down ? 1U : 0U;
    static_cast<void>(window.dispatch_pointer(e));
    static_cast<void>(window.drain_posted_work());
}

void test_euclid_is_paced_and_rests() {
    std::unique_ptr<gf::Window> window = pm::make_euclid();
    relayout(*window, 1.0);
    const pm::SceneProbe before = pm::probe(*window);
    require(before.published >= 1, "the desk draws its first frame at layout");
    // A drag of 60 moves with no frame shown: the pacer grants at most one.
    gf::Point at = before.vertex;
    pointer(*window, gf::PointerAction::down, at);
    for (int i = 0; i < 60; ++i) {
        at.x += 2;
        at.y += 1;
        pointer(*window, gf::PointerAction::move, at);
    }
    const pm::SceneProbe dragged = pm::probe(*window);
    require(dragged.published <= before.published + 1, "with no frame shown, a drag publishes at most one frame");
    require(dragged.steps <= before.steps + 1, "with no frame shown, the pacer grants at most one step");
    // Each shown frame grants at most one more; the drag's work is drawn.
    const int presenter = 0;
    std::size_t published = dragged.published;
    for (int i = 0; i < 4; ++i) {
        show_frame(*dragged.surface, *window, &presenter);
        const pm::SceneProbe now = pm::probe(*window);
        require(now.published <= published + 1, "a shown frame grants at most one frame");
        published = now.published;
    }
    pointer(*window, gf::PointerAction::up, at);
    for (int i = 0; i < 3; ++i) {
        show_frame(*dragged.surface, *window, &presenter);
    }
    // At rest: shown frames publish nothing.
    const pm::SceneProbe rest = pm::probe(*window);
    for (int i = 0; i < 4; ++i) {
        show_frame(*dragged.surface, *window, &presenter);
    }
    require(pm::probe(*window).published == rest.published, "at rest the desk publishes nothing");
    window.reset();
}

} // namespace

int main() {
    pm::set_directory(POCKET_MATERIALS_TEST_DIR);
    try {
        test_no_asset_is_a_baked_raster();
        gf::ApplicationConfig config{};
        config.theme.base = gf::ThemeBase::windows_professional;
        // Off screen only: no host start.
        config.connect_host = false;
        gf::ApplicationCreateResult created = gf::Application::create(std::move(config));
        require(static_cast<bool>(created), "cannot create the application");
        test_scene_renders_at_device_pixels("euclid", &pm::make_euclid);
        test_scene_renders_at_device_pixels("nacre", &pm::make_nacre);
        test_euclid_is_paced_and_rests();
    } catch (const std::exception& e) {
        std::cerr << "material scene tests: " << e.what() << '\n';
        return 1;
    }
    std::cout << "material scene tests passed\n";
    return 0;
}
