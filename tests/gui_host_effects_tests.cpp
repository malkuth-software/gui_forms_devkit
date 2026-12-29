// What GUI_Host offers and plays (views/gui_host/effect.hpp). The classes
// hunted:
//
// - An effect made with the kit that jumps: its first block after a start, a
//   restart or a change of route is not what it plays at rest with the values
//   it holds, or a change of a value while it plays lands in fewer than 16
//   frames. Every built-in kit effect, every parameter, at its ends and its
//   middle, through the Effect interface the chain plays it by.
// - A VST3 bundle answered wrongly from its files: the wrong kind or no
//   sentence, a name not fit to quote, or anything of a plug-in offered at
//   all while no plug-in may be opened. Bundles are written for each kind,
//   and a search of a folder of them must refuse and count every one.
#include "gui_host/built_in_format.hpp"
#include "gui_host/effect.hpp"
#include "gui_host/vst3/plug_in_format.hpp"
#include "gui_host/vst3/standard_mark.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace {
using namespace gui_forms;
using namespace gui_forms::gui_host;

void require(bool condition, const std::string& message) {
    if (condition) return;
    std::cerr << message << '\n';
    std::exit(1);
}

constexpr std::uint32_t rate = 48000U;
constexpr std::uint32_t frames = 64U;
constexpr std::array<float, bus_channels> held_input{{0.5F, -0.25F}};

// One block of a constant input; the output, channel after channel.
class Player final {
public:
    explicit Player(Effect& effect) : effect_(effect) {
        for (std::size_t channel = 0U; channel < bus_channels; ++channel) {
            input_[channel].assign(frames, held_input[channel]);
            output_[channel].assign(frames, 0.0F);
        }
    }

    void start(const std::string& where) {
        const Outcome prepared = effect_.prepare(EffectSetup{.rate = rate, .maximum_frames = frames});
        require(prepared.succeeded(), where + "it prepares");
        require(effect_.begin(), where + "it begins");
    }

    void stop() {
        effect_.end();
        effect_.release();
    }

    // The frames of one block, as [channel][frame].
    std::array<std::vector<float>, bus_channels> block(const std::string& where) {
        const std::array<std::span<const float>, bus_channels> in{{input_[0], input_[1]}};
        const std::array<std::span<float>, bus_channels> out{{output_[0], output_[1]}};
        require(effect_.process(EffectBlock{.input = in, .output = out, .position = position_}), where + "it plays");
        position_ += frames;
        return output_;
    }

private:
    Effect& effect_;
    std::array<std::vector<float>, bus_channels> input_{};
    std::array<std::vector<float>, bus_channels> output_{};
    std::uint64_t position_{};
};

[[nodiscard]] float close_enough(float steady) { return 1.0e-4F * std::max(1.0F, std::fabs(steady)); }

// Blocks until the output rests; the frame it rests at.
[[nodiscard]] std::array<float, bus_channels> rest(Player& player, const std::string& where) {
    std::array<std::vector<float>, bus_channels> last{};
    for (int block = 0; block < 4; ++block) {
        last = player.block(where);
    }
    return {{last[0].back(), last[1].back()}};
}

// The first block starts at `steady`, and every frame of it stays there.
void starts_at(Player& player, const std::array<float, bus_channels>& steady, const std::string& where) {
    const std::array<std::vector<float>, bus_channels> first = player.block(where);
    for (std::size_t channel = 0U; channel < bus_channels; ++channel) {
        for (const float sample : first[channel]) {
            require(std::fabs(sample - steady[channel]) <= close_enough(steady[channel]),
                    where + "it jumps: " + std::to_string(sample) + " where it rests at " +
                        std::to_string(steady[channel]));
        }
    }
}

// A start, a restart and a change of value for one parameter, from `from`
// to `to`.
void plays_without_a_jump(Effect& effect, const EffectParameter& parameter, double from, double to,
                          const std::string& name) {
    const std::string where = name + ", " + parameter.name + " " + value_text(from) + " to " + value_text(to) + ": ";
    require(effect.set_parameter(parameter.id, from), where + "it takes the value");
    Player player(effect);
    // Where it rests with `from`: played from a start with `from` held, after
    // the start's own first block.
    player.start(where + "start: ");
    std::array<float, bus_channels> steady = rest(player, where + "start: ");
    player.stop();
    // A start with the value held is at rest from its first frame.
    player.start(where + "start: ");
    starts_at(player, steady, where + "start: ");
    steady = rest(player, where + "start: ");
    // A restart, as a change of route makes one, plays on where it was.
    player.stop();
    player.start(where + "restart: ");
    starts_at(player, steady, where + "restart: ");
    // A change while it plays glides over 16 frames or more.
    require(effect.set_parameter(parameter.id, to), where + "it takes the change");
    std::array<float, bus_channels> previous = steady;
    std::array<std::array<std::vector<float>, bus_channels>, 4> blocks{};
    for (std::array<std::vector<float>, bus_channels>& block : blocks) {
        block = player.block(where + "change: ");
    }
    const std::array<float, bus_channels> after{{blocks[3][0].back(), blocks[3][1].back()}};
    for (std::size_t channel = 0U; channel < bus_channels; ++channel) {
        const float largest = std::fabs(after[channel] - steady[channel]) / 16.0F + close_enough(after[channel]);
        for (const std::array<std::vector<float>, bus_channels>& block : blocks) {
            for (const float sample : block[channel]) {
                require(std::fabs(sample - previous[channel]) <= largest,
                        where + "change: a step of " + std::to_string(sample - previous[channel]) +
                            " in one frame, of " + std::to_string(after[channel] - steady[channel]) + " in all");
                previous[channel] = sample;
            }
        }
    }
    player.stop();
    require(effect.set_parameter(parameter.id, parameter.initial), where + "it takes its initial value again");
}

void test_kit_effects_never_jump() {
    EffectCatalogue catalogue = built_in_effects();
    std::size_t played = 0U;
    for (const EffectDescription& description : catalogue.effects()) {
        if (description.identity.format != built_in_format_id) {
            continue;
        }
        const EffectCreation made = catalogue.make(description.identity);
        const std::shared_ptr<Effect> effect = made.effect();
        require(effect != nullptr, description.identity.name + " is made");
        for (const EffectParameter& parameter : (*effect).parameters()) {
            const double middle = (parameter.minimum + parameter.maximum) / 2.0;
            plays_without_a_jump(*effect, parameter, parameter.minimum, parameter.maximum, description.identity.name);
            plays_without_a_jump(*effect, parameter, parameter.maximum, parameter.minimum, description.identity.name);
            plays_without_a_jump(*effect, parameter, middle, parameter.minimum, description.identity.name);
        }
        ++played;
    }
    require(played > 0U, "there are built-in effects to play");
}

// -- VST3 bundles ---------------------------------------------------------------------------

constexpr std::string_view marked_id = "0123456789ABCDEF0123456789ABCDEF";
constexpr std::string_view unmarked_id = "FEDCBA9876543210FEDCBA9876543210";

class Folder final {
public:
    Folder() {
        root_ = std::filesystem::temp_directory_path() /
                ("gui_host_effects_tests_" + std::to_string(static_cast<unsigned long long>(std::rand())));
        std::error_code error{};
        std::filesystem::remove_all(root_, error);
        std::filesystem::create_directories(root_);
    }
    ~Folder() {
        std::error_code error{};
        std::filesystem::remove_all(root_, error);
    }
    Folder(const Folder&) = delete;
    Folder& operator=(const Folder&) = delete;

    // A bundle; with a description when `description` is not empty.
    [[nodiscard]] std::filesystem::path bundle(std::string_view name, std::string_view description) const {
        const std::filesystem::path bundle = root_ / (std::string(name) + ".vst3");
        std::filesystem::create_directories(bundle / "Contents" / "Resources");
        if (!description.empty()) {
            std::ofstream file(bundle / "Contents" / "Resources" / "moduleinfo.json", std::ios::binary);
            file << description;
        }
        return bundle;
    }
    [[nodiscard]] const std::filesystem::path& root() const noexcept { return root_; }

private:
    std::filesystem::path root_{};
};

[[nodiscard]] std::string effect_class(std::string_view id, std::string_view sub_categories) {
    return "{\"CID\":\"" + std::string(id) + "\",\"Category\":\"Audio Module Class\",\"Name\":\"x\","
           "\"Sub Categories\":[" + std::string(sub_categories) + "]}";
}

[[nodiscard]] std::string description_of(std::string_view name, std::string_view classes) {
    return "{\"Name\":\"" + std::string(name) + "\",\"Version\":\"1.0\",\"Classes\":[" + std::string(classes) + "]}";
}

void answers(const vst3::MarkCheck& check, RefusalKind kind, std::string_view name, const std::string& what) {
    require(check.refused == kind, what + ": the wrong kind");
    require(check.name == name, what + ": named " + check.name);
    require(check.sentence.find("\xE2\x80\x9C" + std::string(name) + "\xE2\x80\x9D") != std::string::npos,
            what + ": the sentence quotes the name: " + check.sentence);
    require(check.sentence.ends_with("Nothing of it was loaded."), what + ": the sentence says nothing was loaded");
}

void test_bundles_are_answered_from_their_files() {
    const Folder folder{};
    answers(vst3::check_standard_mark(folder.bundle("Plain", std::string_view{})), RefusalKind::ordinary, "Plain",
            "a bundle without a description");
    answers(vst3::check_standard_mark(folder.bundle("Tape", description_of("Warm Tape", effect_class(unmarked_id,
                                                                                                      "\"Fx\"")))),
            RefusalKind::ordinary, "Warm Tape", "an ordinary effect");
    const vst3::MarkCheck ours = vst3::check_standard_mark(folder.bundle(
        "Ours", description_of("Our Trim", effect_class(marked_id, "\"Fx\",\"GUI.Forms 1\"") + "," +
                                               effect_class(unmarked_id, "\"Fx\"") +
                                               ",{\"CID\":\"" + std::string(unmarked_id) +
                                               "\",\"Category\":\"Component Controller Class\",\"Sub Categories\":"
                                               "[\"GUI.Forms 1\"]}")));
    answers(ours, RefusalKind::not_yet, "Our Trim", "a marked effect");
    require(ours.sentence.find("cannot open plug-ins yet") != std::string::npos, "a marked one is told why");
    answers(vst3::check_standard_mark(folder.bundle(
                "Later", description_of("Later", effect_class(marked_id, "\"GUI.Forms 2\"")))),
            RefusalKind::other_version, "Later", "another version of the mark");
    answers(vst3::check_standard_mark(folder.bundle(
                "Synth", description_of("Synth", "{\"CID\":\"" + std::string(marked_id) +
                                                     "\",\"Category\":\"Component Controller Class\"}"))),
            RefusalKind::no_effect, "Synth", "no audio effect");
    answers(vst3::check_standard_mark(folder.bundle("Broken", "{\"Name\":")), RefusalKind::damaged, "Broken",
            "a description that is not JSON");
    answers(vst3::check_standard_mark(folder.bundle("Flat", "{\"Name\":\"Flat\",\"Classes\":{}}")),
            RefusalKind::damaged, "Flat", "classes that are not a list");
    // A name from a file is quoted only once fit: no control characters,
    // and not past 64 bytes and an ellipsis.
    const std::string long_name = "Tab\\there" + std::string(200U, 'x');
    const vst3::MarkCheck cleaned =
        vst3::check_standard_mark(folder.bundle("Long", description_of(long_name, effect_class(unmarked_id, ""))));
    bool control = false;
    for (const char byte : cleaned.name) {
        control = control || static_cast<unsigned char>(byte) < 0x20U;
    }
    require(cleaned.name.size() <= 64U + 3U && cleaned.name.ends_with("\xE2\x80\xA6") && !control,
            "a long name with a tab is cut and cleaned: " + cleaned.name);
    answers(cleaned, RefusalKind::ordinary, cleaned.name, "a long name");
}

// Through the catalogue, as the window and the tools see it: nothing of a
// plug-in is offered or made, every refusal is kept once by its bundle, and
// a search of this system's folders counts what it refused.
// A catalogue of the built-in effects and a VST3 format over `folder`.
[[nodiscard]] EffectCatalogue catalogue_over(const Folder& folder) {
    EffectCatalogue catalogue{};
    catalogue.add(make_built_in_format());
    catalogue.add(vst3::make_format(std::vector<std::filesystem::path>{folder.root()}));
    return catalogue;
}

// Through the catalogue, as the window and the tools see it: nothing of a
// plug-in is offered or made, every refusal is kept once by its bundle, and
// a search counts what it refused, by kind. Only bundles the test writes are
// searched.
void test_no_plug_in_is_offered() {
    const Folder folder{};
    const std::filesystem::path ours =
        folder.bundle("Ours", description_of("Ours", effect_class(marked_id, "\"GUI.Forms 1\"")));
    static_cast<void>(folder.bundle("Tape", description_of("Warm Tape", effect_class(unmarked_id, "\"Fx\""))));
    static_cast<void>(folder.bundle("Plain", std::string_view{}));
    EffectCatalogue catalogue = catalogue_over(folder);
    const std::size_t built_in = catalogue.effects().size();
    const std::u8string inside = (ours / "Contents" / "Resources" / "moduleinfo.json").u8string();
    const Look picked = catalogue.add_file(std::string(inside.begin(), inside.end()));
    require(picked.refused == RefusalKind::not_yet, "a file inside a marked bundle answers for the bundle");
    const std::u8string whole = ours.u8string();
    require(catalogue.add_file(std::string(whole.begin(), whole.end())).refused == RefusalKind::not_yet,
            "the bundle answers the same");
    require(catalogue.refusals().size() == 1U, "one bundle is one refusal, however it was picked");
    const std::u8string text = (folder.root() / "notes.txt").u8string();
    require(catalogue.add_file(std::string(text.begin(), text.end())).refused == RefusalKind::not_a_plug_in,
            "a file that is no plug-in says so");
    require(catalogue.effects().size() == built_in, "nothing of a plug-in is offered");
    const EffectCreation made =
        catalogue.make(EffectIdentity{.format = "VST3", .class_id = std::string(marked_id), .name = "Ours"});
    require(made.effect() == nullptr && !made.reason().empty(), "a VST3 effect is not made, and says why");

    require(catalogue.search_summary().empty(), "no summary before a search");
    catalogue.begin_search();
    std::size_t looked = 0U;
    for (SearchStep step = catalogue.search_next(); !step.finished; step = catalogue.search_next()) {
        require(step.look.refused != RefusalKind::none && !step.look.problem.empty(),
                "every plug-in found is refused, with its sentence: " + step.look.looked_at);
        ++looked;
    }
    const std::string summary = catalogue.search_summary();
    require(looked == 3U && summary.starts_with("Looked at 3 plug-ins, and none can be used here: ") &&
                summary.find("2 are ordinary VST3 effects") != std::string::npos &&
                summary.find("1 was made for GUI Host, which cannot open plug-ins yet") != std::string::npos &&
                summary.ends_with("nothing of them was loaded."),
            "the summary counts what was looked at, by kind: " + summary);
    require(catalogue.effects().size() == built_in, "a search offers nothing of a plug-in");
    require(catalogue.refusals().size() == 4U, "each bundle and the file are refused once");

    const Folder empty{};
    EffectCatalogue nothing = catalogue_over(empty);
    nothing.begin_search();
    require(nothing.search_next().finished && nothing.search_summary().starts_with("No plug-ins were found"),
            "an empty search says so");
}

} // namespace

int main() {
    test_kit_effects_never_jump();
    test_bundles_are_answered_from_their_files();
    test_no_plug_in_is_offered();
    return 0;
}
