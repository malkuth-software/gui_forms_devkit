// SPDX-License-Identifier: MIT
#include "interface_catalogue.hpp"

#include "../exhibits/claim_form.hpp"
#include "../exhibits/node_graph_exhibit.hpp"
#include "../exhibits/operator_station.hpp"
#include "../exhibits/plant_equipment.hpp"
#include "../exhibits/signal_analyser.hpp"
#include "../mockups/card_stream.hpp"
#include "../mockups/chat_stress.hpp"
#include "../mockups/market_board.hpp"
#include "../mockups/mockup_pages.hpp"
#include "../mockups/tile_sweep.hpp"

#ifdef POCKET_REFERENCE_DEVKIT_VIEWS
#include "code_zoom.hpp"
#include "correspondence.hpp"
#include "data_workbench.hpp"
#include "font_sandbox.hpp"
#include "mockup_catalogue.hpp"
#include "mockup_factory.hpp"
#include "process_control.hpp"
#include "touch_start.hpp"

#include <cstdlib>
#include <filesystem>
#include <system_error>
#include <utility>
#include <vector>
#endif

#ifdef POCKET_REFERENCE_GUI_HOST
#include "gui_host.hpp"
#endif

#ifdef POCKET_REFERENCE_WORLD_MAP
#include "../map/map_page.hpp"
#endif

#include <gui_forms/control/stable_id/stable_id.hpp>
#include <gui_forms/controls/panel.hpp>

#include <array>
#include <cmath>
#include <cstdio>

namespace pocket_reference {
namespace {

namespace gf = gui_forms;

#ifdef POCKET_REFERENCE_DEVKIT_VIEWS
constexpr gf::Size mockup_factory_size{1160.0, 760.0};

// The mockup factory over the devkit's mockups ($GUI_FORMS_MOCKUPS, else
// ./mockups, else the devkit's own), its first mockup open, attached.
std::unique_ptr<gf::Window> make_mockup_factory_window() {
    std::filesystem::path directory(GUI_FORMS_DEVKIT_MOCKUPS_DIR);
    // std-rules: allow(getenv) read when the window is made, on the UI thread
    const char *const environment = std::getenv("GUI_FORMS_MOCKUPS");
    std::error_code error{};
    if (environment != nullptr && *environment != '\0')
        directory = std::filesystem::path(environment);
    else if (std::filesystem::is_directory(std::filesystem::path("mockups"), error) && !error)
        directory = std::filesystem::path("mockups");
    gf::mockup::MockupFactorySetup setup{};
    setup.catalogue = gf::mockup::find_mockups(directory);
    setup.show_catalogue = true;
    if (!setup.catalogue.empty())
        setup.opened = 0U;
    const std::shared_ptr<gf::mockup::MockupFactory> factory = gf::mockup::make_mockup_factory(std::move(setup));
    std::unique_ptr<gf::Window> window = std::make_unique<gf::Window>(factory, mockup_factory_size);
    (*factory).attach(*window);
    (*window).perform_layout();
    return window;
}
#endif

// An exhibit's tree, which needs nothing of its place.
template <std::shared_ptr<gf::Control> (*Make)()>
std::shared_ptr<gf::Control> show_root(const InterfacePlace &place) {
    static_cast<void>(place);
    std::shared_ptr<gf::Control> root = Make();
    return root;
}

// A page mockup's row: a control tree that scrolls itself.
constexpr InterfaceSpec page(std::string_view id, std::string_view title, std::string_view summary,
                             std::shared_ptr<gf::Control> (*show)(const InterfacePlace &)) {
    InterfaceSpec spec{};
    spec.id = id;
    spec.title = title;
    spec.group = InterfaceGroup::mockups;
    spec.summary = summary;
    spec.size = mockups::page_size;
    spec.show = show;
    spec.scrolls = true;
    return spec;
}

constexpr std::array catalogue{
    InterfaceSpec{"reference", "Pocket Reference", InterfaceGroup::reference,
                  "GUI.Forms' API reference, read from a pack: every control's page with its stock specimen, "
                  "search and history.",
                  gf::Size{1200.0, 800.0}, true, nullptr},
    InterfaceSpec{exhibits::operator_station_id, "Operator Station", InterfaceGroup::exhibits,
                  "A batch-blending line's operator station: plant mimic, a tripped pump, valves, trend and "
                  "alarms, simulated live.",
                  exhibits::operator_station_size, false, &exhibits::make_operator_station,
                  &show_root<&exhibits::make_operator_station_root>},
    InterfaceSpec{exhibits::plant_equipment_id, "Plant Equipment", InterfaceGroup::exhibits,
                  "The station's tanks, pumps and valves as the program's own control types, themed by two "
                  "packages it ships: a daylight and a night control room.",
                  exhibits::plant_equipment_size, false, &exhibits::make_plant_equipment},
    InterfaceSpec{exhibits::signal_analyser_id, "Signal Analyser", InterfaceGroup::exhibits,
                  "A four-channel oscilloscope over synthetic signals: trigger, time cursors, FFT spectrum and "
                  "measurements.",
                  exhibits::signal_analyser_size, false, &exhibits::make_signal_analyser,
                  &show_root<&exhibits::make_signal_analyser_root>},
    InterfaceSpec{exhibits::claim_form_id, "Claim Form", InterfaceGroup::exhibits,
                  "A motor claim's intake: masked input, date pickers, an item grid with validation, and a banner "
                  "of what needs attention.",
                  exhibits::claim_form_size, false, &exhibits::make_claim_form,
                  &show_root<&exhibits::make_claim_form_root>},
    InterfaceSpec{exhibits::node_graph_id, "Node Graph", InterfaceGroup::exhibits,
                  "A procedural dataflow on NodeCanvas in the macOS style: oscillators into an HSV colour, error "
                  "lamps and flowing links.",
                  exhibits::node_graph_size, false, &exhibits::make_node_graph,
                  &show_root<&exhibits::make_node_graph_root>},
    InterfaceSpec{exhibits::chat_stress_id, "Chat Stress", InterfaceGroup::mockups,
                  "10,000,000-row virtualized chat timeline: rows measured as they come into view, word wrap, "
                  "jump to any message, follow the tail.",
                  exhibits::chat_stress_size, false, &exhibits::make_chat_stress,
                  &exhibits::show_chat_stress},
    InterfaceSpec{exhibits::market_board_id, "Market Board", InterfaceGroup::mockups,
                  "A trading dashboard repainted every frame: figures, a ticker of 32 symbols (it climbs, and the "
                  "wheel scrolls it) with shaded sparklines, an order book and a sector heatmap, with the frame rate shown.",
                  exhibits::market_board_size, false, &exhibits::make_market_board,
                  &show_root<&exhibits::make_market_board_root>},
    InterfaceSpec{exhibits::card_stream_id, "Card Stream", InterfaceGroup::mockups,
                  "100,000 cards scrolling every frame, each painted from one card sub-form laid out once per "
                  "width and nesting depth, with the frame rate shown.",
                  exhibits::card_stream_size, false, &exhibits::make_card_stream,
                  &show_root<&exhibits::make_card_stream_root>},
    InterfaceSpec{exhibits::tile_sweep_id, "Tile Sweep", InterfaceGroup::mockups,
                  "10,000 boxes with text flowed edge to edge, every box in view recoloured every frame as "
                  "lit runs sweep along the flow, with the frame rate and frame cost shown.",
                  exhibits::tile_sweep_size, false, &exhibits::make_tile_sweep,
                  &show_root<&exhibits::make_tile_sweep_root>},
    page("snapshot-studio", "Snapshot studio",
         "Browse an in-memory version history, compare previews and restore a copy with the ribbon.",
         &mockups::show_snapshot_studio),
    page("playback-desk", "Playback desk",
         "Select an input and adjust its gain and balance. The meters show the mix without opening an audio "
         "device.",
         &mockups::show_playback_desk),
    page("print-workshop", "Print workshop",
         "Preview a booklet, change page ranges and count sheets. Print jobs stay in memory.",
         &mockups::show_print_workshop),
    page("open-file", "Open file",
         "Browse a sample library, filter by name or kind and open a document without reading the disk.",
         &mockups::show_open_file),
    page("mail-desk", "Mail desk",
         "Search the inbox, move messages between folders and keep a reply with each conversation. Everything "
         "stays in memory.",
         &mockups::show_mail_desk),
    page("picture-properties", "Picture properties",
         "Inspect a picture, resize a proof and edit its catalog entry. Each picture keeps its own settings.",
         &mockups::show_picture_properties),
    page("editor-preferences", "Editor preferences",
         "Try editing options on a live document. Apply keeps them for this session and Revert recalls the last "
         "settings.",
         &mockups::show_editor_preferences),
    page("lookups-and-pickers", "Lookups and pickers",
         "A zoom slider, a duration box, a date range, grid and tree lookups in popups, and a star rating, "
         "composed from stock controls.",
         &mockups::show_lookups_and_pickers),
    page("media-and-motion", "Media and motion",
         "An image slider, a thumbnail gallery, scene transitions and a carousel on DrawingSurface, moved by "
         "Timers and still under reduced motion.",
         &mockups::show_media_and_motion),
    page("navigation-patterns", "Navigation patterns",
         "An accordion, a drawer, a guided tour, a floating mini toolbar, command search and a radial menu, "
         "composed from stock controls.",
         &mockups::show_navigation_patterns),
    page("dashboard-pieces", "Dashboard pieces",
         "A widget view, a treemap, a bar gauge and a card view whose cards come from an editable markup "
         "template.",
         &mockups::show_dashboard_pieces),
    page("authoring-pieces", "Authoring pieces",
         "A vector field scrubbed as one, a checkbox sweep, a pie menu, a color ramp, a curve editor and other "
         "authoring controls, composed from stock parts.",
         &mockups::show_authoring_pieces),
    page("workspaces-and-themes", "Workspaces and themes",
         "Named docking workspaces, a live-preview theme gallery and a streaming chat panel that opens the chat "
         "stress mockup.",
         &mockups::show_workspaces_and_themes),
    page("ui-templates", "UI templates",
         "Sign-in, settings, record and dashboard screens written as form documents, ready to copy into an "
         "application.",
         &mockups::show_ui_templates),
#ifdef POCKET_REFERENCE_WORLD_MAP
    InterfaceSpec{map::world_map_id, "World Map", InterfaceGroup::mockups,
                  "The world's capitals on a map that pans, zooms, pinches and flings: nearby capitals join into "
                  "numbered discs, and a click opens a fan of cards.",
                  map::world_map_size, false, nullptr, &map::show_world_map, true},
#endif
#ifdef POCKET_REFERENCE_BRIDGE_PANELS
    page("avionics-panel", "Avionics panel",
         "A flight deck panel in the OpenBridge and ARINC 661 styles: heading, attitude, air data, an engine "
         "gauge, mode keys and an alert.",
         &mockups::show_avionics_panel),
    page("naval-panel", "Naval panel",
         "A ship's conning panel in the OpenBridge and ARINC 661 styles: heading, rudder, rate of turn, "
         "propeller levers, brilliance and an alert.",
         &mockups::show_naval_panel),
    page("radio-panel", "Radio panel",
         "A radio management panel in the OpenBridge and ARINC 661 styles: channels with active and standby "
         "frequencies, receive keys and an alert.",
         &mockups::show_radio_panel),
    page("engine-room-panel", "Engine room panel",
         "An engine control room panel in the OpenBridge and ARINC 661 styles: the engine lever, gauges, pumps "
         "and valves, tanks and alerts.",
         &mockups::show_engine_room_panel),
#endif
#ifdef POCKET_REFERENCE_DEVKIT_VIEWS
    InterfaceSpec{"mockup-factory", "Mockup Factory", InterfaceGroup::mockups,
                  "The devkit's mockup designer: a .form, its fixture and theme sheet shown together and reloaded "
                  "on save.",
                  mockup_factory_size, false, &make_mockup_factory_window},
    InterfaceSpec{"process-control", "Process Control", InterfaceGroup::views,
                  "The owner's process-control dialog, from the library's light maps, finishes and lamps.",
                  gf::Size{1080.0, 720.0}, false, &gf::process_control::make_process_control},
    InterfaceSpec{"data-workbench", "Data Workbench", InterfaceGroup::views,
                  "Fifty thousand orders on a virtual DataGridView with find, a column chooser, layouts and "
                  "summaries.",
                  gf::Size{1140.0, 740.0}, false, &gf::data_workbench::make_data_workbench},
    InterfaceSpec{"touch-start", "Touch Start", InterfaceGroup::views,
                  "A panning surface of live tiles, driven through the touch seams.", gf::Size{1100.0, 740.0}, false,
                  &gf::touch_start::make_touch_start},
    InterfaceSpec{"correspondence", "Correspondence", InterfaceGroup::views,
                  "A fixture-backed mail client: folders, a message list and a reading pane.",
                  gf::Size{1160.0, 760.0}, false, &gf::correspondence::make_correspondence},
    InterfaceSpec{"code-zoom", "Code Zoom", InterfaceGroup::views,
                  "A C++ source zoomed from a minimap to a few characters, with a font sandbox over every face the "
                  "SDK ships and a sample text of your own.",
                  gf::Size{1060.0, 720.0}, false, &gf::code_zoom::make_code_zoom_sandbox},
#endif
#ifdef POCKET_REFERENCE_GUI_HOST
    InterfaceSpec{gf::gui_host::gui_host_id, "GUI Host", InterfaceGroup::views,
                  "Live audio through a chain of effects, VST3 plug-ins included: patched on a node canvas from an "
                  "input device to an output device, and silent until you start it.",
                  gf::gui_host::gui_host_size, false, &gf::gui_host::make_gui_host, nullptr, false,
                  &gf::gui_host::gui_host_ready},
#endif
};

void append_number(std::string &text, double value) {
    std::array<char, 32> digits{};
    std::snprintf(digits.data(), digits.size(), "%.0f", std::round(value));
    text.append(digits.data());
}

} // namespace

std::span<const InterfaceSpec> interfaces() noexcept { return catalogue; }

std::unique_ptr<gf::Window> make_interface_window(const InterfaceSpec &spec, const InterfaceOpener &open,
                                                  std::string_view detail) {
    if (spec.make != nullptr)
        return spec.make();
    if (spec.show == nullptr)
        return {};
    const std::shared_ptr<gf::Panel> frame = gf::make_control<gf::Panel>(gf::StableId("interface.frame"));
    std::unique_ptr<gf::Window> window = std::make_unique<gf::Window>(frame, spec.size);
    const std::shared_ptr<gf::Control> root = spec.show(InterfacePlace{*window, open, detail});
    (*root).dock = gf::DockStyle::fill;
    (*frame).add_child(root);
    (*window).perform_layout();
    return window;
}

const InterfaceSpec *find_interface(std::string_view id) noexcept {
    for (const InterfaceSpec &spec : catalogue) {
        if (spec.id == id)
            return &spec;
    }
    return nullptr;
}

std::string_view group_id(InterfaceGroup group) noexcept {
    switch (group) {
    case InterfaceGroup::reference:
        return "reference";
    case InterfaceGroup::exhibits:
        return "exhibits";
    case InterfaceGroup::mockups:
        return "mockups";
    case InterfaceGroup::views:
        return "views";
    }
    return "exhibits";
}

std::string_view group_label(InterfaceGroup group) noexcept {
    switch (group) {
    case InterfaceGroup::reference:
        return "Reference";
    case InterfaceGroup::exhibits:
        return "Exhibits";
    case InterfaceGroup::mockups:
        return "Mockups";
    case InterfaceGroup::views:
        return "Showcase Views";
    }
    return "Exhibits";
}

std::string json_escaped(std::string_view text) {
    std::string escaped;
    escaped.reserve(text.size());
    for (const char c : text) {
        switch (c) {
        case '"':
            escaped.append("\\\"");
            break;
        case '\\':
            escaped.append("\\\\");
            break;
        case '\n':
            escaped.append("\\n");
            break;
        case '\t':
            escaped.append("\\t");
            break;
        default:
            if (static_cast<unsigned char>(c) < 0x20U) {
                std::array<char, 8> code{};
                std::snprintf(code.data(), code.size(), "\\u%04x", static_cast<unsigned>(static_cast<unsigned char>(c)));
                escaped.append(code.data());
            } else {
                escaped.push_back(c);
            }
        }
    }
    return escaped;
}

std::string interfaces_json() {
    std::string text = "{\"interfaces\":[";
    bool first = true;
    for (const InterfaceSpec &spec : catalogue) {
        if (!first)
            text.push_back(',');
        first = false;
        text.append("{\"id\":\"").append(json_escaped(spec.id));
        text.append("\",\"title\":\"").append(json_escaped(spec.title));
        text.append("\",\"group\":\"").append(group_id(spec.group));
        text.append("\",\"group_label\":\"").append(group_label(spec.group));
        text.append("\",\"summary\":\"").append(json_escaped(spec.summary));
        text.append("\",\"default_width\":");
        append_number(text, spec.size.width);
        text.append(",\"default_height\":");
        append_number(text, spec.size.height);
        text.append(",\"uses_pack\":").append(spec.uses_pack ? "true" : "false").append("}");
    }
    text.append("]}");
    return text;
}

} // namespace pocket_reference
