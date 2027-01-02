// SPDX-License-Identifier: MIT
#pragma once
// ReferenceBrowser: Pocket Reference's behaviour over its frame
// (forms/reference_frame.form: the menus, the status bar and the place the
// book fills). The frame is shown by Pocket Reference's own window
// (forms/reference_window.form), or in place inside another program's
// window (the malkuthsoft.com site's card): only its own window takes the
// entry's title and the keyboard shortcuts, which a window binds for all of
// its controls; in another program's window the viewer's buttons and the
// keys it answers itself do it.
// The book is GUI.Forms' HelpBookViewer over the content's helpbook section
// (src/reference_help.hpp), filling the frame: its Contents, Index and
// Search, the page with its find bar, the history and search as you type
// are the library's, as every program's help is (help plan stage 8). The
// viewer's labelled bar is hidden (PROPOSAL, claude/pr-control-bar-proposal);
// the browser adds Pocket Reference's own:
//
// - the browser bar (the frame's reference.navbar): GUI.Theme's navigation
//   keys for Back, Forward and Home, and one find field over the whole book;
// - with the interfaces, the menus View (the two layouts) and Mockups (the
//   interfaces, each in its own window); nothing else, since the bar, the
//   tabs and the keys do the rest; without them, no menu bar;
// - the window's two layouts, on the View menu: the book, or the Showcase
//   (src/showcase_view.hpp), which hides the book, turns off the menu items
//   that act on it and shows what the Mockups menu chooses in place;
// - the figures the pages show, loaded as a page first names them: a
//   control's PNGs at 1x and 2x, and a book figure's drawing (its outlined
//   SVG) rasterized by GUI.Forms' vector reader for the window's scale when
//   its page is shown, kept until the scale changes, then drawn again for
//   the new one (never per frame or event);
// - the About page, with Malkuthsoft's business card in a column beside the
//   book while it is shown;
// - the status bar's page source and pack;
// - the book's agent tools (src/reference_tools.hpp), for as long as it
//   lives.
//
// Built without the interfaces (POCKET_REFERENCE_INTERFACES not defined:
// the malkuthsoft.com site's web book), the Mockups menu and the Showcase
// layout are left out and the book is the frame's one layout.
//
// A link that leaves the book (a web address, a page of GUI.Forms' docs the
// book does not hold) is said in the viewer's status and never followed.
#include "layout_setting.hpp"
#include "reference_document.hpp"
#include "reference_help.hpp"
#include "reference_tools.hpp"
#include "reference_frame_form.hpp"   // generated from forms/reference_frame.form
#if defined(POCKET_REFERENCE_INTERFACES)
#include "showcase_view.hpp"
#endif

#include <gui_forms/component/component/component.hpp>
#include <gui_forms/components/business_card/business_card.hpp>
#include <gui_forms/controls/help_book_viewer.hpp>
#include <gui_forms/controls/panel.hpp>
#include <gui_forms/image_list/image_list/image_list.hpp>
#include <gui_forms/window/window.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace pocket_reference {

class FigureScaleWatch;
class InterfaceLauncher;
class ShowcaseView;

class ReferenceBrowser final : public gui_forms::Component {
  public:
    // Whose window the frame is shown in.
    enum class WindowUse : std::uint8_t {
        // Pocket Reference's own: the browser sets its title to the entry's
        // and binds the shortcuts to it.
        own,
        // Another program's: the browser leaves its title and keys alone.
        hosted,
    };
    // Shares the content (the book, its index and its section); borrows the
    // frame and the window it is shown in, which outlive the browser's use
    // of them (the run owns the window; the browser is ended after the run,
    // or before the host's control that holds the frame is released). The
    // frame is in the window before attach().
    ReferenceBrowser(std::shared_ptr<const ReferenceContent> content, ReferenceFrame &frame,
                     gui_forms::Window &window, WindowUse use);
    ReferenceBrowser(const ReferenceBrowser &) = delete;
    ReferenceBrowser &operator=(const ReferenceBrowser &) = delete;
    ~ReferenceBrowser() override;

    // Puts the viewer and the About column in the frame, builds the menus
    // and the status bar, gives the viewer the section and shows `start`
    // (navigate), else the book's home.
    void attach(std::string_view start);

    // Opens a place: a record's stable ID, a page id of the book or an
    // address of its index, each with "#anchor" or not, or "search:<query>"
    // (the full results). False, changing nothing, when it names no place.
    bool navigate(std::string_view target);
    void show_find(std::string_view query);
    // The Index tab with `keyword` typed.
    void show_index(std::string_view keyword);
    // The launcher the Mockups menu opens interfaces with; null (the
    // default) leaves the menu's items doing nothing but saying so.
    void set_launcher(InterfaceLauncher *launcher) noexcept;
    // Where a layout chosen from the View menu is remembered; null (the
    // default) remembers nothing.
    void set_layout_setting(LayoutSetting *setting) noexcept { layout_setting_ = setting; }
    // Shows the book or the Showcase, after attach. Remembers nothing.
    void set_layout(WindowLayout layout);

    [[nodiscard]] const std::shared_ptr<gui_forms::HelpBookViewer> &viewer() const noexcept { return viewer_; }

  private:
    friend class FigureScaleWatch;

    void on_command(const gui_forms::CommandInvocation &invocation);
    // The window's title, in Pocket Reference's own window only.
    void set_title(std::string title);
    void on_navigated(const std::string &entry);
    // The title, the status and the About column of the entry the book shows.
    void show_entry();
    void choose_layout(WindowLayout layout);
    void open_interface(std::string_view id);
    void on_external_link(gui_forms::HelpLinkActivation &activation);
    std::shared_ptr<gui_forms::Command> command(std::string id, std::string label, std::string shortcut);
    void bind_key(gui_forms::Command &command, std::uint32_t key, gui_forms::Modifier modifiers);
    void build_menus();
    void build_navbar();
    void on_find_text(const std::string &text);
    void on_find_cleared();
    void on_find_entered(const std::string &text);
    void build_status();
    // Loads the figures the page shown names that are not loaded yet, and
    // gives the viewer the new list when there are any.
    void load_figures();
    // The drawn figures again at the window's new scale (FigureScaleWatch,
    // the settle's scale step, before its layout).
    void redraw_figures(double scale);
    // `figure`'s drawing rasterized at `scale`, sized for its box in the
    // book (its intrinsic size times the scale), as a window image; false
    // when it does not decode, read or raster.
    bool draw_figure(const FigureImage &figure, double scale, gui_forms::HelpBookImage &shown);
    void show_about_column(bool shown);
    void update_commands();

    std::shared_ptr<const ReferenceContent> content_;
    // Declared after the content it publishes to the tools.
    ReferenceTools tools_;
    ReferenceFrame &frame_;
    gui_forms::Window &window_;
    WindowUse use_;
    std::shared_ptr<gui_forms::HelpBookViewer> viewer_;
    // The About page's column at the book's right, holding the business
    // card; shown only while the About page is.
    std::shared_ptr<gui_forms::Panel> about_column_;
    std::shared_ptr<gui_forms::BusinessCard> about_card_;
    std::vector<std::shared_ptr<gui_forms::Command>> commands_;
    std::vector<gui_forms::AcceleratorToken> accelerators_;
    // The figures' images, loaded as pages name them, and what the viewer
    // has of them.
    std::shared_ptr<gui_forms::ImageList> figure_images_;
    std::vector<gui_forms::HelpBookImage> figures_shown_;
    // The shown figures that are drawings: the image name and its figure,
    // whose rasters (window images the browser made, named in
    // figures_shown_) are drawn again when the scale changes.
    struct DrawnFigure final {
        std::string image;
        const FigureImage *figure{};
    };
    std::vector<DrawnFigure> drawn_figures_;
    // In the frame, told of scale changes; forgets the browser when it ends.
    std::shared_ptr<FigureScaleWatch> scale_watch_;
    InterfaceLauncher *launcher_{};
    LayoutSetting *layout_setting_{};
    WindowLayout layout_{WindowLayout::reference};
    std::shared_ptr<gui_forms::Command> layout_reference_;
    std::shared_ptr<gui_forms::Command> layout_showcase_;
    // Made when the Showcase is first shown.
    std::shared_ptr<ShowcaseView> showcase_;
    // The book's current entry.
    std::string entry_;
};

} // namespace pocket_reference
