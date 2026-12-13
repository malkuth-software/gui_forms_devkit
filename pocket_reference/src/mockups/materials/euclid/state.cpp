#include "euclid.hpp"
namespace euclid {
namespace {
float cross(Point a, Point b) { return a.x * b.y - a.y * b.x; }
Vertices triangle(int index) {
    constexpr int presets[4][3] = {{252, 146, 26}, {270, 144, 36}, {244, 154, 334}, {270, 150, 30}};
    Vertices v{};
    for (int i = 0; i < 3; ++i) {
        v[i] = Point{873, 478} + radial(presets[index][i] * pi / 180) * 322.f;
    }
    if (index == rightAngle) {
        v[0] = {625, 245};
        v[1] = {625, 705};
        v[2] = {1121, 705};
    }
    return v;
}
bool valid(const Vertices& p) {
    for (int i = 0; i < 3; ++i) {
        if (dist(p[i] - p[(i + 1) % 3]) < 88) {
            return false;
        }
    }
    return std::abs(cross(p[1] - p[0], p[2] - p[0])) > 38000;
}
} // namespace
Measure::Measure(const Vertices& p) {
    const Point u = p[1] - p[0], v = p[2] - p[0];
    const float d = 2 * cross(u, v);
    area = .25f * std::abs(d);
    center = p[0] + Point{(dot(u, u) * v.y - dot(v, v) * u.y) / d, (u.x * dot(v, v) - v.x * dot(u, u)) / d};
    radius = dist(p[0] - center);
    perimeter = 0;
    for (int i = 0; i < 3; ++i) {
        const Point a = p[(i + 1) % 3] - p[i], b = p[(i + 2) % 3] - p[i];
        side[i] = dist(a - b);
        angle[i] = std::atan2(std::abs(cross(a, b)), dot(a, b));
        perimeter += side[i];
    }
    // Allocate the last tenths by fractional remainder. Each angle label
    // stays within one tenth of the measured angle, and the sum is exact.
    std::array<float, 3> fraction{};
    int remaining = 1800;
    for (int i = 0; i < 3; ++i) {
        const float tenths = angle[i] * (1800 / pi);
        shown[i] = int(std::floor(tenths));
        remaining -= shown[i];
        fraction[i] = tenths - shown[i];
    }
    while (remaining > 0) {
        const int i = int(std::max_element(fraction.begin(), fraction.end()) - fraction.begin());
        ++shown[i];
        fraction[i] = -1;
        --remaining;
    }
    incenter = (p[0] * side[0] + p[1] * side[1] + p[2] * side[2]) * (1 / perimeter);
    inradius = 2 * area / perimeter;
}
State::State() { current.pts = triangle(0); }
bool State::checked(int id) const {
    if (id >= circum && id <= grid) {
        return current.show[id - circum];
    }
    if (id == school || id == stone) {
        return (id == stone) == (stock == Stock::stone);
    }
    return id == current.shape;
}
Box State::bounds(int id) const {
    if (id >= vertexA) {
        const Point p = current.pts[id - vertexA];
        return {p.x - 27, p.y - 27, 54, 54};
    }
    return keys[id].box;
}
void State::remember(const Drawing& d) {
    if (history.size() >= 96) {
        history.erase(history.begin());
    }
    history.push_back(d);
}
void State::action(int id) {
    if (id == bare) {
        empty = !empty;
        hover = -1;
        pressed = -1;
        return;
    }
    if (id == stone || id == school) {
        stock = id == stone ? Stock::stone : Stock::school;
        return;
    }
    if (id == undo) {
        if (!history.empty()) {
            current = history.back();
            history.pop_back();
        }
        return;
    }
    if (id < 0 || id >= vertexA) {
        return;
    }
    remember(current);
    if (id == reset) {
        current = Drawing{};
        current.pts = triangle(0);
    } else if (id <= equilateral) {
        current.pts = triangle(id);
        current.shape = id;
    } else if (id >= circum && id <= grid) {
        current.show[id - circum] = !current.show[id - circum];
    }
}
int State::pick(Point p) const {
    if (empty) {
        return bare;
    }
    for (int i = 0; i < count; ++i) {
        if (bounds(i).contains(p)) {
            return i;
        }
    }
    return -1;
}
void State::begin(int id, Point p) {
    if (id < vertexA || id >= count) {
        return;
    }
    initial = current;
    drag = id - vertexA;
    offset = current.pts[drag] - p;
}
bool State::nudge(int index, Point delta) {
    if (index < 0 || index >= 3) {
        return false;
    }
    Vertices v = current.pts;
    v[index] = v[index] + delta;
    v[index].x = std::clamp(v[index].x, 390.f, 1374.f);
    v[index].y = std::clamp(v[index].y, 159.f, 784.f);
    if (!valid(v) || dist(v[index] - current.pts[index]) < .01f) {
        return false;
    }
    current.pts = v;
    current.shape = -1;
    return true;
}
bool State::move(Point p) {
    if (drag < 0) {
        return false;
    }
    return nudge(drag, p + offset - current.pts[drag]);
}
void State::end() {
    if (drag >= 0 && dist(current.pts[drag] - initial.pts[drag]) > .01f) {
        remember(initial);
    } else if (drag >= 0) {
        current = initial;
    }
    drag = -1;
}
} // namespace euclid
