// The scene's marks (rules, rings, waveforms, keys' symbols, glows) drawn
// at device pixels. Every call takes design units; the print maps them
// through the view and rasterises at the device's own pitch, so a mark is
// as sharp at 200% as at 100%. Text is not drawn here: it is lettering.
struct Print {
    Color* data = nullptr;
    nacre::Viewport view{};
    Color ink = 0;
    float strength = 1, pen = 1;
    const nacre::Changes* clip = nullptr;
    bool arrow = false;
    void dab(int px, int py, float a) {
        if (a <= 0 || unsigned(px) >= unsigned(view.width) || unsigned(py) >= unsigned(view.height)) {
            return;
        }
        if (clip || arrow) {
            const float x = view.design_x(px), y = view.design_y(py);
            const int ix = int(std::floor(x)), iy = int(std::floor(y));
            if (clip && !(*clip).touches({ix, iy, ix + 1, iy + 1})) {
                return;
            }
            if (arrow && (x < 693 || std::abs(y - 624) > (724 - x) * .55f)) {
                return;
            }
        }
        Color& dst = data[std::size_t(py) * std::size_t(view.width) + px];
        const unsigned t = unsigned(256 * sat(a * strength)), s = 256 - t;
        constexpr Color rb = 0x00ff00ff, g = 0x0000ff00;
        dst = 0xff000000 | ((((dst & rb) * s + (ink & rb) * t + 0x800080) >> 8) & rb) |
              ((((dst & g) * s + (ink & g) * t + 0x8000) >> 8) & g);
    }
};
namespace {
void color(Print* p, Color ink, float opacity = 1) {
    (*p).ink = ink;
    (*p).strength = opacity;
}
// A round-capped stroke from (x, y) to (u, v), w wide, in design units.
void line(Print* p, float x, float y, float u, float v, float w = 1.5f) {
    const nacre::Viewport& m = (*p).view;
    x = m.to_x(x);
    y = m.to_y(y);
    u = m.to_x(u);
    v = m.to_y(v);
    const float dx = u - x, dy = v - y, r = w * m.unit * .5f, inv = 1 / std::max(.0001f, dx * dx + dy * dy);
    for (int j = int(std::min(y, v) - r - 1); j <= std::max(y, v) + r; ++j) {
        for (int i = int(std::min(x, u) - r - 1); i <= std::max(x, u) + r; ++i) {
            const float a = i + .5f - x, b = j + .5f - y, t = sat((a * dx + b * dy) * inv);
            (*p).dab(i, j, r + .5f - std::sqrt(sq(a - t * dx) + sq(b - t * dy)));
        }
    }
}
void circle(Print* p, float x, float y, float r) { line(p, x, y, x, y, r * 2); }
void ring(Print* p, float x, float y, float r) {
    const nacre::Viewport& m = (*p).view;
    x = m.to_x(x);
    y = m.to_y(y);
    r *= m.unit;
    const float pen = (*p).pen * m.unit;
    for (int j = int(y - r - 2 * m.unit); j <= y + r + 2 * m.unit; ++j) {
        for (int i = int(x - r - 2 * m.unit); i <= x + r + 2 * m.unit; ++i) {
            (*p).dab(i, j, .5f + .5f * pen - std::abs(r - std::hypot(i + .5f - x, j + .5f - y)));
        }
    }
}
// A play-style triangle centred at (x, y), pointing right for w > 0.
void triangle(Print* p, float x, float y, float w) {
    const nacre::Viewport& m = (*p).view;
    x = m.to_x(x);
    y = m.to_y(y);
    const float r = std::abs(w) * m.unit;
    for (int j = int(y - r); j <= y + r; ++j) {
        for (int i = int(x - r); i <= x + r; ++i) {
            const float u = (i + .5f - x) * (w < 0 ? -1 : 1);
            (*p).dab(i, j, .5f + std::min(u + .45f * r, (.55f * r - u) * .57f - std::abs(j + .5f - y)));
        }
    }
}
// The design pixels [x, x + w) x [y, y + h), filled.
void rect(Print* p, int x, int y, int w, int h) {
    const nacre::Box d = (*p).view.device({x, y, x + w, y + h});
    for (int j = d.t; j < d.b; ++j) {
        for (int i = d.l; i < d.r; ++i) {
            (*p).dab(i, j, 1);
        }
    }
}
void glow(Print* p, float x, float y, float rx, float ry, Color c, float strength) {
    color(p, c, strength);
    const nacre::Viewport& m = (*p).view;
    x = m.to_x(x);
    y = m.to_y(y);
    rx *= m.unit;
    ry *= m.unit;
    for (int j = int(y - ry); j <= y + ry; ++j) {
        for (int i = int(x - rx); i <= x + rx; ++i) {
            (*p).dab(i, j, 1 - std::sqrt(sq((i + .5f - x) / rx) + sq((j + .5f - y) / ry)));
        }
    }
}
} // namespace
