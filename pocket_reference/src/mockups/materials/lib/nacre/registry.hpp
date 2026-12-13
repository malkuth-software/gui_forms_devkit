#pragma once
#include "control.hpp"
#include <stdexcept>
namespace nacre {
// Each registration observes a specific retained control by runtime identity.
// The control is the sole author of its assembly. The simulation keeps a
// snapshot while solving, so removal cannot leave a stale shape pointer.
template <std::size_t Count> class Registry final {
    struct Entry {
        std::weak_ptr<gf::Control> owner;
        std::weak_ptr<const Assembly> assembly;
        std::uint64_t id = 0;
    };
    std::array<Entry, Count> entries{};
    std::array<Assembly, Count> snapshot{};

  public:
    template <typename T> void attach(std::size_t slot, const std::shared_ptr<T>& owner) {
        if (!owner || slot >= Count) {
            throw std::invalid_argument("geometry slot");
        }
        const std::uint64_t id = (*owner).runtime_id().value;
        for (const Entry& e : entries) {
            if (e.id == id && !e.owner.expired()) {
                throw std::invalid_argument("duplicate geometry");
            }
        }
        // The alias shares the owner's lifetime and never escapes as a raw address.
        std::shared_ptr<const Assembly> geometry(owner, &(*owner).geometry);
        entries[slot] = {owner, geometry, id};
    }
    // Layout is the only time we copy structural data. Pose and selection
    // live in the assembly and pass through the short update below.
    bool arrange(std::size_t slot) {
        Entry& e = entries.at(slot);
        const std::shared_ptr<const Assembly> body = e.assembly.lock();
        if (!body) {
            snapshot[slot] = {};
            return true;
        }
        const Assembly& old = snapshot[slot];
        const Style& style = (*body).style;
        bool changed = old.style.finish != style.finish || old.style.elevation != style.elevation ||
                       old.style.tension != style.tension || old.objects.size() != (*body).objects.size();
        // A slider's fraction is pose, whereas moving its mounting
        // points or replacing a solid changes the structural snapshot.
        const Assembly& a = *body;
        changed = changed || a.at.x != old.at.x || a.at.y != old.at.y || a.reach.x != old.reach.x ||
                  a.reach.y != old.reach.y || a.travel != old.travel;
        for (std::size_t i = 0; !changed && i < a.objects.size(); ++i) {
            const Solid& s = a.objects[i];
            changed = !s.same_as(old.objects[i]);
            if (s.kind == Kind::rail || s.kind == Kind::stud || s.lipReach > 0) {
                changed = changed || a.origin.x != old.origin.x || a.origin.y != old.origin.y;
            }
        }
        snapshot[slot] = *body;
        return changed;
    }
    std::span<const Assembly> read() & {
        for (std::size_t i = 0; i < Count; ++i) {
            const std::shared_ptr<const Assembly> body = entries[i].assembly.lock();
            const std::shared_ptr<gf::Control> owner = entries[i].owner.lock();
            Assembly& a = snapshot[i];
            if (!body || !owner || !(*owner).is_alive() || !(*owner).attached_window()) {
                a.shown = false;
                continue;
            }
            a.origin = (*body).origin;
            a.shown = (*body).shown;
            a.fraction = (*body).fraction;
            a.selected = (*body).selected;
        }
        return snapshot;
    }
    std::span<const Assembly> read() && = delete;
};

// Pieces share one material lattice. Tiling clips the write side only;
// the derivative and shadow stencils can always read across a seam. Each
// piece is drawn at the device pixels its design bounds cover under the
// composition's view.
struct Piece {
    Box bounds{};
    std::uint64_t revision = 0;
    void configure() { revision = 0; }
    void paint(Sheet& sheet, const Viewport& view, std::span<const Color> ink, std::span<Color> lit,
               const Changes& damage) {
        bool active = false;
        for (int i = 0; i < damage.count; ++i) {
            Box local = damage.patches[i].crop(bounds);
            if (!local.empty()) {
                sheet.draw(ink, lit, view, local);
                active = true;
            }
        }
        if (active) {
            ++revision;
        }
    }
};
} // namespace nacre
