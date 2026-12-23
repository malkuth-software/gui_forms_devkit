#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "interfaces.hpp"

// Parameter values between the UI thread and the effects' run, one way each
// in a mailbox, and the lists of changes a process call carries. Everything
// is allocated before the first block.
namespace gui_forms::gui_host::vst3 {

struct ParameterValue final {
    std::size_t index{};
    // 0 to 1.
    double value{};
};

// The newest value of each parameter, from one thread to one other. A
// parameter waits at most once, so there is room for all of them always and
// no change is lost: only values that a newer one replaced. No locks, and no
// allocation after resize.
class ParameterMailbox final {
public:
    ParameterMailbox() = default;
    ParameterMailbox(const ParameterMailbox&) = delete;
    ParameterMailbox& operator=(const ParameterMailbox&) = delete;

    // Room for `count` parameters, all empty; while neither thread uses it.
    void resize(std::size_t count);
    // The sending thread.
    void post(const ParameterValue& change) noexcept;
    // The receiving thread; empty when nothing waits.
    [[nodiscard]] std::optional<ParameterValue> take() noexcept;

private:
    std::vector<std::atomic<double>> values_{};
    std::vector<std::atomic<bool>> waiting_{};
    // The waiting parameters in the order they came.
    std::vector<std::size_t> ring_{};
    // Counts since resize.
    std::atomic<std::size_t> posted_{0U};
    std::atomic<std::size_t> taken_{0U};
};

// The changes of one parameter in one block. Owned by a ChangeList, so its
// references are not counted.
class ChangePoints final : public Steinberg::Vst::IParamValueQueue {
public:
    ChangePoints() = default;
    ~ChangePoints() = default;
    ChangePoints(const ChangePoints&) = delete;
    ChangePoints& operator=(const ChangePoints&) = delete;

    void begin(Steinberg::Vst::ParamID id) noexcept;

    Steinberg::tresult PLUGIN_API queryInterface(const Steinberg::TUID id, void** object) noexcept override;
    Steinberg::uint32 PLUGIN_API addRef() noexcept override { return 1U; }
    Steinberg::uint32 PLUGIN_API release() noexcept override { return 1U; }
    Steinberg::Vst::ParamID PLUGIN_API getParameterId() noexcept override { return id_; }
    Steinberg::int32 PLUGIN_API getPointCount() noexcept override;
    Steinberg::tresult PLUGIN_API getPoint(Steinberg::int32 index, Steinberg::int32& offset,
                                           Steinberg::Vst::ParamValue& value) noexcept override;
    // When full, the newest point takes the last one's place.
    Steinberg::tresult PLUGIN_API addPoint(Steinberg::int32 offset, Steinberg::Vst::ParamValue value,
                                           Steinberg::int32& index) noexcept override;

private:
    struct Point final {
        Steinberg::int32 offset{};
        double value{};
    };
    static constexpr std::size_t capacity = 16U;

    Steinberg::Vst::ParamID id_{};
    std::size_t count_{};
    std::array<Point, capacity> points_{};
};

// The parameters that change in one block. Owned by the effect that lends
// it, so its references are not counted.
class ChangeList final : public Steinberg::Vst::IParameterChanges {
public:
    static constexpr std::size_t capacity = 64U;

    ChangeList() = default;
    ~ChangeList() = default;
    ChangeList(const ChangeList&) = delete;
    ChangeList& operator=(const ChangeList&) = delete;

    void clear() noexcept { count_ = 0U; }
    [[nodiscard]] bool full() const noexcept { return count_ == capacity; }

    Steinberg::tresult PLUGIN_API queryInterface(const Steinberg::TUID id, void** object) noexcept override;
    Steinberg::uint32 PLUGIN_API addRef() noexcept override { return 1U; }
    Steinberg::uint32 PLUGIN_API release() noexcept override { return 1U; }
    Steinberg::int32 PLUGIN_API getParameterCount() noexcept override { return static_cast<Steinberg::int32>(count_); }
    Steinberg::Vst::IParamValueQueue* PLUGIN_API getParameterData(Steinberg::int32 index) noexcept override;
    // The parameter's points, new or already there; null when full.
    Steinberg::Vst::IParamValueQueue* PLUGIN_API addParameterData(const Steinberg::Vst::ParamID& id,
                                                                  Steinberg::int32& index) noexcept override;

private:
    std::size_t count_{};
    std::array<ChangePoints, capacity> parameters_{};
};

// An effect's parameters by number, and the two mailboxes.
class ParameterFlow final {
public:
    ParameterFlow() = default;
    ParameterFlow(const ParameterFlow&) = delete;
    ParameterFlow& operator=(const ParameterFlow&) = delete;

    // The parameters there are, each once; before the first block.
    void set_ids(std::span<const Steinberg::Vst::ParamID> ids);
    // The place of `id` among the ids given; empty for an unknown one.
    [[nodiscard]] std::optional<std::size_t> index_of(Steinberg::Vst::ParamID id) const noexcept;

    // UI thread: a value for the effect's next block.
    void send(const ParameterValue& change) noexcept { to_run_.post(change); }
    // UI thread: a value the effect gave out.
    [[nodiscard]] std::optional<ParameterValue> receive() noexcept { return from_run_.take(); }
    // The run: moves what waits into `changes`; what does not fit waits on.
    void fill(ChangeList& changes) noexcept;
    // The run: passes on the last value of each change.
    void drain(ChangeList& changes) noexcept;

private:
    struct Place final {
        Steinberg::Vst::ParamID id{};
        std::size_t index{};
    };

    std::vector<Steinberg::Vst::ParamID> ids_{};
    // Sorted by id.
    std::vector<Place> places_{};
    ParameterMailbox to_run_{};
    ParameterMailbox from_run_{};
};

} // namespace gui_forms::gui_host::vst3
