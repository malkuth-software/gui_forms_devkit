#include "geometry.hpp"
#include <stdexcept>
#include <stxlib/conv.hpp>
#include <stxlib/drape.hpp>
namespace nacre {
namespace {
// C2 compact support. The falloff starts before the pointer enters the
// widget. It reaches zero with both derivatives zero, independent of hit testing.
float proximity(float dx, float dy) {
    const float q = std::max(0.f, 1.f - dx * dx - dy * dy);
    return q * q * q;
}
float ease(float current, float target, float blend, float& residual) {
    const float candidate = current + (target - current) * blend;
    const float next = std::abs(candidate - target) <= .0003f ? target : candidate;
    residual = std::max(residual, std::abs(next - target));
    return next;
}
} // namespace
namespace {
constexpr int cells = N * M;
constexpr int stride = N + 4;
constexpr int halo = stride * (M + 4);
// Add one soft pressure pad. Its C2 rim gives the force compact support.
// All kernels reuse the same screen-space grid in units of four pixels.
void stamp(Field& dst, const float cx, const float cy, const float rx, const float ry, const float height) {
    int lo = std::max(0, int((cx - rx) / S)), hi = std::min(N - 1, int((cx + rx) / S));
    int bottom = std::min(M - 1, int((cy + ry) / S));
    float ix = 1 / rx, iy = 1 / ry;
    for (int j = std::max(0, int((cy - ry) / S)); j <= bottom; ++j) {
        float a = 1 - sq((j * S - cy) * iy);
        for (int i = lo; i <= hi; ++i) {
            float t = std::max(0.f, a - sq((i * S - cx) * ix));
            dst[j * N + i] += height * t * t * t;
        }
    }
}
float pill(float x, float y, float rx, float ry) { return smooth((1 - sq(x / rx) - sq(y / ry)) * 1.35f); }
// Fold distance is signed. A small rounded apex gives way to a wider
// shoulder on one side and a return valley on the other. Changing the
// envelope along a crease changes its strength without walking its axis.
float fold_section(const float d, const float width) {
    float t = d / width;
    float radius = std::sqrt(t * t + .009f) - .09487f;
    float shoulder = std::exp(-radius * (t < 0 ? .74f : 1.17f));
    return shoulder - .15f * bell((t - 1.36f) / .86f) + .12f * bell((t + .42f) / .38f);
}
void emboss(Field& field, const Fold& f, int cols = N, int rows = M) {
    float dx = f.b.x - f.a.x, dy = f.b.y - f.a.y;
    float len = std::hypot(dx, dy);
    dx /= len;
    dy /= len;
    int l = std::max(1, int((std::min(f.a.x, f.b.x) - 6 * f.width) / S));
    int r = std::min(cols - 2, int((std::max(f.a.x, f.b.x) + 6 * f.width) / S));
    int t = std::max(1, int((std::min(f.a.y, f.b.y) - 6 * f.width) / S));
    int b = std::min(rows - 2, int((std::max(f.a.y, f.b.y) + 6 * f.width) / S));
    for (int j = t; j <= b; ++j) {
        for (int i = l; i <= r; ++i) {
            float u = i * S - f.a.x, v = j * S - f.a.y;
            float s = (u * dx + v * dy) / len;
            float fade = smooth(4 * s) * smooth(1.62f * (1 - s));
            float w = f.width * (1.30f - .82f * sat(s));
            field[j * cols + i] +=
                f.lift * .81f * fade *
                fold_section(v * dx - u * dy + f.width * .58f * s * (1 - s) * (1 + 3 * s), w);
        }
    }
}
// The paper as a plate (stxlib::drape): its stiffness sets the bending and the tension, and the
// spring to the load is fixed. Their bound L = k + tension/2 + b/4 gives the solver's step and
// momentum; at the studio's stiffness 0.30, L = 1.1965 and sqrt(L/k) = 11, about 11 sweeps per
// factor e of error.
stxlib::drape::Plate paper_plate(float stiffness) {
    const float b = 1 + 30 * stiffness * stiffness, tension = .37f + 1.7f * stiffness * stiffness;
    return {b, tension, .010f};
}
// Relaxes the sheet z (with its lookahead `trial`) on the box g against the obstacle and load, the
// ring around the box held. The box may reach past the lattice: it is clipped here, and the
// solver clips it again to the interior.
void relax_paper(Box g, int steps, float stiffness, const Field& obstacle, const Field& load, Field& z,
                 Field& trial, int cols, int rows, stxlib::drape::Workspace& scratch) {
    const Box nodes = g.crop({0, 0, cols, rows});
    if (nodes.empty() || steps <= 0) {
        return;
    }
    namespace dr = stxlib::drape;
    const dr::Lattice lattice{stxlib::usize(cols), stxlib::usize(rows)};
    const dr::Box box{stxlib::usize(nodes.l), stxlib::usize(nodes.t), stxlib::usize(nodes.r),
                      stxlib::usize(nodes.b)};
    const dr::Ground ground{stxlib::View<float>(obstacle.data(), obstacle.size()),
                            stxlib::View<float>(load.data(), load.size())};
    const dr::Sheet sheet{stxlib::MutableView<float>(z.data(), z.size()),
                          stxlib::MutableView<float>(trial.data(), trial.size())};
    if (!dr::relax(lattice, box, stxlib::usize(steps), paper_plate(stiffness), ground, sheet, scratch).succeeded()) {
        throw std::runtime_error("paper drape");
    }
}
} // namespace
Sheet::Sheet()
    : base(cells), obstacle(cells), pressure(cells), z(cells), trial(cells), light(halo),
      coarse(cells), memory(cells), lustre(halo), bump(cells), normal(cells), priorLight(halo),
      priorTint(halo) {}
namespace {
namespace cv = stxlib::conv;
constexpr int bendU = 21, bendV = 15;
cv::LineField compiled_line(const std::vector<double>& samples, int nodes, int lanes) {
    stxlib::OperationResult<cv::LineField> made =
        cv::LineField::make(stxlib::usize(nodes), stxlib::usize(lanes), cv::FieldOptions{});
    if (!made.succeeded()) {
        throw std::runtime_error("paper grid");
    }
    cv::LineField line = static_cast<stxlib::OperationResult<cv::LineField>&&>(made).take_value();
    cv::LineSamples input{};
    input.values = stxlib::View<double>(samples.data(), samples.size());
    input.nodes = stxlib::usize(nodes);
    input.lanes = stxlib::usize(lanes);
    input.node_stride = stxlib::usize(lanes);
    if (!line.compile(input).succeeded()) {
        throw std::runtime_error("paper grid");
    }
    return line;
}
void read_line(const cv::LineField& line, const std::vector<double>& positions, std::vector<double>& out,
               int lanes) {
    out.assign(positions.size() * std::size_t(lanes), 0.0);
    cv::MutableLineSamples target{};
    target.values = stxlib::MutableView<double>(out.data(), out.size());
    target.nodes = positions.size();
    target.lanes = stxlib::usize(lanes);
    target.node_stride = stxlib::usize(lanes);
    if (!cv::transfer_points(line, stxlib::View<double>(positions.data(), positions.size()), target)
             .succeeded()) {
        throw std::runtime_error("paper sample");
    }
}
// The paper's shallow bend: STXlib's CONV through a 21 x 15 lattice of
// random heights in [-1, 1], read at every sheet node. The field is the
// separated form, rows first and then columns, each a CONV line: one line
// field over the 15 rows, read at the sheet's 385 columns, then one line
// field per block of at most 64 columns, read at the sheet's 257 rows.
void paper_bend(Field& out) {
    std::uint32_t seed = 781;
    std::vector<double> rows(std::size_t(bendU) * bendV);
    for (int v = 0; v < bendV; ++v) {
        for (int u = 0; u < bendU; ++u) {
            rows[std::size_t(u) * bendV + v] = random01(seed) * 2 - 1;
        }
    }
    std::vector<double> across(N), down(M);
    for (int i = 0; i < N; ++i) {
        across[i] = double(i) * (bendU - 1) / (N - 1);
    }
    for (int j = 0; j < M; ++j) {
        down[j] = double(j) * (bendV - 1) / (M - 1);
    }
    std::vector<double> columns;
    read_line(compiled_line(rows, bendU, bendV), across, columns, bendV);
    constexpr int block = int(cv::max_line_lanes);
    std::vector<double> samples, values;
    for (int first = 0; first < N; first += block) {
        const int lanes = std::min(block, N - first);
        samples.assign(std::size_t(bendV) * lanes, 0.0);
        for (int v = 0; v < bendV; ++v) {
            for (int c = 0; c < lanes; ++c) {
                samples[std::size_t(v) * lanes + c] = columns[std::size_t(first + c) * bendV + v];
            }
        }
        read_line(compiled_line(samples, bendV, lanes), down, values, lanes);
        for (int j = 0; j < M; ++j) {
            for (int c = 0; c < lanes; ++c) {
                out[j * N + first + c] = float(values[std::size_t(j) * lanes + c]);
            }
        }
    }
}
} // namespace
void Sheet::prepare() {
    // CONV adds very shallow irregularities to the flats only.
    Field bend(cells);
    paper_bend(bend);
    // A line of underlying objects deflects the lip in proportion to
    // the width and height of each support. The free ends stay straight.
    std::array<float, N> turn{};
    for (int i = 0; i < N; ++i) {
        float x = i * S;
        turn[i] = 0;
        for (const Assembly& a : objects) {
            for (const Solid& s : a.objects) {
                if (s.lipReach > 0) {
                    turn[i] += s.lipOffset * bell((x - a.centre(s).x) / s.lipReach);
                }
            }
        }
        turn[i] -= 3.7f * bell((x - geometry.spine - 84) / 109);
    }
    for (int j = 0; j < M; ++j) {
        for (int i = 0; i < N; ++i) {
            float a = bend[j * N + i], x = float(i * S), y = float(j * S);
            coarse[j * N + i] = .6f * a;
            const float vAmp = smooth((y - 32) / 85) * smooth((1020 - y) / 191);
            const float hAmp = smooth((x - 363) / 95) * (.26f + .74f * smooth((1520 - x) / 700));
            const float rimAmp = smooth(x / 54) * smooth((1195 - x) / 510);
            const float wv = 17 + 6 * bell((y - 287) / 142) + 4 * bell((y - 813) / 123);
            const float wh = 14 + 7 * bell((x - 1056) / 253);
            const float spine =
                fold_section(x - geometry.spine, wv) * vAmp * (6.35f + .8f * bell((y - 140) / 50));
            const float lip =
                fold_section(y - geometry.lip - turn[i], wh) * hAmp * (3.28f + .65f * bell((x - 525) / 74));
            const float rim = fold_section(y - geometry.rim, 12) * rimAmp * 2.65f;
            // Large angled creases have much longer wavelengths than the
            // contact patches. Compress their spacing along the library edge.
            const float bank = smooth((geometry.bank - x) / 99);
            const float u = x + .21f * y + 22 * std::sin(.010f * y) + 6 * a;
            const float vFold = std::sin(u * .053f) + .44f * std::sin(u * .092f - .006f * y);
            const float swell = .82f * std::sin(.014f * x + .024f * y + 1.2f * a) +
                                .38f * std::sin(.033f * x - .012f * y + .9f * a);
            const float wrinkles = swell + bank * (.54f + .35f * std::sin(.013f * y)) * vFold;
            memory[j * N + i] = spine + lip + rim + wrinkles;
            float support = 0;
            support += 2.8f * bell((x - geometry.divider.x) / 6) * bell((y - geometry.divider.y) / 33);
            for (const Rail& railSpec : rails) {
                const float yy = railSpec.y;
                const float ends =
                    smooth((x - railSpec.x) / 75) * smooth((railSpec.x + railSpec.length - x) / 85);
                const float rail = y - yy;
                memory[j * N + i] += ends * (2.85f * fold_section(rail, 5.4f) + .9f * bell((rail + 3) / 12));
                support += ends * 3.95f * bell(rail / 5.8f);
            }
            // Peaks are hard. Between peaks the sheet has free travel below zero.
            base[j * N + i] = support - 10 * (1 - smooth(support * 1.8f));
        }
    }
    for (const Fold& f : geometry.creases) {
        emboss(memory, f);
    }
    // 30 fixed crease paths, 9 loads per path, each on the valley side.
    // Project the loads once, in paper coordinates. No pointer input can
    // translate them. Taper both radius and depth at the tips.
    for (const Fold& f : geometry.creases) {
        float dx = f.b.x - f.a.x, dy = f.b.y - f.a.y;
        float len = std::hypot(dx, dy);
        for (int k = 1; k <= 9; ++k) {
            float s = k * .1f, u = smooth(s * 4) * smooth((1 - s) * 2);
            float n = f.width * (1.35f + .78f * (1 - s)) * (f.lift > 0 ? 1 : -1);
            float size = std::max(15.f, len * .20f) * (1.26f - .36f * s);
            stamp(coarse, f.a.x + s * dx - n * dy / len, f.a.y + s * dy + n * dx / len, size, size,
                  -.53f * std::abs(f.lift) * u * geometry.pressure);
        }
    }
    stamp(coarse, geometry.slot.x, geometry.slot.y - 1, 277, 49, -5.4f);
    // The upper lip and lower return follow the slot's rounded ends.
    for (int j = 18; j < 47; ++j) {
        for (int i = 3; i < 95; ++i) {
            const float d =
                std::hypot(std::max(0.f, std::abs(i * S - geometry.slot.x) - 132), j * S - geometry.slot.y);
            memory[j * N + i] -= 1.65f * smooth((30 - d) / 13);
        }
    }
    // Store z as a displacement from the already creased sheet. Its
    // bending term therefore penalizes departure from the rest curvature.
    // The hard contacts remain in absolute height until load().
    for (int j = 0; j < M; ++j) {
        for (int i = 0; i < N; ++i) {
            memory[j * N + i] *=
                smooth(float(std::min(i, N - 1 - i)) / 6) * smooth(float(std::min(j, M - 1 - j)) / 6);
        }
    }
}
// Build the obstacle and prescribed load only over the working rectangle.
// The fixed grid bordering the update contains the solution from the previous
// layout. The ring around a moved cap is included in this working set.
static constexpr Box grid{0, 0, N, M};
static Box nodes(Box b) { return Box{b.l / S, b.t / S, b.r / S + 1, b.b / S + 1}.crop(grid); }
void Sheet::load(Box g) {
    for (int j = g.t; j < g.b; ++j) {
        const int k = j * N + g.l;
        std::copy_n(base.data() + k, g.r - g.l, obstacle.data() + k);
        std::copy_n(coarse.data() + k, g.r - g.l, pressure.data() + k);
    }
    for (const Assembly& a : objects) {
        if (a.shown) {
            for (const Solid& s : a.objects) {
                const Point c = a.centre(s);
                const float elevation = a.style.elevation;
                if (s.kind == Kind::stud) {
                    const Box q = nodes(extent(c.x, c.y, s.radius.x, s.radius.y)).crop(g);
                    for (int j = q.t; j < q.b; ++j) {
                        for (int i = q.l; i < q.r; ++i) {
                            float v = elevation * pill(i * S - c.x, j * S - c.y, s.radius.x, s.radius.y);
                            obstacle[j * N + i] =
                                std::max(obstacle[j * N + i], v - 10 * (1 - smooth(v * 1.8f)));
                        }
                    }
                } else if (s.kind == Kind::cap) {
                    const float radius = s.radius.x;
                    const Box q = nodes(extent(c.x, c.y, radius * 1.5f, radius * 1.5f)).crop(g);
                    for (int j = q.t; j < q.b; ++j) {
                        for (int i = q.l; i < q.r; ++i) {
                            const float d = std::hypot(i * S - c.x, j * S - c.y) / radius;
                            const float cap = elevation * sq(sat(1 - .59f * d * d));
                            obstacle[j * N + i] =
                                std::max(obstacle[j * N + i], cap - 10 * smooth((d - 1.05f) / .34f));
                        }
                    }
                } else if (s.kind == Kind::mound) {
                    const Box q = nodes(extent(c.x, c.y, s.radius.x * 1.5f, s.radius.y * 1.75f)).crop(g);
                    for (int j = q.t; j < q.b; ++j) {
                        for (int i = q.l; i < q.r; ++i) {
                            float x = (i * S - c.x) / s.radius.x, y = (j * S - c.y) / s.radius.y;
                            const float out = x * s.taper;
                            y = (y + out * .19f) / (1 - .31f * out);
                            const float profile =
                                1 - x * x - y * y - s.pinch * (std::sqrt(y * y + .02f) - .1414f);
                            const float tight = sat((a.style.tension - .30f) / (.58f - .30f));
                            const float slope = 1.02f + tight * (1.72f - 1.02f);
                            const float lift = (elevation + 2.8f * out) * smooth(profile * slope);
                            const int k = j * N + i;
                            obstacle[k] = std::max(obstacle[k], lift - 10 * smooth((.14f - profile) * 3.5f));
                            float crest = sat(1 - sq((profile + .02f) / .43f));
                            pressure[k] -= 3.25f * tight * crest * crest;
                        }
                    }
                } else if (s.kind == Kind::weight && a.selected) {
                    const Box q = nodes(extent(c.x, c.y, s.radius.x + 96, s.radius.y + 21)).crop(g);
                    for (int j = q.t; j < q.b; ++j) {
                        for (int i = q.l; i < q.r; ++i) {
                            float x = i * S - c.x, y = j * S - c.y;
                            float d =
                                std::hypot(.83f * std::max(0.f, std::abs(x) - s.radius.x), y + .019f * (x - 3));
                            float rim = sat(1 - sq((d - 57) / 19));
                            pressure[j * N + i] +=
                                (elevation * smooth((s.radius.y - d) / 49) + .87f * rim * rim) *
                                smooth((x + 197) / 47) * smooth((187 - x) / 42);
                        }
                    }
                }
            }
        }
    }
    for (int j = g.t; j < g.b; ++j) {
        for (int i = j * N + g.l; i < j * N + g.r; ++i) {
            obstacle[i] -= memory[i];
        }
    }
}
void Sheet::solve(Box g, int steps) {
    cost.solved += g.crop({1, 1, N - 1, M - 1}).area() * steps;
    relax_paper(g, steps, geometry.stiffness, obstacle, pressure, z, trial, N, M, drapeScratch);
}
void MenuSheet::settle(float width, float height, bool side, std::uint32_t seed) {
    // Extend the mesh beyond the trim. This lets creases leave the paper
    // without forcing all four edges down to the same height.
    constexpr float border = 12;
    pitch = int(std::ceil(width * .5f)) + 14;
    rows = int(std::ceil(height * .5f)) + 14;
    const int count = pitch * rows;
    Field obstacle(count, -8), load(count), z(count), trial(count), memory(count);
    const float hinge = (side ? height : width) * (.14f + .20f * random01(seed));
    const float corner = 12 + 20 * random01(seed);
    const float curl = 10 + 18 * random01(seed);
    for (int j = 0; j < rows; ++j) {
        for (int i = 0; i < pitch; ++i) {
            const float x = i * 2 - border, y = j * 2 - border;
            const float u = side ? y : x, v = side ? x : y;
            const float far = width - x, bottom = height - y;
            const int k = j * pitch + i;
            obstacle[k] = 3.4f * bell((u - hinge) / 19) * bell((v - 1) / 6) - .8f;
            load[k] = -3 * bell((u - hinge) / 29) * bell((v - 12) / 7) +
                      4.2f * bell((far + .68f * bottom) / curl) + 2.5f * bell((x + .7f * bottom) / corner) -
                      2.4f * bell((far - 7) / 13) * bell((y - 9) / 12);
            memory[k] = 1.05f * fold_section(v - 5, 2.8f) * bell((u - hinge) / 25) +
                        .77f * fold_section(far + .72f * bottom - .77f * curl, 4.6f) +
                        .58f * fold_section(x + .72f * bottom - corner, 4.2f) + .62f * bell((x - 2) / 3) +
                        .59f * bell((y - 1) / 3) + .96f * bell((far - 3) / 3) + 1.45f * bell((bottom - 4) / 4);
        }
    }
    // Each pin sends a long fold and a shorter returning valley inward.
    // The solver spreads its load. The finer residual fold survives release.
    const int pins = std::clamp(int((width + height) / 31), 7, 32);
    for (int n = 0; n < pins; ++n) {
        const float t = (n / 4 + .15f + .72f * random01(seed)) / ((pins + 3) / 4);
        const Point edges[] = {
            {-4, height * t}, {width * t, height + 4}, {width + 4, height * t}, {width * t, -4}};
        const Point a = edges[n % 4];
        const Point b = {width * (.18f + .64f * random01(seed)), height * (.13f + .74f * random01(seed))};
        const float dx = b.x - a.x, dy = b.y - a.y;
        const float lift = (random01(seed) < .48f ? -1.f : 1.f) * (.85f + random01(seed) * 1.6f);
        const float w = 6 + random01(seed) * 10;
        const Point start = {2 * (border + a.x), 2 * (border + a.y)};
        const Point tip = {start.x + 1.62f * dx, start.y + 1.62f * dy};
        emboss(load, {start, tip, 2.8f * lift, 2 * w}, pitch, rows);
        emboss(memory, {start, tip, lift, w}, pitch, rows);
        emboss(memory, {start, {start.x + dx - .36f * dy, start.y + dy + .36f * dx}, -.52f * lift, .63f * w},
               pitch, rows);
    }
    stxlib::drape::Workspace scratch;
    relax_paper({1, 1, pitch - 1, rows - 1}, 44, .30f, obstacle, load, z, trial, pitch, rows, scratch);
    slopes.resize(count);
    for (int k = 0; k < count; ++k) {
        z[k] += memory[k];
    }
    for (int j = 1; j < rows - 1; ++j) {
        for (int i = 1; i < pitch - 1; ++i) {
            const int k = j * pitch + i;
            slopes[k] = {(z[k + 1] - z[k - 1]) * .19f, (z[k + pitch] - z[k - pitch]) * .19f};
        }
    }
}
Point MenuSheet::normal_at(float x, float y) const {
    const float u = x * .5f + 6, v = y * .5f + 6;
    const int i = int(u), j = int(v), k = j * pitch + i;
    const Point a = slopes[k], b = slopes[k + 1], c = slopes[k + pitch], d = slopes[k + pitch + 1];
    return {std::lerp(std::lerp(a.x, b.x, u - i), std::lerp(c.x, d.x, u - i), v - j),
            std::lerp(std::lerp(a.y, b.y, u - i), std::lerp(c.y, d.y, u - i), v - j)};
}
void Sheet::caps() {
    crowns.clear();
    for (const Assembly& a : objects) {
        if (a.shown) {
            for (const Solid& s : a.objects) {
                if (s.kind == Kind::cap) {
                    const Pull p = a.pull;
                    const float nominal = a.style.finish == Finish::ivory ? 9.8f : 11.f;
                    crowns.push_back({(a.style.elevation + .96f * p.lift - 1.9f * p.press) / nominal,
                                      {p.leanX * .27f, p.leanY * .27f},
                                      a.centre(s),
                                      s.radius.x,
                                      a.style.finish});
                }
            }
        }
    }
}
static Box motion_box(const Assembly& a) {
    Box b{};
    for (const Solid& s : a.objects) {
        if (s.kind == Kind::rail) {
            continue;
        }
        const Point c = a.centre(s);
        if (s.kind == Kind::cap) {
            b = b.unite(extent(c.x, c.y, s.radius.x * 2.5f, s.radius.x * 2.7f));
            continue;
        }
        if (s.kind == Kind::weight) {
            b = b.unite(extent(c.x, c.y, s.radius.x + 102, s.radius.y + 28));
            continue;
        }
        b = b.unite(extent(c.x, c.y, s.radius.x * 1.12f + 4, s.radius.y * 1.12f + 4));
    }
    if (b.empty()) {
        const Point p = a.centre(a.at);
        return extent(p.x, p.y, 80, 33);
    }
    return b;
}
// Find the displacement attributable to a complete registered assembly.
// Remove it once, keeping the neighbouring solids and panel constraints.
// The down contact is the same relief impressed into the neutral sheet
// from above, at a shallower depth. Only the difference is needed to
// interpolate both endpoints. The solver never runs for a press.
void Sheet::capture_strokes() {
    strokes.clear();
    strokes.resize(objects.size());
    const Field raised = z, previous = trial;
    for (std::size_t index = 0; index < objects.size(); ++index) {
        Assembly& a = objects[index];
        Box footprint{};
        for (const Solid& s : a.objects) {
            if (s.kind == Kind::mound || s.kind == Kind::stud) {
                const Point c = a.centre(s);
                footprint = footprint.unite(extent(c.x, c.y, s.radius.x * 1.10f, s.radius.y * 1.16f));
            }
        }
        if (!a.shown || footprint.empty()) {
            continue;
        }
        Stroke& stroke = strokes[index];
        const Box g = nodes(footprint.grow(44).crop(page));
        stroke.grid = g;
        stroke.travel.resize(g.area());
        a.shown = false;
        load(g);
        a.shown = true;
        solve(g, 86);
        const int width = g.r - g.l;
        constexpr float lower = .71f;
        for (int j = g.t; j < g.b; ++j) {
            for (int i = g.l; i < g.r; ++i) {
                const int k = j * N + i;
                const float down = z[k] - lower * (raised[k] - z[k]);
                const float edge = smooth(float(std::min({i - g.l, g.r - i - 1, j - g.t, g.b - j - 1})) / 5);
                stroke.travel[(j - g.t) * width + i - g.l] = (down - raised[k]) * edge;
                z[k] = raised[k];
                trial[k] = previous[k];
            }
        }
    }
    load(grid);
}
// Rebuild a transient bump field from the current pulls. This has no
// feedback into the resting surface. Releasing a control restores its
// old normals without running another relaxation.
void Sheet::relief(Box g) {
    for (int j = g.t; j < g.b; ++j) {
        std::fill_n(bump.data() + j * N + g.l, g.r - g.l, 0.f);
    }
    for (std::size_t index = 0; index < objects.size(); ++index) {
        const Assembly& a = objects[index];
        const Pull p = a.pull;
        if (!a.shown || (p.lift == 0 && p.press == 0)) {
            continue;
        }
        const Stroke& stroke = strokes[index];
        const float travel = smooth(p.press);
        if (travel > 0 && !stroke.travel.empty()) {
            const Box b = stroke.grid;
            const Box part = b.crop(g);
            for (int y = part.t; y < part.b; ++y) {
                for (int x = part.l; x < part.r; ++x) {
                    bump[y * N + x] += travel * stroke.travel[(y - b.t) * (b.r - b.l) + x - b.l];
                }
            }
        }
        for (const Solid& s : a.objects) {
            if (s.kind == Kind::rail) {
                continue;
            }
            const Point c = a.centre(s);
            const float rx = s.radius.x * 1.12f, ry = s.radius.y * 1.12f;
            const Box q = nodes(extent(c.x, c.y, rx, ry)).crop(g);
            for (int j = q.t; j < q.b; ++j) {
                for (int i = q.l; i < q.r; ++i) {
                    const float dx = (i * S - c.x) / rx, dy = (j * S - c.y) / ry;
                    const float amount = proximity(dx, dy);
                    float v = (1 - travel) * (1.86f * p.lift + 2.4f * (dx * p.leanX + dy * p.leanY));
                    if (s.kind == Kind::cap) {
                        v -= 4.1f * p.press;
                    }
                    if (s.kind == Kind::crease) {
                        v = dy * 3.4f * ((1 - travel) * p.lift - 1.8f * travel);
                    }
                    if (s.kind == Kind::weight) {
                        v = -1.1f * p.lift;
                    }
                    if (s.kind == Kind::cap) {
                        v *= .45f;
                    }
                    bump[j * N + i] += v * amount;
                }
            }
        }
    }
    if (push > 0) {
        const Box q = nodes(extent(finger.x, finger.y, 61, 54)).crop(g);
        for (int j = q.t; j < q.b; ++j) {
            for (int i = q.l; i < q.r; ++i) {
                bump[j * N + i] -= push * proximity((i * S - finger.x) / 61, (j * S - finger.y) / 54);
            }
        }
    }
    for (int y = g.t; y < g.b; ++y) {
        for (int i = y * N + g.l; i < y * N + g.r; ++i) {
            normal[i] = z[i] + memory[i] + bump[i];
        }
    }
}
void Sheet::reset(Frame f, std::span<const Assembly> list) {
    geometry = f;
    objects.assign(list.begin(), list.end());
    rails.clear();
    for (const Assembly& a : objects) {
        for (const Solid& s : a.objects) {
            if (s.kind == Kind::rail) {
                Point c = a.centre(s);
                rails.push_back({c.x, c.y, s.radius.x});
            }
        }
    }
    std::fill(z.begin(), z.end(), 0);
    std::fill(trial.begin(), trial.end(), 0);
    push = 0;
    // Match the reference rest state once at initial layout. Its start
    // pass had 150 sweeps followed by 22 nine-sweep settling frames.
    prepare();
    load(grid);
    solve(grid, 150 + 22 * 9);
    capture_strokes();
    caps();
    relief(grid);
    illuminate(grid);
}
void Sheet::repair(Box box, Changes& output) {
    const Box g = nodes(box.grow(4).crop(page));
    relief(g);
    // A normal sees one neighbour. Horizon sampling reaches nine columns
    // back and twelve rows up. The last two cells feed cubic reconstruction.
    const Box q = Box{g.l - 1, g.t - 1, g.r + 10, g.b + 13}.crop(grid);
    // Find the part of the light map that actually changed. The
    // horizon usually sees no obstacle outside the support. A normal's
    // effect reaches two cells to either side through cubic sampling.
    for (int y = q.t; y < q.b; ++y) {
        int k = (y + 2) * stride + q.l + 2;
        std::copy_n(light.data() + k, q.r - q.l, priorLight.data() + k);
        std::copy_n(lustre.data() + k, q.r - q.l, priorTint.data() + k);
    }
    illuminate(q);
    Box diff{};
    for (int j = q.t; j < q.b; ++j) {
        int l = q.l, r = q.r;
        const int k = (j + 2) * stride + 2;
        while (l < r && priorLight[k + l] == light[k + l] && priorTint[k + l] == lustre[k + l]) {
            ++l;
        }
        while (l < r && priorLight[k + r - 1] == light[k + r - 1] &&
               priorTint[k + r - 1] == lustre[k + r - 1]) {
            --r;
        }
        if (l < r) {
            diff = diff.unite({l, j, r, j + 1});
        }
    }
    if (!diff.empty()) {
        output.add(Box{(diff.l - 2) * S, (diff.t - 2) * S, (diff.r + 2) * S, (diff.b + 2) * S});
    }
}
bool Sheet::step(std::span<const Assembly> input, const Pointer& pointer, int held, float dt, Changes& damage) {
    cost = {};
    if (input.size() != objects.size()) {
        throw std::invalid_argument("changed layout requires reset");
    }
    // Once a key takes the load, crossing its face cannot lean a
    // neighbouring key into its shoulder. Release restores proximity.
    const bool actuated = pointer.down && pressable(held);
    Changes dynamics{}, bodies{};
    float residual = 0;
    const float blend = 1 - std::exp(-std::clamp(dt, 0.f, .025f) / .062f);
    for (std::size_t i = 0; i < input.size(); ++i) {
        Assembly& a = objects[i];
        const Assembly& now = input[i];
        const bool changed = a.shown != now.shown || a.selected != now.selected || a.origin.x != now.origin.x ||
                             a.origin.y != now.origin.y || (a.travel != 0 && a.fraction != now.fraction);
        if (changed && a.shown) {
            bodies.add(motion_box(a).grow(52));
            for (const Solid& s : a.objects) {
                if (s.kind == Kind::cap) {
                    const Point c = a.centre(s);
                    damage.add(extent(c.x, c.y, s.radius.x * 2.5f, s.radius.x * 2.71f));
                }
            }
        }
        a.shown = now.shown;
        a.selected = now.selected;
        a.fraction = now.fraction;
        a.origin = now.origin;
        if (changed && a.shown) {
            bodies.add(motion_box(a).grow(52));
            for (const Solid& s : a.objects) {
                if (s.kind == Kind::cap) {
                    const Point c = a.centre(s);
                    damage.add(extent(c.x, c.y, s.radius.x * 2.5f, s.radius.x * 2.71f));
                }
            }
        }
        if (a.reach.x <= 0 || a.reach.y <= 0) {
            continue;
        }
        Point pos = a.centre(a.at, a.travel);
        const float x = (pointer.position.x - pos.x) / a.reach.x, y = (pointer.position.y - pos.y) / a.reach.y;
        const float pull = pointer.inside && a.shown && (!actuated || int(i) == held) ? proximity(x, y) : 0;
        const float press = float(pointer.down && held == int(i));
        Pull old = a.pull;
        a.pull = {ease(old.lift, pull, blend, residual), ease(old.leanX, x * pull, blend, residual),
                  ease(old.leanY, y * pull, blend, residual),
                  ease(old.press, press, blend * (2 - blend), residual)};
        if (old.lift != a.pull.lift || old.leanX != a.pull.leanX || old.leanY != a.pull.leanY ||
            old.press != a.pull.press) {
            for (const Solid& s : a.objects) {
                if (s.kind == Kind::cap) {
                    const Point pos = a.centre(s);
                    damage.add(extent(pos.x, pos.y, s.radius.x * 2.5f, s.radius.x * 2.71f));
                }
            }
            if (old.press != a.pull.press && !strokes[i].travel.empty()) {
                const Box b = strokes[i].grid;
                dynamics.add({b.l * S, b.t * S, b.r * S, b.b * S});
            }
            if (a.objects.empty()) {
                damage.add(motion_box(a));
            } else {
                dynamics.add(motion_box(a));
            }
        }
    }
    const float old = push;

    push =
        ease(push, pointer.down && !actuated ? (held < 0 ? .78f : 5.4f) : 0.f, blend * (2 - blend), residual);
    if (old != 0) {
        dynamics.add(extent(finger.x, finger.y, 61, 54));
    }
    finger = pointer.position;
    if (push != 0) {
        dynamics.add(extent(finger.x, finger.y, 61, 54));
    }
    for (int i = 0; i < bodies.count; ++i) {
        const Box g = nodes(bodies.patches[i]);
        load(g);
        solve(g, 48);
        dynamics.add(bodies.patches[i]);
    }
    if (bodies.count || dynamics.count) {
        caps();
    }
    for (int i = 0; i < dynamics.count; ++i) {
        repair(dynamics.patches[i], damage);
    }
    return residual > .0003f;
}

bool Sheet::valid() const {
    for (int k = 0; k < cells; ++k) {
        if (!std::isfinite(z[k]) || std::abs(z[k]) > 100) {
            return false;
        }
    }
    return true;
}
// Shading is relative to flat stock. The virtual softbox is up and left.
// Project the surface normal onto the light for diffuse response and
// onto its half vector with the eye for a broad, slightly anisotropic sheen.
// The reciprocal lobes have long tails, so shallow undulations still show.
float satin(float dx, float dy) {
    const float inv = 1 / std::sqrt(1 + dx * dx + dy * dy);
    const float diffuse = 105 * ((.706f + .436f * dx + .558f * dy) * inv - .706f);
    const float across = .78f * dx - .625f * dy;
    const float toward = .625f * dx + .78f * dy;
    const float reflection = 18 / sq(1 + 10 * sq(toward - .235f) + 5 * sq(across)) - 7.47f;
    const float glint = 21 / sq(1 + 24 * sq(toward - .46f) + 14 * sq(across)) - .57f;
    const float key = diffuse + reflection + glint;
    return key / (1 + .016f * std::abs(key) + .006f * key);
}
void Sheet::illuminate(Box box) {
    cost.lit += box.area();
    for (int j = std::max(box.t, 1); j < std::min(box.b, M - 1); ++j) {
        for (int i = std::max(box.l, 1); i < std::min(box.r, N - 1); ++i) {
            int a = j * N + i;
            const float h = normal[a];
            const float dx = (normal[a + 1] - normal[a - 1]) * .125f;
            const float dy = (normal[a + N] - normal[a - N]) * .125f;
            const float lit = satin(dx, dy) - .44f * std::max(0.f, h);
            const int sample = (j + 2) * stride + i + 2;
            light[sample] = lit;
            // A small change in inclination shifts the returning light
            // across the key. Leave the flat stock neutral.
            const float side = .79f * dx - .61f * dy;
            const float facing = .61f * dx + .79f * dy;
            lustre[sample] = side * 31.f / (1 + 17 * side * side + 10 * sq(facing - .06f));
        }
    }
    // A grazing ray can skim the shallow slope of a key for many samples.
    // Average the incoming horizon over two lengths to avoid a hard penumbra.
    for (int j = std::max(box.t, 12); j < std::min(box.b, M - 1); ++j) {
        for (int i = std::max(box.l, 9); i < std::min(box.r, N - 1); ++i) {
            const int k = j * N + i;
            const float h = normal[k];
            const float middle = normal[k - 8 * N - 5];
            const float distant = normal[k - 12 * N - 9];
            light[(j + 2) * stride + i + 2] -=
                1.13f * std::max(0.f, middle - 1.9f - h) + .66f * std::max(0.f, distant - 3.24f - h);
        }
    }
    // Two distances describe the narrow contact shade and the wider
    // penumbra. The user-facing rim keeps a little reflected fill.
    for (int j = std::max(box.t, 5); j < std::min(box.b, M - 2); ++j) {
        for (int i = std::max(box.l, 4); i < std::min(box.r, N - 2); ++i) {
            int k = j * N + i;
            const float h = normal[k];
            const float near = normal[k - 2 * N - 1] - h;
            const float far = normal[k - 5 * N - 4] - h;
            const float shade = 1.18f * std::max(0.f, near - .44f) + 1.22f * std::max(0.f, far - 1.33f);
            light[(j + 2) * stride + i + 2] -= shade;
        }
    }
}
float Sheet::shade_rails(float x, float y) const {
    // The crease at a tensioned rail is narrower than the main grid.
    // Its return edge catches the same key light as the pearl.
    float sum = 0;
    for (const Rail& rail : rails) {
        const float t = y - float(int(rail.y));
        if (std::abs(t) < 25) {
            const float l = float(int(rail.x) + 2), r = l + float(int(rail.length)) - 1;
            if (x >= l && x < r) {
                const float ridge = 11 * bell((t + 4) / 3) - 17 * bell((t - 3) / 5) - 3 * bell((t - 7) / 8);
                sum += ridge * smooth((x - l) / 87.f) * smooth((r - x) / 94.f);
            }
        }
    }
    return sum;
}
namespace {
// Coefficients in the display's sRGB code units. Project the surface
// normal onto axes along and across the upper-left key. Each spectral
// band uses a quadratic body response plus three broad reflections:
// the source, rose on the left and green on the returning slope.
// Fitted to unobstructed samples within the reference crowns. The dial
// has a much narrower reflection high on its shoulder than the slider.
struct BandResponse {
    float base, along, cross, radial, bend, skew, source, rose, jade;
};
struct Material {
    BandResponse red, green, blue;
    float keyPosition, keyLength, keyWidth, jadeHeight, jadeLength;
};
constexpr Material ivory{{223, -42, -.5f, -13, -24, -6, 27, 3, 2},
                         {220, -40, 8, -20, -14, -1, 25, 5, 11},
                         {218, -41, 9, -17, -18, 2, 26, 3, 11},
                         .83f,
                         .22f,
                         .60f,
                         .35f,
                         .38f};
constexpr Material pearl{{212, -46, 3.5f, -3, -9, 2, 24, 6, -19},
                         {210, -46, 10, -5, -8, -2, 30, 1, 8},
                         {210, -48, 7, -9, -11, -1, 29, 2, 0},
                         .58f,
                         .39f,
                         .41f,
                         -.09f,
                         .60f};

struct Reflection {
    float t, a, r2, source, rose, jade;
    float sample(const BandResponse& b) const {
        return b.base + b.along * t + b.cross * a + b.radial * r2 + b.bend * t * t + b.skew * t * a +
               b.source * source + b.rose * rose + b.jade * jade;
    }
};
float lobe(float x, float y) { return std::exp(-x * x - y * y); }
float interpolate(float a, float b, float weight) { return a + (b - a) * weight; }
int pigment(unsigned paper, unsigned lit, float body, float contact, float shadow, float outside, float coat) {
    // A faint trace of the fibre survives on the smooth material.
    const float ground = interpolate(float(paper) + shadow, float(lit), outside);
    const float value = interpolate(ground, body + .38f * (float(paper) - 233.f), coat);
    const float limit = 4.f * contact;
    return std::clamp(int(value + limit + .5f), 0, 255);
}
} // namespace
// One device row of the crowns: `y` is the row's design position, `left`
// and `right` its device columns, `stock` and `lit` the row's pixels.
void Sheet::finish(std::span<const Color> stock, std::span<Color> lit, float y, int left, int right,
                   const Viewport& view) const {
    for (const Crown& crown : crowns) {
        if (crown.finish == Finish::satin) {
            continue;
        }
        const bool dial = crown.finish == Finish::ivory;
        const float radius = crown.radius;
        const float cy = crown.position.y, cx = crown.position.x;
        const float dy = (y - cy) / radius;
        if (std::abs(dy) > 2.42f) {
            continue;
        }
        const Material& m = dial ? ivory : pearl;

        const float span = radius * std::sqrt(std::max(0.f, 2.411f * 2.411f - dy * dy));
        const int first = std::max(left, int(std::floor(view.to_x(cx - span + .5f) - .5f)));
        const int last = std::min(right - 1, int(std::floor(view.to_x(cx + span + .5f) - .5f)));

        for (int x = first; x <= last; ++x) {
            const float dx = (view.design_x(x) - cx) / radius;
            const float d = std::sqrt(dx * dx + dy * dy);
            const float nx = dx * crown.rise - crown.tilt.x, ny = dy * crown.rise - crown.tilt.y;
            const float t = nx * .61f + ny * .79f, a = nx * .79f - ny * .61f;
            const Reflection f{t,
                               a,
                               nx * nx + ny * ny,
                               lobe((t + m.keyPosition) / m.keyLength, a / m.keyWidth),
                               lobe((nx + .51f) / .43f, (ny - .23f) / .58f),
                               lobe((nx - .44f) / .4f, (ny - m.jadeHeight) / m.jadeLength)};
            // A single, displaced penumbra replaces the double shadow at
            // the foot. It decays into the solved sheet away from contact.
            const float shade = crown.rise * lobe((dx - .32f) / 1.03f, (dy - .66f) / 1.13f);
            const float key = lobe((dx + .74f) / .68f, (dy + .78f) / .61f);
            const float shadow = 13 * key - (dial ? 66.f : 61.f) * shade;
            const float alongRail = dial ? 0.f : smooth((.38f - std::abs(dy)) / .28f);
            const float outside = smooth((d - 1.14f) / 1.27f);
            const float join = interpolate(outside, 1, alongRail * smooth((d - .95f) / .76f));
            const float coat = smooth((1.095f - d) / .225f);
            const float glancing = key * sat(d - .5f);
            const Color p = stock[x], v = lit[x];
            const int r = pigment(p >> 16 & 255, v >> 16 & 255, f.sample(m.red), glancing, shadow + 5 * shade,
                                  join, coat);
            const int g = pigment(p >> 8 & 255, v >> 8 & 255, f.sample(m.green), 0, shadow, join, coat);
            const int b = pigment(p & 255, v & 255, f.sample(m.blue), 0, shadow - 5 * shade, join, coat);
            lit[x] = 0xff000000u | Color(r << 16 | g << 8 | b);
        }
    }
}
namespace {
float cubic(float a, float b, float c, float d, float t) {
    return b + .5f * t * (c - a + t * (2 * a - 5 * b + 4 * c - d + t * (3 * (b - c) + d - a)));
}
// One device row of a lattice field: the vertical cubic through the four
// lattice rows around design row y, for every lattice column in [lo, hi).
// Column c of the result is lattice column c - 2 (the halo's offset).
void lattice_row(const Field& field, std::span<float> row, float y, int lo, int hi) {
    const float v = y / S;
    const int j = std::min(int(v), M - 2);
    const float t = std::min(1.f, v - float(j));
    const int k = (j + 2) * stride;
    for (int i = lo; i < hi; ++i) {
        row[i] = cubic(field[k - stride + i], field[k + i], field[k + stride + i], field[k + stride * 2 + i], t);
    }
}
// The horizontal cubic of a lattice row at design column x.
float lattice_at(std::span<const float> row, float x) {
    const float u = x / S;
    const int a = std::min(int(u), N - 2);
    const float t = std::min(1.f, u - float(a));
    return cubic(row[a + 1], row[a + 2], row[a + 3], row[a + 4], t);
}
} // namespace
// Light is solved on the lattice and drawn at device pixels: each device
// pixel samples the lattice's light and lustre at its own design position
// (bicubic), and the rails and crowns are evaluated there too. Nothing is
// resampled after drawing.
void Sheet::draw(std::span<const Color> paper, std::span<Color> pixels, const Viewport& view, Box area) {
    area = area.crop(page);
    const Box d = view.device(area);
    if (d.empty()) {
        return;
    }
    cost.shaded += d.area();
    const float left = std::clamp(view.design_x(d.l), 0.f, float(W - 1));
    const float right = std::clamp(view.design_x(d.r - 1), 0.f, float(W - 1));
    const int lo = std::max(0, int(left / S) + 1), hi = std::min(stride, int(right / S) + 5);
    std::array<float, stride> shade{}, tint{};
    for (int py = d.t; py < d.b; ++py) {
        const float y = std::clamp(view.design_y(py), 0.f, float(H - 1));
        lattice_row(light, shade, y, lo, hi);
        lattice_row(lustre, tint, y, lo, hi);
        const std::size_t base = std::size_t(py) * std::size_t(view.width);
        for (int px = d.l; px < d.r; ++px) {
            const float x = std::clamp(view.design_x(px), 0.f, float(W - 1));
            const Color v = paper[base + px];
            const int offset = int(lattice_at(shade, x) + shade_rails(x, y) + 128.5f) - 128;
            const int shift = int(lattice_at(tint, x) + 16.5f) - 16;
            int r = std::clamp(int(v >> 16 & 255) + offset + (offset >> 4) + shift, 0, 255);
            int g = std::clamp(int(v >> 8 & 255) + offset - (shift >> 1), 0, 255);
            int b = std::clamp(int(v & 255) + offset - (offset >> 4) - (shift >> 2), 0, 255);
            pixels[base + px] = 0xff000000u | Color(r << 16 | g << 8 | b);
        }
        finish(paper.subspan(base, std::size_t(view.width)), pixels.subspan(base, std::size_t(view.width)), y, d.l,
               d.r, view);
    }
}
} // namespace nacre
