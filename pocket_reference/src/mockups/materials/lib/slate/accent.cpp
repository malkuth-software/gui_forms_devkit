#include "accent.hpp"
#include <stdexcept>
#include <string>
namespace slate {
namespace {
material_text::Face lettering_face(Face face) {
    switch (face) {
    case Face::bold:
    case Face::print:
        return material_text::Face::sans_bold;
    case Face::hand:
        return material_text::Face::serif_italic;
    case Face::book:
        break;
    }
    return material_text::Face::sans;
}
} // namespace
Accent::Accent(std::span<Color> pixels, const material_text::Measure& fonts, int widthPx, int heightPx)
    : px(pixels), type(fonts), labels(nullptr), w(widthPx), h(heightPx), sx(float(w) / width),
      sy(float(h) / height), x1(w), y1(h) {
    if (w <= 0 || h <= 0 || px.size() != std::size_t(w) * h) {
        throw std::invalid_argument("Accent extent");
    }
}
void Accent::clip(Box b) {
    area = b;
    x0 = std::clamp(int(b.x * sx), 0, w);
    x1 = std::clamp(int((b.x + b.w) * sx), 0, w);
    y0 = std::clamp(int(b.y * sy), 0, h);
    y1 = std::clamp(int((b.y + b.h) * sy), 0, h);
}
// No mutable drawing history. Every sample uses the same screen position
// for edge variation and opacity regardless of which patch was requested.
void Accent::dab(int x, int y, Color c, float a) {
    if (a <= 0) {
        return;
    }
    const unsigned t = unsigned(256 * sat(a)), s = 256 - t;
    constexpr unsigned rb = 0xff00ff, g = 0xff00;
    Color& v = px[y * w + x];
    v = 0xff000000u | ((((v & rb) * s + (c & rb) * t + 0x800080) >> 8) & rb) |
        ((((v & g) * s + (c & g) * t + 0x8000) >> 8) & g);
}
// Interrupt a construction line locally beneath its annotation. Reading
// from the retained foundation keeps the original sheen at the gap.
void Accent::separate_labels(std::span<const Color> ground) {
    if (ground.size() != px.size()) {
        throw std::invalid_argument("Incompatible board");
    }
    paper = ground;
}
void Accent::text(std::string_view s, float x, float y, float size, Color c, Face face, Align align,
                  float opacity) {
    const float length = type.width(s, size, lettering_face(face));
    if (align != Align::left) {
        x -= (align == Align::center ? .5f : 1.f) * length;
    }
    if (!paper.empty()) {
        const float dx = length * .5f + 3, dy = size * .43f;
        const float cx = x + length * .5f, cy = y - size * .31f;
        const int end = std::min(x1, int((cx + dx + 3) * sx + 1)),
                  bottom = std::min(y1, int((cy + dy + 3) * sy + 1));
        for (int j = std::max(y0, int((cy - dy - 3) * sy)); j < bottom; ++j) {
            for (int i = std::max(x0, int((cx - dx - 3) * sx)); i < end; ++i) {
                const float ex = std::max(0.f, std::abs((i + .5f) / sx - cx) - dx + 4);
                const float ey = std::max(0.f, std::abs((j + .5f) / sy - cy) - dy + 4);
                const float alpha = ramp((7 - std::sqrt(ex * ex + ey * ey)) * .24f);
                if (alpha > 0) {
                    dab(i, j, paper[j * w + i], alpha);
                }
            }
        }
    }
    if (labels && area.contains({x, y - 1})) {
        (*labels).push_back({std::string(s), x, y, size, lettering_face(face), material_text::Align::left,
                             c & 0xffffffu, opacity});
    }
}
// Walk along the dominant axis so even a long diagonal only visits its
// narrow band. Fine pressure changes perturb the width around the actual
// mathematical axis. Diagram intersections remain geometrically exact.
void Accent::line(Point start, Point end, float pen, Color c, float opacity, float dash, float phase) {
    const Point a = {start.x * sx, start.y * sy}, b = {end.x * sx, end.y * sy}, d = b - a;
    const float len = dist(d);
    if (len < .001f) {
        return;
    }
    const Point u = d * (1 / len);
    const float radius = std::max(.42f, pen * (sx + sy) * .25f);
    const bool v = std::abs(d.y) > std::abs(d.x);
    const float x = v ? a.y : a.x, y = v ? a.x : a.y, dx = v ? d.y : d.x, dy = v ? d.x : d.y;
    const float band = (radius + 1.5f) * 1.55f;
    const int hi = std::min(v ? y1 : x1, int(x + std::max(0.f, dx) + band + 1));
    for (int i = std::max(v ? y0 : x0, int(x + std::min(0.f, dx) - band)); i < hi; ++i) {
        const float at = y + dy * sat((i + .5f - x) / dx);
        const int bottom = std::min(v ? x1 : y1, int(at + band + 1));
        for (int j = std::max(v ? x0 : y0, int(at - band)); j < bottom; ++j) {
            const int ix = v ? j : i, iy = v ? i : j;
            const Point p = {ix + .5f - a.x, iy + .5f - a.y};
            const float k = dot(p, u);
            if (dash > 0 && std::fmod(std::max(0.f, k) / sx + phase, dash * 1.65f) > dash) {
                continue;
            }
            const float grain = noise(ix, iy, 151);
            const float e = dist(p - u * std::clamp(k, 0.f, len));
            if (e > radius + 1.3f) {
                continue;
            }
            const float tooth = soft(ix * .33f, iy * .33f, 613);
            const float coverage =
                sat(radius + .54f - e + (.46f * tooth + .66f * (grain - .5f)) * std::min(1.f, radius));
            dab(ix, iy, c, opacity * coverage * (.94f + .12f * tooth - .31f * sq(1 - grain)));
        }
    }
}
void Accent::circle(Point center, float radius, float pen, Color c, float opacity, float angle, float span,
                    float dash) {
    if (radius < .2f || span <= 0) {
        return;
    }
    const int n = std::clamp(int(std::ceil(radius * span / 5.5f)), 8, 4096);
    Point p = center + radial(angle) * radius;
    for (int i = 1; i <= n; ++i) {
        const float t = span * i / n;
        const Point q = center + radial(angle + t) * radius;
        line(p, q, pen, c, opacity, dash, radius * (t - span / n));
        p = q;
    }
}
void Accent::disk(Point p, float r, Color c, float opacity) {
    const int bottom = std::min(y1, int((p.y + r) * sy + 2)), right = std::min(x1, int((p.x + r) * sx + 2));
    for (int j = std::max(y0, int((p.y - r) * sy) - 1); j < bottom; ++j) {
        for (int i = std::max(x0, int((p.x - r) * sx) - 1); i < right; ++i) {
            const float d = std::sqrt(sq((i + .5f) / sx - p.x) + sq((j + .5f) / sy - p.y));
            dab(i, j, c, opacity * sat(.5f + (r - d) * sx));
        }
    }
}
void Accent::rect(Box b, float pen, Color c, float opacity, float radius) {
    const float l = b.x, t = b.y, r = l + b.w, s = t + b.h, k = radius;
    line({l + k, t}, {r - k, t}, pen, c, opacity);
    line({l + k, s}, {r - k, s}, pen, c, opacity);
    line({l, t + k}, {l, s - k}, pen, c, opacity);
    line({r, t + k}, {r, s - k}, pen, c, opacity);
    circle({l + k, t + k}, k, pen, c, opacity, pi, pi / 2);
    circle({r - k, t + k}, k, pen, c, opacity, pi * 1.5f, pi / 2);
    circle({r - k, s - k}, k, pen, c, opacity, 0, pi / 2);
    circle({l + k, s - k}, k, pen, c, opacity, pi / 2, pi / 2);
}
void Accent::wash(Box b, Color c, float opacity, float radius) {
    const int end = std::min(x1, int((b.x + b.w) * sx + 1)), bottom = std::min(y1, int((b.y + b.h) * sy + 1));
    for (int j = std::max(y0, int(b.y * sy)); j < bottom; ++j) {
        const float y = (j + .5f) / sy - b.y;
        for (int i = std::max(x0, int(b.x * sx)); i < end; ++i) {
            const float x = (i + .5f) / sx - b.x;
            const float edge = std::sqrt(sq(std::max(0.f, radius - std::min(x, b.w - x))) +
                                         sq(std::max(0.f, radius - std::min(y, b.h - y))));
            dab(i, j, c,
                sat(.5f + (radius - edge) * sx) * opacity *
                    (.40f + .43f * noise(i, j, 54) + .26f * noise(i + j, 0, 55)));
        }
    }
}
} // namespace slate
