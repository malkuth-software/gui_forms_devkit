// SPDX-License-Identifier: MIT
#pragma once
// A drop-down that holds any panel: a Button is the anchor, and `content`
// opens under it in an AnchoredOverlayLayer with a focus scope whose first
// stop is `focus`. A click on the anchor opens or closes it; a click away or
// Escape asks the layer to dismiss, and the window may revoke the overlay
// itself (its token's closed event). The popup owns the layer and the
// content; the page owns the popup (in its components) and the anchor.
#include "mockup_page.hpp"

#include <gui_forms/controls/anchored_overlay_placement.hpp>

namespace pocket_reference::mockups {

class PopupPanel final : public Component {
public:
    PopupPanel(std::string stable_id, std::shared_ptr<Button> anchor, Control::Ptr content, Control::Ptr focus,
               Size size)
        : anchor_(std::move(anchor)), content_(std::move(content)), focus_(std::move(focus)), size_(size) {
        layer_ = make_control<AnchoredOverlayLayer>(StableId(std::move(stable_id)), anchor_, placement());
        (*layer_).set_content(content_);
        (*anchor_).expanded_state = stxlib::Optional<bool>::of(false);
    }

    // Subscribes the anchor and the layer; call once, after construction,
    // while the popup is held by a shared pointer (Component lifetime).
    void connect() {
        on((*anchor_).clicked(), *this, &PopupPanel::on_anchor_clicked);
        on((*layer_).dismiss_requested(), *this, &PopupPanel::on_dismiss_requested);
    }

    // Opens the popup under its anchor. False, changing nothing, while the
    // anchor is in no window.
    bool open() {
        Window* const window = (*anchor_).attached_window();
        if (window == nullptr) {
            return false;
        }
        close();
        const Size client = (*window).client_size();
        (*layer_).set_requested_bounds({0.0, 0.0, client.width, client.height});
        (*layer_).placement = placement();
        follow_page_theme(*layer_, *anchor_);
        token_ = (*window).open_overlay(anchor_, layer_, OverlayOptions{.transient = true});
        // The preferred focus only when it can take it now (attached, shown,
        // enabled and focusable); otherwise the scope chooses its first stop.
        const bool focus_ready = focus_ && (*focus_).eligible_for_input() && (*focus_).focusable.read();
        // Not contained: the anchor outside the popup takes its press, so a
        // second click on it closes the popup (a contained scope refused the
        // anchor's focus and swallowed the press).
        FocusScopeOptions options;
        options.contain_focus = false;
        scope_ = (*window).begin_focus_scope(layer_, focus_ready ? focus_ : Control::Ptr{}, options);
        (*anchor_).expanded_state = stxlib::Optional<bool>::of(true);
        if (Event<>* closed = token_.closed_event()) {
            on(*closed, *this, &PopupPanel::on_overlay_closed);
        }
        return true;
    }

    // Closes the popup and gives the focus back; nothing when it is closed.
    void close() {
        if (!token_.connected()) {
            return;
        }
        Window* const window = (*layer_).attached_window();
        if (window != nullptr && scope_) {
            static_cast<void>((*window).end_focus_scope(scope_));
        }
        scope_ = {};
        token_.disconnect();
        (*anchor_).expanded_state = stxlib::Optional<bool>::of(false);
    }

    [[nodiscard]] bool is_open() const noexcept { return token_.connected(); }
    [[nodiscard]] const std::shared_ptr<Button>& anchor() const& noexcept { return anchor_; }
    const std::shared_ptr<Button>& anchor() const&& = delete;

private:
    [[nodiscard]] AnchoredOverlayPlacement placement() const {
        AnchoredOverlayPlacement result;
        result.preferred_size = size_;
        result.gap = 2.0;
        result.allow_vertical_flip = true;
        return result;
    }

    void on_anchor_clicked() {
        if (is_open()) {
            close();
            return;
        }
        static_cast<void>(open());
    }

    void on_dismiss_requested(const OverlayDismissReason reason) {
        static_cast<void>(reason);
        close();
    }

    // The window revoked the overlay (its owner hid, for one): the focus
    // scope went with it.
    void on_overlay_closed() {
        if (token_.connected()) {
            return;
        }
        scope_ = {};
        (*anchor_).expanded_state = stxlib::Optional<bool>::of(false);
    }

    std::shared_ptr<Button> anchor_;
    Control::Ptr content_;
    Control::Ptr focus_;
    Size size_{};
    std::shared_ptr<AnchoredOverlayLayer> layer_;
    OverlayToken token_;
    FocusScopeId scope_;
};

} // namespace pocket_reference::mockups
