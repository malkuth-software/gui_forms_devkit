// SPDX-License-Identifier: MIT
#include "snapshot_pictures.hpp"

namespace pocket_reference::mockups {
namespace {

namespace shore {
#include "snapshot_shore.inc"
}
namespace dawn {
#include "snapshot_dawn.inc"
}
namespace dusk {
#include "snapshot_dusk.inc"
}

} // namespace

ShorePictures load_shore_pictures(PagePictures& pictures) {
    ShorePictures loaded{};
    loaded.sunset = pictures.load(shore::embedded_source_bytes);
    loaded.morning = pictures.load(dawn::embedded_source_bytes);
    loaded.evening = pictures.load(dusk::embedded_source_bytes);
    return loaded;
}

} // namespace pocket_reference::mockups
