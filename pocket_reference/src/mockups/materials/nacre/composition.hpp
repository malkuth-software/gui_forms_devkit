#pragma once
#include "arrangement.hpp"
#include "ink.hpp"
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <nacre/registry.hpp>
#include <nacre/transfer.hpp>
namespace marsh {
// Bind application content to a retained surface. All regions are in
// design units. The compositor carries changes into the current device grid.
class Composition final {
    nacre::Sheet paper;
    nacre::Transfer target;
    Ink ink;
    Controls previous{};
    bool layoutPending = true;
    bool newMaterial = true;
    std::array<float, std::size(parts)> lastPull{};
    int delivered = 0;

    nacre::Changes outstanding;
    std::vector<Color> still = std::vector<Color>(W * H);
    void dirty_ink(const Controls& c, nacre::Changes& d) {
        if (previous.playhead != c.playhead) {
            for (float v : {previous.playhead, c.playhead}) {
                d.add(nacre::extent(420 + 1080 * v, 388, 10, 126));
            }
            d.add({1114, 585, 1536, 664});
        }
        if (previous.playing != c.playing) {
            d.add({640, 572, 775, 676});
        }
        if (previous.loop != c.loop) {
            d.add({970, 590, 1048, 657});
        }
        if (previous.mix.gain != c.mix.gain) {
            d.add({504, 718, 636, 779});
        }
        if (previous.mix.pan != c.mix.pan) {
            d.add({504, 779, 636, 837});
        }
        if (previous.mix.normal != c.mix.normal) {
            d.add({399, 862, 489, 951});
        }
        if (previous.mix.high != c.mix.high) {
            d.add({655, 844, 868, 970});
        }
        if (previous.mix.low != c.mix.low) {
            d.add({895, 844, 1142, 970});
        }
        if (previous.meters != c.meters) {
            d.add({1098, 730, 1497, 827});
        }
        if (c.flash != previous.flash) {
            d.add({1336, 850, 1536, 970});
        }
        if ((previous.noticeTime > 0) != (c.noticeTime > 0) || previous.notice != c.notice) {
            d.add({779, 0, 1536, 72});
        }
    }

  public:
    nacre::Registry<std::size(parts)> registry{};
    // All five clips are half-open. Their material coordinates remain
    // continuous across the divider and the transport lip.
    std::array<nacre::Piece, 5> panels{
        {{{0, 0, W, 62}}, {{0, 62, 383, H}}, {{383, 62, W, 550}}, {{383, 550, W, 689}}, {{383, 689, W, H}}}};
    nacre::Pointer pointer{};
    bool moving = false;
    int published() const { return delivered; }
    int solved() const { return paper.cost.solved; }
    int shaded() const { return paper.cost.shaded; }
    explicit Composition(const std::filesystem::path& dir) : ink(dir) {}
    void layout(int w, int h) {
        target.resize(w, h);
        for (nacre::Piece& p : panels) {
            p.configure(w, h);
        }
        layoutPending = true;
    }
    void rebuild() {
        layoutPending = true;
        newMaterial = true;
    }
    bool pressable(int index) const { return paper.pressable(index); }
    bool render(gui_forms::LiveSurface& surface, const Controls& c, const Library& library, int held,
                float dt) {
        const std::clock_t begin = std::clock();
        nacre::Changes d{};
        const std::span<const nacre::Assembly> mounts = registry.read();
        const bool full = layoutPending || c.themed != previous.themed;
        const bool content = c.track != previous.track || c.search != previous.search ||
                             c.zoom != previous.zoom || c.second != previous.second;
        if (newMaterial && c.themed) {
            paper.reset(soundings_form::frame(), mounts);
            newMaterial = false;
        }
        nacre::Changes relief{};
        moving = c.themed && paper.step(mounts, pointer, held, dt, relief);
        if (full) {
            relief = {};
            relief.add(nacre::page);
        }
        if (content || full) {
            ink.prepare(c, library);
            if (!full) {
                if (c.track != previous.track || c.search != previous.search) {
                    relief.add({0, 156, 400, H});
                }
                if (c.track != previous.track) {
                    relief.add({405, 57, W, 561});
                } else if (c.zoom != previous.zoom || c.second != previous.second) {
                    relief.add({414, 269, 1516, 514});
                }
            }
        }
        if (c.themed) {
            for (nacre::Piece& panel : panels) {
                panel.paint(paper, ink.paper, still, relief);
            }
        } else if (full || content) {
            std::copy(ink.paper.begin(), ink.paper.end(), still.begin());
        }
        d = relief;
        // Ink extends beyond the central load for a row and for the
        // lit play glyph. Its last alpha matters on the release frame.
        if (c.themed) {
            for (std::size_t i = 0; i < std::size(parts); ++i) {
                const Part& p = parts[i];
                const float next = paper.state(i).lift;
                if (next == lastPull[i]) {
                    continue;
                }
                lastPull[i] = next;
                if (p.hit == Hit::track) {
                    int row = c.slot(c.row(center(p).y));
                    if (row >= 0) {
                        d.add({4, 166 + row * 138, 407, 311 + row * 138});
                    }
                }
                if (p.hit == Hit::play) {
                    d.add({643, 574, 767, 676});
                }
                if (p.hit == Hit::normal) {
                    d.add({403, 864, 486, 944});
                }
            }
        }
        dirty_ink(c, d);
        if (d.count) {
            for (int i = 0; i < d.count; ++i) {
                nacre::Box b = d.patches[i];
                for (int y = b.t; y < b.b; ++y) {
                    std::copy_n(still.data() + y * W + b.l, b.r - b.l, ink.pixels.data() + y * W + b.l);
                }
            }
            ink.overlay(c, paper, d);
            d = target.scale(ink.pixels, d, paper.cost);
            for (int i = 0; i < d.count; ++i) {
                outstanding.add(d.patches[i]);
            }
        }
        layoutPending = false;
        previous = c;
        if (!outstanding.count) {
            return true;
        }
        if (!target.present(surface, outstanding, paper.cost)) {
            return false;
        }
        outstanding = {};
        ++delivered;

        if (std::getenv("STUDIO_STATS") && (!moving || delivered % 12 == 0)) {
            std::fprintf(stderr, "panels %llu %llu %llu %llu %llu ", panels[0].revision, panels[1].revision,
                         panels[2].revision, panels[3].revision, panels[4].revision);
            std::fprintf(stderr, "surface %d solve %d light %d shaded %d resized %zu copied %zu cpu %.3f ms\n",
                         delivered, paper.cost.solved, paper.cost.lit, paper.cost.shaded, paper.cost.scaled,
                         paper.cost.copied, 1000. * (std::clock() - begin) / CLOCKS_PER_SEC);
        }
        return true;
    }
};
} // namespace marsh
