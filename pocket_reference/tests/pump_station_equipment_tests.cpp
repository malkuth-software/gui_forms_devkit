// SPDX-License-Identifier: MIT
// The pump-station-equipment exhibit (src/exhibits/pump_station_equipment.hpp) and the
// program's own control types it themes (src/exhibits/pump_station_controls.hpp).
// Each test catches a class of defect, over every type at once:
//
// - a declared part painted without its key, or where or in states its
//   declaration does not publish: every type is drawn in every one of its
//   custom states and in hot, focused, selected and disabled under
//   GUI_FORMS_PUBLISHED_CHECKING=1, which stops the process on either;
//   and every declared part is published present;
// - a custom state that selects no rules: a sheet written from the
//   anatomies gives each custom state's part its own colour, and each is
//   resolved in and out of the state;
// - an application colour role that does not follow the colour scheme;
// - a package that does not compile with the program's types, or that
//   compiles silently without them (the rules naming them are dropped,
//   W106: the toolkit drops a rule naming an unknown type, it does not
//   refuse the package);
// - a tick that lays the equipment out, and a pump station that stands still
//   because its timer waits for a paint its own tick does not cause;
// - liquid outside a rounded shell, at any level;
// - an equipment label lying across a pipe;
// - a pane that keeps a state its equipment has left (every selectable
//   symbol, the pointer over it and gone), and an equipment name that says
//   a word twice running;
// - a style property a sheet may set out of its range or kind (the package
//   must be refused), or one product::part_value does not answer from the
//   theme (the package's value, and the initial value where no rule sets
//   it);
// - a declarations file (pump_station_equipment.controls, which the build-time
//   theme check reads) that no longer says what the code declares.
#include "exhibits/pump_station_controls.hpp"
#include "exhibits/pump_station_effects.hpp"
#include "exhibits/pump_station_equipment.hpp"
#include "exhibits/pump_station_primitives.hpp"

#include <gui_forms/application/application.hpp>
#include <gui_forms/capture/offscreen_raster/offscreen_raster.hpp>
#include <gui_forms/capture/specimen_states/specimen_states.hpp>
#include <gui_forms/control/product/resolved_product.hpp>
#include <gui_forms/controls/label.hpp>
#include <gui_forms/controls/panel.hpp>
#include <gui_forms/engine/control_declarations/control_declarations.hpp>
#include <gui_forms/theme/theme_rules/cascade_facts.hpp>
#include <gui_forms/engine/part_painting/part_painting.hpp>
#include <gui_forms/theme/stock_anatomies/stock_anatomies.hpp>
#include <gui_forms/theme/theme/theme.hpp>
#include <gui_forms/theme/theme_compiler/theme_compiler.hpp>
#include <gui_forms/window/window.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <sstream>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace gf = gui_forms;
namespace ex = pocket_reference::exhibits;

void require(bool condition, const std::string &message) {
    if (!condition)
        throw std::runtime_error(message);
}

std::string kebab(std::string_view name) {
    std::string written(name);
    for (char &character : written) {
        if (character == '_')
            character = '-';
    }
    return written;
}

// One instance of each type on a panel, in a window of its own.
struct Specimens final {
    std::shared_ptr<ex::ProcessTank> tank{};
    std::shared_ptr<ex::ProcessTank> plain_tank{};
    std::shared_ptr<ex::PumpSymbol> pump{};
    std::shared_ptr<ex::ValveSymbol> valve{};
    std::shared_ptr<ex::PipeRun> pipe{};
    std::unique_ptr<gf::Window> window{};

    [[nodiscard]] std::array<ex::PumpStationSymbol *, 5> symbols() const {
        const std::array<ex::PumpStationSymbol *, 5> all{{tank.get(), plain_tank.get(), pump.get(), valve.get(), pipe.get()}};
        return all;
    }
};

template <typename Child>
void place(gf::Control &parent, const std::shared_ptr<Child> &child, gf::Rect bounds) {
    (*child).set_requested_bounds(bounds);
    parent.add_child(child);
}

Specimens make_specimens() {
    Specimens made{};
    std::shared_ptr<gf::Panel> root = gf::make_control<gf::Panel>(gf::StableId("specimens"));
    made.tank = gf::make_control<ex::ProcessTank>(gf::StableId("specimens.tank"), "T-1", true);
    made.plain_tank = gf::make_control<ex::ProcessTank>(gf::StableId("specimens.plain"), "T-2", false);
    made.pump = gf::make_control<ex::PumpSymbol>(gf::StableId("specimens.pump"), "P-1");
    made.valve = gf::make_control<ex::ValveSymbol>(gf::StableId("specimens.valve"), "V-1");
    made.pipe = gf::make_control<ex::PipeRun>(gf::StableId("specimens.pipe"));
    place(*root, made.pipe, gf::Rect{10.0, 360.0, 300.0, 12.0});
    place(*root, made.tank, gf::Rect{10.0, 10.0, 150.0, 320.0});
    place(*root, made.plain_tank, gf::Rect{180.0, 10.0, 130.0, 300.0});
    place(*root, made.pump, gf::Rect{340.0, 20.0, 72.0, 82.0});
    place(*root, made.valve, gf::Rect{340.0, 140.0, 64.0, 84.0});
    for (ex::PumpStationSymbol *symbol : made.symbols())
        static_cast<void>((*symbol).add_class("equipment"));
    made.window = std::make_unique<gf::Window>(root, gf::Size{460.0, 400.0});
    (*made.window).perform_layout();
    return made;
}

gf::ThemeCompileResult compile_into(gf::Window &window, const gf::ThemePackage &package,
                                    const gf::ThemeCompileOptions &options) {
    gf::ThemeCompileResult compiled = (*window.resources()).compile_theme_package(package, gf::ThemeLibrary{}, options);
    if (!compiled.succeeded()) {
        for (const gf::ThemeCompileDiagnostic &finding : compiled.diagnostics())
            std::cerr << gf::format_theme_diagnostic(finding) << '\n';
    }
    return compiled;
}

// -- packages --------------------------------------------------------------------

void test_packages_need_the_program_types() {
    for (const ex::PumpStationRoom room : {ex::PumpStationRoom::daylight, ex::PumpStationRoom::night}) {
        const std::array<gf::ThemePackage, 1> packages{{ex::pump_station_room_package(room)}};
        const std::string name = room == ex::PumpStationRoom::daylight ? "daylight" : "night";
        const gf::ThemeCompileOptions options = ex::pump_station_compile_options();
        const gf::ThemeValidation with = gf::validate_theme_packages(packages, gf::ThemeLibrary{}, options);
        for (const gf::ThemeCompileDiagnostic &finding : with.diagnostics)
            std::cerr << gf::format_theme_diagnostic(finding) << '\n';
        require(with.valid, "the " + name + " room compiles with the program's types");
        for (const gf::ThemeCompileDiagnostic &finding : with.diagnostics)
            require(finding.code != "W106", "the " + name + " room names no type, part or state it lacks");
        gf::ThemeCompileOptions stock_only = options;
        stock_only.controls = gf::stock_control_anatomies();
        const gf::ThemeValidation without = gf::validate_theme_packages(packages, gf::ThemeLibrary{}, stock_only);
        for (const gf::ControlAnatomy &anatomy : ex::pump_station_control_anatomies()) {
            const std::string type = kebab(anatomy.control_id);
            bool dropped = false;
            for (const gf::ThemeCompileDiagnostic &finding : without.diagnostics) {
                const bool names = finding.rule.find(type) != std::string::npos ||
                                   finding.detail.find(type) != std::string::npos;
                dropped = dropped || (finding.code == "W106" && names);
            }
            require(dropped || !without.valid, "without the program's types the " + name + " room's rules for " +
                                                   type + " are dropped or refused, never applied silently");
        }
    }
}

void test_roles_follow_the_scheme(gf::Window &window) {
    const gf::ThemeCompileResult compiled =
        compile_into(window, ex::pump_station_room_package(ex::PumpStationRoom::daylight), ex::pump_station_compile_options());
    require(compiled.succeeded(), "the daylight room compiles");
    const gf::Theme &theme = *compiled.theme();
    gf::MediaFacts light{};
    gf::MediaFacts dark{};
    dark.dark_scheme = true;
    for (const std::string_view role : {"pump-station-running", "pump-station-stopped", "pump-station-tripped", "pump-station-warning",
                                        "pump-station-liquid", "pump-station-ink", "pump-station-disabled"}) {
        const stxlib::Optional<gf::ThemeRoleColours> by_day = theme.application_role(role, light);
        const stxlib::Optional<gf::ThemeRoleColours> by_night = theme.application_role(role, dark);
        require(by_day.present() && by_night.present(), std::string(role) + " is declared");
        require(!(*by_day.value() == *by_night.value()), std::string(role) + " follows light and dark");
    }
}

// -- custom states ---------------------------------------------------------------

// The part each type's custom states are tested on.
std::string_view probe_part(const gf::ControlAnatomy &anatomy) {
    if (anatomy.control_id == "pipe_run")
        return "bore";
    return "label";
}

std::string probe_colour(std::size_t index) {
    std::array<char, 16> text{};
    std::snprintf(text.data(), text.size(), "#%02x%02x%02x", 0x10U + static_cast<unsigned>(index) * 0x11U, 0x20U,
                  0x30U);
    return std::string(text.data());
}

gf::Color probe_colour_value(std::size_t index) {
    const gf::Color colour = gf::Color::rgba(static_cast<std::uint8_t>(0x10U + index * 0x11U), 0x20, 0x30);
    return colour;
}

void test_custom_states_select_rules(Specimens &specimens) {
    // One rule per custom state of every type, each its own colour.
    std::string sheet;
    std::size_t serial = 0U;
    for (const gf::ControlAnatomy &anatomy : ex::pump_station_control_anatomies()) {
        for (const gf::CustomStateDeclaration &state : anatomy.custom_states) {
            sheet += kebab(anatomy.control_id) + "::part(" + kebab(probe_part(anatomy)) + "):state(" +
                     kebab(state.name) + ") { color: " + probe_colour(serial) + "; }\n";
            ++serial;
        }
    }
    gf::Window &window = *specimens.window;
    const gf::ThemeCompileResult compiled =
        compile_into(window, gf::theme_sheet_package(sheet, "custom-states"), ex::pump_station_compile_options());
    require(compiled.succeeded(), "the custom-state sheet compiles");
    window.set_theme_override(compiled.theme());
    serial = 0U;
    const std::array<ex::PumpStationSymbol *, 4> subjects{
        {specimens.tank.get(), specimens.pump.get(), specimens.valve.get(), specimens.pipe.get()}};
    for (ex::PumpStationSymbol *subject : subjects) {
        const gf::ControlAnatomy &anatomy = (*subject).anatomy();
        const std::string_view part = probe_part(anatomy);
        const gf::ControlVisualRole family = (*subject).part_family(part);
        for (std::size_t index = 0U; index < anatomy.custom_states.size(); ++index) {
            // At rest, with this one custom state and no other.
            gf::AnatomyStateSet in_state{};
            in_state.insert(gf::AnatomyState::normal);
            in_state.insert(gf::AnatomyState::enabled);
            in_state.insert(gf::CustomStateIndex{static_cast<std::uint8_t>(index)});
            const gf::ControlVisualContext context = gf::part_visual_context(*subject, in_state);
            const gf::ResolvedControlRecipe inside = gf::product::part_recipe(*subject, family, context, in_state, part);
            const std::string what = kebab(anatomy.control_id) + ":state(" + kebab(anatomy.custom_states[index].name) + ")";
            require(inside.recipe().text == probe_colour_value(serial), what + " selects its rule");
            gf::AnatomyStateSet out_of_state{};
            out_of_state.insert(gf::AnatomyState::normal);
            out_of_state.insert(gf::AnatomyState::enabled);
            const gf::ControlVisualContext rest = gf::part_visual_context(*subject, out_of_state);
            const gf::ResolvedControlRecipe outside = gf::product::part_recipe(*subject, family, rest, out_of_state, part);
            require(!(outside.recipe().text == probe_colour_value(serial)), what + "'s rule holds only in the state");
            ++serial;
        }
    }
    window.set_theme_override(nullptr);
}

// -- parts painted with their keys -----------------------------------------------

void draw(gf::OffscreenAttachment &attached, const std::string &what) {
    gf::OffscreenCaptureOptions options{};
    const std::optional<gf::WindowCapture> capture = attached.capture_window(options);
    require(capture.has_value(), what + ": drawn");
}

void require_parts_published(const ex::PumpStationSymbol &symbol, std::string_view what) {
    const gf::ControlAnatomy &anatomy = symbol.anatomy();
    const gf::PartGeometryBuffer published = symbol.published_parts();
    require(published.count == anatomy.parts.size(), std::string(what) + ": one record per declared part");
    for (std::size_t index = 0U; index < anatomy.parts.size(); ++index) {
        const std::string_view part = anatomy.parts[index].name;
        // A tank without a heater has no heater part; that is its
        // configuration, not its state.
        if (part == "heater" && what == "the plain tank")
            continue;
        require(published.geometry[index].present, std::string(what) + ": its " + std::string(part) + " is published");
    }
}

void test_parts_painted_with_keys(gf::OffscreenRaster &raster, Specimens &specimens) {
    gf::Window &window = *specimens.window;
    const gf::ThemeCompileResult compiled =
        compile_into(window, ex::pump_station_room_package(ex::PumpStationRoom::daylight), ex::pump_station_compile_options());
    require(compiled.succeeded(), "the daylight room compiles");
    window.set_theme_override(compiled.theme());
    gf::OffscreenAttachment attached(raster, window);
    window.perform_layout();
    // Readings that put each type in each custom state, and out of all.
    const std::array<ex::TankReading, 4> tank_readings{{
        {.level = 50.0, .temperature = 20.0, .low_alarm = 10.0, .high_alarm = 90.0, .heating = false},
        {.level = 95.0, .temperature = 70.0, .low_alarm = 10.0, .high_alarm = 90.0, .heating = true},
        {.level = 4.0, .temperature = 20.0, .low_alarm = 10.0, .high_alarm = 90.0, .heating = false},
        {.level = 0.0, .temperature = 20.0, .low_alarm = 10.0, .high_alarm = 90.0, .heating = true},
    }};
    const std::array<ex::PumpReading, 3> pump_readings{{
        {.running = false, .tripped = false, .speed = 50.0},
        {.running = true, .tripped = false, .speed = 75.0},
        {.running = false, .tripped = true, .speed = 75.0},
    }};
    for (std::size_t step = 0U; step < tank_readings.size(); ++step) {
        (*specimens.tank).set_reading(tank_readings[step]);
        (*specimens.plain_tank).set_reading(tank_readings[step]);
        (*specimens.pump).set_reading(pump_readings[step % pump_readings.size()]);
        (*specimens.valve).set_open(step % 2U == 1U);
        (*specimens.pipe).set_flowing(step % 2U == 0U);
        draw(attached, "reading " + std::to_string(step));
    }
    require_parts_published(*specimens.tank, "the tank");
    require_parts_published(*specimens.plain_tank, "the plain tank");
    require_parts_published(*specimens.pump, "the pump");
    require_parts_published(*specimens.valve, "the valve");
    require_parts_published(*specimens.pipe, "the pipe");
    // The standard states each shows: selected, hot and the focus cue
    // (specimen states), and disabled.
    for (ex::PumpStationSymbol *symbol : specimens.symbols()) {
        if (symbol == specimens.pipe.get())
            continue;
        (*symbol).set_selected(true);
        static_cast<void>(gf::show_specimen_state(*symbol, gf::AnatomyState::hot));
        static_cast<void>(gf::show_specimen_state(*symbol, gf::AnatomyState::focus_visible));
        draw(attached, (*symbol).tag() + " selected, hot and focused");
        (*symbol).set_selected(false);
        (*symbol).enabled = false;
        draw(attached, (*symbol).tag() + " disabled");
        (*symbol).enabled = true;
    }
    window.set_theme_override(nullptr);
}

// -- style properties ------------------------------------------------------------

// The selector of the rule that sets `property` for its type: the type, and
// its part when the property is registered on one.
std::string subject_of(const gf::ControlAnatomy &anatomy, const gf::StylePropertyDeclaration &property) {
    std::string subject = kebab(anatomy.control_id);
    if (!property.part.empty())
        subject += "::part(" + kebab(property.part) + ")";
    return subject;
}

// A value of the property's kind outside what it admits, or empty for a
// kind with no outside (a colour).
std::string outside_value(const gf::StylePropertyDeclaration &property) {
    std::array<char, 32> text{};
    switch (property.kind) {
    case gf::StylePropertyKind::length:
        std::snprintf(text.data(), text.size(), "%gpx", property.maximum + 1.0);
        return std::string(text.data());
    case gf::StylePropertyKind::angle:
        std::snprintf(text.data(), text.size(), "%gdeg", property.maximum + 1.0);
        return std::string(text.data());
    case gf::StylePropertyKind::number:
    case gf::StylePropertyKind::integer:
        std::snprintf(text.data(), text.size(), "%g", property.maximum + 1.0);
        return std::string(text.data());
    case gf::StylePropertyKind::choice:
        return "not-a-keyword";
    case gf::StylePropertyKind::boolean:
        return "maybe";
    case gf::StylePropertyKind::colour:
        return {};
    }
    return {};
}

void test_style_values_out_of_range_refuse(gf::Window &window) {
    std::size_t tried = 0U;
    for (const gf::ControlAnatomy &anatomy : ex::pump_station_control_anatomies()) {
        for (const gf::StylePropertyDeclaration &property : anatomy.style_properties) {
            const std::string value = outside_value(property);
            if (value.empty())
                continue;
            const std::string sheet = subject_of(anatomy, property) + " { " + std::string(property.name) + ": " + value + "; }\n";
            const gf::ThemeCompileResult compiled = (*window.resources()).compile_theme_package(
                gf::theme_sheet_package(sheet, "out-of-range"), gf::ThemeLibrary{}, ex::pump_station_compile_options());
            require(!compiled.succeeded(), "a package setting " + std::string(property.name) + " of " +
                                               kebab(anatomy.control_id) + " to " + value + " is refused");
            ++tried;
        }
    }
    require(tried > 0U, "the pump station's types register style properties");
}

// Whether `value` is `property`'s initial value, unauthored.
bool initial(const gf::StylePropertyDeclaration &property, const gf::StyleValue &value) {
    if (value.authored || value.kind != property.kind)
        return false;
    switch (property.kind) {
    case gf::StylePropertyKind::colour:
        return value.colour == property.initial_colour;
    case gf::StylePropertyKind::choice:
        return value.choice == property.initial_choice;
    case gf::StylePropertyKind::boolean:
        return value.boolean == property.initial_boolean;
    case gf::StylePropertyKind::number:
    case gf::StylePropertyKind::length:
    case gf::StylePropertyKind::angle:
    case gf::StylePropertyKind::integer:
        break;
    }
    return std::fabs(value.number - property.initial_number) < 1e-9;
}

void test_part_value_answers(Specimens &specimens) {
    gf::Window &window = *specimens.window;
    const std::array<ex::PumpStationSymbol *, 3> subjects{{specimens.tank.get(), specimens.pump.get(), specimens.valve.get()}};
    // A theme that sets nothing: every property answers its initial value.
    const gf::ThemeCompileResult empty = compile_into(
        window, gf::theme_sheet_package("/* sets nothing */\n", "sets-nothing"), ex::pump_station_compile_options());
    require(empty.succeeded(), "an empty sheet compiles");
    window.set_theme_override(empty.theme());
    window.perform_layout();
    for (ex::PumpStationSymbol *subject : subjects) {
        for (const gf::StylePropertyDeclaration &property : (*subject).anatomy().style_properties) {
            // The form taking states answers the resolved value, never one
            // a transition is moving: the tank's routine read
            // --liquid-colour under the daylight room before this theme
            // took its place, so the published-states form may be mid-move.
            const gf::StyleValue value =
                gf::product::part_value(*subject, property.part, property.name, (*subject).anatomy_states());
            require(initial(property, value), std::string(property.name) + " of " + (*subject).tag() +
                                                  " answers its initial value where no rule sets it");
        }
    }
    // The daylight room: its values where it sets them, the initial value
    // where it does not (it leaves --symbol-standard alone).
    const gf::ThemeCompileResult daylight =
        compile_into(window, ex::pump_station_room_package(ex::PumpStationRoom::daylight), ex::pump_station_compile_options());
    require(daylight.succeeded(), "the daylight room compiles");
    window.set_theme_override(daylight.theme());
    window.perform_layout();
    const gf::StyleValue marks = gf::product::part_value(*specimens.tank, "level_marks", "--level-marks");
    require(marks.authored && std::fabs(marks.number - 4.0) < 1e-9, "the daylight room's --level-marks is 4");
    const gf::StyleValue wall = gf::product::part_value(*specimens.tank, "shell", "--wall-thickness");
    require(wall.authored && std::fabs(wall.number - 1.5) < 1e-9, "the daylight room's --wall-thickness is 1.5px");
    const gf::StyleValue standard = gf::product::part_value(*specimens.pump, "", "--symbol-standard");
    require(!standard.authored && standard.choice == 0U, "the daylight room leaves --symbol-standard at iso");
    // The night room changes the geometry: a cone head and ISA symbols.
    const gf::ThemeCompileResult night =
        compile_into(window, ex::pump_station_room_package(ex::PumpStationRoom::night), ex::pump_station_compile_options());
    require(night.succeeded(), "the night room compiles");
    window.set_theme_override(night.theme());
    // The night room declares the dark scheme alone, so the window takes it,
    // as the exhibit's apply_room asks.
    gf::PresentationOverrides overrides{};
    overrides.colour_scheme = stxlib::Optional<gf::ColourScheme>::of(gf::ColourScheme::dark);
    window.set_presentation_overrides(overrides);
    window.perform_layout();
    const gf::StyleValue head = gf::product::part_value(*specimens.tank, "shell", "--head-shape");
    require(head.authored && head.choice == 2U, "the night room's tank has a conical head");
    const gf::StyleValue valve_standard = gf::product::part_value(*specimens.valve, "", "--symbol-standard");
    require(valve_standard.authored && valve_standard.choice == 1U, "the night room draws ISA valves");
    window.set_theme_override(nullptr);
    window.set_presentation_overrides(gf::PresentationOverrides{});
}

// -- the declarations file -------------------------------------------------------

void test_declarations_file_matches_the_code() {
    std::ifstream file(POCKET_REFERENCE_PUMP_STATION_CONTROLS, std::ios::binary);
    require(static_cast<bool>(file), std::string("the declarations file reads: ") + POCKET_REFERENCE_PUMP_STATION_CONTROLS);
    std::ostringstream read{};
    read << file.rdbuf();
    const std::string committed = read.str();
    // The program's types, its primitive, its effect (the pump station registry
    // without the built-in effects) and the value it publishes, as the
    // exhibit compiles its packages with them.
    const gf::ThemeCompileOptions options = ex::pump_station_compile_options();
    gf::ControlDeclarationsSource source{};
    source.controls = ex::pump_station_control_anatomies();
    source.primitives = &ex::pump_station_primitive_registry();
    source.effects = &ex::pump_station_effect_registry();
    source.built_in_effects = &gf::built_in_effect_registry();
    source.published_values = options.published_values;
    const std::string declared = gf::write_control_declarations(source);
    if (committed != declared) {
        // What to commit in its place.
        std::cerr << "pump_station_equipment.controls should read:\n" << declared;
    }
    require(committed == declared, "pump_station_equipment.controls is what the code declares");
    const gf::ControlDeclarationsRead back = gf::read_control_declarations(committed);
    require(back.declarations != nullptr,
            "the declarations file reads back (line " + std::to_string(back.line) + ": " + back.error + ")");
    require((*back.declarations).controls().size() == ex::pump_station_control_anatomies().size(),
            "the declarations file declares the pump station's four types");
    require((*back.declarations).primitives().find("liquid_surface") != nullptr,
            "the declarations file declares the liquid surface");
    require((*back.declarations).primitives().find("lamp_glow") != nullptr,
            "the declarations file declares the lamp glow");
    const gf::EffectRegistry &effects = (*back.declarations).effects();
    require(effects.count() == 1U && effects.find("trip_beacon") != nullptr,
            "the declarations file declares the trip beacon and no built-in effect");
    const std::span<const std::string> values = (*back.declarations).published_values();
    require(values.size() == 1U && values[0] == ex::mix_temperature_value,
            "the declarations file declares the published value mix-temperature");
}

// -- the exhibit -----------------------------------------------------------------

void test_exhibit_ticks_lay_out_nothing(gf::OffscreenRaster &raster) {
    std::unique_ptr<gf::Window> window = ex::make_pump_station_equipment();
    {
        gf::OffscreenAttachment attached(raster, *window);
        (*window).resize(ex::pump_station_equipment_size);
        (*window).perform_layout();
        draw(attached, "the exhibit");
        std::vector<std::shared_ptr<ex::PumpStationSymbol>> symbols;
        for (const std::string_view id : {"station.t101", "station.t102", "station.t103", "station.p101", "station.p102",
                                          "station.v101", "station.v102", "station.v103", "station.v104", "station.pipe.0"}) {
            std::shared_ptr<ex::PumpStationSymbol> symbol = std::dynamic_pointer_cast<ex::PumpStationSymbol>((*window).find(id));
            require(symbol != nullptr, "the exhibit has " + std::string(id));
            symbols.push_back(std::move(symbol));
        }
        const std::shared_ptr<ex::PumpSymbol> p101 = std::dynamic_pointer_cast<ex::PumpSymbol>((*window).find("station.p101"));
        require((*p101).reading().tripped, "P-101 is tripped when the exhibit opens");
        require((*p101).effect_selection().source == gf::EffectSelectionSource::theme &&
                    (*p101).effect_selection().name == "trip_beacon",
                "the daylight room names the trip beacon for a tripped pump's lamp");
        std::vector<std::uint64_t> layouts;
        for (const std::shared_ptr<ex::PumpStationSymbol> &symbol : symbols)
            layouts.push_back((*symbol).layouts());
        for (std::size_t tick = 0U; tick < 40U; ++tick) {
            require(ex::advance_pump_station_equipment(*window, 1U), "the exhibit advances");
            (*window).perform_layout();
        }
        draw(attached, "the exhibit after forty ticks");
        for (std::size_t index = 0U; index < symbols.size(); ++index)
            require((*symbols[index]).layouts() == layouts[index], (*symbols[index]).tag() + " is not laid out by a tick");
        require(ex::show_pump_station_room(*window, ex::PumpStationRoom::night), "the night room shows");
        draw(attached, "the night room");
        require(ex::show_pump_station_room(*window, ex::PumpStationRoom::daylight), "the daylight room shows again");
        draw(attached, "the daylight room");
    }
    window.reset();
}

// The pixel of `capture` at `point`, in the window's logical units.
std::array<std::byte, 4> pixel_at(const gf::WindowCapture &capture, gf::Point point) {
    const std::size_t column = static_cast<std::size_t>(std::floor(point.x * capture.scale));
    const std::size_t row = static_cast<std::size_t>(std::floor(point.y * capture.scale));
    const std::size_t at = (row * capture.pixel_width + column) * 4U;
    require(column < capture.pixel_width && at + 4U <= capture.bgra.size(), "the point is in the capture");
    const std::span<const std::byte> bytes = std::span<const std::byte>(capture.bgra).subspan(at, 4U);
    std::array<std::byte, 4> pixel{};
    std::copy(bytes.begin(), bytes.end(), pixel.begin());
    return pixel;
}

// The daylight room's shells are rounded: what lies outside their corners
// is the same whatever the level, from empty to full.
void test_liquid_stays_inside_the_shell(gf::OffscreenRaster &raster, Specimens &specimens) {
    gf::Window &window = *specimens.window;
    const gf::ThemeCompileResult compiled =
        compile_into(window, ex::pump_station_room_package(ex::PumpStationRoom::daylight), ex::pump_station_compile_options());
    require(compiled.succeeded(), "the daylight room compiles");
    window.set_theme_override(compiled.theme());
    gf::OffscreenAttachment attached(raster, window);
    window.perform_layout();
    for (const std::shared_ptr<ex::ProcessTank> &tank : {specimens.tank, specimens.plain_tank}) {
        // The alarms stay out of reach, so the level alone changes.
        ex::TankReading reading{
            .level = 0.0, .temperature = 20.0, .low_alarm = -1.0, .high_alarm = 0.0, .heating = false};
        (*tank).set_reading(reading);
        const std::optional<gf::WindowCapture> empty = attached.capture_window(gf::OffscreenCaptureOptions{});
        require(empty.has_value(), "the empty tank is drawn");
        const gf::Rect shell = (*tank).rectangle_to_window((*tank).parts().shell.drawn_bounds());
        // Past the wall's thickness from both sides, and outside the arc.
        const double off = 2.5;
        const std::array<gf::Point, 4> corners{{
            gf::Point{shell.x + off, shell.y + off},
            gf::Point{shell.x + shell.width - off, shell.y + off},
            gf::Point{shell.x + off, shell.y + shell.height - off},
            gf::Point{shell.x + shell.width - off, shell.y + shell.height - off},
        }};
        for (const double level : {1.0, 5.0, 50.0, 100.0}) {
            reading.level = level;
            (*tank).set_reading(reading);
            const std::optional<gf::WindowCapture> filled = attached.capture_window(gf::OffscreenCaptureOptions{});
            require(filled.has_value(), "the tank is drawn at a level");
            for (const gf::Point corner : corners)
                require(pixel_at(*empty, corner) == pixel_at(*filled, corner),
                        (*tank).tag() + " at " + std::to_string(level) + " %: no liquid outside the shell's corner");
        }
    }
    window.set_theme_override(nullptr);
}

constexpr std::array<std::string_view, 9> equipment_ids{{"station.t101", "station.t102", "station.t103", "station.p101",
                                                         "station.p102", "station.v101", "station.v102", "station.v103",
                                                         "station.v104"}};

std::shared_ptr<ex::PumpStationSymbol> symbol_of(gf::Window &window, std::string_view id) {
    std::shared_ptr<ex::PumpStationSymbol> symbol = std::dynamic_pointer_cast<ex::PumpStationSymbol>(window.find(id));
    require(symbol != nullptr, "the exhibit has " + std::string(id));
    return symbol;
}

bool overlap(gf::Rect first, gf::Rect second) noexcept {
    const bool across = first.x < second.x + second.width && second.x < first.x + first.width;
    const bool down = first.y < second.y + second.height && second.y < first.y + first.height;
    return across && down;
}

void test_labels_are_clear_of_the_pipes_and_say_each_word_once() {
    const std::unique_ptr<gf::Window> window = ex::make_pump_station_equipment();
    (*window).perform_layout();
    for (const std::string_view id : equipment_ids) {
        const std::shared_ptr<ex::PumpStationSymbol> symbol = symbol_of(*window, id);
        const gf::ControlAnatomy &anatomy = (*symbol).anatomy();
        const gf::PartGeometryBuffer published = (*symbol).published_parts();
        for (std::size_t part = 0U; part < anatomy.parts.size() && part < published.count; ++part) {
            if (anatomy.parts[part].name != "label")
                continue;
            const gf::Rect label = (*symbol).rectangle_to_window(published.geometry[part].drawn_bounds());
            for (std::size_t index = 0U;; ++index) {
                const std::shared_ptr<gf::Control> pipe = (*window).find("station.pipe." + std::to_string(index));
                if (pipe == nullptr) {
                    require(index > 0U, "the exhibit has pipes");
                    break;
                }
                const gf::Rect run = (*pipe).rectangle_to_window((*pipe).client_rectangle());
                require(!overlap(label, run), (*symbol).tag() + "'s label is clear of pipe " + std::to_string(index));
            }
        }
        std::istringstream words((*symbol).accessible_name.read());
        std::string word{};
        std::string before{};
        while (words >> word) {
            require(word != before, (*symbol).tag() + "'s name says \"" + word + "\" once");
            before = word;
        }
    }
}

// The pane follows the equipment, with no tick between.
void test_the_pane_leaves_a_state_with_the_equipment() {
    const std::unique_ptr<gf::Window> window = ex::make_pump_station_equipment();
    (*window).perform_layout();
    const std::shared_ptr<gf::Label> shown =
        std::dynamic_pointer_cast<gf::Label>((*window).find("station.selected.states"));
    require(shown != nullptr, "the pane shows the selected equipment's states");
    const std::shared_ptr<gf::Control> board = (*window).find("station.board");
    const gf::Rect bare = (*board).rectangle_to_window(gf::Rect{300.0, 40.0, 1.0, 1.0});
    const gf::Point empty_board{bare.x, bare.y};
    for (const std::string_view id : equipment_ids) {
        const std::shared_ptr<ex::PumpStationSymbol> symbol = symbol_of(*window, id);
        const gf::Rect face = (*symbol).rectangle_to_window((*symbol).client_rectangle());
        const gf::Point middle{face.x + face.width * 0.5, face.y + face.height * 0.5};
        static_cast<void>((*window).dispatch_pointer({gf::PointerAction::move, gf::PointerButton::none, middle}));
        if (!(*symbol).selected()) {
            static_cast<void>(
                (*window).dispatch_pointer({gf::PointerAction::down, gf::PointerButton::primary, middle}));
            static_cast<void>((*window).dispatch_pointer({gf::PointerAction::up, gf::PointerButton::primary, middle}));
        }
        require((*symbol).selected(), (*symbol).tag() + " is selected by a press");
        require(std::string((*shown).text.read()).find("hot") != std::string::npos,
                "the pane says hot while the pointer is over " + (*symbol).tag());
        static_cast<void>((*window).dispatch_pointer({gf::PointerAction::move, gf::PointerButton::none, empty_board}));
        require(std::string((*shown).text.read()).find("hot") == std::string::npos,
                "the pane drops hot when the pointer leaves " + (*symbol).tag());
    }
}

void test_the_pump_station_keeps_running(gf::OffscreenRaster &raster) {
    std::unique_ptr<gf::Window> window = ex::make_pump_station_equipment();
    {
        gf::OffscreenAttachment attached(raster, *window);
        (*window).perform_layout();
        draw(attached, "the exhibit");
        const std::shared_ptr<ex::ProcessTank> mix =
            std::dynamic_pointer_cast<ex::ProcessTank>((*window).find("station.t102"));
        gf::FrameTime now = gf::FrameClock::now();
        double last = (*mix).reading().temperature;
        std::size_t moved = 0U;
        for (std::size_t frame = 0U; frame < 10U; ++frame) {
            now += std::chrono::milliseconds(600);
            static_cast<void>((*window).poll_frame_schedule(now));
            (*window).perform_layout();
            draw(attached, "the running exhibit");
            const double temperature = (*mix).reading().temperature;
            moved += temperature != last ? 1U : 0U;
            last = temperature;
        }
        require(moved > 3U, "the heated tank's temperature moves tick after tick");
    }
    window.reset();
}

#if defined(_WIN32)
void turn_on_published_checking() {
    // std-rules: allow(putenv) the test sets the library's checking switch before anything reads it
    static_cast<void>(_putenv_s("GUI_FORMS_PUBLISHED_CHECKING", "1"));
}
#else
void turn_on_published_checking() {
    // std-rules: allow(setenv) the test sets the library's checking switch before anything reads it
    static_cast<void>(setenv("GUI_FORMS_PUBLISHED_CHECKING", "1", 1));
}
#endif

} // namespace

int main() {
    try {
        turn_on_published_checking();
        test_packages_need_the_program_types();
        test_declarations_file_matches_the_code();
        gf::ApplicationConfig config{};
        config.theme.base = gf::ThemeBase::windows_professional;
        config.theme.controls = ex::pump_station_control_anatomies();
        config.theme.effects = &ex::pump_station_effect_registry();
        config.theme.primitives = &ex::pump_station_primitive_registry();
        gf::ApplicationCreateResult created = gf::Application::create(std::move(config));
        require(static_cast<bool>(created), "cannot create the application");
        gf::OffscreenRasterCreateResult made = gf::OffscreenRaster::create();
        std::unique_ptr<gf::OffscreenRaster> raster = made.take_raster();
        require(raster != nullptr, "cannot make the off-screen raster");
        {
            Specimens specimens = make_specimens();
            test_roles_follow_the_scheme(*specimens.window);
            test_custom_states_select_rules(specimens);
            test_parts_painted_with_keys(*raster, specimens);
            test_style_values_out_of_range_refuse(*specimens.window);
            test_part_value_answers(specimens);
            test_liquid_stays_inside_the_shell(*raster, specimens);
        }
        test_exhibit_ticks_lay_out_nothing(*raster);
        test_labels_are_clear_of_the_pipes_and_say_each_word_once();
        test_the_pane_leaves_a_state_with_the_equipment();
        test_the_pump_station_keeps_running(*raster);
        raster.reset();
        static_cast<void>(gf::Application::shutdown());
        std::cout << "pocket_reference_pump_station_tests: all tests passed\n";
        return EXIT_SUCCESS;
    } catch (const std::exception &error) {
        std::cerr << "pocket_reference_pump_station_tests: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
