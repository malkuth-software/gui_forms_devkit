#pragma once
#include "slate/accent.hpp"
namespace euclid {
using namespace slate;
enum Item {
    scalene,
    isosceles,
    rightAngle,
    equilateral,
    undo,
    reset,
    circum,
    bisectors,
    incircle,
    medians,
    altitudes,
    lengths,
    angles,
    grid,
    school,
    stone,
    bare,
    vertexA,
    vertexB,
    vertexC,
    count
};
struct Key {
    const char* id;
    const char* title;
    Box box;
};
inline constexpr Key keys[] = {{"shape.scalene", "Scalene", {332, 22, 168, 62}},
                               {"shape.isosceles", "Isosceles", {516, 22, 161, 62}},
                               {"shape.right", "Right", {701, 22, 137, 62}},
                               {"shape.equilateral", "Equilateral", {865, 22, 184, 62}},
                               {"edit.undo", "Undo", {1127, 22, 130, 62}},
                               {"edit.reset", "Reset", {1274, 22, 132, 62}},
                               {"layer.circum", "Circumcircle", {32, 200, 268, 53}},
                               {"layer.bisectors", "Side bisectors", {32, 258, 268, 53}},
                               {"layer.incircle", "Incircle", {32, 316, 268, 53}},
                               {"layer.medians", "Medians", {32, 374, 268, 53}},
                               {"layer.altitudes", "Altitudes", {32, 432, 268, 53}},
                               {"layer.lengths", "Side lengths", {32, 560, 268, 53}},
                               {"layer.angles", "Angles", {32, 618, 268, 53}},
                               {"layer.grid", "Grid", {32, 676, 268, 53}},
                               {"board.green", "Green", {34, 797, 120, 55}},
                               {"board.slate", "Slate", {166, 797, 120, 55}},
                               {"board.bare", "Bare board", {34, 876, 252, 54}},
                               {"vertex.a", "Vertex A", {}},
                               {"vertex.b", "Vertex B", {}},
                               {"vertex.c", "Vertex C", {}}};
static_assert(std::size(keys) == count);
using Vertices = std::array<Point, 3>;
struct Drawing {
    Vertices pts{};
    int shape = 0;
    std::array<bool, 8> show{true, true, false, false, false, true, true, false};
};
struct Measure {
    Point center, incenter;
    float perimeter, area, radius, inradius;
    std::array<float, 3> side{}, angle{};
    std::array<int, 3> shown{};
    explicit Measure(const Vertices&);
};
struct State {
    Drawing current{};
    std::vector<Drawing> history;
    Stock stock = Stock::school;
    bool empty = false;
    int hover = -1, pressed = -1, drag = -1;
    Point offset{};
    Drawing initial{};
    State();
    bool checked(int id) const;
    Box bounds(int id) const;
    void action(int id);
    int pick(Point p) const;
    void begin(int id, Point p);
    bool move(Point p);
    void end();
    void remember(const Drawing& d);
    bool nudge(int index, Point delta);
};
// The board at device pixels and the desk's lettering. Each of the three
// areas (header, panel, construction) keeps its own labels, so a partial
// repaint letters only the area it draws again.
struct View {
    Foundation material;
    std::vector<Color> pixels;
    std::array<std::vector<material_text::Label>, 3> areas;
    std::vector<material_text::Label> lettering;
    void paint(const State& model, int w, int h, Box b, const material_text::Measure& measure);
};
} // namespace euclid
