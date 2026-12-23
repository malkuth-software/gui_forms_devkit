#pragma once

#include "gui_forms/controls/node_graph.hpp"

#include <cstddef>
#include <cstdint>
#include <deque>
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
// A patch begun or opened starts with an empty list; an opened one with the
// values and bypasses its file kept (patch_document.hpp). UI thread.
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

// What set_values did.
struct ValuesSet final {
    // The changes made, with their `before`: none for a value already held.
    std::vector<ValueChange> made{};
    // The positions, among the changes given, of those not made because
    // there is no copy to take them or the copy refused the value.
    std::vector<std::size_t> refused{};
};

// Sets each change's `after` on the copies in the host's rack, reading
// `before` there first, and tells the host what changed.
[[nodiscard]] ValuesSet set_values(PatchToolHost& host, std::vector<ValueChange> changes);
// The changes that take `values` back, newest first.
[[nodiscard]] std::vector<ValueChange> reverted(const std::vector<ValueChange>& values);

class PatchHistory final {
public:
    PatchHistory() = default;
    PatchHistory(const PatchHistory&) = delete;
    PatchHistory& operator=(const PatchHistory&) = delete;

    // After a change was made: the steps the graph formed since the last
    // record (NodeGraph::formed_steps counts them), and `values` (from
    // set_values), the newest graph step and the values as one step.
    // Nothing when both are empty. With `dragging`, values of one control
    // join the newest step while it is that control's drag, and the step
    // stays open for the next movement. Steps the graph dropped from its
    // bounded list are dropped here, oldest first.
    void record(const NodeGraph& graph, std::vector<ValueChange> values, bool dragging = false);
    // The drag of a control ended: its next movement is a step of its own.
    void end_drag() noexcept;
    // The patch was replaced, and the graph's own list emptied with it.
    void clear(const NodeGraph& graph) noexcept;
    // After the graph's list changed without a record (a rolled-back list
    // of changes) and before each undo and redo: redo steps the graph no
    // longer has are dropped, and so are steps its bound dropped.
    void reconcile(const NodeGraph& graph) noexcept;

    // Each takes the newest step back, or makes the next one again, through
    // the host: the graph's undo or redo, then patch_edited; the values
    // through set_values' path. False when there is none, when the graph
    // refused (an edit of its own is open), or when the step has values and
    // the host's values_refused says why they cannot be set now.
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

    void push(Step step);
    // Drops the oldest steps until no more graph steps are counted than the
    // graph keeps.
    void follow_bound(const NodeGraph& graph) noexcept;

    std::deque<Step> steps_{};
    // steps_[0, done_) are done; the rest can be made again.
    std::size_t done_{};
    // The graph steps among steps_[0, done_).
    std::size_t graph_done_{};
    // Graph steps older than steps_[0]: still in the graph's list, which
    // this never undoes so far.
    std::size_t unreached_{};
    // NodeGraph::formed_steps at the last record or clear.
    std::uint64_t formed_seen_{};
};

} // namespace gui_forms::gui_host
