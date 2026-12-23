#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <thread>
#include <vector>

#include "../effect.hpp"
#include "interfaces.hpp"
#include "module.hpp"
#include "native_editor.hpp"
#include "parameter_flow.hpp"

namespace gui_forms::gui_host::vst3 {

// What a plug-in's controller calls when a person works in its editor or
// when it wants something of the host. Owned by the plug-in it serves, so
// its references are not counted.
class EditHandler final : public Steinberg::Vst::IComponentHandler {
public:
    // Made on the UI thread; `flow` outlives this.
    explicit EditHandler(ParameterFlow& flow) noexcept;
    ~EditHandler() = default;
    EditHandler(const EditHandler&) = delete;
    EditHandler& operator=(const EditHandler&) = delete;

    // Whether a restart was asked for since the last call.
    [[nodiscard]] bool take_restart() noexcept;

    Steinberg::tresult PLUGIN_API queryInterface(const Steinberg::TUID id, void** object) noexcept override;
    Steinberg::uint32 PLUGIN_API addRef() noexcept override { return 1U; }
    Steinberg::uint32 PLUGIN_API release() noexcept override { return 1U; }
    Steinberg::tresult PLUGIN_API beginEdit(Steinberg::Vst::ParamID id) noexcept override;
    Steinberg::tresult PLUGIN_API performEdit(Steinberg::Vst::ParamID id,
                                              Steinberg::Vst::ParamValue value) noexcept override;
    Steinberg::tresult PLUGIN_API endEdit(Steinberg::Vst::ParamID id) noexcept override;
    // Only notes it: the audio is stopped and the plug-in prepared again
    // later, never inside the plug-in's own call. Taken from any thread.
    Steinberg::tresult PLUGIN_API restartComponent(Steinberg::int32 flags) noexcept override;

private:
    ParameterFlow& flow_;
    std::thread::id home_;
    std::atomic<bool> restart_{false};
};

// One running copy of a plug-in: its two halves, their connection, and every
// buffer it is lent. The order of its calls is Effect's.
class PlugIn final {
public:
    explicit PlugIn(std::shared_ptr<Module> module);
    // Only after close said it is over, or before open.
    ~PlugIn() = default;
    PlugIn(const PlugIn&) = delete;
    PlugIn& operator=(const PlugIn&) = delete;

    // Makes both halves, connects them and settles the buses. After a
    // refusal, close is still to be called.
    [[nodiscard]] Outcome open(const ClassId& id);
    // Ends both halves. True when nothing of the plug-in is alive; false when
    // something still holds a reference, so that neither this object, which
    // it may call, nor the module may go.
    [[nodiscard]] bool close() noexcept;

    [[nodiscard]] Outcome prepare(const EffectSetup& setup);
    void release() noexcept;
    [[nodiscard]] bool begin() noexcept;
    void end() noexcept;
    [[nodiscard]] bool process(const EffectBlock& block) noexcept;
    [[nodiscard]] std::uint32_t latency_frames() const noexcept { return latency_; }

    [[nodiscard]] std::vector<EffectParameter> parameters() const;
    [[nodiscard]] double parameter(std::uint32_t id) const noexcept;
    bool set_parameter(std::uint32_t id, double value) noexcept;
    [[nodiscard]] bool attend() noexcept;

    // A new view of the plug-in's editor; empty when it has none.
    [[nodiscard]] Held<Steinberg::IPlugView> make_view() const noexcept;

    [[nodiscard]] Module& module() const noexcept { return *module_; }

private:
    struct Parameter final {
        EffectParameter shown{};
        // Whether people see it: not one the plug-in hides or only gives out.
        bool listed{};
        // Whether its range is the plug-in's own units, not 0 to 1.
        bool plain{};
    };
    // The buses of one direction, as they stand.
    struct BusSide final {
        std::vector<Steinberg::int32> channels{};
        std::vector<Steinberg::Vst::AudioBusBuffers> buffers{};
        // Every channel's samples, the main bus first.
        std::vector<float*> pointers{};
    };

    [[nodiscard]] Outcome make_controller();
    void connect() noexcept;
    void pass_state();
    void read_parameters();
    // Asks for stereo, then for mono; refuses what is neither.
    [[nodiscard]] Outcome settle_buses();
    void ask_arrangement(Steinberg::Vst::SpeakerArrangement wanted) noexcept;
    [[nodiscard]] Outcome read_buses();
    void lay_out_buffers(std::uint32_t maximum_frames);
    [[nodiscard]] std::span<float> main_samples(const BusSide& side, std::size_t channel,
                                                std::size_t frames) const noexcept;
    [[nodiscard]] double shown_value(const Parameter& parameter, double normalized) const noexcept;

    // First and last: everything below is code of this module.
    std::shared_ptr<Module> module_;
    ParameterFlow flow_{};
    EditHandler handler_{flow_};

    Held<Steinberg::Vst::IComponent> component_{};
    Held<Steinberg::Vst::IAudioProcessor> processor_{};
    Held<Steinberg::Vst::IEditController> controller_{};
    Held<Steinberg::Vst::IConnectionPoint> component_point_{};
    Held<Steinberg::Vst::IConnectionPoint> controller_point_{};
    // Whether the controller is an object of its own.
    bool separate_{};
    bool component_begun_{};
    bool controller_begun_{};
    bool component_connected_{};
    bool controller_connected_{};
    bool active_{};

    // In the order of the flow's ids.
    std::vector<Parameter> parameters_{};

    BusSide inputs_{};
    BusSide outputs_{};
    std::vector<float> samples_{};
    std::uint32_t maximum_frames_{};
    std::uint32_t latency_{};
    Steinberg::Vst::ProcessContext context_{};
    ChangeList changes_in_{};
    ChangeList changes_out_{};
};

// A plug-in as the patch and the audio plan know it.
class PlugInEffect final : public Effect {
public:
    [[nodiscard]] static EffectCreation make(std::shared_ptr<Module> module, const ClassId& id);
    // Ends the plug-in, unless it was given up or part of it will not end:
    // then it is let go of as it is, for the life of the program.
    ~PlugInEffect() override;

    [[nodiscard]] Outcome prepare(const EffectSetup& setup) override;
    void release() noexcept override;
    [[nodiscard]] bool begin() noexcept override;
    void end() noexcept override;
    [[nodiscard]] bool process(const EffectBlock& block) noexcept override;
    [[nodiscard]] std::uint32_t latency_frames() const noexcept override;
    [[nodiscard]] std::vector<EffectParameter> parameters() const override;
    [[nodiscard]] double parameter(std::uint32_t id) const noexcept override;
    bool set_parameter(std::uint32_t id, double value) noexcept override;
    [[nodiscard]] bool attend() noexcept override;
    [[nodiscard]] EffectEditor* editor() noexcept override;
    void give_up() noexcept override;
    [[nodiscard]] bool given_up() const noexcept override;

private:
    explicit PlugInEffect(std::shared_ptr<Module> module);

    std::unique_ptr<PlugIn> plug_in_;
#if defined(GUI_FORMS_FOREIGN_VIEW)
    // Before the plug-in's halves go, its view is out of its window.
    std::unique_ptr<NativeEditor> editor_;
#endif
};

} // namespace gui_forms::gui_host::vst3
