#include "patch_history.hpp"

#include <algorithm>
#include <cstddef>
#include <utility>
#include <vector>

#include "effect.hpp"
#include "effect_rack.hpp"
#include "patch_document.hpp"
#include "patch_tools.hpp"

namespace gui_forms::gui_host {
namespace {

[[nodiscard]] bool same_value(const ValueChange& left, const ValueChange& right) noexcept {
    const bool same = left.key == right.key && left.kind == right.kind && left.parameter == right.parameter;
    return same;
}

// The changes that take `values` back, newest first.
[[nodiscard]] std::vector<ValueChange> reverted(const std::vector<ValueChange>& values) {
    std::vector<ValueChange> back(values.rbegin(), values.rend());
    for (ValueChange& change : back) {
        change.after = change.before;
    }
    return back;
}

} // namespace

std::vector<ValueChange> set_values(PatchToolHost& host, std::vector<ValueChange> changes) {
    std::vector<ValueChange> made{};
    bool settings = false;
    for (ValueChange& change : changes) {
        RackEntry* const entry = host.tool_rack().find(change.key);
        if (entry == nullptr) {
            continue;
        }
        if (change.kind == ValueKind::bypass) {
            const bool bypassed = change.after != 0.0;
            if ((*entry).bypassed == bypassed) {
                continue;
            }
            change.before = (*entry).bypassed ? 1.0 : 0.0;
            change.after = bypassed ? 1.0 : 0.0;
            (*entry).bypassed = bypassed;
            host.bypass_set(*entry);
        } else {
            if ((*entry).effect == nullptr) {
                continue;
            }
            Effect& effect = *(*entry).effect;
            change.before = effect.parameter(change.parameter);
            if (change.before == change.after || !effect.set_parameter(change.parameter, change.after)) {
                continue;
            }
            settings = true;
        }
        made.push_back(std::move(change));
    }
    if (settings) {
        host.settings_changed();
    }
    return made;
}

void PatchHistory::record(const NodeGraph& graph, bool graph_changed, std::vector<ValueChange> values,
                          bool dragging) {
    const std::size_t made = graph_changed ? graph_steps_made(graph) : 0U;
    if (made == 0U && values.empty()) {
        return;
    }
    if (made == 0U && dragging && values.size() == 1U && done_ > 0U) {
        Step& newest = steps_[done_ - 1U];
        if (newest.open && newest.values.size() == 1U && same_value(newest.values.front(), values.front())) {
            newest.values.front().after = values.front().after;
            return;
        }
    }
    end_drag();
    for (std::size_t extra = 1U; extra < made; ++extra) {
        push(Step{.graph = true});
    }
    push(Step{.graph = made > 0U, .values = std::move(values), .open = dragging && made == 0U});
}

void PatchHistory::end_drag() noexcept {
    if (done_ > 0U) {
        steps_[done_ - 1U].open = false;
    }
}

void PatchHistory::clear() noexcept {
    steps_.clear();
    done_ = 0U;
    unreached_ = 0U;
}

bool PatchHistory::undo(PatchToolHost& host) {
    if (done_ == 0U) {
        return false;
    }
    end_drag();
    const Step& step = steps_[done_ - 1U];
    if (step.graph && host.tool_document().graph().undo().status != GraphStatus::ok) {
        return false;
    }
    --done_;
    if (step.graph) {
        host.patch_edited(false);
    }
    static_cast<void>(set_values(host, reverted(step.values)));
    return true;
}

bool PatchHistory::redo(PatchToolHost& host) {
    if (done_ == steps_.size()) {
        return false;
    }
    end_drag();
    const Step& step = steps_[done_];
    if (step.graph && host.tool_document().graph().redo().status != GraphStatus::ok) {
        return false;
    }
    ++done_;
    if (step.graph) {
        host.patch_edited(false);
    }
    static_cast<void>(set_values(host, step.values));
    return true;
}

std::size_t PatchHistory::graph_steps_done() const noexcept {
    std::size_t count = 0U;
    for (std::size_t index = 0U; index < done_; ++index) {
        count += steps_[index].graph ? 1U : 0U;
    }
    return count;
}

std::size_t PatchHistory::graph_steps_made(const NodeGraph& graph) {
    const std::size_t now = graph.undo_steps();
    const std::size_t kept = graph_steps_done() + unreached_;
    if (now > kept) {
        return now - kept;
    }
    // A change that formed no step (an empty group). At the graph's step
    // bound a new step drops the oldest and leaves the count where it was,
    // which is taken as a step.
    if (now == kept && now < graph.undo_limits().maximum_steps) {
        return 0U;
    }
    // The graph dropped its oldest steps to make room for its new one.
    const std::size_t dropped = kept + 1U - now;
    const std::size_t beyond = std::min(dropped, unreached_);
    unreached_ -= beyond;
    forget_oldest_graph_steps(dropped - beyond);
    return 1U;
}

void PatchHistory::forget_oldest_graph_steps(std::size_t count) noexcept {
    while (count > 0U && done_ > 0U) {
        const bool graph = steps_.front().graph;
        steps_.erase(steps_.begin());
        --done_;
        if (graph) {
            --count;
        }
    }
}

void PatchHistory::push(Step step) {
    steps_.erase(steps_.begin() + static_cast<std::ptrdiff_t>(done_), steps_.end());
    steps_.push_back(std::move(step));
    ++done_;
    if (steps_.size() > maximum_history_steps) {
        if (steps_.front().graph) {
            ++unreached_;
        }
        steps_.erase(steps_.begin());
        --done_;
    }
}

} // namespace gui_forms::gui_host
