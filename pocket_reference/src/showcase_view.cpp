// SPDX-License-Identifier: MIT
#include "showcase_view.hpp"

#include "interfaces/interface_launcher.hpp"

#include <gui_forms/dispatcher/operation/dispatch_operation.hpp>
#include <gui_forms/event/event/event.hpp>

#include <stxlib/optional.hpp>

#include <array>
#include <cstddef>
#include <utility>
#include <vector>

namespace gf = gui_forms;

namespace pocket_reference {
namespace {

constexpr std::array<InterfaceGroup, 3> shown_groups{InterfaceGroup::exhibits, InterfaceGroup::mockups,
                                                     InterfaceGroup::views};
// An entry of the list: its title over the start of its summary.
constexpr gf::Size entry_size{258.0, 42.0};

// Sets a flag for a scope.
class HeldFlag final {
  public:
    explicit HeldFlag(bool &flag) noexcept : flag_(flag) { flag_ = true; }
    ~HeldFlag() { flag_ = false; }
    HeldFlag(const HeldFlag &) = delete;
    HeldFlag &operator=(const HeldFlag &) = delete;
    HeldFlag(HeldFlag &&) = delete;
    HeldFlag &operator=(HeldFlag &&) = delete;

  private:
    bool &flag_;
};

// A page's request, run once the page's own handler is done.
struct OpenEntry final {
    ShowcaseView *view{};
    std::string id{};
    std::string detail{};
    void operator()() const { (*view).open(id, detail); }
};

} // namespace

void ShowcaseView::build() {
    gf::ListView &entries = *frame_.showcase_entries;
    entries.view = gf::ListViewView::tile;
    entries.tile_size = entry_size;
    entries.multi_select = false;
    std::vector<gf::ListViewColumn> columns(2U);
    columns[0].stable_id = "title";
    columns[0].text = "Name";
    columns[1].stable_id = "summary";
    columns[1].text = "Summary";
    entries.set_columns(std::move(columns));
    std::vector<gf::ListViewGroup> groups;
    std::vector<gf::ListViewItem> items;
    for (const InterfaceGroup group : shown_groups) {
        for (const InterfaceSpec &spec : interfaces()) {
            if (spec.group != group)
                continue;
            gf::ListViewItem item{};
            item.stable_id = std::string(spec.id);
            item.text = std::string(spec.title);
            item.sub_items = {std::string(spec.summary)};
            item.group = std::string(group_id(group));
            items.push_back(std::move(item));
        }
        gf::ListViewGroup shown{};
        shown.stable_id = std::string(group_id(group));
        shown.header = std::string(group_label(group));
        groups.push_back(std::move(shown));
    }
    entries.set_groups(std::move(groups));
    entries.set_items(std::move(items));
    gf::on(entries.selection_changed(), *this, &ShowcaseView::on_selection);
    gf::on(entries.item_activated(), *this, &ShowcaseView::on_activated);
    gf::on((*frame_.showcase_open).clicked(), *this, &ShowcaseView::on_open);
}

void ShowcaseView::enter() {
    (*frame_.showcase_panel).visible = true;
    if (chosen_ != nullptr)
        present(*chosen_, {});
    window_.request_focus(frame_.showcase_entries);
}

void ShowcaseView::leave() {
    release();
    (*frame_.showcase_panel).visible = false;
}

void ShowcaseView::open(std::string_view id, std::string_view detail) {
    gf::ListView &entries = *frame_.showcase_entries;
    const stxlib::Optional<std::size_t> row = entries.index_of(id);
    const InterfaceSpec *const spec = find_interface(id);
    if (spec == nullptr || row.absent())
        return;
    {
        const HeldFlag selecting(selecting_);
        entries.set_focused_index(row);
        entries.set_selected(*row.value(), true);
        entries.ensure_visible(*row.value());
    }
    present(*spec, detail);
    if ((*spec).show == nullptr)
        open_window(*spec);
}

void ShowcaseView::on_selection(const gf::ListViewSelectionChange &change) {
    static_cast<void>(change);
    if (selecting_)
        return;
    const gf::ListView &entries = *frame_.showcase_entries;
    const std::vector<std::size_t> selected = entries.selected_indices();
    // An empty selection keeps the entry shown.
    if (selected.empty())
        return;
    const InterfaceSpec *const spec = find_interface(entries.items()[selected.front()].stable_id);
    if (spec != nullptr && spec != chosen_)
        present(*spec, {});
}

void ShowcaseView::on_activated(const gf::ListViewItemActivation &activation) {
    const InterfaceSpec *const spec = find_interface(activation.item_id);
    if (spec != nullptr && (*spec).show == nullptr)
        open_window(*spec);
}

void ShowcaseView::on_open(gf::ButtonBase &button) {
    static_cast<void>(button);
    if (chosen_ != nullptr)
        open_window(*chosen_);
}

void ShowcaseView::on_page_asks(std::string_view id, std::string_view detail) {
    // Cancelled by the window when the panel goes first.
    const gf::DispatchOperation posted =
        window_.begin_invoke(frame_.showcase_panel, OpenEntry{this, std::string(id), std::string(detail)});
    static_cast<void>(posted);
}

void ShowcaseView::present(const InterfaceSpec &spec, std::string_view detail) {
    std::shared_ptr<gf::Control> made;
    if (spec.show != nullptr) {
        const InterfacePlace place{
            window_, InterfaceOpener::bind<ShowcaseView, &ShowcaseView::on_page_asks>(*this), detail};
        made = spec.show(place);
    }
    release();
    chosen_ = &spec;
    if (titles_)
        window_.text = std::string(spec.title) + " - Pocket Reference";
    (*frame_.showcase_title).text = std::string(spec.title);
    (*frame_.showcase_summary).text = std::string(spec.summary);
    (*frame_.showcase_open).enabled = true;
    say(made ? std::string() : std::string("This entry opens in its own window."));
    if (!made)
        return;
    gf::Panel &stage = *frame_.showcase_stage;
    if (!spec.scrolls) {
        // Laid out once at its design size, which its anchors are measured
        // from, before it follows the stage; the stage scrolls it below that.
        (*made).set_requested_bounds(gf::Rect{0.0, 0.0, spec.size.width, spec.size.height});
        (*made).minimum_size = spec.size;
        stage.auto_scroll_min_size = spec.size;
        stage.add_child(made);
        window_.perform_layout();
        (*made).dock = gf::DockStyle::fill;
    } else {
        (*made).dock = gf::DockStyle::fill;
        stage.add_child(made);
    }
    shown_ = std::move(made);
}

void ShowcaseView::release() {
    if (!shown_)
        return;
    // Disposing the tree takes it out of the stage and stops what it runs.
    const std::shared_ptr<gf::Control> leaving = std::move(shown_);
    shown_.reset();
    (*leaving).dispose();
    (*frame_.showcase_stage).auto_scroll_min_size = gf::Size{};
}

void ShowcaseView::open_window(const InterfaceSpec &spec) {
    const std::string refusal = launcher_ != nullptr ? (*launcher_).open(spec.id)
                                                     : std::string("Interfaces open in the running program.");
    if (!refusal.empty())
        say(refusal);
}

void ShowcaseView::say(std::string text) {
    (*frame_.reference_status).set_item_text("status.source", std::move(text));
}

} // namespace pocket_reference
