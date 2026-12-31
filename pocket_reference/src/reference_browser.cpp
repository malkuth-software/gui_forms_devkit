// SPDX-License-Identifier: MIT
#include "reference_browser.hpp"

#if defined(POCKET_REFERENCE_INTERFACES)
#include "interfaces/interface_catalogue.hpp"
#include "interfaces/interface_launcher.hpp"
#endif

#include <gui_forms/control/control/control.hpp>
#include <gui_forms/controls/text_box.hpp>
#include <gui_forms/controls/text_box_base.hpp>
#include <gui_forms/event/event/event.hpp>
#include <gui_forms/resources/vector_drawing/vector_drawing.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace gf = gui_forms;

namespace pocket_reference {
namespace {

std::span<const std::byte> bytes_of(const std::vector<std::uint8_t> &data) {
    return std::as_bytes(std::span<const std::uint8_t>(data.data(), data.size()));
}

// The About page's card column: the card's width beside the book and the
// margin around it.
constexpr double about_card_width = 300.0;
constexpr double about_card_margin = 16.0;
constexpr std::string_view search_prefix = gf::HelpBookViewer::search_page_prefix;
// The commands that act on the book, which the Showcase layout turns off.
constexpr std::array<std::string_view, 5> book_commands{{"home", "find", "search", "contents", "index"}};

} // namespace

// An empty, hidden control in the frame whose one job is the settle's scale
// step: the browser is a component and is not told of a scale change
// itself.
class FigureScaleWatch final : public gf::Control {
  public:
    explicit FigureScaleWatch(gf::StableId stable_id) : gf::Control(std::move(stable_id)) {}
    void watch(ReferenceBrowser *browser) noexcept { browser_ = browser; }

  protected:
    void on_scale_settled(double scale) override {
        gf::Control::on_scale_settled(scale);
        if (browser_ != nullptr)
            (*browser_).redraw_figures(scale);
    }

  private:
    ReferenceBrowser *browser_{};
};

ReferenceBrowser::ReferenceBrowser(std::shared_ptr<const ReferenceContent> content, ReferenceFrame &frame,
                                   gf::Window &window, WindowUse use)
    : content_(std::move(content)), tools_(content_), frame_(frame), window_(window), use_(use) {}

ReferenceBrowser::~ReferenceBrowser() {
    // The frame may outlive the browser in a host's window.
    if (scale_watch_ != nullptr)
        (*scale_watch_).watch(nullptr);
}

void ReferenceBrowser::set_title(std::string title) {
    if (use_ == WindowUse::own)
        window_.text = std::move(title);
}

std::shared_ptr<gf::Command> ReferenceBrowser::command(std::string id, std::string label, std::string shortcut) {
    std::shared_ptr<gf::Command> made = std::make_shared<gf::Command>(std::move(id), std::move(label));
    if (!shortcut.empty())
        (*made).set_declared_shortcut(std::move(shortcut));
    gf::on((*made).invoked(), *this, &ReferenceBrowser::on_command);
    commands_.push_back(made);
    return made;
}

void ReferenceBrowser::bind_key(gf::Command &bound, std::uint32_t key, gf::Modifier modifiers) {
    // A window binds a shortcut for all of its controls: only Pocket
    // Reference's own window takes them; in a host's, the menus and the
    // viewer's buttons do it.
    if (use_ != WindowUse::own)
        return;
    accelerators_.push_back(bound.bind_shortcut(window_, gf::KeyGesture{key, modifiers}));
}

void ReferenceBrowser::attach(std::string_view start) {
    // The frame docks its children backmost first: the menu and the status
    // bar (the form's), then the About column at the right, then the book,
    // which fills what is left. A child added goes to the front.
    about_column_ = gf::make_control<gf::Panel>(gf::StableId("about.column"));
    (*about_column_).dock = gf::DockStyle::right;
    (*about_column_).set_requested_bounds(gf::Rect{0.0, 0.0, about_card_width + 2.0 * about_card_margin, 10.0});
    (*about_column_).visible = false;
    about_card_ = gf::make_control<gf::BusinessCard>(gf::StableId("about.card"), gf::BusinessCardPresentation::page);
    (*about_column_).add_child(about_card_);
    frame_.add_child(about_column_);
    viewer_ = gf::make_control<gf::HelpBookViewer>(gf::StableId("reference.viewer"));
    (*viewer_).dock = gf::DockStyle::fill;
    frame_.add_child(viewer_);

    figure_images_ = std::make_shared<gf::ImageList>(window_, gf::Size{16.0, 16.0});
    scale_watch_ = gf::make_control<FigureScaleWatch>(gf::StableId("reference.figure-scale"));
    (*scale_watch_).visible = false;
    (*scale_watch_).watch(this);
    frame_.add_child(scale_watch_);
    build_menus();
    build_status();

    gf::on((*viewer_).navigated(), *this, &ReferenceBrowser::on_navigated);
    gf::on((*viewer_).external_link(), *this, &ReferenceBrowser::on_external_link);
    // The book's top: the first row of its contents (its home page).
    if (!(*content_).home.empty())
        (*viewer_).set_home((*content_).home);
    (*viewer_).set_section((*content_).section);
    if (!start.empty())
        static_cast<void>(navigate(start));
}

void ReferenceBrowser::build_menus() {
    // The viewer answers Alt+Left, Alt+Right, Alt+Home, Ctrl+F and Escape
    // itself while it holds focus; the menu names them. Copy and Select All
    // bind no window shortcut, so Ctrl+C (Cmd+C) and Ctrl+A (Cmd+A) still
    // reach whichever control has focus: a text box copies its own text,
    // the page its selection.
    std::shared_ptr<gf::Command> back = command("back", "&Back", "Alt+Left");
    std::shared_ptr<gf::Command> forward = command("forward", "&Forward", "Alt+Right");
    std::shared_ptr<gf::Command> home = command("home", "&Home", "Alt+Home");
    std::shared_ptr<gf::Command> find = command("find", "&Find in Page", "Ctrl+F");
    std::shared_ptr<gf::Command> search = command("search", "&Search", "Ctrl+E");
    std::shared_ptr<gf::Command> copy = command("copy", "&Copy", "Ctrl+C");
    std::shared_ptr<gf::Command> select_all = command("select-all", "Select &All", "Ctrl+A");
    std::shared_ptr<gf::Command> about = command("about", "&About Pocket Reference", "");
    std::shared_ptr<gf::Command> contents = command("contents", "&Contents", "");
    std::shared_ptr<gf::Command> index = command("index", "&Index", "");
#if defined(POCKET_REFERENCE_INTERFACES)
    layout_reference_ = command("layout.reference", "&Reference", "");
    layout_showcase_ = command("layout.showcase", "&Showcase", "");
    (*layout_reference_).set_checked(true);
#endif
    bind_key(*search, gf::PhysicalKey::e, gf::Modifier::control);
    bind_key(*search, gf::PhysicalKey::e, gf::Modifier::meta);

    std::vector<gf::MenuStripItemSpec> menus;
    gf::MenuStripItemSpec edit{};
    edit.stable_id = "menu.edit";
    edit.text = "&Edit";
    edit.items.push_back(gf::MenuItemSpec{"copy", gf::MenuItemKind::command, copy, "&Copy"});
    edit.items.push_back(gf::MenuItemSpec{"select-all", gf::MenuItemKind::command, select_all, "Select &All"});
    edit.items.push_back(gf::MenuItemSpec{"edit.separator", gf::MenuItemKind::separator});
    edit.items.push_back(gf::MenuItemSpec{"find", gf::MenuItemKind::command, find, "&Find in Page"});
    edit.items.push_back(gf::MenuItemSpec{"search", gf::MenuItemKind::command, search, "&Search"});
    menus.push_back(std::move(edit));
    gf::MenuStripItemSpec view{};
    view.stable_id = "menu.view";
    view.text = "&View";
#if defined(POCKET_REFERENCE_INTERFACES)
    view.items.push_back(
        gf::MenuItemSpec{"layout.reference", gf::MenuItemKind::radio, layout_reference_, "&Reference"});
    view.items.push_back(gf::MenuItemSpec{"layout.showcase", gf::MenuItemKind::radio, layout_showcase_, "&Showcase"});
    view.items.push_back(gf::MenuItemSpec{"view.separator", gf::MenuItemKind::separator});
#endif
    view.items.push_back(gf::MenuItemSpec{"contents", gf::MenuItemKind::command, contents, "&Contents Pane"});
    view.items.push_back(gf::MenuItemSpec{"index", gf::MenuItemKind::command, index, "&Index"});
    menus.push_back(std::move(view));
    gf::MenuStripItemSpec go{};
    go.stable_id = "menu.go";
    go.text = "&Go";
    go.items.push_back(gf::MenuItemSpec{"back", gf::MenuItemKind::command, back, "&Back"});
    go.items.push_back(gf::MenuItemSpec{"forward", gf::MenuItemKind::command, forward, "&Forward"});
    go.items.push_back(gf::MenuItemSpec{"home", gf::MenuItemKind::command, home, "&Home"});
    menus.push_back(std::move(go));
#if defined(POCKET_REFERENCE_INTERFACES)
    // The Mockups menu: a submenu per group of the interface catalogue
    // (the exhibits, the mockups, the showcase views), each item opening
    // its interface in its own window, or in place in the Showcase layout.
    // Command ids are "interface.<id>".
    gf::MenuStripItemSpec mockups{};
    mockups.stable_id = "menu.mockups";
    mockups.text = "&Mockups";
    for (const InterfaceGroup group : {InterfaceGroup::exhibits, InterfaceGroup::mockups, InterfaceGroup::views}) {
        std::vector<gf::MenuItemSpec> items;
        for (const InterfaceSpec &spec : interfaces()) {
            if (spec.group != group)
                continue;
            const std::string id = "interface." + std::string(spec.id);
            items.push_back(gf::MenuItemSpec{id, gf::MenuItemKind::command, command(id, std::string(spec.title), ""),
                                             std::string(spec.title)});
        }
        if (items.empty())
            continue;
        mockups.items.push_back(gf::MenuItemSpec{"mockups." + std::string(group_id(group)), gf::MenuItemKind::submenu,
                                                 {}, std::string(group_label(group)), std::move(items)});
    }
    menus.push_back(std::move(mockups));
#endif
    gf::MenuStripItemSpec help{};
    help.stable_id = "menu.help";
    help.text = "&Help";
    help.items.push_back(gf::MenuItemSpec{"about", gf::MenuItemKind::command, about, "&About Pocket Reference"});
    menus.push_back(std::move(help));
    (*frame_.reference_menu).set_items(std::move(menus));
}

void ReferenceBrowser::build_status() {
    std::vector<gf::ToolStripItemSpec> items;
    gf::ToolStripItemSpec source{};
    source.stable_id = "status.source";
    source.kind = gf::ToolStripItemKind::label;
    source.spring = true;
    items.push_back(std::move(source));
    gf::ToolStripItemSpec pack{};
    pack.stable_id = "status.pack";
    pack.kind = gf::ToolStripItemKind::label;
    // The edition the book describes, as the documentation site's footer
    // names it; the pack's version and commit are on its About page.
    pack.text = "GUI.Forms LTS \xC2\xB7 " + std::to_string((*content_).page_count) + " pages \xC2\xB7 " +
                std::to_string((*(*content_).index).section_count()) + " addresses";
    items.push_back(std::move(pack));
    (*frame_.reference_status).set_items(std::move(items));
}

bool ReferenceBrowser::navigate(std::string_view target) {
    if (target.starts_with(search_prefix)) {
        (*viewer_).show_search(target.substr(search_prefix.size()));
        return true;
    }
    const std::size_t hash = target.find('#');
    const std::string_view named = target.substr(0U, hash);
    const std::string_view anchor = hash == std::string_view::npos ? std::string_view{} : target.substr(hash + 1U);
    if ((*viewer_).show(named, anchor))
        return true;
    const std::string_view record = (*content_).records.record_of(named);
    if (!record.empty() && (*viewer_).show(record, anchor))
        return true;
    // An address of the index: a section's dotted path or a symbol's name.
    const ReferenceIndex &index = *(*content_).index;
    const std::size_t section = index.section_at(target);
    if (section == no_section)
        return false;
    const Place place = index.place(section);
    return (*viewer_).show(place.page, place.anchor);
}

void ReferenceBrowser::show_find(std::string_view query) { (*viewer_).show_find(query); }

void ReferenceBrowser::show_index(std::string_view keyword) { (*viewer_).show_index(keyword); }

void ReferenceBrowser::set_launcher(InterfaceLauncher *launcher) noexcept {
    launcher_ = launcher;
#if defined(POCKET_REFERENCE_INTERFACES)
    if (showcase_)
        (*showcase_).set_launcher(launcher);
#endif
}

void ReferenceBrowser::set_layout(WindowLayout layout) {
#if !defined(POCKET_REFERENCE_INTERFACES)
    // Without the interfaces the book is the one layout.
    static_cast<void>(layout);
#else
    if (layout == layout_)
        return;
    layout_ = layout;
    const bool showcase = layout == WindowLayout::showcase;
    (*layout_reference_).set_checked(!showcase);
    (*layout_showcase_).set_checked(showcase);
    if (showcase) {
        show_about_column(false);
        (*viewer_).visible = false;
        set_title("Showcase - Pocket Reference");
        (*frame_.reference_status).set_item_text("status.source", std::string());
        if (!showcase_) {
            showcase_ = std::make_shared<ShowcaseView>(frame_, window_, use_ == WindowUse::own);
            (*showcase_).set_launcher(launcher_);
            (*showcase_).build();
        }
        (*showcase_).enter();
    } else {
        (*showcase_).leave();
        (*viewer_).visible = true;
        show_entry();
    }
    update_commands();
#endif
}

void ReferenceBrowser::choose_layout(WindowLayout layout) {
    set_layout(layout);
    if (layout_setting_ != nullptr && !(*layout_setting_).keep(layout))
        (*frame_.reference_status)
            .set_item_text("status.source", "The layout could not be written to your settings.");
}

void ReferenceBrowser::open_interface(std::string_view id) {
#if !defined(POCKET_REFERENCE_INTERFACES)
    // No menu names one without the interfaces.
    static_cast<void>(id);
    (*viewer_).set_status("This build of Pocket Reference has no interfaces.");
#else
    if (layout_ == WindowLayout::showcase) {
        (*showcase_).open(id, {});
        return;
    }
    const std::string refusal = launcher_ != nullptr ? (*launcher_).open(id)
                                                     : std::string("Interfaces open in the running program.");
    if (!refusal.empty())
        (*viewer_).set_status(refusal);
#endif
}

void ReferenceBrowser::on_navigated(const std::string &entry) {
    entry_ = entry;
    load_figures();
    if (layout_ == WindowLayout::reference)
        show_entry();
    update_commands();
}

void ReferenceBrowser::show_entry() {
    const std::string &entry = entry_;
    const bool about = entry == reference_about_record;
    show_about_column(about);
    std::string title;
    std::string source;
    if (entry.starts_with(search_prefix)) {
        title = (*viewer_).labels().results;
    } else if (about) {
        title = "About Pocket Reference";
    } else {
        title = std::string(reference_record_title(*content_, entry));
        source = std::string(reference_page_source(*content_, entry));
    }
    set_title(title.empty() ? std::string("Pocket Reference") : title + " - Pocket Reference");
    (*frame_.reference_status).set_item_text("status.source", source);
}

void ReferenceBrowser::show_about_column(bool shown) {
    if ((*about_column_).visible.read() == shown)
        return;
    (*about_column_).visible = shown;
    if (shown) {
        const gf::Size card = (*about_card_).measure(gf::Size{about_card_width, 100000.0});
        (*about_card_).set_requested_bounds(gf::Rect{about_card_margin, about_card_margin, card.width, card.height});
    }
}

void ReferenceBrowser::load_figures() {
    const gf::HelpPageModel &page = (*(*viewer_).book()).page();
    bool added = false;
    for (const gf::HelpPageImage &wanted : page.images) {
        bool shown = false;
        for (const gf::HelpBookImage &each : figures_shown_)
            shown = shown || each.name == wanted.source;
        if (shown)
            continue;
        const ReferenceFigureName *named = nullptr;
        for (const ReferenceFigureName &each : (*content_).figures) {
            if (each.image == wanted.source)
                named = &each;
        }
        if (named == nullptr)
            continue;
        // A drawing is rasterized for the window's scale now, as its page
        // is laid out.
        const FigureImage *drawing = nullptr;
        for (const FigureImage &image : (*content_).figure_images) {
            if (image.id == (*named).figure && image.drawing())
                drawing = &image;
        }
        if (drawing != nullptr) {
            gf::HelpBookImage shown{(*named).image, {}, {}};
            if (draw_figure(*drawing, window_.scale(), shown)) {
                figures_shown_.push_back(std::move(shown));
                drawn_figures_.push_back(DrawnFigure{(*named).image, drawing});
                added = true;
            }
            continue;
        }
        // The figure at each density the pack holds it, the 2x one drawn
        // where it is there: the book draws one image in a box of its
        // logical size.
        double best = 0.0;
        for (const FigureImage &image : (*content_).figure_images) {
            if (image.id != (*named).figure || image.density == 0U)
                continue;
            const double density = static_cast<double>(image.density);
            const gf::ImageLoadResult loaded =
                (*figure_images_).contains_key((*named).image)
                    ? (*figure_images_).set_variant_png((*named).image, gf::ImageVisualState::normal, density,
                                                        bytes_of(image.png))
                    : (*figure_images_).add_png((*named).image, bytes_of(image.png), density);
            static_cast<void>(loaded);
            best = std::max(best, density);
        }
        if (best <= 0.0)
            continue;
        const gf::ImageListResolution resolved =
            (*figure_images_).resolve(std::string_view((*named).image), gf::ImageVisualState::normal, best);
        if (!resolved)
            continue;
        const double scale = resolved.resolved_scale > 0.0 ? resolved.resolved_scale : 1.0;
        figures_shown_.push_back(gf::HelpBookImage{
            (*named).image, resolved.image,
            gf::Size{resolved.source_size.width / scale, resolved.source_size.height / scale}});
        added = true;
    }
    if (added) {
        std::vector<gf::HelpBookImage> images = figures_shown_;
        (*viewer_).set_images(std::move(images));
    }
}

bool ReferenceBrowser::draw_figure(const FigureImage &figure, double scale, gf::HelpBookImage &shown) {
    const std::string svg = figure_svg(figure);
    if (svg.empty())
        return false;
    const gf::VectorReadResult read =
        gf::VectorDrawing::read(std::as_bytes(std::span<const char>(svg.data(), svg.size())));
    if (read.drawing == nullptr)
        return false;
    const gf::Size size = (*read.drawing).intrinsic_size();
    const double device = scale > 0.0 ? scale : 1.0;
    const long width = std::lround(size.width * device);
    const long height = std::lround(size.height * device);
    if (width <= 0L || height <= 0L || width > static_cast<long>(gf::maximum_vector_raster_side) ||
        height > static_cast<long>(gf::maximum_vector_raster_side))
        return false;
    const std::uint32_t pixel_width = static_cast<std::uint32_t>(width);
    const std::uint32_t pixel_height = static_cast<std::uint32_t>(height);
    // Exactly the figure's box at this scale; the window's registry copies
    // it, and this buffer goes when the call returns.
    std::vector<std::byte> pixels(static_cast<std::size_t>(pixel_width) * pixel_height * 4U);
    if (!(*read.drawing).rasterize(pixel_width, pixel_height, gf::VectorColours{}, std::span<std::byte>(pixels)))
        return false;
    const gf::ImageLoadResult loaded =
        window_.load_bgra32_premultiplied(pixel_width, pixel_height, static_cast<std::uint64_t>(pixel_width) * 4U,
                                          std::span<const std::byte>(pixels));
    if (loaded.image.value == 0U)
        return false;
    shown.image = loaded.image;
    shown.size = gf::Size{static_cast<double>(pixel_width) / device, static_cast<double>(pixel_height) / device};
    return true;
}

void ReferenceBrowser::redraw_figures(double scale) {
    if (drawn_figures_.empty())
        return;
    for (const DrawnFigure &drawn : drawn_figures_) {
        for (gf::HelpBookImage &shown : figures_shown_) {
            if (shown.name != drawn.image)
                continue;
            gf::HelpBookImage redrawn{shown.name, {}, {}};
            const gf::ImageId old = shown.image;
            if (draw_figure(*drawn.figure, scale, redrawn)) {
                shown = std::move(redrawn);
                static_cast<void>(window_.remove_image(old));
            }
        }
    }
    std::vector<gf::HelpBookImage> images = figures_shown_;
    (*viewer_).set_images(std::move(images));
}

void ReferenceBrowser::update_commands() {
    const bool book = layout_ == WindowLayout::reference;
    for (const std::shared_ptr<gf::Command> &each : commands_) {
        const std::string_view id = (*each).stable_id();
        if (id == "back")
            (*each).set_enabled(book && (*viewer_).can_go_back());
        else if (id == "forward")
            (*each).set_enabled(book && (*viewer_).can_go_forward());
        else if (std::find(book_commands.begin(), book_commands.end(), id) != book_commands.end())
            (*each).set_enabled(book);
    }
}

// Copy or Select All from the menu: a focused text box (the search field,
// the index field, the find text) takes them, else the page.
void ReferenceBrowser::edit_focused(bool copy) {
    const std::shared_ptr<gf::TextBoxBase> box =
        std::dynamic_pointer_cast<gf::TextBoxBase>(window_.focused_control());
    if (box != nullptr) {
        if (copy)
            static_cast<void>((*box).copy());
        else
            (*box).select_all();
        return;
    }
    if (layout_ != WindowLayout::reference)
        return;
    const std::shared_ptr<gf::HelpBook> book = (*viewer_).book();
    if (copy)
        static_cast<void>((*book).copy());
    else
        (*book).select_all();
}

void ReferenceBrowser::on_external_link(gf::HelpLinkActivation &activation) {
    // A link leaving the book is said, not followed.
    std::string said = "Outside the book: " + activation.target;
    if (!activation.fragment.empty())
        said += "#" + activation.fragment;
    (*viewer_).set_status(std::move(said));
    activation.handled = true;
}

void ReferenceBrowser::on_command(const gf::CommandInvocation &invocation) {
    const std::string &id = invocation.command_id;
    constexpr std::string_view interface_prefix = "interface.";
    if (id.starts_with(interface_prefix)) {
        open_interface(std::string_view(id).substr(interface_prefix.size()));
        return;
    }
    if (id == "back")
        static_cast<void>((*viewer_).back());
    else if (id == "forward")
        static_cast<void>((*viewer_).forward());
    else if (id == "home")
        static_cast<void>((*viewer_).home());
    else if (id == "layout.reference")
        choose_layout(WindowLayout::reference);
    else if (id == "layout.showcase")
        choose_layout(WindowLayout::showcase);
    else if (id == "about") {
        // The About page is the book's.
        set_layout(WindowLayout::reference);
        static_cast<void>((*viewer_).show(reference_about_record));
    }
    else if (id == "copy" || id == "select-all")
        edit_focused(id == "copy");
    else if (id == "find")
        (*viewer_).show_find();
    else if (id == "contents")
        (*viewer_).set_navigation_visible(!(*viewer_).navigation_visible());
    else if (id == "index")
        (*viewer_).show_index({});
    else if (id == "search")
        window_.request_focus((*viewer_).search_field());
}

} // namespace pocket_reference
