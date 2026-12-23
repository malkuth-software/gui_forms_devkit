#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "../effect.hpp"

// Whether a VST3 bundle says, in its own files, that it was built to GUI_Host's
// standard: made with the GUI.Forms plug-in kit, so that its interface and its
// settings can be reached through GUI_Host's MCP (fix-5-6/plugin/DESIGN.md,
// section 3). Only Contents/Resources/moduleinfo.json is read; none of the
// bundle's code runs. Steinberg's own reader of that file refuses keys it does
// not know, so the mark is one of each effect class's "Sub Categories".
//
// This is a compatibility check and not a security boundary: a file can claim
// anything. The plug-in's port, asked for on a contained run, is what will
// decide; until that exists no bundle is opened, marked or not.
namespace gui_forms::gui_host::vst3 {

// The sub category that marks a class built to version 1 of the standard.
inline constexpr std::string_view standard_mark = "GUI.Forms 1";

struct MarkCheck final {
    // not_yet for a bundle with marked effects, which this version cannot
    // open; never none.
    RefusalKind refused{RefusalKind::damaged};
    // The sentence a musician reads: what is wrong and what still works.
    std::string sentence{};
    // The plug-in's name, cut short and cleaned for a sentence.
    std::string name{};
    // The CIDs of the marked audio effect classes, as written: the only
    // classes a loader may offer from the bundle.
    std::vector<std::string> class_ids{};
};

[[nodiscard]] MarkCheck check_standard_mark(const std::filesystem::path& bundle);

} // namespace gui_forms::gui_host::vst3
