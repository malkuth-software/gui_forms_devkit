#include "native_view.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <pluginterfaces/gui/iplugview.h>

#include <array>
#include <cstddef>
#include <span>
#include <variant>

namespace gui_forms::gui_host::vst3 {
namespace {

// Every window under one parent, up to a bound past any editor's.
struct WindowList final {
    std::array<HWND, 4096> windows{};
    std::size_t count{};
    bool whole{true};
};

BOOL CALLBACK note_window(HWND window, LPARAM context) noexcept {
    WindowList& list = *reinterpret_cast<WindowList*>(context);
    if (list.count == list.windows.size()) {
        list.whole = false;
        return FALSE;
    }
    list.windows[list.count] = window;
    ++list.count;
    return TRUE;
}

// A window of another thread or process is destroyed by messages to it, which
// a thread that hangs never answers.
[[nodiscard]] bool belongs_here(HWND window) noexcept {
    DWORD process = 0U;
    const DWORD thread = ::GetWindowThreadProcessId(window, &process);
    const bool here = process == ::GetCurrentProcessId() && thread == ::GetCurrentThreadId();
    return here;
}

} // namespace

Steinberg::FIDString view_type() noexcept { return Steinberg::kPlatformTypeHWND; }

bool sized_in_pixels() noexcept { return true; }

void* attachable(const GuestParent& parent) noexcept {
    const GuestWindowsParent* const lent = std::get_if<GuestWindowsParent>(&parent);
    void* const window = lent == nullptr ? nullptr : (*lent).window;
    return window;
}

// The system's own procedure replaces the plug-in's in each of its windows,
// so that no message reaches it, the ones of the windows' end included.
bool disarm(const GuestParent& parent) noexcept {
    const HWND lent = static_cast<HWND>(attachable(parent));
    if (lent == nullptr) {
        return false;
    }
    WindowList list{};
    static_cast<void>(::EnumChildWindows(lent, &note_window, reinterpret_cast<LPARAM>(&list)));
    const std::span<const HWND> windows(list.windows.data(), list.count);
    for (const HWND window : windows) {
        if (!belongs_here(window)) {
            return false;
        }
    }
    if (!list.whole) {
        return false;
    }
    for (const HWND window : windows) {
        const LONG_PTR procedure = reinterpret_cast<LONG_PTR>(&::DefWindowProcW);
        if (::SetWindowLongPtrW(window, GWLP_WNDPROC, procedure) == 0) {
            return false;
        }
    }
    return true;
}

} // namespace gui_forms::gui_host::vst3
