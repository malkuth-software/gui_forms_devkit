#pragma once
#include "board.hpp"
#include <string>
#include <string_view>
namespace slate {
constexpr Color ivory = 0xfff8f6e8, yellow = 0xffffd466, blue = 0xff88d6fa, pink = 0xffffa28b,
                mint = 0xffa5e6c0;
constexpr float pi = 3.14159265359f;
inline Point radial(float angle) { return {std::cos(angle), std::sin(angle)}; }
enum class Face { book, bold, hand, print };
enum class Align { left, center, right };
struct Mask {
    int w = 0, h = 0, base = 0;
    float advance = 0;
    std::vector<unsigned char> bytes;
};
struct Letters {
    Mask atlas[4][96];
    explicit Letters(const std::string& file);
    float measure(std::string_view text, float size, Face f) const;
};
struct Box {
    float x, y, w, h;
    bool contains(Point p) const { return p.x >= x && p.y >= y && p.x < x + w && p.y < y + h; }
};
class Accent {
    std::span<Color> px;
    std::span<const Color> paper;
    const Letters& type;
    int w, h;
    float sx, sy;
    int x0 = 0, y0 = 0, x1, y1;
    void draw_glyph(const Mask&, float, float, float, Color, float);
    void dab(int x, int y, Color c, float a);

  public:
    Accent(std::span<Color> pixels, const Letters& fonts, int widthPx, int heightPx);
    void clip(Box box);
    void separate_labels(std::span<const Color> ground);
    void line(Point start, Point end, float size, Color c, float opacity = 1, float dash = 0, float phase = 0);
    void circle(Point center, float radius, float size, Color c, float opacity = 1, float angle = 0,
                float span = 2 * pi, float dash = 0);
    void disk(Point center, float radius, Color c, float opacity = 1);
    void rect(Box box, float pen, Color c, float opacity = 1, float radius = 4);
    void wash(Box box, Color c, float opacity, float radius = 4);
    void text(std::string_view s, float x, float y, float size, Color c = ivory, Face face = Face::book,
              Align align = Align::left, float opacity = 1);
};
} // namespace slate
