#include "run_loop.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <thread>
#include <utility>
#include <vector>

namespace gui_forms::gui_host::vst3 {
namespace {

namespace Linux = Steinberg::Linux;

using Steinberg::kInvalidArgument;
using Steinberg::kOutOfMemory;
using Steinberg::kResultFalse;
using Steinberg::kResultOk;
using Steinberg::tresult;

// How many of each kind one editor may register, and the periods it gets.
constexpr std::size_t maximum_registrations = 256U;
constexpr std::uint64_t shortest_period = 1U;
constexpr std::uint64_t longest_period = 24U * 60U * 60U * 1000U;

// A counted reference of this program's own to `object`.
template <class Interface>
[[nodiscard]] Held<Interface> share(Interface& object) noexcept {
    static_cast<void>(object.addRef());
    Held<Interface> held = Held<Interface>::adopt(&object);
    return held;
}

template <class Entry>
[[nodiscard]] std::vector<std::uint64_t> numbers_of(const std::vector<Entry>& entries) {
    std::vector<std::uint64_t> numbers{};
    numbers.reserve(entries.size());
    for (const Entry& entry : entries) {
        numbers.push_back(entry.number);
    }
    return numbers;
}

template <class Entry>
[[nodiscard]] Entry* find_number(std::vector<Entry>& entries, std::uint64_t number) noexcept {
    for (Entry& entry : entries) {
        if (entry.number == number) {
            return &entry;
        }
    }
    return nullptr;
}

// Takes every entry of `handler` out and returns them, so that the last
// reference goes once the list is whole again.
template <class Entry, class Handler>
[[nodiscard]] std::vector<Entry> take_handler(std::vector<Entry>& entries, const Handler* handler) {
    std::vector<Entry> taken{};
    std::vector<Entry> left{};
    for (Entry& entry : entries) {
        std::vector<Entry>& place = entry.handler.get() == handler ? taken : left;
        place.push_back(std::move(entry));
    }
    entries = std::move(left);
    return taken;
}

template <class Entry>
void forget_handlers(std::vector<Entry>& entries) noexcept {
    for (Entry& entry : entries) {
        entry.handler.forget();
    }
    entries.clear();
}

} // namespace

bool RunLoop::usable_here() const noexcept {
    const bool usable = loop_ != nullptr && std::this_thread::get_id() == home_;
    return usable;
}

tresult RunLoop::queryInterface(const Steinberg::TUID id, void** object) noexcept {
    const tresult answered = answer<Linux::IRunLoop>(*this, Linux::IRunLoop_iid, id, object);
    return answered;
}

// -- descriptors --------------------------------------------------------------------------

bool RunLoop::descriptor_used(int descriptor) const noexcept {
    for (const EventEntry& entry : events_) {
        if (entry.descriptor == descriptor) {
            return true;
        }
    }
    return false;
}

tresult RunLoop::registerEventHandler(Linux::IEventHandler* handler, Linux::FileDescriptor descriptor) noexcept {
    if (handler == nullptr || descriptor < 0) {
        return kInvalidArgument;
    }
    if (!usable_here()) {
        return kResultFalse;
    }
    if (events_.size() >= maximum_registrations) {
        return kOutOfMemory;
    }
    if (!descriptor_used(descriptor)) {
        std::unique_ptr<Watch> watch = std::make_unique<Watch>(Watch{this, descriptor});
        if (!(*loop_).watch(descriptor, GuestLoopCall{&RunLoop::on_readable, watch.get()})) {
            return kResultFalse;
        }
        watches_.push_back(std::move(watch));
    }
    ++last_number_;
    events_.push_back(EventEntry{.number = last_number_, .descriptor = descriptor, .handler = share(*handler)});
    return kResultOk;
}

tresult RunLoop::unregisterEventHandler(Linux::IEventHandler* handler) noexcept {
    if (handler == nullptr) {
        return kInvalidArgument;
    }
    if (!usable_here()) {
        return kResultFalse;
    }
    const std::vector<EventEntry> taken = take_handler(events_, handler);
    unwatch_unused();
    return taken.empty() ? kResultFalse : kResultOk;
}

void RunLoop::unwatch_unused() noexcept {
    std::vector<std::unique_ptr<Watch>> used{};
    for (std::unique_ptr<Watch>& watch : watches_) {
        if (descriptor_used((*watch).descriptor)) {
            used.push_back(std::move(watch));
        } else {
            (*loop_).unwatch((*watch).descriptor);
        }
    }
    watches_ = std::move(used);
}

// The watch may go while its call runs, so it is read first.
void RunLoop::on_readable(void* context) noexcept {
    const Watch watch = *static_cast<const Watch*>(context);
    (*watch.owner).serve_descriptor(watch.descriptor);
}

void RunLoop::serve_descriptor(int descriptor) {
    for (const std::uint64_t number : numbers_of(events_)) {
        const EventEntry* const entry = find_number(events_, number);
        if (entry == nullptr || (*entry).descriptor != descriptor) {
            continue;
        }
        // Held through the call, in which it may take itself out.
        const Held<Linux::IEventHandler> handler = share(*(*entry).handler);
        (*handler).onFDIsSet(descriptor);
    }
}

// -- timers -------------------------------------------------------------------------------

tresult RunLoop::registerTimer(Linux::ITimerHandler* handler, Linux::TimerInterval milliseconds) noexcept {
    if (handler == nullptr) {
        return kInvalidArgument;
    }
    if (!usable_here()) {
        return kResultFalse;
    }
    if (timers_.size() >= maximum_registrations) {
        return kOutOfMemory;
    }
    const std::uint64_t asked = std::clamp<std::uint64_t>(milliseconds, shortest_period, longest_period);
    const std::chrono::milliseconds period(static_cast<std::chrono::milliseconds::rep>(asked));
    ++last_number_;
    timers_.push_back(TimerEntry{
        .number = last_number_, .period = period, .due = Clock::now() + period, .handler = share(*handler)});
    arm();
    return kResultOk;
}

tresult RunLoop::unregisterTimer(Linux::ITimerHandler* handler) noexcept {
    if (handler == nullptr) {
        return kInvalidArgument;
    }
    if (!usable_here()) {
        return kResultFalse;
    }
    const std::vector<TimerEntry> taken = take_handler(timers_, handler);
    arm();
    return taken.empty() ? kResultFalse : kResultOk;
}

void RunLoop::arm() {
    if (loop_ == nullptr) {
        return;
    }
    if (timers_.empty()) {
        (*loop_).stop_timer();
        return;
    }
    Clock::time_point next = Clock::time_point::max();
    for (const TimerEntry& timer : timers_) {
        next = std::min(next, timer.due);
    }
    const std::chrono::milliseconds wait =
        std::max(std::chrono::ceil<std::chrono::milliseconds>(next - Clock::now()), std::chrono::milliseconds(1));
    // A loop that has no timer leaves the editor still, not broken.
    static_cast<void>((*loop_).start_timer(wait, GuestLoopCall{&RunLoop::on_timer, this}));
}

void RunLoop::on_timer(void* context) noexcept { (*static_cast<RunLoop*>(context)).serve_timers(); }

// A timer that is far behind is called once and not for each time it missed.
void RunLoop::serve_timers() {
    for (const std::uint64_t number : numbers_of(timers_)) {
        TimerEntry* const timer = find_number(timers_, number);
        const Clock::time_point now = Clock::now();
        if (timer == nullptr || now < (*timer).due) {
            continue;
        }
        (*timer).due = now + (*timer).period;
        // Held through the call, in which it may take itself out.
        const Held<Linux::ITimerHandler> handler = share(*(*timer).handler);
        (*handler).onTimer();
    }
    arm();
}

// -- the end ------------------------------------------------------------------------------

void RunLoop::stop_calls() noexcept {
    if (loop_ != nullptr) {
        for (const std::unique_ptr<Watch>& watch : watches_) {
            (*loop_).unwatch((*watch).descriptor);
        }
        (*loop_).stop_timer();
    }
    watches_.clear();
    loop_ = nullptr;
}

// The lists are emptied before the handlers go, whose last release is the
// plug-in's code.
void RunLoop::end() noexcept {
    stop_calls();
    const std::vector<EventEntry> events = std::exchange(events_, std::vector<EventEntry>{});
    const std::vector<TimerEntry> timers = std::exchange(timers_, std::vector<TimerEntry>{});
}

void RunLoop::abandon() noexcept {
    stop_calls();
    forget_handlers(events_);
    forget_handlers(timers_);
}

} // namespace gui_forms::gui_host::vst3
