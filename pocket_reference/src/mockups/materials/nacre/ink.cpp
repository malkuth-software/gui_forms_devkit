#include "ink.hpp"
#include "layout.hpp"
#include <cstdio>
#include <nacre/stock.hpp>
#include <stdexcept>
namespace marsh {
namespace {
constexpr Color dark = 0x172e43, green = 0x087c75, red = 0xe38473, ink = 0x162c41;
constexpr const char* names[]{"Salt marsh", "Rock pools", "Dune grass",
                              "Bell buoy",  "Wet forest", "Rain on glass"};
constexpr const char* subtitle[]{"Heron flats   ·   Morning tide",  "Water over shingle   ·   Low tide",
                                 "Marram   ·   Southwesterly wind", "Outer harbor   ·   Half tide",
                                 "Woodland edge   ·   First light", "North window   ·   Dusk"};
using material_text::Align;
using material_text::Face;
using material_text::Label;
// The printed faces: the interface in Carlito, the field notes in Tinos
// italic, the recording's name in Tinos.
void text(std::vector<Label>& out, const char* label, float x, float y, float size, Face face = Face::sans,
          bool center = false, Color color = ink) {
    out.push_back({label, x, y, size, face, center ? Align::center : Align::left, color, 1});
}
} // namespace
#include "../web/print.inc"
namespace {
void dial(Print* ctx, float x, float v) {
    color(ctx, dark, .85f);
    for (int i = 0; i <= 26; ++i) {
        float a = 2.28f + 4.865f * i / 26;
        float dx = std::cos(a), dy = std::sin(a), r = i % 3 ? 49 : 54;
        line(ctx, x + dx * 45, 905 + dy * 45, x + dx * r, 905 + dy * r, 1.35f);
    }
    float a = 2.28f + 4.865f * v, dx = std::cos(a), dy = std::sin(a);
    color(ctx, 0x1e4a50);
    line(ctx, x + dx * 16, 905 + dy * 16, x + dx * 32, 905 + dy * 32, 4);
}
} // namespace
Ink::Ink() : page(std::make_unique<Print>()), frame(std::make_unique<Print>()) { resize(nacre::Viewport{}); }
Ink::~Ink() = default;
void Ink::resize(const nacre::Viewport& v) {
    if (v.same(view) && !paper.empty()) {
        return;
    }
    view = v;
    const std::size_t count = std::size_t(v.width) * std::size_t(v.height);
    paper.assign(count, 0xfffafafau);
    pixels.assign(count, 0xfffafafau);
    grain.resize(count);
    nacre::fibre(grain, v);
    (*page).data = paper.data();
    (*page).view = v;
    (*frame).data = pixels.data();
    (*frame).view = v;
    cached = -1;
}
void Ink::prepare(const Controls& c, const Library& library) {
    if (cached == c.track && second == c.second && filter == c.search && zoom == c.zoom &&
        decorated == c.themed) {
        return;
    }
    cached = c.track;
    second = c.second;
    filter = c.search;
    zoom = c.zoom;
    decorated = c.themed;
    if (decorated) {
        std::copy(grain.begin(), grain.end(), paper.begin());
    } else {
        std::fill(paper.begin(), paper.end(), 0xfffafafau);
    }
    if (decorated && c.slot(c.track) >= 0) {
        nacre::wash(paper, 238 + 138 * c.slot(c.track), view);
    }
    Print* p = page.get();
    color(p, dark);
    (*p).pen = 1.8f;
    ring(p, 64, 129, 9);
    line(p, 71, 136, 79, 144, 2);
    const Take& track = library[c.track];
    const float factor = (zoom ? 155 : 88) / std::max(track.peak, .0001f);
    // Full-recording extrema in each column retain transients shorter
    // than one screen column. Both channels use the same time bins.
    for (int x = 0; x < 1080; ++x) {
        const Band a = track.trace[0][x], b = track.trace[1][x];
        color(p, 0x10616a, .95f);
        line(p, 420 + x, 366 - std::min(89.f, a.hi * factor), 420 + x, 366 - std::max(-89.f, a.lo * factor),
             .96f);
        if (second) {
            color(p, 0x338785, .54f);
            line(p, 420 + x, 475 - std::min(29.f, b.hi * factor * .32f), 420 + x,
                 475 - std::max(-29.f, b.lo * factor * .32f), .95f);
        }
    }
    color(p, 0x439e91, .10f);
    rect(p, 635, 278, 209, 231);
    for (int i = 0; i < 232; i += 12) {
        color(p, 0x156762, .9f);
        line(p, 635, 278 + i, 635, 284 + i);
        line(p, 844, 278 + i, 844, 284 + i);
    }
    color(p, dark, .37f);
    line(p, 418, 512, 1501, 512, 1);
    const int duration = lengths[c.track];
    const int step = duration > 24 ? 4 : 3;
    for (int t = 0; t <= duration; ++t) {
        const float x = 420 + 1080.f * t / duration;
        color(p, dark, .82f);
        line(p, x, 512, x, (t % step == 0 || t == duration) ? 525 : 521, 1);
    }
    color(p, dark);
    if (decorated) {
        triangle(p, 545, 624, -15);
        triangle(p, 561, 624, -15);
        triangle(p, 847, 624, 15);
        triangle(p, 863, 624, 15);
    }
    color(p, dark, .24f);
    line(p, 1110, 604, 1110, 646, .9f);
}
void Ink::letter(const Controls& c) {
    std::vector<Label>& out = lettering;
    out.clear();
    char label[96]{};
    text(out, "Soundings", 116, 39, 33);
    if (decorated) {
        text(out, "File", 353, 38, 29, Face::sans, true);
        text(out, "Edit", 465, 38, 29, Face::sans, true);
        text(out, "Listen", 589, 38, 29, Face::sans, true);
        text(out, "View", 720, 38, 29, Face::sans, true);
    }
    if (std::count(c.matches.begin(), c.matches.end(), true) == 0) {
        text(out, "No recordings found", 191, 239, 25, Face::serif_italic, true);
    }
    for (int i = 0; i < 6; ++i) {
        const int row = c.slot(i);
        if (row < 0 || !decorated) {
            continue;
        }
        const float y = 238 + 138 * row;
        text(out, names[i], 154, y + 5, 32);
        std::snprintf(label, sizeof(label), "%02d:%02d  ·  48 kHz / 16-bit", lengths[i] / 60, lengths[i] % 60);
        text(out, label, 155, y + 39, 20);
    }
    text(out, names[c.track], 437, 174, c.track == 5 ? 70.f : 89.f, Face::serif, false, 0x25384c);
    text(out, subtitle[c.track], 441, 215, 28, Face::serif_italic);
    const int duration = lengths[c.track];
    const int step = duration > 24 ? 4 : 3;
    for (int t = 0; t <= duration; ++t) {
        if ((t % step == 0 && duration - t > 1) || t == duration) {
            std::snprintf(label, sizeof(label), "0:%02d", t);
            text(out, label, 420 + 1080.f * t / duration, 549, 19, Face::sans, true);
        }
    }
    text(out, "Gain", 426, 758, 30);
    text(out, "Pan", 426, 814, 30);
    text(out, "L", 1069, 761, 26);
    text(out, "R", 1069, 812, 26);
    if (decorated) {
        text(out, "Normalize", 477, 914, 26);
    }
    text(out, "High-pass", 778, 891, 23);
    text(out, "Low-pass", 1018, 891, 23);
    if (decorated) {
        text(out, "Reset", 1256, 914, 30, Face::sans, true);
    }
    if (c.noticeTime > 0) {
        // Leave the end of the menu bar for the web exhibit credit.
        const char* note =
            c.notice.starts_with("Soundscapes") ? "National Park Service Sound Gallery" : c.notice.c_str();
        text(out, note, 995, 38, 22, Face::serif_italic, true, green);
    }
    const int ms = int(c.playhead * duration * 1000);
    std::snprintf(label, sizeof(label), "%02d:%02d.%03d   /   %02d:%02d.000", ms / 60000, ms / 1000 % 60,
                  ms % 1000, duration / 60, duration % 60);
    text(out, label, 1311, 634, 31, Face::sans, true);
    std::snprintf(label, sizeof(label), "%+.1f dB", 18 * c.mix.gain - 9);
    text(out, label, 517, 757, 25);
    std::snprintf(label, sizeof(label), "%+.2f %s", 2 * c.mix.pan - 1,
                  c.mix.pan < .499f   ? "(L)"
                  : c.mix.pan > .501f ? "(R)"
                                      : "");
    text(out, label, 517, 814, 25);
    std::snprintf(label, sizeof(label), "%d Hz", int(20 + 1240 * sq(c.mix.high)));
    text(out, label, 778, 922, 23);
    std::snprintf(label, sizeof(label), "%.1f kHz", 1 + 16 * sq(c.mix.low));
    text(out, label, 1018, 922, 23);
    if (decorated) {
        text(out, c.flash > 0 ? "Applied" : "Apply", 1434, 914, 30, Face::sans, true);
    }
}
void Ink::overlay(const Controls& c, const nacre::Sheet& surface, const nacre::Changes& dirty) {
    Print* f = frame.get();
    (*f).clip = &dirty;
    float play = 0, normal = 0;
    if (decorated) {
        for (int i = 0; i < int(std::size(parts)); ++i) {
            const Part& part = parts[i];
            const float lift = surface.state(i).lift;
            if (lift <= .002f) {
                continue;
            }
            if (part.hit == Hit::play) {
                play = lift;
            }
            if (part.hit == Hit::normal) {
                normal = lift;
            }
            if (part.hit == Hit::track) {
                int row = c.slot(c.row(center(part).y));
                if (row >= 0 && dirty.touches({0, 162 + 138 * row, 406, 315 + 138 * row})) {
                    glow(f, 205, 238 + 138 * row, 198, 70, 0xa0edd1, .095f * lift);
                }
            }
            if (part.hit >= Hit::file && part.hit <= Hit::view && dirty.touches({260, 0, 810, 66})) {
                glow(f, center(part).x, 32, 71, 28, 0x8ee0ca, .23f * lift);
            }
        }
    }
    if (dirty.touches({410, 260, 1515, 510})) {
        float x = 420 + 1080 * c.playhead;
        color(f, red);
        line(f, x, 274, x, 507, 2);
        circle(f, x, 273, 6.5f);
    }
    if (decorated && dirty.touches({640, 572, 775, 676})) {
        glow(f, 706, 624, 57, 47, 0x8ffbdf, .37f + .13f * play);
        glow(f, 706, 624, 38, 32, 0x62ffd7, (c.playing ? .79f : .59f) + .10f * play);
        glow(f, 706, 624, 27, 25, 0xf2ffed, .97f);
        color(f, green);
        if (c.playing) {
            rect(f, 692, 607, 9, 34);
            rect(f, 711, 607, 9, 34);
        } else {
            color(f, 0x083e46);
            triangle(f, 707, 624, 35);
            color(f, 0x167d75);
            triangle(f, 707, 624, 32);
            (*f).arrow = true;
            glow(f, 699, 631, 24, 23, 0x60dcca, .86f);
            (*f).arrow = false;
        }
    }
    if (decorated && dirty.touches({964, 588, 1048, 657})) {
        color(f, c.loop ? green : dark);
        line(f, 988, 615, 1019, 615, 2.5f);
        line(f, 1021, 632, 991, 632, 2.5f);
        line(f, 988, 615, 988, 625, 2.5f);
        line(f, 1021, 632, 1021, 622, 2.5f);
        triangle(f, 1019, 615, 10);
        triangle(f, 991, 632, -10);
    }
    if (dirty.touches({1097, 730, 1496, 825})) {
        for (int i = 0; i < 2; ++i) {
            float level = sat(1 + std::log10(std::max(c.meters[i], .00001f)) * .40f);
            for (int k = 0; k < 36; ++k) {
                float fraction = float(k) / 35;
                const float opacity = (k < level * 36 ? 1.f - .20f * fraction
                                       : k >= 33      ? .60f
                                                      : .89f - .76f * smooth((fraction - .19f) / .74f));
                color(f, k >= 33 ? 0xff7767 : 0x008c84, opacity);
                line(f, 1110 + 10.1f * k, 742 + 50 * i, 1110 + 10.1f * k, 761 + 50 * i, 5.9f);
            }
        }
    }
    if (decorated && dirty.touches({650, 830, 1160, 980})) {
        dial(f, 715, c.mix.high);
        dial(f, 955, c.mix.low);
    }
    if (decorated && dirty.touches({396, 861, 491, 952})) {
        if (c.mix.normal) {
            glow(f, 445, 905, 36, 34, 0x81edd1, .39f + .16f * normal);
            glow(f, 445, 905, 21, 21, 0xc4fff0, .65f);
        }
        // The check's well: a rounded square of light with a soft rim, at
        // device pitch. Distances are in design units; each edge is one
        // device pixel wide.
        const nacre::Box well = view.device({426, 886, 465, 925});
        for (int j = well.t; j < well.b; ++j) {
            const float y = (float(j) + .5f - view.oy) / view.unit;
            for (int i = well.l; i < well.r; ++i) {
                const float x = (float(i) + .5f - view.ox) / view.unit;
                const float d = std::hypot(std::max(0.f, std::abs(x - 445) - 12), std::max(0.f, std::abs(y - 905) - 12));
                color(f, 0xf8faf1, .4f);
                (*f).dab(i, j, sat(.5f + (6 - d) * view.unit));
                color(f, 0x657e7c, .2f);
                (*f).dab(i, j, sat(.5f + (.5f - std::abs(6 - d)) * view.unit));
            }
        }
        color(f, green);
        if (c.mix.normal) {
            line(f, 435, 905, 443, 913, 4);
            line(f, 443, 913, 457, 895, 4);
        }
    }
    if (decorated && c.flash > 0 && dirty.touches({1335, 850, 1536, 969})) {
        glow(f, 1434, 905, 81, 45, 0x7fefc1, .62f * c.flash);
    }
    (*f).clip = nullptr;
}
} // namespace marsh
