#include "board.hpp"
#include <stdexcept>
namespace slate {
namespace {
// Intermediate component values, in display levels. The long variations
// are smooth enough for a coarse mesh. Only two scanlines survive at once.
struct Sample {
    float r, g, b, light;
};
Sample blend(Sample a, Sample b, float u) {
    return {a.r + (b.r - a.r) * u, a.g + (b.g - a.g) * u, a.b + (b.b - a.b) * u,
            a.light + (b.light - a.light) * u};
}
struct Sweep {
    float cx, cy, half, dy, bow, radius, strength;
};
constexpr Sweep passes[] = {{295, 212, 384, -.23f, -29, 82, 1},     {607, 209, 614, .06f, 64, 135, .75f},
                            {1105, 163, 399, -.12f, -36, 69, .67f}, {422, 474, 612, .23f, 107, 99, .53f},
                            {1053, 410, 552, -.27f, -77, 63, .77f}, {1330, 563, 442, .36f, -39, 110, .82f},
                            {334, 694, 478, -.47f, -30, 85, .87f},  {679, 726, 566, .22f, -95, 90, .69f},
                            {1022, 834, 490, -.32f, 74, 106, .62f}, {76, 812, 373, .39f, -79, 80, .73f},
                            {237, 897, 377, -.02f, 50, 84, .75f},   {545, 80, 641, -.15f, -116, 54, .54f},
                            {1424, 97, 343, .08f, -74, 87, .65f},   {1132, 953, 328, -.17f, 20, 48, .8f}};
// Broad changes in direction and local roughness spread one window reflection.
// The light has no individual sparkles with positions or lifetimes of their own.
Sample stock_at(float x, float y, bool stone) {
    const float u = x / width, v = y / height;
    const float broad = soft(x / 307, y / 274, 150);
    const float drift = soft(x / 119, y / 89, 71);
    const float mottle = soft(x / 51, y / 44, 88);
    const float wobble = soft((x + .44f * y) / 19, y / 15, 417);
    const float along = y + .158f * x + 3.7f * mottle + 12 * drift + 22 * broad;
    const float cleft = soft(x / 131, along / 24, 112) + .47f * soft(x / 57, along / 9, 914);
    const float rim = std::min({x, y, float(width) - x, float(height) - y});
    const float sweepX = x + 14 * drift;
    float wipe = 0;
    if (!stone) {
        for (const Sweep& s : passes) {
            const float a = (sweepX - s.cx) / s.half;
            if (std::abs(a) > 1) {
                continue;
            }
            const float d = y - s.cy - (x - s.cx) * s.dy - s.bow * a * a;
            const float t = d / s.radius;
            if (std::abs(t) > 1.3f) {
                continue;
            }
            const float strength = s.strength * ramp((1 - std::abs(a)) * 3.2f);
            wipe += strength * ramp((1.28f - std::abs(t)) * 1.4f) *
                    (.48f + soft(x / 172, d / 23, 119) * .57f + soft(x / 144, d / 8, 931) * .64f +
                     soft(x / 200, d / 3, 82) * .41f);
            wipe += strength * bell((std::abs(t) - .76f) * 25) * (.14f + .2f * mottle);
        }
    }
    const float mist = soft(x / 83, y / 8, 75) + .54f * soft(x / 41, y / 4, 18);
    const float tilt = u + .09f * v - .28f + .035f * drift + .013f * cleft;
    const float key = bell(tilt / .405f) * bell((v - .11f) / .59f);
    const float sky = bell((u - .80f) / .22f) * bell((v + .03f) / .62f);
    const float light = .17f + .7f * key + .34f * sky;
    const float shade = (1 - ramp(rim / 97)) * 4.7f + 4.5f * bell((y - 1) / 7) + 3 * bell((x - 1) / 9) +
                        4 * bell((height - y) / 14);
    const float diff = 7 * broad + 5 * drift + 3.5f * mottle + 2 * wobble;
    if (stone) {
        const float face = soft(x / 112 + along / 171, along / 63, 332) + .3f * cleft + .09f * wobble;
        const float plane =
            soft(x / 70 + .38f * v + drift, (y + .18f * x + 26 * mottle) / 54, 61) + .28f * wobble + face;
        const float strata = std::tanh(7 * plane) * 2.1f + 2.4f * bell((plane - .076f) / .054f) +
                             2.5f * soft(x / 8, along / 8, 33) + .86f * soft(x / 5, along / 4, 119);
        const float level = 30 + 1.23f * diff + 1.3f * cleft + strata + .67f * mist - shade +
                            light * (16 + 3 * cleft + 3 * plane);
        return {level + .9f * drift, level + 3.5f, level + 6.4f + 3 * broad, light * 1.12f};
    }
    const float veil = wipe * (14 + 9 * drift + 6 * mottle) + 3.2f * mist + diff + .6f * cleft +
                       light * (16 + 3 * wobble) - shade;
    return {10 + veil, 46 + .99f * veil + 4 * drift, 38 + .99f * veil + 3 * broad, light};
}
// Resolve very fine surface response at display pitch. Random slopes are
// correlated with adjacent samples. A narrow reflection rides on a much
// broader lobe. It is strongest where the same area light grazes the board.
void scan(std::span<Color> row, int j, std::span<const Sample> samples, float dx, float dy, bool stone) {
    float prior = 0;
    const float y = (j + .5f) * dy;
    // Reuse the two rows of random slopes along each scan. This reduces
    // the eight hashes per pixel in two interpolated fields to one per
    // lattice point per row of each field, independent of device density.
    constexpr int toothCols = 676, brushCols = 54;
    std::array<float, toothCols> toothRow{};
    std::array<std::array<float, brushCols>, 6> brushRows{};
    const float ty = y / 1.8f;
    const int lower = int(ty), origin = int(y / 1.26f);
    const float tyMix = ramp(ty - lower);
    for (int k = 0; k < toothCols; ++k) {
        toothRow[k] = noise(k, lower, 66) * (1 - tyMix) + noise(k, lower + 1, 66) * tyMix;
    }
    for (int k = 0; k < 6; ++k) {
        for (int m = 0; m < brushCols; ++m) {
            brushRows[k][m] = noise(m, origin + k, 110);
        }
    }

    for (int i = 0; i < int(row.size()); ++i) {
        const float x = (i + .5f) * dx;
        const float pos = x * .25f;
        const int k = int(pos);
        const Sample base = blend(samples[k], samples[k + 1], pos - k);
        const std::uint32_t a = mix(std::uint32_t(i) * 0x5bd1e995u + std::uint32_t(j) * 0x116e21b9u);
        const float f = float(a & 65535u) / 65536 - .5f;
        const float g = float(a >> 16) / 65536 - .5f;
        const float tx = x / 2.14f;
        const int ti = int(tx);
        const float tooth = toothRow[ti] + ramp(tx - ti) * (toothRow[ti + 1] - toothRow[ti]) - .5f;
        const float bx = x / 28, by = (y + .003f * x) / 1.26f;
        const int bi = int(bx), bj = int(by) - origin;
        const float m = ramp(bx - bi), n = ramp(by - int(by));
        const float b0 = brushRows[bj][bi] + m * (brushRows[bj][bi + 1] - brushRows[bj][bi]);
        const float b1 = brushRows[bj + 1][bi] + m * (brushRows[bj + 1][bi + 1] - brushRows[bj + 1][bi]);
        const float brush = b0 * (1 - n) + b1 * n - .5f;
        const float slope = .41f * f + .24f * g + .28f * prior + .55f * tooth;
        const float q = sat(.54f + slope);
        const float spec = base.light * (16 * q * q * q * q * q - 1.55f);
        const float grain =
            (stone ? 5.f : 5.5f) * f + 1.65f * prior + 4.f * tooth + (stone ? 1.3f : 3.1f) * brush;
        const float l = grain + spec;
        row[i] = rgb(base.r + l, base.g + l, base.b + l + .095f * spec);
        prior = g;
    }
}
} // namespace
// Short, almost tangential scratches carry the grazing light. Adjacent
// hairlines share the same arc, so the faintest remain part of a wipe.
static void wear(Foundation& f) {
    const bool stone = f.stock == Stock::stone;
    const float sx = float(f.w) / width, sy = float(f.h) / height;
    for (int path = 0; path < (stone ? 96 : 223); ++path) {
        const float px = noise(path, 30) * width, py = noise(path, 31) * height;
        const float size = 11 + sq(noise(path, 32)) * (stone ? 118 : 215);
        const float angle =
            path % 13 == 0 ? 1.55f + .1f * noise(path, 33) : (noise(path, 34) - .5f) * (stone ? .64f : 1.15f);
        const Point d{std::cos(angle), std::sin(angle)}, n{-d.y, d.x};
        const float bow = (noise(path, 35) - .5f) * size * (stone ? .015f : .20f);
        const float brightness = (stone ? 10 : 14) * sq(noise(path, 36)) * (path % 4 == 1 ? -.5f : 1);
        for (int k = 0; k < (path % 4 ? 1 : 6); ++k) {
            const float shift = k ? 2 + noise(k, path) * 13 : 0;
            const float amp = brightness * (k ? .39f : 1);
            const int steps = int(size * std::max(sx, sy)) + 1;
            for (int i = 0; i < steps; ++i) {
                const float u = float(i) / steps;
                const Point at = Point{px, py} + d * ((u - .5f) * size) +
                                 n * (bow * sq(u - .5f) + shift + .32f * soft(u * 11, k, path));
                const float a =
                    amp * (4 * u * (1 - u)) * (.52f + noise(i, path)) * (.7f + soft(u * 7, k, path));
                const float x = at.x * sx, y = at.y * sy;
                if (x < 0 || y < 0 || x >= f.w - 1 || y >= f.h - 1) {
                    continue;
                }
                for (int j = 0; j < 2; ++j) {
                    for (int l = 0; l < 2; ++l) {
                        const float b = (1 - std::abs(x - int(x) - l)) * (1 - std::abs(y - int(y) - j)) * a;
                        Color& c = f.field[(int(y) + j) * f.w + int(x) + l];
                        c = rgb((c >> 16 & 255) + b, (c >> 8 & 255) + b, (c & 255) + b);
                    }
                }
            }
        }
    }
}
bool Foundation::prepare(int w2, int h2, Stock type) {
    if (w == w2 && h == h2 && type == stock && !field.empty()) {
        return false;
    }
    if (w2 < 1 || h2 < 1 || w2 > 4096 || h2 > 3072) {
        throw std::invalid_argument("Board extent");
    }
    field.resize(std::size_t(w2) * h2);
    w = w2;
    h = h2;
    stock = type;
    const bool stone = type == Stock::stone;
    constexpr int cols = width / 4 + 1;
    std::array<Sample, cols> upper{}, lower{}, row{};
    int end = -1;
    const float dx = float(width) / w, dy = float(height) / h;
    for (int y = 0; y < h; ++y) {
        const float pos = (y + .5f) * dy * .25f;
        const int line = int(pos);
        if (line != end) {
            if (line == end + 1 && end >= 0) {
                upper = lower;
            } else {
                for (int i = 0; i < cols; ++i) {
                    upper[i] = stock_at(i * 4, line * 4, stone);
                }
            }
            for (int i = 0; i < cols; ++i) {
                lower[i] = stock_at(i * 4, (line + 1) * 4, stone);
            }
            end = line;
        }
        for (int i = 0; i < cols; ++i) {
            row[i] = blend(upper[i], lower[i], pos - line);
        }
        scan(std::span<Color>(field).subspan(y * w, w), y, row, dx, dy, stone);
    }
    wear(*this);
    ++bakes;
    return true;
}
} // namespace slate
