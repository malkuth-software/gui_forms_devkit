#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>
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
    std::size_t scaled = 0, copied = 0;
};
class Sheet final {
    Field base, obstacle, pressure, z, trial, lap, light, coarse, memory, lustre, bump, normal, priorLight,
        priorTint;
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
    void shade_rails(std::span<float> shade, int y, int left, int right) const;
    void finish(std::span<const Color>, std::span<Color>, int y, int left, int right) const;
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
    void draw(std::span<const Color> paper, std::span<Color> pixels, Box region);
    bool valid() const;
};
} // namespace nacre
