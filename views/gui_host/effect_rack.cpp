#include "effect_rack.hpp"

#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace gui_forms::gui_host {
namespace {

void fill(RackEntry& entry, const EffectCatalogue& catalogue, const EffectIdentity& identity) {
    const EffectCreation creation = catalogue.make(identity);
    entry.effect = creation.effect();
    entry.missing = std::string(creation.reason());
}

} // namespace

std::vector<std::string> restore_values(RackEntry& entry, std::vector<SavedValue> saved) {
    std::vector<std::string> unrestored{};
    if (entry.effect == nullptr) {
        entry.kept = std::move(saved);
        return unrestored;
    }
    entry.kept.clear();
    Effect& effect = *entry.effect;
    std::vector<bool> used(saved.size(), false);
    for (const EffectParameter& parameter : effect.parameters()) {
        std::size_t index = 0U;
        while (index < saved.size() && (used[index] || saved[index].name != parameter.name)) {
            ++index;
        }
        if (index == saved.size()) {
            unrestored.push_back(parameter.name);
            continue;
        }
        used[index] = true;
        const bool taken = saved[index].unit == parameter.unit && effect.set_parameter(parameter.id, saved[index].value);
        if (!taken) {
            static_cast<void>(effect.set_parameter(parameter.id, parameter.initial));
            unrestored.push_back(parameter.name);
        }
    }
    for (std::size_t index = 0U; index < saved.size(); ++index) {
        if (!used[index]) {
            unrestored.push_back(saved[index].name);
        }
    }
    return unrestored;
}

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
        if (entry.effect != nullptr) {
            static_cast<void>(restore_values(entry, std::move(entry.kept)));
        }
    }
    const bool there = entry.effect != nullptr;
    return there;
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

void EffectRack::forget(std::string_view key) noexcept {
    const EntryMap::iterator found = entries_.find(key);
    if (found != entries_.end()) {
        entries_.erase(found);
    }
}

void EffectRack::clear() noexcept {
    entries_.clear();
}

} // namespace gui_forms::gui_host
