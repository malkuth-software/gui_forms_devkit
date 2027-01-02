// GUI_Host's MCP tools against the window's own gestures (views/gui_host/
// patch_tools.hpp), and the patch's one undo list (patch_history.hpp). The
// classes hunted: a change a model makes through the tools that is not the
// change a person makes by hand; and an undo list whose graph steps and
// value steps come back out of order, or out of step with the graph's own
// list. Seeded sequences of places, moves, removals, cables,
// disconnections, bypasses, settings (by hand a drag of several movements),
// undos and redos, some of them refused, are applied twice, to two patches:
// once as one gui_host_edit change each, once through the calls the canvas,
// the commands and the parameter panel make. After every change, and through
// undo and redo to both ends, the two patches have the same document, the
// same undo depth, the same bypasses and the same values; undoing everything
// gives the empty patch, redoing everything the last state; and a change
// refused by hand is refused by the tool with the window's own reason. Some
// seeds bound the graph's own list to a few steps, so that it drops its
// oldest: the undo list must drop the same ones, and never offer a graph
// step the graph no longer has. A window that waits refuses the tools with
// the window's own sentence. Each patch so made is saved and opened again:
// the same document, values and bypasses; with one name unknown and one
// value out of range, the rest restored and the two named in one sentence;
// with its effects missing, their settings kept through a second save; and
// as a file of version 1, every effect at its defaults.
#include "gui_host/effect.hpp"
#include "gui_host/effect_rack.hpp"
#include "gui_host/kit/trim.hpp"
#include "gui_host/patch_document.hpp"
#include "gui_host/patch_history.hpp"
#include "gui_host/patch_tools.hpp"

#include <cstdint>
#include <cstdlib>
#include <initializer_list>
#include <iostream>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {
using namespace gui_forms;
using namespace gui_forms::gui_host;

void require(bool condition, const std::string& message) {
    if (condition) return;
    std::cerr << message << '\n';
    std::exit(1);
}

// Trim, the built-in effect, as GUI_Host has it.
[[nodiscard]] std::uint32_t gain_of_trim() {
    const plug_in_kit::Description& trim = plug_in_kit::trim::description();
    require(trim.parameters.size() == 1U && trim.parameters[0].name == "Gain", "Trim has its Gain");
    return trim.parameters[0].id;
}

const std::uint32_t gain_id = gain_of_trim();

// The window, as far as the tools see it.
class TestHost final : public PatchToolHost {
public:
    explicit TestHost(std::size_t graph_steps = 0U) : rack_(built_in_effects()) {
        if (graph_steps > 0U) {
            document_.graph().set_undo_limits(UndoLimits{.maximum_steps = graph_steps});
        }
        history_.clear(document_.graph());
        hold_effects(document_, rack_);
    }

    PatchDocument& tool_document() noexcept override { return document_; }
    EffectRack& tool_rack() noexcept override { return rack_; }
    PatchHistory& tool_history() noexcept override { return history_; }
    std::string edits_refused() const override { return waiting_; }
    std::string values_refused() const override { return values_waiting_; }
    void patch_edited(bool removed) override {
        static_cast<void>(removed);
        hold_effects(document_, rack_);
    }
    void bypass_set(const RackEntry& entry) override { static_cast<void>(entry); }
    void settings_changed() override {}
    std::string_view audio_state() const noexcept override { return "stopped"; }

    // What HostRoot does after a gesture or command changed the graph.
    void by_hand() {
        history_.record(document_.graph(), std::vector<ValueChange>{});
        patch_edited(false);
    }
    // What Bypass and the parameter panel do.
    void value_by_hand(ValueChange change, bool dragging) {
        history_.record(document_.graph(), set_values(*this, std::vector<ValueChange>{std::move(change)}).made,
                        dragging);
    }

    // What the window's Open does with a checked file.
    std::string open(std::string_view text) {
        const LayoutCheck check = check_layout(text);
        require(check.layout() != nullptr, "the saved file opens: " + std::string(check.reason()));
        require(document_.adopt(*check.layout()), "the file replaces the patch");
        history_.clear(document_.graph());
        rack_.clear();
        hold_effects(document_, rack_);
        return restore_settings(document_, rack_, (*check.layout()).settings, (*check.layout()).keeps_settings);
    }

    std::string waiting_{};
    std::string values_waiting_{};

private:
    PatchDocument document_{};
    EffectRack rack_;
    PatchHistory history_{};
};

// A small generator of its own, so a seed gives the same sequence on every
// system.
class Sequence final {
public:
    explicit Sequence(std::uint64_t seed) : state_(seed * 2862933555777941757ULL + 3037000493ULL) {}
    std::uint32_t below(std::uint32_t bound) {
        state_ = state_ * 6364136223846793005ULL + 1442695040888963407ULL;
        return static_cast<std::uint32_t>((state_ >> 33U) % bound);
    }

private:
    std::uint64_t state_;
};

[[nodiscard]] std::vector<std::string> live_keys(const PatchDocument& document, bool effects_only) {
    std::vector<std::string> keys{};
    for (const NodeRecord& node : document.graph().node_slots()) {
        if (node.live && (!effects_only || node.kind == effect_kind)) keys.push_back(node.key);
    }
    return keys;
}

[[nodiscard]] std::vector<std::string> live_links(const PatchDocument& document) {
    std::vector<std::string> keys{};
    for (const LinkRecord& link : document.graph().link_slots()) {
        if (link.live) keys.push_back(link.key);
    }
    return keys;
}

// The file a patch saves with these settings; every test patch can be saved.
[[nodiscard]] std::string file_of(const PatchDocument& document, const std::vector<EffectSettings>& settings) {
    std::optional<std::string> text = document.layout_text(SceneViewTransform{}, settings);
    require(text.has_value(), "the patch's settings can be written");
    return std::move(*text);
}

// What both patches must agree on.
[[nodiscard]] std::string state_of(TestHost& host) {
    PatchDocument& document = host.tool_document();
    std::string state = file_of(document, settings_of(document, host.tool_rack()));
    state.append("undo " + std::to_string(host.tool_history().undo_steps()) + " redo " +
                 std::to_string(host.tool_history().redo_steps()) + "\n");
    for (const std::string& key : live_keys(document, true)) {
        const RackEntry* const entry = host.tool_rack().find(key);
        require(entry != nullptr && (*entry).effect != nullptr, "every effect node has its copy");
        state.append(key + " #" + std::to_string((*entry).instance) + ((*entry).bypassed ? " bypassed" : " playing") +
                     " gain " + std::to_string((*(*entry).effect).parameter(gain_id)) + "\n");
    }
    return state;
}

[[nodiscard]] std::string port_json(std::string_view node, std::string_view port) {
    return "{\"node\":\"" + std::string(node) + "\",\"port\":\"" + std::string(port) + "\"}";
}

[[nodiscard]] PortRef port_of(const PatchDocument& document, std::string_view key, std::string_view name) {
    const NodeId node = document.graph().find_node(key);
    const NodeRecord& record = *document.graph().node(node);
    for (std::size_t index = 0U; index < record.ports.size(); ++index) {
        if (record.ports[index].name == name) return PortRef{node, PortIndex{static_cast<std::uint16_t>(index)}};
    }
    require(false, "the port is there");
    return PortRef{};
}

// Applies one change both ways. `hand` and `tool` hold the same patch.
void apply_both(TestHost& hand, TestHost& tool, Sequence& sequence, int step) {
    PatchDocument& patch = hand.tool_document();
    NodeGraph& graph = patch.graph();
    const std::vector<std::string> nodes = live_keys(patch, false);
    const std::vector<std::string> effects = live_keys(patch, true);
    const std::string where = "step " + std::to_string(step) + ": ";
    std::string change{};
    // Empty when the hand made the change, else the window's reason.
    std::string hand_refusal{};
    switch (sequence.below(9U)) {
    case 0: {
        const int x = static_cast<int>(sequence.below(800U));
        const int y = static_cast<int>(sequence.below(500U));
        change = "{\"op\":\"place\",\"effect\":{\"format\":\"Built-in\",\"class_id\":\"trim\"},\"x\":" +
                 std::to_string(x) + ",\"y\":" + std::to_string(y) + "}";
        // The add panel's Add.
        NodeId added{};
        const Outcome outcome = patch.add_effect((*hand.tool_rack().catalogue().effects().begin()),
                                                 WorldPoint{static_cast<double>(x), static_cast<double>(y)},
                                                 stxlib::Optional<PortRef>{}, added);
        require(outcome.succeeded(), where + "a place by hand is taken");
        hand.by_hand();
        break;
    }
    case 1: {
        const std::string& key = nodes[sequence.below(static_cast<std::uint32_t>(nodes.size()))];
        const NodeId node = graph.find_node(key);
        const WorldRect bounds = (*graph.node(node)).bounds;
        const int x = static_cast<int>(sequence.below(800U));
        const int y = static_cast<int>(sequence.below(500U));
        change = "{\"op\":\"move\",\"node\":\"" + key + "\",\"x\":" + std::to_string(x) + ",\"y\":" +
                 std::to_string(y) + "}";
        // The canvas's drag: two frames in one group.
        const double dx = static_cast<double>(x) - bounds.x;
        const double dy = static_cast<double>(y) - bounds.y;
        const double half_x = static_cast<double>(static_cast<int>(dx) / 2);
        const double half_y = static_cast<double>(static_cast<int>(dy) / 2);
        const std::span<const NodeId> moved(&node, 1U);
        graph.begin_undo_group();
        require(graph.move_nodes(moved, WorldPoint{half_x, half_y}).status == GraphStatus::ok, where + "drag frame");
        require(graph.move_nodes(moved, WorldPoint{dx - half_x, dy - half_y}).status == GraphStatus::ok,
                where + "drag frame");
        static_cast<void>(graph.end_undo_group());
        hand.by_hand();
        break;
    }
    case 2: {
        const std::string& key = nodes[sequence.below(static_cast<std::uint32_t>(nodes.size()))];
        change = "{\"op\":\"remove\",\"node\":\"" + key + "\"}";
        // Delete, as the command does: it removes only effects.
        if ((*graph.node(graph.find_node(key))).kind != effect_kind) {
            hand_refusal = "Input and Output stay in the patch.";
        } else {
            static_cast<void>(patch.remove_effects({graph.find_node(key)}));
            hand.by_hand();
        }
        break;
    }
    case 3: {
        // From an output to an input, chosen blindly, so that the patch's
        // rules refuse some.
        std::vector<std::pair<std::string, std::string>> outputs{};
        std::vector<std::pair<std::string, std::string>> inputs{};
        for (const std::string& key : nodes) {
            for (const PortRecord& port : (*graph.node(graph.find_node(key))).ports) {
                (port.direction == PortDirection::output ? outputs : inputs).emplace_back(key, port.name);
            }
        }
        const std::pair<std::string, std::string> from = outputs[sequence.below(static_cast<std::uint32_t>(outputs.size()))];
        const std::pair<std::string, std::string> to = inputs[sequence.below(static_cast<std::uint32_t>(inputs.size()))];
        change = "{\"op\":\"connect\",\"from\":" + port_json(from.first, from.second) +
                 ",\"to\":" + port_json(to.first, to.second) + "}";
        // The canvas asks check_link, then links.
        const PortRef out = port_of(patch, from.first, from.second);
        const PortRef in = port_of(patch, to.first, to.second);
        const LinkRefusal refusal = patch.link_refusal(out, in);
        if (refusal != LinkRefusal::none) {
            hand_refusal = std::string(link_refusal_text(refusal));
        } else {
            require(graph.connect(out, in).status == GraphStatus::ok, where + "a cable by hand is taken");
            hand.by_hand();
        }
        break;
    }
    case 4: {
        const std::vector<std::string> links = live_links(patch);
        if (!links.empty() && sequence.below(2U) == 0U) {
            const std::string& key = links[sequence.below(static_cast<std::uint32_t>(links.size()))];
            change = "{\"op\":\"disconnect\",\"link\":\"" + key + "\"}";
            // A chosen cable's Remove.
            static_cast<void>(patch.disconnect(graph.find_link(key)));
            hand.by_hand();
        } else {
            const std::string& key = nodes[sequence.below(static_cast<std::uint32_t>(nodes.size()))];
            change = "{\"op\":\"disconnect\",\"node\":\"" + key + "\"}";
            // Disconnect on a chosen node.
            if (patch.disconnect(std::vector<NodeId>{graph.find_node(key)}) == 0U) {
                hand_refusal = "has no cable.";
            } else {
                hand.by_hand();
            }
        }
        break;
    }
    case 5: {
        if (effects.empty()) return;
        const std::string& key = effects[sequence.below(static_cast<std::uint32_t>(effects.size()))];
        const bool on = sequence.below(2U) == 0U;
        change = "{\"op\":\"bypass\",\"node\":\"" + key + "\",\"on\":" + (on ? "true" : "false") + "}";
        hand.value_by_hand(ValueChange{.key = key, .kind = ValueKind::bypass, .after = on ? 1.0 : 0.0}, false);
        break;
    }
    case 7:
    case 8: {
        // Undo and Redo: the window's commands, which a model runs as
        // command.gui-host.undo and redo.
        const bool undoing = sequence.below(3U) != 0U;
        const bool left = undoing ? hand.tool_history().undo(hand) : hand.tool_history().redo(hand);
        const bool right = undoing ? tool.tool_history().undo(tool) : tool.tool_history().redo(tool);
        require(left == right, where + "one patch had a step to take where the other had none");
        require(state_of(hand) == state_of(tool), where + "the patches differ after " +
                                                      (undoing ? "an undo" : "a redo") + "\nby hand:\n" +
                                                      state_of(hand) + "by tool:\n" + state_of(tool));
        return;
    }
    default: {
        if (effects.empty()) return;
        const std::string& key = effects[sequence.below(static_cast<std::uint32_t>(effects.size()))];
        // Now and then outside the range (-60 to 12), which both refuse.
        const int value = static_cast<int>(sequence.below(90U)) - 70;
        change = "{\"op\":\"set\",\"node\":\"" + key + "\",\"name\":\"Gain\",\"value\":" + std::to_string(value) + "}";
        // The parameter panel's track bar is held to the range.
        if (value < -60 || value > 12) {
            hand_refusal = "Gain takes";
        } else {
            // A drag: movements on the way, then the value, as one step.
            const double start = (*(*hand.tool_rack().find(key)).effect).parameter(gain_id);
            const double target = static_cast<double>(value);
            for (const double moved : {start + (target - start) / 3.0, start + (target - start) / 2.0, target}) {
                hand.value_by_hand(ValueChange{.key = key, .kind = ValueKind::parameter, .parameter = gain_id,
                                               .after = moved},
                                   true);
            }
            hand.tool_history().end_drag();
        }
        break;
    }
    }
    const PatchReply reply = edit_reply(tool, "{\"changes\":[" + change + "]}");
    if (hand_refusal.empty()) {
        require(reply.fault == PatchFault::none, where + "the tool refused what the hand did: " + change + " (" +
                                                     reply.message + ")");
    } else {
        require(reply.fault == PatchFault::refused, where + "the tool took what the hand could not: " + change);
        require(reply.message.find(hand_refusal) != std::string::npos,
                where + "the tool's reason is not the window's: " + reply.message);
        require(reply.message.ends_with("Nothing was changed."), where + "a refusal says nothing changed");
    }
    require(state_of(hand) == state_of(tool), where + "the patches differ after " + change + "\nby hand:\n" +
                                                  state_of(hand) + "by tool:\n" + state_of(tool));
}

// Redo what is left, undo to the start and redo to the end, the two
// patches together. At the start is the empty patch, at the end the state
// every step was made to.
void walk_history(TestHost& hand, TestHost& tool, const std::string& empty, bool bounded) {
    while (hand.tool_history().redo_steps() > 0U) {
        require(hand.tool_history().redo(hand) && tool.tool_history().redo(tool), "redo");
    }
    const std::string last = state_of(hand);
    while (hand.tool_history().undo_steps() > 0U) {
        require(hand.tool_history().undo(hand) && tool.tool_history().undo(tool), "undo");
        require(state_of(hand) == state_of(tool), "the patches differ on undo");
    }
    require(!tool.tool_history().undo(tool), "the tool's patch has no more to undo");
    const std::string first = state_of(hand);
    require(bounded || first.substr(0U, first.find("undo ")) == empty.substr(0U, empty.find("undo ")),
            "undoing everything gives the empty patch:\n" + first);
    while (hand.tool_history().redo_steps() > 0U) {
        require(hand.tool_history().redo(hand) && tool.tool_history().redo(tool), "redo");
        require(state_of(hand) == state_of(tool), "the patches differ on redo");
    }
    require(!tool.tool_history().redo(tool), "the tool's patch has no more to redo");
    require(state_of(hand) == last, "redoing everything gives the last state");
}

[[nodiscard]] std::string saved_text(TestHost& host) {
    return file_of(host.tool_document(), settings_of(host.tool_document(), host.tool_rack()));
}

[[nodiscard]] std::string replaced(std::string text, std::string_view from, std::string_view to) {
    for (std::size_t at = text.find(from); at != std::string::npos; at = text.find(from, at + to.size())) {
        text.replace(at, from.size(), to);
    }
    return text;
}

[[nodiscard]] double gain_at(TestHost& host, const std::string& key) {
    const RackEntry* const entry = host.tool_rack().find(key);
    require(entry != nullptr && (*entry).effect != nullptr, "the effect " + key + " is there");
    return (*(*entry).effect).parameter(gain_id);
}

void save_and_open(TestHost& made, const std::string& where) {
    const std::string text = saved_text(made);
    TestHost opened{};
    require(opened.open(text).empty(), where + "everything saved is restored");
    require(saved_text(opened) == text, where + "the patch opens as it was saved:\n" + text + "opened:\n" +
                                            saved_text(opened));

    // One name unknown, carrying a control character, and one value out of
    // range.
    const LayoutCheck check = check_layout(text);
    std::vector<EffectSettings> settings = (*check.layout()).settings;
    if (settings.size() >= 2U) {
        settings[0].values[0].name = "Gain\x1B[2Jz";
        settings[1].values[0].value = 99.0;
        TestHost spoiled{};
        const std::string sentence = spoiled.open(file_of(made.tool_document(), settings));
        require(sentence.starts_with("3 settings could not be restored") &&
                    sentence.find("Gain [2Jz") != std::string::npos && sentence.find('\x1B') == std::string::npos,
                where + "the settings not restored are named, cleaned, in one sentence: " + sentence);
        const double initial = plug_in_kit::trim::description().parameters[0].initial;
        for (std::size_t index = 0U; index < settings.size(); ++index) {
            const double expected = index < 2U ? initial : settings[index].values[0].value;
            require(gain_at(spoiled, settings[index].key) == expected, where + "each value is restored or default");
            require((*spoiled.tool_rack().find(settings[index].key)).bypassed == settings[index].bypassed,
                    where + "each bypass is restored");
        }
    }

    // Missing effects keep what was saved.
    const std::string missing = replaced(text, "trim", "gone");
    TestHost gone{};
    require(gone.open(missing).empty(), where + "a missing effect's settings are kept, not refused");
    require(saved_text(gone) == missing, where + "saving again keeps a missing effect's settings");

    // A file of version 2 without an effect's settings line lost them.
    if (!settings.empty()) {
        const std::string line = "settings " + settings[0].key + " ";
        const std::size_t at = text.find(line);
        std::string lacking = text;
        lacking.erase(at, lacking.find('\n', at) + 1U - at);
        TestHost lacked{};
        const std::string sentence = lacked.open(lacking);
        require(sentence.find("could not be restored") != std::string::npos,
                where + "an effect the file has no settings for is named: " + sentence);
        require(gain_at(lacked, settings[0].key) == plug_in_kit::trim::description().parameters[0].initial,
                where + "an effect the file has no settings for opens at its defaults");
    }

    // A file of version 1 kept no settings.
    std::string old = replaced(text, "gui-host-layout 2;", "gui-host-layout 1;");
    for (std::size_t at = old.find("settings "); at != std::string::npos; at = old.find("settings ")) {
        old.erase(at, old.find('\n', at) + 1U - at);
    }
    TestHost older{};
    require(older.open(old).empty(), where + "a file of version 1 opens");
    for (const std::string& key : live_keys(older.tool_document(), true)) {
        require(gain_at(older, key) == plug_in_kit::trim::description().parameters[0].initial &&
                    !(*older.tool_rack().find(key)).bypassed,
                where + "a file of version 1 starts every effect at its defaults");
    }
}

void test_tools_make_the_hands_changes() {
    for (std::uint64_t seed = 1U; seed <= 24U; ++seed) {
        // From seed 17 the graph keeps 1 to 8 steps.
        const std::size_t graph_steps = seed > 16U ? static_cast<std::size_t>(seed - 16U) : 0U;
        TestHost hand(graph_steps);
        TestHost tool(graph_steps);
        const std::string empty = state_of(hand);
        Sequence sequence(seed);
        for (int step = 0; step < 80; ++step) {
            apply_both(hand, tool, sequence, step);
        }
        walk_history(hand, tool, empty, graph_steps > 0U);
        save_and_open(hand, "seed " + std::to_string(seed) + ": ");
    }
}

// A list is one undo step, and a refused change anywhere in it leaves the
// patch as it was.
void test_a_list_is_one_step_or_none() {
    TestHost host{};
    const std::string before = state_of(host);
    const PatchReply refused = edit_reply(
        host, "{\"changes\":[{\"op\":\"place\",\"effect\":{\"format\":\"Built-in\",\"class_id\":\"trim\"},\"x\":100,"
              "\"y\":40,\"as\":\"t\"},{\"op\":\"connect\",\"from\":{\"node\":\"input\"},\"to\":{\"node\":\"t\"}}]}");
    require(refused.fault == PatchFault::refused && refused.message.starts_with("Change 2: "),
            "the second change is named as refused");
    require(state_of(host) == before, "a refused list changes nothing");
    const PatchReply taken = edit_reply(
        host, "{\"changes\":[{\"op\":\"disconnect\",\"node\":\"input\"},{\"op\":\"place\",\"effect\":{\"format\":"
              "\"Built-in\",\"class_id\":\"trim\"},\"x\":100,\"y\":40,\"as\":\"t\"},{\"op\":\"connect\",\"from\":"
              "{\"node\":\"input\"},\"to\":{\"node\":\"t\"}},{\"op\":\"connect\",\"from\":{\"node\":\"t\"},\"to\":"
              "{\"node\":\"output\"}},{\"op\":\"set\",\"node\":\"t\",\"name\":\"Gain\",\"value\":-6}]}");
    require(taken.fault == PatchFault::none, "the list is taken: " + taken.message);
    require(host.tool_history().undo_steps() == 1U && host.tool_document().graph().undo_steps() == 1U,
            "the list, values with it, is one undo step");
    const Chain route = host.tool_document().chain();
    require(route.effects() != nullptr && (*route.effects()).size() == 1U,
            "the route runs through the placed effect");
    const PatchReply read = patch_reply(host, std::string_view{});
    require(read.fault == PatchFault::none && read.json.find("\"undo_steps\":1") != std::string::npos,
            "the patch reads back with its undo depth");
    const std::size_t named = taken.json.find("\"t\":\"");
    require(named != std::string::npos, "the reply names the placed effect's key: " + taken.json);
    const std::size_t start = named + 5U;
    const std::string key = taken.json.substr(start, taken.json.find('"', start) - start);
    const RackEntry* const entry = host.tool_rack().find(key);
    require(entry != nullptr && (*(*entry).effect).parameter(gain_id) == -6.0, "the value was set by name");
    const PatchReply settings = settings_reply(host, "{\"node\":\"" + key + "\"}");
    require(settings.fault == PatchFault::none && settings.json.find("\"name\":\"Gain\"") != std::string::npos &&
                settings.json.find("\"unit\":\"dB\"") != std::string::npos,
            "the settings read back by name, with their unit: " + settings.json + settings.message);
}

// The window's guards are the tools' guards, with the window's sentences:
// a window that waits takes no edit, and effects that do not answer have
// their values neither set nor read. A name a list gives may not hide a
// node.
void test_the_tools_wait_as_the_window_does() {
    TestHost host{};
    const std::string place = "{\"op\":\"place\",\"effect\":{\"format\":\"Built-in\",\"class_id\":\"trim\"},"
                              "\"x\":100,\"y\":40";
    const PatchReply hidden = edit_reply(host, "{\"changes\":[" + place + ",\"as\":\"input\"}]}");
    require(hidden.fault == PatchFault::invalid && hidden.message.find("is taken") != std::string::npos,
            "a name that is a node's key is refused");
    const PatchReply placed = edit_reply(host, "{\"changes\":[" + place + ",\"as\":\"t\"}]}");
    require(placed.fault == PatchFault::none, "the effect is placed: " + placed.message);
    const std::string key = live_keys(host.tool_document(), true).front();
    const std::string before = state_of(host);
    host.waiting_ = "A file dialog of GUI Host is open.";
    const PatchReply waiting = edit_reply(host, "{\"changes\":[{\"op\":\"remove\",\"node\":\"" + key + "\"}]}");
    require(waiting.fault == PatchFault::busy && waiting.message == host.waiting_,
            "a waiting window refuses the tools in its own words");
    host.waiting_.clear();
    host.values_waiting_ = "The effects are not answering.";
    const PatchReply set = edit_reply(
        host, "{\"changes\":[{\"op\":\"set\",\"node\":\"" + key + "\",\"name\":\"Gain\",\"value\":-6}]}");
    require(set.fault == PatchFault::busy && set.message.find(host.values_waiting_) != std::string::npos,
            "values are not set while the effects do not answer: " + set.message);
    const PatchReply read = settings_reply(host, "{\"node\":\"" + key + "\"}");
    require(read.fault == PatchFault::busy && read.message.find(host.values_waiting_) != std::string::npos,
            "values are not read while the effects do not answer");
    require(state_of(host) == before, "nothing changed while the window waited");
}

} // namespace

int main() {
    test_tools_make_the_hands_changes();
    test_a_list_is_one_step_or_none();
    test_the_tools_wait_as_the_window_does();
    return 0;
}
