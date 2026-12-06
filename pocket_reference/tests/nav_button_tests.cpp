// SPDX-License-Identifier: MIT
// Pocket Reference's round Back and Forward buttons (owner's report on the
// 1.0.6 toolbar, 2026-11-25, defects/2026-11-25-back-button-active.png): the
// enabled Back button, hot or pressed, showed its blue ring as separate arcs
// with gaps, a dashed look. The base theme's push-button bevel (keylines,
// one colour per box edge) was drawn on the circle, and the toolkit splits a
// rounded box's edge colours at the 45-degree lines, so the ring broke into
// light and dark quadrants. The theme package now names no keylines.
//
// Each state (rest, hot, pressed, focused, focused and hot, disabled) is
// drawn off screen at 1x and 2x through the program's own theme, and the
// ring is checked: continuous (the ink in every sector of the ring is about
// the same), inside the button (nothing drawn past the circle's
// corners), and concentric (left and right mirror each other pixel for
// pixel, rings included).
#include "pocket_reference_theme.hpp"  // generated from themes/pocket_reference

#include <gui_forms/application/application.hpp>
#include <gui_forms/capture/offscreen_raster/offscreen_raster.hpp>
#include <gui_forms/capture/specimen_states/specimen_states.hpp>
#include <gui_forms/controls/button.hpp>
#include <gui_forms/controls/panel.hpp>
#include <gui_forms/window/window.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace gf = gui_forms;

void require(bool condition, const std::string &message) {
    if (!condition)
        throw std::runtime_error(message);
}

constexpr double button_size = 28.0;
constexpr double capture_margin = 4.0;
constexpr double pi = 3.14159265358979323846;

// One state to draw: none for rest; two for focused and hot.
struct ButtonState final {
    const char *name;
    std::array<gf::AnatomyState, 2> states;
    std::size_t count;
};

constexpr std::array<ButtonState, 6> button_states{{
    {"rest", {gf::AnatomyState::normal, gf::AnatomyState::normal}, 0U},
    {"hot", {gf::AnatomyState::hot, gf::AnatomyState::normal}, 1U},
    {"pressed", {gf::AnatomyState::pressed, gf::AnatomyState::normal}, 1U},
    {"focused", {gf::AnatomyState::focused, gf::AnatomyState::focus_visible}, 2U},
    {"focused-hot", {gf::AnatomyState::focus_visible, gf::AnatomyState::hot}, 2U},
    {"disabled", {gf::AnatomyState::disabled, gf::AnatomyState::normal}, 1U},
}};

// Pixel (`column`, `row`) of a capture as luminance, 0 to 255; outside the
// capture, white.
double pixel_luminance(const gf::WindowCapture &capture, long column, long row) {
    if (column < 0 || row < 0 || column >= static_cast<long>(capture.pixel_width) ||
        row >= static_cast<long>(capture.pixel_height))
        return 255.0;
    const std::size_t at = (static_cast<std::size_t>(row) * capture.pixel_width + static_cast<std::size_t>(column)) * 4U;
    const double blue = static_cast<double>(std::to_integer<unsigned>(capture.bgra[at]));
    const double green = static_cast<double>(std::to_integer<unsigned>(capture.bgra[at + 1U]));
    const double red = static_cast<double>(std::to_integer<unsigned>(capture.bgra[at + 2U]));
    return 0.2126 * red + 0.7152 * green + 0.0722 * blue;
}

// The luminance of the pixel that holds point (`x`, `y`), device pixels.
double luminance(const gf::WindowCapture &capture, double x, double y) {
    return pixel_luminance(capture, std::lround(std::floor(x)), std::lround(std::floor(y)));
}

// The darkest pixel along the ray at `angle` from the centre, between
// radii `from` and `to` (device pixels), and the radius it is at.
struct Darkest final {
    double value{255.0};
    double radius{};
};

Darkest darkest_along(const gf::WindowCapture &capture, double centre, double angle, double from, double to) {
    Darkest found{};
    const double step = 0.25;
    for (double radius = from; radius <= to; radius += step) {
        const double value =
            luminance(capture, centre + radius * std::cos(angle), centre - radius * std::sin(angle));
        if (value < found.value) {
            found.value = value;
            found.radius = radius;
        }
    }
    return found;
}

// Where the ink lies along the ray at `angle` between radii `from` and
// `to` (device pixels): the mean radius, each sample weighted by how much
// darker it is than the lighter of the two ends; -1 when there is no ink.
// The darkest sample does not say where a ring is at 1x: a one-unit stroke
// on a whole-unit line covers two pixels by half each, and the first of two
// equal pixels wins, so the darkest radius jumps by a pixel with the angle.
// The weighted mean sits between the two pixels whichever way the ray runs.
double ink_centre_along(const gf::WindowCapture &capture, double centre, double angle, double from, double to) {
    const double step = 0.05;
    const double inside = luminance(capture, centre + from * std::cos(angle), centre - from * std::sin(angle));
    const double outside = luminance(capture, centre + to * std::cos(angle), centre - to * std::sin(angle));
    const double base = std::max(inside, outside);
    double weight = 0.0;
    double moment = 0.0;
    for (double radius = from; radius <= to; radius += step) {
        const double ink =
            std::max(0.0, base - luminance(capture, centre + radius * std::cos(angle), centre - radius * std::sin(angle)));
        weight += ink;
        moment += ink * radius;
    }
    if (weight <= 0.0)
        return -1.0;
    return moment / weight;
}

// The ink in one sector of the annulus between radii `from` and `to`
// (device pixels) and angles `first` to `last` (radians): how much darker
// than the lighter of the sector's two edges (its mean inner and mean outer
// luminance) the image is, integrated over the sector's area in polar
// coordinates (each sample weighted by its radius) and divided by the
// sector's arc length at its middle radius, so the result is in luminance
// levels x device pixels of ring width, the same at any sector size.
//
// An area, not a ray: an antialiased edge spreads a pixel's coverage over
// its neighbours but keeps the total, so the ink in an area is the same
// whichever way the ring crosses the pixel grid. A ray does not keep it: at
// 1x it crosses one pixel of the ring on the axes and parts of two or three
// near the diagonals, so a ring drawn evenly gave from 108 to 180 along
// rays (the measure the area replaces).
double ink_in_sector(const gf::WindowCapture &capture, double centre, double first, double last, double from,
                     double to) {
    constexpr std::size_t angle_samples = 24U;
    const double radius_step = 0.05;
    const std::size_t radius_samples = static_cast<std::size_t>(std::ceil((to - from) / radius_step));
    const double angle_step = (last - first) / static_cast<double>(angle_samples);
    const double radius_width = (to - from) / static_cast<double>(radius_samples);

    double inner = 0.0;
    double outer = 0.0;
    for (std::size_t a = 0U; a < angle_samples; ++a) {
        const double angle = first + angle_step * (static_cast<double>(a) + 0.5);
        inner += luminance(capture, centre + from * std::cos(angle), centre - from * std::sin(angle));
        outer += luminance(capture, centre + to * std::cos(angle), centre - to * std::sin(angle));
    }
    const double base = std::max(inner, outer) / static_cast<double>(angle_samples);

    double ink = 0.0;
    for (std::size_t a = 0U; a < angle_samples; ++a) {
        const double angle = first + angle_step * (static_cast<double>(a) + 0.5);
        for (std::size_t r = 0U; r < radius_samples; ++r) {
            const double radius = from + radius_width * (static_cast<double>(r) + 0.5);
            const double value =
                luminance(capture, centre + radius * std::cos(angle), centre - radius * std::sin(angle));
            ink += std::max(0.0, base - value) * radius;
        }
    }
    const double area_ink = ink * angle_step * radius_width;
    const double arc_length = (last - first) * (from + to) / 2.0;
    return area_ink / arc_length;
}

void check_ring(const gf::WindowCapture &capture, const ButtonState &state, double scale) {
    const std::string where = std::string(state.name) + " at " + std::to_string(scale) + "x: ";
    require(capture.pixel_width > 0U && capture.bgra.size() >= capture.pixel_width * capture.pixel_height * 4U,
            where + "no pixels");
    // The capture holds the button and its margin, so the button's centre
    // is at the middle of it.
    const double centre = (capture_margin + button_size / 2.0) * scale;
    const double ring = button_size / 2.0 * scale;
    const double paper = luminance(capture, 1.0, 1.0);

    // Continuous: the ring's ink, in 32 sectors of 11.25 degrees, varies
    // little round the circle. The ink, not the darkest pixel, and over an
    // area, not along a ray (ink_in_sector says why): at 1x the ring is one
    // device pixel wide and antialiased, so its peak darkness and the ink a
    // single ray crosses both depend on where the circle crosses the pixel
    // grid, while the ink in an area does not. A bevel split into quadrants
    // or a dashed stroke leaves sectors with far less ink, or none (a
    // 10-degree gap took a 1x sector to 0.54 of the most; a lightened
    // quadrant to 0.37; the even ring stays above 0.89).
    std::vector<double> inks;
    constexpr std::size_t sectors = 32U;
    for (std::size_t index = 0U; index < sectors; ++index) {
        const double first = 2.0 * pi * static_cast<double>(index) / static_cast<double>(sectors);
        const double last = 2.0 * pi * static_cast<double>(index + 1U) / static_cast<double>(sectors);
        // Keep to the upper half: below the gloss line the fill is a darker
        // blue, which the annulus's inner edge takes in as ink, and the
        // shadow sits under the bottom.
        if (std::sin((first + last) / 2.0) < 0.0)
            continue;
        inks.push_back(ink_in_sector(capture, centre, first, last, ring - 1.75 * scale, ring + 1.0 * scale));
    }
    const double most = *std::max_element(inks.begin(), inks.end());
    const double least = *std::min_element(inks.begin(), inks.end());
    // The border is about 120 levels darker than the paper over one unit:
    // about 120 x scale of ink. A third of that is the loss allowed.
    require(least >= 40.0 * scale, where + "the ring is missing somewhere round the circle (ink " +
                                       std::to_string(least) + ")");
    require(most - least <= most / 3.0, where + "the ring is not continuous (its ink runs from " +
                                            std::to_string(least) + " to " + std::to_string(most) + ")");

    // Inside: past the circle, toward the button's corners, only the paper
    // (the contact shadow stays under the bottom edge).
    const std::array<double, 2> upper_corners{{3.0 * pi / 4.0, pi / 4.0}};
    for (const double angle : upper_corners) {
        const Darkest outside = darkest_along(capture, centre, angle, ring + 1.5 * scale, ring * std::sqrt(2.0));
        require(paper - outside.value <= 12.0, where + "something is drawn outside the ring, in the button's corner");
    }

    // A focus ring is a circle inside the ring: where its ink lies is the
    // same radius, within a device pixel, along every ray (a square ring's
    // is further out on the diagonals by a factor of the square root of
    // two). The window starts past the chevron and ends inside the outer
    // ring. Measured by the ink's mean radius (ink_centre_along says why
    // not the darkest pixel).
    if (state.count > 0U && (state.states[0] == gf::AnatomyState::focused ||
                             state.states[0] == gf::AnatomyState::focus_visible)) {
        const std::array<double, 5> rays{{0.0, pi / 4.0, pi / 2.0, 3.0 * pi / 4.0, pi}};
        std::vector<double> radii;
        for (const double angle : rays)
            radii.push_back(ink_centre_along(capture, centre, angle, ring - 5.0 * scale, ring - 1.5 * scale));
        require(*std::min_element(radii.begin(), radii.end()) > 0.0, where + "the focus ring is missing on a ray");
        const double outermost = *std::max_element(radii.begin(), radii.end());
        const double innermost = *std::min_element(radii.begin(), radii.end());
        require(outermost - innermost <= 1.0, where + "the focus ring is not a circle concentric with the ring (" +
                                                  std::to_string(innermost) + " to " + std::to_string(outermost) + ")");
    }

    // Concentric: the left half mirrors the right, pixel for pixel, the ring
    // and any focus ring inside it included. The button's centre is on a
    // pixel boundary at every whole scale (18 device pixels in at 1x, 36 at
    // 2x), so column c's mirror is column 2 x centre - 1 - c, exactly. The
    // check used to mirror sampled points (x on the right, 2 x centre - x - 1
    // on the left), which lands on the mirror column only when x is a whole
    // number; at a half (radius steps of 0.5) it lands one column further
    // out.
    //
    // The renderer rounds each edge of a stroke to a whole device pixel,
    // halves upward, so a one-unit stroke centred on a whole unit (the
    // theme's focus ring, inset 3) lands on the pixel right of and below its
    // line at 1x: its circle's centre was half a pixel right of and below
    // the face's, column 21 row 7 read 155 and its mirror 195. The theme
    // now authors the ring 4 units inside the face, so its edges are whole
    // units, whole pixels at 1x and 2x, and nothing rounds.
    {
        const double doubled = 2.0 * centre;
        require(std::abs(doubled - std::round(doubled)) < 1e-9, where + "the centre is not on a pixel boundary");
        const long mirror_sum = std::lround(doubled) - 1L;
        const long middle = std::lround(centre);
        const long reach = std::lround(std::ceil(ring + 1.0 * scale));
        for (long row = middle - reach; row < middle + reach; ++row) {
            for (long column = middle; column < middle + reach; ++column) {
                const double right = pixel_luminance(capture, column, row);
                const double left = pixel_luminance(capture, mirror_sum - column, row);
                require(std::abs(right - left) <= 40.0,
                        where + "the rings are not concentric (left and right differ: column " +
                            std::to_string(column) + " row " + std::to_string(row) + " is " + std::to_string(right) +
                            ", its mirror column " + std::to_string(mirror_sum - column) + " is " +
                            std::to_string(left) + ")");
            }
        }
    }
    // And top to bottom: the outer ring's darkest radius is the same above
    // and below, within a device pixel.
    const Darkest top = darkest_along(capture, centre, pi / 2.0, ring - 2.0 * scale, ring + 0.5 * scale);
    const Darkest bottom = darkest_along(capture, centre, -pi / 2.0, ring - 2.0 * scale, ring + 0.5 * scale);
    require(std::abs(top.radius - bottom.radius) <= 1.0, where + "the ring is not a circle top to bottom");
}

std::optional<gf::WindowCapture> draw_state(gf::Application &application, gf::OffscreenRaster &raster,
                                            const ButtonState &state, double scale) {
    std::shared_ptr<gf::Panel> root = gf::make_control<gf::Panel>(gf::StableId("root"));
    std::shared_ptr<gf::Button> button = gf::make_control<gf::Button>(gf::StableId("reference.back"));
    static_cast<void>((*button).add_class("nav-round"));
    (*button).set_requested_bounds(gf::Rect{12.0, 12.0, button_size, button_size});
    (*root).add_child(button);
    gf::Window window(application, root, gf::Size{60.0, 60.0});
    gf::OffscreenAttachment attached(raster, window);
    for (std::size_t index = 0U; index < state.count; ++index) {
        const gf::SpecimenStateResult shown = gf::show_specimen_state(*button, state.states[index]);
        require(shown.route != gf::SpecimenStateRoute::refused, std::string(state.name) + ": state refused");
    }
    window.perform_layout();
    gf::OffscreenCaptureOptions options{};
    options.scale = scale;
    options.margin = capture_margin;
    return attached.capture_control(button, options);
}

void test_round_button_ring_in_every_state() {
    gf::ApplicationConfig config{};
    config.theme.base = gf::ThemeBase::windows_professional;
    config.theme.packages.push_back(pocket_reference::pocket_reference_theme());
    // Off screen only: no host start.
    config.connect_host = false;
    gf::ApplicationCreateResult created = gf::Application::create(std::move(config));
    require(static_cast<bool>(created), "cannot create the application");
    gf::OffscreenRasterCreateResult made = gf::OffscreenRaster::create();
    std::unique_ptr<gf::OffscreenRaster> raster = made.take_raster();
    require(raster != nullptr, "cannot make the off-screen raster");
    const std::array<double, 2> scales{{1.0, 2.0}};
    for (const ButtonState &state : button_states) {
        for (const double scale : scales) {
            const std::optional<gf::WindowCapture> capture = draw_state(*created.application, *raster, state, scale);
            require(capture.has_value(), std::string(state.name) + ": the capture failed");
            check_ring(*capture, state, scale);
        }
    }
    // Every window has ended (each in draw_state); the raster goes before
    // the library ends, as main.cpp ends it.
    raster.reset();
    static_cast<void>(gf::Application::shutdown());
}

} // namespace

int main() {
    try {
        test_round_button_ring_in_every_state();
        std::cout << "pocket_reference_nav_button_tests: all tests passed\n";
        return EXIT_SUCCESS;
    } catch (const std::exception &error) {
        std::cerr << "pocket_reference_nav_button_tests: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
