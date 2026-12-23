#pragma once

#include "gui_forms/guest/guest_parent.hpp"

#include <chrono>
#include <cstdint>
#include <memory>
#include <thread>
#include <vector>

#include "interfaces.hpp"

// The event loop a plug-in's editor is served by on X11, where the system has
// none of its own. A plug-in registers any number of descriptors and timers;
// the window's loop (GuestLoop) has one call for each descriptor and one
// timer, so the calls are shared out here. UI thread; a registration from
// another thread is refused.
namespace gui_forms::gui_host::vst3 {

// Owned by the editor it serves, so its references are not counted.
class RunLoop final : public Steinberg::Linux::IRunLoop {
public:
    // Made on the UI thread.
    RunLoop() noexcept : home_(std::this_thread::get_id()) {}
    ~RunLoop() = default;
    RunLoop(const RunLoop&) = delete;
    RunLoop& operator=(const RunLoop&) = delete;

    // Serves registrations on `loop` until end or abandon; null, on a system
    // whose own loop serves the editor, serves none.
    void begin(GuestLoop* loop) noexcept { loop_ = loop; }
    [[nodiscard]] bool serving() const noexcept { return loop_ != nullptr; }
    // Drops what the plug-in left registered and gives its handlers back.
    void end() noexcept;
    // The same for a plug-in whose code is never called again: its handlers
    // are let lie.
    void abandon() noexcept;

    Steinberg::tresult PLUGIN_API queryInterface(const Steinberg::TUID id, void** object) noexcept override;
    Steinberg::uint32 PLUGIN_API addRef() noexcept override { return 1U; }
    Steinberg::uint32 PLUGIN_API release() noexcept override { return 1U; }
    Steinberg::tresult PLUGIN_API registerEventHandler(Steinberg::Linux::IEventHandler* handler,
                                                       Steinberg::Linux::FileDescriptor descriptor) noexcept override;
    Steinberg::tresult PLUGIN_API unregisterEventHandler(Steinberg::Linux::IEventHandler* handler) noexcept override;
    Steinberg::tresult PLUGIN_API registerTimer(Steinberg::Linux::ITimerHandler* handler,
                                                Steinberg::Linux::TimerInterval milliseconds) noexcept override;
    Steinberg::tresult PLUGIN_API unregisterTimer(Steinberg::Linux::ITimerHandler* handler) noexcept override;

private:
    using Clock = std::chrono::steady_clock;

    struct EventEntry final {
        std::uint64_t number{};
        int descriptor{};
        Held<Steinberg::Linux::IEventHandler> handler{};
    };
    struct TimerEntry final {
        std::uint64_t number{};
        std::chrono::milliseconds period{};
        Clock::time_point due{};
        Held<Steinberg::Linux::ITimerHandler> handler{};
    };
    // What the window's loop calls for one descriptor. It keeps its address.
    struct Watch final {
        RunLoop* owner{};
        int descriptor{};
    };

    [[nodiscard]] bool usable_here() const noexcept;
    static void on_readable(void* context) noexcept;
    static void on_timer(void* context) noexcept;
    // Each calls the handlers registered when it begins and still registered
    // when their turn comes.
    void serve_descriptor(int descriptor);
    void serve_timers();
    // Has the window's one timer end at the next time any of them is due.
    void arm();
    [[nodiscard]] bool descriptor_used(int descriptor) const noexcept;
    void unwatch_unused() noexcept;
    void stop_calls() noexcept;

    std::thread::id home_;
    GuestLoop* loop_{};
    std::uint64_t last_number_{};
    std::vector<EventEntry> events_{};
    std::vector<TimerEntry> timers_{};
    std::vector<std::unique_ptr<Watch>> watches_{};
};

} // namespace gui_forms::gui_host::vst3
