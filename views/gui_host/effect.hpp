#pragma once

#include "gui_forms/application/application.hpp"
#include "gui_forms/window.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "outcome.hpp"

// The effect as the patch and the audio plan know it. A plug-in format is an
// adapter that implements EffectFormat and Effect in a folder of its own and
// is added to the catalogue by built_in_effects (effect_catalogue.cpp);
// nothing here, in the graph or in the audio plan names a format's types.
//
// Threads. The chain runs on a thread of its own, the run (chain_run.hpp),
// which survives an effect that crashes or hangs in it. begin, process and
// end are called there; everything else is called on the UI thread. An
// effect's calls come in this order, and each pair may repeat:
//
//   prepare (UI) - begin (run) - process, many times (run) - end (run) -
//   release (UI)
//
// When the run was given up inside another effect, the UI thread calls end
// in its place: nothing else calls this effect any more. set_parameter may be
// called while process runs: the effect hands the value over without a lock.
//
// Giving up. An effect that crashed or hung is never called into again, not
// even to end, release or destroy it, and neither is any other effect of the
// same loaded code: that code may be broken or hold a lock.
namespace gui_forms::gui_host {

// One bus in, one bus out, both stereo: the only layout the patch carries.
inline constexpr std::uint32_t bus_channels = 2U;

// Which effect a node stands for. `format` and `class_id` are what a layout
// file keeps; `name` is a label for people and decides nothing.
struct EffectIdentity final {
    std::string format{};
    std::string class_id{};
    std::string name{};
};

// What a format says of one effect before it is made.
struct EffectDescription final {
    EffectIdentity identity{};
    // Who makes it, for people.
    std::string vendor{};
};

// How the effect will be run until release.
struct EffectSetup final {
    std::uint32_t rate{};
    // The most frames one process call gives.
    std::uint32_t maximum_frames{};
};

// One block: `frames` samples in every channel. Input and output never
// overlap. Valid only during the call.
struct EffectBlock final {
    std::span<const std::span<const float>, bus_channels> input;
    std::span<const std::span<float>, bus_channels> output;
    // Frames given before this block since the audio started.
    std::uint64_t position{};
};

struct EffectParameter final {
    std::uint32_t id{};
    std::string name{};
    std::string unit{};
    double minimum{};
    double maximum{1.0};
    double initial{};
};

// A value as people read it: at most three decimals, without trailing
// zeros ("-60", "0.5", "-6.235").
[[nodiscard]] std::string value_text(double value);

// The most bytes of a name from outside that a sentence quotes.
inline constexpr std::size_t maximum_outside_text_bytes = 64U;

// Text from outside the program (a plug-in's description, a patch file), fit
// for a sentence: control characters become spaces, and text over
// maximum_outside_text_bytes is cut at a character's start and ends in an
// ellipsis.
[[nodiscard]] std::string outside_text(std::string_view text);

class Effect {
public:
    virtual ~Effect() = default;
    Effect(const Effect&) = delete;
    Effect& operator=(const Effect&) = delete;

    // Allocates everything process needs. Called while the audio is stopped;
    // a refusal leaves the effect unprepared.
    [[nodiscard]] virtual Outcome prepare(const EffectSetup& setup) = 0;
    // Ends what prepare began. Called while the audio is stopped.
    virtual void release() noexcept = 0;
    // The run: switches processing on, before the first block. False when
    // the effect failed.
    [[nodiscard]] virtual bool begin() noexcept = 0;
    // Switches processing off again; only after begin was called.
    virtual void end() noexcept = 0;
    // The run: fills the output from the input, with no allocation, wait,
    // lock, log or call into the user interface. False when the effect
    // failed; its output is then not used and the audio stops.
    [[nodiscard]] virtual bool process(const EffectBlock& block) noexcept = 0;
    // How many frames the output lags the input, once prepared.
    [[nodiscard]] virtual std::uint32_t latency_frames() const noexcept = 0;

    [[nodiscard]] virtual std::vector<EffectParameter> parameters() const = 0;
    [[nodiscard]] virtual double parameter(std::uint32_t id) const noexcept = 0;
    // False for an unknown parameter or a value outside its range.
    virtual bool set_parameter(std::uint32_t id, double value) noexcept = 0;

    // Called when this effect crashed or hung. From here on neither it nor
    // any effect of the same loaded code calls into that code; what they lent
    // it, and the code itself, stay for the life of the program.
    virtual void give_up() noexcept = 0;
    // Whether this effect's code was given up, here or through another
    // effect of it. Every other call then does nothing.
    [[nodiscard]] virtual bool given_up() const noexcept = 0;

protected:
    Effect() = default;
};

// What making an effect came to: the effect, or why there is none.
class EffectCreation final {
public:
    [[nodiscard]] static EffectCreation made(std::shared_ptr<Effect> effect);
    [[nodiscard]] static EffectCreation refused(std::string reason);

    // The effect, or null after a refusal.
    [[nodiscard]] std::shared_ptr<Effect> effect() const noexcept;
    // Why there is none; empty when there is one. Valid while this lives.
    [[nodiscard]] std::string_view reason() const& noexcept;
    std::string_view reason() const&& = delete;

private:
    explicit EffectCreation(std::variant<std::shared_ptr<Effect>, std::string> state);

    std::variant<std::shared_ptr<Effect>, std::string> state_;
};

// Why a plug-in that was looked at is not offered.
enum class RefusalKind : std::uint8_t {
    // It is offered.
    none,
    // Not made with the GUI.Forms plug-in kit.
    ordinary,
    // Made with the kit, but this GUI Host opens no plug-in yet.
    not_yet,
    // Made for another version of the kit's standard.
    other_version,
    // Its description cannot be read.
    damaged,
    // It holds no audio effect.
    no_effect,
    // The file picked is not a plug-in of any format here.
    not_a_plug_in,
};

// What looking at one plug-in came to.
struct Look final {
    // The plug-in, as people read it and as the catalogue keys it: a
    // search and a picked file name one plug-in alike.
    std::string looked_at{};
    RefusalKind refused{RefusalKind::none};
    // The sentence a person reads; empty when it is offered.
    std::string problem{};
};

// One step of looking for installed effects.
struct SearchStep final {
    // Whether there was nothing left to look at; `look` is then empty.
    bool finished{};
    Look look{};
};

// One plug-in format. Nothing is looked for until a person asks for it, and
// no plug-in's code runs in this version: a format reads files alone.
class EffectFormat {
public:
    virtual ~EffectFormat() = default;
    EffectFormat(const EffectFormat&) = delete;
    EffectFormat& operator=(const EffectFormat&) = delete;

    // The name a layout file keeps, and the one people see.
    [[nodiscard]] virtual std::string_view id() const noexcept = 0;
    // Starts looking through the places this format's effects are installed
    // in. Each search_next then looks at one plug-in.
    virtual void begin_search() = 0;
    [[nodiscard]] virtual SearchStep search_next() = 0;
    // The files a person may pick, as a file dialog's filter; empty for a
    // format that reads no files.
    [[nodiscard]] virtual std::string_view file_filter() const noexcept = 0;
    // Looks at the plug-in a person picked; not_a_plug_in when the file is
    // not one of this format's.
    [[nodiscard]] virtual Look add_file(const std::string& path) = 0;
    // The effects found so far that this format can make.
    [[nodiscard]] virtual std::vector<EffectDescription> effects() const = 0;
    // The effect of `class_id`, among those found and not given up. The id
    // may come from a file: it names an effect and never a path to load.
    [[nodiscard]] virtual EffectCreation make(std::string_view class_id) = 0;

protected:
    EffectFormat() = default;
};

// A plug-in that was looked at and is not offered, and why, as a person
// reads it.
struct EffectRefusal final {
    std::string looked_at{};
    RefusalKind kind{RefusalKind::ordinary};
    std::string reason{};
};

// The most refusals a catalogue keeps; the oldest go first.
inline constexpr std::size_t maximum_effect_refusals = 512U;

// The formats this build has.
class EffectCatalogue final {
public:
    EffectCatalogue() = default;

    void add(std::unique_ptr<EffectFormat> format);
    // The formats' searches, one after another.
    void begin_search();
    [[nodiscard]] SearchStep search_next();
    // What the last finished search came to, in one sentence for a person:
    // how many plug-ins it looked at, how many were refused and why. Empty
    // before a search has finished.
    [[nodiscard]] std::string search_summary() const;
    // Every format's files, as one file dialog filter; empty when no format
    // reads files.
    [[nodiscard]] std::string file_filter() const;
    // The first format's look that is not not_a_plug_in, else that.
    [[nodiscard]] Look add_file(const std::string& path);
    [[nodiscard]] std::vector<EffectDescription> effects() const;
    // A new effect for `identity`; a refusal says what is missing.
    [[nodiscard]] EffectCreation make(const EffectIdentity& identity) const;
    // What searches and picked files refused, one entry for each plug-in
    // looked at, the latest reason kept.
    [[nodiscard]] const std::vector<EffectRefusal>& refusals() const& noexcept { return refusals_; }
    const std::vector<EffectRefusal>& refusals() const&& = delete;

private:
    void note(const Look& look);

    std::vector<std::unique_ptr<EffectFormat>> formats_{};
    std::vector<EffectRefusal> refusals_{};
    // The format whose search is under way; formats_.size() for none.
    std::size_t searching_{};
    // The search under way or last finished: plug-ins looked at, and the
    // refused by kind (indexed by RefusalKind).
    std::size_t looked_{};
    std::array<std::size_t, 7> refused_{};
    bool searched_{};
};

// The catalogue of the formats built into this program: the built-in
// effects (built_in_format.hpp) first, then the plug-in formats. A format's
// adapter adds itself in this function's body, and nowhere else.
[[nodiscard]] EffectCatalogue built_in_effects();

} // namespace gui_forms::gui_host
