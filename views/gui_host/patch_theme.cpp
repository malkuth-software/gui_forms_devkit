#include "patch_canvas.hpp"

#include <string_view>

namespace gui_forms::gui_host {
namespace {

// The patch's colours by what they mean, for daylight and for a dark
// window. Every role falls back to a built-in one, which is what forced high
// contrast shows. Text roles hold at least 4.5 to 1 on their own ground.
constexpr std::string_view sheet = R"css(
:root {
  color-scheme: light dark;
  color-roles: patch-ground from ink-on-soft-paper,
               patch-face from ink-on-paper,
               patch-caption from ink-on-chrome,
               patch-edge from muted-ink-on-paper,
               patch-route from success-on-paper,
               patch-bypass from pending-ink-on-tint,
               patch-fault from invalid-ink-on-tint;
  patch-ground: #3a4a59 on #dce4e9;
  patch-face: #22303d on #f4f7f8;
  patch-caption: #f6f8fa on #223c5c;
  patch-edge: #566878 on #f4f7f8;
  patch-route: #0b6e6e on #dce4e9;
  patch-bypass: #7a4a00 on #f4f7f8;
  patch-fault: #a3211a on #f4f7f8;
}
@media (prefers-color-scheme: dark) {
  :root {
    patch-ground: #b8b3a4 on #17191b;
    patch-face: #efe9da on #2c343d;
    patch-caption: #f3ecdc on #3b4a5b;
    patch-edge: #8998a6 on #2c343d;
    patch-route: #45cdc4 on #17191b;
    patch-bypass: #f2c063 on #2c343d;
    patch-fault: #ff9d90 on #2c343d;
  }
}

node-canvas::part(region) { fill-color: role(patch-ground background); }
node-canvas::part(grid-minor) { stroke-color: oklch(from role(patch-ground foreground) l c h / 0.10); }
node-canvas::part(grid-major) { stroke-color: oklch(from role(patch-ground foreground) l c h / 0.20); }

node-canvas::part(node) {
  fill-color: role(patch-face background);
  stroke-color: role(patch-edge foreground);
}
node-canvas::part(node):hover { stroke-color: role(patch-face foreground); }
node-canvas::part(node):state(selected) { stroke-color: role(patch-route foreground); }
node-canvas::part(node-header),
node-canvas::part(node-header):hover,
node-canvas::part(node-header):state(selected) {
  fill-color: role(patch-caption background);
  stroke-color: role(patch-edge foreground);
  color: role(patch-caption foreground);
}
node-canvas::part(node-selection) { stroke-color: role(patch-route foreground); }

node-canvas::part(port) {
  fill-color: role(patch-face background);
  stroke-color: role(patch-route foreground);
}
node-canvas::part(port):hover { fill-color: role(patch-route foreground); }
node-canvas::part(port):state(drop-accepted) { fill-color: role(patch-route foreground); }
node-canvas::part(port):state(drop-rejected) {
  fill-color: role(patch-fault background);
  stroke-color: role(patch-fault foreground);
}
node-canvas::part(port-label) { color: role(patch-face foreground); }

/* A cable at rest is thin and still. */
node-canvas::part(link) {
  stroke-color: role(patch-route foreground);
  stroke-width: 2px;
  flow: none;
}
node-canvas::part(link):hover { stroke-color: role(patch-route foreground); stroke-width: 3px; }
node-canvas::part(link):state(selected) {
  stroke-color: role(patch-route foreground);
  stroke-width: 3px;
  halo: 4px oklch(from role(patch-route foreground) l c h / 0.30);
}
node-canvas::part(link-preview) { stroke-color: role(patch-route foreground); }
node-canvas::part(link-preview):state(drop-rejected) { stroke-color: role(patch-fault foreground); }
node-canvas::part(knife) { stroke-color: role(patch-fault foreground); }
)css";

} // namespace

std::string_view patch_theme_sheet() noexcept { return sheet; }

} // namespace gui_forms::gui_host
