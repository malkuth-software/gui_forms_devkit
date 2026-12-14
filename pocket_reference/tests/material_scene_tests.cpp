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
//   pending a shown frame publishes nothing;
// - Nacre's sheet is its GridPanel (layout study 9.6, stage G3): at every
//   scale and size the grid lays each part out exactly in the area it
//   declares and its wells give the frame the C++ table gave, so the
//   sheet is solved over the same geometry and draws what the table
//   version drew; the sheet is solved from rest only on a structural
//   change, never for a resize, a new scale, a library filter or pointer
//   moves, which only arm the pacer; the first frame is drawn in the
//   window's first layout, so the first one presented carries the sheet;
//   and the grid takes no input, so the pointer over empty paper stays
//   the studio's.
#include "mockups/materials/windows.hpp"

#include <lettering/lettering.hpp>

#include <gui_forms/application/application.hpp>
#include <gui_forms/controls/text_box.hpp>
#include <gui_forms/live_surface.hpp>
#include <gui_forms/types/painter/painter.hpp>
#include <gui_forms/window/window.hpp>

#include <algorithm>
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

// -- Nacre's sheet is its grid ------------------------------------------------------------

// The frame the C++ table gave the sheet: spine, lip, rim, bank, slot x
// and y, divider x and y.
constexpr std::array<float, 8> table_frame{{383, 689, 59, 412, 193, 130, 1109, 623}};
constexpr std::size_t nacre_parts = 22;
constexpr std::size_t nacre_tracks = 6;

bool same_rect(const gf::Rect& a, const gf::Rect& b) {
    return a.x == b.x && a.y == b.y && a.width == b.width && a.height == b.height;
}

std::string rect_text(const gf::Rect& r) {
    return std::to_string(r.x) + " " + std::to_string(r.y) + " " + std::to_string(r.width) + " " +
           std::to_string(r.height);
}

// Every shown part where it declares, and the frame the table gave.
void require_sheet(const pm::SceneProbe& probe, std::size_t shown, const std::string& at) {
    require(probe.laid_out.size() == shown && probe.declared.size() == shown,
            at + ": " + std::to_string(shown) + " parts are laid out (" + std::to_string(probe.laid_out.size()) +
                ")");
    for (std::size_t i = 0; i < shown; ++i) {
        require(same_rect(probe.laid_out[i], probe.declared[i]),
                at + ": part " + std::to_string(i) + " is laid out at " + rect_text(probe.laid_out[i]) +
                    ", declared " + rect_text(probe.declared[i]));
    }
    require(probe.frame == table_frame, at + ": the grid's wells give the table's frame");
}

// A frame's pixel (x, y), its four bytes as one value.
std::uint32_t pixel_at(const gf::LiveSurfaceFrame& frame, std::uint32_t x, std::uint32_t y) {
    const std::size_t offset = std::size_t(y) * std::size_t(frame.row_bytes()) + std::size_t(x) * 4U;
    std::uint32_t value = 0;
    for (std::size_t b = 0; b < 4U; ++b) {
        value = (value << 8U) | std::to_integer<std::uint32_t>(frame.pixels()[offset + b]);
    }
    return value;
}

// Its client point at paper position (x, y): the page fitted uniformly
// and centred.
gf::Point paper_point(const gf::Rect& client, double x, double y) {
    const double unit = std::min(client.width / 1536.0, client.height / 1024.0);
    return {(client.width - 1536.0 * unit) / 2 + x * unit, (client.height - 1024.0 * unit) / 2 + y * unit};
}

void test_nacre_sheet_is_its_grid() {
    std::unique_ptr<gf::Window> window = pm::make_nacre();
    // The first layout drew the first frame: with no posted work run, a
    // presenter already takes a frame, and it is the lit, printed page,
    // not one colour.
    {
        const pm::SceneProbe first = pm::probe(*window);
        require(first.published >= 1, "nacre: the first layout publishes the first frame");
        const int presenter = 0;
        const gf::LiveSurfaceFrame frame = (*first.surface).acquire_for_presentation(&presenter);
        require(static_cast<bool>(frame), "nacre: the first frame is there to present");
        require(first.material_resets == 1, "nacre: the first frame carries the solved sheet");
        const std::uint32_t corner = pixel_at(frame, 0, 0);
        std::size_t differing = 0, sampled = 0;
        for (std::uint32_t y = 0; y < frame.height(); y += 16U) {
            for (std::uint32_t x = 0; x < frame.width(); x += 16U) {
                ++sampled;
                if (pixel_at(frame, x, y) != corner) {
                    ++differing;
                }
            }
        }
        require(differing * 20U > sampled, "nacre: the first frame is the drawn page, not an empty fill (" +
                                                std::to_string(differing) + " of " + std::to_string(sampled) +
                                                " samples differ)");
        (*first.surface).notify_presented(frame.generation(), gf::LiveDisplayTiming{});
    }
    const std::array<double, 3> scales{{1.0, 1.5, 2.0}};
    for (const double scale : scales) {
        relayout(*window, scale);
        const std::string at = "nacre at " + std::to_string(int(scale * 100)) + "%";
        const pm::SceneProbe probe = pm::probe(*window);
        require(probe.material_resets == 1, at + ": the sheet is solved from rest once, at its first layout (" +
                                                std::to_string(probe.material_resets) + ")");
        require_sheet(probe, nacre_parts, at);
    }
    // A new size scales the page; the sheet's structure is the same.
    (*window).resize(gf::Size{1000, 640});
    (*window).perform_layout();
    static_cast<void>((*window).drain_posted_work());
    require(pm::probe(*window).material_resets == 1, "nacre resized: the sheet is not solved again");
    require_sheet(pm::probe(*window), nacre_parts, "nacre resized");

    // A filter moves the shown recordings into the first rows.
    const gf::Control::Ptr found = (*window).find("library.search");
    require(found != nullptr, "nacre: the library search is found");
    gf::TextBox& search = static_cast<gf::TextBox&>(*found);
    search.text = std::string("pool");
    (*window).perform_layout();
    static_cast<void>((*window).drain_posted_work());
    require_sheet(pm::probe(*window), nacre_parts - nacre_tracks + 1, "nacre filtered");
    search.text = std::string{};
    (*window).perform_layout();
    static_cast<void>((*window).drain_posted_work());
    require_sheet(pm::probe(*window), nacre_parts, "nacre unfiltered");
    require(pm::probe(*window).material_resets == 1, "nacre: a library filter does not solve the sheet again");

    // Pointer moves across empty paper, where only the grid lies under the
    // pointer: the studio's surface keeps the pointer (no exit or entry),
    // the pacer grants at most one step with no frame shown, and nothing
    // is solved. Paper row 150, columns 1150 to 1450, holds no part.
    const gf::Rect client = pm::probe(*window).client;
    pointer(*window, gf::PointerAction::move, paper_point(client, 1150, 150));
    const pm::SceneProbe before = pm::probe(*window);
    for (int i = 1; i <= 60; ++i) {
        pointer(*window, gf::PointerAction::move, paper_point(client, 1150 + 5.0 * i, 150));
    }
    const pm::SceneProbe moved = pm::probe(*window);
    require(moved.pointer_entries == before.pointer_entries && moved.pointer_exits == before.pointer_exits,
            "nacre: over empty paper the grid takes no input; the studio sees no exit or entry");
    require(moved.steps <= before.steps + 1, "nacre: with no frame shown, pointer moves grant at most one step");
    require(moved.material_resets == before.material_resets, "nacre: pointer moves do not solve the sheet");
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
        test_nacre_sheet_is_its_grid();
    } catch (const std::exception& e) {
        std::cerr << "material scene tests: " << e.what() << '\n';
        return 1;
    }
    std::cout << "material scene tests passed\n";
    return 0;
}
