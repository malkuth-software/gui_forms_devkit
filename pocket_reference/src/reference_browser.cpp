// SPDX-License-Identifier: MIT
#include "reference_browser.hpp"

#include "interfaces/interface_catalogue.hpp"
#include "interfaces/interface_launcher.hpp"
#include "reference_icons.hpp"

#include <gui_forms/controls/text_box.hpp>
#include <gui_forms/controls/text_box_base.hpp>
#include <gui_forms/event/event/event.hpp>

#include <algorithm>
#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace gf = gui_forms;

namespace pocket_reference {
namespace {

std::span<const std::byte> bytes_of(std::span<const std::uint8_t> data) {
    return std::as_bytes(data);
}

char lower_ascii(char c) noexcept { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

bool contains_folded(std::string_view text, std::string_view needle) {
    if (needle.empty())
        return true;
    for (std::size_t at = 0U; at + needle.size() <= text.size(); ++at) {
        std::size_t index = 0U;
        while (index < needle.size() && lower_ascii(text[at + index]) == lower_ascii(needle[index]))
            ++index;
        if (index == needle.size())
            return true;
    }
    return false;
}

constexpr std::string_view search_prefix = "search:";
constexpr std::string_view names_prefix = "names:";
// The most hits a group shows on the results page; the page says how many
// more there are. Keeps one page's layout bounded whatever the words.
constexpr std::size_t hits_shown = 50U;
// The fewest letters before the names show as the reader types.
constexpr std::size_t names_after = 2U;

Run plain_run(std::string text) {
    Run run{};
    run.text = std::move(text);
    return run;
}

Run italic_run(std::string text) {
    Run run = plain_run(std::move(text));
    run.italic = true;
    return run;
}

Run code_run(std::string text) {
    Run run = plain_run(std::move(text));
    run.code = true;
    return run;
}

void add_block(Page &page, BlockKind kind, std::vector<Run> runs) {
    Block block{};
    block.kind = kind;
    block.runs = std::move(runs);
    page.blocks.push_back(std::move(block));
}

// The About page's card column: the card's width on the page and the
// margin around it.
constexpr double about_card_width = 300.0;
constexpr double about_card_margin = 16.0;
constexpr std::string_view about_id = "about";

bool outside_the_book(std::string_view target) noexcept {
    return target.starts_with("http://") || target.starts_with("https://") || target.starts_with("mailto:") ||
           target.starts_with("docs:");
}

} // namespace

ReferenceBrowser::ReferenceBrowser(std::shared_ptr<const ReferenceContent> content, ReferenceWindow &window)
    : content_(std::move(content)), tools_(content_), window_(window) {}

std::shared_ptr<gf::Command> ReferenceBrowser::command(std::string id, std::string label, std::string shortcut) {
    std::shared_ptr<gf::Command> made = std::make_shared<gf::Command>(std::move(id), std::move(label));
    if (!shortcut.empty())
        (*made).set_declared_shortcut(std::move(shortcut));
    gf::on((*made).invoked(), *this, &ReferenceBrowser::on_command);
    commands_.push_back(made);
    return made;
}

void ReferenceBrowser::bind_key(gf::Command &bound, std::uint32_t key, gf::Modifier modifiers) {
    accelerators_.push_back(bound.bind_shortcut(window_, gf::KeyGesture{key, modifiers}));
}

void ReferenceBrowser::attach(std::string_view start) {
    contents_ = ContentsPane::make();
    page_pane_ = PagePane::make();
    page_view_ = (*page_pane_).page_view;
    (*page_view_).set_listener(this);
    std::shared_ptr<gf::SplitContainer> split = window_.reference_split;
    (*(*split).first_panel()).add_child(contents_);
    (*(*split).second_panel()).add_child(page_pane_);
    (*split).fixed_panel = gf::SplitFixedPanel::first;
    (*split).splitter_distance = 290.0;
    // The seam as File Manager has it (the M12p32 seam study): a 3-unit band
    // inside a 12-unit hit strip, and the toolkit's collapse tab for the
    // contents, small at rest and growing as the pointer comes near
    // (SplitterGrip); a press on it, Enter or Space folds the contents away.
    gf::SplitSeamGeometry seam{};
    seam.visible_thickness = 3.0;
    seam.hit_before = 4.5;
    seam.hit_after = 4.5;
    seam.minimum_hit_target = 12.0;
    (*split).splitter_geometry = seam;
    (*split).collapse_panel = gf::SplitFixedPanel::first;
    // The About page's card: a page card in a column docked at the page
    // pane's right, behind the find bar and the page (inserted at the back,
    // index child_count(); index 0 is the front) so it is docked first and
    // the page fills what is left: Dock takes children backmost first. A
    // plain panel in the normal plane, like the page beside it.
    about_column_ = gf::make_control<gf::Panel>(gf::StableId("about.column"));
    (*about_column_).dock = gf::DockStyle::right;
    (*about_column_).set_requested_bounds(gf::Rect{0.0, 0.0, about_card_width + 2.0 * about_card_margin, 10.0});
    (*about_column_).visible = false;
    about_card_ = gf::make_control<gf::BusinessCard>(gf::StableId("about.card"), gf::BusinessCardPresentation::page);
    (*about_column_).add_child(about_card_);
    (*page_pane_).insert_child(about_column_, (*page_pane_).child_count());
    (*(*page_pane_).page_find_bar).visible = false;

    build_menus();
    build_status();
    load_images();
    fill_tree();

    gf::on((*(*contents_).contents_tree).selection_changed(), *this, &ReferenceBrowser::on_tree_selection);
    gf::on((*(*contents_).contents_filter).text_changed(), *this, &ReferenceBrowser::on_filter);
    gf::on((*window_.reference_address).segment_activated(), *this, &ReferenceBrowser::on_crumb);
    gf::on((*window_.reference_search).text_changed(), *this, &ReferenceBrowser::on_search_text);
    gf::on((*window_.reference_search).cleared(), *this, &ReferenceBrowser::on_search_cleared);
    // Enter: the editor's commit (the field's own search_requested also
    // comes when typing pauses, which shows the names, not the results).
    gf::on((*(*window_.reference_search).editor()).committed(), *this, &ReferenceBrowser::on_search_entered);
    gf::on((*window_.reference_address).edit_committed(), *this, &ReferenceBrowser::on_address);
    gf::on((*(*page_pane_).page_find_text).text_changed(), *this, &ReferenceBrowser::on_find_text);
    gf::on((*(*page_pane_).page_match_case).checked_changed(), *this, &ReferenceBrowser::on_match_case);
    navigate(start, true);
}

void ReferenceBrowser::build_menus() {
    std::shared_ptr<gf::Command> back = command("back", "&Back", "Alt+Left");
    std::shared_ptr<gf::Command> forward = command("forward", "&Forward", "Alt+Right");
    std::shared_ptr<gf::Command> home = command("home", "&Home", "Alt+Home");
    std::shared_ptr<gf::Command> find = command("find", "&Find in Page", "Ctrl+F");
    std::shared_ptr<gf::Command> find_next = command("find-next", "Find &Next", "F3");
    std::shared_ptr<gf::Command> find_previous = command("find-previous", "Find &Previous", "Shift+F3");
    std::shared_ptr<gf::Command> find_close = command("find-close", "Close Find", "");
    std::shared_ptr<gf::Command> search = command("search", "&Search", "Ctrl+E");
    // Copy and Select All bind no window shortcut, so Ctrl+C (Cmd+C) and
    // Ctrl+A (Cmd+A) still reach whichever control has focus: a text box
    // copies its own text, the page its selection. From the menu they are
    // routed: the page answers them while it has focus (its command
    // target), and on_command takes them otherwise.
    std::shared_ptr<gf::Command> copy = command("copy", "&Copy", "Ctrl+C");
    std::shared_ptr<gf::Command> select_all = command("select-all", "Select &All", "Ctrl+A");
    std::shared_ptr<gf::Command> about = command("about", "&About Pocket Reference", "");
    std::shared_ptr<gf::Command> contents = command("contents", "&Contents", "");
    bind_key(*back, gf::PhysicalKey::left, gf::Modifier::alt);
    bind_key(*forward, gf::PhysicalKey::right, gf::Modifier::alt);
    bind_key(*home, gf::PhysicalKey::home, gf::Modifier::alt);
    bind_key(*find, gf::PhysicalKey::f, gf::Modifier::control);
    bind_key(*find, gf::PhysicalKey::f, gf::Modifier::meta);
    bind_key(*find_next, gf::PhysicalKey::f3, gf::Modifier::none);
    bind_key(*find_previous, gf::PhysicalKey::f3, gf::Modifier::shift);
    bind_key(*find_close, gf::PhysicalKey::escape, gf::Modifier::none);
    (*window_.reference_back).bind(*back);
    (*window_.reference_forward).bind(*forward);
    (*window_.reference_home).bind(*home);
    (*window_.reference_find).bind(*find);
    (*(*page_pane_).page_find_next).bind(*find_next);
    (*(*page_pane_).page_find_previous).bind(*find_previous);
    (*(*page_pane_).page_find_close).bind(*find_close);

    std::vector<gf::MenuStripItemSpec> menus;
    gf::MenuStripItemSpec edit{};
    edit.stable_id = "menu.edit";
    edit.text = "&Edit";
    edit.items.push_back(gf::MenuItemSpec{"copy", gf::MenuItemKind::command, copy, "&Copy"});
    edit.items.push_back(gf::MenuItemSpec{"select-all", gf::MenuItemKind::command, select_all, "Select &All"});
    edit.items.push_back(gf::MenuItemSpec{"edit.separator", gf::MenuItemKind::separator});
    edit.items.push_back(gf::MenuItemSpec{"find", gf::MenuItemKind::command, find, "&Find in Page"});
    edit.items.push_back(gf::MenuItemSpec{"find-next", gf::MenuItemKind::command, find_next, "Find &Next"});
    edit.items.push_back(gf::MenuItemSpec{"find-previous", gf::MenuItemKind::command, find_previous, "Find &Previous"});
    edit.items.push_back(gf::MenuItemSpec{"search", gf::MenuItemKind::command, search, "&Search"});
    menus.push_back(std::move(edit));
    gf::MenuStripItemSpec view{};
    view.stable_id = "menu.view";
    view.text = "&View";
    view.items.push_back(gf::MenuItemSpec{"contents", gf::MenuItemKind::command, contents, "&Contents Pane"});
    menus.push_back(std::move(view));
    gf::MenuStripItemSpec go{};
    go.stable_id = "menu.go";
    go.text = "&Go";
    go.items.push_back(gf::MenuItemSpec{"back", gf::MenuItemKind::command, back, "&Back"});
    go.items.push_back(gf::MenuItemSpec{"forward", gf::MenuItemKind::command, forward, "&Forward"});
    go.items.push_back(gf::MenuItemSpec{"home", gf::MenuItemKind::command, home, "&Home"});
    menus.push_back(std::move(go));
    // The Mockups menu: a submenu per group of the interface catalogue
    // (the exhibits, the mockups, the showcase views), each item opening
    // its interface in its own window. Command ids are "interface.<id>".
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
    gf::MenuStripItemSpec help{};
    help.stable_id = "menu.help";
    help.text = "&Help";
    help.items.push_back(gf::MenuItemSpec{"about", gf::MenuItemKind::command, about, "&About Pocket Reference"});
    menus.push_back(std::move(help));
    (*window_.reference_menu).set_items(std::move(menus));
}

void ReferenceBrowser::build_status() {
    std::vector<gf::ToolStripItemSpec> items;
    gf::ToolStripItemSpec text{};
    text.stable_id = "status.text";
    text.kind = gf::ToolStripItemKind::label;
    text.text = "Ready";
    text.spring = true;
    items.push_back(std::move(text));
    gf::ToolStripItemSpec source{};
    source.stable_id = "status.source";
    source.kind = gf::ToolStripItemKind::label;
    items.push_back(std::move(source));
    gf::ToolStripItemSpec pack{};
    pack.stable_id = "status.pack";
    pack.kind = gf::ToolStripItemKind::label;
    // The edition the book describes, as the documentation site's footer
    // names it; the pack's version and commit are on its About page.
    pack.text = "GUI.Forms LTS · " + std::to_string((*content_).book.page_count()) + " pages · " +
                std::to_string((*content_).index.section_count()) + " addresses";
    items.push_back(std::move(pack));
    (*window_.reference_status).set_items(std::move(items));
}

void ReferenceBrowser::load_images() {
    tree_images_ = std::make_shared<gf::ImageList>(window_, gf::Size{16.0, 16.0});
    figure_images_ = std::make_shared<gf::ImageList>(window_, gf::Size{16.0, 16.0});
    (*page_view_).set_figures(&(*content_).book, figure_images_);
    static_cast<void>((*tree_images_).add_png("root", bytes_of(icons::root_png), 2.0));
    static_cast<void>((*tree_images_).add_png("book", bytes_of(icons::book_png), 2.0));
    static_cast<void>((*tree_images_).add_png("control", bytes_of(icons::control_png), 2.0));
    static_cast<void>((*tree_images_).add_png("type", bytes_of(icons::type_png), 2.0));
    static_cast<void>((*tree_images_).add_png("page", bytes_of(icons::page_png), 2.0));
    (*(*contents_).contents_tree).image_list = tree_images_;
    static_cast<void>((*tree_images_).add_png("back", bytes_of(icons::back_png), 2.0));
    static_cast<void>((*tree_images_).add_png("forward", bytes_of(icons::forward_png), 2.0));
    static_cast<void>((*tree_images_).add_png("home", bytes_of(icons::home_png), 2.0));
    static_cast<void>((*tree_images_).add_png("find", bytes_of(icons::find_png), 2.0));
    (*window_.reference_back).set_image_list(tree_images_);
    (*window_.reference_back).set_image_key("back");
    (*window_.reference_forward).set_image_list(tree_images_);
    (*window_.reference_forward).set_image_key("forward");
    (*window_.reference_home).set_image_list(tree_images_);
    (*window_.reference_home).set_image_key("home");
    (*window_.reference_find).set_image_list(tree_images_);
    (*window_.reference_find).set_image_key("find");
    (*window_.reference_home).text_image_relation = gf::TextImageRelation::image_before_text;
    (*window_.reference_find).text_image_relation = gf::TextImageRelation::image_before_text;
}

void ReferenceBrowser::fill_tree() {
    const std::vector<ContentsRow> &rows = (*content_).book.contents();
    std::vector<bool> shown(rows.size(), filter_.empty());
    if (!filter_.empty()) {
        // A matching row shows, with every row above it on its path.
        std::vector<std::size_t> path;
        for (std::size_t index = 0U; index < rows.size(); ++index) {
            while (!path.empty() && rows[path.back()].depth >= rows[index].depth)
                path.pop_back();
            if (contains_folded(rows[index].label, filter_)) {
                shown[index] = true;
                for (const std::size_t above : path)
                    shown[above] = true;
            }
            path.push_back(index);
        }
    }
    std::vector<gf::TreeViewItem> items;
    for (std::size_t index = 0U; index < rows.size(); ++index) {
        if (!shown[index])
            continue;
        std::size_t next = index + 1U;
        while (next < rows.size() && !shown[next])
            ++next;
        const bool expandable = next < rows.size() && rows[next].depth > rows[index].depth;
        gf::TreeViewItem item{};
        item.stable_id = "row." + std::to_string(index);
        item.text = rows[index].label;
        item.depth = rows[index].depth;
        item.expandable = expandable;
        item.expanded = expandable && (!filter_.empty() || rows[index].depth == 0U || rows[index].id == "group/controls");
        item.image_key = rows[index].icon;
        items.push_back(std::move(item));
    }
    (*(*contents_).contents_tree).set_items(std::move(items));
}

void ReferenceBrowser::select_in_tree(std::string_view page_id) {
    const std::vector<ContentsRow> &rows = (*content_).book.contents();
    for (std::size_t index = 0U; index < rows.size(); ++index) {
        if (rows[index].id != page_id)
            continue;
        const std::string row_id = "row." + std::to_string(index);
        // Open every row above it, so it can show.
        std::vector<std::size_t> path;
        for (std::size_t above = 0U; above < index; ++above) {
            while (!path.empty() && rows[path.back()].depth >= rows[above].depth)
                path.pop_back();
            path.push_back(above);
        }
        while (!path.empty() && rows[path.back()].depth >= rows[index].depth)
            path.pop_back();
        selecting_ = true;
        for (const std::size_t above : path)
            (*(*contents_).contents_tree).set_expanded("row." + std::to_string(above), true);
        (*(*contents_).contents_tree).selected_id = row_id;
        selecting_ = false;
        return;
    }
    // A page the contents do not hold (a search): nothing is selected.
    selecting_ = true;
    (*(*contents_).contents_tree).selected_id = std::string();
    selecting_ = false;
}

Page ReferenceBrowser::search_page(std::string_view query, bool names_only) const {
    const ReferenceIndex &index = (*content_).index;
    SearchRequest request{};
    request.query = std::string(query);
    request.names_only = names_only;
    const SearchOutcome outcome = index.find(request);
    Page page{};
    page.id = std::string(names_only ? names_prefix : search_prefix) + std::string(query);
    page.title = (names_only ? "Names: " : "Search: ") + std::string(query);
    page.crumbs.push_back(Crumb{"home", "GUI.Forms"});
    page.crumbs.push_back(Crumb{page.id, page.title});
    Block heading{};
    heading.kind = BlockKind::heading1;
    heading.runs.push_back(plain_run(names_only ? "Names" : "Search results"));
    page.blocks.push_back(std::move(heading));
    const SearchRefusal *refusal = outcome.refusal();
    if (refusal != nullptr) {
        Block said{};
        said.kind = BlockKind::paragraph;
        said.runs.push_back(plain_run((*refusal).message + "."));
        page.blocks.push_back(std::move(said));
        return page;
    }
    const SearchFound &found = *outcome.found_result();
    std::size_t total = 0U;
    std::string counts;
    for (std::size_t g = 0U; g < search_group_count; ++g) {
        const std::size_t count = found.groups[g].size();
        total += count;
        if (count == 0U)
            continue;
        if (!counts.empty())
            counts += ", ";
        counts += std::string(search_group_label(static_cast<SearchGroup>(g))) + " " + std::to_string(count);
    }
    Block summary{};
    summary.kind = BlockKind::paragraph;
    summary.runs.push_back(plain_run("Searched " + std::to_string(found.last - found.first + 1U) + " sections for "));
    Run typed = plain_run(found.query);
    typed.code = true;
    summary.runs.push_back(std::move(typed));
    summary.runs.push_back(plain_run(total == 0U ? ": nothing found; the search is complete."
                                                 : ": " + counts + "; the search is complete."));
    page.blocks.push_back(std::move(summary));
    for (const std::string &note : found.notes) {
        Block noted{};
        noted.kind = BlockKind::note;
        noted.target = "note";
        noted.runs.push_back(plain_run(note));
        page.blocks.push_back(std::move(noted));
    }
    for (std::size_t g = 0U; g < search_group_count; ++g) {
        const std::vector<SearchHit> &hits = found.groups[g];
        if (hits.empty())
            continue;
        const SearchGroup group = static_cast<SearchGroup>(g);
        Block label{};
        label.kind = BlockKind::heading2;
        label.anchor = std::string(search_group_id(group));
        label.runs.push_back(plain_run(std::string(search_group_label(group)) + " (" + std::to_string(hits.size()) +
                                       ")"));
        page.blocks.push_back(std::move(label));
        for (std::size_t k = 0U; k < hits.size() && k < hits_shown; ++k) {
            const SearchHit &hit = hits[k];
            const Place place = index.place(hit.section);
            const std::string target = place.anchor.empty() ? place.page : place.page + "#" + place.anchor;
            // The hit's title, a link to its place; its place in the book.
            Block term{};
            term.kind = BlockKind::term;
            page.links.push_back(target);
            Run title = plain_run(index.title(hit.section));
            title.bold = true;
            title.link = page.links.size() - 1U;
            term.runs.push_back(std::move(title));
            term.runs.push_back(plain_run("  "));
            term.runs.push_back(italic_run(index.crumb(hit.section)));
            page.blocks.push_back(std::move(term));
            if (!names_only) {
                Block snippet{};
                snippet.kind = BlockKind::definition;
                snippet.runs.push_back(plain_run(index.snippet(hit)));
                page.blocks.push_back(std::move(snippet));
            }
            Block why{};
            why.kind = BlockKind::definition;
            why.runs.push_back(italic_run(hit.why));
            page.blocks.push_back(std::move(why));
        }
        if (hits.size() > hits_shown) {
            Block more{};
            more.kind = BlockKind::paragraph;
            more.runs.push_back(italic_run(std::to_string(hits.size() - hits_shown) +
                                           " more in this group: add words, or search under an address."));
            page.blocks.push_back(std::move(more));
        }
    }
    return page;
}

Page ReferenceBrowser::about_page() const {
    // Every sentence here is one the devkit already says: its README (the
    // GUI.Forms family), Pocket Reference's README and LICENSE, and the
    // business card's own description of its gesture.
    const Book &book = (*content_).book;
    Page page{};
    page.id = std::string(about_id);
    page.title = "About Pocket Reference";
    page.crumbs.push_back(Crumb{"home", "GUI.Forms"});
    page.crumbs.push_back(Crumb{page.id, page.title});
    add_block(page, BlockKind::heading1, {plain_run("About Pocket Reference")});
    add_block(page, BlockKind::paragraph,
        {plain_run("Pocket Reference is the book of GUI.Forms as a desktop program: the user guide, how GUI.Forms "
                   "works, the API reference, the STXC proof, STXlib's pages, building, development and the release "
                   "notes, in one window and through four agent tools. It reads one file, "),
         code_run("reference.pack"), plain_run(", made at build time from the docs of exactly the GUI.Forms build it links.")});
    add_block(page, BlockKind::paragraph, {plain_run("This pack: GUI.Forms " + book.version() + " · " + book.commit() + " · " +
                                         std::to_string(book.page_count()) + " pages · " +
                                         std::to_string((*content_).index.section_count()) + " addresses.")});
    add_block(page, BlockKind::heading2, {plain_run("Malkuthsoft")});
    add_block(page, BlockKind::paragraph,
        {plain_run("Pocket Reference is made by Malkuthsoft, with GUI.Forms, the toolkit it documents. Malkuthsoft "
                   "publishes the GUI.Forms family as "),
         code_run("malkuth-software"), plain_run(" on GitHub:")});
    add_block(page, BlockKind::list_item, {code_run("gui_forms"), plain_run(": the toolkit: controls, hosts, the CPU renderer, the C ABI and the SDK.")});
    add_block(page, BlockKind::list_item, {code_run("gui_forms_devkit"), plain_run(": where applications are built: the devkit harness and app template, Pocket Reference, the Gallery and the demonstrators.")});
    add_block(page, BlockKind::list_item, {code_run("stxlib"), plain_run(": the boundary library between GUI.Forms and the host: platform services, algorithms and the allocator.")});
    add_block(page, BlockKind::list_item, {code_run("stx"), plain_run(": small self-contained C++20 packages: zlib, PNG, the CPU Skia derivative and others.")});
    add_block(page, BlockKind::list_item, {code_run("template_harness"), plain_run(": the shared build harness: the pinned toolchain, caches, checkers and reusable CI.")});
    add_block(page, BlockKind::list_item, {code_run("gui_forms_tests"), plain_run(": GUI.Forms' tests, built against the test cache its CI publishes.")});
    add_block(page, BlockKind::list_item, {code_run("pyguiforms"), plain_run(": Python over the C ABI.")});
    add_block(page, BlockKind::paragraph, {plain_run("Pocket Reference is MIT licensed: Copyright (c) 2026 Malkuth Software.")});
    add_block(page, BlockKind::heading2, {plain_run("The business card")});
    add_block(page, BlockKind::paragraph,
        {plain_run("Beside this page lies Malkuthsoft's business card, the one every GUI.Forms program carries. Click "
                   "it, or press Enter or Space on it, to hold it in the hand; there its website opens the Malkuthsoft "
                   "site, and Escape puts it away. Holding D while pressing the secondary button on the card's vendor "
                   "name turns the diagnostic overlay on, and again off: the invalidation outlines and the counters "
                   "card over every window.")});
    return page;
}

bool ReferenceBrowser::go_to_address(std::string_view address) {
    const std::size_t section = (*content_).index.section_at(address);
    if (section == no_section)
        return false;
    const Place place = (*content_).index.place(section);
    navigate(place.anchor.empty() ? place.page : place.page + "#" + place.anchor, true);
    return true;
}

void ReferenceBrowser::navigate(std::string_view target, bool record) {
    std::string_view page_id = target;
    std::string_view anchor{};
    const std::size_t hash = target.find('#');
    if (hash != std::string_view::npos && !target.starts_with(search_prefix) && !target.starts_with(names_prefix)) {
        page_id = target.substr(0U, hash);
        anchor = target.substr(hash + 1U);
    }
    // The names as typed replace the page shown without entering the
    // history: Back, or emptying the field, returns to the page they
    // covered.
    if (target.starts_with(names_prefix))
        record = false;
    if (record) {
        if (!history_.empty())
            history_.resize(position_ + 1U);
        if (history_.empty() || history_.back() != target)
            history_.push_back(std::string(target));
        position_ = history_.size() - 1U;
    }
    if (page_id == current_page_ && !page_id.empty()) {
        if (!anchor.empty())
            static_cast<void>((*page_view_).scroll_to_anchor(anchor));
        else
            (*page_view_).scroll_to_top();
        update_commands();
        return;
    }
    if (page_id == about_id)
        show_page(about_page(), anchor);
    else if (page_id.starts_with(search_prefix))
        show_page(search_page(page_id.substr(search_prefix.size()), false), anchor);
    else if (page_id.starts_with(names_prefix))
        show_page(search_page(page_id.substr(names_prefix.size()), true), anchor);
    else
        show_page((*content_).book.page(page_id), anchor);
    update_commands();
}

void ReferenceBrowser::show_page(Page page, std::string_view anchor) {
    current_page_ = page.id;
    const bool about = current_page_ == about_id;
    if ((*about_column_).visible.read() != about) {
        (*about_column_).visible = about;
        if (about) {
            const gf::Size card = (*about_card_).measure(gf::Size{about_card_width, 100000.0});
            (*about_card_).set_requested_bounds(gf::Rect{about_card_margin, about_card_margin, card.width, card.height});
        }
    }
    // Segment ids are stable IDs, which page ids are not: a segment is
    // named by its place, and crumb_targets_ holds the page it opens.
    std::vector<gf::BreadcrumbSegment> segments;
    crumb_targets_.clear();
    for (const Crumb &crumb : page.crumbs) {
        segments.push_back(
            gf::BreadcrumbSegment{"crumb." + std::to_string(crumb_targets_.size()), crumb.label, crumb.label, true});
        crumb_targets_.push_back(crumb.id);
    }
    (*window_.reference_address).set_segments(std::move(segments));
    window_.text = page.title + " - Pocket Reference";
    (*window_.reference_status).set_item_text("status.source", page.source);
    page_status_ = page.title;
    (*page_view_).set_page(std::move(page));
    if (!anchor.empty())
        static_cast<void>((*page_view_).scroll_to_anchor(anchor));
    set_status(page_status_);
    select_in_tree(current_page_);
    run_find();
}

void ReferenceBrowser::go_back() {
    // Back from the names as typed is the page they covered.
    if (current_page_.starts_with(names_prefix)) {
        on_search_cleared();
        return;
    }
    if (position_ == 0U || history_.empty())
        return;
    --position_;
    const std::string target = history_[position_];
    navigate(target, false);
}

void ReferenceBrowser::go_forward() {
    if (position_ + 1U >= history_.size())
        return;
    ++position_;
    const std::string target = history_[position_];
    navigate(target, false);
}

void ReferenceBrowser::update_commands() {
    for (const std::shared_ptr<gf::Command> &each : commands_) {
        if ((*each).stable_id() == "back")
            (*each).set_enabled(position_ > 0U);
        else if ((*each).stable_id() == "forward")
            (*each).set_enabled(position_ + 1U < history_.size());
    }
}

void ReferenceBrowser::set_status(std::string_view text) {
    (*window_.reference_status).set_item_text("status.text", std::string(text));
}

void ReferenceBrowser::show_find(std::string_view query) {
    (*(*page_pane_).page_find_bar).visible = true;
    if (!query.empty())
        (*(*page_pane_).page_find_text).text = std::string(query);
    window_.request_focus((*page_pane_).page_find_text);
    run_find();
}

void ReferenceBrowser::hide_find() {
    (*(*page_pane_).page_find_bar).visible = false;
    (*page_view_).clear_find();
    window_.request_focus(page_view_);
}

void ReferenceBrowser::run_find() {
    if (!(*(*page_pane_).page_find_bar).visible.read())
        return;
    const std::string query = (*(*page_pane_).page_find_text).text.read();
    const bool match_case = (*(*page_pane_).page_match_case).checked.read();
    const std::size_t count = (*page_view_).find(query, match_case);
    std::string shown;
    if (query.empty())
        shown = "";
    else if (count == 0U)
        shown = "No matches";
    else
        shown = std::to_string((*page_view_).find_position()) + " of " + std::to_string(count);
    (*(*page_pane_).page_find_count).text = shown;
}

void ReferenceBrowser::set_filter(std::string_view filter) {
    (*(*contents_).contents_filter).text = std::string(filter);
    on_filter(std::string(filter));
}

// Copy or Select All with the page not focused (the page answers them
// itself when it is): a focused text box (the find text, the filter, the
// search field) takes them, else the page.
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
    if (copy)
        static_cast<void>((*page_view_).copy());
    else
        (*page_view_).select_all();
}

void ReferenceBrowser::open_link(std::string_view target) {
    // A link leaving the book (a web address, or a page of GUI.Forms' docs
    // the book does not hold) is said, not followed.
    if (outside_the_book(target)) {
        set_status("Outside the book: " + std::string(target));
        return;
    }
    navigate(target, true);
}

void ReferenceBrowser::hover_link(std::string_view target) {
    if (target.empty()) {
        set_status(page_status_);
        return;
    }
    if (outside_the_book(target)) {
        set_status("Outside the book: " + std::string(target));
        return;
    }
    std::string_view page_id = target.substr(0U, target.find('#'));
    const std::string_view title = (*content_).book.title_of(page_id);
    std::string shown = std::string(target);
    if (!title.empty())
        shown = std::string(title) + "  (" + std::string(target) + ")";
    set_status(shown);
}

void ReferenceBrowser::on_command(const gf::CommandInvocation &invocation) {
    const std::string &id = invocation.command_id;
    constexpr std::string_view interface_prefix = "interface.";
    if (id.starts_with(interface_prefix)) {
        const std::string_view wanted = std::string_view(id).substr(interface_prefix.size());
        const std::string refusal = launcher_ != nullptr ? (*launcher_).open(wanted)
                                                         : std::string("Interfaces open in the running program.");
        if (!refusal.empty())
            set_status(refusal);
        return;
    }
    if (id == "back")
        go_back();
    else if (id == "forward")
        go_forward();
    else if (id == "home")
        navigate("home", true);
    else if (id == "about")
        navigate(about_id, true);
    else if (id == "copy" || id == "select-all")
        edit_focused(id == "copy");
    else if (id == "find")
        show_find("");
    else if (id == "contents")
        (*window_.reference_split).set_first_collapsed(!(*window_.reference_split).first_collapsed());
    else if (id == "find-close")
        hide_find();
    else if (id == "search")
        window_.request_focus(window_.reference_search);
    else if (id == "find-next" || id == "find-previous") {
        if (!(*(*page_pane_).page_find_bar).visible.read()) {
            show_find("");
            return;
        }
        if (id == "find-next")
            (*page_view_).find_next();
        else
            (*page_view_).find_previous();
        const std::size_t count = (*page_view_).find_count();
        if (count > 0U)
            (*(*page_pane_).page_find_count).text =
                std::to_string((*page_view_).find_position()) + " of " + std::to_string(count);
    }
}

void ReferenceBrowser::on_tree_selection(const gf::TreeSelectionChange &change) {
    if (selecting_ || !change.current_id.starts_with("row."))
        return;
    const std::size_t row = static_cast<std::size_t>(std::stoul(change.current_id.substr(4U)));
    const std::vector<ContentsRow> &rows = (*content_).book.contents();
    if (row < rows.size() && rows[row].id != current_page_)
        navigate(rows[row].id, true);
}

void ReferenceBrowser::on_crumb(const std::string &id) {
    if (!id.starts_with("crumb."))
        return;
    const std::size_t index = static_cast<std::size_t>(std::stoul(id.substr(6U)));
    if (index < crumb_targets_.size()) {
        const std::string target = crumb_targets_[index];
        navigate(target, true);
    }
}

void ReferenceBrowser::on_address(const std::string &text) {
    // A typed address: the book's address of a section, a page id, a type's
    // name, else a search.
    if (text.empty())
        return;
    if (go_to_address(text))
        return;
    const std::string_view typed(text);
    const std::string_view page_id = typed.substr(0U, typed.find('#'));
    if ((*content_).book.has_page(page_id)) {
        navigate(typed, true);
        return;
    }
    const std::string as_type = "type/" + text;
    const std::string_view as_type_view(as_type);
    if ((*content_).book.has_page(as_type_view.substr(0U, as_type_view.find('#')))) {
        navigate(as_type, true);
        return;
    }
    navigate(std::string(search_prefix) + text, true);
}

void ReferenceBrowser::on_search_text(const std::string &text) {
    // As typed: the names only, laid out once for each change of the text.
    if (text.size() < names_after) {
        if (current_page_.starts_with(names_prefix))
            on_search_cleared();
        return;
    }
    navigate(std::string(names_prefix) + text, false);
}

void ReferenceBrowser::on_search_entered(const std::string &text) {
    if (text.empty())
        return;
    if (go_to_address(text))
        return;
    navigate(std::string(search_prefix) + text, true);
}

void ReferenceBrowser::on_search_cleared() {
    // Back to the page the history stands on, which the names covered.
    if (!current_page_.starts_with(names_prefix) || history_.empty())
        return;
    const std::string target = history_[position_];
    current_page_.clear();
    navigate(target, false);
}

void ReferenceBrowser::on_filter(const std::string &text) {
    filter_ = text;
    fill_tree();
    select_in_tree(current_page_);
}

void ReferenceBrowser::on_find_text(const std::string &) { run_find(); }

void ReferenceBrowser::on_match_case(bool) { run_find(); }

} // namespace pocket_reference
