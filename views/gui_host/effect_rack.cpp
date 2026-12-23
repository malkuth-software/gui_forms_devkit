#include "effect_rack.hpp"

#include <memory>
#include <string>
#include <string_view>
#include <utility>

namespace gui_forms::gui_host {
namespace {

void close_editor_of(const RackEntry& entry) noexcept {
    if (entry.effect == nullptr) {
        return;
    }
    EffectEditor* const editor = (*entry.effect).editor();
    if (editor != nullptr) {
        (*editor).close();
    }
}

void fill(RackEntry& entry, const EffectCatalogue& catalogue, const EffectIdentity& identity) {
    const EffectCreation creation = catalogue.make(identity);
    entry.effect = creation.effect();
    entry.missing = std::string(creation.reason());
}

} // namespace

EffectRack::EffectRack(EffectCatalogue catalogue) : catalogue_(std::move(catalogue)) {}

EffectRack::~EffectRack() { clear(); }

RackEntry* EffectRack::find(std::string_view key) & noexcept {
    const EntryMap::iterator found = entries_.find(key);
    if (found == entries_.end()) {
        return nullptr;
    }
    return &(*found).second;
}

RackEntry* EffectRack::find_instance(std::uint64_t instance) & noexcept {
    for (EntryMap::value_type& entry : entries_) {
        if (entry.second.instance == instance) {
            return &entry.second;
        }
    }
    return nullptr;
}

RackEntry& EffectRack::hold(std::string_view key, const EffectIdentity& identity) & {
    RackEntry* const held = find(key);
    if (held != nullptr) {
        return *held;
    }
    RackEntry entry{};
    entry.instance = last_instance_ + 1U;
    fill(entry, catalogue_, identity);
    RackEntry& kept = (*entries_.insert_or_assign(std::string(key), std::move(entry)).first).second;
    ++last_instance_;
    return kept;
}

bool EffectRack::repair(std::string_view key, const EffectIdentity& identity) {
    RackEntry& entry = hold(key, identity);
    if (entry.effect == nullptr) {
        fill(entry, catalogue_, identity);
    }
    const bool there = entry.effect != nullptr;
    return there;
}

void EffectRack::close_editors_outside(const NodeGraph& graph) noexcept {
    for (const EntryMap::value_type& entry : entries_) {
        if (graph.node(graph.find_node(entry.first)) == nullptr) {
            close_editor_of(entry.second);
        }
    }
}

void EffectRack::close_editors() noexcept {
    for (const EntryMap::value_type& entry : entries_) {
        close_editor_of(entry.second);
    }
}

void EffectRack::close_lost_editors() noexcept {
    for (const EntryMap::value_type& entry : entries_) {
        if (entry.second.effect != nullptr && (*entry.second.effect).given_up()) {
            close_editor_of(entry.second);
        }
    }
}

void EffectRack::mark_given_up(std::uint64_t instance, std::string_view reason) {
    for (EntryMap::value_type& entry : entries_) {
        RackEntry& copy = entry.second;
        if (copy.effect == nullptr || !copy.given_up.empty() || !(*copy.effect).given_up()) {
            continue;
        }
        copy.given_up = copy.instance == instance ? std::string(reason)
                                                  : std::string("Set aside: another effect of the same plug-in "
                                                                "crashed or stopped answering.");
    }
}

void EffectRack::clear() noexcept {
    close_editors();
    entries_.clear();
}

} // namespace gui_forms::gui_host
