#pragma once

// GUI_Host's own MCP tools, registered with GUI.Forms' model tools
// (gui_forms/automation/tools/model_tools.hpp) while at least one GUI_Host
// window is open, and withdrawn when the last one goes:
//
//   gui_host_effects   the effects that can be placed, and those refused
//   gui_host_patch     the patch as data
//   gui_host_settings  one effect's parameters
//   gui_host_edit      a list of changes, applied as one undo step
//
// Each call acts on the GUI_Host window it names (the tools' "window"
// argument), else the active one. The replies are patch_tools.hpp's. UI
// thread.
namespace gui_forms::gui_host {

// A GUI_Host window opened: the first registers the tools.
void hold_host_tools();
// One closed: the last withdraws them.
void release_host_tools() noexcept;

} // namespace gui_forms::gui_host
