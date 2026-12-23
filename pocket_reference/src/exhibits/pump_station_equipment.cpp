// SPDX-License-Identifier: MIT
#include "pump_station_equipment.hpp"

#include "exhibit_parts.hpp"
#include "pump_station_controls.hpp"
#include "pump_station_effects.hpp"
#include "pump_station_model.hpp"
#include "pump_station_primitives.hpp"
#include "pump_station_daylight_theme.hpp" // generated from themes/pump_station_daylight
#include "pump_station_night_theme.hpp"    // generated from themes/pump_station_night

#include <gui_forms/animation/animation_timer/animation_timer.hpp>
#include <gui_forms/control/product/resolved_product.hpp>
#include <gui_forms/controls/button.hpp>
#include <gui_forms/controls/check_box.hpp>
#include <gui_forms/controls/list_view.hpp>
#include <gui_forms/controls/panel.hpp>
#include <gui_forms/controls/status_strip.hpp>
#include <gui_forms/controls/tool_strip.hpp>
#include <gui_forms/dirty.hpp>
#include <gui_forms/event/event/event.hpp>
#include <gui_forms/presentation/presentation_types.hpp>
#include <gui_forms/resources/application_resources/application_resources.hpp>
#include <gui_forms/engine/part_painting/part_painting.hpp>
#include <gui_forms/theme/theme/theme.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <iostream>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace pocket_reference::exhibits {
namespace {

// Real time per tick and station seconds per tick: twenty times real time.
constexpr std::chrono::milliseconds tick_interval{500};
constexpr double pump_station_seconds_per_tick = 10.0;

constexpr double side_width = 300.0;
constexpr double bar_height = 28.0;
constexpr double status_height = 24.0;

// The published values the packages read (their manifests list the same).
const std::array<std::string, 1> &published_values() {
    static const std::array<std::string, 1> values{{std::string(mix_temperature_value)}};
    return values;
}

// The package's sheet, the text the side pane reads its rules from.
std::string_view sheet_of(const gf::ThemePackage &package) {
    for (const gf::ThemePackageFile &file : package.files) {
        if (file.path.ends_with(".css"))
            return file.bytes;
    }
    return {};
}

// "process_tank" as a sheet writes it: "process-tank".
std::string kebab(std::string_view name) {
    std::string written(name);
    for (char &character : written) {
        if (character == '_')
            character = '-';
    }
    return written;
}

std::string hex_colour(gf::Color colour) {
    std::array<char, 16> text{};
    std::snprintf(text.data(), text.size(), "#%02x%02x%02x", static_cast<unsigned>(colour.red),
                  static_cast<unsigned>(colour.green), static_cast<unsigned>(colour.blue));
    return std::string(text.data());
}

// A style property's value as a sheet would write it.
std::string style_value_text(const gf::StylePropertyDeclaration &declared, const gf::StyleValue &value) {
    std::array<char, 32> number{};
    switch (declared.kind) {
    case gf::StylePropertyKind::colour:
        return hex_colour(value.colour);
    case gf::StylePropertyKind::choice:
        if (value.choice < declared.choices.size())
            return std::string(declared.choices[value.choice]);
        return std::to_string(value.choice);
    case gf::StylePropertyKind::boolean:
        return value.boolean ? "true" : "false";
    case gf::StylePropertyKind::integer:
        return std::to_string(static_cast<long long>(std::llround(value.number)));
    case gf::StylePropertyKind::length:
        std::snprintf(number.data(), number.size(), "%.2fpx", value.number);
        return std::string(number.data());
    case gf::StylePropertyKind::angle:
        std::snprintf(number.data(), number.size(), "%.1fdeg", value.number);
        return std::string(number.data());
    case gf::StylePropertyKind::number:
        break;
    }
    std::snprintf(number.data(), number.size(), "%.3g", value.number);
    return std::string(number.data());
}

// -- the rules a sheet writes for one control type -------------------------------

struct SheetRule final {
    std::size_t line{};
    std::string selector{};
    std::string declarations{};
};

bool name_character(char character) noexcept {
    const bool letter = (character >= 'a' && character <= 'z') || (character >= '0' && character <= '9');
    return letter || character == '-';
}

// Whether `prelude` names `word` whole (not as part of a longer name).
bool names_word(std::string_view prelude, std::string_view word) noexcept {
    std::size_t at = prelude.find(word);
    while (at != std::string_view::npos) {
        const bool clear_before = at == 0U || !name_character(prelude[at - 1U]);
        const std::size_t after = at + word.size();
        const bool clear_after = after >= prelude.size() || !name_character(prelude[after]);
        if (clear_before && clear_after)
            return true;
        at = prelude.find(word, at + 1U);
    }
    return false;
}

std::string_view trimmed(std::string_view text) noexcept {
    std::size_t first = 0U;
    while (first < text.size() && (text[first] == ' ' || text[first] == '\n' || text[first] == '\t' || text[first] == '\r'))
        ++first;
    std::size_t last = text.size();
    while (last > first && (text[last - 1U] == ' ' || text[last - 1U] == '\n' || text[last - 1U] == '\t' ||
                            text[last - 1U] == '\r'))
        --last;
    return text.substr(first, last - first);
}

// The most at-rule blocks the reader follows into; deeper ones are read
// as their outermost block (the pump station's sheets nest one).
constexpr std::size_t maximum_block_depth = 4U;

// The style rules of `sheet` whose selector names `type` (kebab case) or the
// class `.equipment`, which reaches every pump station symbol: their first line,
// their selector (after any @media they sit in) and their declarations.
// A lexical reader, not the compiler: comments are skipped, at-rule blocks
// entered, and each style rule read to its closing brace (style rules do
// not nest).
void collect_rules(std::string_view sheet, std::string_view type, std::vector<SheetRule> &rules) {
    rules.clear();
    std::array<std::string, maximum_block_depth> blocks{};
    std::size_t depth = 0U;
    std::size_t line = 1U;
    std::size_t prelude_start = 0U;
    std::size_t prelude_line = 1U;
    bool prelude_open = false;
    std::size_t index = 0U;
    while (index < sheet.size()) {
        const char character = sheet[index];
        if (character == '/' && index + 1U < sheet.size() && sheet[index + 1U] == '*') {
            const std::size_t end = sheet.find("*/", index + 2U);
            const std::size_t stop = end == std::string_view::npos ? sheet.size() : end + 2U;
            for (std::size_t skipped = index; skipped < stop; ++skipped)
                line += sheet[skipped] == '\n' ? 1U : 0U;
            index = stop;
            if (!prelude_open)
                prelude_start = index;
            continue;
        }
        if (character == '\n')
            ++line;
        if (!prelude_open && character != ' ' && character != '\n' && character != '\t' && character != '\r' &&
            character != '{' && character != '}' && character != ';') {
            prelude_open = true;
            prelude_start = index;
            prelude_line = line;
        }
        if (character == ';' && prelude_open) {
            // An at-rule statement (@import) or a top-level declaration.
            prelude_open = false;
        } else if (character == '{') {
            const std::string_view prelude = trimmed(sheet.substr(prelude_start, index - prelude_start));
            prelude_open = false;
            if (prelude.starts_with("@")) {
                if (depth < maximum_block_depth)
                    blocks[depth] = std::string(prelude);
                ++depth;
            } else {
                const std::size_t close = sheet.find('}', index + 1U);
                const std::size_t end = close == std::string_view::npos ? sheet.size() : close;
                const std::string_view body = trimmed(sheet.substr(index + 1U, end - index - 1U));
                if (names_word(prelude, type) || prelude.find(".equipment") != std::string_view::npos) {
                    SheetRule rule{};
                    rule.line = prelude_line;
                    for (std::size_t level = 0U; level < std::min(depth, maximum_block_depth); ++level)
                        rule.selector += blocks[level] + " \xE2\x80\xBA ";
                    rule.selector += std::string(prelude);
                    rule.declarations = std::string(body);
                    for (char &each : rule.declarations) {
                        if (each == '\n')
                            each = ' ';
                    }
                    rules.push_back(std::move(rule));
                }
                for (std::size_t skipped = index; skipped < end; ++skipped)
                    line += sheet[skipped] == '\n' ? 1U : 0U;
                index = end;
            }
        } else if (character == '}') {
            if (depth > 0U)
                --depth;
            prelude_open = false;
        }
        ++index;
    }
}

// -- the board -------------------------------------------------------------------

class PumpStationTickListener {
  public:
    virtual void pump_station_tick() = 0;

  protected:
    ~PumpStationTickListener() = default;
};

// The board the equipment stands on: a stock panel (its ground is the
// sheet's `panel.pump-station-board::part(face)`) that carries the pump station's timer.
class PumpStationBoard final : public gf::Panel {
  public:
    explicit PumpStationBoard(gf::StableId stable_id) : gf::Panel(std::move(stable_id)) {}

    void set_listener(PumpStationTickListener *listener) noexcept { listener_ = listener; }

    void on_attached_to_window() override {
        gf::Panel::on_attached_to_window();
        const std::shared_ptr<PumpStationBoard> self = std::static_pointer_cast<PumpStationBoard>(shared_from_this());
        timer_.start(*this, tick_interval, Tick{self});
    }

    void on_detached_from_window() noexcept override {
        gf::Panel::on_detached_from_window();
        timer_.stop();
    }

    void on_paint(gf::Painter &painter, gf::Rect local_damage) override {
        timer_.note_painted();
        gf::Panel::on_paint(painter, local_damage);
    }

  private:
    struct Tick final {
        std::weak_ptr<PumpStationBoard> board;
        gf::AnimationTickResult operator()(gf::FrameTime now) const {
            static_cast<void>(now);
            const std::shared_ptr<PumpStationBoard> live = board.lock();
            if (!live || (*live).listener_ == nullptr)
                return gf::AnimationTickResult::unchanged;
            (*(*live).listener_).pump_station_tick();
            // The tick writes to the equipment and the pane, which mark their
            // own damage; the board itself is not painted by it. `damaged`
            // would have the timer wait for a paint of the board that never
            // comes, and the pump station would stand still after one tick.
            return gf::AnimationTickResult::unchanged;
        }
    };

    PumpStationTickListener *listener_{};
    gf::AnimationTimer timer_{};
};

// -- the exhibit -----------------------------------------------------------------

// "T-102 MIX tank": the tag, the role the model gives it, and the type's
// word unless the role already ends with it ("Product transfer pump").
std::string equipment_name(std::string_view tag, std::string_view role, std::string_view type) {
    std::string name(tag);
    if (!role.empty())
        name += " " + std::string(role);
    const std::string last_word = " " + std::string(type);
    if (!name.ends_with(last_word))
        name += last_word;
    return name;
}

// Whether a list already shows `rows`.
bool same_rows(const std::vector<gf::ListViewItem> &shown, const std::vector<gf::ListViewItem> &rows) noexcept {
    if (shown.size() != rows.size())
        return false;
    for (std::size_t index = 0U; index < rows.size(); ++index) {
        const gf::ListViewItem &left = shown[index];
        const gf::ListViewItem &right = rows[index];
        if (left.stable_id != right.stable_id || left.text != right.text || left.sub_items != right.sub_items)
            return false;
    }
    return true;
}

// Where the equipment stands on the board, in its units.
struct Placement final {
    std::string_view id{};
    gf::Rect bounds{};
};

constexpr std::array<Placement, 3> tank_places{{
    {"station.t101", gf::Rect{88.0, 118.0, 168.0, 330.0}},
    {"station.t102", gf::Rect{378.0, 98.0, 198.0, 360.0}},
    {"station.t103", gf::Rect{678.0, 118.0, 168.0, 330.0}},
}};
constexpr std::array<Placement, 2> pump_places{{
    {"station.p101", gf::Rect{214.0, 466.0, 72.0, 82.0}},
    {"station.p102", gf::Rect{494.0, 466.0, 72.0, 82.0}},
}};
constexpr std::array<Placement, 4> valve_places{{
    {"station.v101", gf::Rect{16.0, 164.0, 64.0, 84.0}},
    {"station.v102", gf::Rect{298.0, 464.0, 64.0, 84.0}},
    {"station.v103", gf::Rect{578.0, 464.0, 64.0, 84.0}},
    {"station.v104", gf::Rect{788.0, 464.0, 64.0, 84.0}},
}};
constexpr std::array<std::string_view, 4> valve_tags{{"V-101", "V-102", "V-103", "V-104"}};
constexpr std::array<Equipment, 4> valve_equipment{{Equipment::v101, Equipment::v102, Equipment::v103, Equipment::v104}};
constexpr std::array<Equipment, 2> pump_equipment{{Equipment::p101, Equipment::p102}};

// The pipes, by the flow they carry.
enum class Line : std::uint8_t { supply, feed, transfer, dispatch };
struct PipePlace final {
    gf::Rect bounds{};
    Line line{Line::supply};
};
constexpr std::array<PipePlace, 13> pipe_places{{
    {gf::Rect{0.0, 194.0, 112.0, 12.0}, Line::supply},
    {gf::Rect{154.0, 440.0, 12.0, 66.0}, Line::feed},
    {gf::Rect{154.0, 494.0, 228.0, 12.0}, Line::feed},
    {gf::Rect{370.0, 94.0, 12.0, 412.0}, Line::feed},
    {gf::Rect{370.0, 94.0, 101.0, 12.0}, Line::feed},
    {gf::Rect{459.0, 94.0, 12.0, 30.0}, Line::feed},
    {gf::Rect{459.0, 450.0, 12.0, 56.0}, Line::transfer},
    {gf::Rect{459.0, 494.0, 207.0, 12.0}, Line::transfer},
    {gf::Rect{654.0, 94.0, 12.0, 412.0}, Line::transfer},
    {gf::Rect{654.0, 94.0, 102.0, 12.0}, Line::transfer},
    {gf::Rect{744.0, 94.0, 12.0, 50.0}, Line::transfer},
    {gf::Rect{744.0, 440.0, 12.0, 66.0}, Line::dispatch},
    {gf::Rect{744.0, 494.0, 136.0, 12.0}, Line::dispatch},
}};

std::string_view room_name(PumpStationRoom room) noexcept {
    switch (room) {
    case PumpStationRoom::daylight:
        return "Daylight control room";
    case PumpStationRoom::night:
        return "Night control room";
    }
    return "Daylight control room";
}

class SyncScope final {
  public:
    explicit SyncScope(bool &flag) noexcept : flag_(flag) { flag_ = true; }
    ~SyncScope() { flag_ = false; }
    SyncScope(const SyncScope &) = delete;
    SyncScope &operator=(const SyncScope &) = delete;

  private:
    bool &flag_;
};

class PumpStationEquipment final : public gf::Panel, public PumpStationSymbolListener, public PumpStationTickListener {
  public:
    explicit PumpStationEquipment(gf::StableId stable_id) : gf::Panel(std::move(stable_id)) {}

    void build() {
        const double width = pump_station_equipment_size.width;
        const double height = pump_station_equipment_size.height;
        model_ = std::make_shared<PumpStationModel>();
        daylight_package_ = pump_station_room_package(PumpStationRoom::daylight);
        night_package_ = pump_station_room_package(PumpStationRoom::night);

        toolbar_ = gf::make_control<gf::ToolStrip>(gf::StableId("station.commands"));
        (*toolbar_).anchor = anchor_top_wide;
        add_at(*this, toolbar_, gf::Rect{0.0, 0.0, width, bar_height});
        write_toolbar();

        board_ = gf::make_control<PumpStationBoard>(gf::StableId("station.board"));
        static_cast<void>((*board_).add_class("pump-station-board"));
        (*board_).accessible_name = "Line 2 pump station";
        (*board_).anchor = anchor_all;
        add_at(*this, board_, gf::Rect{0.0, bar_height, width - side_width, height - bar_height - status_height});
        build_board();

        build_side(width, height);

        status_ = gf::make_control<gf::StatusStrip>(gf::StableId("station.status"));
        std::vector<gf::ToolStripItemSpec> status;
        gf::ToolStripItemSpec station = tool_item("status.station", gf::ToolStripItemKind::label, "");
        station.spring = true;
        status.push_back(std::move(station));
        status.push_back(tool_item("status.room", gf::ToolStripItemKind::label, std::string(room_name(room_))));
        (*status_).set_items(std::move(status));
        (*status_).anchor = anchor_bottom_wide;
        add_at(*this, status_, gf::Rect{0.0, height - status_height, width, status_height});

        (*board_).set_listener(this);
        gf::on((*toolbar_).item_clicked(), *this, &PumpStationEquipment::on_command);
        gf::on((*toolbar_).drop_down_item_invoked(), *this, &PumpStationEquipment::on_room_chosen);
        gf::on((*action_).clicked(), *this, &PumpStationEquipment::on_action);
        gf::on((*operator_control_).checked_changed(), *this, &PumpStationEquipment::on_operator_control);
        sync_symbols();
        select(pumps_[0].get());
    }

    // Compiles both rooms into the window's resources and shows the
    // daylight room. A refused package is reported on stderr and leaves
    // the window's theme as it was.
    void install_rooms(gf::Window &window) {
        const gf::ThemeCompileOptions options = pump_station_compile_options();
        daylight_ = compile_room(window, daylight_package_, options);
        night_ = compile_room(window, night_package_, options);
        apply_room(window, PumpStationRoom::daylight);
    }

    bool show_room(PumpStationRoom room) {
        const gf::BorrowedPointer<gf::Window> shown_in = window();
        if (shown_in == nullptr)
            return false;
        apply_room(*shown_in, room);
        return true;
    }

    void advance(std::size_t ticks) {
        for (std::size_t tick = 0U; tick < ticks; ++tick)
            (*model_).step(pump_station_seconds_per_tick);
        sync_symbols();
        refresh();
    }

    void pump_station_tick() override { advance(1U); }

    void symbol_pressed(PumpStationSymbol &symbol) override {
        if (&symbol == selected_) {
            act_on(symbol);
            return;
        }
        select(&symbol);
    }

    void symbol_activated(PumpStationSymbol &symbol) override {
        if (&symbol != selected_)
            select(&symbol);
        if (symbol.acts())
            act_on(symbol);
    }

    void symbol_states_changed(PumpStationSymbol &symbol) override {
        if (&symbol == selected_)
            refresh();
    }

  protected:
    void on_dispose() noexcept override {
        if (board_)
            (*board_).set_listener(nullptr);
        for (const std::shared_ptr<ProcessTank> &tank : tanks_)
            (*tank).set_listener(nullptr);
        for (const std::shared_ptr<PumpSymbol> &pump : pumps_)
            (*pump).set_listener(nullptr);
        for (const std::shared_ptr<ValveSymbol> &valve : valves_)
            (*valve).set_listener(nullptr);
        gf::Panel::on_dispose();
    }

  private:
    static gf::ToolStripItemSpec tool_item(std::string id, gf::ToolStripItemKind kind, std::string text) {
        gf::ToolStripItemSpec item{};
        item.stable_id = std::move(id);
        item.kind = kind;
        item.text = std::move(text);
        return item;
    }

    // The toolbar, with the Room menu's radio items checked for the room
    // shown: written when the room changes.
    void write_toolbar() {
        std::vector<gf::ToolStripItemSpec> commands;
        commands.push_back(tool_item("station.start", gf::ToolStripItemKind::button, "Start line"));
        commands.push_back(tool_item("station.stop", gf::ToolStripItemKind::button, "Stop all"));
        commands.push_back(tool_item("station.acknowledge", gf::ToolStripItemKind::button, "Acknowledge alarms"));
        commands.push_back(tool_item("station.separator", gf::ToolStripItemKind::separator, ""));
        gf::ToolStripItemSpec rooms = tool_item("station.room", gf::ToolStripItemKind::drop_down_button, "Room");
        gf::MenuItemSpec daylight("room.daylight", gf::MenuItemKind::radio, {}, std::string(room_name(PumpStationRoom::daylight)));
        daylight.checked = room_ == PumpStationRoom::daylight;
        gf::MenuItemSpec night("room.night", gf::MenuItemKind::radio, {}, std::string(room_name(PumpStationRoom::night)));
        night.checked = room_ == PumpStationRoom::night;
        rooms.drop_down.push_back(std::move(daylight));
        rooms.drop_down.push_back(std::move(night));
        commands.push_back(std::move(rooms));
        commands.push_back(tool_item("station.note", gf::ToolStripItemKind::label,
                                     "Line 2 equipment as the program's own control types (simulation)"));
        (*toolbar_).set_items(std::move(commands));
    }

    void build_board() {
        PumpStationBoard &board = *board_;
        for (const PipePlace &place : pipe_places) {
            const std::string id = "station.pipe." + std::to_string(pipes_.size());
            std::shared_ptr<PipeRun> pipe = gf::make_control<PipeRun>(gf::StableId(id));
            add_at(board, pipe, place.bounds);
            pipes_.push_back(std::move(pipe));
        }
        const std::array<Tank, 3> &tanks = (*model_).tanks();
        for (std::size_t index = 0U; index < tanks.size(); ++index) {
            const bool heater = index == 1U;
            std::shared_ptr<ProcessTank> tank = gf::make_control<ProcessTank>(
                gf::StableId(std::string(tank_places[index].id)), std::string(tanks[index].tag), heater);
            (*tank).accessible_name = equipment_name(tanks[index].tag, tanks[index].role, "tank");
            prepare_symbol(*tank);
            add_at(board, tank, tank_places[index].bounds);
            tanks_[index] = std::move(tank);
        }
        const std::array<Pump, 2> &pumps = (*model_).pumps();
        for (std::size_t index = 0U; index < pumps.size(); ++index) {
            std::shared_ptr<PumpSymbol> pump =
                gf::make_control<PumpSymbol>(gf::StableId(std::string(pump_places[index].id)), std::string(pumps[index].tag));
            (*pump).accessible_name = equipment_name(pumps[index].tag, pumps[index].role, "pump");
            prepare_symbol(*pump);
            add_at(board, pump, pump_places[index].bounds);
            pumps_[index] = std::move(pump);
        }
        for (std::size_t index = 0U; index < valve_places.size(); ++index) {
            std::shared_ptr<ValveSymbol> valve =
                gf::make_control<ValveSymbol>(gf::StableId(std::string(valve_places[index].id)), std::string(valve_tags[index]));
            (*valve).accessible_name = equipment_name(valve_tags[index], {}, "valve");
            prepare_symbol(*valve);
            add_at(board, valve, valve_places[index].bounds);
            valves_[index] = std::move(valve);
        }
    }

    void prepare_symbol(PumpStationSymbol &symbol) {
        // One class on every symbol, so a rule by the class reaches the
        // three types at once (`.equipment::part(label)`).
        static_cast<void>(symbol.add_class("equipment"));
        symbol.set_listener(this);
    }

    void build_side(double width, double height) {
        side_ = gf::make_control<gf::Panel>(gf::StableId("station.pane"));
        static_cast<void>((*side_).add_class("pump-station-pane"));
        (*side_).anchor = anchor_right_tall;
        add_at(*this, side_, gf::Rect{width - side_width, bar_height, side_width, height - bar_height - status_height});
        gf::Panel &side = *side_;
        const double inner = side_width - 24.0;
        add_at(side, make_label("station.pane.selected", "Selected equipment", 12.0, 700), gf::Rect{12.0, 10.0, inner, 20.0});
        selected_name_ = make_label("station.selected.name", "", 12.0);
        add_at(side, selected_name_, gf::Rect{12.0, 32.0, inner, 20.0});
        selected_states_ = make_label("station.selected.states", "", 11.0);
        add_at(side, selected_states_, gf::Rect{12.0, 52.0, inner, 20.0});
        action_ = gf::make_control<gf::Button>(gf::StableId("station.selected.action"), "Stop");
        add_at(side, action_, gf::Rect{12.0, 76.0, 120.0, 28.0});
        operator_control_ = gf::make_control<gf::CheckBox>(gf::StableId("station.operator"), "Operator control");
        (*operator_control_).checked = true;
        add_at(side, operator_control_, gf::Rect{142.0, 78.0, inner - 130.0, 24.0});

        add_at(side, make_label("station.pane.parts", "Parts", 12.0, 700), gf::Rect{12.0, 114.0, inner, 20.0});
        parts_ = details_list("station.parts", "Parts of the selected equipment",
                              {gf::ListViewColumn{"part", "Part", 96.0}, gf::ListViewColumn{"role", "Role", 80.0},
                               gf::ListViewColumn{"shown", "Shown", 96.0}});
        add_at(side, parts_, gf::Rect{12.0, 136.0, inner, 132.0});

        rules_caption_ = make_label("station.pane.rules", "", 12.0, 700);
        add_at(side, rules_caption_, gf::Rect{12.0, 276.0, inner, 20.0});
        rules_ = details_list("station.rules", "Rules of the active package that name it",
                              {gf::ListViewColumn{"line", "Line", 40.0}, gf::ListViewColumn{"selector", "Selector", 150.0},
                               gf::ListViewColumn{"declarations", "Declarations", 260.0}});
        add_at(side, rules_, gf::Rect{12.0, 298.0, inner, 150.0});

        add_at(side, make_label("station.pane.resolved", "What its parts resolve to", 12.0, 700),
               gf::Rect{12.0, 456.0, inner, 20.0});
        resolved_ = details_list("station.resolved", "What the selected equipment's parts resolve to",
                                 {gf::ListViewColumn{"part", "Part", 84.0}, gf::ListViewColumn{"drawn", "Drawn by", 96.0},
                                  gf::ListViewColumn{"effect", "Effect", 80.0}, gf::ListViewColumn{"text", "Text", 64.0}});
        add_at(side, resolved_, gf::Rect{12.0, 478.0, inner, 132.0});
        (*parts_).anchor = anchor_top_wide;
        (*rules_).anchor = anchor_top_wide;
        (*resolved_).anchor = anchor_top_wide;
    }

    static std::shared_ptr<gf::ListView> details_list(std::string id, std::string name,
                                                      std::vector<gf::ListViewColumn> columns) {
        std::shared_ptr<gf::ListView> list = gf::make_control<gf::ListView>(gf::StableId(std::move(id)));
        (*list).accessible_name = std::move(name);
        (*list).view = gf::ListViewView::details;
        (*list).full_row_select = true;
        (*list).set_columns(std::move(columns));
        return list;
    }

    gf::ThemeCompileResult compile_room(gf::Window &window, const gf::ThemePackage &package,
                                        const gf::ThemeCompileOptions &options) {
        gf::ThemeCompileResult compiled =
            (*window.resources()).compile_theme_package(package, gf::ThemeLibrary{}, options);
        for (const gf::ThemeCompileDiagnostic &finding : compiled.diagnostics())
            std::cerr << "Pump station equipment theme: " << gf::format_theme_diagnostic(finding) << '\n';
        return compiled;
    }

    void apply_room(gf::Window &window, PumpStationRoom room) {
        const gf::ThemeCompileResult &compiled = room == PumpStationRoom::daylight ? daylight_ : night_;
        room_ = room;
        if (compiled.succeeded())
            window.set_theme_override(compiled.theme());
        // The night room is a dark room: its package declares the dark
        // scheme alone, and the window's stock controls take their dark
        // records with it. The daylight room follows the application.
        gf::PresentationOverrides overrides{};
        if (room == PumpStationRoom::night)
            overrides.colour_scheme = stxlib::Optional<gf::ColourScheme>::of(gf::ColourScheme::dark);
        window.set_presentation_overrides(overrides);
        write_toolbar();
        (*status_).set_item_text("status.room", std::string(room_name(room)));
        fill_rules();
        fill_parts();
        fill_resolved();
    }

    const gf::ThemePackage &active_package() const noexcept {
        if (room_ == PumpStationRoom::night)
            return night_package_;
        return daylight_package_;
    }

    // The pump station's state onto the symbols: each setter marks only what
    // changed.
    void sync_symbols() {
        const PumpStationModel &model = *model_;
        const std::array<Tank, 3> &tanks = model.tanks();
        for (std::size_t index = 0U; index < tanks.size(); ++index) {
            TankReading reading{};
            reading.level = tanks[index].level;
            reading.temperature = tanks[index].temperature;
            reading.low_alarm = tanks[index].low_alarm;
            reading.high_alarm = tanks[index].high_alarm;
            reading.heating = index == 1U && model.heater_output() > 0.5;
            (*tanks_[index]).set_reading(reading);
        }
        const std::array<Pump, 2> &pumps = model.pumps();
        for (std::size_t index = 0U; index < pumps.size(); ++index) {
            PumpReading reading{};
            reading.running = pumps[index].running;
            reading.tripped = pumps[index].tripped;
            reading.speed = pumps[index].speed;
            (*pumps_[index]).set_reading(reading);
        }
        const std::array<Valve, 4> &valves = model.valves();
        for (std::size_t index = 0U; index < valves.size(); ++index)
            (*valves_[index]).set_open(valves[index].open);
        const bool supply = valves[0].open;
        const bool feed = model.feed_flow() > 0.0;
        const bool transfer = model.transfer_flow() > 0.0;
        const bool dispatch = valves[3].open && tanks[2].level > suction_level;
        for (std::size_t index = 0U; index < pipes_.size(); ++index) {
            const Line line = pipe_places[index].line;
            const bool flowing = line == Line::supply ? supply
                                 : line == Line::feed ? feed
                                 : line == Line::transfer ? transfer
                                                          : dispatch;
            (*pipes_[index]).set_flowing(flowing);
        }
        // The mix temperature, for the heater's glow: published when it
        // moved, so only the parts reading it repaint.
        const double mix = tanks[1].temperature;
        const gf::BorrowedPointer<gf::Window> shown_in = window();
        if (shown_in != nullptr && std::fabs(mix - published_mix_) >= 0.05) {
            if ((*shown_in).publish_value(mix_temperature_value, mix))
                published_mix_ = mix;
        }
    }

    Equipment equipment_of(const PumpStationSymbol &symbol) const noexcept {
        for (std::size_t index = 0U; index < pumps_.size(); ++index) {
            if (pumps_[index].get() == &symbol)
                return pump_equipment[index];
        }
        for (std::size_t index = 0U; index < valves_.size(); ++index) {
            if (valves_[index].get() == &symbol)
                return valve_equipment[index];
        }
        // The mix tank's action is its heater.
        if (tanks_[1].get() == &symbol)
            return Equipment::h101;
        return Equipment::none;
    }

    void select(PumpStationSymbol *symbol) {
        if (symbol == selected_)
            return;
        if (selected_ != nullptr)
            (*selected_).set_selected(false);
        selected_ = symbol;
        if (selected_ != nullptr)
            (*selected_).set_selected(true);
        shown_states_ = gf::AnatomyStateSet{};
        fill_rules();
        refresh();
    }

    void act_on(PumpStationSymbol &symbol) {
        const Equipment equipment = equipment_of(symbol);
        if (equipment == Equipment::none || !symbol.enabled.read())
            return;
        static_cast<void>((*model_).toggle(equipment));
        sync_symbols();
        refresh();
    }

    void on_command(const gf::ToolStripItemClick &click) {
        if (click.item_id == "station.start")
            static_cast<void>((*model_).start_line());
        else if (click.item_id == "station.stop")
            static_cast<void>((*model_).stop_all());
        else if (click.item_id == "station.acknowledge")
            static_cast<void>((*model_).acknowledge_all());
        else
            return;
        sync_symbols();
        refresh();
    }

    void on_room_chosen(const gf::ToolStripDropDownInvocation &invocation) {
        if (invocation.choice.item_id == "room.daylight")
            static_cast<void>(show_room(PumpStationRoom::daylight));
        else if (invocation.choice.item_id == "room.night")
            static_cast<void>(show_room(PumpStationRoom::night));
    }

    void on_action(gf::ButtonBase &button) {
        static_cast<void>(button);
        if (selected_ != nullptr)
            act_on(*selected_);
    }

    void on_operator_control(bool checked) {
        if (syncing_)
            return;
        for (const std::shared_ptr<PumpSymbol> &pump : pumps_)
            (*pump).enabled = checked;
        for (const std::shared_ptr<ValveSymbol> &valve : valves_)
            (*valve).enabled = checked;
        refresh();
    }

    // The pane's labels and the status bar, each written only when its
    // text changes; the parts and resolved lists when the selected symbol's
    // states changed.
    void refresh() {
        const SyncScope syncing(syncing_);
        const PumpStationModel &model = *model_;
        if (selected_ != nullptr) {
            const Equipment equipment = equipment_of(*selected_);
            set_text(*selected_name_, std::string((*selected_).accessible_name.read()));
            const std::string action = equipment == Equipment::none ? std::string("No action")
                                                                    : model.equipment_action(equipment);
            if ((*action_).text.read() != action)
                (*action_).text = action;
            const bool can_act = equipment != Equipment::none && (*selected_).enabled.read();
            if ((*action_).enabled.read() != can_act)
                (*action_).enabled = can_act;
            const gf::AnatomyStateSet states = (*selected_).anatomy_states();
            if (!(states == shown_states_)) {
                shown_states_ = states;
                set_text(*selected_states_, "Shown: " + state_names(*selected_, states));
                fill_parts();
                fill_resolved();
            }
        }
        const std::string station = "Station time " + clock_text(model.time()) + "    T-102 " +
                                  one_decimal(model.tanks()[1].temperature) + " °C    " +
                                  std::to_string(model.unacknowledged_alarms()) + " alarms unacknowledged";
        if (station != pump_station_status_) {
            pump_station_status_ = station;
            (*status_).set_item_text("status.station", station);
        }
    }

    // Writes a list's rows when they differ from `shown`, the rows it has: a
    // pointer crossing the selected equipment changes few of them, or none.
    static void show_rows(gf::ListView &list, std::vector<gf::ListViewItem> &shown,
                          std::vector<gf::ListViewItem> rows) {
        if (same_rows(shown, rows))
            return;
        shown = std::move(rows);
        list.set_items(shown);
    }

    static void set_text(gf::Label &label, const std::string &text) {
        if (label.text.read() != text)
            label.text = text;
    }

    // The standard states the type declares and holds, and its custom
    // states, as a sheet writes them.
    static std::string state_names(const PumpStationSymbol &symbol, gf::AnatomyStateSet states) {
        std::string names;
        const gf::ControlAnatomy &anatomy = symbol.anatomy();
        for (const gf::AnatomyState state : anatomy.states) {
            if (state == gf::AnatomyState::normal || state == gf::AnatomyState::enabled || !states.contains(state))
                continue;
            names += (names.empty() ? "" : ", ") + kebab(gf::anatomy_state_name(state));
        }
        for (std::size_t index = 0U; index < anatomy.custom_states.size(); ++index) {
            const gf::CustomStateIndex custom{static_cast<std::uint8_t>(index)};
            if (!states.contains(custom))
                continue;
            names += (names.empty() ? "" : ", ") + kebab(anatomy.custom_states[index].name);
        }
        if (names.empty())
            names = "at rest";
        return names;
    }

    void fill_parts() {
        if (selected_ == nullptr || parts_ == nullptr)
            return;
        const PumpStationSymbol &symbol = *selected_;
        const gf::ControlAnatomy &anatomy = symbol.anatomy();
        const gf::PartGeometryBuffer published = symbol.published_parts();
        std::vector<gf::ListViewItem> rows;
        for (std::size_t index = 0U; index < anatomy.parts.size(); ++index) {
            const gf::PartDeclaration &part = anatomy.parts[index];
            gf::ListViewItem row{};
            row.stable_id = "part." + kebab(part.name);
            row.text = kebab(part.name);
            const bool present = index < published.count && published.geometry[index].present;
            row.sub_items = {kebab(gf::part_role_name(part.role)), present ? std::string("present") : std::string("absent")};
            rows.push_back(std::move(row));
        }
        show_rows(*parts_, shown_parts_, std::move(rows));
    }

    void fill_rules() {
        if (selected_ == nullptr || rules_ == nullptr)
            return;
        const std::string type = kebab((*selected_).anatomy().control_id);
        set_text(*rules_caption_, "Rules in " + std::string(room_name(room_)) + " naming " + type);
        collect_rules(sheet_of(active_package()), type, sheet_rules_);
        std::vector<gf::ListViewItem> rows;
        for (std::size_t index = 0U; index < sheet_rules_.size(); ++index) {
            const SheetRule &rule = sheet_rules_[index];
            gf::ListViewItem row{};
            row.stable_id = "rule." + std::to_string(index);
            row.text = std::to_string(rule.line);
            row.sub_items = {rule.selector, rule.declarations};
            rows.push_back(std::move(row));
        }
        (*rules_).set_items(std::move(rows));
    }

    void fill_resolved() {
        if (selected_ == nullptr || resolved_ == nullptr || window() == nullptr)
            return;
        const PumpStationSymbol &symbol = *selected_;
        const gf::ControlAnatomy &anatomy = symbol.anatomy();
        const gf::PartGeometryBuffer published = symbol.published_parts();
        const gf::AnatomyStateSet states = symbol.anatomy_states();
        std::vector<gf::ListViewItem> rows;
        for (std::size_t index = 0U; index < anatomy.parts.size() && index < published.count; ++index) {
            const gf::PartDeclaration &declared = anatomy.parts[index];
            if (declared.role == gf::PartRole::region || !published.geometry[index].present)
                continue;
            gf::PartPaint part{};
            part.role = declared.role;
            part.family = symbol.part_family(declared.name);
            part.bounds = published.geometry[index].drawn_bounds();
            part.states = states;
            part.key.set(gf::PartKey{declared.name, {}, {}});
            const gf::ThemeEngine::PartPlan plan = gf::product::part_plan(symbol, part);
            std::string drawn = "built-in recipe";
            if (plan.drawing == gf::ThemeEngine::PartDrawing::primitive && plan.resolution.primitive != nullptr)
                drawn = kebab((*plan.resolution.primitive).descriptor().name);
            const std::string effect =
                plan.resolution.effect_declared && !plan.resolution.effect.empty() ? kebab(plan.resolution.effect) : "";
            const gf::ControlVisualContext context = gf::part_visual_context(symbol, states);
            const gf::ResolvedControlRecipe recipe =
                gf::product::part_recipe(symbol, part.family, context, states, declared.name);
            gf::ListViewItem row{};
            row.stable_id = "resolved." + kebab(declared.name);
            row.text = kebab(declared.name);
            row.sub_items = {drawn, effect, hex_colour(recipe.recipe().text)};
            rows.push_back(std::move(row));
        }
        // The style properties the type registers, as the active package
        // resolves them for this symbol now: "authored" where a rule sets
        // it, "initial" where none does.
        for (std::size_t index = 0U; index < anatomy.style_properties.size(); ++index) {
            const gf::StylePropertyDeclaration &declared = anatomy.style_properties[index];
            const gf::StyleValue value = gf::product::part_value(symbol, declared.part, declared.name);
            gf::ListViewItem row{};
            row.stable_id = "style." + std::to_string(index);
            row.text = std::string(declared.name);
            row.sub_items = {style_value_text(declared, value), value.authored ? std::string("authored") : std::string("initial"),
                             declared.part.empty() ? std::string("control") : kebab(declared.part)};
            rows.push_back(std::move(row));
        }
        show_rows(*resolved_, shown_resolved_, std::move(rows));
    }

    std::shared_ptr<PumpStationModel> model_{};
    gf::ThemePackage daylight_package_{};
    gf::ThemePackage night_package_{};
    gf::ThemeCompileResult daylight_ = gf::ThemeCompileResult::refused({});
    gf::ThemeCompileResult night_ = gf::ThemeCompileResult::refused({});
    PumpStationRoom room_{PumpStationRoom::daylight};
    std::shared_ptr<gf::ToolStrip> toolbar_{};
    std::shared_ptr<PumpStationBoard> board_{};
    std::shared_ptr<gf::StatusStrip> status_{};
    std::shared_ptr<gf::Panel> side_{};
    std::shared_ptr<gf::Label> selected_name_{};
    std::shared_ptr<gf::Label> selected_states_{};
    std::shared_ptr<gf::Button> action_{};
    std::shared_ptr<gf::CheckBox> operator_control_{};
    std::shared_ptr<gf::ListView> parts_{};
    std::shared_ptr<gf::Label> rules_caption_{};
    std::shared_ptr<gf::ListView> rules_{};
    std::shared_ptr<gf::ListView> resolved_{};
    std::array<std::shared_ptr<ProcessTank>, 3> tanks_{};
    std::array<std::shared_ptr<PumpSymbol>, 2> pumps_{};
    std::array<std::shared_ptr<ValveSymbol>, 4> valves_{};
    std::vector<std::shared_ptr<PipeRun>> pipes_{};
    // Borrowed from the arrays above, which own every symbol.
    PumpStationSymbol *selected_{};
    gf::AnatomyStateSet shown_states_{};
    std::vector<gf::ListViewItem> shown_parts_{};
    std::vector<gf::ListViewItem> shown_resolved_{};
    std::vector<SheetRule> sheet_rules_{};
    std::string pump_station_status_{};
    double published_mix_{-1000.0};
    bool syncing_{};
};

std::shared_ptr<PumpStationEquipment> root_of(gf::Window &window) {
    const std::shared_ptr<PumpStationEquipment> root = std::dynamic_pointer_cast<PumpStationEquipment>(window.find("station.root"));
    return root;
}

} // namespace

gf::ThemePackage pump_station_room_package(PumpStationRoom room) {
    if (room == PumpStationRoom::night)
        return pocket_reference::pump_station_night_theme();
    return pocket_reference::pump_station_daylight_theme();
}

gf::ThemeCompileOptions pump_station_compile_options() {
    gf::ThemeCompileOptions options{};
    options.base = gf::ThemeBase::windows_professional;
    options.controls = stock_and_pump_station_anatomies();
    options.effects = &pump_station_effect_registry();
    options.primitives = &pump_station_primitive_registry();
    const std::array<std::string, 1> &values = published_values();
    options.published_values = std::span<const std::string>(values.data(), values.size());
    return options;
}

std::unique_ptr<gf::Window> make_pump_station_equipment() {
    std::shared_ptr<PumpStationEquipment> root = gf::make_control<PumpStationEquipment>(gf::StableId("station.root"));
    (*root).build();
    std::unique_ptr<gf::Window> window = std::make_unique<gf::Window>(root, pump_station_equipment_size);
    (*root).install_rooms(*window);
    (*window).perform_layout();
    return window;
}

bool show_pump_station_room(gf::Window &window, PumpStationRoom room) {
    const std::shared_ptr<PumpStationEquipment> root = root_of(window);
    if (!root)
        return false;
    const bool shown = (*root).show_room(room);
    return shown;
}

bool advance_pump_station_equipment(gf::Window &window, std::size_t ticks) {
    const std::shared_ptr<PumpStationEquipment> root = root_of(window);
    if (!root)
        return false;
    (*root).advance(ticks);
    return true;
}

} // namespace pocket_reference::exhibits
