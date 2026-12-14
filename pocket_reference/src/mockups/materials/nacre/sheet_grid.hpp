#pragma once
// The studio's sheet as a GUI.Forms GridPanel: the parts are the grid's
// children, the frame is the grid's wells and each part's height is a
// relief's depth (layout study 9.6, stage G3). The grid is drawn up from
// the lines the parts' areas and the frame's wells declare, as flexible
// tracks in proportion to the 1536 x 1024 page, so it lays everything out
// at the studio's scale and nothing is placed by coordinates. The studio
// reads back where the grid put each control and each well after a layout
// that changed them (GeometryStore resolves only then) and hands that to
// the sheet: the controls' assemblies and the frame. The creases
// (design_geometry.hpp) and each solid's profile (arrangement.hpp) stay
// with the controls: they are material shape, which is painting, not
// layout.
#include "arrangement.hpp"
#include "design_geometry.hpp"
#include "layout.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include <gui_forms/controls/grid_panel.hpp>
#include <gui_forms/layout/geometry/geometry.hpp>
namespace soundings_form {
namespace gf = gui_forms;

// The frame's wells, each over a named span of the grid, in paper units.
// What the sheet reads from them:
// - gutter: the spine (its start) and the bank (its end);
// - rim: the rim, its bottom;
// - slot: the search slot's centre, its bottom-end corner;
// - lip: the transport lip, its bottom;
// - divider: the divider's foot, its bottom-end corner.
// No two of them share a cell. They are wells because they are regions of
// the page the layout owns; the studio's grid draws on the backplane,
// under the live surface, so they shape the sheet and show nothing.
struct FrameWell {
    std::string_view name;
    gf::Rect area;
};
inline constexpr std::array<FrameWell, 5> frame_wells{{{"gutter", {383, 0, 29, 2}},
                                                       {"rim", {0, 54, 193, 5}},
                                                       {"slot", {0, 59, 193, 71}},
                                                       {"lip", {0, 130, 193, 559}},
                                                       {"divider", {1082, 583, 27, 40}}}};

// Each part's height above the sheet, by its assembly's class: the form's
// relief depth (decision 7: a depth is a form length). The theme keeps
// --tension and --finish, which are the material's response.
struct ReliefDepth {
    std::string_view style_class;
    double depth;
};
inline constexpr std::array<ReliefDepth, 8> relief_depths{{{"nacre", 0},
                                                           {"nacre-soft", 6.1},
                                                           {"nacre-raised", 10.8},
                                                           {"nacre-medium", 7.4},
                                                           {"nacre-precision", 9.8},
                                                           {"nacre-runner", 11},
                                                           {"nacre-toggle", 3.9},
                                                           {"nacre-weight", -3.4}}};
inline double relief_depth(std::string_view style_class) {
    for (const ReliefDepth& entry : relief_depths) {
        if (entry.style_class == style_class) {
            return entry.depth;
        }
    }
    return 0;
}

// The seek bar's area under the plain theme, a slim range under the
// waveform.
inline constexpr gf::Rect plain_seek{420, 503, 1080, 38};

// The grid's lines on each axis, in paper units, ascending and distinct.
struct SheetLines {
    std::vector<double> columns;
    std::vector<double> rows;
};
inline void add_area(SheetLines& lines, const gf::Rect& area) {
    lines.columns.push_back(area.x);
    lines.columns.push_back(area.x + area.width);
    lines.rows.push_back(area.y);
    lines.rows.push_back(area.y + area.height);
}
inline void settle_lines(std::vector<double>& lines) {
    std::sort(lines.begin(), lines.end());
    lines.erase(std::unique(lines.begin(), lines.end()), lines.end());
}
// Every line a part's area, a track's row, the plain seek bar or a frame
// well names, and the page's edges.
inline SheetLines sheet_lines() {
    SheetLines lines{};
    add_area(lines, {0, 0, double(marsh::W), double(marsh::H)});
    for (const marsh::Part& part : marsh::parts) {
        add_area(lines, part.area);
    }
    add_area(lines, plain_seek);
    for (const FrameWell& well : frame_wells) {
        add_area(lines, well.area);
    }
    settle_lines(lines.columns);
    settle_lines(lines.rows);
    return lines;
}
// The index of the line at `at` (0 for the first), or lines.size() for none.
inline std::size_t line_index(const std::vector<double>& lines, double at) {
    for (std::size_t i = 0; i < lines.size(); ++i) {
        if (lines[i] == at) {
            return i;
        }
    }
    return lines.size();
}
inline std::string number(double value) {
    std::array<char, 32> text{};
    std::snprintf(text.data(), text.size(), "%g", value);
    return std::string(text.data());
}
// Flexible tracks in proportion to the gaps between the lines, each with no
// minimum, so the grid divides its whole size among them exactly.
inline std::string track_list(const std::vector<double>& lines) {
    std::string out;
    for (std::size_t i = 1; i < lines.size(); ++i) {
        if (!out.empty()) {
            out += ' ';
        }
        out += "minmax(0px, " + number(lines[i] - lines[i - 1]) + "fr)";
    }
    return out;
}
// The grid's inline style.
inline std::string sheet_style(const SheetLines& lines) {
    return "grid-template-columns: " + track_list(lines.columns) +
           "; grid-template-rows: " + track_list(lines.rows) + "; justify-items: stretch; align-items: stretch";
}
// A child's item style: the grid lines its area runs between (CSS lines
// count from 1), stretched to fill them.
inline std::string item_style(const SheetLines& lines, const gf::Rect& area) {
    const std::size_t left = line_index(lines.columns, area.x) + 1;
    const std::size_t right = line_index(lines.columns, area.x + area.width) + 1;
    const std::size_t top = line_index(lines.rows, area.y) + 1;
    const std::size_t bottom = line_index(lines.rows, area.y + area.height) + 1;
    return "grid-column: " + std::to_string(left) + " / " + std::to_string(right) +
           "; grid-row: " + std::to_string(top) + " / " + std::to_string(bottom) +
           "; justify-self: stretch; align-self: stretch";
}
// The named span a frame well lies over.
inline gf::GridSpan frame_span(const SheetLines& lines, const FrameWell& well) {
    const std::size_t left = line_index(lines.columns, well.area.x);
    const std::size_t right = line_index(lines.columns, well.area.x + well.area.width);
    const std::size_t top = line_index(lines.rows, well.area.y);
    const std::size_t bottom = line_index(lines.rows, well.area.y + well.area.height);
    gf::GridSpan span{};
    span.name = std::string(well.name);
    span.anchor = gf::GridCell{std::uint32_t(top), std::uint32_t(left)};
    span.rows = std::uint32_t(bottom - top);
    span.columns = std::uint32_t(right - left);
    return span;
}
inline std::string frame_well_name(std::string_view span) { return "frame-" + std::string(span); }
inline gf::GeometryDeclaration frame_well(const FrameWell& well) {
    gf::GeometryDeclaration declaration{};
    declaration.kind = gf::GeometryKind::well;
    declaration.name = frame_well_name(well.name);
    declaration.placement = gf::GeometryPlacement::area;
    declaration.area = std::string(well.name);
    return declaration;
}
// A part's relief: its stable ID with '.' as '-' (menu.file: menu-file).
inline std::string relief_name(std::string_view id) {
    std::string name(id);
    std::replace(name.begin(), name.end(), '.', '-');
    return name;
}
inline gf::GeometryDeclaration part_relief(const marsh::Part& part, std::string_view style_class) {
    gf::GeometryDeclaration declaration{};
    declaration.kind = gf::GeometryKind::relief;
    declaration.name = relief_name(part.id);
    declaration.classes.push_back(std::string(style_class));
    declaration.placement = gf::GeometryPlacement::control;
    declaration.references.push_back(std::string(part.id));
    declaration.depth = gf::LengthPercentage{gf::LogicalLength{relief_depth(style_class)}};
    return declaration;
}

// A grid position in paper units: the grid lays the page out at `scale`
// logical units per paper unit, and the lines are whole paper units, so
// the reading is rounded to a 64th to shed the division's last bits.
inline double paper(double logical, double scale) { return std::round(logical / scale * 64.0) / 64.0; }
inline gf::Rect paper_rect(const gf::Rect& logical, double scale) {
    const double x = paper(logical.x, scale);
    const double y = paper(logical.y, scale);
    return {x, y, paper(logical.x + logical.width, scale) - x, paper(logical.y + logical.height, scale) - y};
}
inline const gf::GeometryReading* find_shape(const std::vector<gf::GeometryReading>& shapes, std::string_view name) {
    for (const gf::GeometryReading& shape : shapes) {
        if (shape.name == name) {
            return &shape;
        }
    }
    return nullptr;
}
const gf::GeometryReading* find_shape(std::vector<gf::GeometryReading>&& shapes, std::string_view name) = delete;
// The frame as the grid placed its wells, or none while any is unplaced.
inline std::optional<nacre::Frame> read_frame(const std::vector<gf::GeometryReading>& shapes, double scale) {
    std::array<gf::Rect, frame_wells.size()> placed{};
    for (std::size_t i = 0; i < frame_wells.size(); ++i) {
        const gf::GeometryReading* shape = find_shape(shapes, frame_well_name(frame_wells[i].name));
        if (shape == nullptr || !(*shape).placed) {
            return std::nullopt;
        }
        placed[i] = paper_rect((*shape).bounds, scale);
    }
    const gf::Rect& gutter = placed[0];
    const gf::Rect& rim = placed[1];
    const gf::Rect& slot = placed[2];
    const gf::Rect& lip = placed[3];
    const gf::Rect& divider = placed[4];
    nacre::Frame frame{};
    frame.spine = float(gutter.x);
    frame.bank = float(gutter.x + gutter.width);
    frame.rim = float(rim.y + rim.height);
    frame.lip = float(lip.y + lip.height);
    frame.slot = {float(slot.x + slot.width), float(slot.y + slot.height)};
    frame.divider = {float(divider.x + divider.width), float(divider.y + divider.height)};
    frame.creases = branches;
    return frame;
}
inline bool same_frame(const nacre::Frame& a, const nacre::Frame& b) {
    return a.spine == b.spine && a.lip == b.lip && a.rim == b.rim && a.bank == b.bank && a.slot.x == b.slot.x &&
           a.slot.y == b.slot.y && a.divider.x == b.divider.x && a.divider.y == b.divider.y &&
           a.creases.data() == b.creases.data() && a.creases.size() == b.creases.size() &&
           a.stiffness == b.stiffness && a.pressure == b.pressure;
}
} // namespace soundings_form
