#pragma once

// The material surface comparison (programs/materials, MATERIALS.md) in
// the Gallery on every host. The build defines GALLERY_MATERIALS where
// Pocket Reference's material library is built (the devkit's
// CMakeLists.txt); each host's main calls install_gallery_materials before
// it makes the application and attach_gallery_materials with the Gallery
// window before staging it. Without the comparison both do nothing.

#include "gui_forms/window.hpp"

#include <memory>

#if defined(GALLERY_MATERIALS)
#include "surfaces.hpp"
#endif

namespace gui_forms::gallery {

// Registers the comparison's primitive, before the application exists.
inline void install_gallery_materials() {
#if defined(GALLERY_MATERIALS)
    atelier::install();
#endif
}

// Mounts the comparison's choices on `window`'s command strip. The result
// is kept for the window's life; null without the comparison.
[[nodiscard]] inline std::shared_ptr<void> attach_gallery_materials(Window& window) {
#if defined(GALLERY_MATERIALS)
    return atelier::attach(window);
#else
    static_cast<void>(window);
    return {};
#endif
}

} // namespace gui_forms::gallery
