#pragma once

#include "gui_forms/guest/guest_parent.hpp"

#include "interfaces.hpp"

// What differs between the systems for a plug-in's view in a lent parent. One
// file for each system defines these (native_view_<system>.cpp). UI thread.
namespace gui_forms::gui_host::vst3 {

// The kind of parent a view is attached to here, by the format's name for it.
[[nodiscard]] Steinberg::FIDString view_type() noexcept;

// Whether a view gives and takes its sizes in device pixels, rather than in
// logical units.
[[nodiscard]] bool sized_in_pixels() noexcept;

// The lent parent as a view takes it; null when it is not this system's.
[[nodiscard]] void* attachable(const GuestParent& parent) noexcept;

} // namespace gui_forms::gui_host::vst3
