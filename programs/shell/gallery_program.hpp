#pragma once

// Which of the two Gallery programs this executable is. GUI.Forms Controls
// and GUI.Forms Graphics are built from one main per host
// (programs/host/<os>/gallery_main.*); programs/CMakeLists.txt links each to
// its model (GUIForms::GalleryControls or GUIForms::GalleryGraphics) and
// defines GUI_FORMS_GALLERY_PROGRAM as that program's constant in
// GalleryProgram; the other one is not linked.

#include "gui_forms_gallery/gallery.hpp"

#if !defined(GUI_FORMS_GALLERY_PROGRAM)
#error "GUI_FORMS_GALLERY_PROGRAM names the Gallery program: controls or graphics"
#endif

namespace gui_forms::gallery {

// Read when called: the program's constant is defined in its model's library.
[[nodiscard]] inline GalleryProgram this_gallery_program() noexcept {
    return GalleryProgram::GUI_FORMS_GALLERY_PROGRAM;
}

} // namespace gui_forms::gallery
