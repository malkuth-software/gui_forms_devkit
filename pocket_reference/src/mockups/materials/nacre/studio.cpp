#include "studio.hpp"
#include "composition.hpp"
#include "layout.hpp"
#include "sheet_grid.hpp"

#include "../windows.hpp"
#include "nacre_theme.hpp"
#include <cstdio>
#include <gui_forms/application.hpp>
#include <gui_forms/commands.hpp>
#include <gui_forms/components/context_menu/context_menu.hpp>
#include <gui_forms/controls/button.hpp>
#include <gui_forms/controls/check_box.hpp>
#include <gui_forms/controls/grid_panel.hpp>
#include <gui_forms/controls/text_box.hpp>
#include <gui_forms/controls/track_bar.hpp>
#include <gui_forms/engine/effect_registry/effect_registry.hpp>
#include <gui_forms/event.hpp>
#include <gui_forms/layout/geometry/geometry.hpp>
#include <gui_forms/host.hpp>
#include <gui_forms/live_surface.hpp>
#include <gui_forms/theme/stock_anatomies/stock_anatomies.hpp>
#include <gui_forms/theme/theme/theme.hpp>
#include <gui_forms/theme/theme_compiler/theme_compiler.hpp>
#include <gui_forms/types/painter/painter.hpp>
#include <gui_forms/window.hpp>
#include <lettering/lettering.hpp>
#include <nacre/control.hpp>
#include <nacre/menu.hpp>
#include <optional>
#include <stdexcept>
#include <vector>
namespace marsh {
namespace gf = gui_forms;
namespace {
std::filesystem::path resources() { return pocket_reference::materials::directory(); }
class Studio;
struct Browse {
    std::weak_ptr<Studio> view;
    int current;
    void operator()(const gf::MouseEventArgs& e) const;
};
struct FindText {
    std::weak_ptr<Studio> view;
    void operator()(const std::string& text) const;
};
struct RunCommand {
    std::weak_ptr<Studio> view;
    void operator()(const gf::CommandInvocation& call) const;
};
struct Focus {
    std::weak_ptr<Studio> view;
    std::size_t index = 0;
    void hover(bool over) const;
    void operator()(gf::ButtonBase&) const;
    void operator()(bool checked) const;
    void operator()(double value) const;
};
struct TransportTick {
    std::weak_ptr<Studio> view;
    void operator()(gf::FrameTime) const;
};
struct Retry {
    std::weak_ptr<Studio> view;
    void operator()(gf::FrameTime) const;
};
struct Step {
    std::weak_ptr<Studio> view;
    void operator()() const;
};
// A child placed after the sheet. The layout pass arranges a control's
// children in order, each with its subtree, so this one is arranged once
// the sheet's grid and its parts are laid out: its on_layout is where the
// studio draws its first frame, inside the window's first layout and
// before the window is shown, so the first frame presented carries the
// solved sheet. It draws on the backplane, under the live surface, so it
// shows nothing, and it takes no input.
class SheetLaidOut final : public gf::Control {
  public:
    std::weak_ptr<Studio> view;
    explicit SheetLaidOut(gf::StableId id) : Control(std::move(id)) {
        hit_test_transparent = true;
        focusable = false;
        set_paint_plane(gf::PaintPlane::backplane);
    }
    void on_layout() override;
};
using Key = nacre::Mounted<gf::Button, Focus>;
using Toggle = nacre::Mounted<gf::CheckBox, Focus>;
using Range = nacre::Mounted<gf::TrackBar, Focus>;
constexpr std::size_t total = std::size(parts);
class Studio final : public gf::Control, public pocket_reference::materials::ProbedScene {
    Controls model{};
    Composition view{};
    std::shared_ptr<material_text::Lettering> lettering;
    // Design units to client coordinates: uniform and centred, as the
    // frame's device view is (Viewport::fit), so a control sits on the
    // sheet where the sheet drapes it.
    double unit = 1, left = 0, top = 0;
    std::shared_ptr<const gf::Theme> package{};
    int held = -1;
    int tap = -1;
    float travelTime = 0;
    bool configured = false;
    bool needsFrame = false;

    Deck deck{resources()};
    std::shared_ptr<gf::TextBox> search;
    double searchSize = 16;
    std::array<std::shared_ptr<gf::ContextMenu>, 4> menus{};
    std::vector<gf::SubscriptionToken> menuActions{};
    std::uint64_t requestId = 1;
    gf::SubscriptionToken searchChange{}, browse{};
    // The sheet: a GridPanel whose children are the parts, whose wells are
    // the frame and whose reliefs give each part its height
    // (sheet_grid.hpp). It draws on the backplane, under the live surface,
    // so it shows nothing of its own; the parts draw on the overlay.
    std::shared_ptr<gf::GridPanel> sheet;
    soundings_form::SheetLines lines{};
    // The item style last written for each part, so an unchanged placement
    // is not written again.
    std::array<std::string, std::size(parts)> placement{};
    // The sheet's geometry resolutions last read, and whether a reading
    // has given the sheet its frame.
    std::uint64_t sheetResolutions = 0;
    bool sheetRead = false;
    std::shared_ptr<SheetLaidOut> laidOut;
    // Pointer entries and exits the studio's own surface has seen.
    std::size_t entered = 0, exited = 0;
    std::array<gf::Control::Ptr, total> items{};
    std::array<gf::SubscriptionToken, total> listeners{};
    std::shared_ptr<gf::LiveSurface> surface;
    std::unique_ptr<gf::LiveSurfacePacer> clock;
    gf::FrameTime last{};

    std::uint32_t width = W, height = H;

    std::size_t steps = 0;
    std::size_t observedSteps = 0;
    gf::FrameRequestToken transportClock, deadline;
    bool firstPoll = false;
    static std::shared_ptr<gf::LiveSurface> make_surface() {
        gf::LiveSurfaceDescription d{};
        d.width = W;
        d.height = H;
        d.opaque = true;
        d.pacing = gf::LivePacing::display;
        return gf::LiveSurface::create(d);
    }
    // Transport time belongs to the device even while the window is covered.
    // Keep the range control current without waiting for a completed paint.
    void service_transport() {
        if (!model.playing) {
            transportClock.disconnect();
            return;
        }
        if (transportClock.connected() || !window()) {
            return;
        }
        const std::chrono::milliseconds interval(100);
        firstPoll = true;
        transportClock =
            (*window()).schedule_ui_timer(*this, interval, gf::FrameClock::now() + interval,
                                          TransportTick{std::static_pointer_cast<Studio>(shared_from_this())});
    }
    void refresh() {
        needsFrame = true;
        if (clock) {
            (*clock).arm();
        }
    }
    // Mounts part `p` on control `c`: its assembly, first from the area it
    // declares (the grid's reading replaces it after the first layout), its
    // class and its margin (the grid area is the whole slot), and its relief
    // in the sheet's grid.
    template <typename T> void install_geometry(T& c, const Part& p) {
        c.geometry = soundings_form::attach(p, p.area);
        c.decorated = model.themed;
        c.margin = gf::Insets{};
        static_cast<void>(c.add_class(c.geometry.styleClass));
    }
    // Rebuilds part `i`'s assembly where the grid laid control `c` out, with
    // its relief's depth as its height and the theme's material response,
    // keeping its pose. Returns whether the sheet's structure changed.
    template <typename T>
    bool remount(T& c, std::size_t i, const std::vector<gf::GeometryReading>& shapes, double scale) {
        const Part& p = marsh::parts[i];
        const gf::Rect laid = soundings_form::paper_rect(c.committed_arranged_bounds(), scale);
        nacre::Assembly next = soundings_form::attach(p, laid);
        next.style = c.geometry.style;
        if (model.themed) {
            const nacre::Style theme = nacre::read_style(c);
            next.style.tension = theme.tension;
            next.style.finish = theme.finish;
        }
        // A hidden track has no placed relief; it keeps its height.
        const gf::GeometryReading* relief = soundings_form::find_shape(shapes, soundings_form::relief_name(p.id));
        if (relief != nullptr && (*relief).placed) {
            next.style.elevation = float((*relief).depth);
        }
        next.fraction = c.geometry.fraction;
        next.shown = c.geometry.shown;
        next.selected = c.geometry.selected;
        c.geometry = std::move(next);
        return pose_changed(i, c.geometry);
    }
    bool pose_changed(std::size_t i, nacre::Assembly& body) {
        const Part& p = marsh::parts[i];
        if (p.role == Role::slider) {
            body.fraction = level(model, p.hit);
        }
        if (p.hit == Hit::track) {
            const int index = model.row(center(p).y);
            body.shown = model.slot(index) >= 0;
            body.selected = index == model.track;
        }
        return view.registry.arrange(i);
    }
    // Places part `i` in the sheet's grid: its declared area; a track in
    // its row among the recordings shown (a hidden one keeps its last); the
    // seek bar in its plain area under the plain theme.
    void place_part(std::size_t i) {
        const Part& p = marsh::parts[i];
        gf::Rect area = p.area;
        if (!model.themed && p.hit == Hit::seek) {
            area = soundings_form::plain_seek;
        }
        if (p.hit == Hit::track) {
            const int row = model.slot(model.row(center(p).y));
            if (row < 0) {
                return;
            }
            area.y = 169 + 138 * row;
        }
        std::string style = soundings_form::item_style(lines, area);
        if (style == placement[i]) {
            return;
        }
        (*sheet).set_child_property_value(*items[i], "item_style", gf::BindingValue{std::string(style)});
        placement[i] = std::move(style);
    }
    // Part `i`'s assembly, whichever control mounts it.
    const nacre::Assembly& assembly(std::size_t i) const {
        const Part& p = marsh::parts[i];
        if (p.role == Role::slider) {
            return static_cast<const Range&>(*items[i]).geometry;
        }
        if (p.role == Role::check_box) {
            return static_cast<const Toggle&>(*items[i]).geometry;
        }
        return static_cast<const Key&>(*items[i]).geometry;
    }
    void place_parts() {
        for (std::size_t i = 0; i < total; ++i) {
            place_part(i);
        }
    }
    void decorate() {
        for (std::size_t i = 0; i < total; ++i) {
            const Part& p = marsh::parts[i];
            if (p.role == Role::slider) {
                static_cast<Range&>(*items[i]).decorated = model.themed;
            } else if (p.role == Role::check_box) {
                static_cast<Toggle&>(*items[i]).decorated = model.themed;
            } else {
                static_cast<Key&>(*items[i]).decorated = model.themed;
            }
        }
    }
    // Reads the sheet back from its grid after a layout that changed it:
    // each part's assembly where the grid placed it, with its relief's
    // depth, and the frame from the grid's wells. The grid resolves its
    // geometry only when its layout changed (geometry_resolutions), so
    // this does its work on structural changes and resizes, never per
    // event. Returns whether the sheet has a frame.
    bool read_sheet() {
        const std::uint64_t resolutions = gf::geometry_resolutions(*sheet);
        if (resolutions == sheetResolutions) {
            return sheetRead;
        }
        const double scale = (*sheet).committed_arranged_bounds().width / W;
        if (!(scale > 0)) {
            return sheetRead;
        }
        const std::vector<gf::GeometryReading> shapes = gf::read_geometry(*sheet);
        const std::optional<nacre::Frame> frame = soundings_form::read_frame(shapes, scale);
        if (!frame) {
            return sheetRead;
        }
        sheetResolutions = resolutions;
        view.set_frame(*frame);
        bool changed = false;
        for (std::size_t i = 0; i < total; ++i) {
            const Part& p = marsh::parts[i];
            if (p.role == Role::slider) {
                changed = remount(static_cast<Range&>(*items[i]), i, shapes, scale) || changed;
            } else if (p.role == Role::check_box) {
                changed = remount(static_cast<Toggle&>(*items[i]), i, shapes, scale) || changed;
            } else {
                changed = remount(static_cast<Key&>(*items[i]), i, shapes, scale) || changed;
            }
        }
        if (changed) {
            view.rebuild();
        }
        sheetRead = true;
        return true;
    }
    void switch_theme() {
        if (!window()) {
            return;
        }
        model.themed = !model.themed;
        (*window()).set_theme_override(model.themed ? package : gf::default_theme());
        decorate();
        place_parts();
        view.rebuild();
        configured = false;
        invalidate(gf::Dirty::layout | gf::Dirty::paint);
        for (const gf::Control::Ptr& item : items) {
            (*item).invalidate(gf::Dirty::paint);
        }
        refresh();
    }
    bool checked(Hit hit) const { return hit == Hit::normal ? model.mix.normal : model.loop; }
    void update_controls() {
        for (std::size_t i = 0; i < total; ++i) {
            const Part& p = marsh::parts[i];
            if (p.role == Role::slider) {
                Range& slider = static_cast<Range&>(*items[i]);
                slider.geometry.fraction = level(model, p.hit);
                const double value = 100.0 * level(model, p.hit);
                if (std::abs(slider.value.read() - value) > .0001) {
                    slider.value = value;
                }
            } else if (p.role == Role::check_box) {
                Toggle& t = static_cast<Toggle&>(*items[i]);
                t.checked = checked(p.hit);
            } else {
                Key& b = static_cast<Key&>(*items[i]);
                if (p.hit == Hit::track) {
                    b.selected = model.track == model.row(center(p).y);
                    b.geometry.selected = b.selected.read();
                }
                if (p.hit == Hit::play) {
                    b.text = model.playing ? "Pause" : "Play";
                }
            }
        }
    }
    Point locate(gf::Point local) const {
        return {std::clamp(float((local.x - left) / unit), 0.f, float(W - 1)),
                std::clamp(float((local.y - top) / unit), 0.f, float(H - 1))};
    }
    gf::Rect placed(const gf::Rect& b) const {
        return {left + b.x * unit, top + b.y * unit, b.width * unit, b.height * unit};
    }
    bool render(int pressed, float dt) {
        // The themed sheet is solved over the frame the grid gives; until
        // the grid has been laid out there is nothing to draw yet.
        if (!read_sheet() && model.themed) {
            return false;
        }
        const bool rendered = view.render(*surface, model, deck.library(), pressed, dt);
        (*lettering).set_labels(view.lettering());
        return rendered;
    }
    void build_menus(const std::shared_ptr<Studio>& self) {
        struct Item {
            int menu;
            const char* key;
            const char* label;
        };
        constexpr Item commands[]{{0, "export", "Export mix as WAV…"},
                                  {0, "excerpt", "Export marked region…"},
                                  {0, "credits", "Recording credits"},
                                  {1, "find", "Search library"},
                                  {1, "reset", "Reset mix"},
                                  {1, "revert", "Revert to applied mix"},
                                  {1, "apply", "Apply mix"},
                                  {2, "play", "Play or pause"},
                                  {2, "restart", "Return to start"},
                                  {2, "loop", "Toggle region loop"},
                                  {2, "previous", "Previous recording"},
                                  {2, "next", "Next recording"},
                                  {3, "zoom", "Toggle waveform magnification"},
                                  {3, "second", "Toggle right channel"},
                                  {3, "clear", "Show all recordings"},
                                  {3, "appearance", "Switch theme"}};
        for (int m = 0; m < 4; ++m) {
            std::vector<gf::MenuItemSpec> rows;
            for (const Item& cmd : commands) {
                if (cmd.menu != m) {
                    continue;
                }
                std::shared_ptr<gf::Command> action =
                    std::make_shared<gf::Command>(std::string(cmd.key), std::string(cmd.label));
                menuActions.push_back((*action).invoked().subscribe(RunCommand{self}));
                rows.emplace_back("item." + std::string(cmd.key), gf::MenuItemKind::command, action);
            }
            if (m == 2) {
                std::vector<gf::MenuItemSpec> tracks;
                for (const Part& item : marsh::parts) {
                    if (item.hit == Hit::track) {
                        std::string key = "listen." + std::string(item.id);
                        std::shared_ptr<gf::Command> select =
                            std::make_shared<gf::Command>(key, std::string(item.name));
                        menuActions.push_back((*select).invoked().subscribe(RunCommand{self}));
                        tracks.emplace_back("item." + key, gf::MenuItemKind::command, select);
                    }
                }
                rows.emplace_back("item.library", gf::MenuItemKind::submenu, nullptr, "Recordings",
                                  std::move(tracks));
            }
            menus[m] = std::make_shared<gf::ContextMenu>("popup." + std::to_string(m));
            (*menus[m]).set_items(std::move(rows));
        }
    }
    void export_file(bool marked) {
        gf::Window* owner = window();
        if (!owner || !(*owner).host_services()) {
            return;
        }
        gf::HostSaveFileDialogRequest save{};
        save.title = "Export to a new WAV file";
        save.suggested_name = marked ? "Soundings region.wav" : "Soundings mix.wav";
        save.default_extension = "wav";
        save.filters = {{"Waveform audio", {"wav"}}};
        gf::HostDialogRequest request{};
        request.request_id = requestId++;
        request.payload = std::move(save);
        gf::HostDialogResult response = (*(*owner).host_services()).show_dialog(request);
        const gf::HostPathDialogResult* result = std::get_if<gf::HostPathDialogResult>(&response.payload);
        if (!response.status.accepted() || !result || (*result).outcome != gf::HostDialogOutcome::accepted ||
            (*result).paths.empty()) {
            return;
        }
        bool ok = deck.export_wave(model, std::filesystem::path((*result).paths.front()), marked);
        model.notice = ok ? "WAV exported" : "Could not save. Choose a new filename.";
        model.noticeTime = 4;
    }
    void resize_frame() {
        const gf::Window* const owner = window();
        if (!owner) {
            return;
        }
        const gf::Rect r = client_rectangle();
        if (r.empty()) {
            return;
        }
        const double scale = (*owner).scale();
        const std::uint32_t w = static_cast<std::uint32_t>(std::clamp(std::round(r.width * scale), 1., 4096.));
        const std::uint32_t h = static_cast<std::uint32_t>(std::clamp(std::round(r.height * scale), 1., 3072.));
        if (w == width && h == height) {
            return;
        }
        gf::LiveSurfaceDescription d{};
        d.width = w;
        d.height = h;
        d.opaque = true;
        d.pacing = gf::LivePacing::display;
        if ((*surface).reconfigure(d)) {
            width = w;
            height = h;
            view.layout(w, h);
            configured = false;
            refresh();
        }
    }

  public:
    explicit Studio(gf::StableId id, bool themed) : Control(std::move(id)), surface(make_surface()) {
        model.themed = themed;
        view.layout(W, H);
        if (!surface) {
            throw std::runtime_error("initial frame");
        }
    }
    void install(const std::shared_ptr<Studio>& self) {
        build_menus(self);
        lettering = gf::make_control<material_text::Lettering>(gf::StableId("soundings.lettering"));
        search = gf::make_control<gf::TextBox>(gf::StableId("library.search"));
        (*search).accessible_name = "Search library";
        (*search).placeholder_text = "Search library…";
        (*search).border_style = gf::BorderStyle::none;
        (*search).visual_role = gf::ControlVisualRole::panel;
        gf::BasicControlStyle field = (*search).style();
        field.border = field.dark_border = field.face = field.paper = gf::Color::rgba(0, 0, 0, 0);
        (*search).set_style(field);
        (*search).font = gf::FontSpec{gf::FontRole::content, 16, 400, true};
        (*search).set_background(gf::Color::rgba(0, 0, 0, 0));
        (*search).set_paint_plane(gf::PaintPlane::overlay);
        searchChange = (*search).text_changed().subscribe(FindText{self});
        add_child(search);

        sheet = gf::make_control<gf::GridPanel>(gf::StableId("soundings.sheet"));
        (*sheet).set_paint_plane(gf::PaintPlane::backplane);
        // Over empty paper the pointer is the studio's, as it was before the
        // grid: the grid takes no input itself, only its parts do.
        (*sheet).hit_test_transparent = true;
        (*sheet).margin = gf::Insets{};
        lines = soundings_form::sheet_lines();
        (*sheet).set_property_value("style", gf::BindingValue{soundings_form::sheet_style(lines)});
        for (const soundings_form::FrameWell& well : soundings_form::frame_wells) {
            if ((*sheet).define_span(soundings_form::frame_span(lines, well)) != gf::GridSpanOutcome::applied ||
                (*sheet).define_geometry(soundings_form::frame_well(well)) != gf::GeometryOutcome::applied) {
                throw std::runtime_error("sheet frame");
            }
        }
        add_child(sheet);
        for (std::size_t i = 0; i < total; ++i) {
            const Part& p = marsh::parts[i];
            const Focus f{self, i};
            gf::StableId id{std::string(p.id)};
            if (p.role == Role::slider) {
                std::shared_ptr<Range> r = gf::make_control<Range>(std::move(id), f);
                (*r).accessible_name = std::string(p.name);
                (*r).set_range(0, 100);
                (*r).value = 100.0 * level(model, p.hit);
                listeners[i] = (*r).value_changed().subscribe(f);
                install_geometry(*r, p);
                view.registry.attach(i, r);
                items[i] = r;
            } else if (p.role == Role::check_box) {
                std::shared_ptr<Toggle> t = gf::make_control<Toggle>(std::move(id), f, std::string(p.name));
                (*t).checked = checked(p.hit);
                listeners[i] = (*t).checked_changed().subscribe(f);
                install_geometry(*t, p);
                view.registry.attach(i, t);
                items[i] = t;
            } else {
                std::shared_ptr<Key> b = gf::make_control<Key>(std::move(id), f, std::string(p.name));
                listeners[i] = (*b).clicked().subscribe(f);
                install_geometry(*b, p);
                view.registry.attach(i, b);
                items[i] = b;
            }
            (*sheet).add_child(items[i]);
            if ((*sheet).define_geometry(soundings_form::part_relief(p, assembly(i).styleClass)) !=
                gf::GeometryOutcome::applied) {
                throw std::runtime_error("sheet relief");
            }
        }
        place_parts();
        laidOut = gf::make_control<SheetLaidOut>(gf::StableId("soundings.sheet.laid-out"));
        (*laidOut).view = self;
        add_child(laidOut);
        add_child(lettering);
        update_controls();
    }
    [[nodiscard]] pocket_reference::materials::SceneProbe probe() const override {
        pocket_reference::materials::SceneProbe p{};
        p.device_width = width;
        p.device_height = height;
        p.client = client_rectangle();
        p.surface = surface;
        p.lettering = lettering;
        p.labels = (*lettering).labels().size();
        p.steps = steps;
        p.published = std::size_t(view.published());
        p.material_resets = std::size_t(view.material_resets());
        p.pointer_entries = entered;
        p.pointer_exits = exited;
        // Where the grid laid each shown part out, in paper units, against
        // the area it declares (a track's in its row among those shown).
        const double scale = (*sheet).committed_arranged_bounds().width / W;
        for (std::size_t i = 0; i < total; ++i) {
            const Part& part = marsh::parts[i];
            if (!(*items[i]).visible.read() || !(scale > 0)) {
                continue;
            }
            gf::Rect declared = part.area;
            if (!model.themed && part.hit == Hit::seek) {
                declared = soundings_form::plain_seek;
            }
            if (part.hit == Hit::track) {
                declared.y = 169 + 138 * model.slot(model.row(center(part).y));
            }
            p.declared.push_back(declared);
            p.laid_out.push_back(soundings_form::paper_rect((*items[i]).committed_arranged_bounds(), scale));
        }
        const nacre::Frame& frame = view.sheet_frame();
        p.frame = {frame.spine, frame.lip, frame.rim, frame.bank, frame.slot.x, frame.slot.y, frame.divider.x,
                   frame.divider.y};
        return p;
    }
    void arrange(gf::Rect r) override {
        arrange_self(r);
        unit = std::max(1e-6, std::min(r.width / W, r.height / H));
        left = (r.width - W * unit) / 2;
        top = (r.height - H * unit) / 2;
        // Font sizes are logical points. Reserve the field's inset on both
        // sides of the baseline.
        const double size = std::clamp(std::floor(20 * unit), 8., 22.);
        if (size != searchSize) {
            searchSize = size;
            (*search).font = gf::FontSpec{gf::FontRole::content, size, 400, true};
        }
        const double fieldHeight = std::max(44 * unit, 1.4 * size + 9);
        set_child_layout(search, {left + 89 * unit, top + 131 * unit - .5 * fieldHeight, 244 * unit, fieldHeight});
        // The grid lays the parts out over the whole page.
        set_child_layout(sheet, placed({0, 0, double(W), double(H)}));
        set_child_layout(laidOut, {0, 0, r.width, r.height});
        set_child_layout(lettering, {0, 0, r.width, r.height});
        (*lettering).set_mapping(unit, {left, top});
        resize_frame();
        // Once the sheet has been read, a new size or scale redraws here,
        // over the sheet as last read (its paper geometry does not change
        // with the size). Before that, the first frame waits for the grid:
        // sheet_laid_out, later in this same layout pass.
        if (!configured && sheetRead && window() && clock) {
            configured = true;
            if (!render(held, .016f)) {
                refresh();
            }
        }
    }
    // The layout pass has laid the sheet out (SheetLaidOut::on_layout):
    // draws the frame this layout owes, the first one included.
    void sheet_laid_out() {
        if (configured || !window() || !clock) {
            return;
        }
        configured = true;
        const bool rendered = render(held, .016f);
        if (std::getenv("STUDIO_STATS")) {
            std::fprintf(stderr, "relief elevation %.2f tension %.2f finish %u\n",
                         view.registry.read()[12].style.elevation, view.registry.read()[15].style.tension,
                         unsigned(view.registry.read()[15].style.finish));
        }
        if (!rendered) {
            refresh();
        }
    }
    void on_attached_to_window() override {
        Control::on_attached_to_window();
        gf::Window* const owner = window();
        if (!owner) {
            return;
        }
        const std::shared_ptr<Studio> self = std::static_pointer_cast<Studio>(shared_from_this());
        if (!(*owner).queue_live_surface_presentation(self, surface)) {
            throw std::runtime_error("live registration");
        }
        // This scene shares the book's application, never its selected theme.
        gf::ThemeCompileOptions options{};
        const std::span<const gf::ControlAnatomy> stock = gf::stock_control_anatomies();
        std::vector<gf::ControlAnatomy> types(stock.begin(), stock.end());
        for (const gf::ControlAnatomy& anatomy : nacre::types()) {
            types.push_back(anatomy);
        }
        options.controls = types;
        options.effects = &gf::built_in_effect_registry();
        const gf::ThemeLibrary library{};
        const gf::ThemeCompileResult result =
            (*(*owner).resources()).compile_theme_package(nacre::nacre_theme(), library, options);
        if (!result.succeeded()) {
            throw std::runtime_error("Nacre theme compilation failed");
        }
        package = result.theme();
        (*owner).set_theme_override(package);
        if (!model.themed) {
            (*owner).set_theme_override(gf::default_theme());
        }
        clock = std::make_unique<gf::LiveSurfacePacer>(surface);
        (*clock).connect_ready((*owner).dispatcher(), Step{self});
        last = gf::FrameClock::now();
        resize_frame();
        refresh();
    }
    void on_detached_from_window() noexcept override {
        transportClock.disconnect();
        deadline.disconnect();
        clock.reset();
        Control::on_detached_from_window();
    }
    void transport() {
        deck.poll(model);
        update_controls();
        if (std::getenv("STUDIO_STATS") && (firstPoll || !model.playing)) {
            std::fprintf(stderr, "Transport sample %.6f peak %.5f %.5f steps %zu\n", model.playhead,
                         model.meters[0], model.meters[1], steps);
        }
        firstPoll = false;
        if (!model.playing) {
            transportClock.disconnect();
            refresh();
        }
        if (steps == observedSteps && clock) {
            (*clock).arm();
        }
        observedSteps = steps;
    }
    void retry() {
        deadline.disconnect();
        if (clock) {
            (*clock).arm();
        }
    }
    void followup(gf::FrameTime when) {
        if (!deadline.connected() && window()) {
            deadline =
                (*window()).schedule_ui_timer(*this, std::chrono::milliseconds(50), when,
                                              Retry{std::static_pointer_cast<Studio>(shared_from_this())});
        }
    }
    void step() {
        if (!clock || !configured) {
            return;
        }
        const gf::LivePacingResult plan = (*clock).plan(gf::FrameClock::now());
        if (plan.outcome == gf::LivePacingOutcome::pending) {
            if (plan.wake_at != gf::FrameTime::max() && (needsFrame || view.moving)) {
                followup(plan.wake_at);
            }
            return;
        }
        if (plan.outcome == gf::LivePacingOutcome::stopped) {
            return;
        }
        const gf::FrameTime frameTime = plan.frame_time;
        deadline.disconnect();
        const float dt = std::clamp(std::chrono::duration<float>(frameTime - last).count(), .003f, .1f);
        last = frameTime;
        const bool playing = model.playing;
        model.tick(dt);
        deck.poll(model);
        if (playing && !model.playing) {
            transportClock.disconnect();
            update_controls();
        }
        needsFrame = false;
        // A fast tap can begin and end between display wakes. Preserve
        // the travel only for mounted keys. Never delay command delivery.
        const bool travel = tap >= 0 && travelTime > 0;
        const bool down = view.pointer.down;
        if (travel) {
            view.pointer.down = true;
        }
        const bool rendered = render(travel ? tap : held, dt);
        view.pointer.down = down;
        if (travel) {
            travelTime -= std::min(.025f, dt);
            needsFrame = true;
        }
        if (!rendered) {
            needsFrame = true;
        }
        ++steps;
        if (view.moving || needsFrame) {
            followup(gf::FrameClock::now() + std::chrono::milliseconds(46));
        }
        if (!view.moving && !model.playing && model.flash <= 0 && model.noticeTime <= 0 && !needsFrame) {
            (*clock).idle();
        }
    }
    void on_paint(gf::Painter& painter, gf::Rect) override {
        painter.draw_live_surface(surface, client_rectangle());
    }
    void hover(const Part& p, bool over) {
        model.hoverIndex = over ? int(&p - marsh::parts) : -1;
        if (!over) {
            view.pointer.inside = false;
        }
        refresh();
    }
    void on_mouse_enter() override {
        Control::on_mouse_enter();
        ++entered;
    }
    void on_mouse_leave() override {
        Control::on_mouse_leave();
        ++exited;
        view.pointer.inside = false;
        refresh();
    }
    // The layer above the form receives mouse motion while a menu is
    // active. Use each real heading's arranged bounds. Showing a sibling
    // dismisses the previous command chain, including any open child.
    void browse_to(int current, gf::Point at) {
        if (!window() || !(*menus[current]).is_open()) {
            return;
        }
        for (int i = 0; i < 4; ++i) {
            if (i != current && (*items[i]).absolute_bounds().contains(at)) {
                invoke(marsh::parts[i]);
                return;
            }
        }
    }
    void invoke(const Part& p) {
        if (p.hit >= Hit::file && p.hit <= Hit::view) {
            int i = int(p.hit) - int(Hit::file);
            const gf::Control::Ptr button = items[i];
            const gf::Rect r = (*button).client_rectangle();
            (*menus[i]).show(button, (*button).point_to_window({0, r.height}));
            if (window() && (*menus[i]).is_open()) {
                const gf::Control::Ptr layer = (*window()).active_focus_scope_root();
                if (layer) {
                    browse = (*layer).mouse_move().subscribe(
                        Browse{std::static_pointer_cast<Studio>(shared_from_this()), i});
                }
            }
            if (model.themed && window() && (*menus[i]).is_open()) {
                bool attached = nacre::dress_menu(*window(), (*menus[i]).stable_id());
                if (std::getenv("STUDIO_STATS")) {
                    std::fprintf(stderr, "menu %d surface %d\n", i, int(attached));
                }
            }
            return;
        }
        model.activate(p.hit, model.row(center(p).y));
        deck.sync(model, p.hit == Hit::track || p.hit == Hit::next || p.hit == Hit::previous);
        service_transport();
        update_controls();
        refresh();
    }
    void adjust(const Part& p, double value) {
        const float next = sat(float(value * .01));
        if (std::abs(level(model, p.hit) - next) < .000001f) {
            return;
        }
        set_level(model, p.hit, next);
        static_cast<Range&>(*items[std::size_t(&p - marsh::parts)]).geometry.fraction = next;
        deck.sync(model, p.hit == Hit::seek);
        service_transport();
        refresh();
    }
    void toggle(const Part& p, bool value) {
        if (p.hit == Hit::loop) {
            model.loop = value;
        }
        if (p.hit == Hit::normal) {
            model.mix.normal = value;
        }
        deck.sync(model, false);
        service_transport();
        update_controls();
        refresh();
    }
    void find_text(const std::string& text) {
        model.search = text;
        std::string query = text;
        for (char& ch : query) {
            if (ch >= 'A' && ch <= 'Z') {
                ch = char(ch + 32);
            }
        }
        for (std::size_t i = 0; i < total; ++i) {
            const Part& p = marsh::parts[i];
            if (p.hit != Hit::track) {
                continue;
            }
            std::string s = p.name;
            for (char& ch : s) {
                if (ch >= 'A' && ch <= 'Z') {
                    ch = char(ch + 32);
                }
            }
            bool hit = s.find(query) != std::string::npos;
            model.matches[model.row(center(p).y)] = hit;
            (*items[i]).visible = hit;
        }
        place_parts();
        invalidate(gf::Dirty::arrange);
        refresh();
    }
    void menu(const std::string& key) {
        bool seek = false;
        if (key == "appearance") {
            switch_theme();
            return;
        }
        if (key.starts_with("listen.track.")) {
            for (const Part& part : marsh::parts) {
                if (part.id == std::string_view(key).substr(7)) {
                    model.activate(Hit::track, model.row(center(part).y));
                    seek = true;
                    break;
                }
            }
        } else if (key == "find" && window()) {
            static_cast<void>((*window()).request_focus(search));
        } else if (key == "clear") {
            (*search).text = std::string{};
        } else if (key == "play") {
            model.activate(Hit::play, 0);
        } else if (key == "loop") {
            model.loop = !model.loop;
        } else if (key == "restart") {
            model.playhead = 0;
            seek = true;
        } else if (key == "reset") {
            model.activate(Hit::reset, 0);
        } else if (key == "apply") {
            model.activate(Hit::apply, 0);
        } else if (key == "revert") {
            model.mix = model.saved[model.track];
        } else if (key == "previous" || key == "next") {
            model.activate(key == "next" ? Hit::next : Hit::previous, 0);
            seek = true;
        } else if (key == "zoom") {
            model.zoom = !model.zoom;
        } else if (key == "second") {
            model.second = !model.second;
        } else if (key == "export" || key == "excerpt") {
            export_file(key == "excerpt");
        } else if (key == "credits") {
            model.notice = "Soundscapes from the National Park Service Sound Gallery";
            model.noticeTime = 6;
        }
        deck.sync(model, seek);
        service_transport();
        update_controls();
        refresh();
    }
    void on_pointer_preview(gf::PointerEvent& e) override {
        Control::on_pointer_preview(e);
        Point p = locate(point_from_window(e.position));
        const bool entered = !view.pointer.inside;
        if (e.action == gf::PointerAction::move || e.action == gf::PointerAction::down ||
            e.action == gf::PointerAction::up) {
            view.pointer.inside = true;
        }
        if (e.action == gf::PointerAction::down) {
            view.pointer.down = true;
            held = model.hoverIndex;
            tap = -1;
            if (model.themed && view.pressable(held)) {
                tap = held;
                travelTime = .055f;
            }
            view.pointer.position = {p.x, p.y};
            refresh();
        } else if (e.action == gf::PointerAction::move &&
                   (entered || p.x != view.pointer.position.x || p.y != view.pointer.position.y)) {
            view.pointer.position = {p.x, p.y};
            refresh();
        } else if (e.action == gf::PointerAction::up) {
            view.pointer.position = {p.x, p.y};
            view.pointer.down = false;
            held = -1;
            refresh();
        }
    }
};
void Browse::operator()(const gf::MouseEventArgs& e) const {
    const std::shared_ptr<Studio> target = view.lock();
    if (target) {
        (*target).browse_to(current, e.window_position);
    }
}
void RunCommand::operator()(const gf::CommandInvocation& call) const {
    const std::shared_ptr<Studio> s = view.lock();
    if (s) {
        (*s).menu(call.command_id);
    }
}
void FindText::operator()(const std::string& text) const {
    const std::shared_ptr<Studio> s = view.lock();
    if (s) {
        (*s).find_text(text);
    }
}
void TransportTick::operator()(gf::FrameTime) const {
    const std::shared_ptr<Studio> s = view.lock();
    if (s) {
        (*s).transport();
    }
}
void Retry::operator()(gf::FrameTime) const {
    const std::shared_ptr<Studio> s = view.lock();
    if (s) {
        (*s).retry();
    }
}
void Step::operator()() const {
    const std::shared_ptr<Studio> s = view.lock();
    if (s) {
        (*s).step();
    }
}
void SheetLaidOut::on_layout() {
    Control::on_layout();
    const std::shared_ptr<Studio> s = view.lock();
    if (s) {
        (*s).sheet_laid_out();
    }
}
void Focus::hover(bool over) const {
    const std::shared_ptr<Studio> s = view.lock();
    if (s) {
        (*s).hover(marsh::parts[index], over);
    }
}
void Focus::operator()(gf::ButtonBase&) const {
    const std::shared_ptr<Studio> s = view.lock();
    if (s) {
        (*s).invoke(marsh::parts[index]);
    }
}
void Focus::operator()(bool checked) const {
    const std::shared_ptr<Studio> s = view.lock();
    if (s) {
        (*s).toggle(marsh::parts[index], checked);
    }
}
void Focus::operator()(double value) const {
    const std::shared_ptr<Studio> s = view.lock();
    if (s) {
        (*s).adjust(marsh::parts[index], value);
    }
}
} // namespace
gf::Control::Ptr studio(bool themed) {
    const std::shared_ptr<Studio> tree = gf::make_control<Studio>(gf::StableId("soundings"), themed);
    (*tree).install(tree);
    return tree;
}
} // namespace marsh
