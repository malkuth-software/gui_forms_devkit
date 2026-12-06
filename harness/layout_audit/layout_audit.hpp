// SPDX-License-Identifier: MIT
// The layout audit: a class test any GUI.Forms application can run over its
// pages or views. Layout runs on change, never per event
// (GUI.Forms docs/user/retained-layout.md): scrolling is a translation of
// placed content, hovering repaints, and a resize lays out only the controls
// whose size changed. The audit drives each page through the three and reads
// the window's layout audit (SurfaceRoot::set_layout_audit,
// take_layout_runs); a control whose layout ran while its inputs were
// unchanged is a finding.
//
// - Scrolling: every ScrollableControl in the window that can move is
//   scrolled down by notches, then back. No layout may run, apart from the
//   first layout of a control the scroll brought into being (its size before
//   was zero).
// - Hovering: the pointer moves over a grid across the client area, then
//   leaves the window. No layout may run.
// - Resizing: the window grows, then shrinks back. A control may be arranged
//   at most once per settle, and only when its size changed.
//
// Controls named in Options::exempt are not reported (a status bar whose
// text follows the hovered item, say). Header only; link GUIForms::Application.
#pragma once

#include <gui_forms/control/control/control.hpp>
#include <gui_forms/controls/scrollable_control.hpp>
#include <gui_forms/events/input_events/input_events.hpp>
#include <gui_forms/layout/diagnostics/layout_diagnostics.hpp>
#include <gui_forms/types/geometry/geometry.hpp>
#include <gui_forms/window/window.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace devkit::layout_audit {

// The pages or views an application shows in one window. show(index) puts
// page `index` on screen as the application does (a navigation, a tab).
class Pages {
  public:
    virtual ~Pages() = default;
    [[nodiscard]] virtual std::size_t count() const = 0;
    [[nodiscard]] virtual std::string name(std::size_t index) const = 0;
    virtual void show(std::size_t index) = 0;
};

struct Finding final {
    std::string page{};
    // scroll, hover or resize.
    std::string step{};
    std::string stable_id{};
    std::string what{};
};

struct Options final {
    std::size_t scroll_notches{6U};
    double notch{40.0};
    std::size_t hover_columns{8U};
    std::size_t hover_rows{6U};
    gui_forms::Size grow_by{48.0, 36.0};
    std::vector<std::string> exempt{};
};

namespace detail {

inline bool exempt(const Options &options, std::string_view stable_id) {
    for (const std::string &name : options.exempt) {
        if (name == stable_id)
            return true;
    }
    return false;
}

// Lays the window out and drops what the audit recorded so far.
inline void settle(gui_forms::Window &window) {
    window.perform_layout();
    static_cast<void>(window.take_layout_runs());
}

inline void collect_scrollers(const gui_forms::Control::Ptr &control,
                              std::vector<std::shared_ptr<gui_forms::ScrollableControl>> &scrollers) {
    if (!control || !(*control).is_alive() || !(*control).visible.read())
        return;
    const std::shared_ptr<gui_forms::ScrollableControl> scroller =
        std::dynamic_pointer_cast<gui_forms::ScrollableControl>(control);
    if (scroller)
        scrollers.push_back(scroller);
    for (const gui_forms::Control::Ptr &child : (*control).children())
        collect_scrollers(child, scrollers);
}

// Reports every run of `runs` but a control's first layout (from no size).
inline void report_runs(const std::vector<gui_forms::LayoutAuditRun> &runs, const Options &options, std::string_view page,
                        std::string_view step, std::vector<Finding> &findings) {
    for (const gui_forms::LayoutAuditRun &run : runs) {
        if (exempt(options, run.stable_id))
            continue;
        if (run.before.width == 0.0 && run.before.height == 0.0)
            continue;
        const std::string kind = run.kind == gui_forms::LayoutAuditKind::measure ? "measure" : "arrange";
        findings.push_back(Finding{std::string(page), std::string(step), run.stable_id,
                                   kind + " ran with its inputs unchanged"});
    }
}

// Reports an arrange at an unchanged size and a control arranged twice in
// one settle.
inline void report_resize_runs(const std::vector<gui_forms::LayoutAuditRun> &runs, const Options &options,
                               std::string_view page, std::vector<Finding> &findings) {
    std::vector<std::uint64_t> arranged{};
    for (const gui_forms::LayoutAuditRun &run : runs) {
        if (run.kind != gui_forms::LayoutAuditKind::arrange || exempt(options, run.stable_id))
            continue;
        bool again = false;
        for (const std::uint64_t seen : arranged) {
            if (seen == run.runtime_id)
                again = true;
        }
        arranged.push_back(run.runtime_id);
        const bool first = run.before.width == 0.0 && run.before.height == 0.0;
        if (again) {
            findings.push_back(Finding{std::string(page), "resize", run.stable_id, "arranged twice in one settle"});
        } else if (!first && run.before == run.after) {
            findings.push_back(Finding{std::string(page), "resize", run.stable_id, "arranged at an unchanged size"});
        }
    }
}

inline void audit_scrolling(gui_forms::Window &window, const Options &options, std::string_view page,
                            std::vector<Finding> &findings) {
    std::vector<std::shared_ptr<gui_forms::ScrollableControl>> scrollers{};
    collect_scrollers(window.root(), scrollers);
    for (const std::shared_ptr<gui_forms::ScrollableControl> &scroller : scrollers) {
        if (!(*scroller).is_alive())
            continue;
        const gui_forms::Point start = (*scroller).scroll_position();
        for (std::size_t notch = 0U; notch < options.scroll_notches; ++notch) {
            if (!(*scroller).scroll_by({0.0, options.notch}))
                break;
            window.perform_layout();
            report_runs(window.take_layout_runs(), options, page, "scroll", findings);
        }
        for (std::size_t notch = 0U; notch < options.scroll_notches; ++notch) {
            if (!(*scroller).scroll_by({0.0, -options.notch}))
                break;
            window.perform_layout();
            report_runs(window.take_layout_runs(), options, page, "scroll", findings);
        }
        static_cast<void>((*scroller).scroll_to(start));
        settle(window);
    }
}

inline void audit_hovering(gui_forms::Window &window, const Options &options, std::string_view page,
                           std::vector<Finding> &findings) {
    const gui_forms::Size client = window.client_size();
    for (std::size_t row = 0U; row < options.hover_rows; ++row) {
        for (std::size_t column = 0U; column < options.hover_columns; ++column) {
            const double x = client.width * (static_cast<double>(column) + 0.5) /
                             static_cast<double>(options.hover_columns);
            const double y = client.height * (static_cast<double>(row) + 0.5) / static_cast<double>(options.hover_rows);
            gui_forms::PointerEvent move{};
            move.action = gui_forms::PointerAction::move;
            move.position = {x, y};
            static_cast<void>(window.dispatch_pointer(move));
            window.perform_layout();
            report_runs(window.take_layout_runs(), options, page, "hover", findings);
        }
    }
    gui_forms::PointerEvent leave{};
    leave.action = gui_forms::PointerAction::leave;
    static_cast<void>(window.dispatch_pointer(leave));
    window.perform_layout();
    report_runs(window.take_layout_runs(), options, page, "hover", findings);
}

inline void audit_resizing(gui_forms::Window &window, const Options &options, std::string_view page,
                           std::vector<Finding> &findings) {
    const gui_forms::Size start = window.client_size();
    window.resize({start.width + options.grow_by.width, start.height + options.grow_by.height});
    window.perform_layout();
    report_resize_runs(window.take_layout_runs(), options, page, findings);
    window.resize(start);
    window.perform_layout();
    report_resize_runs(window.take_layout_runs(), options, page, findings);
}

} // namespace detail

// Runs the audit over every page of `pages` in `window` and returns what it
// found, in page order; empty when every page lays out on change only. The
// window's layout audit is on while it runs and off afterwards.
inline std::vector<Finding> audit(gui_forms::Window &window, Pages &pages, const Options &options = Options{}) {
    std::vector<Finding> findings{};
    window.set_layout_audit(true);
    for (std::size_t index = 0U; index < pages.count(); ++index) {
        const std::string page = pages.name(index);
        pages.show(index);
        detail::settle(window);
        detail::audit_scrolling(window, options, page, findings);
        detail::audit_hovering(window, options, page, findings);
        detail::audit_resizing(window, options, page, findings);
    }
    window.set_layout_audit(false);
    return findings;
}

// One line per finding: `<page>: <step>: <control>: <what>`.
inline std::string describe(const Finding &finding) {
    return finding.page + ": " + finding.step + ": " + finding.stable_id + ": " + finding.what;
}

} // namespace devkit::layout_audit
