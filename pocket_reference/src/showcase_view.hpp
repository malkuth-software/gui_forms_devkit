// SPDX-License-Identifier: MIT
#pragma once
// ShowcaseView: the window's Showcase layout (forms/reference_window.form,
// showcase.panel). Every interface of the catalogue but the reference stands
// in a list by group; the chosen one is shown beside it under its title and
// summary.
//
// One entry exists at a time: it is made when it is chosen and disposed when
// another takes its place or the layout is left. An entry that is a control
// tree (InterfaceSpec::show) is shown in place, at its design size or larger,
// and scrolled when the window is smaller. An entry that is a whole window
// is only described here, and opens in its own window on a double click,
// Enter or the button.
#include "interfaces/interface_catalogue.hpp"
#include "reference_window_form.hpp"  // generated from forms/reference_window.form

#include <gui_forms/component/component/component.hpp>
#include <gui_forms/control/control/control.hpp>
#include <gui_forms/controls/button.hpp>
#include <gui_forms/controls/list_view.hpp>

#include <memory>
#include <string>
#include <string_view>

namespace pocket_reference {

class InterfaceLauncher;

class ShowcaseView final : public gui_forms::Component {
  public:
    // Borrows the window, which outlives the view's use of it.
    explicit ShowcaseView(ReferenceWindow &window) : window_(window) {}

    // Fills the list; once, while the view is held by a shared pointer.
    void build();
    // What opens an entry in its own window; null, and the button says so.
    void set_launcher(InterfaceLauncher *launcher) noexcept { launcher_ = launcher; }

    // Shows the layout, with the list's chosen entry when it has one.
    void enter();
    // Hides it and disposes the entry shown.
    void leave();
    // Chooses entry `id` as a click in the list does, handing it `detail`; an
    // entry that is a whole window opens in one.
    void open(std::string_view id, std::string_view detail);

  private:
    void on_selection(const gui_forms::ListViewSelectionChange &change);
    void on_activated(const gui_forms::ListViewItemActivation &activation);
    void on_open(gui_forms::ButtonBase &button);
    // A page asks for another entry, from inside a handler of its own: the
    // entry changes at the next dispatcher turn, once that handler is done.
    void on_page_asks(std::string_view id, std::string_view detail);
    void present(const InterfaceSpec &spec, std::string_view detail);
    void release();
    void open_window(const InterfaceSpec &spec);
    void say(std::string text);

    ReferenceWindow &window_;
    InterfaceLauncher *launcher_{};
    // The entry described in the head, a row of the catalogue, and its tree
    // when it is shown in place.
    const InterfaceSpec *chosen_{};
    std::shared_ptr<gui_forms::Control> shown_{};
    // While open() moves the list's selection, which it presents itself.
    bool selecting_{};
};

} // namespace pocket_reference
