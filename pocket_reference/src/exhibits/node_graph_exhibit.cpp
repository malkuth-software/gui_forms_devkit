// SPDX-License-Identifier: MIT
#include "node_graph_exhibit.hpp"

#include "exhibit_parts.hpp"
#include "node_dataflow.hpp"

#include <gui_forms/animation/animation_timer/animation_timer.hpp>
#include <gui_forms/controls/button.hpp>
#include <gui_forms/controls/combo_box.hpp>
#include <gui_forms/controls/list_view.hpp>
#include <gui_forms/controls/node_canvas.hpp>
#include <gui_forms/controls/node_graph.hpp>
#include <gui_forms/controls/numeric_up_down.hpp>
#include <gui_forms/controls/panel.hpp>
#include <gui_forms/controls/status_strip.hpp>
#include <gui_forms/controls/tool_strip.hpp>
#include <gui_forms/dirty.hpp>
#include <gui_forms/event/delegate/delegate.hpp>
#include <gui_forms/event/event/event.hpp>
#include <gui_forms/scene/scene_view/scene_view.hpp>
#include <gui_forms/theme/familiar_themes/familiar_themes.hpp>
#include <gui_forms/types/paint_marks/paint_marks.hpp>
#include <gui_forms/types/painter/painter.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <stxlib/optional.hpp>
#include <utility>
#include <vector>

namespace pocket_reference::exhibits {
namespace {

constexpr std::chrono::milliseconds frame_interval{33};
constexpr double frame_seconds = 0.033;
// The value list follows every tenth frame.
constexpr std::uint64_t list_period = 10U;
constexpr std::size_t history_capacity = 180U;
constexpr double inspector_width = 320.0;
constexpr double bar_height = 28.0;
constexpr double status_height = 24.0;

// macOS-style inks for the drawn parts (the stock controls take the theme).
constexpr gf::Color mac_ink = gf::Color::rgba(29, 29, 31);
constexpr gf::Color mac_soft = gf::Color::rgba(110, 110, 115);
constexpr gf::Color mac_line = gf::Color::rgba(210, 210, 215);
constexpr gf::Color mac_fill = gf::Color::rgba(246, 246, 248);
constexpr gf::Color mac_blue = gf::Color::rgba(0, 122, 255);

std::uint8_t unit_byte(double unit) noexcept {
    return static_cast<std::uint8_t>(std::lround(std::clamp(unit, 0.0, 1.0) * 255.0));
}

gf::Color colour_of(const std::array<double, 3> &rgb) noexcept {
    return gf::Color::rgba(unit_byte(rgb[0]), unit_byte(rgb[1]), unit_byte(rgb[2]));
}

// The opening graph: which kind, key, title, where, and its value.
struct OpeningNode final {
    std::string_view kind;
    std::string_view key;
    std::string_view title;
    double x;
    double y;
    std::string_view value;
};

constexpr std::array<OpeningNode, 15> opening_nodes{{
    {"time", "time", "Time", 16.0, 32.0, {}},
    {"value", "hue-rate", "Hue rate (Hz)", 16.0, 192.0, "0.1"},
    {"value", "pulse-rate", "Pulse rate (Hz)", 16.0, 352.0, "1.5"},
    {"oscillator", "hue-wave", "Hue wave", 216.0, 96.0, {}},
    {"oscillator", "pulse", "Pulse", 216.0, 352.0, {}},
    {"remap", "hue", "Remap to 0..1", 416.0, 64.0, {}},
    {"value", "saturation", "Saturation", 416.0, 192.0, "0.75"},
    {"value", "depth", "Depth", 216.0, 512.0, "0.2"},
    {"multiply", "pulse-depth", "Multiply", 416.0, 352.0, {}},
    {"value", "base", "Base", 416.0, 512.0, "0.7"},
    {"add", "brightness", "Brightness", 616.0, 352.0, {}},
    {"hsv", "colour", "HSV colour", 616.0, 96.0, {}},
    {"colour-output", "colour-out", "Colour output", 816.0, 112.0, {}},
    {"signal-output", "signal-out", "Signal output", 816.0, 352.0, {}},
    {"multiply", "unfinished", "Multiply (unfinished)", 816.0, 512.0, {}},
}};

struct OpeningLink final {
    std::size_t from;
    std::uint16_t from_port;
    std::size_t to;
    std::uint16_t to_port;
};

constexpr std::array<OpeningLink, 15> opening_links{{
    {0U, 0U, 3U, 0U},  {1U, 0U, 3U, 1U},  {0U, 0U, 4U, 0U},  {2U, 0U, 4U, 1U},  {3U, 2U, 5U, 0U},
    {4U, 2U, 8U, 0U},  {7U, 0U, 8U, 1U},  {8U, 2U, 10U, 0U}, {9U, 0U, 10U, 1U}, {5U, 1U, 11U, 0U},
    {6U, 0U, 11U, 1U}, {10U, 2U, 11U, 2U}, {11U, 3U, 12U, 0U}, {4U, 2U, 13U, 0U}, {10U, 2U, 14U, 0U},
}};

class FrameListener {
  public:
    virtual void advance(double seconds) = 0;

  protected:
    ~FrameListener() = default;
};

// -- the preview -----------------------------------------------------------------

class OutputPreview final : public gf::Control {
  public:
    explicit OutputPreview(gf::StableId stable_id) : gf::Control(std::move(stable_id)) {}

    void set_listener(FrameListener *listener) noexcept { listener_ = listener; }
    [[nodiscard]] bool playing() const noexcept { return playing_; }

    void set_playing(bool playing) {
        if (playing_ == playing)
            return;
        playing_ = playing;
        if (playing_)
            start_timer();
        else
            timer_.stop();
    }

    // The outputs now; `record` adds the signal to the history (a frame).
    void show(const FlowValue &colour, const FlowValue &signal, bool record) {
        colour_ = colour;
        signal_ = signal;
        if (record) {
            if (history_.size() == history_capacity)
                history_.erase(history_.begin());
            history_.push_back(signal.valid ? signal.number : 0.0);
        }
        invalidate(gf::Dirty::paint);
    }

    void clear_history() {
        history_.clear();
        invalidate(gf::Dirty::paint);
    }

    void on_attached_to_window() override {
        gf::Control::on_attached_to_window();
        if (playing_)
            start_timer();
    }

    void on_detached_from_window() noexcept override {
        gf::Control::on_detached_from_window();
        timer_.stop();
    }

    [[nodiscard]] bool paint_depends_on_size() const noexcept override { return true; }

    void on_paint(gf::Painter &painter, gf::Rect local_damage) override {
        static_cast<void>(local_damage);
        timer_.note_painted();
        const gf::Rect client = client_rectangle();
        painter.fill_rounded_rect(client, 8.0, mac_fill);
        painter.stroke_rounded_rect(client, 8.0, mac_line, 1.0);
        const gf::FontSpec caption = drawn_font(gf::FontRole::control, 11.0, 600);
        const gf::FontSpec value = drawn_font(gf::FontRole::monospace, 11.0);
        // The colour output: a swatch.
        const gf::Rect swatch{client.x + 12.0, client.y + 30.0, 96.0, client.height - 42.0};
        painter.draw_text_utf8(gf::Point{client.x + 12.0, client.y + 20.0}, "Colour", caption, mac_soft);
        if (colour_.valid) {
            painter.fill_rounded_rect(swatch, 6.0, colour_of(colour_.rgb));
        } else {
            painter.fill_rounded_rect(swatch, 6.0, gf::Color::rgba(255, 255, 255));
            painter.draw_line(gf::Point{swatch.x, swatch.y + swatch.height}, gf::Point{swatch.x + swatch.width, swatch.y},
                              gf::Color::rgba(255, 59, 48), 1.5);
        }
        painter.stroke_rounded_rect(swatch, 6.0, mac_line, 1.0);
        // retained-mode: allow unguarded-text-flow (formats one value; no text is flowed or wrapped)
        const std::string colour_text = flow_value_text(colour_);
        painter.draw_text_utf8(gf::Point{swatch.x, client.y + client.height - 4.0}, colour_text, value, mac_ink);
        // The signal output: its last six seconds.
        const gf::Rect plot{swatch.x + swatch.width + 16.0, client.y + 30.0,
                            std::max(20.0, client.width - swatch.width - 40.0), client.height - 42.0};
        painter.draw_text_utf8(gf::Point{plot.x, client.y + 20.0}, "Signal", caption, mac_soft);
        painter.fill_rounded_rect(plot, 6.0, gf::Color::rgba(255, 255, 255));
        painter.draw_line(gf::Point{plot.x, plot.y + plot.height / 2.0},
                          gf::Point{plot.x + plot.width, plot.y + plot.height / 2.0}, mac_line, 1.0);
        if (history_.size() >= 2U) {
            points_.clear();
            const double step = plot.width / static_cast<double>(history_capacity - 1U);
            const double start = plot.x + plot.width - step * static_cast<double>(history_.size() - 1U);
            for (std::size_t index = 0U; index < history_.size(); ++index) {
                const double level = std::clamp(history_[index], -1.2, 1.2) / 1.2;
                points_.push_back(gf::Point{start + step * static_cast<double>(index),
                                            plot.y + plot.height / 2.0 - level * (plot.height / 2.0 - 4.0)});
            }
            gf::StrokeStyle line{};
            line.color = mac_blue;
            line.width = 1.75;
            line.join = gf::StrokeJoin::round;
            painter.stroke_polyline(points_, line);
        }
        painter.stroke_rounded_rect(plot, 6.0, mac_line, 1.0);
        // retained-mode: allow unguarded-text-flow (formats one value; no text is flowed or wrapped)
        const std::string signal_text = flow_value_text(signal_);
        painter.draw_text_utf8(gf::Point{plot.x, client.y + client.height - 4.0}, signal_text, value, mac_ink);
    }

  private:
    struct Tick final {
        std::weak_ptr<OutputPreview> preview;
        gf::AnimationTickResult operator()(gf::FrameTime now) const {
            static_cast<void>(now);
            const std::shared_ptr<OutputPreview> live = preview.lock();
            if (!live)
                return gf::AnimationTickResult::unchanged;
            if ((*live).listener_ != nullptr)
                (*(*live).listener_).advance(frame_seconds);
            return gf::AnimationTickResult::damaged;
        }
    };

    void start_timer() {
        if (attached_window() == nullptr)
            return;
        const std::shared_ptr<OutputPreview> self = std::static_pointer_cast<OutputPreview>(shared_from_this());
        timer_.start(*this, frame_interval, Tick{self});
    }

    FrameListener *listener_{};
    gf::AnimationTimer timer_{};
    FlowValue colour_{};
    FlowValue signal_{};
    std::vector<double> history_{};
    std::vector<gf::Point> points_{};
    bool playing_{true};
};

// -- the exhibit -----------------------------------------------------------------

class SyncScope final {
  public:
    explicit SyncScope(bool &flag) noexcept : flag_(flag) { flag_ = true; }
    ~SyncScope() { flag_ = false; }
    SyncScope(const SyncScope &) = delete;
    SyncScope &operator=(const SyncScope &) = delete;

  private:
    bool &flag_;
};

class NodeGraphExhibit final : public gf::Panel, public FrameListener {
  public:
    explicit NodeGraphExhibit(gf::StableId stable_id) : gf::Panel(std::move(stable_id)) {}

    ~NodeGraphExhibit() override {
        // The canvas may outlive this panel in a window's tree: it must not
        // keep a borrow of graph_ or a target in this object.
        detach();
    }

    NodeGraphExhibit(const NodeGraphExhibit &) = delete;
    NodeGraphExhibit &operator=(const NodeGraphExhibit &) = delete;

    void build() {
        const double width = node_graph_size.width;
        const double height = node_graph_size.height;
        set_theme_override(gf::familiar_theme(gf::FamiliarTheme::macos_style));
        build_graph();

        toolbar_ = gf::make_control<gf::ToolStrip>(gf::StableId("graph.commands"));
        std::vector<gf::ToolStripItemSpec> commands;
        commands.push_back(tool_item("graph.play", gf::ToolStripItemKind::button, "Pause"));
        commands.push_back(tool_item("graph.restart", gf::ToolStripItemKind::button, "Restart time"));
        commands.push_back(tool_item("graph.separator", gf::ToolStripItemKind::separator, ""));
        commands.push_back(tool_item("graph.frame", gf::ToolStripItemKind::button, "Frame all"));
        (*toolbar_).set_items(std::move(commands));
        (*toolbar_).anchor = anchor_top_wide;
        add_at(*this, toolbar_, gf::Rect{0.0, 0.0, width, bar_height});

        canvas_ = gf::make_control<gf::NodeCanvas>(gf::StableId("graph.canvas"));
        (*canvas_).accessible_name = "Dataflow graph";
        (*canvas_).anchor = anchor_all;
        add_at(*this, canvas_, gf::Rect{0.0, bar_height, width - inspector_width, height - bar_height - status_height});
        build_inspector(width, height);

        status_ = gf::make_control<gf::StatusStrip>(gf::StableId("graph.status"));
        std::vector<gf::ToolStripItemSpec> status;
        gf::ToolStripItemSpec counts = tool_item("status.counts", gf::ToolStripItemKind::label, "");
        counts.spring = true;
        status.push_back(std::move(counts));
        status.push_back(tool_item("status.time", gf::ToolStripItemKind::label, ""));
        (*status_).set_items(std::move(status));
        (*status_).anchor = anchor_bottom_wide;
        add_at(*this, status_, gf::Rect{0.0, height - status_height, width, status_height});

        (*canvas_).set_graph(&graph_);
        gf::NodeCanvasCallbacks callbacks{};
        callbacks.paint_body = gf::Delegate<gf::NodeBodyPaint &>::bind<NodeGraphExhibit, &NodeGraphExhibit::paint_body>(*this);
        (*canvas_).set_callbacks(callbacks);
        static_cast<void>((*canvas_).set_view(gf::SceneViewTransform{gf::WorldPoint{-8.0, -8.0}, 0.8}));
        (*preview_).set_listener(this);
        gf::on((*canvas_).selection_changed(), *this, &NodeGraphExhibit::on_selection);
        gf::on((*canvas_).graph_edited(), *this, &NodeGraphExhibit::on_edited);
        gf::on((*toolbar_).item_clicked(), *this, &NodeGraphExhibit::on_command);
        gf::on((*value_).value_changed(), *this, &NodeGraphExhibit::on_value);
        gf::on((*add_).clicked(), *this, &NodeGraphExhibit::on_add);
        reevaluate(false);
        show_selection();
    }

    // A frame: time moves on, the graph is evaluated again, and what shows
    // values repaints.
    void advance(double seconds) override {
        time_ += seconds;
        ++frames_;
        result_ = evaluate_flow(graph_, time_);
        show_outputs(true);
        (*canvas_).invalidate(gf::Dirty::paint);
        if (frames_ % list_period == 0U) {
            update_values();
            update_status();
        }
    }

  protected:
    void on_dispose() noexcept override {
        detach();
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

    void detach() noexcept {
        if (canvas_) {
            (*canvas_).set_callbacks(gf::NodeCanvasCallbacks{});
            (*canvas_).set_graph(nullptr);
        }
        if (preview_)
            (*preview_).set_listener(nullptr);
    }

    // The opening graph, with no undo history: the first undo is the user's.
    void build_graph() {
        std::array<gf::NodeId, opening_nodes.size()> made{};
        for (std::size_t index = 0U; index < opening_nodes.size(); ++index) {
            const OpeningNode &node = opening_nodes[index];
            const FlowKind *kind = find_flow_kind(node.kind);
            if (kind == nullptr)
                continue;
            const gf::GraphResult added =
                graph_.add_node(flow_node(*kind, std::string(node.key), node.x, node.y, node.title, node.value));
            if (added.status == gf::GraphStatus::ok)
                made[index] = added.node;
        }
        for (const OpeningLink &link : opening_links) {
            const gf::PortRef from{made[link.from], gf::PortIndex{link.from_port}};
            const gf::PortRef to{made[link.to], gf::PortIndex{link.to_port}};
            static_cast<void>(graph_.connect(from, to));
        }
        static_cast<void>(graph_.clear_undo());
    }

    void build_inspector(double width, double height) {
        inspector_ = gf::make_control<gf::Panel>(gf::StableId("graph.inspector"));
        (*inspector_).anchor = anchor_right_tall;
        add_at(*this, inspector_,
               gf::Rect{width - inspector_width, bar_height, inspector_width, height - bar_height - status_height});
        gf::Panel &panel = *inspector_;
        const double left = 14.0;
        const double inner = inspector_width - 28.0;
        add_at(panel, make_label("graph.selected.caption", "Selected node", 12.0, 700), gf::Rect{left, 12.0, inner, 20.0});
        selected_title_ = make_label("graph.selected.title", "", 12.0);
        add_at(panel, selected_title_, gf::Rect{left, 36.0, inner, 20.0});
        selected_kind_ = make_label("graph.selected.kind", "", 11.0);
        add_at(panel, selected_kind_, gf::Rect{left, 58.0, inner, 18.0});
        add_at(panel, make_label("graph.value.caption", "Value", 12.0), gf::Rect{left, 88.0, 80.0, 20.0});
        value_ = gf::make_control<gf::NumericUpDown>(gf::StableId("graph.value"));
        (*value_).accessible_name = "Value of the selected value node";
        (*value_).minimum = -10.0;
        (*value_).maximum = 10.0;
        (*value_).increment = 0.05;
        (*value_).decimal_places = 2;
        (*value_).enabled = false;
        add_at(panel, value_, gf::Rect{left + 84.0, 84.0, 110.0, 26.0});

        add_at(panel, make_label("graph.outputs.caption", "Outputs", 12.0, 700), gf::Rect{left, 124.0, inner, 20.0});
        preview_ = gf::make_control<OutputPreview>(gf::StableId("graph.preview"));
        (*preview_).accessible_name = "Output preview";
        add_at(panel, preview_, gf::Rect{left, 148.0, inner, 170.0});

        add_at(panel, make_label("graph.values.caption", "Values", 12.0, 700), gf::Rect{left, 330.0, inner, 20.0});
        values_ = gf::make_control<gf::ListView>(gf::StableId("graph.values"));
        (*values_).accessible_name = "Node values";
        (*values_).view = gf::ListViewView::details;
        (*values_).full_row_select = true;
        (*values_).set_columns({gf::ListViewColumn{"node", "Node", 180.0, gf::ListViewAlignment::left},
                                gf::ListViewColumn{"value", "Value", 90.0, gf::ListViewAlignment::right}});
        (*values_).anchor = anchor_right_tall;
        add_at(panel, values_, gf::Rect{left, 354.0, inner, height - bar_height - status_height - 354.0 - 120.0});

        const double add_y = height - bar_height - status_height - 108.0;
        std::shared_ptr<gf::Label> add_caption = make_label("graph.add.caption", "Add node", 12.0, 700);
        (*add_caption).anchor = anchor_bottom_right;
        add_at(panel, add_caption, gf::Rect{left, add_y, inner, 20.0});
        kinds_ = gf::make_control<gf::ComboBox>(gf::StableId("graph.add.kind"));
        (*kinds_).accessible_name = "Kind of node to add";
        (*kinds_).drop_down_style = gf::ComboBoxStyle::drop_down_list;
        std::vector<std::string> names;
        for (const FlowKind &kind : flow_kinds())
            names.emplace_back(kind.title);
        (*kinds_).items = std::move(names);
        (*kinds_).selected_index = stxlib::Optional<std::size_t>::of(2U);
        (*kinds_).anchor = anchor_bottom_right;
        add_at(panel, kinds_, gf::Rect{left, add_y + 24.0, inner - 100.0, 26.0});
        add_ = gf::make_control<gf::Button>(gf::StableId("graph.add"), "Add");
        (*add_).anchor = anchor_bottom_right;
        add_at(panel, add_, gf::Rect{left + inner - 92.0, add_y + 23.0, 92.0, 28.0});
        std::shared_ptr<gf::Label> help_one =
            make_label("graph.help.1", "Drag from a port to link; drag across links to cut.", 11.0);
        (*help_one).anchor = anchor_bottom_right;
        add_at(panel, help_one, gf::Rect{left, add_y + 62.0, inner, 18.0});
        std::shared_ptr<gf::Label> help_two =
            make_label("graph.help.2", "Delete removes the selection; undo puts it back.", 11.0);
        (*help_two).anchor = anchor_bottom_right;
        add_at(panel, help_two, gf::Rect{left, add_y + 80.0, inner, 18.0});
    }

    // -- evaluation --------------------------------------------------------------

    // After an edit: values, lamps and flowing links. The lamps and links
    // change only here, never per frame.
    void reevaluate(bool from_edit) {
        result_ = evaluate_flow(graph_, time_);
        const bool lamps = apply_flow_lamps(graph_, result_);
        const std::span<const gf::LinkRecord> links = graph_.link_slots();
        for (std::size_t slot = 0U; slot < links.size(); ++slot) {
            if (!links[slot].live)
                continue;
            const gf::LinkId id{static_cast<std::uint32_t>(slot), links[slot].generation};
            const bool flowing = (*preview_).playing() && slot < result_.flowing.size() && result_.flowing[slot];
            if ((*canvas_).link_flowing(id) != flowing)
                static_cast<void>((*canvas_).set_link_flowing(id, flowing));
        }
        if (lamps || from_edit)
            (*canvas_).refresh();
        show_outputs(false);
        update_values();
        update_status();
    }

    [[nodiscard]] FlowValue output_value(std::string_view kind) const {
        const std::span<const gf::NodeRecord> nodes = graph_.node_slots();
        for (std::size_t slot = 0U; slot < nodes.size(); ++slot) {
            if (nodes[slot].live && nodes[slot].kind == kind && slot < result_.values.size())
                return result_.values[slot];
        }
        return FlowValue{};
    }

    void show_outputs(bool record) {
        (*preview_).show(output_value("colour-output"), output_value("signal-output"), record);
    }

    void paint_body(gf::NodeBodyPaint &body) {
        if (body.painter == nullptr || body.body.height < 10.0 || body.node.index >= result_.values.size())
            return;
        gf::Painter &painter = *body.painter;
        const FlowValue &value = result_.values[body.node.index];
        const gf::Rect area = body.body;
        const double size = std::max(6.0, 11.0 * body.zoom);
        const gf::FontSpec font = drawn_font(gf::FontRole::monospace, size);
        const double baseline = area.y + area.height - std::max(4.0, 9.0 * body.zoom);
        double x = area.x + 10.0 * body.zoom;
        if (value.valid && value.colour) {
            const double side = std::max(6.0, 14.0 * body.zoom);
            const gf::Rect chip{x, baseline - side + 2.0 * body.zoom, side, side};
            painter.fill_rounded_rect(chip, 3.0 * body.zoom, colour_of(value.rgb));
            painter.stroke_rounded_rect(chip, 3.0 * body.zoom, mac_line, 1.0);
            x += side + 6.0 * body.zoom;
        }
        painter.draw_text_utf8(gf::Point{x, baseline}, flow_value_text(value), font, value.valid ? mac_ink : mac_soft);
    }

    // -- the inspector -----------------------------------------------------------

    [[nodiscard]] const gf::NodeRecord *selected_node() const {
        const std::span<const gf::NodeId> chosen = (*canvas_).selection();
        if (chosen.size() != 1U)
            return nullptr;
        return graph_.node(chosen.front());
    }

    void show_selection() {
        const gf::NodeRecord *node = selected_node();
        const SyncScope syncing(syncing_);
        if (node == nullptr) {
            const std::size_t count = (*canvas_).selection().size();
            set_text(*selected_title_, count == 0U ? "Nothing selected" : std::to_string(count) + " nodes selected");
            set_text(*selected_kind_, "Click a node to inspect it.");
            if ((*value_).enabled.read())
                (*value_).enabled = false;
            return;
        }
        const FlowKind *kind = find_flow_kind((*node).kind);
        set_text(*selected_title_, (*node).title);
        set_text(*selected_kind_, std::string(kind != nullptr ? (*kind).title : std::string_view((*node).kind)) +
                                      " · " + (*node).key);
        const bool editable = (*node).kind == "value";
        if ((*value_).enabled.read() != editable)
            (*value_).enabled = editable;
        if (editable) {
            const double number = std::clamp(flow_node_number(*node), -10.0, 10.0);
            if ((*value_).value.read() != number)
                (*value_).value = number;
        }
    }

    void update_values() {
        const std::span<const gf::NodeRecord> nodes = graph_.node_slots();
        std::vector<std::string> texts;
        for (std::size_t slot = 0U; slot < nodes.size(); ++slot) {
            if (!nodes[slot].live)
                continue;
            texts.push_back(nodes[slot].title);
            texts.push_back(slot < result_.values.size() ? flow_value_text(result_.values[slot]) : "-");
        }
        if (texts == value_texts_)
            return;
        std::vector<gf::ListViewItem> rows;
        std::size_t text = 0U;
        for (std::size_t slot = 0U; slot < nodes.size(); ++slot) {
            if (!nodes[slot].live)
                continue;
            gf::ListViewItem row{};
            row.stable_id = "value." + nodes[slot].key;
            row.text = texts[text];
            row.sub_items = {texts[text + 1U]};
            text += 2U;
            rows.push_back(std::move(row));
        }
        (*values_).set_items(std::move(rows));
        value_texts_ = std::move(texts);
    }

    void update_status() {
        std::string counts = std::to_string(graph_.node_count()) + " nodes, " + std::to_string(graph_.link_count()) +
                             " links";
        if (result_.unlinked_inputs > 0U)
            counts += "; " + std::to_string(result_.unlinked_inputs) +
                      (result_.unlinked_inputs == 1U ? " input unlinked" : " inputs unlinked");
        if (result_.cyclic_nodes > 0U)
            counts += "; " + std::to_string(result_.cyclic_nodes) + " nodes on a cycle";
        if (counts != counts_text_) {
            counts_text_ = counts;
            (*status_).set_item_text("status.counts", counts);
        }
        std::array<char, 32> time{};
        std::snprintf(time.data(), time.size(), "t = %.1f s%s", time_, (*preview_).playing() ? "" : " (paused)");
        const std::string time_text(time.data());
        if (time_text != time_text_) {
            time_text_ = time_text;
            (*status_).set_item_text("status.time", time_text);
        }
    }

    static void set_text(gf::Label &label, const std::string &text) {
        if (label.text.read() != text)
            label.text = text;
    }

    // -- events ------------------------------------------------------------------

    void on_selection(const gf::NodeCanvasSelection &selection) {
        static_cast<void>(selection);
        show_selection();
    }

    void on_edited(const gf::NodeGraphEdited &edited) {
        static_cast<void>(edited);
        reevaluate(false);
        show_selection();
    }

    void on_command(const gf::ToolStripItemClick &click) {
        if (click.item_id == "graph.play") {
            const bool playing = !(*preview_).playing();
            (*preview_).set_playing(playing);
            (*toolbar_).set_item_text("graph.play", playing ? "Pause" : "Play");
            reevaluate(false);
        } else if (click.item_id == "graph.restart") {
            time_ = 0.0;
            (*preview_).clear_history();
            reevaluate(false);
            (*canvas_).invalidate(gf::Dirty::paint);
        } else if (click.item_id == "graph.frame") {
            (*canvas_).frame_all();
        }
    }

    void on_value(double number) {
        if (syncing_)
            return;
        const std::span<const gf::NodeId> chosen = (*canvas_).selection();
        if (chosen.size() != 1U)
            return;
        std::array<char, 32> text{};
        std::snprintf(text.data(), text.size(), "%.2f", number);
        static_cast<void>(graph_.set_property(chosen.front(), "value", text.data()));
        reevaluate(true);
    }

    void on_add(gf::ButtonBase &button) {
        static_cast<void>(button);
        const stxlib::Optional<std::size_t> chosen = (*kinds_).selected_index.read();
        if (!chosen.present() || *chosen.value() >= flow_kinds().size())
            return;
        const FlowKind &kind = flow_kinds()[*chosen.value()];
        // A key not in use, and a place below the opening graph, stepped so
        // that added nodes do not cover each other.
        std::string key;
        do {
            ++added_;
            key = std::string(kind.kind) + "-" + std::to_string(added_);
        } while (key_in_use(key));
        const double x = 16.0 + 200.0 * static_cast<double>((added_ - 1U) % 5U);
        const double y = 672.0 + 24.0 * static_cast<double>(((added_ - 1U) / 5U) % 4U);
        const gf::GraphResult made = graph_.add_node(flow_node(kind, key, x, y));
        if (made.status != gf::GraphStatus::ok)
            return;
        (*canvas_).select_only(made.node);
        (*canvas_).reveal_node(made.node);
        reevaluate(true);
        show_selection();
    }

    [[nodiscard]] bool key_in_use(std::string_view key) const noexcept {
        const gf::NodeRecord *found = graph_.node(graph_.find_node(key));
        return found != nullptr && (*found).key == key;
    }

    // Declared first, so that it outlives the controls' borrows; detach()
    // drops them before it goes anyway.
    gf::NodeGraph graph_{};
    FlowResult result_{};
    std::shared_ptr<gf::ToolStrip> toolbar_{};
    std::shared_ptr<gf::NodeCanvas> canvas_{};
    std::shared_ptr<gf::Panel> inspector_{};
    std::shared_ptr<gf::Label> selected_title_{};
    std::shared_ptr<gf::Label> selected_kind_{};
    std::shared_ptr<gf::NumericUpDown> value_{};
    std::shared_ptr<OutputPreview> preview_{};
    std::shared_ptr<gf::ListView> values_{};
    std::shared_ptr<gf::ComboBox> kinds_{};
    std::shared_ptr<gf::Button> add_{};
    std::shared_ptr<gf::StatusStrip> status_{};
    std::vector<std::string> value_texts_{};
    std::string counts_text_{};
    std::string time_text_{};
    double time_{};
    std::uint64_t frames_{};
    std::size_t added_{};
    bool syncing_{};
};

} // namespace

std::shared_ptr<gf::Control> make_node_graph_root() {
    std::shared_ptr<NodeGraphExhibit> root = gf::make_control<NodeGraphExhibit>(gf::StableId("graph.root"));
    (*root).build();
    return root;
}

std::unique_ptr<gf::Window> make_node_graph() {
    const std::shared_ptr<gf::Control> root = make_node_graph_root();
    std::unique_ptr<gf::Window> window = std::make_unique<gf::Window>(root, node_graph_size);
    (*window).perform_layout();
    return window;
}

} // namespace pocket_reference::exhibits
