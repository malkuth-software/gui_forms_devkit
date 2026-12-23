#include "patch_canvas.hpp"

#include "gui_forms/control/control/control.hpp"
#include "gui_forms/semantics/types/semantic_types.hpp"
#include "gui_forms/theme/theme/theme.hpp"
#include "gui_forms/types/paint_types/paint_types.hpp"
#include "gui_forms/types/painter/painter.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace gui_forms::gui_host {
namespace {

constexpr std::string_view link_segment = ".cable-";
// The source a command is told when a canvas key ran it.
constexpr std::string_view key_source = "gui-host.patch.keys";

// The note's line: its size and place in the body, at zoom 1.
constexpr double note_text_size = 11.0;
constexpr double note_inset = 10.0;
constexpr double note_baseline = 15.0;
constexpr double note_band = 4.0;
constexpr double missing_outline = 2.0;

// The theme role a note is drawn in.
[[nodiscard]] std::string_view note_role(NodeNoteKind kind) noexcept {
    switch (kind) {
    case NodeNoteKind::bypassed: return "patch-bypass";
    case NodeNoteKind::missing: return "patch-fault";
    case NodeNoteKind::failed: return "patch-fault";
    case NodeNoteKind::plain: break;
    }
    return "patch-face";
}

[[nodiscard]] bool command_modifier(Modifier modifiers) noexcept {
    const std::uint8_t held = static_cast<std::uint8_t>(modifiers);
    const std::uint8_t wanted = static_cast<std::uint8_t>(Modifier::control | Modifier::meta);
    const bool command = (held & wanted) != 0U;
    return command;
}

[[nodiscard]] bool shift_held(Modifier modifiers) noexcept {
    const bool shift =
        (static_cast<std::uint8_t>(modifiers) & static_cast<std::uint8_t>(Modifier::shift)) != 0U;
    return shift;
}

[[nodiscard]] bool same_rect(const Rect& left, const Rect& right) noexcept {
    const bool same =
        left.x == right.x && left.y == right.y && left.width == right.width && left.height == right.height;
    return same;
}

[[nodiscard]] std::string title_of(const NodeGraph& graph, NodeId node) {
    const NodeRecord* const record = graph.node(node);
    if (record == nullptr) {
        return std::string{};
    }
    std::string title = (*record).title;
    return title;
}

} // namespace

PatchCanvas::PatchCanvas(StableId stable_id) : NodeCanvas(std::move(stable_id)) {}

PatchCanvas::~PatchCanvas() { detach(); }

void PatchCanvas::on_dispose() noexcept {
    detach();
    NodeCanvas::on_dispose();
}

void PatchCanvas::attach(PatchDocument& document, PatchCommands commands) {
    document_ = &document;
    commands_ = std::move(commands);
    set_graph(&document.graph());
    NodeCanvasCallbacks callbacks{};
    callbacks.check_link = Delegate<NodeLinkCheck&>::bind<PatchCanvas, &PatchCanvas::check_link>(*this);
    callbacks.paint_body = Delegate<NodeBodyPaint&>::bind<PatchCanvas, &PatchCanvas::paint_note>(*this);
    set_callbacks(callbacks);
}

// A canvas being disposed takes no more changes, and shows and edits nothing
// more: it only forgets the document.
void PatchCanvas::detach() noexcept {
    if (document_ != nullptr && is_alive()) {
        set_callbacks(NodeCanvasCallbacks{});
        set_graph(nullptr);
    }
    document_ = nullptr;
    commands_ = PatchCommands{};
}

// -- notes --------------------------------------------------------------------------------

void PatchCanvas::set_note(std::string_view key, NodeNote note) {
    notes_.insert_or_assign(std::string(key), std::move(note));
    refresh();
}

void PatchCanvas::clear_notes() {
    notes_.clear();
    refresh();
}

const NodeNote* PatchCanvas::note_of(const NodeRecord& node) const noexcept {
    const NoteMap::const_iterator found = notes_.find(std::string_view(node.key));
    if (found == notes_.end()) {
        return nullptr;
    }
    return &(*found).second;
}

// The line, already written by set_note, and the mark of its state: a band
// under a bypassed node and an outline round a missing or failed one, so
// neither rests on colour alone.
void PatchCanvas::paint_note(NodeBodyPaint& paint) {
    if (document_ == nullptr || paint.painter == nullptr) {
        return;
    }
    const NodeRecord* const node = (*document_).graph().node(paint.node);
    if (node == nullptr) {
        return;
    }
    const NodeNote* const note = note_of(*node);
    if (note == nullptr) {
        return;
    }
    const stxlib::Optional<ThemeRoleColours> declared = theme_role_colours(note_role((*note).kind));
    if (declared.absent()) {
        return;
    }
    const Color ink = (*declared.value()).foreground;
    Painter& painter = *paint.painter;
    const Rect body = paint.body;
    if ((*note).kind == NodeNoteKind::bypassed) {
        const double height = note_band * paint.zoom;
        painter.fill_rect(Rect{body.x, body.y + body.height - height, body.width, height}, ink);
    } else if ((*note).kind != NodeNoteKind::plain) {
        const double width = missing_outline * paint.zoom;
        const double inset = width / 2.0;
        painter.stroke_rect(Rect{body.x + inset, body.y + inset, std::max(0.0, body.width - width),
                                 std::max(0.0, body.height - width)},
                            ink, width);
    }
    const double size = note_text_size * paint.zoom;
    if (size < smallest_text) {
        return;
    }
    FontSpec base{};
    base.size = size;
    const FontSpec font = effective_font(base);
    const double inset = note_inset * paint.zoom;
    const Point baseline{body.x + inset, body.y + note_baseline * paint.zoom};
    static_cast<void>(painter.draw_text_utf8_fitted(baseline, (*note).text, font, ink,
                                                    std::max(0.0, body.width - 2.0 * inset), TextTrim::ellipsis));
}

// -- cables -------------------------------------------------------------------------------

void PatchCanvas::check_link(NodeLinkCheck& check) {
    check.accepted =
        document_ != nullptr && (*document_).link_refusal(check.from, check.to) == LinkRefusal::none;
}

void PatchCanvas::on_mouse_down(MouseEventArgs& arguments) {
    // Read before the press: pressing a taken input lifts its cable, and the
    // drag then runs from the output it came from.
    stxlib::Optional<PortRef> source{};
    if (document_ != nullptr && arguments.button == PointerButton::primary) {
        const NodeGraph& graph = (*document_).graph();
        const NodeCanvasHit hit = hit_test(arguments.location);
        const PortRef pressed{hit.node, hit.port};
        const PortRecord* const port = hit.kind == NodeCanvasHitKind::port ? graph.port(pressed) : nullptr;
        if (port != nullptr && (*port).direction == PortDirection::output) {
            source.set(pressed);
        } else if (port != nullptr) {
            const LinkRecord* const link = graph.link(graph.link_into(pressed));
            if (link != nullptr) {
                source.set((*link).from);
            }
        }
    }
    dragged_ = source;
    NodeCanvas::on_mouse_down(arguments);
}

// The reason is found before the release, while the graph still stands as it
// did under the pointer, and told after it, once the drag has ended.
void PatchCanvas::on_mouse_up(MouseEventArgs& arguments) {
    LinkRefused refused{};
    if (document_ != nullptr && dragged_.present() && gesture() == NodeCanvasGesture::link) {
        const NodeCanvasHit hit = hit_test(arguments.location);
        const PortRef source = *dragged_.value();
        const PortRef target{hit.node, hit.port};
        if (hit.kind == NodeCanvasHitKind::port && !(target == source)) {
            refused.from = source;
            refused.to = target;
            refused.reason = (*document_).link_refusal(source, target);
        }
    }
    dragged_.reset();
    NodeCanvas::on_mouse_up(arguments);
    if (refused.reason != LinkRefusal::none && is_alive()) {
        link_refused_.emit(refused);
    }
}

// -- keys and presses ---------------------------------------------------------------------

void PatchCanvas::on_mouse_double_click(MouseEventArgs& arguments) {
    const NodeCanvasHit hit = hit_test(arguments.location);
    const std::shared_ptr<Command> edit = commands_.edit;
    NodeCanvas::on_mouse_double_click(arguments);
    const bool on_node = hit.kind == NodeCanvasHitKind::node_body || hit.kind == NodeCanvasHitKind::node_caption;
    if (on_node && arguments.button == PointerButton::primary && edit != nullptr) {
        static_cast<void>((*edit).execute(key_source));
    }
}

std::shared_ptr<Command> PatchCanvas::command_for(const KeyEventArgs& arguments) const noexcept {
    const bool command = command_modifier(arguments.modifiers);
    switch (arguments.physical_key) {
    case PhysicalKey::delete_forward: return commands_.remove;
    case PhysicalKey::backspace: return commands_.remove;
    case PhysicalKey::f2: return commands_.edit;
    case PhysicalKey::home: return commands_.fit;
    case PhysicalKey::z:
        if (command) {
            return shift_held(arguments.modifiers) ? commands_.redo : commands_.undo;
        }
        break;
    case PhysicalKey::y:
        if (command) {
            return commands_.redo;
        }
        break;
    default: break;
    }
    return nullptr;
}

// A key with a command is the command's even while it is disabled: the
// canvas's own act would pass by the rule that disabled it.
void PatchCanvas::on_key_down(KeyEventArgs& arguments) {
    const std::shared_ptr<Command> command =
        arguments.handled || gesture() != NodeCanvasGesture::none ? nullptr : command_for(arguments);
    if (command != nullptr) {
        arguments.handled = true;
        arguments.suppress_key_press = true;
        static_cast<void>((*command).execute(key_source));
        if (!is_alive()) {
            return;
        }
    }
    NodeCanvas::on_key_down(arguments);
}

// -- accessibility ------------------------------------------------------------------------

std::string PatchCanvas::link_identity(LinkId link) const {
    std::string identity(stable_id().value());
    identity.append(link_segment);
    identity.append(std::to_string(link.index));
    identity.push_back('-');
    identity.append(std::to_string(link.generation));
    return identity;
}

stxlib::Optional<LinkId> PatchCanvas::link_named(std::string_view identity) const {
    stxlib::Optional<LinkId> named{};
    if (document_ == nullptr) {
        return named;
    }
    const std::span<const LinkRecord> links = (*document_).graph().link_slots();
    for (std::size_t slot = 0U; slot < links.size(); ++slot) {
        const LinkId id{static_cast<std::uint32_t>(slot), links[slot].generation};
        if (links[slot].live && link_identity(id) == identity) {
            named.set(id);
        }
    }
    return named;
}

SemanticNode PatchCanvas::link_item(LinkId id, const LinkRecord& link, bool chosen) const {
    const NodeGraph& graph = (*document_).graph();
    SemanticNode item{};
    item.stable_id = link_identity(id);
    item.runtime_id = virtual_semantic_runtime_id(item.stable_id);
    item.role = SemanticRole::list_item;
    item.name = "Cable from " + title_of(graph, link.from.node) + " to " + title_of(graph, link.to.node) + ", stereo";
    const stxlib::Optional<Point> from = port_view_anchor(link.from);
    const stxlib::Optional<Point> to = port_view_anchor(link.to);
    if (from.present() && to.present()) {
        const Point first = *from.value();
        const Point last = *to.value();
        const Rect spanned{std::min(first.x, last.x) - port_hit_radius, std::min(first.y, last.y) - port_hit_radius,
                           std::max(first.x, last.x) - std::min(first.x, last.x) + 2.0 * port_hit_radius,
                           std::max(first.y, last.y) - std::min(first.y, last.y) + 2.0 * port_hit_radius};
        item.bounds = rectangle_to_window(spanned);
    }
    item.states = SemanticState::visible | SemanticState::focusable;
    if (effectively_enabled()) {
        item.states = item.states | SemanticState::enabled;
    }
    if (chosen) {
        item.states = item.states | SemanticState::selected;
    }
    item.actions = {SemanticAction::focus, SemanticAction::select, SemanticAction::press};
    return item;
}

// The canvas's own items, each node with its state as its value, then one
// for every cable.
std::vector<SemanticNode> PatchCanvas::semantic_virtual_children() const {
    std::vector<SemanticNode> children = NodeCanvas::semantic_virtual_children();
    if (document_ == nullptr) {
        return children;
    }
    const NodeGraph& graph = (*document_).graph();
    for (const NodeRecord& node : graph.node_slots()) {
        const NodeNote* const note = node.live ? note_of(node) : nullptr;
        if (note == nullptr) {
            continue;
        }
        // The canvas names a node's item by its slot; it is found here by
        // where the node is and what it is called.
        const Rect shown = rectangle_to_window(view().rect_to_view(node.bounds));
        for (SemanticNode& item : children) {
            if (item.role == SemanticRole::list_item && item.name.starts_with(node.title) &&
                same_rect(item.bounds, shown)) {
                item.value = (*note).text;
            }
        }
    }
    const stxlib::Optional<LinkId> chosen = selected_link();
    const std::span<const LinkRecord> links = graph.link_slots();
    for (std::size_t slot = 0U; slot < links.size(); ++slot) {
        if (!links[slot].live) {
            continue;
        }
        const LinkId id{static_cast<std::uint32_t>(slot), links[slot].generation};
        const bool selected = chosen.present() && *chosen.value() == id;
        children.push_back(link_item(id, links[slot], selected));
    }
    return children;
}

bool PatchCanvas::on_semantic_child_action(std::string_view stable_id_text, SemanticAction action,
                                           std::string_view value) {
    const stxlib::Optional<LinkId> link = link_named(stable_id_text);
    if (link.present()) {
        const bool chooses = action == SemanticAction::focus || action == SemanticAction::select ||
                             action == SemanticAction::press;
        if (!chooses || !effectively_enabled()) {
            return false;
        }
        select_link(*link.value());
        return true;
    }
    const std::shared_ptr<Command> edit = commands_.edit;
    const bool taken = NodeCanvas::on_semantic_child_action(stable_id_text, action, value);
    if (taken && action == SemanticAction::press && edit != nullptr && is_alive()) {
        static_cast<void>((*edit).execute(key_source));
    }
    return taken;
}

} // namespace gui_forms::gui_host
