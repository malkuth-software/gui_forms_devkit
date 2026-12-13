#include "ink.hpp"
#include "layout.hpp"
#include <cstdio>
#include <nacre/stock.hpp>
#include <stdexcept>
namespace marsh {
namespace {
constexpr Color dark = 0x172e43, green = 0x087c75, mist = 0x527178, red = 0xe38473;
constexpr const char* names[]{"Salt marsh", "Rock pools", "Dune grass",
                              "Bell buoy",  "Wet forest", "Rain on glass"};
constexpr const char* subtitle[]{"Heron flats   ·   Morning tide",  "Water over shingle   ·   Low tide",
                                 "Marram   ·   Southwesterly wind", "Outer harbor   ·   Half tide",
                                 "Woodland edge   ·   First light", "North window   ·   Dusk"};
}
#include "../web/print.inc"
void dial(CGContextRef ctx, float x, float v) {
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
        nacre::wash(paper, 238 + 138 * c.slot(c.track));
    }
    print_art(cache[18], page, paper, art[1], 28, 4, 78, 49, true);
    text(page, "Soundings", 116, 39, 33, 0);
    if (decorated) {
        text(page, "File", 353, 38, 29, 0, true);
        text(page, "Edit", 465, 38, 29, 0, true);
        text(page, "Listen", 589, 38, 29, 0, true);
        text(page, "View", 720, 38, 29, 0, true);
    }
    color(page, dark);
    (*page).pen = 1.8f;
    ring(page, 64, 129, 9);
    line(page, 71, 136, 79, 144, 2);
    char label[96]{};
    if (std::count(c.matches.begin(), c.matches.end(), true) == 0) {
        text(page, "No recordings found", 191, 239, 25, 1, true);
    }
    for (int i = 0; i < 6; ++i) {
        const int row = c.slot(i);
        if (row < 0 || !decorated) {
            continue;
        }
        float y = 238 + 138 * row;
        print_art(cache[i + (i == c.track ? 6 : 0)], page, paper, art[i], 10, int(y) - 50, 137, 104, false);
        text(page, names[i], 154, y + 5, 32, 0);
        std::snprintf(label, sizeof(label), "%02d:%02d  ·  48 kHz / 16-bit", lengths[i] / 60, lengths[i] % 60);
        text(page, label, 155, y + 39, 20);
    }
    print_art(cache[12 + c.track], page, paper, art[c.track], 906, 62, 619, 207, false);
    float size = c.track == 5 ? 70 : 89;
    text(page, names[c.track], 437, 174, size, 3, false, 0x25384c);
    text(page, subtitle[c.track], 441, 215, 28, 1);
    const Take& track = library[c.track];
    const float factor = (zoom ? 155 : 88) / std::max(track.peak, .0001f);
    // Full-recording extrema in each column retain transients shorter
    // than one screen column. Both channels use the same time bins.
    for (int x = 0; x < 1080; ++x) {
        const Band a = track.trace[0][x], b = track.trace[1][x];
        color(page, 0x10616a, .95f);
        line(page, 420 + x, 366 - std::min(89.f, a.hi * factor), 420 + x, 366 - std::max(-89.f, a.lo * factor),
             .96f);
        if (second) {
            color(page, 0x338785, .54f);
            line(page, 420 + x, 475 - std::min(29.f, b.hi * factor * .32f), 420 + x,
                 475 - std::max(-29.f, b.lo * factor * .32f), .95f);
        }
    }
    color(page, 0x439e91, .10f);
    rect(page, 635, 278, 209, 231);
    for (int i = 0; i < 232; i += 12) {
        color(page, 0x156762, .9f);
        line(page, 635, 278 + i, 635, 284 + i);
        line(page, 844, 278 + i, 844, 284 + i);
    }
    color(page, dark, .37f);
    line(page, 418, 512, 1501, 512, 1);
    const int duration = lengths[c.track];
    int step = duration > 24 ? 4 : 3;
    for (int t = 0; t <= duration; ++t) {
        float x = 420 + 1080.f * t / duration;
        color(page, dark, .82f);
        line(page, x, 512, x, (t % step == 0 || t == duration) ? 525 : 521, 1);
        if ((t % step == 0 && duration - t > 1) || t == duration) {
            std::snprintf(label, sizeof(label), "0:%02d", t);
            text(page, label, x, 549, 19, 0, true);
        }
    }
    color(page, dark);
    if (decorated) {
        triangle(page, 545, 624, -15);
        triangle(page, 561, 624, -15);
        triangle(page, 847, 624, 15);
        triangle(page, 863, 624, 15);
    }
    color(page, dark, .24f);
    line(page, 1110, 604, 1110, 646, .9f);
    text(page, "Gain", 426, 758, 30);
    text(page, "Pan", 426, 814, 30);
    text(page, "L", 1069, 761, 26);
    text(page, "R", 1069, 812, 26);
    if (decorated) {
        text(page, "Normalize", 477, 914, 26);
    }
    text(page, "High-pass", 778, 891, 23);
    text(page, "Low-pass", 1018, 891, 23);
    if (decorated) {
        text(page, "Reset", 1256, 914, 30, 0, true);
    }
}
void Ink::overlay(const Controls& c, const nacre::Sheet& surface, const nacre::Changes& dirty) {
    char s[96]{};
    (*frame).clip = &dirty;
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
                    glow(frame, 205, 238 + 138 * row, 198, 70, 0xa0edd1, .095f * lift);
                }
            }
            if (part.hit >= Hit::file && part.hit <= Hit::view && dirty.touches({260, 0, 810, 66})) {
                glow(frame, center(part).x, 32, 71, 28, 0x8ee0ca, .23f * lift);
            }
        }
    }
    if (dirty.touches({780, 0, 1536, 70}) && c.noticeTime > 0) {
        // Leave the end of the menu bar for the web exhibit credit.
        const char* note =
            c.notice.starts_with("Soundscapes") ? "National Park Service Sound Gallery" : c.notice.c_str();
        text(frame, note, 995, 38, 22, 1, true, green);
    }
    if (dirty.touches({410, 260, 1515, 510})) {
        float x = 420 + 1080 * c.playhead;
        color(frame, red);
        line(frame, x, 274, x, 507, 2);
        circle(frame, x, 273, 6.5f);
    }
    if (decorated && dirty.touches({640, 572, 775, 676})) {
        glow(frame, 706, 624, 57, 47, 0x8ffbdf, .37f + .13f * play);
        glow(frame, 706, 624, 38, 32, 0x62ffd7, (c.playing ? .79f : .59f) + .10f * play);
        glow(frame, 706, 624, 27, 25, 0xf2ffed, .97f);
        color(frame, green);
        if (c.playing) {
            rect(frame, 692, 607, 9, 34);
            rect(frame, 711, 607, 9, 34);
        } else {
            color(frame, 0x083e46);
            triangle(frame, 707, 624, 35);
            color(frame, 0x167d75);
            triangle(frame, 707, 624, 32);
            (*frame).arrow = true;
            glow(frame, 699, 631, 24, 23, 0x60dcca, .86f);
            (*frame).arrow = false;
        }
    }
    if (decorated && dirty.touches({964, 588, 1048, 657})) {
        color(frame, c.loop ? green : dark);
        line(frame, 988, 615, 1019, 615, 2.5f);
        line(frame, 1021, 632, 991, 632, 2.5f);
        line(frame, 988, 615, 988, 625, 2.5f);
        line(frame, 1021, 632, 1021, 622, 2.5f);
        triangle(frame, 1019, 615, 10);
        triangle(frame, 991, 632, -10);
    }
    if (dirty.touches({1114, 588, 1536, 663})) {
        int duration = lengths[c.track];
        int ms = int(c.playhead * duration * 1000);
        std::snprintf(s, sizeof(s), "%02d:%02d.%03d   /   %02d:%02d.000", ms / 60000, ms / 1000 % 60, ms % 1000,
                      duration / 60, duration % 60);
        text(frame, s, 1311, 634, 31, 0, true);
    }
    if (dirty.touches({504, 719, 634, 836})) {
        std::snprintf(s, sizeof(s), "%+.1f dB", 18 * c.mix.gain - 9);
        text(frame, s, 517, 757, 25);
        std::snprintf(s, sizeof(s), "%+.2f %s", 2 * c.mix.pan - 1,
                      c.mix.pan < .499f   ? "(L)"
                      : c.mix.pan > .501f ? "(R)"
                                          : "");
        text(frame, s, 517, 814, 25);
    }
    if (dirty.touches({1097, 730, 1496, 825})) {
        for (int i = 0; i < 2; ++i) {
            float level = sat(1 + std::log10(std::max(c.meters[i], .00001f)) * .40f);
            for (int k = 0; k < 36; ++k) {
                float fraction = float(k) / 35;
                const float opacity = (k < level * 36 ? 1.f - .20f * fraction
                                       : k >= 33      ? .60f
                                                      : .89f - .76f * smooth((fraction - .19f) / .74f));
                color(frame, k >= 33 ? 0xff7767 : 0x008c84, opacity);
                line(frame, 1110 + 10.1f * k, 742 + 50 * i, 1110 + 10.1f * k, 761 + 50 * i, 5.9f);
            }
        }
    }
    if (dirty.touches({650, 830, 1160, 980})) {
        if (decorated) {
            dial(frame, 715, c.mix.high);
        }
        if (decorated) {
            dial(frame, 955, c.mix.low);
        }
        std::snprintf(s, sizeof(s), "%d Hz", int(20 + 1240 * sq(c.mix.high)));
        text(frame, s, 778, 922, 23);
        std::snprintf(s, sizeof(s), "%.1f kHz", 1 + 16 * sq(c.mix.low));
        text(frame, s, 1018, 922, 23);
    }
    if (decorated && dirty.touches({396, 861, 491, 952})) {
        if (c.mix.normal) {
            glow(frame, 445, 905, 36, 34, 0x81edd1, .39f + .16f * normal);
            glow(frame, 445, 905, 21, 21, 0xc4fff0, .65f);
        }
        for (int j = 886; j <= 924; ++j) {
            for (int i = 426; i <= 464; ++i) {
                const float d = std::hypot(std::max(0.f, std::abs(i + .5f - 445) - 12),
                                           std::max(0.f, std::abs(j + .5f - 905) - 12));
                color(frame, 0xf8faf1, .4f);
                (*frame).dab(i, j, sat(6.5f - d));
                color(frame, 0x657e7c, .2f);
                (*frame).dab(i, j, sat(1 - std::abs(6 - d)));
            }
        }
        color(frame, green);
        if (c.mix.normal) {
            line(frame, 435, 905, 443, 913, 4);
            line(frame, 443, 913, 457, 895, 4);
        }
    }
    if (decorated && dirty.touches({1335, 850, 1536, 969})) {
        if (c.flash > 0) {
            glow(frame, 1434, 905, 81, 45, 0x7fefc1, .62f * c.flash);
        }
        text(frame, c.flash > 0 ? "Applied" : "Apply", 1434, 914, 30, 0, true);
    }
    (*frame).clip = nullptr;
}
} // namespace marsh
