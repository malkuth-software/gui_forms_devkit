#pragma once

#include "gui_forms/commands/command/command.hpp"
#include "gui_forms/controls/node_canvas.hpp"
#include "gui_forms/event.hpp"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "patch_document.hpp"

// The patch as people see and edit it: the stock NodeCanvas over a
// PatchDocument, with this program's rules for a cable, a line in each node
// saying what state it is in, an item for each cable in the accessibility
// tree, and the canvas's editing keys sent to the program's own commands, so
// that a key, a menu and an assistant do the same thing.
namespace gui_forms::gui_host {

// The state a node's line tells, by word and by colour.
enum class NodeNoteKind : std::uint8_t { plain, bypassed, missing, failed };

struct NodeNote final {
    NodeNoteKind kind{NodeNoteKind::plain};
    std::string text{};
};

// A cable that was dropped on a port and refused there.
struct LinkRefused final {
    PortRef from{};
    PortRef to{};
    LinkRefusal reason{LinkRefusal::none};
};

// The commands the canvas's keys run.
struct PatchCommands final {
    std::shared_ptr<Command> edit{};
    std::shared_ptr<Command> remove{};
    std::shared_ptr<Command> undo{};
    std::shared_ptr<Command> redo{};
    std::shared_ptr<Command> fit{};
};

class PatchCanvas final : public NodeCanvas {
public:
    explicit PatchCanvas(StableId stable_id);
    ~PatchCanvas() override;
    PatchCanvas(const PatchCanvas&) = delete;
    PatchCanvas& operator=(const PatchCanvas&) = delete;

    // Shows `document`, borrowed until detach. Both are the owner's: it
    // detaches before the document goes.
    void attach(PatchDocument& document, PatchCommands commands);
    void detach() noexcept;

    // The line shown in the node of `key`; replaces the one before.
    void set_note(std::string_view key, NodeNote note);
    void clear_notes();

    // Raised when a cable was dropped on a port that does not take it.
    [[nodiscard]] Event<const LinkRefused&>& link_refused() noexcept { return link_refused_; }

    [[nodiscard]] std::vector<SemanticNode> semantic_virtual_children() const override;
    bool on_semantic_child_action(std::string_view stable_id, SemanticAction action, std::string_view value) override;

protected:
    void on_mouse_down(MouseEventArgs& arguments) override;
    void on_mouse_up(MouseEventArgs& arguments) override;
    void on_mouse_double_click(MouseEventArgs& arguments) override;
    void on_key_down(KeyEventArgs& arguments) override;
    void on_dispose() noexcept override;

private:
    using NoteMap = std::map<std::string, NodeNote, std::less<>>;

    void check_link(NodeLinkCheck& check);
    void paint_note(NodeBodyPaint& paint);
    [[nodiscard]] const NodeNote* note_of(const NodeRecord& node) const noexcept;
    // A cable's stable ID in the accessibility tree, and the cable of one.
    [[nodiscard]] std::string link_identity(LinkId link) const;
    [[nodiscard]] stxlib::Optional<LinkId> link_named(std::string_view identity) const;
    [[nodiscard]] SemanticNode link_item(LinkId id, const LinkRecord& link, bool chosen) const;
    // The command a key runs in place of the canvas's own act; null for
    // every other key.
    [[nodiscard]] std::shared_ptr<Command> command_for(const KeyEventArgs& arguments) const noexcept;

    PatchDocument* document_{};
    PatchCommands commands_{};
    NoteMap notes_{};
    // The output a cable is being dragged from.
    stxlib::Optional<PortRef> dragged_{};
    Event<const LinkRefused&> link_refused_{};
};

// The patch's colours as a theme sheet for the canvas alone; the rest of the
// window keeps its program's theme.
[[nodiscard]] std::string_view patch_theme_sheet() noexcept;

} // namespace gui_forms::gui_host
