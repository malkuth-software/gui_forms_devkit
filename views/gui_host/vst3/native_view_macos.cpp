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

} // namespace gui_forms::gui_host::vst3
