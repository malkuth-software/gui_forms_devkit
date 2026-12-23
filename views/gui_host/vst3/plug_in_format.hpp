#pragma once

#include <memory>

#include "../effect.hpp"

// VST3 effects for the patch. This is the one file of the folder that the
// rest of the program includes, and it names nothing of the format's.
namespace gui_forms::gui_host::vst3 {

[[nodiscard]] std::unique_ptr<EffectFormat> make_format();

} // namespace gui_forms::gui_host::vst3
