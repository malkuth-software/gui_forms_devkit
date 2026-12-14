#include "surfaces.hpp"
#include "nacre/geometry.hpp"
#include "nacre/stock.hpp"
#include "slate/board.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <gui_forms/application.hpp>
#include <gui_forms/application/user_themes/user_themes.hpp>
#include <gui_forms/controls/button.hpp>
#include <gui_forms/controls/link_label.hpp>
#include <gui_forms/engine/effect_registry/effect_registry.hpp>
#include <gui_forms/engine/primitive_registry/primitive_registry.hpp>
#include <gui_forms/event.hpp>
#include <gui_forms/theme/stock_anatomies/stock_anatomies.hpp>
#include <gui_forms/theme/theme_compiler/theme_compiler.hpp>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>
namespace atelier {
namespace gf = gui_forms;
namespace {
using Color = std::uint32_t;
using Role = gf::PartRole;
using State = gf::AnatomyState;
constexpr Role roles[]{Role::face,     Role::well,      Role::thumb,  Role::track,  Role::fill, Role::indicator,
                       Role::actuator, Role::selection, Role::header, Role::region, Role::cap,  Role::glyph};
constexpr State states[]{State::hot,           State::pressed,  State::selected,
                         State::checked,       State::disabled, State::focused,
                         State::focus_visible, State::open,     State::indeterminate};
constexpr gf::PrimitiveParameterDeclaration properties[]{
    {"stock", gf::PrimitiveParameterKind::number, 0, 2, 0, {}},
    {"relief", gf::PrimitiveParameterKind::number, 0, 14, 0, {}}};
constexpr gf::PrimitiveDescriptor desc{"material_study", gf::EngineVersion{0, 3}, roles, states,
                                       properties,       {164, 256, 0},           {},    0};
constexpr int W = nacre::W, H = nacre::H;
struct Plates {
    std::array<std::vector<Color>, 3> stock;
    std::array<std::vector<Color>, 3> key;
    std::vector<Color> pearl;
    Plates() {
        slate::Foundation board;
        board.prepare(W, H, slate::Stock::school);
        stock[0].swap(board.field);
        board.prepare(W, H, slate::Stock::stone);
        stock[1].swap(board.field);
        // The Gallery has a navigation spine and command lip of its own.
        // Its key has one pinched support, its slider a separate round cap.
        constexpr nacre::Fold folds[] = {
            {{310, 70}, {405, 27}, 1.75f, 11},   {{309, 115}, {270, 165}, 1.9f, 10},
            {{325, 996}, {430, 910}, 2.4f, 13},  {{122, 965}, {250, 1020}, 1.5f, 11},
            {{1512, 420}, {1450, 481}, 1.4f, 9}, {{1289, 959}, {1441, 1024}, 1.5f, 10},
            {{1237, 0}, {1120, 81}, 1.4f, 10}};
        nacre::Frame layout{287, 961, 42, 295, {-900, -900}, {-900, -900}, folds, .30f, .60f};
        std::vector<Color> paper(W * H);
        nacre::fibre(paper);
        nacre::Sheet sheet;
        sheet.reset(layout, {});
        stock[2].resize(W * H);
        sheet.draw(paper, stock[2], nacre::page);
        std::array<nacre::Assembly, 2> body{};
        body[0].at = {770, 510};
        body[0].reach = {190, 91};
        body[0].style = {7.4f, .58f, nacre::Finish::satin};
        body[0].add({nacre::Kind::mound, {770, 510}, {132, 46}, 0, 0, .18f});
        body[1].at = {1240, 730};
        body[1].reach = {83, 83};
        body[1].style = {11, .92f, nacre::Finish::pearl};
        body[1].add({nacre::Kind::cap, body[1].at, {32, 32}});
        sheet.reset(layout, body);
        std::vector<Color> pixels(W * H);
        for (int mode = 0; mode < 3; ++mode) {
            if (mode) {
                const nacre::Pointer pointer{{770, 510}, true, mode == 2};
                for (int i = 0; i < 60; ++i) {
                    nacre::Changes changed{};
                    if (!sheet.step(body, pointer, mode == 2 ? 0 : -1, 1.f / 60, changed)) {
                        break;
                    }
                }
            }
            sheet.draw(paper, pixels, {610, 450, 930, 570});
            for (int y = 450; y < 570; ++y) {
                key[mode].insert(key[mode].end(), pixels.begin() + y * W + 610, pixels.begin() + y * W + 930);
            }
        }
        sheet.draw(paper, pixels, {1192, 682, 1288, 778});
        for (int y = 682; y < 778; ++y) {
            pearl.insert(pearl.end(), pixels.begin() + y * W + 1192, pixels.begin() + y * W + 1288);
        }
    }
};
struct RGB {
    float r, g, b;
};
RGB unpack(Color col) { return {float(col >> 16 & 255), float(col >> 8 & 255), float(col & 255)}; }
RGB tint(RGB base, RGB ink, float t) {
    const float u = slate::sat(t);
    return {base.r + (ink.r - base.r) * u, base.g + (ink.g - base.g) * u, base.b + (ink.b - base.b) * u};
}
class Finish final : public gf::EnginePrimitive {
    // Immutable after startup. No allocation, solver or image decoding in fill.
    Plates surfaces;
    void derive(const gf::PrimitiveParameterBlock&, const gf::PrimitiveTarget&,
                std::span<double>) const noexcept override {}
    void fill(const gf::PrimitiveParameterBlock& block, const gf::PrimitiveTarget& target,
              std::span<const double>, const gf::PartRasterView& dst) const noexcept override {
        const int style = std::clamp(int(block.values[0].number), 0, 2),
                  detail = std::clamp(int(block.values[1].number), 0, 14);
        const bool chalk = style != 2;
        const int w = int(dst.extent.width), h = int(dst.extent.height);
        if (!w || !h) {
            return;
        }
        const bool selected = target.states.contains(State::selected) ||
                              target.states.contains(State::checked) || target.states.contains(State::open);
        const bool hot = target.states.contains(State::hot), pressed = target.states.contains(State::pressed),
                   disabled = target.states.contains(State::disabled);
        const int pose = pressed ? 2 : hot ? 1 : 0;
        const float scale = std::max(1.f, float(target.scale.value));
        const RGB ink = chalk ? RGB{242, 244, 225} : RGB{44, 70, 78};
        const RGB mark = chalk ? RGB{250, 207, 89} : RGB{110, 201, 174};
        const RGB sky = chalk ? RGB{106, 187, 229} : RGB{126, 213, 190};
        const std::vector<Color>& canvas = surfaces.stock[style];
        for (int y = 0; y < h; ++y) {
            std::uint8_t* row = dst.pixels.data() + std::size_t(y) * dst.row_bytes;
            const int sy = y * H / h;
            for (int x = 0; x < w; ++x) {
                const float grit = slate::noise(x, y, 51);
                const float u = (x + .5f) / w, v = (y + .5f) / h;
                const float edge = std::min({x, w - x - 1, y, h - y - 1}) / scale;
                RGB p = unpack(canvas[sy * W + x * W / w]);
                float alpha = 1;
                if (detail == 0) {
                    // The parent carries the continuous material.
                } else if (detail == 1) {
                    // A contour only. No new background behind every group.
                    p = ink;
                    alpha = slate::sat(1.35f - edge) * (chalk ? .58f : .23f) * (.6f + .4f * grit);
                } else if (detail == 2) {
                    if (chalk) {
                        alpha = disabled ? .04f : pressed ? .49f : selected ? .48f : hot ? .30f : .105f;
                        p = selected ? sky : ink;
                        if (edge < 1.3f) {
                            alpha = (disabled ? .34f : .88f) * (.58f + .42f * grit);
                            p = selected || hot ? mark : ink;
                        }
                    } else {
                        p = unpack(surfaces.key[pose][(y * 120 / h) * 320 + x * 320 / w]);
                        if (selected || hot) {
                            p = tint(p, sky, selected ? .38f : .15f);
                        }
                        const float oval = slate::sq((u - .5f) * 1.98f) + slate::sq((v - .5f) * 1.9f);
                        alpha = (disabled ? .48f : 1) * slate::ramp((1.11f - oval) * 3) * slate::ramp(edge / 3);
                        if (selected) {
                            p = tint(p, sky, .12f);
                        }
                    }
                } else if (detail == 3) {
                    p = chalk ? RGB{7, 16, 17} : RGB{186, 181, 186};
                    alpha = chalk ? .29f : .19f + .42f * slate::bell(v * 10);
                    if (edge < 1.2f) {
                        p = hot ? mark : ink;
                        alpha = (chalk ? .68f : .38f) * (.7f + .3f * grit);
                    }
                } else if (detail == 4) {
                    p = sky;
                    alpha = .81f + .17f * grit;
                    if (!chalk) {
                        p = tint(p, RGB{249, 255, 254}, .58f * slate::bell((v - .25f) * 7));
                    }
                } else if (detail == 5) {
                    const float d = slate::sq(2 * u - 1) + slate::sq(2 * v - 1);
                    if (chalk) {
                        p = tint(mark, ink, .3f * grit);
                        alpha = slate::sat((1 - d) * 6);
                    } else {
                        p = unpack(surfaces.pearl[(y * 96 / h) * 96 + x * 96 / w]);
                        alpha = slate::sat((1 - d) * 3);
                    }
                } else if (detail == 6) {
                    p = sky;
                    alpha = selected ? .55f : hot ? .24f : 0;
                } else if (detail == 7) {
                    p = unpack(canvas[(y % H) * W + x % W]);
                    if (selected || hot) {
                        p = tint(p, sky, selected ? .47f : .25f);
                    }
                } else if (detail == 8) {
                    alpha = 0;
                } else if (detail == 9 || detail == 10) {
                    const bool rounded = detail == 10 || w > h * 1.35f;
                    const float ex = std::max(0.f, std::abs(x + .5f - w * .5f) - std::max(0.f, (w - h) * .5f));
                    const float border =
                        rounded ? (h * .5f - std::sqrt(ex * ex + slate::sq(y + .5f - h * .5f))) / scale
                                : edge + .5f;
                    const float line = slate::sat(1.4f - std::abs(border - 1));
                    const float inside = slate::sat(border);
                    p = hot ? mark : ink;
                    alpha = line * (.64f + .36f * grit) * (disabled ? .43f : .95f);
                    if (!chalk && border > 1.5f) {
                        p = RGB{131, 131, 148};
                        alpha = .15f + .21f * (1 - v);
                    }
                    if (w > h * 1.35f && border > 1.25f) {
                        p = selected ? sky : ink;
                        alpha = selected ? .68f : .18f;
                    }
                    alpha *= inside;
                } else if (detail == 11) {
                    const float d = slate::sq(u - .5f) + slate::sq(v - .5f);
                    p = sky;
                    alpha = slate::sat((.157f - d) * 18) * (.86f + .14f * grit);
                } else if (detail == 12) {
                    const float x1 = u - .09f, y1 = v - .53f, x2 = u - .38f, y2 = v - .84f;
                    const float t1 = slate::sat((x1 * .29f + y1 * .31f) / .1802f);
                    const float t2 = slate::sat((x2 * .55f - y2 * .77f) / .8954f);
                    const float d = std::min(slate::sq(x1 - .29f * t1) + slate::sq(y1 - .31f * t1),
                                             slate::sq(x2 - .55f * t2) + slate::sq(y2 + .77f * t2));
                    p = mark;
                    alpha = target.states.contains(State::indeterminate)
                                ? float(std::abs(v - .5f) < .13f)
                                : slate::sat((.143f - std::sqrt(d)) * std::min(w, h)) * (.77f + .23f * grit);
                } else if (detail == 13) {
                    p = chalk ? sky : ink;
                    alpha = slate::sat(1.4f - std::abs(v - .5f) * h / scale) * .98f;
                } else {
                    p = chalk ? sky : mark;
                    alpha = selected ? .55f : hot ? .25f : .1f;
                }
                std::uint8_t* at = row + x * 4;
                at[0] = slate::channel(p.b * alpha);
                at[1] = slate::channel(p.g * alpha);
                at[2] = slate::channel(p.r * alpha);
                at[3] = slate::channel(255 * alpha);
            }
        }
    }

  public:
    bool blank(const gf::PrimitiveParameterBlock& p) const noexcept override { return p.values[1].number == 8; }
    const gf::PrimitiveDescriptor& descriptor() const noexcept override { return desc; }
};
struct Catalog {
    Finish finish;
    gf::PrimitiveRegistry registry = gf::builtin_primitive_registry();
    Catalog() {
        const gf::RegistrationOutcome status = registry.register_primitive(finish);
        if (status != gf::RegistrationOutcome::registered) {
            throw std::runtime_error(gf::registration_outcome_name(status));
        }
    }
};
gf::Control::Ptr named(const gf::Control::Ptr& c, std::string_view id) {
    if (!c) {
        return {};
    }
    if ((*c).stable_id().value() == id) {
        return c;
    }
    for (std::size_t i = 0; i < (*c).child_count(); ++i) {
        const gf::Control::Ptr v = named((*c).child_at(i), id);
        if (v) {
            return v;
        }
    }
    return {};
}
// The folder the comparison sheets are read from, on every host: the
// bundle's Resources/materials where the program is in a bundle, else
// `materials` beside the program. GUI.Forms names the program's folder
// (process_theme_folders: `themes` beside the executable); empty where the
// host names none.
std::filesystem::path sheet_folder() {
    const gf::UserThemeFolders folders = gf::process_theme_folders();
    if (folders.beside_program.empty()) {
        return {};
    }
    const std::u8string utf8(folders.beside_program.begin(), folders.beside_program.end());
    const std::filesystem::path program = std::filesystem::path(utf8).parent_path();
    const std::filesystem::path bundled = program / ".." / "Resources" / "materials";
    std::error_code missing{};
    if (std::filesystem::is_directory(bundled, missing)) {
        return bundled;
    }
    return program / "materials";
}
class Switcher;
struct Select {
    std::weak_ptr<Switcher> owner;
    int index;
    void operator()(gf::ButtonBase&) const;
};
constexpr std::array<const char*, 4> ids{"stock", "green", "slate", "nacre"};
constexpr std::array<const char*, 4> titles{"Gallery", "Green board", "Slate", "Nacre"};
class Switcher final {
    gf::Window& window;
    std::array<gf::SubscriptionToken, 4> events{};
    std::array<std::shared_ptr<gf::Button>, 4> keys{};
    std::array<std::shared_ptr<const gf::Theme>, 4> skins{};
    gf::PresentationOverrides original{};
    struct LinkInk {
        std::weak_ptr<gf::LinkLabel> owner;
        gf::BasicControlStyle prior;
        bool overridden;
    };
    std::vector<LinkInk> links;
    void collect_links(const gf::Control::Ptr& control) {
        const std::shared_ptr<gf::LinkLabel> item = std::dynamic_pointer_cast<gf::LinkLabel>(control);
        if (item) {
            links.push_back({item, (*item).style(), (*item).has_style_override()});
        }
        for (std::size_t i = 0; i < (*control).child_count(); ++i) {
            collect_links((*control).child_at(i));
        }
    }
    void ink(int index) {
        // The link control reads its family floor directly. Restore any
        // local compatibility colors when the stock theme is chosen.
        for (const LinkInk& record : links) {
            const std::shared_ptr<gf::LinkLabel> item = record.owner.lock();
            if (!item) {
                continue;
            }
            if (index == 0) {
                if (record.overridden) {
                    (*item).set_style(record.prior);
                } else {
                    (*item).clear_style();
                }
            } else {
                gf::BasicControlStyle colors = record.prior;
                colors.link =
                    index == 3 ? gf::Color::rgba(11, 96, 104, 255) : gf::Color::rgba(141, 217, 255, 255);
                colors.visited_link =
                    index == 3 ? gf::Color::rgba(83, 55, 111, 255) : gf::Color::rgba(237, 196, 250, 255);
                (*item).set_style(colors);
            }
        }
    }
    std::shared_ptr<const gf::Theme> build(int index) {
        gf::ThemeCompileOptions opt{};
        opt.controls = gf::stock_control_anatomies();
        opt.effects = &gf::built_in_effect_registry();
        opt.primitives = gf::installed_primitive_registry();
        const gf::ThemeLibrary lib{};
        // A sheet that is missing, as one that is refused, disables its
        // button; the Gallery runs on.
        const std::filesystem::path root = sheet_folder();
        std::ifstream f(root / (std::string(ids[index]) + ".theme.css"), std::ios::binary);
        if (root.empty() || !f) {
            std::fprintf(stderr, "%s: no comparison sheet in the materials folder\n", ids[index]);
            return {};
        }
        const std::string sheet((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        const gf::ThemePackage source = gf::theme_sheet_package(sheet, std::string("atelier-") + ids[index]);
        const gf::ThemeCompileResult result = (*window.resources()).compile_theme_package(source, lib, opt);
        for (const gf::ThemeCompileDiagnostic& d : result.diagnostics()) {
            if (d.code != "W201") {
                std::fprintf(stderr, "%s %s at %u %s %s %s\n", ids[index], d.code.c_str(), d.line,
                             d.rule.c_str(), d.property.c_str(), d.detail.c_str());
            }
        }
        if (!result.succeeded()) {
            return {};
        }
        return result.theme();
    }

  public:
    explicit Switcher(gf::Window& w) : window(w) {
        if (w.presentation_overrides()) {
            original = *w.presentation_overrides();
        }
        skins[0] = w.theme_ptr();
    }
    void apply(int index) {
        if (index && !skins[index]) {
            return;
        }
        gf::PresentationOverrides settings = original;
        if (index) {
            settings.colour_scheme.set(gf::ColourScheme::light);
        }
        window.set_theme_override(index ? skins[index] : nullptr);
        window.set_presentation_overrides(settings);
        ink(index);
        for (int i = 0; i < 4; ++i) {
            (*keys[i]).selected = i == index;
        }
        (*window.root()).invalidate(gf::Dirty::layout | gf::Dirty::paint);
    }
    void mount(const std::shared_ptr<Switcher>& self) {
        collect_links(window.root());
        static_cast<void>((*window.root()).add_class("atelier-ground"));
        // Give slide switches their own role. Their knob must stay round
        // when a plain checkbox in the same tree gets a chalk check.
        const gf::Control::Ptr toggle = named(window.root(), "gallery.controls.check.2");
        if (toggle) {
            static_cast<void>((*toggle).add_class("atelier-toggle"));
        }
        const gf::Control::Ptr rail = named(window.root(), "gallery.command-strip");
        if (!rail) {
            throw std::runtime_error("Gallery command strip missing");
        }
        const gf::Control::Ptr status = named(rail, "gallery.command.status");
        if (status) {
            (*status).set_requested_bounds({210, 5, 258, 24});
        }
        constexpr double start = 477;
        for (int i = 0; i < 4; ++i) {
            if (i) {
                skins[i] = build(i);
            }
            const std::shared_ptr<gf::Button> button = gf::make_control<gf::Button>(
                gf::StableId(std::string("material.") + ids[i]), std::string(titles[i]));
            (*button).set_requested_bounds({start + 110 * i, 4, 106, 26});
            (*button).selected = i == 0;
            (*button).enabled = bool(skins[i]);
            events[i] = (*button).clicked().subscribe(Select{self, i});
            (*rail).add_child(button);
            keys[i] = button;
        }
        window.perform_layout();
    }
};
void Select::operator()(gf::ButtonBase&) const {
    const std::shared_ptr<Switcher> self = owner.lock();
    if (self) {
        (*self).apply(index);
    }
}
} // namespace
void install() {
    static const Catalog catalog{};
    gf::install_primitive_registry(&catalog.registry);
}
std::shared_ptr<void> attach(gf::Window& w) {
    const std::shared_ptr<Switcher> switcher = std::make_shared<Switcher>(w);
    (*switcher).mount(switcher);
    return switcher;
}
} // namespace atelier
