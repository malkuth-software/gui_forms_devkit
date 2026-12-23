// SPDX-License-Identifier: MIT
#pragma once
// What the page mockups (mockup_pages.hpp) share: the page they stand on
// with its theme and its pictures, the ink they draw with, and the small
// parts they are composed from. Everything here is public GUI.Forms API.
//
// A page is designed 1000 units wide. MockupPage scrolls when its place is
// smaller, so a page keeps its design size and is never squeezed.
#include "../interfaces/interface_place.hpp"

#include <gui_forms/component/component_container/component_container.hpp>
#include <gui_forms/controls/anchored_overlay_layer.hpp>
#include <gui_forms/controls/button.hpp>
#include <gui_forms/controls/check_box.hpp>
#include <gui_forms/controls/drawing_surface.hpp>
#include <gui_forms/controls/flex_panel.hpp>
#include <gui_forms/controls/label.hpp>
#include <gui_forms/controls/list_view.hpp>
#include <gui_forms/controls/panel.hpp>
#include <gui_forms/controls/progress_bar.hpp>
#include <gui_forms/controls/scaled_group_box.hpp>
#include <gui_forms/controls/scaled_panel.hpp>
#include <gui_forms/controls/text_box.hpp>
#include <gui_forms/controls/track_bar.hpp>
#include <gui_forms/event/event/event.hpp>
#include <gui_forms/resources/application_resources/application_resources.hpp>
#include <gui_forms/timer/timer/timer.hpp>
#include <gui_forms/types/geometry/geometry.hpp>
#include <gui_forms/types/paint_types/paint_types.hpp>
#include <gui_forms/window/window.hpp>

#include <stxlib/optional.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace pocket_reference::mockups {

// The pages are written against GUI.Forms throughout.
using namespace gui_forms;

// The ink of the drawn parts, which hold their own colours in both schemes.
constexpr Color paper = Color::rgba(255, 255, 255);
constexpr Color rule = Color::rgba(166, 179, 191);
constexpr Color ink = Color::rgba(28, 39, 50);
constexpr Color muted = Color::rgba(91, 107, 121);
constexpr Color accent = Color::rgba(39, 116, 184);
constexpr Color green = Color::rgba(49, 139, 94);
constexpr Color orange = Color::rgba(211, 121, 42);
constexpr Color violet = Color::rgba(116, 82, 153);

using LayoutGroup = ScaledGroupBox;
using Surface = ScaledPanel;

// The pictures one page loads into its window's image registry; they leave
// the registry with the page.
class PagePictures final {
public:
    explicit PagePictures(std::shared_ptr<ApplicationResources> resources) : resources_(std::move(resources)) {}
    ~PagePictures();
    PagePictures(const PagePictures&) = delete;
    PagePictures& operator=(const PagePictures&) = delete;
    PagePictures(PagePictures&&) = delete;
    PagePictures& operator=(PagePictures&&) = delete;

    // Loads one PNG embedded by cmake/embed_text_file.cmake, whose array ends
    // with a zero that is not the picture's. Throws std::runtime_error when
    // the registry refuses it.
    [[nodiscard]] ImageId load(std::span<const unsigned char> embedded);

private:
    std::shared_ptr<ApplicationResources> resources_;
    std::vector<ImageId> loaded_{};
};

// What a page's code is given, and what the page keeps for it.
struct PageContext final {
    explicit PageContext(const InterfacePlace& place)
        : window(&place.window), open(place.open), detail(place.detail), pictures(place.window.resources()) {}

    // Outlives the page.
    Window* window;
    InterfaceOpener open;
    std::string detail;
    PagePictures pictures;
    // The page's behaviour, disposed with the page and before its pictures.
    ComponentContainer components{};
};

// The control a page mockup is: a scroller holding the page's body on the
// theme's canvas, under the pages' own theme (themes/mockups).
class MockupPage final : public Panel {
public:
    MockupPage(StableId stable_id, const InterfacePlace& place);
    // The theme, the scroller and an empty body; once, before the page's code.
    void build(std::string_view page_id);

    [[nodiscard]] const std::shared_ptr<Surface>& body() const& noexcept { return body_; }
    const std::shared_ptr<Surface>& body() const&& = delete;
    [[nodiscard]] PageContext& context() & noexcept { return context_; }

    // The body is filled. A body whose one child is a layout panel gives its
    // place to that panel, which is as tall as it measures; any other body is
    // as tall as its lowest child.
    void finish();

protected:
    // The page's behaviour ends before its controls do.
    void on_dispose() noexcept override;

private:
    PageContext context_;
    std::shared_ptr<FlexPanel> column_;
    std::shared_ptr<Surface> body_;
};

[[nodiscard]] std::shared_ptr<MockupPage> make_mockup_page(const InterfacePlace& place, std::string_view page_id);

// `overlay` stands in the window's overlay layer, outside the page's tree:
// gives it the theme `anchor` is drawn in.
void follow_page_theme(Control& overlay, const Control& anchor);

// A page label. `role_class` is a text role class of the pages' theme
// ("ink", "muted", "heading"), which holds the colour for light and dark.
[[nodiscard]] std::shared_ptr<Label> label(std::string id, std::string text, double size = 12.0,
                                           std::int32_t weight = 400, std::string_view role_class = "ink");
// The same, wrapping at word boundaries.
[[nodiscard]] std::shared_ptr<Label> wrapped_label(std::string id, std::string text, double size, std::int32_t weight,
                                                   std::string_view role_class);
[[nodiscard]] std::shared_ptr<LayoutGroup> group(std::string id, std::string title, Size design_size);

// The heading and lead line at the top of a page.
void add_page_heading(Surface& body, std::string_view stem, std::string title, std::string lead);

// Moves the children of a form document's root into `body` in document
// order, each at its authored bounds. The root is left empty.
void mount_form_children(Control& root, Surface& body);

// Whether the window holding `control` asks for reduced motion; false in no
// window.
[[nodiscard]] bool reduced_motion_for(const Control& control) noexcept;

// Lower-case ASCII copy, for matching the pages' ASCII samples.
[[nodiscard]] std::string ascii_lower(std::string_view text);

} // namespace pocket_reference::mockups
