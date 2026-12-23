#pragma once

#include <filesystem>
#include <memory>
#include <vector>

#include "../effect.hpp"

// VST3 plug-ins, read from their files alone (fix-5-6/plugin/DESIGN.md,
// section 3). A search walks this system's plug-in folders and checks each
// bundle's description for the kit's mark; a picked file is checked the same
// way. No bundle is opened: an ordinary one is refused politely, and one with
// the mark is told that this version of GUI Host cannot open plug-ins yet.
// Opening comes with the kit's port, asked for on a contained run.
namespace gui_forms::gui_host::vst3 {

// The format, searching `folders`: plug_in_folders() in the program, and
// folders of its own in a test.
[[nodiscard]] std::unique_ptr<EffectFormat> make_format(std::vector<std::filesystem::path> folders);

// Where this system keeps its VST3 plug-ins, a person's own folder first
// (plug_in_folders.cpp).
[[nodiscard]] std::vector<std::filesystem::path> plug_in_folders();

} // namespace gui_forms::gui_host::vst3
