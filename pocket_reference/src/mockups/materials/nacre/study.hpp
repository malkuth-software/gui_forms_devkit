#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>
#include <string>
#include <vector>
namespace marsh {
constexpr int W = 1536, H = 1024, S = 4, N = W / S + 1, M = H / S + 1;
using Field = std::vector<float>;
using Color = std::uint32_t;
struct Point {
    float x = 0, y = 0;
};
enum class Hit {
    paper,
    file,
    edit,
    listen,
    view,
    search,
    track,
    previous,
    play,
    next,
    loop,
    seek,
    gain,
    pan,
    normal,
    high,
    low,
    reset,
    apply
};
struct Mix {
    float gain = .68f, pan = .38f, high = .22f, low = .82f;
    bool normal = true;
};
constexpr float loopStart = 215.f / 1080, loopEnd = 424.f / 1080;
struct Controls {
    std::array<float, 2> meters{};
    std::string notice;
    float noticeTime = 0;
    bool zoom = false, second = true;
    std::array<bool, 6> matches{true, true, true, true, true, true};
    std::string search;

    bool playing = false, loop = false;
    float playhead = .32f;
    int track = 0;
    Mix mix{};
    std::array<Mix, 6> saved{};

    float flash = 0;
    bool themed = true;
    int hoverIndex = -1;
    int row(float y) const { return std::clamp(int((y - 169) / 138), 0, 5); }
    int slot(int index) const {
        if (!matches[index]) {
            return -1;
        }
        return static_cast<int>(std::count(matches.begin(), matches.begin() + index, true));
    }
    void activate(Hit command, int index);
    void tick(float dt);
};
struct Ink;
constexpr std::array<int, 6> lengths{24, 18, 28, 32, 26, 20};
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
} // namespace marsh
