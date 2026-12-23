// SPDX-License-Identifier: MIT
#include "mockup_page.hpp"

#include "mockups_theme_package.hpp"

#include <gui_forms/controls/block_panel.hpp>
#include <gui_forms/controls/grid_panel.hpp>
#include <gui_forms/engine/effect_registry/effect_registry.hpp>
#include <gui_forms/layout/style/layout_style.hpp>
#include <gui_forms/theme/familiar_themes/familiar_themes.hpp>
#include <gui_forms/theme/stock_anatomies/stock_anatomies.hpp>
#include <gui_forms/theme/theme_compiler/theme_compiler.hpp>

#include <cstdio>
#include <stdexcept>

namespace pocket_reference::mockups {
namespace {

constexpr double page_width = 1000.0;
constexpr double least_page_height = 660.0;
// The space under the lowest child of a page placed by bounds.
constexpr double page_foot = 16.0;

[[nodiscard]] SizeValue definite(double length) {
    LengthPercentage value{};
    value.length = LogicalLength{length};
    const SizeValue size{SizeKind::length_percentage, value};
    return size;
}

// An item that keeps the size it is given: it neither grows nor shrinks.
[[nodiscard]] FlexItemLayout fixed_item(SizeValue width, SizeValue height) {
    FlexItemLayout layout{};
    layout.flex.grow = FlexFactor{0.0};
    layout.flex.shrink = FlexFactor{0.0};
    layout.width = width;
    layout.height = height;
    return layout;
}

// The layout panel that is the whole of `body`, or null.
[[nodiscard]] Control::Ptr flowing_content(const Surface& body) {
    if (body.child_count() != 1U) {
        return {};
    }
    const Control::Ptr only = body.child_at(0U);
    const bool flows = std::dynamic_pointer_cast<FlexPanel>(only) != nullptr ||
                       std::dynamic_pointer_cast<GridPanel>(only) != nullptr ||
                       std::dynamic_pointer_cast<BlockPanel>(only) != nullptr;
    return flows ? only : Control::Ptr{};
}

// The pages' theme over GUI.Theme, in the window's resources. Null, and the
// page keeps the window's theme, when the package is refused.
[[nodiscard]] std::shared_ptr<const Theme> compile_page_theme(ApplicationResources& resources) {
    const GuiThemeSeed seed{};
    ThemeCompileOptions options{};
    options.base = ThemeBase::gui_theme;
    options.controls = stock_control_anatomies();
    options.effects = &built_in_effect_registry();
    options.accent_seeding.derivation = ThemeAccentDerivation::gui_theme;
    options.accent_seeding.mode = seed.mode;
    options.system_colours.accent.set(seed.accent);
    const ThemeCompileResult compiled =
        resources.compile_theme_package(mockups_theme_package(), ThemeLibrary{}, options);
    if (!compiled.succeeded()) {
        for (const ThemeCompileDiagnostic& finding : compiled.diagnostics()) {
            const std::string line = format_theme_diagnostic(finding);
            std::fprintf(stderr, "Pocket Reference: %s\n", line.c_str());
        }
        return {};
    }
    return compiled.theme();
}

} // namespace

PagePictures::~PagePictures() {
    for (const ImageId image : loaded_) {
        static_cast<void>((*resources_).remove_image(image));
    }
}

ImageId PagePictures::load(std::span<const unsigned char> embedded) {
    const ImageLoadResult result =
        (*resources_).load_png(std::as_bytes(embedded.first(embedded.size() - 1U)));
    if (!result) {
        throw std::runtime_error("Pocket Reference cannot load a mockup's picture");
    }
    loaded_.push_back(result.image);
    return result.image;
}

MockupPage::MockupPage(StableId stable_id, const InterfacePlace& place)
    : Panel(std::move(stable_id)), context_(place) {}

void MockupPage::build(std::string_view page_id) {
    margin = Insets{};
    auto_scroll = false;
    const std::shared_ptr<const Theme> theme = compile_page_theme(*(*context_.window).resources());
    if (theme) {
        set_theme_override(theme);
    }
    const std::string stem = "mockup.page." + std::string(page_id);
    // The scroller is itself a column, so the page is laid out at the height
    // its own flow measures, whatever the scroller's height.
    const std::shared_ptr<FlexPanel> scroller = make_control<FlexPanel>(StableId(stem + ".viewport"));
    (*scroller).flex_direction = FlexDirection::column;
    (*scroller).align_items = LayoutAlignment::flex_start;
    (*scroller).auto_scroll = true;
    (*scroller).margin = Insets{};
    (*scroller).dock = DockStyle::fill;
    static_cast<void>((*scroller).add_class("shell-canvas"));
    column_ = make_control<FlexPanel>(StableId(stem + ".column"));
    static_cast<void>((*column_).add_class("shell-canvas"));
    (*column_).flex_direction = FlexDirection::column;
    (*column_).align_items = LayoutAlignment::flex_start;
    (*column_).auto_scroll = false;
    (*column_).margin = Insets{};
    (*scroller).add_child(column_);
    (*scroller).set_item_layout(*column_, fixed_item(definite(page_width), SizeValue{}));
    body_ = make_control<Surface>(StableId(stem + ".body"), Size{page_width, least_page_height});
    static_cast<void>((*body_).add_class("shell-canvas"));
    (*column_).add_child(body_);
    add_child(scroller);
}

void MockupPage::finish() {
    const Control::Ptr flow = flowing_content(*body_);
    if (flow) {
        const Control::Ptr moved = (*body_).remove_child((*flow).runtime_id());
        static_cast<void>((*column_).remove_child((*body_).runtime_id()));
        (*moved).margin = Insets{};
        (*column_).add_child(moved);
        // Positioned, so an absolute item of the flow is placed in it.
        FlexItemLayout item = fixed_item(definite(page_width), SizeValue{});
        item.positioning.position = PositionKind::relative;
        (*column_).set_item_layout(*moved, item);
        return;
    }
    double height = least_page_height;
    for (const Control::Ptr& child : (*body_).children()) {
        const stxlib::Optional<Rect> slot = (*body_).design_bounds(*child);
        const Rect placed = slot.value_or((*child).requested_bounds());
        height = std::max(height, placed.y + placed.height + page_foot);
    }
    (*body_).margin = Insets{};
    (*body_).design_size = Size{page_width, height};
    (*body_).set_requested_bounds({0.0, 0.0, page_width, height});
    (*column_).set_item_layout(*body_, fixed_item(definite(page_width), definite(height)));
}

void MockupPage::on_dispose() noexcept {
    context_.components.dispose();
    Panel::on_dispose();
}

std::shared_ptr<MockupPage> make_mockup_page(const InterfacePlace& place, std::string_view page_id) {
    std::shared_ptr<MockupPage> page =
        make_control<MockupPage>(StableId("mockup.page." + std::string(page_id)), place);
    (*page).build(page_id);
    return page;
}

void follow_page_theme(Control& overlay, const Control& anchor) {
    std::shared_ptr<const Theme> theme = anchor.theme_override();
    Control::Ptr held = anchor.parent();
    while (!theme && held) {
        theme = (*held).theme_override();
        held = (*held).parent();
    }
    if (theme && overlay.theme_override() != theme) {
        overlay.set_theme_override(theme);
    }
}

std::shared_ptr<Label> label(std::string id, std::string text, double size, std::int32_t weight,
                             std::string_view role_class) {
    std::shared_ptr<Label> control = make_control<Label>(StableId(std::move(id)), std::move(text));
    const FontSpec font{FontRole::content, size, static_cast<std::uint16_t>(weight), false};
    (*control).font = stxlib::Optional<FontSpec>::of(font);
    static_cast<void>((*control).add_class(role_class));
    return control;
}

std::shared_ptr<Label> wrapped_label(std::string id, std::string text, double size, std::int32_t weight,
                                     std::string_view role_class) {
    std::shared_ptr<Label> control = label(std::move(id), std::move(text), size, weight, role_class);
    (*control).text_wrapping = TextWrapping::word;
    return control;
}

std::shared_ptr<LayoutGroup> group(std::string id, std::string title, Size design_size) {
    std::shared_ptr<LayoutGroup> control =
        make_control<LayoutGroup>(StableId(std::move(id)), std::move(title), design_size);
    static_cast<void>((*control).add_class("paper"));
    static_cast<void>((*control).add_class("group-caption"));
    return control;
}

void add_page_heading(Surface& body, std::string_view stem, std::string title, std::string lead) {
    const std::string prefix = "mockup." + std::string(stem);
    const std::shared_ptr<Label> heading = label(prefix + ".heading", std::move(title), 18.0, 700, "heading");
    static_cast<void>((*heading).add_class("page-title"));
    body.add_at(heading, {24.0, 18.0, 620.0, 34.0});
    const std::shared_ptr<Label> line = label(prefix + ".lead", std::move(lead), 12.0, 400, "muted");
    static_cast<void>((*line).add_class("body"));
    body.add_at(line, {26.0, 52.0, 940.0, 24.0});
}

void mount_form_children(Control& root, Surface& body) {
    // A copy: the root's own list shrinks as its children leave.
    std::vector<Control::Ptr> children{};
    children.reserve(root.child_count());
    for (const Control::Ptr& child : root.children()) {
        children.push_back(child);
    }
    for (const Control::Ptr& child : children) {
        body.add_child(root.remove_child((*child).runtime_id()));
    }
}

bool reduced_motion_for(const Control& control) noexcept {
    const Window* const window = control.attached_window();
    const bool reduced = window != nullptr && (*window).presentation_settings().reduced_motion;
    return reduced;
}

std::string ascii_lower(std::string_view text) {
    std::string lowered(text);
    for (char& letter : lowered) {
        if (letter >= 'A' && letter <= 'Z') {
            letter = static_cast<char>(letter - 'A' + 'a');
        }
    }
    return lowered;
}

} // namespace pocket_reference::mockups
