#include "stock.hpp"
namespace nacre {
// A soft, almost horizontal stain. The concentration builds toward the
// text and falls off quickly just inside the divider. Each paper fibre
// retains its own luminance, even in the strongest part of the wash.
void wash(std::span<Color> paper, int cy) {
    for (int x = 0; x < 388; ++x) {
        float u = float(x) / 388;
        float strength =
            (.42f + .065f * bell((u - .76f) / .19f)) * smooth(u * 1.82f + .42f) * smooth((1 - u) * 11);
        float center = cy + 6 - 7 * u;
        float width = 49 + 9 * std::sin(u * 3.14f);
        for (int y = cy - 83; y <= std::min(cy + 83, H - 1); ++y) {
            float a = strength * (.71f + .48f * smooth((y - center + 46) / 68)) *
                      smooth((width + 27 - std::abs(y - center)) / 48);
            Color v = paper[y * W + x];
            int red = int(v >> 16 & 255) - int(68 * a);
            int green = int(v >> 8 & 255) - int(12 * a);
            int blue = int(v & 255) - int(27 * a);
            paper[y * W + x] = 0xff000000u | Color(red << 16 | green << 8 | blue);
        }
    }
}
void fibre(std::span<Color> grain) {
    // Screen-stationary fibre. Correlate the finest grain along the diagonal.
    std::uint32_t seed = 486;
    std::array<float, W + 1> fibres{};
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            float v = random01(seed) - .5f;
            fibres[x] = .61f * fibres[x + 1] + v;
            float cloud = 2.2f * std::sin(.018f * x + .021f * y) + 2 * std::sin(.009f * x - .014f * y) +
                          1.6f * std::sin(.06f * x + .08f * y);
            int a = std::clamp(int(233 + 6 * v + 4 * fibres[x] + .77f * cloud +
                                   3.4f * (.86f - .42f * float(x) / W - .82f * float(y) / H)),
                               205, 247);
            int hue = int(1 + 2.9 * std::sin(.006f * x + .001f * y) + 2 * std::sin(.009f * y));
            grain[y * W + x] = 0xff000000u | Color((a + hue) << 16 | (a - 2) << 8 | (a + 1 - hue));
        }
    }
}
} // namespace nacre
