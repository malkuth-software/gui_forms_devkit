#include "parameter_flow.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <optional>
#include <span>
#include <vector>

namespace gui_forms::gui_host::vst3 {
namespace {

using Steinberg::int32;
using Steinberg::kInvalidArgument;
using Steinberg::kResultOk;
using Steinberg::tresult;
using Steinberg::TUID;
using Steinberg::Vst::IParamValueQueue;
using Steinberg::Vst::ParamID;
using Steinberg::Vst::ParamValue;

static_assert(std::atomic<double>::is_always_lock_free);
static_assert(std::atomic<bool>::is_always_lock_free);
static_assert(std::atomic<std::size_t>::is_always_lock_free);

} // namespace

// -- the mailbox --------------------------------------------------------------------------

void ParameterMailbox::resize(std::size_t count) {
    values_ = std::vector<std::atomic<double>>(count);
    waiting_ = std::vector<std::atomic<bool>>(count);
    ring_.assign(count, 0U);
    posted_.store(0U, std::memory_order_relaxed);
    taken_.store(0U, std::memory_order_relaxed);
}

// The value is written before the flag is taken. Either the receiver has not
// cleared the flag yet, and will read this value after it does; or it has,
// and the parameter is put in line again.
void ParameterMailbox::post(const ParameterValue& change) noexcept {
    if (change.index >= values_.size()) {
        return;
    }
    values_[change.index].store(change.value, std::memory_order_relaxed);
    if (waiting_[change.index].exchange(true, std::memory_order_acq_rel)) {
        return;
    }
    const std::size_t posted = posted_.load(std::memory_order_relaxed);
    ring_[posted % ring_.size()] = change.index;
    posted_.store(posted + 1U, std::memory_order_release);
}

// The place in the ring is given back before the flag is cleared, so a ring
// of one place for each parameter never fills.
std::optional<ParameterValue> ParameterMailbox::take() noexcept {
    const std::size_t taken = taken_.load(std::memory_order_relaxed);
    if (taken == posted_.load(std::memory_order_acquire)) {
        return std::nullopt;
    }
    const std::size_t index = ring_[taken % ring_.size()];
    taken_.store(taken + 1U, std::memory_order_relaxed);
    static_cast<void>(waiting_[index].exchange(false, std::memory_order_acq_rel));
    const ParameterValue change{.index = index, .value = values_[index].load(std::memory_order_relaxed)};
    return change;
}

// -- one block's changes ------------------------------------------------------------------

void ChangePoints::begin(ParamID id) noexcept {
    id_ = id;
    count_ = 0U;
}

tresult ChangePoints::queryInterface(const TUID id, void** object) noexcept {
    const tresult answered =
        answer<Steinberg::Vst::IParamValueQueue>(*this, Steinberg::Vst::IParamValueQueue_iid, id, object);
    return answered;
}

int32 ChangePoints::getPointCount() noexcept { return static_cast<int32>(count_); }

tresult ChangePoints::getPoint(int32 index, int32& offset, ParamValue& value) noexcept {
    if (index < 0 || static_cast<std::size_t>(index) >= count_) {
        return kInvalidArgument;
    }
    const Point& point = points_[static_cast<std::size_t>(index)];
    offset = point.offset;
    value = point.value;
    return kResultOk;
}

tresult ChangePoints::addPoint(int32 offset, ParamValue value, int32& index) noexcept {
    if (!std::isfinite(value)) {
        return kInvalidArgument;
    }
    if (count_ < capacity) {
        ++count_;
    }
    points_[count_ - 1U] = Point{.offset = offset, .value = value};
    index = static_cast<int32>(count_ - 1U);
    return kResultOk;
}

tresult ChangeList::queryInterface(const TUID id, void** object) noexcept {
    const tresult answered =
        answer<Steinberg::Vst::IParameterChanges>(*this, Steinberg::Vst::IParameterChanges_iid, id, object);
    return answered;
}

IParamValueQueue* ChangeList::getParameterData(int32 index) noexcept {
    if (index < 0 || static_cast<std::size_t>(index) >= count_) {
        return nullptr;
    }
    return &parameters_[static_cast<std::size_t>(index)];
}

IParamValueQueue* ChangeList::addParameterData(const ParamID& id, int32& index) noexcept {
    for (std::size_t place = 0U; place < count_; ++place) {
        if (parameters_[place].getParameterId() == id) {
            index = static_cast<int32>(place);
            return &parameters_[place];
        }
    }
    if (full()) {
        index = -1;
        return nullptr;
    }
    ChangePoints& added = parameters_[count_];
    added.begin(id);
    index = static_cast<int32>(count_);
    ++count_;
    return &added;
}

// -- the flow -----------------------------------------------------------------------------

void ParameterFlow::set_ids(std::span<const ParamID> ids) {
    ids_.assign(ids.begin(), ids.end());
    places_.clear();
    for (std::size_t index = 0U; index < ids_.size(); ++index) {
        places_.push_back(Place{.id = ids_[index], .index = index});
    }
    struct ById final {
        [[nodiscard]] bool operator()(const Place& left, const Place& right) const noexcept {
            return left.id < right.id;
        }
    };
    std::sort(places_.begin(), places_.end(), ById{});
    to_run_.resize(ids_.size());
    from_run_.resize(ids_.size());
}

std::optional<std::size_t> ParameterFlow::index_of(ParamID id) const noexcept {
    struct Before final {
        [[nodiscard]] bool operator()(const Place& place, ParamID wanted) const noexcept { return place.id < wanted; }
    };
    const std::vector<Place>::const_iterator found =
        std::lower_bound(places_.begin(), places_.end(), id, Before{});
    if (found == places_.end() || (*found).id != id) {
        return std::nullopt;
    }
    return (*found).index;
}

void ParameterFlow::fill(ChangeList& changes) noexcept {
    changes.clear();
    while (!changes.full()) {
        const std::optional<ParameterValue> change = to_run_.take();
        if (!change.has_value()) {
            return;
        }
        int32 place = 0;
        IParamValueQueue* const points = changes.addParameterData(ids_[(*change).index], place);
        if (points != nullptr) {
            static_cast<void>((*points).addPoint(0, (*change).value, place));
        }
    }
}

void ParameterFlow::drain(ChangeList& changes) noexcept {
    const int32 count = changes.getParameterCount();
    for (int32 place = 0; place < count; ++place) {
        IParamValueQueue& points = *changes.getParameterData(place);
        const std::optional<std::size_t> index = index_of(points.getParameterId());
        int32 offset = 0;
        double value = 0.0;
        if (index.has_value() && points.getPoint(points.getPointCount() - 1, offset, value) == kResultOk) {
            from_run_.post(ParameterValue{.index = *index, .value = value});
        }
    }
}

} // namespace gui_forms::gui_host::vst3
