#include "stock.hpp"
namespace nacre {
// A soft, almost horizontal stain. The concentration builds toward the
// text and falls off quickly just inside the divider. Each paper fibre
// retains its own luminance, even in the strongest part of the wash.
void wash(std::span<Color> paper, int cy, const Viewport& view) {
    const Box d = view.device({0, cy - 83, 388, std::min(cy + 83, H - 1) + 1});
    for (int py = d.t; py < d.b; ++py) {
        const float y = view.design_y(py);
        for (int px = d.l; px < d.r; ++px) {
            const float x = view.design_x(px);
            const float u = x / 388;
            const float strength =
                (.42f + .065f * bell((u - .76f) / .19f)) * smooth(u * 1.82f + .42f) * smooth((1 - u) * 11);
            const float center = float(cy) + 6 - 7 * u;
            const float width = 49 + 9 * std::sin(u * 3.14f);
            const float a = strength * (.71f + .48f * smooth((y - center + 46) / 68)) *
                            smooth((width + 27 - std::abs(y - center)) / 48);
            Color& v = paper[std::size_t(py) * std::size_t(view.width) + px];
            const int red = int(v >> 16 & 255) - int(68 * a);
            const int green = int(v >> 8 & 255) - int(12 * a);
            const int blue = int(v & 255) - int(27 * a);
            v = 0xff000000u | Color(red << 16 | green << 8 | blue);
        }
    }
}
void fibre(std::span<Color> grain, const Viewport& view) {
    // Screen-stationary fibre at device pitch. Correlate the finest grain
    // along the diagonal: each sample carries on its upper-right neighbour.
    std::vector<float> fibres(std::size_t(view.width) + 1, 0.f);
    for (int py = 0; py < view.height; ++py) {
        const float y = view.design_y(py);
        for (int px = 0; px < view.width; ++px) {
            const float x = view.design_x(px);
            const float v = noise01(px, py, 486) - .5f;
            fibres[px] = .61f * fibres[px + 1] + v;
            const float cloud = 2.2f * std::sin(.018f * x + .021f * y) + 2 * std::sin(.009f * x - .014f * y) +
                                1.6f * std::sin(.06f * x + .08f * y);
            const int a = std::clamp(int(233 + 6 * v + 4 * fibres[px] + .77f * cloud +
                                         3.4f * (.86f - .42f * x / W - .82f * y / H)),
                                     205, 247);
            const int hue = int(1 + 2.9f * std::sin(.006f * x + .001f * y) + 2 * std::sin(.009f * y));
            grain[std::size_t(py) * std::size_t(view.width) + px] =
                0xff000000u | Color((a + hue) << 16 | (a - 2) << 8 | (a + 1 - hue));
        }
    }
}
} // namespace nacre
