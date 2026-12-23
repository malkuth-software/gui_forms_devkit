#include "native_view.hpp"

#include <pluginterfaces/gui/iplugview.h>

#include <cstdint>
#include <variant>

namespace gui_forms::gui_host::vst3 {

Steinberg::FIDString view_type() noexcept { return Steinberg::kPlatformTypeX11EmbedWindowID; }

bool sized_in_pixels() noexcept { return true; }

// The window's number stands in the pointer: the format's rule.
void* attachable(const GuestParent& parent) noexcept {
    const GuestX11Parent* const lent = std::get_if<GuestX11Parent>(&parent);
    void* const window =
        lent == nullptr ? nullptr : reinterpret_cast<void*>(static_cast<std::uintptr_t>((*lent).window));
    return window;
}

// The X server destroys the windows; the plug-in only hears of it through the
// loop, which no longer calls it.
bool disarm(const GuestParent&) noexcept { return true; }

} // namespace gui_forms::gui_host::vst3
