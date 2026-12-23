#include "patch_history.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <deque>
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

} // namespace

std::vector<ValueChange> reverted(const std::vector<ValueChange>& values) {
    std::vector<ValueChange> back(values.rbegin(), values.rend());
    for (ValueChange& change : back) {
        change.after = change.before;
    }
    return back;
}

ValuesSet set_values(PatchToolHost& host, std::vector<ValueChange> changes) {
    ValuesSet set{};
    bool settings = false;
    for (std::size_t index = 0U; index < changes.size(); ++index) {
        ValueChange& change = changes[index];
        RackEntry* const entry = host.tool_rack().find(change.key);
        if (entry == nullptr) {
            set.refused.push_back(index);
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
                set.refused.push_back(index);
                continue;
            }
            Effect& effect = *(*entry).effect;
            change.before = effect.parameter(change.parameter);
            if (change.before == change.after) {
                continue;
            }
            if (!effect.set_parameter(change.parameter, change.after)) {
                set.refused.push_back(index);
                continue;
            }
            settings = true;
        }
        set.made.push_back(std::move(change));
    }
    if (settings) {
        host.settings_changed();
    }
    return set;
}

void PatchHistory::record(const NodeGraph& graph, std::vector<ValueChange> values, bool dragging) {
    const std::uint64_t formed = graph.formed_steps();
    // Fewer than seen only after a rollback of steps already counted.
    const std::size_t made = formed > formed_seen_ ? static_cast<std::size_t>(formed - formed_seen_) : 0U;
    formed_seen_ = formed;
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
    follow_bound(graph);
}

void PatchHistory::end_drag() noexcept {
    if (done_ > 0U) {
        steps_[done_ - 1U].open = false;
    }
}

void PatchHistory::clear(const NodeGraph& graph) noexcept {
    steps_.clear();
    done_ = 0U;
    graph_done_ = 0U;
    unreached_ = 0U;
    formed_seen_ = graph.formed_steps();
}

void PatchHistory::reconcile(const NodeGraph& graph) noexcept {
    formed_seen_ = std::min(formed_seen_, graph.formed_steps());
    std::size_t graph_redo = 0U;
    for (std::size_t index = done_; index < steps_.size(); ++index) {
        graph_redo += steps_[index].graph ? 1U : 0U;
    }
    if (graph_redo > graph.redo_steps()) {
        steps_.erase(steps_.begin() + static_cast<std::ptrdiff_t>(done_), steps_.end());
    }
    follow_bound(graph);
}

bool PatchHistory::undo(PatchToolHost& host) {
    reconcile(host.tool_document().graph());
    if (done_ == 0U) {
        return false;
    }
    end_drag();
    const Step& step = steps_[done_ - 1U];
    if (!step.values.empty() && !host.values_refused().empty()) {
        return false;
    }
    if (step.graph && host.tool_document().graph().undo().status != GraphStatus::ok) {
        return false;
    }
    --done_;
    if (step.graph) {
        --graph_done_;
        host.patch_edited(false);
    }
    static_cast<void>(set_values(host, reverted(step.values)));
    return true;
}

bool PatchHistory::redo(PatchToolHost& host) {
    reconcile(host.tool_document().graph());
    if (done_ == steps_.size()) {
        return false;
    }
    end_drag();
    const Step& step = steps_[done_];
    if (!step.values.empty() && !host.values_refused().empty()) {
        return false;
    }
    if (step.graph && host.tool_document().graph().redo().status != GraphStatus::ok) {
        return false;
    }
    ++done_;
    if (step.graph) {
        ++graph_done_;
        host.patch_edited(false);
    }
    static_cast<void>(set_values(host, step.values));
    return true;
}

void PatchHistory::push(Step step) {
    steps_.erase(steps_.begin() + static_cast<std::ptrdiff_t>(done_), steps_.end());
    graph_done_ += step.graph ? 1U : 0U;
    steps_.push_back(std::move(step));
    ++done_;
    if (steps_.size() > maximum_history_steps) {
        if (steps_.front().graph) {
            --graph_done_;
            ++unreached_;
        }
        steps_.pop_front();
        --done_;
    }
}

void PatchHistory::follow_bound(const NodeGraph& graph) noexcept {
    const std::size_t kept = graph.undo_steps();
    std::size_t excess = graph_done_ + unreached_ > kept ? graph_done_ + unreached_ - kept : 0U;
    const std::size_t beyond = std::min(excess, unreached_);
    unreached_ -= beyond;
    excess -= beyond;
    while (excess > 0U && done_ > 0U) {
        if (steps_.front().graph) {
            --graph_done_;
            --excess;
        }
        steps_.pop_front();
        --done_;
    }
}

} // namespace gui_forms::gui_host
