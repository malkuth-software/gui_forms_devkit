// SPDX-License-Identifier: MIT
#pragma once
// ReferenceBrowser: Pocket Reference's behaviour over the forms. The window
// (forms/reference_window.form) holds the menus, the navigation bar, the
// split and the status bar; the contents pane (forms/contents_pane.form) and
// the page pane (forms/page_pane.form) go into the split's two panels. The
// browser keeps the history, follows links, filters the contents, searches
// the book (src/reference_index.hpp) and runs find in page, and registers
// the book's agent tools (src/reference_tools.hpp) for as long as it lives.
//
// The search field: as the reader types, the page shows the names that
// match (the address, exact names, names beginning with it, names one letter
// away), laid out once a keystroke; Enter shows the full results as a page
// of its own, in the history, each group with its label and count, each hit
// with its place in the book, a snippet and why it is there. An address
// typed and entered goes straight to its place.
#include "contents_pane_form.hpp"     // generated from forms/contents_pane.form
#include "page_pane_form.hpp"         // generated from forms/page_pane.form
#include "reference_document.hpp"
#include "reference_index.hpp"
#include "reference_page.hpp"
#include "reference_tools.hpp"
#include "reference_window_form.hpp"  // generated from forms/reference_window.form

#include <gui_forms/component/component/component.hpp>
#include <gui_forms/components/business_card/business_card.hpp>
#include <gui_forms/controls/panel.hpp>

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace pocket_reference {

class InterfaceLauncher;

class ReferenceBrowser final : public gui_forms::Component, public ReferencePageListener {
  public:
    // Shares the content (the book and its index); borrows the window,
    // which outlives the browser's use of it (the run owns the window; the
    // browser is ended after the run).
    ReferenceBrowser(std::shared_ptr<const ReferenceContent> content, ReferenceWindow &window);
    ReferenceBrowser(const ReferenceBrowser &) = delete;
    ReferenceBrowser &operator=(const ReferenceBrowser &) = delete;

    // Builds the panes, menus, images and connections; then shows `start`.
    void attach(std::string_view start);

    // Opens a target: a page id, then "#anchor" or nothing,
    // "search:<query>" (the full results) or "names:<query>" (the names as
    // typed, never recorded). `record` adds it to the history.
    void navigate(std::string_view target, bool record);
    void go_back();
    void go_forward();
    void show_find(std::string_view query);
    void hide_find();
    void set_filter(std::string_view filter);
    // The pointer stands on the link `target` (for a capture).
    void show_hover(std::string_view target) { hover_link(target); }
    // The launcher the Mockups menu opens interfaces with; null (the
    // default) leaves the menu's items doing nothing but saying so.
    void set_launcher(InterfaceLauncher *launcher) noexcept { launcher_ = launcher; }

    void open_link(std::string_view target) override;
    void hover_link(std::string_view target) override;

  private:
    void on_command(const gui_forms::CommandInvocation &invocation);
    void on_tree_selection(const gui_forms::TreeSelectionChange &change);
    void on_crumb(const std::string &id);
    void on_search_text(const std::string &text);
    void on_search_entered(const std::string &text);
    void on_search_cleared();
    void on_address(const std::string &text);
    void on_filter(const std::string &text);
    void on_find_text(const std::string &text);
    void on_match_case(bool checked);
    void edit_focused(bool copy);
    std::shared_ptr<gui_forms::Command> command(std::string id, std::string label, std::string shortcut);
    void bind_key(gui_forms::Command &command, std::uint32_t key, gui_forms::Modifier modifiers);
    void build_menus();
    void build_status();
    void load_images();
    void fill_tree();
    void select_in_tree(std::string_view page_id);
    void show_page(Page page, std::string_view anchor);
    [[nodiscard]] Page search_page(std::string_view query, bool names_only) const;
    // The About page: Pocket Reference and Malkuthsoft, beside Malkuthsoft's
    // business card.
    [[nodiscard]] Page about_page() const;
    // Opens the place an address names, when one does; false otherwise.
    bool go_to_address(std::string_view address);
    void run_find();
    void update_commands();
    void set_status(std::string_view text);

    std::shared_ptr<const ReferenceContent> content_;
    // Declared after the content it publishes to the tools.
    ReferenceTools tools_;
    ReferenceWindow &window_;
    std::shared_ptr<ContentsPane> contents_;
    std::shared_ptr<PagePane> page_pane_;
    std::shared_ptr<ReferencePage> page_view_;
    // The About page's column at the page's right, holding the business
    // card on the page; shown only while the About page is.
    std::shared_ptr<gui_forms::Panel> about_column_;
    std::shared_ptr<gui_forms::BusinessCard> about_card_;
    std::vector<std::shared_ptr<gui_forms::Command>> commands_;
    std::vector<gui_forms::AcceleratorToken> accelerators_;
    std::shared_ptr<gui_forms::ImageList> tree_images_;
    // The figures' images, loaded as pages show them.
    std::shared_ptr<gui_forms::ImageList> figure_images_;
    std::vector<std::string> crumb_targets_;
    std::string filter_;
    std::vector<std::string> history_;
    std::size_t position_{};
    std::string current_page_;
    std::string page_status_;
    InterfaceLauncher *launcher_{};
    bool selecting_{};
};

} // namespace pocket_reference
