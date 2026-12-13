#include "euclid.hpp"
#include <cstdio>
namespace euclid {
namespace {
constexpr std::array<Color, 3> accent{yellow, blue, pink};
constexpr Box construction{324, 106, 1110, 738};
constexpr Color ice = 0xffdaebe5;
void tick(Accent& a, float x, float y, Color ink) {
    a.line({x - 3, y + 12}, {x + 9, y + 25}, 4.9f, ink);
    a.line({x + 9, y + 25}, {x + 30, y - 7}, 4.8f, ink);
    a.line({x + 7, y + 24}, {x + 28, y - 7}, 1.4f, ink, .68f);
}
void compass(Accent& a) {
    a.circle({72, 36}, 8, 2.6f, yellow);
    a.line({72, 20}, {72, 28}, 3.2f, ivory);
    a.line({67, 43}, {49, 77}, 4.5f, ivory);
    a.line({77, 43}, {93, 76}, 4.5f, ivory);
    a.line({49, 77}, {45, 85}, 1.9f, yellow);
    a.line({93, 76}, {97, 84}, 2.3f, yellow);
    a.line({55, 58}, {90, 58}, 2, ivory);
    a.circle({72, 34}, 43, 2, yellow, .92f, .73f, 1.72f);
}
void heading(Accent& a, const char* s, float y) {
    a.text(s, 41, y, 32, ivory, Face::print);
    a.line({40, y + 15}, {265, y + 13}, 2.15f, yellow, .88f);
}
void layout(Accent& a, const State& s) {
    compass(a);
    a.text("Euclid", 111, 77, 66, ivory, Face::hand);
    a.line({35, 102}, {1407, 101}, 2.8f, yellow);
    a.line({28, 104}, {877, 102}, 1.1f, yellow, .52f);
    a.line({315, 27}, {315, 79}, 1.7f, ice, .55f);
    a.line({315, 130}, {315, 935}, 2.2f, ice, .74f);

    for (int i = 0; i <= equilateral; ++i) {
        const Box k = keys[i].box;
        const float t = k.y + 19, l = k.x + 16;
        const bool on = s.checked(i);
        const Color hue = on ? yellow : ivory;
        if (on || s.hover == i) {
            a.wash(k, hue, on ? .13f : .08f, 6);
        }
        if (on) {
            a.line({k.x + 7, k.y + k.h - 3}, {k.x + k.w - 7, k.y + k.h - 5}, 3.4f, hue);
        }
        const Point p = {l + (i == 2 ? 0.f : i == 0 ? 10.f : 15.f), t + (i == 3 ? -3.f : 0.f)};
        a.line({l, t + 23}, p, 2.1f, hue);
        a.line(p, {l + 30, t + 23}, 2.1f, hue);
        a.line({l + 30, t + 23}, {l, t + 23}, 2.1f, hue);
        if (i == rightAngle) {
            a.line({l, t + 15}, {l + 8, t + 15}, 1.5f, hue);
            a.line({l + 8, t + 15}, {l + 8, t + 23}, 1.5f, hue);
        }
        a.text(keys[i].title, k.x + 57, k.y + 39, 25, hue, on ? Face::bold : Face::book);
    }
    for (int i = undo; i <= reset; ++i) {
        const Box k = keys[i].box;
        const float level = i == undo && s.history.empty() ? .46f : 1;
        const Color c = i == reset ? yellow : ivory;
        a.wash(k, c, s.hover == i ? .25f : .05f, 7);
        a.rect(k, 2, c, level * .82f, 7);
        const Point center = {k.x + 31, k.y + 31};
        a.circle(center, 11.5f, 2.4f, c, level, -2.9f, i == undo ? 3.86f : 4.95f);
        const Point point = center + radial(-2.9f) * 11.5f;
        a.line(point, point + Point{-3, -10}, 2.5f, c, level);
        a.line(point, point + Point{9, -2}, 2.5f, c, level);
        a.text(keys[i].title, k.x + 55, k.y + 39, 24, c, Face::bold, Align::left, level);
    }
    heading(a, "Construction", 165);
    heading(a, "Labels & grid", 525);
    heading(a, "Surface", 763);
    for (int i = circum; i <= grid; ++i) {
        const Box k = keys[i].box;
        const float y = k.y + 12;
        if (s.hover == i) {
            a.wash(k, ivory, .095f);
        }
        a.rect({44, y, 27, 27}, 2.25f, ivory, .95f, 3);
        if (s.checked(i)) {
            tick(a, 44, y, yellow);
        }
        a.text(keys[i].title, 91, y + 22, 27, ivory, Face::book);
    }
    for (int i = school; i <= stone; ++i) {
        const Box k = keys[i].box;
        const Color c = s.checked(i) ? yellow : ice;
        if (s.checked(i) || s.hover == i) {
            a.wash(k, ivory, .115f);
        }
        a.rect(k, 1.95f, c, s.checked(i) ? 1 : .56f, 6);
        a.disk({k.x + 23, k.y + 28}, 10, i == school ? 0xff28775a : 0xff32353e);
        a.circle({k.x + 23, k.y + 28}, 10, 1.8f, ivory, .97f);
        a.text(keys[i].title, k.x + 42, k.y + 36, 24, c, Face::book);
    }
    const Box k = keys[bare].box;
    if (s.hover == bare) {
        a.wash(k, ivory, .12f);
    }
    a.rect(k, 1.8f, ice, .59f, 6);
    a.circle({78, 904}, 12, 2.2f, ivory, .92f);
    a.line({68, 914}, {88, 894}, 2.2f, ivory);
    a.text("Bare board", 110, 912, 25, ivory, Face::book);
    if (s.pressed >= 0 && s.pressed < vertexA) {
        a.wash(s.bounds(s.pressed), yellow, .22f);
    }
}
Point normal(Point a, Point b) {
    const Point d = b - a;
    return Point{-d.y, d.x} * (1 / dist(d));
}
void corner(Accent& a, Point p, Point u, Point v, Color c) {
    const Point q = p + (u + v) * 11;
    a.line(p + u * 11, q, 1.9f, c);
    a.line(q, p + v * 11, 1.9f, c);
}
void centerMark(Accent& a, Point p, const char* label, Color c) {
    a.circle(p, 5, 2.1f, c);
    a.disk(p, 2.8f, c);
    a.text(label, p.x + 12, p.y + 24, 27, c, Face::hand);
}
void degree(char* text, std::size_t limit, int tenth) {
    if (tenth % 10 == 0) {
        std::snprintf(text, limit, "%d\xc2\xb0", tenth / 10);
    } else {
        std::snprintf(text, limit, "%d.%d\xc2\xb0", tenth / 10, tenth % 10);
    }
}
void diagram(Accent& a, const State& s, const Measure& m) {
    const Vertices& p = s.current.pts;
    a.clip(construction);
    if (s.checked(grid)) {
        for (int y = 128; y < 841; y += 48) {
            for (int x = 349; x < 1420; x += 48) {
                a.disk({float(x), float(y)}, 1.45f, ice, .45f);
            }
        }
    }
    if (s.checked(circum)) {
        a.circle(m.center, m.radius, 3.1f, blue, .94f);
        a.circle(m.center + Point{.8f, -.7f}, m.radius + 1.7f, 1, blue, .55f, .54f, 2.42f);
    }
    const Point centroid = (p[0] + p[1] + p[2]) * (1.f / 3);
    if (s.checked(incircle)) {
        a.circle(m.incenter, m.inradius, 2.9f, mint);
    }
    for (int i = 0; i < 3; ++i) {
        const Point top = p[i], l = p[(i + 1) % 3], r = p[(i + 2) % 3], mid = (l + r) * .5f;
        const Point along = (r - l) * (1 / m.side[i]), n = normal(l, r);
        if (s.checked(bisectors)) {
            const float reach = dot(m.center - mid, n);
            const Point e = n * (reach >= 0 ? 1.f : -1.f);
            a.line(mid - e * 48, mid + e * (std::abs(reach) + 55), 2.4f, blue, .94f, 10);
            corner(a, mid, along, e, blue);
            for (float t : {.25f, .75f}) {
                const Point b = l + (r - l) * t;
                for (int j = 0; j <= i; ++j) {
                    const Point d = b + along * ((j - i * .5f) * 6);
                    a.line(d - n * 7, d + n * 7, 2.3f, blue);
                }
            }
        }
        if (s.checked(medians)) {
            a.line(top, mid, 2.35f, yellow, .88f, 12);
        }
        if (s.checked(altitudes)) {
            const float run = dot(top - l, along);
            const Point foot = l + along * run;
            if (run < 0 || run > m.side[i]) {
                a.line(run < 0 ? l : r, foot, 1.85f, ice, .7f, 8);
            }
            a.line(top, foot, 2.65f, pink, .97f, 9);
            corner(a, foot, run > m.side[i] / 2 ? along * (-1) : along,
                   n * (dot(n, top - foot) < 0 ? -1.f : 1.f), pink);
        }
    }
    // In an equilateral triangle all three named centers coincide.
    // Place the legend between the rays instead of overprinting the dot.
    const bool o = s.checked(circum) || s.checked(bisectors);
    const bool g = s.checked(medians), ins = s.checked(incircle);
    if (dist(m.center - centroid) < .01f && int(o) + int(g) + int(ins) > 1) {
        const char* label = o ? (g ? (ins ? "O = I = G" : "O = G") : "O = I") : "I = G";
        a.circle(centroid, 5, 2.2f, ivory);
        a.text(label, centroid.x + 24, centroid.y - 12, 24, ivory, Face::hand);
    } else {
        if (g) {
            centerMark(a, centroid, "G", yellow);
        }
        if (ins) {
            a.circle(m.incenter, 5, 2.1f, mint);
            a.disk(m.incenter, 2.8f, mint);
            a.text("I", m.incenter.x - 23, m.incenter.y - 7, 27, mint, Face::hand);
        }
        if (o) {
            centerMark(a, m.center, "O", blue);
        }
    }
    for (int i = 0; i < 3; ++i) {
        const Point top = p[i], l = p[(i + 1) % 3], r = p[(i + 2) % 3], mid = (l + r) * .5f;
        const Point sideNormal = normal(l, r);
        a.line(l, r, 4.35f, ivory);
        a.line(l + sideNormal * 1.4f, r + sideNormal * .6f, 1.15f, ivory, .78f);
        if (s.checked(lengths)) {
            const Point away = sideNormal * (dot(top - mid, sideNormal) < 0 ? 1.f : -1.f);
            Point label = mid + away * 34;
            if (s.checked(bisectors)) {
                label = label + (r - l) * (std::min(56.f, m.side[i] * .23f) / m.side[i]);
            }
            char str[24];
            std::snprintf(str, sizeof str, "%.1f", m.side[i] / 48);
            a.text(str, label.x, label.y + 10, 30, ivory, Face::hand, Align::center);
        }
        const float a1 = std::atan2(l.y - top.y, l.x - top.x), a2 = std::atan2(r.y - top.y, r.x - top.x);
        const float begin = std::sin(a2 - a1) > 0 ? a1 : a2;
        const Point unit = radial(begin + m.angle[i] * .5f);
        if (s.checked(angles)) {
            if (std::abs(m.angle[i] - pi / 2) < .001f) {
                corner(a, top, radial(begin) * 2.8f, radial(begin + pi / 2) * 2.8f, accent[i]);
            } else {
                a.circle(top, 44, 3.2f, accent[i], 1, begin, m.angle[i]);
            }
            const Point label = top + unit * 82;
            char str[24];
            degree(str, sizeof str, m.shown[i]);
            a.text(str, label.x, label.y + 9, 28, accent[i], Face::hand, Align::center);
        }
        const Point label = top - unit * 38;
        const char mark[] = {char('A' + i), 0};
        a.text(mark, label.x, label.y + 12, 37, accent[i], Face::hand, Align::center);
    }
    for (int i = 0; i < 3; ++i) {
        const bool hover = s.hover == vertexA + i || s.drag == i;
        if (hover) {
            a.disk(p[i], 25, accent[i], .23f);
        }
        a.disk(p[i], 12, s.stock == Stock::stone ? 0xff343741 : 0xff193e35);
        a.circle(p[i], 12, 2.5f, ivory);
        a.disk(p[i], 8.4f, accent[i]);
        a.disk(p[i] + Point{-2.6f, -2.8f}, 2.45f, ivory, .75f);
    }
    a.clip({0, 0, width, height});
}
void footer(Accent& a, const Measure& m) {
    a.line({345, 850}, {1405, 848}, 1.8f, ice, .78f);
    char str[80]{};
    a.text("Area", 355, 896, 22, ice, Face::book, Align::left, .87f);
    std::snprintf(str, sizeof str, "%.2f", m.area / (48 * 48));
    a.text(str, 353, 933, 35, ivory, Face::hand);
    a.text("Perimeter", 552, 896, 22, ice, Face::book, Align::left, .87f);
    std::snprintf(str, sizeof str, "%.2f", m.perimeter / 48);
    a.text(str, 550, 933, 35, ivory, Face::hand);
    a.line({756, 880}, {755, 931}, 1.4f, ice, .58f);
    a.text("Interior angles", 801, 894, 22, ice, Face::book, Align::left, .87f);

    for (int i = 0; i < 3; ++i) {
        str[0] = char('A' + i);
        str[1] = ' ';
        degree(str + 2, sizeof(str) - 2, m.shown[i]);
        a.text(str, 798 + i * 155, 933, 28, accent[i], Face::hand);
        if (i < 2) {
            a.text("+", 916 + i * 155, 929, 28, ivory, Face::hand);
        }
    }
    a.text("= 180\xc2\xb0", 1252, 932, 35, ivory, Face::hand);
}
} // namespace
void View::paint(const State& model, int w, int h, Box b, const material_text::Measure& measure) {
    if (material.prepare(w, h, model.stock)) {
        b = {0, 0, width, height};
    }
    pixels.resize(material.field.size());
    const int l = std::clamp(int(b.x * w / width), 0, w), t = std::clamp(int(b.y * h / height), 0, h);
    const int r = std::clamp(int((b.x + b.w) * w / width), l, w),
              bottom = std::clamp(int((b.y + b.h) * h / height), t, h);
    for (int y = t; y < bottom; ++y) {
        std::copy_n(material.field.data() + y * w + l, r - l, pixels.data() + y * w + l);
    }
    if (model.empty) {
        for (std::vector<material_text::Label>& area : areas) {
            area.clear();
        }
        lettering.clear();
        return;
    }
    Accent a(pixels, measure, w, h);
    // Full redraws and partial redraws use identical half-open clips.
    // A subpixel line at a join must have exactly one owner.
    if (b.y < 106) {
        areas[0].clear();
        a.letter_into(&areas[0]);
        a.clip({0, 0, width, 106});
        layout(a, model);
    }
    if (b.x < 324 && b.y + b.h > 106) {
        areas[1].clear();
        a.letter_into(&areas[1]);
        a.clip({0, 106, 324, height - 106});
        layout(a, model);
    }
    if (b.y + b.h > 106 && b.x + b.w > 324) {
        const Measure m(model.current.pts);
        areas[2].clear();
        a.letter_into(&areas[2]);
        a.separate_labels(material.field);
        diagram(a, model, m);
        footer(a, m);
    }
    lettering.clear();
    for (const std::vector<material_text::Label>& area : areas) {
        lettering.insert(lettering.end(), area.begin(), area.end());
    }
}
} // namespace euclid
