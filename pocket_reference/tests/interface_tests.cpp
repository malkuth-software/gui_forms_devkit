#include "mockups/materials/windows.hpp"
// SPDX-License-Identifier: MIT
// Pocket Reference's interfaces (src/interfaces/interface_catalogue.hpp):
// --list-interfaces lists every interface once with its group and default
// size; every interface but the reference (which needs the pack) is made,
// attached to an off-screen raster, laid out at its default size and drawn
// without error; the exhibits open in the state they show (the claim
// form's banner counts its two issues, the operator station lists its
// alarms, the analyser its measurements, the node graph its values); and
// the models behind them behave: the plant's trip and alarms, the
// analyser's FFT, measurements and autoset, the claim rules, the dataflow's
// evaluation, lamps and flowing links, the chat's generated messages and
// wrap.
#include "exhibits/claim_rules.hpp"
#include "exhibits/node_dataflow.hpp"
#include "exhibits/plant_model.hpp"
#include "exhibits/signal_model.hpp"
#include "interfaces/interface_catalogue.hpp"
#include "interfaces/interface_launcher.hpp"
#include "mockups/chat_stress.hpp"
#include "mockups/frame_meter.hpp"
#include "mockups/market_board.hpp"

#include <gui_forms/application/application.hpp>
#include <gui_forms/capture/offscreen_raster/offscreen_raster.hpp>
#include <gui_forms/controls/info_banner.hpp>
#include <gui_forms/controls/list_view.hpp>
#include <gui_forms/controls/node_graph.hpp>
#include <gui_forms/live_surface.hpp>
#include <gui_forms/surface_root/sub_surface/sub_surface_host.hpp>
#include <gui_forms/window/window.hpp>

#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace {

namespace gf = gui_forms;
namespace pr = pocket_reference;
namespace ex = pocket_reference::exhibits;

void require(bool condition, const std::string &message) {
    if (!condition)
        throw std::runtime_error(message);
}

// -- the catalogue -------------------------------------------------------------------

void test_list_names_every_interface() {
    const std::string json = pr::interfaces_json();
    require(json.starts_with("{\"interfaces\":[") && json.ends_with("]}"), "the list is one JSON object");
    std::set<std::string_view> ids;
    for (const pr::InterfaceSpec &spec : pr::interfaces()) {
        require(ids.insert(spec.id).second, "interface ids are unique: " + std::string(spec.id));
        require(json.find("\"id\":\"" + std::string(spec.id) + "\"") != std::string::npos,
                "the list names " + std::string(spec.id));
        require(spec.size.width >= 640.0 && spec.size.height >= 400.0, std::string(spec.id) + ": a default size");
        require(!spec.title.empty() && !spec.summary.empty(), std::string(spec.id) + ": a title and a summary");
        require((spec.make == nullptr) == spec.uses_pack, std::string(spec.id) + ": only the reference reads the pack");
        require(pr::find_interface(spec.id) == &spec, std::string(spec.id) + ": found by its id");
    }
    for (const std::string_view id :
         {"reference", "operator-station", "plant-equipment", "signal-analyser", "claim-form", "node-graph",
          "chat-stress", "euclid", "nacre"})
        require(ids.contains(id), "the catalogue has " + std::string(id));
    require(pr::interfaces().front().id == "reference", "the reference comes first");
    // The views come with the devkit's view libraries, all or none.
    const bool views = ids.contains("process-control");
    for (const std::string_view id :
         {"mockup-factory", "process-control", "data-workbench", "touch-start", "correspondence", "code-zoom"})
        require(ids.contains(id) == views, "the devkit's interfaces are listed together: " + std::string(id));
    require(json.find("\"group_label\":\"Exhibits\"") != std::string::npos, "the exhibits' group is labelled");
    require(pr::find_interface("registry-browser") == nullptr, "the node graph replaces the registry browser");
    require(pr::json_string_member("{\"id\": \"node-graph\"}", "id") == "node-graph", "interface_open reads its id");
    require(pr::json_string_member("{\"name\":\"x\"}", "id").empty(), "a missing id reads empty");
}

// -- every interface, made and drawn ---------------------------------------------------

template <typename Wanted>
std::shared_ptr<Wanted> find_control(gf::Window &window, std::string_view id) {
    std::shared_ptr<Wanted> found = std::dynamic_pointer_cast<Wanted>(window.find(id));
    require(found != nullptr, "the window has " + std::string(id));
    return found;
}

void check_opening_state(std::string_view id, gf::Window &window) {
    if (id == "claim-form") {
        const std::shared_ptr<gf::InfoBanner> banner = find_control<gf::InfoBanner>(window, "claim.banner");
        require((*banner).title.read() == "2 fields need attention", "the claim's banner counts its two issues");
    } else if (id == "operator-station") {
        const std::shared_ptr<gf::ListView> alarms = find_control<gf::ListView>(window, "operator.alarms");
        require(!(*alarms).items().empty(), "the station lists the plant's alarms");
    } else if (id == "plant-equipment") {
        const std::shared_ptr<gf::ListView> parts = find_control<gf::ListView>(window, "plant.parts");
        require(!(*parts).items().empty(), "the plant pane lists the selected pump's parts");
    } else if (id == "signal-analyser") {
        const std::shared_ptr<gf::ListView> table = find_control<gf::ListView>(window, "analyser.measurements");
        require((*table).items().size() == 7U, "the analyser lists seven measurements");
    } else if (id == "node-graph") {
        const std::shared_ptr<gf::ListView> values = find_control<gf::ListView>(window, "graph.values");
        require((*values).items().size() == 15U, "the node graph lists every node's value");
    }
}

void test_every_interface_lays_out_and_draws(gf::OffscreenRaster &raster) {
    for (const pr::InterfaceSpec &spec : pr::interfaces()) {
        if (spec.make == nullptr)
            continue;
        const std::string id(spec.id);
        std::unique_ptr<gf::Window> window = spec.make();
        require(window != nullptr, id + ": the window is made");
        {
            gf::OffscreenAttachment attached(raster, *window);
            (*window).resize(spec.size);
            (*window).perform_layout();
            gf::OffscreenCaptureOptions options{};
            const std::optional<gf::WindowCapture> capture = attached.capture_window(options);
            require(capture.has_value(), id + ": drawn at its default size");
            check_opening_state(spec.id, *window);
        }
        window.reset();
    }
}

// -- the speed mockups ------------------------------------------------------------------

// The market board gives its sub-surface its content at construction, not on
// the frame meter's first tick: the sub-surface starts when the window lays
// it out, and publishes once the window's painter is attached (the host
// sends its configuration again then), without a resize.
void test_market_board_starts_at_construction(gf::OffscreenRaster &raster) {
    std::unique_ptr<gf::Window> window = ex::make_market_board();
    const std::shared_ptr<gf::SubSurfaceHost> host = find_control<gf::SubSurfaceHost>(*window, "market.live");
    require((*host).started(), "the board's sub-surface starts with the window's first layout");
    {
        gf::OffscreenAttachment attached(raster, *window);
        const std::chrono::steady_clock::time_point limit = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        bool published = false;
        while (!published && std::chrono::steady_clock::now() < limit) {
            static_cast<void>((*window).drain_posted_work());
            const std::shared_ptr<gf::LiveSurface> surface = (*host).live_surface();
            published = surface && (*surface).snapshot().has_frame;
            if (!published)
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        require(published, "the board publishes once the painter is attached, with no tick and no resize");
    }
    window.reset();
}

// The frame meter's readings never overlap, whatever the window's width:
// at half the board's width the cost falls back to its short form or is
// left out, and only at the narrowest is the title elided.
void test_frame_meter_readings_never_overlap(gf::OffscreenRaster &raster) {
    std::unique_ptr<gf::Window> window = ex::make_market_board();
    const std::shared_ptr<ex::FrameMeter> meter = find_control<ex::FrameMeter>(*window, "market.meter");
    {
        gf::OffscreenAttachment attached(raster, *window);
        (*meter).show_frame_cost(4.2);
        for (const double width : {ex::market_board_size.width, ex::market_board_size.width / 2.0, 360.0, 200.0}) {
            (*window).resize(gf::Size{width, ex::market_board_size.height});
            (*window).perform_layout();
            const ex::FrameMeter::ReadingSpans spans = (*meter).reading_spans();
            const std::string at = " at width " + std::to_string(static_cast<int>(width));
            require(spans.title_right <= spans.rate_left, "the title ends before the rate" + at);
            require(!spans.cost_shown || spans.rate_right < spans.cost_left, "the rate ends before the cost" + at);
            require(!spans.cost_shown || spans.cost_right <= (*meter).client_rectangle().width,
                    "the cost stays inside the strip" + at);
            if (width == ex::market_board_size.width)
                require(spans.cost_shown && !spans.cost_brief && !spans.title_elided, "all of it shows at full width");
            if (width == ex::market_board_size.width / 2.0)
                require(!spans.title_elided, "the title is not elided at half width");
        }
    }
    window.reset();
}

// -- the models ------------------------------------------------------------------------

void test_plant() {
    ex::PlantModel plant{};
    require(std::fabs(plant.time() - ex::opened_at) < 0.5, "the plant opens at 06:30");
    require(plant.pumps()[0].tripped, "P-101 is tripped when the station opens");
    bool trip_alarm = false;
    for (const ex::Alarm &alarm : plant.alarms())
        trip_alarm = trip_alarm || (alarm.tag == "P-101" && alarm.priority == ex::AlarmPriority::high);
    require(trip_alarm, "the trip is a high alarm");
    require(plant.trend().size() >= 30U, "the trend holds the half hour before opening");
    require(plant.unacknowledged_alarms() > 0U, "the alarms wait for the operator");
    require(plant.acknowledge_all() && plant.unacknowledged_alarms() == 0U, "Acknowledge alarms acknowledges all");
    require(plant.toggle(ex::Equipment::p101) && !plant.pumps()[0].tripped, "a click resets the trip");
    const std::uint64_t revision = plant.trend_revision();
    plant.step(120.0);
    require(plant.trend_revision() > revision, "two plant minutes add trend samples");
    require(ex::clock_text(ex::opened_at) == "06:30:00", "the clock reads 06:30:00");
}

void test_signals() {
    // The FFT: a sine on bin 64 of 1024 peaks there.
    std::vector<double> real(1024U);
    std::vector<double> imaginary(1024U, 0.0);
    for (std::size_t index = 0U; index < real.size(); ++index)
        real[index] = std::sin(6.283185307179586 * 64.0 * static_cast<double>(index) / 1024.0);
    ex::fast_fourier_transform(real, imaginary);
    std::size_t peak = 0U;
    for (std::size_t bin = 0U; bin < 512U; ++bin) {
        if (std::hypot(real[bin], imaginary[bin]) > std::hypot(real[peak], imaginary[peak]))
            peak = bin;
    }
    require(peak == 64U, "the FFT puts a sine on its bin");
    ex::SignalModel scope{};
    const ex::Measurements first = scope.measure(0U);
    require(first.periodic && std::fabs(first.frequency - 1000.0) < 20.0, "CH1 measures 1 kHz");
    require(std::fabs(first.peak_to_peak - 4.1) < 0.2, "CH1 measures about 4.1 V peak to peak");
    const ex::Measurements second = scope.measure(1U);
    require(second.periodic && std::fabs(second.frequency - 2500.0) < 60.0, "CH2 measures 2.5 kHz");
    require(std::fabs(second.duty - 0.4) < 0.04, "CH2's duty is 40 %");
    require(scope.triggered(), "the acquisition triggered on CH1");
    require(!scope.peaks().empty(), "the spectrum finds peaks");
    const double strongest = scope.peaks().front().frequency;
    require(std::fabs(std::fmod(strongest, 2500.0)) < 200.0 || std::fabs(2500.0 - std::fmod(strongest, 2500.0)) < 200.0,
            "CH2's peaks sit on its harmonics");
    scope.autoset();
    require(ex::time_bases[scope.time_base()] * ex::divisions_across * 1000.0 >= 2.0,
            "Autoset shows at least two periods of the trigger source");
    require(ex::engineering(0.0004, "s") == "400 µs", "engineering writes 400 µs");
    require(ex::engineering(2500.0, "Hz") == "2.50 kHz", "engineering writes 2.50 kHz");
    require(ex::engineering(-0.00482, "V") == "-4.82 mV", "engineering writes -4.82 mV");
}

void test_claim_rules() {
    ex::ClaimFields fields{};
    fields.policy_complete = true;
    fields.phone_complete = false;
    fields.first_name = "Ada";
    fields.last_name = "Lovelace-Whitby";
    fields.email = "ada.whitby@example";
    fields.postcode = "PO1 2AB";
    fields.location = "A27";
    fields.description = "Rear-ended at the junction.";
    fields.registration = "GF24 MKD";
    fields.item_costs = {"420.00", "285.50", "610.00"};
    fields.confirmed = true;
    std::vector<ex::ClaimIssue> issues = ex::check_claim(fields);
    require(issues.size() == 2U && issues[0].field == "claim.phone" && issues[1].field == "claim.email",
            "the opening claim needs the telephone and the e-mail");
    fields.phone_complete = true;
    fields.email = "ada.whitby@example.com";
    require(ex::check_claim(fields).empty(), "a complete claim has no issues");
    fields.loss = ex::ClaimDate{2026, 12U, 1U};
    fields.item_costs.push_back("twelve");
    issues = ex::check_claim(fields);
    require(issues.size() == 2U && issues[0].page == ex::ClaimPage::incident && issues[1].field == "claim.items",
            "a loss after today and a cost that is not money are issues");
    std::int64_t pence = 0;
    require(ex::read_money("1,315.50", pence) && pence == 131550, "money reads with commas");
    require(ex::read_money("7.5", pence) && pence == 750, "one decimal reads as tens of pence");
    require(!ex::read_money("1.234", pence) && !ex::read_money("-3", pence) && !ex::read_money("", pence),
            "three decimals, a sign or nothing are not money");
    require(ex::money_text(131550) == "£1,315.50", "money writes £1,315.50");
    require(ex::age_on(ex::ClaimDate{2009, 11U, 29U}, ex::claim_today) == 16, "a day short of 17 is 16");
    require(ex::day_number(ex::ClaimDate{1970, 1U, 1U}) == 0 && ex::day_number(ex::ClaimDate{2000, 3U, 1U}) == 11017,
            "day numbers count from 1970");
}

gf::NodeId add_flow_node(gf::NodeGraph &graph, std::string_view kind, std::string key, std::string_view value = {}) {
    const ex::FlowKind *found = ex::find_flow_kind(kind);
    require(found != nullptr, "the kind " + std::string(kind) + " exists");
    const gf::GraphResult made = graph.add_node(ex::flow_node(*found, std::move(key), 0.0, 0.0, {}, value));
    require(made.status == gf::GraphStatus::ok, "the node is added");
    return made.node;
}

void link(gf::NodeGraph &graph, gf::NodeId from, std::uint16_t from_port, gf::NodeId to, std::uint16_t to_port) {
    const gf::GraphResult made =
        graph.connect(gf::PortRef{from, gf::PortIndex{from_port}}, gf::PortRef{to, gf::PortIndex{to_port}});
    require(made.status == gf::GraphStatus::ok, "the link is made");
}

void test_dataflow() {
    gf::NodeGraph graph{};
    const gf::NodeId time = add_flow_node(graph, "time", "time");
    const gf::NodeId rate = add_flow_node(graph, "value", "rate", "0.25");
    const gf::NodeId wave = add_flow_node(graph, "oscillator", "wave");
    const gf::NodeId out = add_flow_node(graph, "signal-output", "out");
    const gf::NodeId spare = add_flow_node(graph, "multiply", "spare");
    link(graph, time, 0U, wave, 0U);
    link(graph, rate, 0U, wave, 1U);
    link(graph, wave, 2U, out, 0U);
    link(graph, wave, 2U, spare, 0U);
    const ex::FlowResult result = ex::evaluate_flow(graph, 1.0);
    require(result.values[wave.index].valid && std::fabs(result.values[wave.index].number - 1.0) < 1e-9,
            "sin(2 pi 0.25 1) is 1");
    require(result.values[out.index].valid, "the output takes the wave");
    require(!result.values[spare.index].valid && result.unlinked_inputs == 1U,
            "a multiply short of an input is invalid and counted");
    std::size_t flowing = 0U;
    for (const bool each : result.flowing)
        flowing += each ? 1U : 0U;
    require(flowing == 3U, "the three links upstream of the output flow; the spare's does not");
    require(ex::apply_flow_lamps(graph, result), "the first evaluation sets lamps");
    const gf::PortRecord *open_input = graph.port(gf::PortRef{spare, gf::PortIndex{1U}});
    require(open_input != nullptr && (*open_input).lamp == gf::PortLamp::error, "the unlinked input shows red");
    require(!ex::apply_flow_lamps(graph, result), "lamps already shown are not written again");
    const std::array<double, 3> red = ex::hsv_to_rgb(0.0, 1.0, 1.0);
    require(red[0] == 1.0 && red[1] == 0.0 && red[2] == 0.0, "hue 0 is red");
    require(ex::flow_value_text(result.values[out.index]) == "1.00", "values read with two decimals");
}

void test_chat() {
    const ex::ChatMessage first = ex::chat_message(4'812'330U);
    const ex::ChatMessage again = ex::chat_message(4'812'330U);
    require(first.text == again.text && first.author == again.author, "a row's message is the same every time");
    require(!first.text.empty(), "a message has text");
    require(ex::chat_message(ex::chat_history_rows - 1U).seconds_before_end < 30U, "the last row is the newest");
    std::vector<ex::ChatLine> lines;
    ex::wrap_chat_text("the quick brown fox jumps", 10U, lines);
    require(lines.size() == 3U, "the words wrap into three lines of ten");
    for (const ex::ChatLine &line : lines)
        require(line.length <= 10U, "no line is longer than ten");
    ex::wrap_chat_text("abcdefghijklmnopqrstuvwxyz", 10U, lines);
    require(lines.size() == 3U && lines[0].length == 10U, "an over-long word is cut");
    require(ex::chat_author_initials(0U) == "AW", "Ada Whitby's initials are AW");
}

} // namespace

int main() {
    pocket_reference::materials::set_directory(POCKET_MATERIALS_TEST_DIR);
    try {
        test_list_names_every_interface();
        test_plant();
        test_signals();
        test_claim_rules();
        test_dataflow();
        test_chat();
        gf::ApplicationConfig config{};
        config.theme.base = gf::ThemeBase::windows_professional;
        // Off screen only: no host start.
        config.connect_host = false;
        gf::ApplicationCreateResult created = gf::Application::create(std::move(config));
        require(static_cast<bool>(created), "cannot create the application");
        gf::OffscreenRasterCreateResult made = gf::OffscreenRaster::create();
        std::unique_ptr<gf::OffscreenRaster> raster = made.take_raster();
        require(raster != nullptr, "cannot make the off-screen raster");
        test_every_interface_lays_out_and_draws(*raster);
        test_market_board_starts_at_construction(*raster);
        test_frame_meter_readings_never_overlap(*raster);
        // Every window has ended; the raster goes before the library ends.
        raster.reset();
        static_cast<void>(gf::Application::shutdown());
        std::cout << "pocket_reference_interface_tests: all tests passed\n";
        return EXIT_SUCCESS;
    } catch (const std::exception &error) {
        std::cerr << "pocket_reference_interface_tests: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
