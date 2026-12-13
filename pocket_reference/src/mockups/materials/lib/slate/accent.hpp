#pragma once
#include "board.hpp"
#include <lettering/lettering.hpp>
#include <string>
#include <string_view>
namespace slate {
constexpr Color ivory = 0xfff8f6e8, yellow = 0xffffd466, blue = 0xff88d6fa, pink = 0xffffa28b,
                mint = 0xffa5e6c0;
constexpr float pi = 3.14159265359f;
inline Point radial(float angle) { return {std::cos(angle), std::sin(angle)}; }
enum class Face { book, bold, hand, print };
enum class Align { left, center, right };
struct Box {
    float x, y, w, h;
    bool contains(Point p) const { return p.x >= x && p.y >= y && p.x < x + w && p.y < y + h; }
};
// The chalk overlay: lines, circles, disks and washes drawn into the
// board's device pixels. Lettering is not drawn here: text() records a
// GUI.Forms label for the scene's Lettering control and, when the board is
// given, breaks the construction under it so the label reads.
class Accent {
    std::span<Color> px;
    std::span<const Color> paper;
    const material_text::Measure& type;
    std::vector<material_text::Label>* labels;
    int w, h;
    float sx, sy;
    int x0 = 0, y0 = 0, x1, y1;
    Box area{0, 0, float(width), float(height)};
    void dab(int x, int y, Color c, float a);

  public:
    Accent(std::span<Color> pixels, const material_text::Measure& fonts, int widthPx, int heightPx);
    void clip(Box box);
    // Where text() records its labels: those whose baseline starts inside
    // the clip. Null records none.
    void letter_into(std::vector<material_text::Label>* sink) { labels = sink; }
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
