// SPDX-License-Identifier: MIT
#include "pump_station_controls.hpp"

#include "pump_station_effects.hpp"
#include "pump_station_model.hpp"

#include <gui_forms/control/product/resolved_product.hpp>
#include <gui_forms/dirty.hpp>
#include <gui_forms/engine/part_generator/part_generator.hpp>
#include <gui_forms/types/paint_path/paint_path.hpp>
#include <gui_forms/engine/motion_clock/motion_clock.hpp>
#include <gui_forms/events/input_events/input_events.hpp>
#include <gui_forms/events/key_events/key_events.hpp>
#include <gui_forms/events/mouse_events/mouse_events.hpp>
#include <gui_forms/scheduler/types/scheduler_types.hpp>
#include <gui_forms/semantics/types/semantic_types.hpp>
#include <gui_forms/engine/part_painting/part_painting.hpp>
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

constexpr std::array<gf::PartField<ProcessTank::Parts>, 9> tank_part_fields{{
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
    {.declaration = {.name = "selection_focus", .role = gf::PartRole::focus, .composed_from = {}, .states = {}},
     .member = &ProcessTank::Parts::selection_focus},
}};
constexpr std::array<gf::PartDeclaration, 9> tank_parts = gf::part_declarations(tank_part_fields);
constexpr std::array<gf::CustomStateDeclaration, 3> tank_custom_states{{
    {.name = "high_level"},
    {.name = "low_level"},
    {.name = "heating"},
}};
constexpr gf::CustomStateIndex high_level_state{0U};
constexpr gf::CustomStateIndex low_level_state{1U};
constexpr gf::CustomStateIndex heating_state{2U};

// The style properties each type registers (theme extension): typed
// custom properties a sheet sets, read here through product::part_value.
// A sheet writes them with their `--`; a definition is checked against the
// kind and range when the package compiles.
constexpr std::array<std::string_view, 3> head_shapes{{"flat", "dished", "cone"}};
constexpr std::uint32_t flat_head = 0U;
constexpr std::uint32_t dished_head = 1U;
constexpr std::uint32_t cone_head = 2U;
// A flat head's corners, in logical units.
constexpr double flat_head_radius = 2.0;
constexpr double initial_wall = 1.5;
constexpr double initial_level_marks = 4.0;
constexpr gf::Color initial_liquid = gf::Color::rgba(127, 176, 220);
constexpr std::array<gf::StylePropertyDeclaration, 4> tank_style_properties{{
    // The shell's wall: the liquid stands inside it, so the liquid's
    // rectangle follows it, an arrangement (defined only by rules naming no
    // state).
    {.name = "--wall-thickness", .part = "shell", .kind = gf::StylePropertyKind::length, .minimum = 0.5,
     .maximum = 8.0, .initial_number = initial_wall, .use = gf::StylePropertyUse::arrangement},
    // The intervals between level marks: 4 marks every 25 %.
    {.name = "--level-marks", .part = "level_marks", .kind = gf::StylePropertyKind::integer, .minimum = 0.0,
     .maximum = 10.0, .initial_number = initial_level_marks},
    {.name = "--head-shape", .part = "shell", .kind = gf::StylePropertyKind::choice, .choices = head_shapes,
     .initial_choice = dished_head},
    // The liquid's colour, the liquid primitive's input; a transition may
    // drive it.
    {.name = "--liquid-colour", .part = "liquid", .kind = gf::StylePropertyKind::colour,
     .initial_colour = initial_liquid, .animatable = true},
}};

// Two drafting conventions for a symbol's outline: ISO 10628 (a pump's
// plain casing; a valve's two triangles) and ISA 5.1 as process drawings
// commonly draw it (a pump's tangential discharge nozzle; a ball in the
// valve's body).
constexpr std::array<std::string_view, 2> symbol_standards{{"iso", "isa"}};
constexpr std::uint32_t iso_standard = 0U;
constexpr std::uint32_t isa_standard = 1U;
constexpr double initial_line_weight = 1.0;
constexpr std::array<gf::StylePropertyDeclaration, 2> pump_style_properties{{
    {.name = "--symbol-standard", .part = "", .kind = gf::StylePropertyKind::choice, .choices = symbol_standards,
     .initial_choice = iso_standard},
    // The ports' weight: their thickness is twice it.
    {.name = "--line-weight", .part = "ports", .kind = gf::StylePropertyKind::length, .minimum = 0.5, .maximum = 4.0,
     .initial_number = initial_line_weight},
}};
constexpr std::array<gf::StylePropertyDeclaration, 2> valve_style_properties{{
    {.name = "--symbol-standard", .part = "", .kind = gf::StylePropertyKind::choice, .choices = symbol_standards,
     .initial_choice = iso_standard},
    // The stem's weight: its thickness is twice it.
    {.name = "--line-weight", .part = "stem", .kind = gf::StylePropertyKind::length, .minimum = 0.5, .maximum = 4.0,
     .initial_number = initial_line_weight},
}};

constexpr gf::ControlAnatomy tank_anatomy_record{
    .control_id = "process_tank",
    .parts = tank_parts,
    .states = symbol_states_declared,
    .custom_states = tank_custom_states,
    .item_systems = {},
    .style_properties = tank_style_properties,
};

constexpr std::array<gf::PartField<PumpSymbol::Parts>, 8> pump_part_fields{{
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
    {.declaration = {.name = "selection_focus", .role = gf::PartRole::focus, .composed_from = {}, .states = {}},
     .member = &PumpSymbol::Parts::selection_focus},
}};
constexpr std::array<gf::PartDeclaration, 8> pump_parts = gf::part_declarations(pump_part_fields);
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
    .style_properties = pump_style_properties,
};

constexpr std::array<gf::PartField<ValveSymbol::Parts>, 7> valve_part_fields{{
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
    {.declaration = {.name = "selection_focus", .role = gf::PartRole::focus, .composed_from = {}, .states = {}},
     .member = &ValveSymbol::Parts::selection_focus},
}};
constexpr std::array<gf::PartDeclaration, 7> valve_parts = gf::part_declarations(valve_part_fields);
constexpr std::array<gf::CustomStateDeclaration, 1> valve_custom_states{{{.name = "valve_open"}}};
constexpr gf::CustomStateIndex open_state{0U};

constexpr gf::ControlAnatomy valve_anatomy_record{
    .control_id = "valve_symbol",
    .parts = valve_parts,
    .states = symbol_states_declared,
    .custom_states = valve_custom_states,
    .item_systems = {},
    .style_properties = valve_style_properties,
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

constexpr std::array<gf::ControlAnatomy, 4> pump_station_anatomies{{
    tank_anatomy_record,
    pump_anatomy_record,
    valve_anatomy_record,
    pipe_anatomy_record,
}};

std::vector<gf::ControlAnatomy> make_stock_and_pump_station() {
    const std::span<const gf::ControlAnatomy> stock = gf::stock_control_anatomies();
    std::vector<gf::ControlAnatomy> joined{};
    joined.reserve(stock.size() + pump_station_anatomies.size());
    joined.insert(joined.end(), stock.begin(), stock.end());
    joined.insert(joined.end(), pump_station_anatomies.begin(), pump_station_anatomies.end());
    return joined;
}

// -- the symbols' metrics, in logical units --------------------------------------

constexpr double label_height = 18.0;
constexpr double label_gap = 4.0;
// How far past a face the selection outline reaches: the packages' widths
// and offsets sum to it (2 + 2 by day, 1 + 3 by night).
constexpr double selection_reach = 4.0;
// A tank: the margin either side of its shell, for the level marks on the
// left and the setpoint mark on the right; the marks' length; the shell's
// wall; the head's depth as a share of the shell's width.
constexpr double tank_margin = 12.0;
// The tank's label stands over the shell, right of its middle: a drawing
// brings the inlet and outlet pipes to the middle of the head and of the
// foot. `nozzle_clearance` is what the label leaves them, measured from the
// middle; `label_overhang` how far the label may run past the shell's
// margin; `tank_foot` the room under the shell, its selection outline's
// reach and as much again.
constexpr double nozzle_clearance = 10.0;
constexpr double label_overhang = 24.0;
constexpr double tank_foot = selection_reach * 2.0;
constexpr double mark_length = 8.0;
constexpr double mark_thickness = 1.5;
constexpr double setpoint_thickness = 3.0;
constexpr double head_share = 0.18;
constexpr double heater_height = 8.0;
constexpr double heater_inset = 4.0;
// A pump: the ports' length and thickness, the lamp's box and lens.
constexpr double port_length = 9.0;
constexpr double lamp_box = 14.0;
constexpr double lamp_lens = 8.0;
// A valve: the body, the actuator and the stem.
constexpr double valve_body_width = 40.0;
constexpr double valve_body_height = 24.0;
constexpr double actuator_width = 22.0;
constexpr double actuator_height = 10.0;
// The stem's and the ports' extent across: the widest line weight's.
constexpr double widest_line = 8.0;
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

// A style property's resolved value, or `fallback` (its declaration's
// initial value) while the control is in no window and has no theme to
// resolve it in.
double style_number(const gf::Control &control, std::string_view part, std::string_view name, double fallback) {
    if (control.attached_window() == nullptr)
        return fallback;
    const gf::StyleValue value = gf::product::part_value(control, part, name);
    return value.number;
}

std::uint32_t style_choice(const gf::Control &control, std::string_view part, std::string_view name,
                           std::uint32_t fallback) {
    if (control.attached_window() == nullptr)
        return fallback;
    const gf::StyleValue value = gf::product::part_value(control, part, name);
    return value.choice;
}

gf::Color style_colour(const gf::Control &control, std::string_view part, std::string_view name, gf::Color fallback) {
    if (control.attached_window() == nullptr)
        return fallback;
    const gf::StyleValue value = gf::product::part_value(control, part, name);
    return value.colour;
}

// The accessible name: the control's own, else its tag.
std::string spoken_name(const std::string &own, const std::string &tag) {
    if (own.empty())
        return tag;
    return own;
}

} // namespace

// -- PumpStationSymbol -----------------------------------------------------------------

PumpStationSymbol::PumpStationSymbol(gf::StableId stable_id, std::string tag)
    : gf::Control(std::move(stable_id)), tag_(std::move(tag)) {}

// The families as the four routines paint them, by part name.
gf::ControlVisualRole PumpStationSymbol::part_family(std::string_view part) const noexcept {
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

gf::PartGeometryBuffer PumpStationSymbol::published_parts() const {
    gf::PartGeometryBuffer buffer{};
    buffer.count = std::min(anatomy().parts.size(), gf::maximum_control_parts);
    fill_part_geometry(std::span<gf::PartGeometry>(buffer.geometry.data(), buffer.count));
    return buffer;
}

void PumpStationSymbol::set_selected(bool selected) {
    if (selected_ == selected)
        return;
    selected_ = selected;
    invalidate_states();
    invalidate(gf::Dirty::semantics);
}

gf::AnatomyStateSet PumpStationSymbol::symbol_states() const {
    gf::AnatomyStateSet states = base_anatomy_states();
    if (selected_)
        states.insert(gf::AnatomyState::selected);
    return states;
}

gf::FontSpec PumpStationSymbol::label_font() noexcept {
    gf::FontSpec font{};
    font.role = gf::FontRole::control;
    font.size = 11.0;
    font.weight = 600;
    return font;
}

void PumpStationSymbol::paint_label(gf::Painter &painter, const gf::PartGeometry &geometry, std::string_view text,
                              gf::PartTextAlignment alignment) const {
    if (!geometry.present || text.empty())
        return;
    gf::PartPaint label{};
    label.role = gf::PartRole::label;
    label.family = gf::ControlVisualRole::panel;
    label.bounds = geometry.drawn_bounds();
    label.states = geometry.drawn_state_set();
    label.text = gf::lend_paint_text(text);
    label.font = effective_font(label_font());
    label.alignment = alignment;
    label.key.set(gf::PartKey{"label", {}, {}});
    gf::paint_part(painter, *this, label);
}

void PumpStationSymbol::paint_focus(gf::Painter &painter, const gf::PartGeometry &geometry) const {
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

gf::PartGeometry PumpStationSymbol::selection_cue(gf::Rect face, gf::AnatomyStateSet shown) noexcept {
    gf::PartGeometry cue = gf::PartGeometry::from_bounds(face);
    // A cue draws its outline in the focus-visible state.
    shown.insert(gf::AnatomyState::focus_visible);
    cue.drawn_states.set(shown);
    return cue;
}

void PumpStationSymbol::paint_selection(gf::Painter &painter, const gf::PartGeometry &geometry,
                                  double corner_radius) const {
    const gf::AnatomyStateSet states = geometry.drawn_state_set();
    if (!geometry.present || !states.contains(gf::AnatomyState::selected))
        return;
    gf::PartPaint cue{};
    cue.role = gf::PartRole::focus;
    cue.family = gf::ControlVisualRole::panel;
    cue.bounds = geometry.drawn_bounds();
    cue.states = states;
    cue.corner_radius.set(corner_radius);
    cue.key.set(gf::PartKey{"selection_focus", {}, {}});
    gf::paint_part(painter, *this, cue);
}

void PumpStationSymbol::tell_states() {
    if (listener_ != nullptr)
        (*listener_).symbol_states_changed(*this);
}

void PumpStationSymbol::on_mouse_enter() {
    gf::Control::on_mouse_enter();
    tell_states();
}

void PumpStationSymbol::on_mouse_leave() {
    gf::Control::on_mouse_leave();
    tell_states();
}

void PumpStationSymbol::on_focus_changed(bool focused) {
    gf::Control::on_focus_changed(focused);
    tell_states();
}

void PumpStationSymbol::on_focus_cue_changed(bool visible) {
    gf::Control::on_focus_cue_changed(visible);
    tell_states();
}

void PumpStationSymbol::on_mouse_down(gf::MouseEventArgs &arguments) {
    gf::Control::on_mouse_down(arguments);
    if (arguments.handled || arguments.button != gf::PointerButton::primary || listener_ == nullptr)
        return;
    (*listener_).symbol_pressed(*this);
    arguments.handled = true;
}

void PumpStationSymbol::on_key_down(gf::KeyEventArgs &arguments) {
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
    : PumpStationSymbol(std::move(stable_id), std::move(tag)), heater_(heater) {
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
    PumpStationSymbol::arrange(final_bounds);
    note_layout();
    const gf::Rect client = client_rectangle();
    Layout layout{};
    layout.client = client;
    layout.shell = inset(client, tank_margin, label_height + label_gap, tank_margin + label_overhang, tank_foot);
    const double label_left = layout.shell.x + layout.shell.width * 0.5 + nozzle_clearance;
    layout.label = gf::Rect{label_left, client.y, std::max(0.0, client.x + client.width - label_left), label_height};
    layout.head = std::floor(layout.shell.width * head_share);
    const double wall = style_number(*this, "shell", "--wall-thickness", initial_wall);
    layout.vessel = inset(layout.shell, wall, layout.head, wall, wall);
    layout.marks = gf::Rect{layout.shell.x - tank_margin + 2.0, layout.vessel.y, mark_length, layout.vessel.height};
    layout_ = layout;
}

double ProcessTank::shell_radius(std::uint32_t head) const noexcept {
    if (head == cone_head)
        return 0.0;
    if (head == flat_head)
        return flat_head_radius;
    return layout_.head;
}

ProcessTank::Interior ProcessTank::interior(std::uint32_t head) const noexcept {
    const double wall = layout_.vessel.x - layout_.shell.x;
    Interior inside{};
    inside.bounds = inset(layout_.shell, wall, wall, wall, wall);
    inside.radius = std::max(0.0, shell_radius(head) - wall);
    return inside;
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
    // The liquid is a part of every tank: an empty one's has no height, and
    // is present all the same (presence follows the configuration, never a
    // reading).
    record.liquid.bounds = gf::Rect{vessel.x, top, vessel.width, vessel.y + vessel.height - top};
    record.liquid.present = true;
    record.level_marks = gf::PartGeometry::from_bounds(
        gf::Rect{layout_.marks.x, layout_.marks.y - mark_thickness * 0.5, layout_.marks.width,
                 layout_.marks.height + mark_thickness});
    const double setpoint = level_y(reading_.high_alarm);
    record.setpoint_mark = gf::PartGeometry::from_bounds(gf::Rect{layout_.shell.x + layout_.shell.width + 2.0,
                                                                  setpoint - setpoint_thickness * 0.5, mark_length,
                                                                  setpoint_thickness});
    if (heater_) {
        // The heater keeps heater_inset from the vessel's wall all round, its
        // rounded foot included: its round ends start where the foot is flat.
        const double radius = interior(style_choice(*this, "shell", "--head-shape", dished_head)).radius;
        const double side = std::max(heater_inset, radius - heater_height * 0.5);
        record.heater = gf::PartGeometry::from_bounds(
            gf::Rect{vessel.x + side, vessel.y + vessel.height - heater_height - heater_inset,
                     std::max(0.0, vessel.width - side * 2.0), heater_height});
    }
    record.label = gf::PartGeometry::from_bounds(layout_.label);
    record.focus = gf::PartGeometry::from_bounds(layout_.client);
    draw_with(record.shell, shown);
    draw_with(record.liquid, shown);
    draw_with(record.level_marks, shown);
    draw_with(record.setpoint_mark, shown);
    draw_with(record.heater, shown);
    draw_with(record.label, shown);
    draw_with(record.focus, shown);
    record.selection_focus = selection_cue(layout_.shell, shown);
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
    part.key.set(gf::PartKey{"shell", {}, {}});
    const std::uint32_t head = style_choice(*this, "shell", "--head-shape", dished_head);
    const double radius = shell_radius(head);
    if (head == cone_head) {
        // A cone: the shell's face clipped to the vessel's outline, its
        // apex at the middle of the top.
        const gf::Rect shell = part.bounds;
        const std::array<gf::PaintPathVerb, 6> verbs{{gf::PaintPathVerb::move_to, gf::PaintPathVerb::line_to,
                                                      gf::PaintPathVerb::line_to, gf::PaintPathVerb::line_to,
                                                      gf::PaintPathVerb::line_to, gf::PaintPathVerb::close}};
        const std::array<gf::Point, 5> points{{
            gf::Point{shell.x, shell.y + layout_.head},
            gf::Point{shell.x + shell.width * 0.5, shell.y},
            gf::Point{shell.x + shell.width, shell.y + layout_.head},
            gf::Point{shell.x + shell.width, shell.y + shell.height},
            gf::Point{shell.x, shell.y + shell.height},
        }};
        const gf::PaintPathView outline{std::span<const gf::PaintPathVerb>(verbs), std::span<const gf::Point>(points)};
        paint_selection(painter, declared.selection_focus, radius);
        part.corner_radius.set(radius);
        painter.save();
        painter.clip_path(outline, gf::PolygonFillRule::nonzero);
        gf::paint_part(painter, *this, part);
        painter.restore();
    } else {
        paint_selection(painter, declared.selection_focus, radius);
        part.corner_radius.set(radius);
        gf::paint_part(painter, *this, part);
    }

    if (declared.liquid.present) {
        gf::PartPaint liquid{};
        liquid.role = gf::PartRole::fill;
        liquid.family = gf::ControlVisualRole::progress;
        liquid.bounds = declared.liquid.drawn_bounds();
        liquid.states = declared.liquid.drawn_state_set();
        liquid.corner_radius.set(0.0);
        liquid.key.set(gf::PartKey{"liquid", {}, {}});
        // The liquid's colour as the theme resolves --liquid-colour, for the
        // liquid-surface primitive a sheet selects; a part drawn without a
        // primitive ignores it. Read through the published-states form of
        // part_value: only that form answers the value a transition moves
        // (the form taking states answers the resolved value), and the
        // read is where a move starts. Under forced high contrast it
        // already answers the palette's colour, so it is passed on as it is.
        gf::PartGeneratorInputs inputs{};
        inputs.colour.set(style_colour(*this, "liquid", "--liquid-colour", initial_liquid));
        inputs.shareable = true;
        liquid.generator = &inputs;
        // The liquid fills the shell's inside: its box is the vessel's width
        // at every level, clipped to the rounding the shell is drawn with.
        const Interior inside = interior(head);
        painter.save();
        painter.clip_rounded_rect(inside.bounds, inside.radius);
        gf::paint_part(painter, *this, liquid);
        painter.restore();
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
    const std::size_t intervals = static_cast<std::size_t>(
        std::lround(style_number(*this, "level_marks", "--level-marks", initial_level_marks)));
    for (std::size_t index = 0U; intervals > 0U && index <= intervals; ++index) {
        const double percent = 100.0 * static_cast<double>(index) / static_cast<double>(intervals);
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
    paint_label(painter, declared.label, text, gf::PartTextAlignment::start);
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

PumpSymbol::PumpSymbol(gf::StableId stable_id, std::string tag) : PumpStationSymbol(std::move(stable_id), std::move(tag)) {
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
    PumpStationSymbol::arrange(final_bounds);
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
    layout.impeller = gf::Rect{centre_x - diameter * 0.25, centre_y - diameter * 0.25, diameter * 0.5, diameter * 0.5};
    layout.lamp = gf::Rect{layout.casing.x + diameter - lamp_box * 0.6, client.y, lamp_box, lamp_box};
    layout.lens = gf::Rect{layout.lamp.x + (lamp_box - lamp_lens) * 0.5, layout.lamp.y + (lamp_box - lamp_lens) * 0.5,
                           lamp_lens, lamp_lens};
    layout_ = layout;
}

double PumpSymbol::port_weight() const {
    const double weight = style_number(*this, "ports", "--line-weight", initial_line_weight);
    return weight;
}

PumpSymbol::Ports PumpSymbol::ports_at(double weight) const noexcept {
    const double thickness = std::min(widest_line, weight * 2.0);
    const gf::Rect casing = layout_.casing;
    const double centre_y = casing.y + casing.height * 0.5;
    Ports ports{};
    ports.inlet = gf::Rect{casing.x - port_length, centre_y - thickness * 0.5, port_length + 1.0, thickness};
    ports.outlet = gf::Rect{casing.x + casing.width - 1.0, centre_y - thickness * 0.5, port_length + 1.0, thickness};
    return ports;
}

void PumpSymbol::publish_part_geometry(std::span<gf::PartGeometry> geometry) const {
    const gf::AnatomyStateSet shown = anatomy_states();
    Parts record{};
    record.region = gf::PartGeometry::from_bounds(layout_.client);
    record.casing = gf::PartGeometry::from_bounds(layout_.casing);
    const Ports ports = ports_at(port_weight());
    record.ports = gf::PartGeometry::from_bounds(united(ports.inlet, ports.outlet));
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
    record.selection_focus = selection_cue(layout_.casing, shown);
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
        gf::check_effect_selection(pump_station_effect_registry(), asked, source, gf::EffectView<PumpSymbol>::parent_name,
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
    PumpStationSymbol::on_detached_from_window();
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
    const Ports ports = ports_at(port_weight());
    port.bounds = ports.inlet;
    port.key.set(gf::PartKey{"ports", "inlet", {}});
    gf::paint_part(painter, *this, port);
    port.bounds = ports.outlet;
    port.key.set(gf::PartKey{"ports", "outlet", {}});
    gf::paint_part(painter, *this, port);

    gf::PartPaint casing{};
    casing.role = gf::PartRole::face;
    casing.family = gf::ControlVisualRole::button;
    casing.bounds = declared.casing.drawn_bounds();
    casing.states = declared.casing.drawn_state_set();
    casing.corner_radius.set(casing.bounds.width * 0.5);
    casing.key.set(gf::PartKey{"casing", {}, {}});
    paint_selection(painter, declared.selection_focus, casing.bounds.width * 0.5);
    gf::paint_part(painter, *this, casing);
    if (style_choice(*this, "", "--symbol-standard", iso_standard) == isa_standard) {
        // ISA: the tangential discharge, a nozzle along the casing's top
        // from its middle to its right edge, a piece of the casing.
        const gf::Rect round = casing.bounds;
        const double radius = round.width * 0.5;
        casing.bounds = gf::Rect{round.x + radius, round.y, radius, std::max(4.0, std::floor(radius * 0.42))};
        casing.corner_radius.set(1.0);
        casing.key.set(gf::PartKey{"casing", "nozzle", {}});
        gf::paint_part(painter, *this, casing);
    }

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
    paint_label(painter, declared.label, text, gf::PartTextAlignment::center);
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

ValveSymbol::ValveSymbol(gf::StableId stable_id, std::string tag) : PumpStationSymbol(std::move(stable_id), std::move(tag)) {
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
    PumpStationSymbol::arrange(final_bounds);
    note_layout();
    const gf::Rect client = client_rectangle();
    Layout layout{};
    layout.client = client;
    layout.label = gf::Rect{client.x, client.y + client.height - label_height, client.width, label_height};
    const double centre_x = client.x + client.width * 0.5;
    layout.actuator = gf::Rect{centre_x - actuator_width * 0.5, client.y + 2.0, actuator_width, actuator_height};
    const double body_top = layout.actuator.y + actuator_height + 10.0;
    layout.body = gf::Rect{centre_x - valve_body_width * 0.5, body_top, valve_body_width, valve_body_height};
    layout_ = layout;
}

gf::Rect ValveSymbol::stem_at(double weight) const noexcept {
    const double thickness = std::min(widest_line, weight * 2.0);
    const double centre_x = layout_.body.x + layout_.body.width * 0.5;
    const double top = layout_.actuator.y + layout_.actuator.height;
    const gf::Rect stem{centre_x - thickness * 0.5, top, thickness,
                        layout_.body.y + layout_.body.height * 0.5 - top};
    return stem;
}

void ValveSymbol::publish_part_geometry(std::span<gf::PartGeometry> geometry) const {
    const gf::AnatomyStateSet shown = anatomy_states();
    Parts record{};
    record.region = gf::PartGeometry::from_bounds(layout_.client);
    record.body = gf::PartGeometry::from_bounds(layout_.body);
    record.stem = gf::PartGeometry::from_bounds(stem_at(style_number(*this, "stem", "--line-weight", initial_line_weight)));
    record.actuator = gf::PartGeometry::from_bounds(layout_.actuator);
    record.label = gf::PartGeometry::from_bounds(layout_.label);
    record.focus = gf::PartGeometry::from_bounds(layout_.client);
    draw_with(record.body, shown);
    draw_with(record.stem, shown);
    draw_with(record.actuator, shown);
    draw_with(record.label, shown);
    draw_with(record.focus, shown);
    record.selection_focus = selection_cue(layout_.body, shown);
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
    paint_selection(painter, declared.selection_focus, 0.0);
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
    if (style_choice(*this, "", "--symbol-standard", iso_standard) == isa_standard) {
        // ISA: a ball valve's ball where the triangles meet.
        const double side = std::floor(body.height * 0.55);
        face.bounds = gf::Rect{body.x + half - side * 0.5, body.y + (body.height - side) * 0.5, side, side};
        face.point.reset();
        face.point_leading = false;
        face.corner_radius.set(side * 0.5);
        face.key.set(gf::PartKey{"body", "ball", {}});
        gf::paint_part(painter, *this, face);
    }

    gf::PartPaint actuator{};
    actuator.role = gf::PartRole::actuator;
    actuator.family = gf::ControlVisualRole::button;
    actuator.bounds = declared.actuator.drawn_bounds();
    actuator.states = declared.actuator.drawn_state_set();
    actuator.corner_radius.set(2.0);
    actuator.key.set(gf::PartKey{"actuator", {}, {}});
    gf::paint_part(painter, *this, actuator);

    const std::string text = tag() + (open_ ? "  OPEN" : "  SHUT");
    paint_label(painter, declared.label, text, gf::PartTextAlignment::center);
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

PipeRun::PipeRun(gf::StableId stable_id) : PumpStationSymbol(std::move(stable_id), std::string{}) {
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
    PumpStationSymbol::arrange(final_bounds);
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

std::span<const gf::ControlAnatomy> pump_station_control_anatomies() noexcept { return pump_station_anatomies; }

std::span<const gf::ControlAnatomy> stock_and_pump_station_anatomies() {
    static const std::vector<gf::ControlAnatomy> joined = make_stock_and_pump_station();
    return std::span<const gf::ControlAnatomy>(joined.data(), joined.size());
}

} // namespace pocket_reference::exhibits
