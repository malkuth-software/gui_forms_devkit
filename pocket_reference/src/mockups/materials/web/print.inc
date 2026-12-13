// The live browser compositor draws into the same BGRA arrays as the
// desktop. The ink masks are coverage only. Lighting and paper stay live.
struct Mask {
    int w = 0, h = 0, advance = 0, base = 0;
    std::vector<unsigned char> cov;
    void read(std::FILE* f) {
        int a[4]{};
        if (std::fread(a, sizeof a, 1, f) != 1 || a[0] < 1 || a[0] > 2048 || a[1] < 1 || a[1] > 512) {
            throw std::runtime_error("invalid proof");
        }
        w = a[0];
        h = a[1];
        advance = a[2];
        base = a[3];
        cov.resize(w * h);
        if (std::fread(cov.data(), 1, cov.size(), f) != cov.size()) {
            throw std::runtime_error("short proof");
        }
    }
};
struct Proof {
    Mask illustrations[6][4], glyph[2][15][96];
    explicit Proof(const std::filesystem::path& dir) {
        std::unique_ptr<std::FILE, decltype(&std::fclose)> file(std::fopen((dir / "plates.bin").c_str(), "rb"),
                                                                std::fclose);
        if (!file) {
            throw std::runtime_error("ink missing");
        }
        for (int i = 0; i < 6; ++i) {
            for (Mask& m : illustrations[i]) {
                m.read(file.get());
            }
        }
        for (int s = 0; s < 2; ++s) {
            for (int n = 19; n <= 33; ++n) {
                if (s && n != 22 && n != 25 && n != 28) {
                    continue;
                }
                for (Mask& m : glyph[s][n - 19]) {
                    m.read(file.get());
                }
            }
        }
    }
};
struct Print {
    Color* data;
    std::shared_ptr<Proof> proof;
    Color ink = 0;
    float strength = 1, pen = 1;
    const nacre::Changes* clip = nullptr;
    bool arrow = false;
    void dab(int x, int y, float a) {
        if (a <= 0 || unsigned(x) >= W || unsigned(y) >= H) {
            return;
        }
        if (clip && !(*clip).touches({x, y, x + 1, y + 1})) {
            return;
        }
        if (arrow && (x < 693 || std::abs(y - 624) > (724 - x) * .55f)) {
            return;
        }
        Color& dst = data[y * W + x];
        const unsigned t = unsigned(256 * sat(a * strength)), s = 256 - t;
        constexpr Color rb = 0x00ff00ff, g = 0x0000ff00;
        dst = 0xff000000 | ((((dst & rb) * s + (ink & rb) * t + 0x800080) >> 8) & rb) |
              ((((dst & g) * s + (ink & g) * t + 0x8000) >> 8) & g);
    }
    void stamp(const Mask& m, float x, float y) {
        const int left = int(std::round(x)) - 5, top = int(std::round(y)) - m.base;
        for (int j = 0; j < m.h; ++j) {
            for (int i = 0; i < m.w; ++i) {
                const unsigned a = m.cov[j * m.w + i];
                if (a) {
                    dab(left + i, top + j, a / 255.f);
                }
            }
        }
    }
};
Ink::Ink(const std::filesystem::path& dir) {
    const std::shared_ptr<Proof> proof = std::make_shared<Proof>(dir);
    for (int i = 0; i < 6; ++i) {
        art[i] = i;
    }
    page = new Print{paper.data(), proof};
    frame = new Print{pixels.data(), proof};
    nacre::fibre(grain);
}
Ink::~Ink() {
    delete page;
    delete frame;
}
void Ink::text(Print* p, const char* label, float x, float y, float size, int style, bool center, Color tint) {
    (*p).ink = tint;
    (*p).strength = 1;
    if (style == 3) {
        (*p).stamp((*(*p).proof).illustrations[cached][3], x, y);
        return;
    }
    const Mask* row = (*(*p).proof).glyph[style][int(size) - 19];
    for (int pass = center ? 0 : 1; pass < 2; ++pass) {
        for (const unsigned char* c = reinterpret_cast<const unsigned char*>(label); *c; ++c) {
            if (*c == 194) {
                continue;
            }
            const Mask& m = row[*c >= 32 && *c < 127 ? *c - 32 : 95];
            if (pass) {
                (*p).stamp(m, x, y);
            }
            x += float(m.advance) * (pass ? 1.f : -.5f) / 256;
        }
    }
}
namespace {
void color(Print* p, Color ink, float opacity = 1) {
    (*p).ink = ink;
    (*p).strength = opacity;
}
void line(Print* p, float x, float y, float u, float v, float w = 1.5f) {
    const float dx = u - x, dy = v - y, r = w * .5f, inv = 1 / std::max(.0001f, dx * dx + dy * dy);
    for (int j = int(std::min(y, v) - r - 1); j <= std::max(y, v) + r; ++j) {
        for (int i = int(std::min(x, u) - r - 1); i <= std::max(x, u) + r; ++i) {
            const float a = i + .5f - x, b = j + .5f - y, t = sat((a * dx + b * dy) * inv);
            (*p).dab(i, j, r + .5f - std::sqrt(sq(a - t * dx) + sq(b - t * dy)));
        }
    }
}
void circle(Print* p, float x, float y, float r) { line(p, x, y, x, y, r * 2); }
void ring(Print* p, float x, float y, float r) {
    for (int j = int(y - r - 2); j <= y + r + 2; ++j) {
        for (int i = int(x - r - 2); i <= x + r + 2; ++i) {
            (*p).dab(i, j, .5f + .5f * (*p).pen - std::abs(r - std::hypot(i + .5f - x, j + .5f - y)));
        }
    }
}
void triangle(Print* p, float x, float y, float w) {
    const float r = std::abs(w);
    for (int j = int(y - r); j <= y + r; ++j) {
        for (int i = int(x - r); i <= x + r; ++i) {
            const float u = (i + .5f - x) * (w < 0 ? -1 : 1);
            (*p).dab(i, j, .5f + std::min(u + .45f * r, (.55f * r - u) * .57f - std::abs(j + .5f - y)));
        }
    }
}
void rect(Print* p, int x, int y, int w, int h) {
    for (int j = y; j < y + h; ++j) {
        for (int i = x; i < x + w; ++i) {
            (*p).dab(i, j, 1);
        }
    }
}
void glow(Print* p, float x, float y, float rx, float ry, Color c, float strength) {
    color(p, c, strength);
    for (int j = int(y - ry); j <= y + ry; ++j) {
        for (int i = int(x - rx); i <= x + rx; ++i) {
            (*p).dab(i, j, 1 - std::sqrt(sq((i + .5f - x) / rx) + sq((j + .5f - y) / ry)));
        }
    }
}
void print_art(PlateCache&, Print* p, std::span<Color> pixels, int art, int x, int y, int width, int height,
               bool shell) {
    const Mask& m = (*(*p).proof).illustrations[art][shell ? 2 : width > 200 ? 1 : 0];
    if (width != m.w || height != m.h) {
        throw std::runtime_error("illustration size");
    }
    for (int j = 0; j < height; ++j) {
        for (int i = 0; i < width; ++i) {
            const float density = m.cov[j * width + i] * (shell ? 1.18f : 1.02f) / 255;
            const float ink = sat(density * (1 + .092f * std::sin(2.3f * i + 1.39f * j)));
            Color& v = pixels[(j + y) * W + x + i];
            v = 0xff000000u | (Color((v >> 16 & 255) * (1 - ink * (shell ? .97f : .91f))) << 16) |
                (Color((v >> 8 & 255) * (1 - ink * (shell ? .45f : .76f))) << 8) |
                Color((v & 255) * (1 - ink * (shell ? .48f : .63f)));
        }
    }
}
