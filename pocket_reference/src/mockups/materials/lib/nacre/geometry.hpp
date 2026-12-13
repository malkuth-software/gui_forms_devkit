#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>
#include <stxlib/drape.hpp>
#include <vector>

namespace nacre {
// Material space. The view maps these design units to device pixels at
// layout time. All panels address the same lattice across their boundaries.
constexpr int W = 1536, H = 1024, S = 4, N = W / S + 1, M = H / S + 1;
using Color = std::uint32_t;
using Field = std::vector<float>;
struct Point {
    float x = 0, y = 0;
};
struct Box {
    int l = 0, t = 0, r = 0, b = 0;
    bool empty() const { return l >= r || t >= b; }
    int area() const { return empty() ? 0 : (r - l) * (b - t); }
    Box crop(Box q) const { return {std::max(l, q.l), std::max(t, q.t), std::min(r, q.r), std::min(b, q.b)}; }
    bool overlaps(Box q) const { return !crop(q).empty(); }
    Box grow(int pad) const { return {l - pad, t - pad, r + pad, b + pad}; }
    Box unite(Box q) const {
        if (empty()) {
            return q;
        }
        if (q.empty()) {
            return *this;
        }
        return {std::min(l, q.l), std::min(t, q.t), std::max(r, q.r), std::max(b, q.b)};
    }
};
constexpr Box page{0, 0, W, H};
// The map from design units to a surface's device pixels. It is uniform,
// so the scene keeps its aspect on any window, and centred, so the paper
// runs on past the page on the longer axis. Design positions are in the
// page's pixel-index units (lattice node i sits at i * S); a device
// pixel's centre reads design position design_x(px), design_y(py). The
// identity map (the default) is the page itself at 1:1.
struct Viewport {
    int width = W, height = H;
    float unit = 1, ox = 0, oy = 0;
    static Viewport fit(int w, int h) {
        Viewport v{w, h};
        v.unit = std::min(float(w) / W, float(h) / H);
        v.ox = (float(w) - W * v.unit) * .5f;
        v.oy = (float(h) - H * v.unit) * .5f;
        return v;
    }
    float design_x(int px) const { return (float(px) + .5f - ox) / unit - .5f; }
    float design_y(int py) const { return (float(py) + .5f - oy) / unit - .5f; }
    // A continuous design coordinate (pixel centres at i + 0.5) as a
    // continuous device coordinate.
    float to_x(float x) const { return x * unit + ox; }
    float to_y(float y) const { return y * unit + oy; }
    // The device pixels whose design positions fall in the half-open
    // design box b. Adjacent boxes give adjacent device boxes: the same
    // edge maps to the same device column on both sides.
    Box device(Box b) const {
        const Box d{int(std::ceil(to_x(float(b.l) + .5f) - .5f)), int(std::ceil(to_y(float(b.t) + .5f) - .5f)),
                    int(std::ceil(to_x(float(b.r) + .5f) - .5f)), int(std::ceil(to_y(float(b.b) + .5f) - .5f))};
        return d.crop({0, 0, width, height});
    }
    bool same(const Viewport& v) const {
        return width == v.width && height == v.height && unit == v.unit && ox == v.ox && oy == v.oy;
    }
};
// A hash of a device pixel: screen-stationary noise in [0, 1).
inline float noise01(int x, int y, std::uint32_t seed) {
    std::uint32_t v = std::uint32_t(x) * 0x9e3779b1u + std::uint32_t(y) * 0x85ebca77u + seed;
    v ^= v >> 16;
    v *= 0x7feb352du;
    v ^= v >> 15;
    v *= 0x846ca68bu;
    v ^= v >> 16;
    return float(v >> 8) * 0x1p-24f;
}
inline Box extent(float x, float y, float w, float h) {
    return Box{int(x - w), int(y - h), int(x + w) + 1, int(y + h) + 1}.crop(page);
}
struct Changes {
    std::array<Box, 48> patches{};
    int count = 0;
    void add(Box p) {
        p = p.crop(page);
        if (p.empty()) {
            return;
        }
        for (int i = 0; i < count;) {
            if (p.overlaps(patches[i]) &&
                p.unite(patches[i]).area() <= int(1.25 * (p.area() + patches[i].area()))) {
                p = p.unite(patches[i]);
                patches[i] = patches[--count];
                i = 0;
            } else {
                ++i;
            }
        }
        if (count >= int(patches.size())) {
            count = 1;
            patches[0] = page;
            return;
        }
        patches[count++] = p;
    }
    bool touches(Box p) const {
        for (int i = 0; i < count; ++i) {
            if (p.overlaps(patches[i])) {
                return true;
            }
        }
        return false;
    }
    int area() const {
        int n = 0;
        for (int i = 0; i < count; ++i) {
            n += patches[i].area();
        }
        return n;
    }
};
enum class Finish { satin, ivory, pearl };
struct Style {
    float elevation = 0, tension = .3f;
    Finish finish = Finish::satin;
};
// One assembly belongs to one control. Adding a solid does not choose a
// finish. Its centre is in local design units; travel multiplies a live
// normalized value. A rail and its sliding cap are independent objects.
enum class Kind { mound, cap, rail, weight, stud, crease };
struct Solid {
    Kind kind{};
    Point at{}, radius{};
    float travel = 0, taper = 0, pinch = 0, lipOffset = 0, lipReach = 0;
    bool same_as(const Solid& s) const {
        return kind == s.kind && at.x == s.at.x && at.y == s.at.y && radius.x == s.radius.x &&
               radius.y == s.radius.y && travel == s.travel && taper == s.taper && pinch == s.pinch &&
               lipOffset == s.lipOffset && lipReach == s.lipReach;
    }
};
struct Pull {
    float lift = 0, leanX = 0, leanY = 0, press = 0;
};
struct Assembly {
    Point origin{}, at{}, reach{};
    float travel = 0;
    std::vector<Solid> objects{};
    Style style{};
    const char* styleClass = "nacre";
    Pull pull{};
    float fraction = 0;
    bool shown = true, selected = false;
    Point centre(Point local, float range = 0) const {
        return {origin.x + local.x + range * fraction, origin.y + local.y};
    }
    Point centre(const Solid& s) const { return centre(s.at, s.travel); }
    void add(Solid s) { objects.push_back(s); }
};
struct Fold {
    Point a, b;
    float lift, width;
};
struct Frame {
    float spine = 0, lip = 0, rim = 0, bank = 0;
    Point slot{}, divider{};
    std::span<const Fold> creases;
    float stiffness = .30f, pressure = .60f;
};
inline float sat(float x) { return std::clamp(x, 0.f, 1.f); }
inline float sq(float x) { return x * x; }
inline float smooth(float x) {
    float a = sat(x);
    return a * a * (3 - 2 * a);
}
inline float bell(float x) { return std::exp(-x * x); }
inline float random01(std::uint32_t& seed) {
    seed = seed * 1664525u + 1013904223u;
    return float(seed >> 8) * 0x1p-24f;
}
// One independent rest mesh for a popup. Grid samples are spaced two
// logical units apart. Both the menu and the form use the same material.
class MenuSheet final {
    int pitch = 0, rows = 0;
    std::vector<Point> slopes;

  public:
    void settle(float width, float height, bool side, std::uint32_t seed);
    Point normal_at(float x, float y) const;
};
float satin(float dx, float dy);
struct Pointer {
    Point position{-500, -500};
    bool inside = false, down = false;
};
struct Stats {
    int solved = 0, lit = 0, shaded = 0;
    std::size_t copied = 0;
};
class Sheet final {
    Field base, obstacle, pressure, z, trial, light, coarse, memory, lustre, bump, normal, priorLight,
        priorTint;
    // Scratch for the plate solver (stxlib::drape), kept across solves.
    stxlib::drape::Workspace drapeScratch;
    struct Crown {
        float rise = 1;
        Point tilt{};
        Point position{};
        float radius = 0;
        Finish finish{};
    };
    struct Rail {
        float x, y, length;
    };
    // Raised heights are retained in z. Store the signed travel to
    // the other contact surface only inside the footprint it affects.
    struct Stroke {
        Box grid{};
        Field travel;
    };
    std::vector<Stroke> strokes;
    void capture_strokes();
    std::vector<Crown> crowns;
    std::vector<Rail> rails;
    Frame geometry{};
    // A frame snapshot. A scene never keeps addresses of controls.
    std::vector<Assembly> objects;
    float push = 0;
    Point finger{};
    void prepare();
    void load(Box grid);
    void solve(Box grid, int steps);
    void illuminate(Box grid);
    float shade_rails(float x, float y) const;
    void finish(std::span<const Color> stock, std::span<Color> lit, float y, int left, int right,
                const Viewport& view) const;
    void relief(Box box);
    void caps();
    void repair(Box box, Changes& damage);

  public:
    Stats cost{};
    explicit Sheet();
    void reset(Frame, std::span<const Assembly>);
    bool step(std::span<const Assembly>, const Pointer&, int pressed, float dt, Changes& damage);
    bool pressable(int i) const {
        return i >= 0 && std::size_t(i) < strokes.size() && !strokes[i].travel.empty();
    }
    Pull state(int i) const { return objects.at(i).pull; }
    // Lights `region` (design units) into the device pixels it covers under
    // `view`. `paper` and `pixels` are view.width x view.height.
    void draw(std::span<const Color> paper, std::span<Color> pixels, const Viewport& view, Box region);
    // The page at 1:1 design pixels (the identity view).
    void draw(std::span<const Color> paper, std::span<Color> pixels, Box region) {
        draw(paper, pixels, Viewport{}, region);
    }
    bool valid() const;
};
} // namespace nacre
