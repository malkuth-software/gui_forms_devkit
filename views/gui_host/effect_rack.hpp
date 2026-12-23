#pragma once

#include "gui_forms/controls/node_graph.hpp"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>

#include "effect.hpp"

// The running copy behind each effect node. The patch keeps which effect a
// node stands for; the rack keeps the effect itself, or why there is none.
// A copy stays while its node's removal can still be undone. UI thread.
namespace gui_forms::gui_host {

struct RackEntry final {
    // The copy's number, given once and never again.
    std::uint64_t instance{};
    // Null while the effect is missing; `missing` then says why.
    std::shared_ptr<Effect> effect{};
    std::string missing{};
    bool bypassed{};
    // Whether the effect stopped the audio when it last ran.
    bool failed{};
    // Why this effect is never called again: it crashed or hung, or another
    // of the same loaded code did. Empty while it may be.
    std::string given_up{};
};

class EffectRack final {
public:
    explicit EffectRack(EffectCatalogue catalogue);
    ~EffectRack();
    EffectRack(const EffectRack&) = delete;
    EffectRack& operator=(const EffectRack&) = delete;

    [[nodiscard]] EffectCatalogue& catalogue() & noexcept { return catalogue_; }
    EffectCatalogue& catalogue() && = delete;

    // The entry of a node's key; null when it has none. Valid until clear.
    [[nodiscard]] RackEntry* find(std::string_view key) & noexcept;
    RackEntry* find(std::string_view key) && = delete;
    // The entry whose copy is `instance`, or null.
    [[nodiscard]] RackEntry* find_instance(std::uint64_t instance) & noexcept;
    RackEntry* find_instance(std::uint64_t instance) && = delete;
    // The entry of `key`, made now if it has none: a new copy of the effect,
    // or its missing reason.
    RackEntry& hold(std::string_view key, const EffectIdentity& identity) &;
    RackEntry& hold(std::string_view key, const EffectIdentity& identity) && = delete;
    // Tries again to make a missing effect. True when it is there now.
    bool repair(std::string_view key, const EffectIdentity& identity);

    // Closes the editors of the effects whose nodes are not in `graph`.
    void close_editors_outside(const NodeGraph& graph) noexcept;
    void close_editors() noexcept;
    // Takes away the windows of the effects that were given up.
    void close_lost_editors() noexcept;
    // Marks what a run was given up with: the copy it was in, if any, with
    // `reason`, and every other copy of the same loaded code as suspect.
    void mark_given_up(std::uint64_t instance, std::string_view reason);
    // Lets go of every copy; the audio is stopped by then.
    void clear() noexcept;

private:
    using EntryMap = std::map<std::string, RackEntry, std::less<>>;

    // Before the entries: their code may live in what a format loaded.
    EffectCatalogue catalogue_;
    EntryMap entries_{};
    std::uint64_t last_instance_{};
};

} // namespace gui_forms::gui_host
