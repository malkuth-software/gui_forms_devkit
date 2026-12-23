#pragma once

#include "gui_forms/controls/node_graph.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// The patch's one undo list. Its steps are the graph's steps, which the
// NodeGraph keeps, and value steps, which this keeps: an effect's Bypass or
// one of its parameters, before and after. They follow each other in the
// order they were made, by hand or by a model; Undo and Redo walk the list,
// and nothing else calls the graph's undo or redo. One step may hold both a
// graph step and values: a model's list of changes. A drag of a control is
// one step.
//
// Values are not in the layout file. A patch begun or opened again starts
// with an empty list and every effect at its own initial values, not
// bypassed; the Save dialog and the question before replacing a patch say a
// layout keeps "never effect settings". UI thread.
namespace gui_forms::gui_host {

class PatchToolHost;

enum class ValueKind : std::uint8_t { bypass, parameter };

// One value of the copy behind an effect node. A bypass is 1 or 0.
struct ValueChange final {
    std::string key{};
    ValueKind kind{ValueKind::parameter};
    std::uint32_t parameter{};
    double before{};
    double after{};
};

// The most steps kept; the oldest go first.
inline constexpr std::size_t maximum_history_steps = 10000U;

// Sets each change's `after` on the copies in the host's rack, reading
// `before` there first, and tells the host what changed. Returns the changes
// made: none for a copy that is not there or a value already held.
[[nodiscard]] std::vector<ValueChange> set_values(PatchToolHost& host, std::vector<ValueChange> changes);

class PatchHistory final {
public:
    PatchHistory() = default;
    PatchHistory(const PatchHistory&) = delete;
    PatchHistory& operator=(const PatchHistory&) = delete;

    // After a change was made: the step the graph made for it, when
    // `graph_changed` and it made one, and `values` (from set_values),
    // together as one step. Nothing when both are empty. With `dragging`,
    // values of one control join the newest step while it is that control's
    // drag, and the step stays open for the next movement.
    void record(const NodeGraph& graph, bool graph_changed, std::vector<ValueChange> values,
                bool dragging = false);
    // The drag of a control ended: its next movement is a step of its own.
    void end_drag() noexcept;
    // The patch was replaced, and the graph's own list emptied with it.
    void clear() noexcept;

    // Each takes the newest step back, or makes the next one again, through
    // the host: the graph's undo or redo, then patch_edited; the values
    // through set_values' path. False when there is none, or the graph
    // refused (an edit of its own is open).
    bool undo(PatchToolHost& host);
    bool redo(PatchToolHost& host);
    [[nodiscard]] std::size_t undo_steps() const noexcept { return done_; }
    [[nodiscard]] std::size_t redo_steps() const noexcept { return steps_.size() - done_; }

private:
    struct Step final {
        bool graph{};
        std::vector<ValueChange> values{};
        // A control's drag, still taking movements.
        bool open{};
    };

    [[nodiscard]] std::size_t graph_steps_done() const noexcept;
    // How many steps the graph made since the last record, dropping the
    // oldest steps here that the graph dropped from its own list.
    [[nodiscard]] std::size_t graph_steps_made(const NodeGraph& graph);
    void forget_oldest_graph_steps(std::size_t count) noexcept;
    void push(Step step);

    std::vector<Step> steps_{};
    // steps_[0, done_) are done; the rest can be made again.
    std::size_t done_{};
    // Graph steps older than steps_[0]: still in the graph's list, which
    // this never undoes so far.
    std::size_t unreached_{};
};

} // namespace gui_forms::gui_host
