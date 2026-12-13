#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>
#include <vector>

namespace slate {
using Color = std::uint32_t;
enum class Stock { school, stone };
constexpr int width = 1440, height = 960;
struct Point {
    float x = 0, y = 0;
};
inline Point operator+(Point a, Point b) { return {a.x + b.x, a.y + b.y}; }
inline Point operator-(Point a, Point b) { return {a.x - b.x, a.y - b.y}; }
inline Point operator*(Point a, float s) { return {a.x * s, a.y * s}; }
inline float sq(float x) { return x * x; }
inline float sat(float x) { return std::clamp(x, 0.f, 1.f); }
inline float ramp(float x) {
    x = sat(x);
    return x * x * (3 - 2 * x);
}
inline float dot(Point a, Point b) { return a.x * b.x + a.y * b.y; }
inline float dist(Point v) { return std::sqrt(dot(v, v)); }
inline float bell(float x) { return std::exp(-x * x); }
inline std::uint32_t mix(std::uint32_t v) {
    v ^= v >> 16;
    v *= 0x7feb352du;
    v ^= v >> 15;
    v *= 0x846ca68bu;
    return v ^ (v >> 16);
}
inline float noise(int x, int y, std::uint32_t seed = 41) {
    return float(mix(std::uint32_t(x) * 0x9e3779b1u + std::uint32_t(y) * 0x85ebca77u + seed) >> 8) * 0x1p-24f;
}
inline float soft(float x, float y, std::uint32_t seed = 41) {
    const int i = int(std::floor(x)), j = int(std::floor(y));
    const float u = ramp(x - i), v = ramp(y - j);
    const float a = noise(i, j, seed), b = noise(i + 1, j, seed), c = noise(i, j + 1, seed),
                d = noise(i + 1, j + 1, seed);
    return (a + (b - a) * u) * (1 - v) + (c + (d - c) * u) * v - .5f;
}
inline int channel(float v) { return std::clamp(int(v + .5f), 0, 255); }
inline Color rgb(float r, float g, float b) {
    return 0xff000000u | Color(channel(r) << 16 | channel(g) << 8 | channel(b));
}
struct Foundation {
    int w = 0, h = 0;
    Stock stock = Stock::school;
    unsigned bakes = 0;
    std::vector<Color> field;
    bool prepare(int w, int h, Stock type);
};
} // namespace slate
