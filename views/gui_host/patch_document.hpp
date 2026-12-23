#pragma once

#include "gui_forms/controls/node_graph.hpp"
#include "gui_forms/scene/scene_view/scene_view.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include <stxlib/optional.hpp>

#include "effect.hpp"
#include "outcome.hpp"

// The person's patch: an Input node, an Output node and the effects between
// them on a NodeGraph, with its undo and its layout file. It knows which
// links are allowed and which chain reaches Output; it holds no running
// effect and no audio. UI thread.
//
// A node is named by its key, which the layout file keeps and which is never
// given to a second node: "input", "output", or "effect-" and a number.
namespace gui_forms::gui_host {

inline constexpr std::string_view input_key = "input";
inline constexpr std::string_view output_key = "output";
inline constexpr std::string_view input_kind = "input";
inline constexpr std::string_view output_kind = "output";
inline constexpr std::string_view effect_kind = "effect";

// The longest layout file read or written, and the most effects in one.
inline constexpr std::size_t maximum_layout_bytes = 1024U * 1024U;
inline constexpr std::size_t maximum_effects = 256U;

// Why a link is not allowed. One serial chain: every port takes one cable,
// nothing is mixed, split or converted, and nothing feeds itself.
enum class LinkRefusal : std::uint8_t {
    none,
    wrong_ports,
    same_node,
    other_channels,
    input_taken,
    output_taken,
    cycle,
};

// The refusal as a sentence that says what to do instead.
[[nodiscard]] std::string_view link_refusal_text(LinkRefusal refusal) noexcept;

// The route from Input to Output: the effects on it in order, or where it
// breaks off.
class Chain final {
public:
    [[nodiscard]] static Chain complete(std::vector<NodeId> effects);
    [[nodiscard]] static Chain broken(std::string reason);

    // The effects in order; null when the route is broken. Valid while this
    // lives.
    [[nodiscard]] const std::vector<NodeId>* effects() const& noexcept;
    const std::vector<NodeId>* effects() const&& = delete;
    // Where it breaks off; empty for a complete route. Valid while this
    // lives.
    [[nodiscard]] std::string_view reason() const& noexcept;
    std::string_view reason() const&& = delete;

private:
    explicit Chain(std::variant<std::vector<NodeId>, std::string> state);

    std::variant<std::vector<NodeId>, std::string> state_;
};

// One parameter's value as a patch file keeps it: under the parameter's
// stable name from the kit, in the unit that parameter declares.
struct SavedValue final {
    std::string name{};
    std::string unit{};
    double value{};

    // The same saved value exactly: the unsaved mark compares these.
    [[nodiscard]] bool operator==(const SavedValue& other) const noexcept {
        return name == other.name && unit == other.unit && value == other.value;
    }
};

// An effect node's settings as a patch file keeps them: plain values, no
// opaque state.
struct EffectSettings final {
    std::string key{};
    bool bypassed{};
    std::vector<SavedValue> values{};

    [[nodiscard]] bool operator==(const EffectSettings& other) const noexcept {
        return key == other.key && bypassed == other.bypassed && values == other.values;
    }
};

// The most values one effect's settings hold in a file.
inline constexpr std::size_t maximum_saved_values = 1024U;

// A layout file whose every part has been checked, ready to replace the
// patch.
struct CheckedLayout final {
    // The graph's own document.
    std::string graph{};
    SceneViewTransform view{};
    // The largest effect number in it.
    std::uint32_t last_effect{};
    // The effects' settings, each for an effect node of the graph; none in
    // a file of version 1, which kept none.
    std::vector<EffectSettings> settings{};
    // Whether the file keeps settings (version 2): an effect node without a
    // settings line then lost them.
    bool keeps_settings{};
};

// What reading a layout came to.
class LayoutCheck final {
public:
    [[nodiscard]] static LayoutCheck accepted(CheckedLayout layout);
    [[nodiscard]] static LayoutCheck refused(std::string reason);

    // The layout; null after a refusal. Valid while this lives.
    [[nodiscard]] const CheckedLayout* layout() const& noexcept;
    const CheckedLayout* layout() const&& = delete;
    [[nodiscard]] std::string_view reason() const& noexcept;
    std::string_view reason() const&& = delete;

private:
    explicit LayoutCheck(std::variant<CheckedLayout, std::string> state);

    std::variant<CheckedLayout, std::string> state_;
};

// Checks a whole layout text without touching any patch.
[[nodiscard]] LayoutCheck check_layout(std::string_view text);

class PatchDocument final {
public:
    // Input linked to Output, with nothing to undo.
    PatchDocument();
    PatchDocument(const PatchDocument&) = delete;
    PatchDocument& operator=(const PatchDocument&) = delete;

    // The graph a canvas shows and edits. Edits of its own must keep the
    // rules link_refusal states; the canvas asks before every link.
    [[nodiscard]] NodeGraph& graph() & noexcept { return graph_; }
    [[nodiscard]] const NodeGraph& graph() const& noexcept { return graph_; }
    NodeGraph& graph() && = delete;
    const NodeGraph& graph() const&& = delete;

    // The opening patch again. False while the graph is mid-edit.
    bool reset();
    // Replaces the patch and empties its undo. False, changing nothing,
    // while the graph is mid-edit.
    bool adopt(const CheckedLayout& layout);
    // The patch as a file: `view`, the effects' `settings`, and the graph.
    // Nothing when a setting cannot be written: a file without it would
    // lose it.
    [[nodiscard]] std::optional<std::string> layout_text(const SceneViewTransform& view,
                                                         const std::vector<EffectSettings>& settings) const;
    // The graph's own document, as the file holds it after the settings.
    [[nodiscard]] std::string graph_document() const;

    // Adds an effect node with its corner at `at`, fed by the output `from`
    // when there is one and it is free; one undo step.
    [[nodiscard]] Outcome add_effect(const EffectDescription& description, WorldPoint at,
                                     const stxlib::Optional<PortRef>& from, NodeId& added);
    // Removes the effects among `nodes`, with their links, as one undo step.
    // Input and Output stay. Returns how many went.
    std::size_t remove_effects(const std::vector<NodeId>& nodes);
    // Cuts every link of `nodes`, as one undo step. Returns how many went.
    std::size_t disconnect(const std::vector<NodeId>& nodes);
    bool disconnect(LinkId link);

    [[nodiscard]] LinkRefusal link_refusal(PortRef from, PortRef to) const noexcept;
    // Whether an output already feeds something.
    [[nodiscard]] bool output_linked(PortRef output) const noexcept;
    [[nodiscard]] Chain chain() const;
    // What an effect node stands for; empty strings for another node.
    [[nodiscard]] EffectIdentity identity(NodeId node) const;
    [[nodiscard]] std::size_t effect_count() const noexcept;

private:
    NodeGraph graph_{};
    // The last effect number given. It only grows while the patch is open.
    std::uint32_t last_effect_{};
};

// -- the file ------------------------------------------------------------------------------

// What reading a file came to: its bytes, or why not.
class LayoutBytes final {
public:
    [[nodiscard]] static LayoutBytes read(std::string bytes);
    [[nodiscard]] static LayoutBytes failed(std::string reason);

    // The bytes; null after a failure. Valid while this lives.
    [[nodiscard]] const std::string* bytes() const& noexcept;
    const std::string* bytes() const&& = delete;
    [[nodiscard]] std::string_view reason() const& noexcept;
    std::string_view reason() const&& = delete;

private:
    struct Failure final {
        std::string reason{};
    };
    explicit LayoutBytes(std::variant<std::string, Failure> state);

    std::variant<std::string, Failure> state_;
};

// `path` is UTF-8, as the file dialogs give it.
[[nodiscard]] LayoutBytes read_layout_file(const std::string& path);
// Writes beside `path` first and then takes its place, so a failure leaves
// the file that was there.
[[nodiscard]] Outcome write_layout_file(const std::string& path, std::string_view text);

} // namespace gui_forms::gui_host
