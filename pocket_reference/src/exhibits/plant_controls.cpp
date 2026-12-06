// SPDX-License-Identifier: MIT
#include "plant_controls.hpp"

#include "plant_effects.hpp"
#include "plant_model.hpp"

#include <gui_forms/control/product/resolved_product.hpp>
#include <gui_forms/dirty.hpp>
#include <gui_forms/engine/motion_clock/motion_clock.hpp>
#include <gui_forms/events/input_events/input_events.hpp>
#include <gui_forms/events/key_events/key_events.hpp>
#include <gui_forms/events/mouse_events/mouse_events.hpp>
#include <gui_forms/scheduler/types/scheduler_types.hpp>
#include <gui_forms/semantics/types/semantic_types.hpp>
#include <gui_forms/theme/part_painting/part_painting.hpp>
#include <gui_forms/theme/stock_anatomies/stock_anatomies.hpp>
#include <gui_forms/theme/types/theme_types.hpp>
#include <gui_forms/types/painter/painter.hpp>
#include <gui_forms/window/window.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <string>
#include <typeinfo>
#include <utility>
#include <vector>

#include <stxlib/optional.hpp>

namespace pocket_reference::exhibits {
namespace {

namespace gf = gui_forms;

// -- the anatomies ---------------------------------------------------------------
//
// Names are snake_case here, as PartDeclaration and CustomStateDeclaration
// hold them; a sheet writes them in kebab case (`process-tank`,
// `::part(setpoint-mark)`, `:state(high-level)`).

// The standard states the acting and selectable symbols show.
constexpr std::array<gf::AnatomyState, 7> symbol_states_declared{{
    gf::AnatomyState::normal,
    gf::AnatomyState::hot,
    gf::AnatomyState::focused,
    gf::AnatomyState::focus_visible,
    gf::AnatomyState::selected,
    gf::AnatomyState::enabled,
    gf::AnatomyState::disabled,
}};
// A pipe takes no focus and is never selected.
constexpr std::array<gf::AnatomyState, 4> pipe_states_declared{{
    gf::AnatomyState::normal,
    gf::AnatomyState::hot,
    gf::AnatomyState::enabled,
    gf::AnatomyState::disabled,
}};

constexpr std::array<gf::PartField<ProcessTank::Parts>, 8> tank_part_fields{{
    {.declaration = {.name = "region", .role = gf::PartRole::region, .composed_from = {}, .states = {}},
     .member = &ProcessTank::Parts::region},
    {.declaration = {.name = "shell", .role = gf::PartRole::face, .composed_from = {}, .states = {}},
     .member = &ProcessTank::Parts::shell},
    {.declaration = {.name = "liquid", .role = gf::PartRole::fill, .composed_from = {}, .states = {}},
     .member = &ProcessTank::Parts::liquid},
    {.declaration = {.name = "level_marks", .role = gf::PartRole::tick, .composed_from = {}, .states = {}},
     .member = &ProcessTank::Parts::level_marks},
    {.declaration = {.name = "setpoint_mark", .role = gf::PartRole::marker, .composed_from = {}, .states = {}},
     .member = &ProcessTank::Parts::setpoint_mark},
    {.declaration = {.name = "heater", .role = gf::PartRole::indicator, .composed_from = {}, .states = {}},
     .member = &ProcessTank::Parts::heater},
    {.declaration = {.name = "label", .role = gf::PartRole::label, .composed_from = {}, .states = {}},
     .member = &ProcessTank::Parts::label},
    {.declaration = {.name = "focus", .role = gf::PartRole::focus, .composed_from = {}, .states = {}},
     .member = &ProcessTank::Parts::focus},
}};
constexpr std::array<gf::PartDeclaration, 8> tank_parts = gf::part_declarations(tank_part_fields);
constexpr std::array<gf::CustomStateDeclaration, 3> tank_custom_states{{
    {.name = "high_level"},
    {.name = "low_level"},
    {.name = "heating"},
}};
constexpr gf::CustomStateIndex high_level_state{0U};
constexpr gf::CustomStateIndex low_level_state{1U};
constexpr gf::CustomStateIndex heating_state{2U};

constexpr gf::ControlAnatomy tank_anatomy_record{
    .control_id = "process_tank",
    .parts = tank_parts,
    .states = symbol_states_declared,
    .custom_states = tank_custom_states,
    .item_systems = {},
};

constexpr std::array<gf::PartField<PumpSymbol::Parts>, 7> pump_part_fields{{
    {.declaration = {.name = "region", .role = gf::PartRole::region, .composed_from = {}, .states = {}},
     .member = &PumpSymbol::Parts::region},
    {.declaration = {.name = "casing", .role = gf::PartRole::face, .composed_from = {}, .states = {}},
     .member = &PumpSymbol::Parts::casing},
    {.declaration = {.name = "ports", .role = gf::PartRole::divider, .composed_from = {}, .states = {}},
     .member = &PumpSymbol::Parts::ports},
    {.declaration = {.name = "impeller", .role = gf::PartRole::glyph, .composed_from = {}, .states = {}},
     .member = &PumpSymbol::Parts::impeller},
    {.declaration = {.name = "lamp", .role = gf::PartRole::indicator, .composed_from = {}, .states = {}},
     .member = &PumpSymbol::Parts::lamp},
    {.declaration = {.name = "label", .role = gf::PartRole::label, .composed_from = {}, .states = {}},
     .member = &PumpSymbol::Parts::label},
    {.declaration = {.name = "focus", .role = gf::PartRole::focus, .composed_from = {}, .states = {}},
     .member = &PumpSymbol::Parts::focus},
}};
constexpr std::array<gf::PartDeclaration, 7> pump_parts = gf::part_declarations(pump_part_fields);
constexpr std::array<gf::CustomStateDeclaration, 2> pump_custom_states{{
    {.name = "running"},
    {.name = "tripped"},
}};
constexpr gf::CustomStateIndex running_state{0U};
constexpr gf::CustomStateIndex tripped_state{1U};

constexpr gf::ControlAnatomy pump_anatomy_record{
    .control_id = "pump_symbol",
    .parts = pump_parts,
    .states = symbol_states_declared,
    .custom_states = pump_custom_states,
    .item_systems = {},
};

constexpr std::array<gf::PartField<ValveSymbol::Parts>, 6> valve_part_fields{{
    {.declaration = {.name = "region", .role = gf::PartRole::region, .composed_from = {}, .states = {}},
     .member = &ValveSymbol::Parts::region},
    {.declaration = {.name = "body", .role = gf::PartRole::face, .composed_from = {}, .states = {}},
     .member = &ValveSymbol::Parts::body},
    {.declaration = {.name = "stem", .role = gf::PartRole::divider, .composed_from = {}, .states = {}},
     .member = &ValveSymbol::Parts::stem},
    {.declaration = {.name = "actuator", .role = gf::PartRole::actuator, .composed_from = {}, .states = {}},
     .member = &ValveSymbol::Parts::actuator},
    {.declaration = {.name = "label", .role = gf::PartRole::label, .composed_from = {}, .states = {}},
     .member = &ValveSymbol::Parts::label},
    {.declaration = {.name = "focus", .role = gf::PartRole::focus, .composed_from = {}, .states = {}},
     .member = &ValveSymbol::Parts::focus},
}};
constexpr std::array<gf::PartDeclaration, 6> valve_parts = gf::part_declarations(valve_part_fields);
constexpr std::array<gf::CustomStateDeclaration, 1> valve_custom_states{{{.name = "open"}}};
constexpr gf::CustomStateIndex open_state{0U};

constexpr gf::ControlAnatomy valve_anatomy_record{
    .control_id = "valve_symbol",
    .parts = valve_parts,
    .states = symbol_states_declared,
    .custom_states = valve_custom_states,
    .item_systems = {},
};

constexpr std::array<gf::PartField<PipeRun::Parts>, 3> pipe_part_fields{{
    {.declaration = {.name = "region", .role = gf::PartRole::region, .composed_from = {}, .states = {}},
     .member = &PipeRun::Parts::region},
    {.declaration = {.name = "wall", .role = gf::PartRole::well, .composed_from = {}, .states = {}},
     .member = &PipeRun::Parts::wall},
    {.declaration = {.name = "bore", .role = gf::PartRole::fill, .composed_from = {}, .states = {}},
     .member = &PipeRun::Parts::bore},
}};
constexpr std::array<gf::PartDeclaration, 3> pipe_parts = gf::part_declarations(pipe_part_fields);
constexpr std::array<gf::CustomStateDeclaration, 1> pipe_custom_states{{{.name = "flowing"}}};
constexpr gf::CustomStateIndex flowing_state{0U};

constexpr gf::ControlAnatomy pipe_anatomy_record{
    .control_id = "pipe_run",
    .parts = pipe_parts,
    .states = pipe_states_declared,
    .custom_states = pipe_custom_states,
    .item_systems = {},
};

constexpr std::array<gf::ControlAnatomy, 4> plant_anatomies{{
    tank_anatomy_record,
    pump_anatomy_record,
    valve_anatomy_record,
    pipe_anatomy_record,
}};

std::vector<gf::ControlAnatomy> make_stock_and_plant() {
    const std::span<const gf::ControlAnatomy> stock = gf::stock_control_anatomies();
    std::vector<gf::ControlAnatomy> joined{};
    joined.reserve(stock.size() + plant_anatomies.size());
    joined.insert(joined.end(), stock.begin(), stock.end());
    joined.insert(joined.end(), plant_anatomies.begin(), plant_anatomies.end());
    return joined;
}

// -- the symbols' metrics, in logical units --------------------------------------

constexpr double label_height = 18.0;
constexpr double label_gap = 4.0;
// A tank: the margin either side of its shell, for the level marks on the
// left and the setpoint mark on the right; the marks' length; the shell's
// wall; the head's depth as a share of the shell's width.
constexpr double tank_margin = 12.0;
constexpr double mark_length = 8.0;
constexpr double mark_thickness = 1.5;
constexpr double setpoint_thickness = 3.0;
constexpr double tank_wall = 1.5;
constexpr double head_share = 0.18;
constexpr double heater_height = 8.0;
constexpr double heater_inset = 4.0;
// The intervals between level marks: every 25 %.
constexpr std::size_t level_intervals = 4U;
// A pump: the ports' length and thickness, the lamp's box and lens.
constexpr double port_length = 9.0;
constexpr double port_thickness = 3.0;
constexpr double lamp_box = 14.0;
constexpr double lamp_lens = 8.0;
// A valve: the body, the actuator and the stem.
constexpr double valve_body_width = 40.0;
constexpr double valve_body_height = 24.0;
constexpr double actuator_width = 22.0;
constexpr double actuator_height = 10.0;
constexpr double stem_thickness = 2.0;
// A pipe's wall around its bore.
constexpr double pipe_wall = 3.0;

gf::Rect inset(gf::Rect rect, double left, double top, double right, double bottom) noexcept {
    const gf::Rect inner{rect.x + left, rect.y + top, std::max(0.0, rect.width - left - right),
                         std::max(0.0, rect.height - top - bottom)};
    return inner;
}

gf::Rect united(gf::Rect first, gf::Rect second) noexcept {
    const double left = std::min(first.x, second.x);
    const double top = std::min(first.y, second.y);
    const double right = std::max(first.x + first.width, second.x + second.width);
    const double bottom = std::max(first.y + first.height, second.y + second.height);
    const gf::Rect joined{left, top, right - left, bottom - top};
    return joined;
}

// The states every part is drawn with: the control's, custom states
// included (a part's own PartGeometry::states holds only states its
// declaration lists, and these declare none).
void draw_with(gf::PartGeometry &part, gf::AnatomyStateSet shown) noexcept { part.drawn_states.set(shown); }

// The accessible name: the control's own, else its tag.
std::string spoken_name(const std::string &own, const std::string &tag) {
    if (own.empty())
        return tag;
    return own;
}

} // namespace

// -- PlantSymbol -----------------------------------------------------------------

PlantSymbol::PlantSymbol(gf::StableId stable_id, std::string tag)
    : gf::Control(std::move(stable_id)), tag_(std::move(tag)) {}

// The families as the four routines paint them, by part name.
gf::ControlVisualRole PlantSymbol::part_family(std::string_view part) const noexcept {
    if (part == "shell")
        return gf::ControlVisualRole::card;
    if (part == "liquid" || part == "bore")
        return gf::ControlVisualRole::progress;
    if (part == "heater")
        return gf::ControlVisualRole::notice;
    if (part == "lamp")
        return gf::ControlVisualRole::choice;
    if (part == "casing" || part == "impeller" || part == "body" || part == "actuator")
        return gf::ControlVisualRole::button;
    if (part == "wall")
        return gf::ControlVisualRole::editor;
    return gf::ControlVisualRole::panel;
}

gf::PartGeometryBuffer PlantSymbol::published_parts() const {
    gf::PartGeometryBuffer buffer{};
    buffer.count = std::min(anatomy().parts.size(), gf::maximum_control_parts);
    fill_part_geometry(std::span<gf::PartGeometry>(buffer.geometry.data(), buffer.count));
    return buffer;
}

void PlantSymbol::set_selected(bool selected) {
    if (selected_ == selected)
        return;
    selected_ = selected;
    invalidate_states();
    invalidate(gf::Dirty::semantics);
}

gf::AnatomyStateSet PlantSymbol::symbol_states() const {
    gf::AnatomyStateSet states = base_anatomy_states();
    if (selected_)
        states.insert(gf::AnatomyState::selected);
    return states;
}

gf::FontSpec PlantSymbol::label_font() noexcept {
    gf::FontSpec font{};
    font.role = gf::FontRole::control;
    font.size = 11.0;
    font.weight = 600;
    return font;
}

void PlantSymbol::paint_label(gf::Painter &painter, const gf::PartGeometry &geometry, std::string_view text) const {
    if (!geometry.present || text.empty())
        return;
    gf::PartPaint label{};
    label.role = gf::PartRole::label;
    label.family = gf::ControlVisualRole::panel;
    label.bounds = geometry.drawn_bounds();
    label.states = geometry.drawn_state_set();
    label.text = gf::lend_paint_text(text);
    label.font = effective_font(label_font());
    label.alignment = gf::PartTextAlignment::center;
    label.key.set(gf::PartKey{"label", {}, {}});
    gf::paint_part(painter, *this, label);
}

void PlantSymbol::paint_focus(gf::Painter &painter, const gf::PartGeometry &geometry) const {
    const gf::AnatomyStateSet states = geometry.drawn_state_set();
    if (!geometry.present || !states.contains(gf::AnatomyState::focus_visible))
        return;
    gf::PartPaint focus{};
    focus.role = gf::PartRole::focus;
    focus.family = gf::ControlVisualRole::panel;
    focus.bounds = geometry.drawn_bounds();
    focus.states = states;
    focus.key.set(gf::PartKey{"focus", {}, {}});
    gf::paint_part(painter, *this, focus);
}

void PlantSymbol::on_mouse_down(gf::MouseEventArgs &arguments) {
    gf::Control::on_mouse_down(arguments);
    if (arguments.handled || arguments.button != gf::PointerButton::primary || listener_ == nullptr)
        return;
    (*listener_).symbol_pressed(*this);
    arguments.handled = true;
}

void PlantSymbol::on_key_down(gf::KeyEventArgs &arguments) {
    gf::Control::on_key_down(arguments);
    if (arguments.handled || listener_ == nullptr || !enabled.read())
        return;
    const bool activates =
        arguments.physical_key == gf::PhysicalKey::space || arguments.physical_key == gf::PhysicalKey::enter;
    if (!activates || arguments.repeat)
        return;
    (*listener_).symbol_activated(*this);
    arguments.handled = true;
}

// -- ProcessTank -----------------------------------------------------------------

ProcessTank::ProcessTank(gf::StableId stable_id, std::string tag, bool heater)
    : PlantSymbol(std::move(stable_id), std::move(tag)), heater_(heater) {
    focusable = true;
    tab_stop = true;
    paint_declared_parts(typeid(ProcessTank));
    follow_framework_states(typeid(ProcessTank));
}

const gf::ControlAnatomy &ProcessTank::tank_anatomy() noexcept { return tank_anatomy_record; }
const gf::ControlAnatomy &ProcessTank::anatomy() const noexcept { return tank_anatomy_record; }

void ProcessTank::set_reading(const TankReading &reading) {
    if (reading == reading_)
        return;
    const bool level_moved = reading.level != reading_.level || reading.low_alarm != reading_.low_alarm ||
                             reading.high_alarm != reading_.high_alarm || reading.temperature != reading_.temperature;
    reading_ = reading;
    // The liquid's height, the setpoint mark and the label read the level;
    // a heater switching alone changes only the published states.
    if (level_moved)
        invalidate(gf::Dirty::paint | gf::Dirty::semantics);
    else
        invalidate_states();
}

gf::AnatomyStateSet ProcessTank::anatomy_states() const {
    gf::AnatomyStateSet states = symbol_states();
    if (reading_.high_alarm > 0.0 && reading_.level >= reading_.high_alarm)
        states.insert(high_level_state);
    if (reading_.level <= reading_.low_alarm)
        states.insert(low_level_state);
    if (heater_ && reading_.heating)
        states.insert(heating_state);
    return states;
}

void ProcessTank::arrange(gf::Rect final_bounds) {
    PlantSymbol::arrange(final_bounds);
    note_layout();
    const gf::Rect client = client_rectangle();
    Layout layout{};
    layout.client = client;
    layout.label = gf::Rect{client.x, client.y + client.height - label_height, client.width, label_height};
    layout.shell = inset(client, tank_margin, 0.0, tank_margin, label_height + label_gap);
    layout.head = std::floor(layout.shell.width * head_share);
    layout.vessel = inset(layout.shell, tank_wall, layout.head, tank_wall, tank_wall);
    layout.marks = gf::Rect{layout.shell.x - tank_margin + 2.0, layout.vessel.y, mark_length, layout.vessel.height};
    layout_ = layout;
}

double ProcessTank::level_y(double percent) const noexcept {
    const double fraction = std::clamp(percent, 0.0, 100.0) / 100.0;
    const double y = layout_.vessel.y + layout_.vessel.height * (1.0 - fraction);
    return y;
}

void ProcessTank::publish_part_geometry(std::span<gf::PartGeometry> geometry) const {
    const gf::AnatomyStateSet shown = anatomy_states();
    Parts record{};
    record.region = gf::PartGeometry::from_bounds(layout_.client);
    record.shell = gf::PartGeometry::from_bounds(layout_.shell);
    const double top = level_y(reading_.level);
    const gf::Rect vessel = layout_.vessel;
    record.liquid = gf::PartGeometry::from_bounds(gf::Rect{vessel.x, top, vessel.width, vessel.y + vessel.height - top});
    record.level_marks = gf::PartGeometry::from_bounds(
        gf::Rect{layout_.marks.x, layout_.marks.y - mark_thickness * 0.5, layout_.marks.width,
                 layout_.marks.height + mark_thickness});
    const double setpoint = level_y(reading_.high_alarm);
    record.setpoint_mark = gf::PartGeometry::from_bounds(gf::Rect{layout_.shell.x + layout_.shell.width + 2.0,
                                                                  setpoint - setpoint_thickness * 0.5, mark_length,
                                                                  setpoint_thickness});
    if (heater_)
        record.heater = gf::PartGeometry::from_bounds(gf::Rect{vessel.x + heater_inset,
                                                               vessel.y + vessel.height - heater_height - heater_inset,
                                                               std::max(0.0, vessel.width - heater_inset * 2.0),
                                                               heater_height});
    record.label = gf::PartGeometry::from_bounds(layout_.label);
    record.focus = gf::PartGeometry::from_bounds(layout_.client);
    draw_with(record.shell, shown);
    draw_with(record.liquid, shown);
    draw_with(record.level_marks, shown);
    draw_with(record.setpoint_mark, shown);
    draw_with(record.heater, shown);
    draw_with(record.label, shown);
    draw_with(record.focus, shown);
    gf::write_parts(anatomy(), tank_part_fields, record, geometry);
}

ProcessTank::Parts ProcessTank::parts() const {
    const gf::PartGeometryBuffer published = published_part_geometry();
    Parts record{};
    gf::read_parts(anatomy(), tank_part_fields, published.parts(), record);
    return record;
}

std::string ProcessTank::label_text() const {
    const std::string text = tag() + "  " + one_decimal(reading_.level) + " %";
    return text;
}

void ProcessTank::on_paint(gf::Painter &painter, gf::Rect local_damage) {
    static_cast<void>(local_damage);
    const Parts declared = parts();
    gf::PartPaint part{};

    part.role = gf::PartRole::face;
    part.family = gf::ControlVisualRole::card;
    part.bounds = declared.shell.drawn_bounds();
    part.states = declared.shell.drawn_state_set();
    part.corner_radius.set(layout_.head);
    part.key.set(gf::PartKey{"shell", {}, {}});
    gf::paint_part(painter, *this, part);

    if (declared.liquid.present) {
        gf::PartPaint liquid{};
        liquid.role = gf::PartRole::fill;
        liquid.family = gf::ControlVisualRole::progress;
        liquid.bounds = declared.liquid.drawn_bounds();
        liquid.states = declared.liquid.drawn_state_set();
        liquid.corner_radius.set(0.0);
        liquid.key.set(gf::PartKey{"liquid", {}, {}});
        gf::paint_part(painter, *this, liquid);
    }

    if (declared.heater.present) {
        gf::PartPaint heater{};
        heater.role = gf::PartRole::indicator;
        heater.family = gf::ControlVisualRole::notice;
        heater.bounds = declared.heater.drawn_bounds();
        heater.states = declared.heater.drawn_state_set();
        heater.corner_radius.set(heater_height * 0.5);
        heater.key.set(gf::PartKey{"heater", {}, {}});
        gf::paint_part(painter, *this, heater);
    }

    // The level marks: one piece a mark, keyed under the piece name "mark"
    // by its index, inside the part's extent.
    gf::PartPaint mark{};
    mark.role = gf::PartRole::tick;
    mark.family = gf::ControlVisualRole::panel;
    mark.states = declared.level_marks.drawn_state_set();
    const gf::Rect marks = declared.level_marks.drawn_bounds();
    for (std::size_t index = 0U; index <= level_intervals; ++index) {
        const double percent = 100.0 * static_cast<double>(index) / static_cast<double>(level_intervals);
        mark.bounds = gf::Rect{marks.x, level_y(percent) - mark_thickness * 0.5, marks.width, mark_thickness};
        mark.key.set(gf::PartKey{"level_marks", "mark", stxlib::Optional<std::size_t>::of(index)});
        gf::paint_part(painter, *this, mark);
    }

    gf::PartPaint setpoint{};
    setpoint.role = gf::PartRole::marker;
    setpoint.family = gf::ControlVisualRole::panel;
    setpoint.bounds = declared.setpoint_mark.drawn_bounds();
    setpoint.states = declared.setpoint_mark.drawn_state_set();
    setpoint.key.set(gf::PartKey{"setpoint_mark", {}, {}});
    gf::paint_part(painter, *this, setpoint);

    const std::string text = label_text();
    paint_label(painter, declared.label, text);
    paint_focus(painter, declared.focus);
}

gf::SemanticDescriptor ProcessTank::semantic_descriptor() const {
    gf::SemanticDescriptor descriptor{};
    descriptor.role = gf::SemanticRole::meter;
    descriptor.name = spoken_name(accessible_name.read(), tag());
    std::string value = one_decimal(reading_.level) + " %, " + one_decimal(reading_.temperature) + " °C";
    const gf::AnatomyStateSet states = anatomy_states();
    if (states.contains(high_level_state))
        value += ", high level";
    if (states.contains(low_level_state))
        value += ", low level";
    if (states.contains(heating_state))
        value += ", heating";
    descriptor.value = std::move(value);
    descriptor.numeric_value = stxlib::Optional<double>::of(reading_.level);
    descriptor.minimum_value = stxlib::Optional<double>::of(0.0);
    descriptor.maximum_value = stxlib::Optional<double>::of(100.0);
    descriptor.description = accessible_description.read();
    descriptor.exposed = true;
    return descriptor;
}

// -- PumpSymbol ------------------------------------------------------------------

PumpSymbol::PumpSymbol(gf::StableId stable_id, std::string tag) : PlantSymbol(std::move(stable_id), std::move(tag)) {
    focusable = true;
    tab_stop = true;
    paint_declared_parts(typeid(PumpSymbol));
    follow_framework_states(typeid(PumpSymbol));
}

const gf::ControlAnatomy &PumpSymbol::pump_anatomy() noexcept { return pump_anatomy_record; }
const gf::ControlAnatomy &PumpSymbol::anatomy() const noexcept { return pump_anatomy_record; }

void PumpSymbol::set_reading(const PumpReading &reading) {
    if (reading == reading_)
        return;
    const bool speed_moved = reading.speed != reading_.speed;
    reading_ = reading;
    // The label shows the speed; running and tripped are states (and the
    // lamp's effect follows them at the next paint).
    if (speed_moved)
        invalidate(gf::Dirty::paint | gf::Dirty::semantics);
    else {
        invalidate_states();
        invalidate(gf::Dirty::semantics);
    }
}

gf::AnatomyStateSet PumpSymbol::anatomy_states() const {
    gf::AnatomyStateSet states = symbol_states();
    if (reading_.running && !reading_.tripped)
        states.insert(running_state);
    if (reading_.tripped)
        states.insert(tripped_state);
    return states;
}

void PumpSymbol::arrange(gf::Rect final_bounds) {
    PlantSymbol::arrange(final_bounds);
    note_layout();
    const gf::Rect client = client_rectangle();
    Layout layout{};
    layout.client = client;
    layout.label = gf::Rect{client.x, client.y + client.height - label_height, client.width, label_height};
    const double room = std::max(0.0, client.height - label_height - label_gap - 6.0);
    const double diameter = std::floor(std::max(0.0, std::min(client.width - port_length * 2.0, room)));
    const double centre_x = client.x + client.width * 0.5;
    const double centre_y = client.y + 6.0 + diameter * 0.5;
    layout.casing = gf::Rect{centre_x - diameter * 0.5, centre_y - diameter * 0.5, diameter, diameter};
    layout.inlet = gf::Rect{layout.casing.x - port_length, centre_y - port_thickness * 0.5, port_length + 1.0,
                            port_thickness};
    layout.outlet = gf::Rect{layout.casing.x + diameter - 1.0, centre_y - port_thickness * 0.5, port_length + 1.0,
                             port_thickness};
    layout.impeller = gf::Rect{centre_x - diameter * 0.25, centre_y - diameter * 0.25, diameter * 0.5, diameter * 0.5};
    layout.lamp = gf::Rect{layout.casing.x + diameter - lamp_box * 0.6, client.y, lamp_box, lamp_box};
    layout.lens = gf::Rect{layout.lamp.x + (lamp_box - lamp_lens) * 0.5, layout.lamp.y + (lamp_box - lamp_lens) * 0.5,
                           lamp_lens, lamp_lens};
    layout_ = layout;
}

void PumpSymbol::publish_part_geometry(std::span<gf::PartGeometry> geometry) const {
    const gf::AnatomyStateSet shown = anatomy_states();
    Parts record{};
    record.region = gf::PartGeometry::from_bounds(layout_.client);
    record.casing = gf::PartGeometry::from_bounds(layout_.casing);
    record.ports = gf::PartGeometry::from_bounds(united(layout_.inlet, layout_.outlet));
    record.impeller = gf::PartGeometry::from_bounds(layout_.impeller);
    // The lamp is published as its box, where the beacon draws; the routine
    // draws the lens inside it.
    record.lamp = gf::PartGeometry::from_bounds(layout_.lamp);
    record.lamp.drawn.set(layout_.lens);
    record.label = gf::PartGeometry::from_bounds(layout_.label);
    record.focus = gf::PartGeometry::from_bounds(layout_.client);
    draw_with(record.casing, shown);
    draw_with(record.ports, shown);
    draw_with(record.impeller, shown);
    draw_with(record.lamp, shown);
    draw_with(record.label, shown);
    draw_with(record.focus, shown);
    gf::write_parts(anatomy(), pump_part_fields, record, geometry);
}

PumpSymbol::Parts PumpSymbol::parts() const {
    const gf::PartGeometryBuffer published = published_part_geometry();
    Parts record{};
    gf::read_parts(anatomy(), pump_part_fields, published.parts(), record);
    return record;
}

std::string PumpSymbol::label_text() const {
    std::string state = "STOP";
    if (reading_.tripped)
        state = "TRIP";
    else if (reading_.running)
        state = std::to_string(static_cast<int>(std::lround(reading_.speed))) + " %";
    const std::string text = tag() + "  " + state;
    return text;
}

gf::PartPaint PumpSymbol::lamp_part(const gf::PartGeometry &lamp) const {
    gf::PartPaint part{};
    part.role = gf::PartRole::indicator;
    part.family = gf::ControlVisualRole::choice;
    part.bounds = lamp.drawn_bounds();
    part.states = lamp.drawn_state_set();
    part.corner_radius.set(lamp_lens * 0.5);
    part.key.set(gf::PartKey{"lamp", {}, {}});
    return part;
}

void PumpSymbol::sync_effect(const gf::PartPaint &lamp) {
    // The theme's declarations for the lamp in its present states. A pump
    // in no window has none; its next paint asks again.
    std::string_view theme_name{};
    bool theme_effect = false;
    gf::EffectColours colours{};
    if (window() != nullptr) {
        const gf::ThemeEngine::PartPlan plan = gf::product::part_plan(*this, lamp);
        theme_effect = plan.resolution.effect_declared && !plan.resolution.effect.empty();
        theme_name = plan.resolution.effect;
        const gf::EffectColourDeclaration *const primary = plan.resolution.effect_primary.value();
        const gf::EffectColourDeclaration *const secondary = plan.resolution.effect_secondary.value();
        const gf::ControlVisualContext context = gf::part_visual_context(*this, lamp.states);
        if (primary != nullptr)
            colours.primary = context.high_contrast ? gf::high_contrast_colour((*primary).origin, gf::ColourPosition::fill,
                                                                                context.surface, context.selected)
                                                    : (*primary).colour;
        if (secondary != nullptr)
            colours.secondary = context.high_contrast
                                    ? gf::high_contrast_colour((*secondary).origin, gf::ColourPosition::fill,
                                                               context.surface, context.selected)
                                    : (*secondary).colour;
    }
    const gf::EffectSelectionSource source = theme_effect ? gf::EffectSelectionSource::theme : gf::EffectSelectionSource::none;
    const std::string_view asked = theme_effect ? theme_name : std::string_view{};
    const gf::Rect box = layout_.lamp;
    const gf::EffectEntry *entry = nullptr;
    const gf::EffectSelectionOutcome outcome =
        gf::check_effect_selection(plant_effect_registry(), asked, source, gf::EffectView<PumpSymbol>::parent_name,
                                   gf::Size{box.width, box.height}, surface_scale(), entry);
    const bool changed = outcome != selection_.outcome || source != selection_.source || asked != selection_.name;
    if (changed) {
        selection_.name = std::string(asked);
        selection_.source = source;
        selection_.outcome = outcome;
        if (outcome != gf::EffectSelectionOutcome::selected && outcome != gf::EffectSelectionOutcome::none)
            gf::note_effect_refused(selection_);
    }
    if (entry == nullptr) {
        effect_.detach();
    } else if (effect_.entry() != entry) {
        effect_.attach(*entry, gf::effect_default_seed(stable_id().value(), (*(*entry).declaration).name),
                       gf::FrameClock::now());
    }
    effect_colours_ = colours;
    effect_.set_colours(effect_colours_);
}

bool PumpSymbol::effect_moves() const noexcept {
    if (window() == nullptr || effect_.entry() == nullptr)
        return false;
    const gf::PresentationSettings settings = surface_presentation();
    const bool moves = !settings.reduced_motion && settings.ambient_motion;
    return moves;
}

void PumpSymbol::update_ambient(bool painting) {
    if (window() == nullptr)
        return;
    gf::MotionClock &clock = (*window()).motion_clock();
    if (!effect_moves()) {
        clock.withdraw_control_ambient(*this);
        return;
    }
    if (!painting && !clock.control_ambient(*this))
        return;
    const double rate = (*(*effect_.entry()).declaration).frames_per_second;
    const gf::FrameInterval interval =
        std::chrono::ceil<gf::FrameInterval>(std::chrono::duration<double>(1.0 / rate));
    const bool started = clock.enlist_control_ambient(*this, interval);
    if (!started)
        return;
    // Motion starts or resumes: the ring's time restarts, with no catch-up.
    effect_.rebase(clock.now());
    effect_paints_seen_ = ~std::uint64_t{0};
}

bool PumpSymbol::on_ambient_frame(gf::FrameTime now) {
    if (!effect_moves()) {
        // Motion was reduced or turned off while the ring ran: one more
        // paint draws the still pose, and the clock drops the pump.
        invalidate(layout_.lamp);
        return false;
    }
    if (effect_paints_ == effect_paints_seen_)
        return false;
    effect_paints_seen_ = effect_paints_;
    static_cast<void>(effect_.advance(now));
    invalidate(layout_.lamp);
    return true;
}

void PumpSymbol::on_detached_from_window() noexcept {
    if (window() != nullptr)
        (*window()).motion_clock().withdraw_control_ambient(*this);
    PlantSymbol::on_detached_from_window();
}

void PumpSymbol::on_paint(gf::Painter &painter, gf::Rect local_damage) {
    static_cast<void>(local_damage);
    const Parts declared = parts();

    // The ports first, under the casing: one piece each, keyed "inlet" and
    // "outlet" inside the part's extent.
    gf::PartPaint port{};
    port.role = gf::PartRole::divider;
    port.family = gf::ControlVisualRole::panel;
    port.states = declared.ports.drawn_state_set();
    port.bounds = layout_.inlet;
    port.key.set(gf::PartKey{"ports", "inlet", {}});
    gf::paint_part(painter, *this, port);
    port.bounds = layout_.outlet;
    port.key.set(gf::PartKey{"ports", "outlet", {}});
    gf::paint_part(painter, *this, port);

    gf::PartPaint casing{};
    casing.role = gf::PartRole::face;
    casing.family = gf::ControlVisualRole::button;
    casing.bounds = declared.casing.drawn_bounds();
    casing.states = declared.casing.drawn_state_set();
    casing.corner_radius.set(casing.bounds.width * 0.5);
    casing.key.set(gf::PartKey{"casing", {}, {}});
    gf::paint_part(painter, *this, casing);

    gf::PartPaint impeller{};
    impeller.role = gf::PartRole::glyph;
    impeller.family = gf::ControlVisualRole::button;
    impeller.mark = gf::PartMark::arrow_right;
    impeller.bounds = declared.impeller.drawn_bounds();
    impeller.states = declared.impeller.drawn_state_set();
    impeller.key.set(gf::PartKey{"impeller", {}, {}});
    gf::paint_part(painter, *this, impeller);

    const gf::PartPaint lamp = lamp_part(declared.lamp);
    sync_effect(lamp);
    gf::paint_part(painter, *this, lamp);
    if (effect_.entry() != nullptr) {
        // A paint after the clock dropped the ring (the pump was hidden)
        // enlists it again.
        effect_paints_ = effect_paints_ + 1U;
        update_ambient(true);
        gf::EffectView<PumpSymbol> view{};
        const gf::Rect box = declared.lamp.bounds;
        view.lamp = gf::Size{box.width, box.height};
        const bool suppressed = (*window()).motion_clock().ambient_suppressed();
        const bool still = !effect_moves() || suppressed;
        effect_.paint(painter, box, surface_scale(), still, view);
    } else if (window() != nullptr) {
        (*window()).motion_clock().withdraw_control_ambient(*this);
    }

    const std::string text = label_text();
    paint_label(painter, declared.label, text);
    paint_focus(painter, declared.focus);
}

gf::SemanticDescriptor PumpSymbol::semantic_descriptor() const {
    gf::SemanticDescriptor descriptor{};
    descriptor.role = gf::SemanticRole::toggle_switch;
    descriptor.name = spoken_name(accessible_name.read(), tag());
    if (reading_.tripped)
        descriptor.value = "tripped";
    else if (reading_.running)
        descriptor.value = "running at " + std::to_string(static_cast<int>(std::lround(reading_.speed))) + " %";
    else
        descriptor.value = "stopped";
    descriptor.description = accessible_description.read();
    if (reading_.running && !reading_.tripped)
        descriptor.states = descriptor.states | gf::SemanticState::checked;
    descriptor.actions.push_back(gf::SemanticAction::press);
    descriptor.exposed = true;
    return descriptor;
}

// -- ValveSymbol -----------------------------------------------------------------

ValveSymbol::ValveSymbol(gf::StableId stable_id, std::string tag) : PlantSymbol(std::move(stable_id), std::move(tag)) {
    focusable = true;
    tab_stop = true;
    paint_declared_parts(typeid(ValveSymbol));
    follow_framework_states(typeid(ValveSymbol));
}

const gf::ControlAnatomy &ValveSymbol::valve_anatomy() noexcept { return valve_anatomy_record; }
const gf::ControlAnatomy &ValveSymbol::anatomy() const noexcept { return valve_anatomy_record; }

void ValveSymbol::set_open(bool open) {
    if (open_ == open)
        return;
    open_ = open;
    invalidate_states();
    invalidate(gf::Dirty::semantics);
}

gf::AnatomyStateSet ValveSymbol::anatomy_states() const {
    gf::AnatomyStateSet states = symbol_states();
    if (open_)
        states.insert(open_state);
    return states;
}

void ValveSymbol::arrange(gf::Rect final_bounds) {
    PlantSymbol::arrange(final_bounds);
    note_layout();
    const gf::Rect client = client_rectangle();
    Layout layout{};
    layout.client = client;
    layout.label = gf::Rect{client.x, client.y + client.height - label_height, client.width, label_height};
    const double centre_x = client.x + client.width * 0.5;
    layout.actuator = gf::Rect{centre_x - actuator_width * 0.5, client.y + 2.0, actuator_width, actuator_height};
    const double body_top = layout.actuator.y + actuator_height + 10.0;
    layout.body = gf::Rect{centre_x - valve_body_width * 0.5, body_top, valve_body_width, valve_body_height};
    const double stem_top = layout.actuator.y + actuator_height;
    layout.stem = gf::Rect{centre_x - stem_thickness * 0.5, stem_top, stem_thickness,
                           body_top + valve_body_height * 0.5 - stem_top};
    layout_ = layout;
}

void ValveSymbol::publish_part_geometry(std::span<gf::PartGeometry> geometry) const {
    const gf::AnatomyStateSet shown = anatomy_states();
    Parts record{};
    record.region = gf::PartGeometry::from_bounds(layout_.client);
    record.body = gf::PartGeometry::from_bounds(layout_.body);
    record.stem = gf::PartGeometry::from_bounds(layout_.stem);
    record.actuator = gf::PartGeometry::from_bounds(layout_.actuator);
    record.label = gf::PartGeometry::from_bounds(layout_.label);
    record.focus = gf::PartGeometry::from_bounds(layout_.client);
    draw_with(record.body, shown);
    draw_with(record.stem, shown);
    draw_with(record.actuator, shown);
    draw_with(record.label, shown);
    draw_with(record.focus, shown);
    gf::write_parts(anatomy(), valve_part_fields, record, geometry);
}

ValveSymbol::Parts ValveSymbol::parts() const {
    const gf::PartGeometryBuffer published = published_part_geometry();
    Parts record{};
    gf::read_parts(anatomy(), valve_part_fields, published.parts(), record);
    return record;
}

void ValveSymbol::on_paint(gf::Painter &painter, gf::Rect local_damage) {
    static_cast<void>(local_damage);
    const Parts declared = parts();

    gf::PartPaint stem{};
    stem.role = gf::PartRole::divider;
    stem.family = gf::ControlVisualRole::panel;
    stem.bounds = declared.stem.drawn_bounds();
    stem.states = declared.stem.drawn_state_set();
    stem.key.set(gf::PartKey{"stem", {}, {}});
    gf::paint_part(painter, *this, stem);

    // The body: two pointed faces meeting at their tips, the drafting
    // symbol of a valve; one piece each, keyed "inlet" and "outlet".
    const gf::Rect body = declared.body.drawn_bounds();
    const double half = body.width * 0.5;
    gf::PartPaint face{};
    face.role = gf::PartRole::face;
    face.family = gf::ControlVisualRole::button;
    face.states = declared.body.drawn_state_set();
    face.bounds = gf::Rect{body.x, body.y, half, body.height};
    face.point.set(half);
    face.key.set(gf::PartKey{"body", "inlet", {}});
    gf::paint_part(painter, *this, face);
    face.bounds = gf::Rect{body.x + half, body.y, half, body.height};
    face.point_leading = true;
    face.key.set(gf::PartKey{"body", "outlet", {}});
    gf::paint_part(painter, *this, face);

    gf::PartPaint actuator{};
    actuator.role = gf::PartRole::actuator;
    actuator.family = gf::ControlVisualRole::button;
    actuator.bounds = declared.actuator.drawn_bounds();
    actuator.states = declared.actuator.drawn_state_set();
    actuator.corner_radius.set(2.0);
    actuator.key.set(gf::PartKey{"actuator", {}, {}});
    gf::paint_part(painter, *this, actuator);

    const std::string text = tag() + (open_ ? "  OPEN" : "  SHUT");
    paint_label(painter, declared.label, text);
    paint_focus(painter, declared.focus);
}

gf::SemanticDescriptor ValveSymbol::semantic_descriptor() const {
    gf::SemanticDescriptor descriptor{};
    descriptor.role = gf::SemanticRole::toggle_switch;
    descriptor.name = spoken_name(accessible_name.read(), tag());
    descriptor.value = open_ ? "open" : "closed";
    descriptor.description = accessible_description.read();
    if (open_)
        descriptor.states = descriptor.states | gf::SemanticState::checked;
    descriptor.actions.push_back(gf::SemanticAction::press);
    descriptor.exposed = true;
    return descriptor;
}

// -- PipeRun ---------------------------------------------------------------------

PipeRun::PipeRun(gf::StableId stable_id) : PlantSymbol(std::move(stable_id), std::string{}) {
    paint_declared_parts(typeid(PipeRun));
    follow_framework_states(typeid(PipeRun));
}

const gf::ControlAnatomy &PipeRun::pipe_anatomy() noexcept { return pipe_anatomy_record; }
const gf::ControlAnatomy &PipeRun::anatomy() const noexcept { return pipe_anatomy_record; }

void PipeRun::set_flowing(bool flowing) {
    if (flowing_ == flowing)
        return;
    flowing_ = flowing;
    invalidate_states();
}

gf::AnatomyStateSet PipeRun::anatomy_states() const {
    gf::AnatomyStateSet states = base_anatomy_states();
    // A pipe takes no focus; nothing of focus is published for it.
    states.erase(gf::AnatomyState::focused);
    states.erase(gf::AnatomyState::focus_visible);
    if (flowing_)
        states.insert(flowing_state);
    return states;
}

// The pointer reaches the board beneath a pipe.
bool PipeRun::hit_test_local(gf::Point local_point) const {
    static_cast<void>(local_point);
    return false;
}

void PipeRun::arrange(gf::Rect final_bounds) {
    PlantSymbol::arrange(final_bounds);
    note_layout();
    const gf::Rect client = client_rectangle();
    wall_ = client;
    const bool horizontal = client.width >= client.height;
    bore_ = horizontal ? inset(client, 0.0, pipe_wall, 0.0, pipe_wall) : inset(client, pipe_wall, 0.0, pipe_wall, 0.0);
}

void PipeRun::publish_part_geometry(std::span<gf::PartGeometry> geometry) const {
    const gf::AnatomyStateSet shown = anatomy_states();
    Parts record{};
    record.region = gf::PartGeometry::from_bounds(wall_);
    record.wall = gf::PartGeometry::from_bounds(wall_);
    record.bore = gf::PartGeometry::from_bounds(bore_);
    draw_with(record.wall, shown);
    draw_with(record.bore, shown);
    gf::write_parts(anatomy(), pipe_part_fields, record, geometry);
}

PipeRun::Parts PipeRun::parts() const {
    const gf::PartGeometryBuffer published = published_part_geometry();
    Parts record{};
    gf::read_parts(anatomy(), pipe_part_fields, published.parts(), record);
    return record;
}

void PipeRun::on_paint(gf::Painter &painter, gf::Rect local_damage) {
    static_cast<void>(local_damage);
    const Parts declared = parts();
    gf::PartPaint wall{};
    wall.role = gf::PartRole::well;
    wall.family = gf::ControlVisualRole::editor;
    wall.bounds = declared.wall.drawn_bounds();
    wall.states = declared.wall.drawn_state_set();
    wall.corner_radius.set(0.0);
    wall.key.set(gf::PartKey{"wall", {}, {}});
    gf::paint_part(painter, *this, wall);
    gf::PartPaint bore{};
    bore.role = gf::PartRole::fill;
    bore.family = gf::ControlVisualRole::progress;
    bore.bounds = declared.bore.drawn_bounds();
    bore.states = declared.bore.drawn_state_set();
    bore.corner_radius.set(0.0);
    bore.key.set(gf::PartKey{"bore", {}, {}});
    gf::paint_part(painter, *this, bore);
}

gf::SemanticDescriptor PipeRun::semantic_descriptor() const {
    gf::SemanticDescriptor descriptor{};
    // A pipe is drawing, not a control: hidden from assistive technology,
    // whose reader hears the flows from the equipment either side.
    descriptor.role = gf::SemanticRole::image;
    descriptor.name = accessible_name.read();
    descriptor.value = flowing_ ? "flowing" : "still";
    descriptor.exposed = false;
    return descriptor;
}

// -- the lists -------------------------------------------------------------------

std::span<const gf::ControlAnatomy> plant_control_anatomies() noexcept { return plant_anatomies; }

std::span<const gf::ControlAnatomy> stock_and_plant_anatomies() {
    static const std::vector<gf::ControlAnatomy> joined = make_stock_and_plant();
    return std::span<const gf::ControlAnatomy>(joined.data(), joined.size());
}

} // namespace pocket_reference::exhibits
