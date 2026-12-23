#include "plug_in.hpp"

#include <pluginterfaces/vst/vstspeaker.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace gui_forms::gui_host::vst3 {
namespace {

namespace Vst = Steinberg::Vst;

using Steinberg::int32;
using Steinberg::kInvalidArgument;
using Steinberg::kNotImplemented;
using Steinberg::kResultFalse;
using Steinberg::kResultOk;
using Steinberg::tresult;
using Steinberg::TUID;

// Past these a plug-in is refused, or its further parameters are not read.
constexpr int32 maximum_buses = 16;
constexpr int32 maximum_channels = 64;
constexpr int32 maximum_parameters = 16384;

constexpr int32 restarting_flags = Vst::kReloadComponent | Vst::kIoChanged | Vst::kLatencyChanged;

// Whether a call did what was asked, or the plug-in has nothing to do for it.
[[nodiscard]] bool agreed(tresult result) noexcept { return result == kResultOk || result == kNotImplemented; }

// One bit for each of `channels`.
[[nodiscard]] std::uint64_t channel_bits(int32 channels) noexcept {
    if (channels >= 64) {
        return ~std::uint64_t{0U};
    }
    const std::uint64_t bits = (std::uint64_t{1U} << static_cast<std::uint32_t>(channels)) - 1U;
    return bits;
}

// The channels of every bus of one direction; empty when there are more than
// this program lends buffers for, or the plug-in does not say.
[[nodiscard]] std::optional<std::vector<int32>> channels_of(Vst::IComponent& component, Vst::BusDirection direction) {
    const int32 count = component.getBusCount(Vst::kAudio, direction);
    if (count < 0 || count > maximum_buses) {
        return std::nullopt;
    }
    std::vector<int32> channels{};
    for (int32 index = 0; index < count; ++index) {
        Vst::BusInfo info{};
        const tresult told = component.getBusInfo(Vst::kAudio, direction, index, info);
        if (told != kResultOk || info.channelCount < 0 || info.channelCount > maximum_channels) {
            return std::nullopt;
        }
        channels.push_back(info.channelCount);
    }
    return channels;
}

[[nodiscard]] bool mono_or_stereo(const std::vector<int32>& channels) noexcept {
    const bool fits = !channels.empty() && (channels[0] == 1 || channels[0] == 2);
    return fits;
}

[[nodiscard]] int32 sum_of(const std::vector<int32>& channels) noexcept {
    int32 sum = 0;
    for (const int32 count : channels) {
        sum += count;
    }
    return sum;
}

// The arrangement of every bus of one direction, with the main one replaced.
[[nodiscard]] std::vector<Vst::SpeakerArrangement> arrangements_with(Vst::IAudioProcessor& processor,
                                                                    Vst::BusDirection direction, int32 count,
                                                                    Vst::SpeakerArrangement main) {
    std::vector<Vst::SpeakerArrangement> every{};
    for (int32 index = 0; index < count; ++index) {
        Vst::SpeakerArrangement standing = Vst::SpeakerArr::kEmpty;
        if (processor.getBusArrangement(direction, index, standing) != kResultOk) {
            standing = Vst::SpeakerArr::kEmpty;
        }
        every.push_back(index == 0 ? main : standing);
    }
    return every;
}

} // namespace

// -- the plug-in's calls ------------------------------------------------------------------

EditHandler::EditHandler(ParameterFlow& flow) noexcept : flow_(flow), home_(std::this_thread::get_id()) {}

bool EditHandler::take_restart() noexcept {
    const bool asked = restart_.exchange(false, std::memory_order_acq_rel);
    return asked;
}

tresult EditHandler::queryInterface(const TUID id, void** object) noexcept {
    const tresult answered = answer<Vst::IComponentHandler>(*this, Vst::IComponentHandler_iid, id, object);
    return answered;
}

tresult EditHandler::beginEdit(Vst::ParamID id) noexcept {
    return flow_.index_of(id).has_value() ? kResultOk : kInvalidArgument;
}

// One thread sends to the run, the UI's; a plug-in that edits from another
// is refused.
tresult EditHandler::performEdit(Vst::ParamID id, Vst::ParamValue value) noexcept {
    const std::optional<std::size_t> index = flow_.index_of(id);
    if (!index.has_value() || !std::isfinite(value)) {
        return kInvalidArgument;
    }
    if (std::this_thread::get_id() != home_) {
        return kResultFalse;
    }
    flow_.send(ParameterValue{.index = *index, .value = std::clamp(value, 0.0, 1.0)});
    return kResultOk;
}

tresult EditHandler::endEdit(Vst::ParamID id) noexcept {
    return flow_.index_of(id).has_value() ? kResultOk : kInvalidArgument;
}

// The other flags say that something the controller tells has changed; it is
// asked afresh each time it is shown.
tresult EditHandler::restartComponent(int32 flags) noexcept {
    if ((flags & restarting_flags) != 0) {
        restart_.store(true, std::memory_order_release);
    }
    return kResultOk;
}

// -- the two halves -----------------------------------------------------------------------

PlugIn::PlugIn(std::shared_ptr<Module> module) : module_(std::move(module)) {}

Outcome PlugIn::open(const ClassId& id) {
    component_ = (*module_).make<Vst::IComponent>(id, Vst::IComponent_iid);
    if (!component_.present()) {
        return Outcome::refused("The plug-in did not make this effect.");
    }
    component_begun_ = (*component_).initialize(&(*module_).context()) == kResultOk;
    if (!component_begun_) {
        return Outcome::refused("The plug-in could not start this effect.");
    }
    processor_ = interface_of<Vst::IAudioProcessor>(*component_, Vst::IAudioProcessor_iid);
    if (!processor_.present()) {
        return Outcome::refused("This effect does not process audio.");
    }
    if ((*processor_).canProcessSampleSize(Vst::kSample32) != kResultOk) {
        return Outcome::refused("This effect does not take 32-bit samples, the only kind this program plays.");
    }
    Outcome fits = settle_buses();
    if (!fits.succeeded()) {
        return fits;
    }
    Outcome controlled = make_controller();
    if (!controlled.succeeded()) {
        return controlled;
    }
    connect();
    pass_state();
    read_parameters();
    // What it asked for while it was being made is met by its first prepare.
    static_cast<void>(handler_.take_restart());
    return Outcome::done();
}

// The controller is the component itself in some plug-ins, an object of a
// class the component names in most, and missing in a few, which then have
// no parameters.
Outcome PlugIn::make_controller() {
    controller_ = interface_of<Vst::IEditController>(*component_, Vst::IEditController_iid);
    if (!controller_.present()) {
        ClassId id{};
        if ((*component_).getControllerClassId(id.bytes) != kResultOk) {
            return Outcome::done();
        }
        controller_ = (*module_).make<Vst::IEditController>(id, Vst::IEditController_iid);
        if (!controller_.present()) {
            return Outcome::done();
        }
        separate_ = true;
        controller_begun_ = (*controller_).initialize(&(*module_).context()) == kResultOk;
        if (!controller_begun_) {
            return Outcome::refused("The plug-in could not start this effect's parameters.");
        }
    }
    static_cast<void>((*controller_).setComponentHandler(&handler_));
    return Outcome::done();
}

// Only halves that are two objects talk to each other, and only when both
// want to.
void PlugIn::connect() noexcept {
    if (!separate_) {
        return;
    }
    component_point_ = interface_of<Vst::IConnectionPoint>(*component_, Vst::IConnectionPoint_iid);
    controller_point_ = interface_of<Vst::IConnectionPoint>(*controller_, Vst::IConnectionPoint_iid);
    if (!component_point_.present() || !controller_point_.present()) {
        return;
    }
    component_connected_ = (*component_point_).connect(controller_point_.get()) == kResultOk;
    controller_connected_ = (*controller_point_).connect(component_point_.get()) == kResultOk;
}

// The controller starts from what the component starts with.
void PlugIn::pass_state() {
    if (!separate_) {
        return;
    }
    const Held<Steinberg::IBStream> stream = Held<Steinberg::IBStream>::adopt(new MemoryStream());
    if ((*component_).getState(stream.get()) != kResultOk) {
        return;
    }
    if ((*stream).seek(0, Steinberg::IBStream::kIBSeekSet, nullptr) == kResultOk) {
        // A controller without use for it may refuse.
        static_cast<void>((*controller_).setComponentState(stream.get()));
    }
}

void PlugIn::read_parameters() {
    parameters_.clear();
    std::vector<Vst::ParamID> ids{};
    const int32 count = controller_.present() ? std::min((*controller_).getParameterCount(), maximum_parameters) : 0;
    for (int32 index = 0; index < count; ++index) {
        Vst::ParameterInfo info{};
        if ((*controller_).getParameterInfo(index, info) != kResultOk) {
            continue;
        }
        Parameter parameter{};
        parameter.shown.id = info.id;
        parameter.shown.name = text_of(std::span<const char16_t>(info.title));
        parameter.shown.unit = text_of(std::span<const char16_t>(info.units));
        parameter.listed = (info.flags & (Vst::ParameterInfo::kIsReadOnly | Vst::ParameterInfo::kIsHidden)) == 0;
        const double low = (*controller_).normalizedParamToPlain(info.id, 0.0);
        const double high = (*controller_).normalizedParamToPlain(info.id, 1.0);
        parameter.plain = std::isfinite(low) && std::isfinite(high) && low < high;
        if (parameter.plain) {
            parameter.shown.minimum = low;
            parameter.shown.maximum = high;
        }
        parameter.shown.initial = shown_value(parameter, info.defaultNormalizedValue);
        ids.push_back(info.id);
        parameters_.push_back(std::move(parameter));
    }
    flow_.set_ids(ids);
}

Held<Steinberg::IPlugView> PlugIn::make_view() const noexcept {
    if (!controller_.present()) {
        return Held<Steinberg::IPlugView>{};
    }
    Held<Steinberg::IPlugView> view =
        Held<Steinberg::IPlugView>::adopt((*controller_).createView(Vst::ViewType::kEditor));
    return view;
}

bool PlugIn::close() noexcept {
    release();
    if (controller_.present()) {
        static_cast<void>((*controller_).setComponentHandler(nullptr));
    }
    if (component_connected_) {
        static_cast<void>((*component_point_).disconnect(controller_point_.get()));
    }
    if (controller_connected_) {
        static_cast<void>((*controller_point_).disconnect(component_point_.get()));
    }
    component_connected_ = false;
    controller_connected_ = false;
    static_cast<void>(component_point_.let_go());
    static_cast<void>(controller_point_.let_go());
    static_cast<void>(processor_.let_go());
    if (component_begun_) {
        static_cast<void>((*component_).terminate());
    }
    if (controller_begun_) {
        static_cast<void>((*controller_).terminate());
    }
    component_begun_ = false;
    controller_begun_ = false;
    // Each object is over when its last reference here is.
    const std::uint32_t controller_left = controller_.let_go();
    const std::uint32_t component_left = component_.let_go();
    const bool over = component_left == 0U && (!separate_ || controller_left == 0U);
    return over;
}

// -- the buses ----------------------------------------------------------------------------

Outcome PlugIn::settle_buses() {
    ask_arrangement(Vst::SpeakerArr::kStereo);
    Outcome fits = read_buses();
    if (fits.succeeded()) {
        return fits;
    }
    ask_arrangement(Vst::SpeakerArr::kMono);
    return read_buses();
}

// A plug-in that will not take the arrangement keeps the one it has or takes
// the nearest; what stands is read afterwards.
void PlugIn::ask_arrangement(Vst::SpeakerArrangement wanted) noexcept {
    const int32 inputs = (*component_).getBusCount(Vst::kAudio, Vst::kInput);
    const int32 outputs = (*component_).getBusCount(Vst::kAudio, Vst::kOutput);
    if (inputs < 1 || outputs < 1 || inputs > maximum_buses || outputs > maximum_buses) {
        return;
    }
    std::vector<Vst::SpeakerArrangement> in = arrangements_with(*processor_, Vst::kInput, inputs, wanted);
    std::vector<Vst::SpeakerArrangement> out = arrangements_with(*processor_, Vst::kOutput, outputs, wanted);
    static_cast<void>((*processor_).setBusArrangements(in.data(), inputs, out.data(), outputs));
}

Outcome PlugIn::read_buses() {
    std::optional<std::vector<int32>> in = channels_of(*component_, Vst::kInput);
    std::optional<std::vector<int32>> out = channels_of(*component_, Vst::kOutput);
    if (!in.has_value() || !out.has_value()) {
        return Outcome::refused("This effect has more inputs or outputs than this program can give it.");
    }
    if ((*in).empty()) {
        return Outcome::refused("This effect has no audio input: it is an instrument or a sound source, and only "
                                "effects fit in this patch.");
    }
    if ((*out).empty()) {
        return Outcome::refused("This effect has no audio output, so nothing could follow it.");
    }
    if (!mono_or_stereo(*in) || !mono_or_stereo(*out)) {
        return Outcome::refused("This effect takes " + std::to_string((*in)[0]) + " channels and gives " +
                                std::to_string((*out)[0]) + ". Only mono and stereo effects fit in this patch.");
    }
    inputs_.channels = std::move(*in);
    outputs_.channels = std::move(*out);
    return Outcome::done();
}

// The main buses have samples of their own. The other inputs all read one
// channel of silence; the other outputs each write where nobody listens.
void PlugIn::lay_out_buffers(std::uint32_t maximum_frames) {
    maximum_frames_ = maximum_frames;
    const std::size_t frames = maximum_frames;
    const std::size_t main_in = static_cast<std::size_t>(inputs_.channels[0]);
    const std::size_t every_in = static_cast<std::size_t>(sum_of(inputs_.channels));
    const std::size_t every_out = static_cast<std::size_t>(sum_of(outputs_.channels));
    samples_.assign((main_in + 1U + every_out) * frames, 0.0F);
    inputs_.pointers.clear();
    for (std::size_t channel = 0U; channel < every_in; ++channel) {
        inputs_.pointers.push_back(samples_.data() + std::min(channel, main_in) * frames);
    }
    outputs_.pointers.clear();
    for (std::size_t channel = 0U; channel < every_out; ++channel) {
        outputs_.pointers.push_back(samples_.data() + (main_in + 1U + channel) * frames);
    }
    for (BusSide* const side : std::array<BusSide*, 2>{&inputs_, &outputs_}) {
        (*side).buffers.assign((*side).channels.size(), Vst::AudioBusBuffers{});
        std::size_t first = 0U;
        for (std::size_t bus = 0U; bus < (*side).channels.size(); ++bus) {
            const int32 channels = (*side).channels[bus];
            (*side).buffers[bus].numChannels = channels;
            (*side).buffers[bus].channelBuffers32 = (*side).pointers.data() + first;
            first += static_cast<std::size_t>(channels);
        }
    }
}

// -- the audio ----------------------------------------------------------------------------

Outcome PlugIn::prepare(const EffectSetup& setup) {
    release();
    // Asked again each time: a restart may have been about the buses.
    Outcome fits = settle_buses();
    if (!fits.succeeded()) {
        return fits;
    }
    lay_out_buffers(setup.maximum_frames);
    Vst::ProcessSetup asked{};
    asked.processMode = Vst::kRealtime;
    asked.symbolicSampleSize = Vst::kSample32;
    asked.maxSamplesPerBlock = static_cast<int32>(setup.maximum_frames);
    asked.sampleRate = static_cast<double>(setup.rate);
    if (!agreed((*processor_).setupProcessing(asked))) {
        return Outcome::refused("It does not play at " + std::to_string(setup.rate) + " Hz in blocks of " +
                                std::to_string(setup.maximum_frames) + " frames.");
    }
    if (!agreed((*component_).activateBus(Vst::kAudio, Vst::kInput, 0, true)) ||
        !agreed((*component_).activateBus(Vst::kAudio, Vst::kOutput, 0, true))) {
        return Outcome::refused("Its input or output could not be opened.");
    }
    if (!agreed((*component_).setActive(true))) {
        return Outcome::refused("It could not be made ready to play.");
    }
    active_ = true;
    latency_ = (*processor_).getLatencySamples();
    context_ = Vst::ProcessContext{};
    context_.sampleRate = asked.sampleRate;
    context_.state = Vst::ProcessContext::kContTimeValid;
    static_cast<void>(handler_.take_restart());
    return Outcome::done();
}

void PlugIn::release() noexcept {
    if (active_) {
        static_cast<void>((*component_).setActive(false));
    }
    active_ = false;
}

bool PlugIn::begin() noexcept {
    const bool begun = agreed((*processor_).setProcessing(true));
    return begun;
}

void PlugIn::end() noexcept { static_cast<void>((*processor_).setProcessing(false)); }

std::span<float> PlugIn::main_samples(const BusSide& side, std::size_t channel, std::size_t frames) const noexcept {
    const std::span<float> samples(side.pointers[channel], frames);
    return samples;
}

// The plug-in only ever sees buffers of its own; the block's are copied. A
// mono plug-in hears the mean of both channels and is heard in both.
bool PlugIn::process(const EffectBlock& block) noexcept {
    const std::size_t frames = block.input[0].size();
    if (frames == 0U || frames > maximum_frames_) {
        return false;
    }
    if (inputs_.channels[0] == 1) {
        const std::span<float> mono = main_samples(inputs_, 0U, frames);
        for (std::size_t frame = 0U; frame < frames; ++frame) {
            mono[frame] = 0.5F * (block.input[0][frame] + block.input[1][frame]);
        }
    } else {
        for (std::size_t channel = 0U; channel < bus_channels; ++channel) {
            const std::span<float> samples = main_samples(inputs_, channel, frames);
            std::copy(block.input[channel].begin(), block.input[channel].end(), samples.begin());
        }
    }
    for (std::size_t bus = 0U; bus < inputs_.buffers.size(); ++bus) {
        inputs_.buffers[bus].silenceFlags = bus == 0U ? 0U : channel_bits(inputs_.channels[bus]);
    }
    for (Vst::AudioBusBuffers& bus : outputs_.buffers) {
        bus.silenceFlags = 0U;
    }

    context_.projectTimeSamples = static_cast<Vst::TSamples>(block.position);
    context_.continousTimeSamples = context_.projectTimeSamples;
    flow_.fill(changes_in_);
    changes_out_.clear();
    Vst::ProcessData data{};
    data.processMode = Vst::kRealtime;
    data.symbolicSampleSize = Vst::kSample32;
    data.numSamples = static_cast<int32>(frames);
    data.numInputs = static_cast<int32>(inputs_.buffers.size());
    data.numOutputs = static_cast<int32>(outputs_.buffers.size());
    data.inputs = inputs_.buffers.data();
    data.outputs = outputs_.buffers.data();
    data.inputParameterChanges = &changes_in_;
    data.outputParameterChanges = &changes_out_;
    data.processContext = &context_;
    if ((*processor_).process(data) != kResultOk) {
        return false;
    }
    flow_.drain(changes_out_);

    const std::size_t given = static_cast<std::size_t>(outputs_.channels[0]);
    for (std::size_t channel = 0U; channel < bus_channels; ++channel) {
        const std::span<float> samples = main_samples(outputs_, std::min(channel, given - 1U), frames);
        std::copy(samples.begin(), samples.end(), block.output[channel].begin());
    }
    return true;
}

// -- the parameters -----------------------------------------------------------------------

double PlugIn::shown_value(const Parameter& parameter, double normalized) const noexcept {
    const double held = std::isfinite(normalized) ? std::clamp(normalized, 0.0, 1.0) : 0.0;
    if (!parameter.plain) {
        return held;
    }
    const double plain = (*controller_).normalizedParamToPlain(parameter.shown.id, held);
    if (!std::isfinite(plain)) {
        return parameter.shown.minimum;
    }
    return std::clamp(plain, parameter.shown.minimum, parameter.shown.maximum);
}

std::vector<EffectParameter> PlugIn::parameters() const {
    std::vector<EffectParameter> listed{};
    for (const Parameter& parameter : parameters_) {
        if (parameter.listed) {
            listed.push_back(parameter.shown);
        }
    }
    return listed;
}

double PlugIn::parameter(std::uint32_t id) const noexcept {
    const std::optional<std::size_t> index = flow_.index_of(id);
    if (!index.has_value()) {
        return 0.0;
    }
    const double value = shown_value(parameters_[*index], (*controller_).getParamNormalized(id));
    return value;
}

// The controller shows it, and the run hears it with the next block.
bool PlugIn::set_parameter(std::uint32_t id, double value) noexcept {
    const std::optional<std::size_t> index = flow_.index_of(id);
    if (!index.has_value()) {
        return false;
    }
    const Parameter& parameter = parameters_[*index];
    if (!(value >= parameter.shown.minimum && value <= parameter.shown.maximum)) {
        return false;
    }
    const double normalized = parameter.plain ? (*controller_).plainParamToNormalized(id, value) : value;
    if (!std::isfinite(normalized)) {
        return false;
    }
    const double held = std::clamp(normalized, 0.0, 1.0);
    static_cast<void>((*controller_).setParamNormalized(id, held));
    flow_.send(ParameterValue{.index = *index, .value = held});
    return true;
}

bool PlugIn::attend() noexcept {
    // No more than each parameter once, however fast the run gives them out.
    for (std::size_t count = 0U; count < parameters_.size(); ++count) {
        const std::optional<ParameterValue> given = flow_.receive();
        if (!given.has_value()) {
            break;
        }
        const double held = std::clamp((*given).value, 0.0, 1.0);
        static_cast<void>((*controller_).setParamNormalized(parameters_[(*given).index].shown.id, held));
    }
    const bool restart = handler_.take_restart();
    return restart;
}

// -- the effect ---------------------------------------------------------------------------

PlugInEffect::PlugInEffect(std::shared_ptr<Module> module) : plug_in_(std::make_unique<PlugIn>(std::move(module))) {
#if defined(GUI_FORMS_FOREIGN_VIEW)
    editor_ = std::make_unique<NativeEditor>(*plug_in_);
#endif
}

EffectCreation PlugInEffect::make(std::shared_ptr<Module> module, const ClassId& id) {
    const std::shared_ptr<PlugInEffect> made(new PlugInEffect(std::move(module)));
    const Outcome opened = (*(*made).plug_in_).open(id);
    if (!opened.succeeded()) {
        return EffectCreation::refused(std::string(opened.reason()));
    }
    return EffectCreation::made(made);
}

PlugInEffect::~PlugInEffect() {
#if defined(GUI_FORMS_FOREIGN_VIEW)
    (*editor_).close();
#endif
    if (given_up() || !(*plug_in_).close()) {
#if defined(GUI_FORMS_FOREIGN_VIEW)
        // What is left of the plug-in may still call its frame and its loop.
        static_cast<void>(editor_.release());
#endif
        static_cast<void>(plug_in_.release());
    }
}

Outcome PlugInEffect::prepare(const EffectSetup& setup) {
    if (given_up()) {
        return Outcome::refused("Its plug-in crashed or stopped answering. Restart the program to use it again.");
    }
    Outcome prepared = (*plug_in_).prepare(setup);
    return prepared;
}

void PlugInEffect::release() noexcept {
    if (!given_up()) {
        (*plug_in_).release();
    }
}

bool PlugInEffect::begin() noexcept {
    const bool begun = (*plug_in_).begin();
    return begun;
}

void PlugInEffect::end() noexcept { (*plug_in_).end(); }

bool PlugInEffect::process(const EffectBlock& block) noexcept {
    const bool processed = (*plug_in_).process(block);
    return processed;
}

std::uint32_t PlugInEffect::latency_frames() const noexcept {
    const std::uint32_t frames = (*plug_in_).latency_frames();
    return frames;
}

std::vector<EffectParameter> PlugInEffect::parameters() const {
    std::vector<EffectParameter> listed{};
    if (!given_up()) {
        listed = (*plug_in_).parameters();
    }
    return listed;
}

double PlugInEffect::parameter(std::uint32_t id) const noexcept {
    const double value = given_up() ? 0.0 : (*plug_in_).parameter(id);
    return value;
}

bool PlugInEffect::set_parameter(std::uint32_t id, double value) noexcept {
    const bool set = !given_up() && (*plug_in_).set_parameter(id, value);
    return set;
}

bool PlugInEffect::attend() noexcept {
    const bool restart = !given_up() && (*plug_in_).attend();
    return restart;
}

EffectEditor* PlugInEffect::editor() noexcept {
#if defined(GUI_FORMS_FOREIGN_VIEW)
    return editor_.get();
#else
    return nullptr;
#endif
}

void PlugInEffect::give_up() noexcept { (*plug_in_).module().give_up(); }

bool PlugInEffect::given_up() const noexcept {
    const bool lost = (*plug_in_).module().given_up();
    return lost;
}

} // namespace gui_forms::gui_host::vst3
