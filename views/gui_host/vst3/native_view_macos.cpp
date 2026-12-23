#include "native_view.hpp"

#include <pluginterfaces/gui/iplugview.h>

#include <variant>

namespace gui_forms::gui_host::vst3 {

Steinberg::FIDString view_type() noexcept { return Steinberg::kPlatformTypeNSView; }

bool sized_in_pixels() noexcept { return false; }

void* attachable(const GuestParent& parent) noexcept {
    const GuestMacParent* const lent = std::get_if<GuestMacParent>(&parent);
    void* const view = lent == nullptr ? nullptr : (*lent).view;
    return view;
}

// AppKit tells a view that it leaves its window, and its class answers with
// the plug-in's code. No call takes that away from a live object.
bool disarm(const GuestParent&) noexcept { return false; }

} // namespace gui_forms::gui_host::vst3
