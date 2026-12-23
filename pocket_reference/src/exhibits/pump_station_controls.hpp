// SPDX-License-Identifier: MIT
#pragma once
// The pump-station-equipment exhibit's own control types (pump_station_equipment.hpp):
// the equipment of the pump station's line as a program writes it for
// itself, themed with the rest of the window instead of drawn with a
// palette in code. No toolkit ships these; they are the worked example of
// theming an application's own controls (docs/theming-your-own-controls.md
// in the devkit).
//
//   process-tank   a vessel with its liquid at a level, level marks, the
//                  high-level alarm's setpoint mark, a heater; custom states
//                  high-level, low-level, heating
//   pump-symbol    a pump: casing, impeller, ports, status lamp; custom
//                  states running, tripped; Space or Enter toggles it
//   valve-symbol   a valve: body, stem, actuator; custom state
//                  valve-open; Space or Enter opens or closes it
//   pipe-run       a straight run of pipe: wall and bore; custom state
//                  flowing
//
// The tank, the pump and the valve also declare selection-focus, the size
// of their face: an inner focus cue, which is what a sheet may outline,
// painted round the face while the equipment is selected.
//
// Every type declares an anatomy (named parts on the shared part roles,
// the standard states it shows, its custom states), publishes its parts'
// geometry, paints each declared part with its key (paint_declared_parts)
// from the published geometry, follows the framework's states
// (follow_framework_states) and gives assistive technology a name, a role
// and a value. No colour is written here: every part is painted through
// paint_part, and the theme package (themes/pump_station_daylight,
// themes/pump_station_night) gives each part, role and custom state its look.
//
// Style properties (the theme extension): the tank registers
// --wall-thickness (an arrangement: the liquid's rectangle follows it),
// --level-marks, --head-shape and --liquid-colour (animatable, the input
// to the liquid-surface primitive); the pump and the valve register
// --symbol-standard (iso or isa: the outline's drafting convention) and
// --line-weight. Each is read by the control's own routine through
// product::part_value and changes something drawn.
//
// Retained: each control lays out its parts in arrange, from its size, and
// keeps them. A reading (a level, a pump's state) changes values: the
// setter compares, and marks paint (or only states) when something
// changed. Nothing here lays out on a reading, a pointer move or a paint.
#include <gui_forms/anatomy.hpp>
#include <gui_forms/control/control/control.hpp>
#include <gui_forms/control/stable_id/stable_id.hpp>
#include <gui_forms/engine/effect_registry/effect_registry.hpp>
#include <gui_forms/engine/part_painting/part_painting.hpp>
#include <gui_forms/theme/types/control_visual_types.hpp>
#include <gui_forms/types/geometry/geometry.hpp>

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace pocket_reference::exhibits {

class PumpStationSymbol;

// What a symbol tells the exhibit. Borrowed: the exhibit outlives the
// symbols' use of it, or clears it.
class PumpStationSymbolListener {
  public:
    // A primary press on the symbol.
    virtual void symbol_pressed(PumpStationSymbol &symbol) = 0;
    // Space or Enter on a focused symbol that acts (a pump, a valve).
    virtual void symbol_activated(PumpStationSymbol &symbol) = 0;
    // The pointer came over the symbol or left it, or its focus or focus
    // cue changed: anatomy_states already answers the new states.
    virtual void symbol_states_changed(PumpStationSymbol &symbol) = 0;

  protected:
    ~PumpStationSymbolListener() = default;
};

// What the four types share: the tag, the exhibit's selection (shown as
// the standard `selected` state), the listener, the label and focus parts.
class PumpStationSymbol : public gui_forms::Control {
  public:
    PumpStationSymbol(gui_forms::StableId stable_id, std::string tag);

    void set_listener(PumpStationSymbolListener *listener) noexcept { listener_ = listener; }
    [[nodiscard]] const std::string &tag() const & noexcept { return tag_; }
    const std::string &tag() const && = delete;
    // The exhibit's selection: a state change only (invalidate_states).
    void set_selected(bool selected);
    [[nodiscard]] bool selected() const noexcept { return selected_; }
    // Whether Space and Enter act on the symbol.
    [[nodiscard]] virtual bool acts() const noexcept { return false; }
    // The recipe family the routine paints the declared part `part` in
    // (what a theme without rules for it draws), for readers that resolve
    // a part as it is painted (the exhibit's side pane, tests).
    [[nodiscard]] virtual gui_forms::ControlVisualRole part_family(std::string_view part) const noexcept;
    // How many times the symbol has laid out its parts: a reading never
    // adds one (the exhibit's tests hold every symbol to that).
    [[nodiscard]] std::uint64_t layouts() const noexcept { return layouts_; }
    // The published part geometry (fill_part_geometry), one record per
    // declared part, for readers outside the control (the side pane, tests).
    [[nodiscard]] gui_forms::PartGeometryBuffer published_parts() const;

  protected:
    // Counts one layout of the parts; each type's arrange calls it.
    void note_layout() noexcept { layouts_ = layouts_ + 1U; }
    // base_anatomy_states with the selection added.
    [[nodiscard]] gui_forms::AnatomyStateSet symbol_states() const;
    // The text the label part shows, in the label face.
    [[nodiscard]] static gui_forms::FontSpec label_font() noexcept;
    // Paints the label part `geometry` with `text`, aligned in it, and the
    // focus part when the focus cue shows. Both keyed by their declared
    // names.
    void paint_label(gui_forms::Painter &painter, const gui_forms::PartGeometry &geometry, std::string_view text,
                     gui_forms::PartTextAlignment alignment) const;
    void paint_focus(gui_forms::Painter &painter, const gui_forms::PartGeometry &geometry) const;
    // The selection_focus part of the face `face` drawn in `shown`: the cue
    // whose outline marks the selected equipment, in the look of a focus cue.
    [[nodiscard]] static gui_forms::PartGeometry selection_cue(gui_forms::Rect face,
                                                               gui_forms::AnatomyStateSet shown) noexcept;
    // Paints that part round a face of `corner_radius` while the symbol is
    // selected.
    void paint_selection(gui_forms::Painter &painter, const gui_forms::PartGeometry &geometry,
                         double corner_radius) const;

    void on_mouse_enter() override;
    void on_mouse_leave() override;
    void on_focus_changed(bool focused) override;
    void on_focus_cue_changed(bool visible) override;
    void on_mouse_down(gui_forms::MouseEventArgs &arguments) override;
    void on_key_down(gui_forms::KeyEventArgs &arguments) override;

  private:
    void tell_states();

    std::string tag_;
    PumpStationSymbolListener *listener_{};
    std::uint64_t layouts_{};
    bool selected_{};
};

// -- process-tank ----------------------------------------------------------------

struct TankReading final {
    double level{};
    double temperature{};
    double low_alarm{};
    double high_alarm{};
    bool heating{};

    friend bool operator==(const TankReading &left, const TankReading &right) noexcept {
        return left.level == right.level && left.temperature == right.temperature &&
               left.low_alarm == right.low_alarm && left.high_alarm == right.high_alarm &&
               left.heating == right.heating;
    }
};

class ProcessTank final : public PumpStationSymbol {
  public:
    // `heater`: whether the vessel has a heater (its heater part is
    // present).
    ProcessTank(gui_forms::StableId stable_id, std::string tag, bool heater);

    [[nodiscard]] static const gui_forms::ControlAnatomy &tank_anatomy() noexcept;
    void set_reading(const TankReading &reading);
    [[nodiscard]] const TankReading &reading() const & noexcept { return reading_; }
    const TankReading &reading() const && = delete;

    struct Parts final {
        gui_forms::PartGeometry region;
        gui_forms::PartGeometry shell;
        gui_forms::PartGeometry liquid;
        gui_forms::PartGeometry level_marks;
        gui_forms::PartGeometry setpoint_mark;
        gui_forms::PartGeometry heater;
        gui_forms::PartGeometry label;
        gui_forms::PartGeometry focus;
        gui_forms::PartGeometry selection_focus;
    };
    [[nodiscard]] Parts parts() const;

    [[nodiscard]] const gui_forms::ControlAnatomy &anatomy() const noexcept override;
    [[nodiscard]] gui_forms::AnatomyStateSet anatomy_states() const override;
    [[nodiscard]] gui_forms::SemanticDescriptor semantic_descriptor() const override;
    void arrange(gui_forms::Rect final_bounds) override;
    void on_paint(gui_forms::Painter &painter, gui_forms::Rect local_damage) override;

  protected:
    void publish_part_geometry(std::span<gui_forms::PartGeometry> geometry) const override;

  private:
    // The kept layout, made in arrange from the client size.
    struct Layout final {
        gui_forms::Rect client{};
        gui_forms::Rect shell{};
        // Where the liquid may stand: the shell inside its wall and below
        // its head.
        gui_forms::Rect vessel{};
        gui_forms::Rect marks{};
        gui_forms::Rect label{};
        double head{};
    };
    // The shell's inside, its wall taken off all round, and the rounding of
    // its corners: what the liquid is clipped to.
    struct Interior final {
        gui_forms::Rect bounds{};
        double radius{};
    };
    // The corner radius the shell is drawn with under `head`, the resolved
    // --head-shape; a cone's outline is its own path, square at the foot.
    [[nodiscard]] double shell_radius(std::uint32_t head) const noexcept;
    [[nodiscard]] Interior interior(std::uint32_t head) const noexcept;
    [[nodiscard]] double level_y(double percent) const noexcept;
    [[nodiscard]] std::string label_text() const;

    TankReading reading_{};
    Layout layout_{};
    bool heater_{};
};

// -- pump-symbol -----------------------------------------------------------------

struct PumpReading final {
    bool running{};
    bool tripped{};
    double speed{};

    friend bool operator==(const PumpReading &left, const PumpReading &right) noexcept {
        return left.running == right.running && left.tripped == right.tripped && left.speed == right.speed;
    }
};

class PumpSymbol final : public PumpStationSymbol {
  public:
    PumpSymbol(gui_forms::StableId stable_id, std::string tag);

    [[nodiscard]] static const gui_forms::ControlAnatomy &pump_anatomy() noexcept;
    void set_reading(const PumpReading &reading);
    [[nodiscard]] const PumpReading &reading() const & noexcept { return reading_; }
    const PumpReading &reading() const && = delete;
    [[nodiscard]] bool acts() const noexcept override { return true; }
    // The lamp's effect as the theme selected it, for the side pane and
    // tests: the name asked for, who asked and the load checks' verdict.
    [[nodiscard]] const gui_forms::EffectSelection &effect_selection() const & noexcept { return selection_; }
    const gui_forms::EffectSelection &effect_selection() const && = delete;
    [[nodiscard]] const gui_forms::EffectInstance &effect_instance() const noexcept { return effect_; }

    struct Parts final {
        gui_forms::PartGeometry region;
        gui_forms::PartGeometry casing;
        gui_forms::PartGeometry ports;
        gui_forms::PartGeometry impeller;
        gui_forms::PartGeometry lamp;
        gui_forms::PartGeometry label;
        gui_forms::PartGeometry focus;
        gui_forms::PartGeometry selection_focus;
    };
    [[nodiscard]] Parts parts() const;

    [[nodiscard]] const gui_forms::ControlAnatomy &anatomy() const noexcept override;
    [[nodiscard]] gui_forms::AnatomyStateSet anatomy_states() const override;
    [[nodiscard]] gui_forms::SemanticDescriptor semantic_descriptor() const override;
    void arrange(gui_forms::Rect final_bounds) override;
    void on_paint(gui_forms::Painter &painter, gui_forms::Rect local_damage) override;
    bool on_ambient_frame(gui_forms::FrameTime now) override;

  protected:
    void publish_part_geometry(std::span<gui_forms::PartGeometry> geometry) const override;
    void on_detached_from_window() noexcept override;

  private:
    struct Layout final {
        gui_forms::Rect client{};
        gui_forms::Rect casing{};
        gui_forms::Rect impeller{};
        gui_forms::Rect lamp{};
        gui_forms::Rect lens{};
        gui_forms::Rect label{};
    };
    // The ports' two pieces, `weight` (the resolved --line-weight) giving
    // their thickness; laid at the kept casing.
    struct Ports final {
        gui_forms::Rect inlet{};
        gui_forms::Rect outlet{};
    };
    [[nodiscard]] double port_weight() const;
    [[nodiscard]] Ports ports_at(double weight) const noexcept;
    // The lamp part as painted (its key, role, family and states).
    [[nodiscard]] gui_forms::PartPaint lamp_part(const gui_forms::PartGeometry &lamp) const;
    // Attaches the effect the theme names for the lamp in its present
    // states (or detaches it), checked against the pump station's registry.
    void sync_effect(const gui_forms::PartPaint &lamp);
    [[nodiscard]] bool effect_moves() const noexcept;
    void update_ambient(bool painting);
    [[nodiscard]] std::string label_text() const;

    PumpReading reading_{};
    Layout layout_{};
    gui_forms::EffectInstance effect_{};
    gui_forms::EffectSelection selection_{};
    gui_forms::EffectColours effect_colours_{};
    // Paints counted against the ambient frames that saw them: a frame
    // with no paint since the last one drops the effect from the clock.
    std::uint64_t effect_paints_{};
    std::uint64_t effect_paints_seen_{~std::uint64_t{0}};
};

// -- valve-symbol ----------------------------------------------------------------

class ValveSymbol final : public PumpStationSymbol {
  public:
    ValveSymbol(gui_forms::StableId stable_id, std::string tag);

    [[nodiscard]] static const gui_forms::ControlAnatomy &valve_anatomy() noexcept;
    void set_open(bool open);
    [[nodiscard]] bool open() const noexcept { return open_; }
    [[nodiscard]] bool acts() const noexcept override { return true; }

    struct Parts final {
        gui_forms::PartGeometry region;
        gui_forms::PartGeometry body;
        gui_forms::PartGeometry stem;
        gui_forms::PartGeometry actuator;
        gui_forms::PartGeometry label;
        gui_forms::PartGeometry focus;
        gui_forms::PartGeometry selection_focus;
    };
    [[nodiscard]] Parts parts() const;

    [[nodiscard]] const gui_forms::ControlAnatomy &anatomy() const noexcept override;
    [[nodiscard]] gui_forms::AnatomyStateSet anatomy_states() const override;
    [[nodiscard]] gui_forms::SemanticDescriptor semantic_descriptor() const override;
    void arrange(gui_forms::Rect final_bounds) override;
    void on_paint(gui_forms::Painter &painter, gui_forms::Rect local_damage) override;

  protected:
    void publish_part_geometry(std::span<gui_forms::PartGeometry> geometry) const override;

  private:
    struct Layout final {
        gui_forms::Rect client{};
        gui_forms::Rect body{};
        gui_forms::Rect actuator{};
        gui_forms::Rect label{};
    };

    // The stem at `weight` (the resolved --line-weight): twice it across.
    [[nodiscard]] gui_forms::Rect stem_at(double weight) const noexcept;

    Layout layout_{};
    bool open_{};
};

// -- pipe-run --------------------------------------------------------------------

class PipeRun final : public PumpStationSymbol {
  public:
    // Horizontal when wider than tall, else vertical.
    explicit PipeRun(gui_forms::StableId stable_id);

    [[nodiscard]] static const gui_forms::ControlAnatomy &pipe_anatomy() noexcept;
    void set_flowing(bool flowing);
    [[nodiscard]] bool flowing() const noexcept { return flowing_; }

    struct Parts final {
        gui_forms::PartGeometry region;
        gui_forms::PartGeometry wall;
        gui_forms::PartGeometry bore;
    };
    [[nodiscard]] Parts parts() const;

    [[nodiscard]] const gui_forms::ControlAnatomy &anatomy() const noexcept override;
    [[nodiscard]] gui_forms::AnatomyStateSet anatomy_states() const override;
    [[nodiscard]] gui_forms::SemanticDescriptor semantic_descriptor() const override;
    [[nodiscard]] bool hit_test_local(gui_forms::Point local_point) const override;
    void arrange(gui_forms::Rect final_bounds) override;
    void on_paint(gui_forms::Painter &painter, gui_forms::Rect local_damage) override;

  protected:
    void publish_part_geometry(std::span<gui_forms::PartGeometry> geometry) const override;

  private:
    gui_forms::Rect wall_{};
    gui_forms::Rect bore_{};
    bool flowing_{};
};

// The four anatomies, for ApplicationThemeConfig::controls and
// ThemeCompileOptions::controls. Static storage.
[[nodiscard]] std::span<const gui_forms::ControlAnatomy> pump_station_control_anatomies() noexcept;
// The stock control anatomies followed by the pump station's: what the exhibit's
// packages compile with. Static storage.
[[nodiscard]] std::span<const gui_forms::ControlAnatomy> stock_and_pump_station_anatomies();

} // namespace pocket_reference::exhibits
