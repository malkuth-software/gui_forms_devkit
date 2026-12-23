#include "native_view.hpp"

#include <pluginterfaces/gui/iplugview.h>

#include <variant>

namespace gui_forms::gui_host::vst3 {

Steinberg::FIDString view_type() noexcept { return Steinberg::kPlatformTypeHWND; }

bool sized_in_pixels() noexcept { return true; }

void* attachable(const GuestParent& parent) noexcept {
    const GuestWindowsParent* const lent = std::get_if<GuestWindowsParent>(&parent);
    void* const window = lent == nullptr ? nullptr : (*lent).window;
    return window;
}

} // namespace gui_forms::gui_host::vst3
