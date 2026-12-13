#include "../windows.hpp"
#include "euclid.hpp"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <gui_forms/application.hpp>
#include <gui_forms/controls/button.hpp>
#include <gui_forms/controls/check_box.hpp>
#include <gui_forms/event.hpp>
#include <gui_forms/live_surface.hpp>
#include <gui_forms/types/painter/painter.hpp>
#include <gui_forms/window.hpp>
#include <lettering/lettering.hpp>
#include <memory>
#include <stdexcept>
namespace euclid {
namespace gf = gui_forms;
namespace {
class Desk;
struct Command {
    std::weak_ptr<Desk> desk;
    int id;
    void operator()(gf::ButtonBase&) const;
    void operator()(bool) const;
    bool key(std::uint32_t code) const;
};
struct Ready {
    std::weak_ptr<Desk> desk;
    void operator()() const;
};
// Native controls keep the input route, tab order, focus and check state.
// All colored work is painted once on the shared board. The overlay only
// adds keyboard focus so focus can never be mistaken for selection.
template <class Base> class Part final : public Base {
    Command listener;

  public:
    Part(gf::StableId id, Command c, std::string label) : Base(std::move(id), std::move(label)), listener(c) {
        (*this).set_paint_plane(gf::PaintPlane::overlay);
    }
    void on_paint(gf::Painter& p, gf::Rect) override {
        if ((*this).focused_in_surface() && (*this).surface_focus_cue_visible()) {
            const gf::Rect r = (*this).client_rectangle();
            if (r.width > 10 && r.height > 3) {
                p.fill_rect({4, r.height - 2, r.width - 8, 1.6}, gf::Color::rgba(129, 211, 255, 240));
            }
        }
    }
    void on_key_down(gf::KeyEventArgs& k) override {
        if (listener.key(k.physical_key)) {
            k.handled = true;
            return;
        }
        Base::on_key_down(k);
    }
};
using KeyPart = Part<gf::Button>;
using TickPart = Part<gf::CheckBox>;
constexpr int header = 1, panel = 2, work = 4, whole = 7;
int section(int id) { return id < 0 ? 0 : id <= reset ? header : id < vertexA ? panel : work; }
// The desk draws its board on a live surface at device pixels, letters it
// with GUI.Forms text on the overlay plane, and draws only when its
// surface's pacer grants a frame: a change arms the pacer, the grant
// paints the areas that changed, and with nothing pending the pacer
// idles. A covered, minimised or hidden window shows no frame, so the
// pacer grants none and the desk holds no wake.
class Desk final : public gf::Control, public pocket_reference::materials::ProbedScene {
    View view{};
    State model{};
    int activePreset = -1;
    std::shared_ptr<gf::LiveSurface> surface;
    std::unique_ptr<gf::LiveSurfacePacer> pacer;
    std::shared_ptr<material_text::Lettering> lettering;
    std::array<gf::Control::Ptr, count> children{};
    std::array<gf::SubscriptionToken, count> subscriptions{};
    bool syncing = false;
    int w = 0, h = 0, pending = whole;
    std::size_t published = 0, steps = 0;
    static std::shared_ptr<gf::LiveSurface> create() {
        gf::LiveSurfaceDescription d{};
        d.width = slate::width;
        d.height = slate::height;
        d.opaque = true;
        d.pacing = gf::LivePacing::display;
        return gf::LiveSurface::create(d);
    }
    void schedule(int areas) {
        pending |= areas;
        if (pacer && pending) {
            (*pacer).arm();
        }
    }
    void reflect() {
        syncing = true;
        for (int i = 0; i < count; ++i) {
            gf::Control& obj = *children[i];
            obj.visible = !model.empty || i == bare;
            if (i >= circum && i <= grid) {
                static_cast<TickPart&>(obj).checked = model.checked(i);
            }
            if (i == undo) {
                obj.enabled = !model.history.empty();
            }
            if (i == bare) {
                static_cast<KeyPart&>(obj).text = model.empty ? "Return to Euclid" : "Bare board";
            }
        }
        syncing = false;
    }
    Point map(gf::Point p) const {
        const gf::Rect box = client_rectangle();
        return {float(p.x * slate::width / std::max(1., box.width)),
                float(p.y * slate::height / std::max(1., box.height))};
    }
    void copy_frame() {
        if (!pending || !w || !h) {
            return;
        }
        const int areas = pending;
        Box b = {0, 0, slate::width, slate::height};
        if (areas == work) {
            b = {324, 106, slate::width - 324, slate::height - 106};
        }
        if (areas == header) {
            b = {0, 0, slate::width, 106};
        }
        if (areas == panel) {
            b = {0, 106, 324, slate::height - 106};
        }
        gf::LiveSurfaceWriteLease lease = (*surface).try_acquire_write(areas != whole);
        if (!lease) {
            // The window still holds every buffer; the next shown frame
            // posts the pacer again.
            return;
        }
        gf::BorrowedMutableSpan<std::byte> bytes = lease.pixels();
        const std::size_t stride = lease.row_bytes();
        if (stride < 4 * std::size_t(w) || bytes.size() / stride < std::size_t(h)) {
            throw std::runtime_error("Frame dimensions changed");
        }
        if (!lease.held_generation()) {
            b = {0, 0, slate::width, slate::height};
        }
        pending = 0;
        view.paint(model, w, h, b, *lettering);
        (*lettering).set_labels(view.lettering);
        const int l = int(w * b.x / slate::width), r = int(w * (b.x + b.w) / slate::width);
        const int t = int(h * b.y / slate::height), bottom = int(h * (b.y + b.h) / slate::height);
        for (int j = t; j < bottom; ++j) {
            std::memcpy(bytes.data() + stride * j + 4 * l, view.pixels.data() + j * w + l, (r - l) * 4);
        }
        if (!lease.publish({double(l), double(t), double(r - l), double(bottom - t)})) {
            pending = whole;
            return;
        }
        ++published;
    }

  public:
    explicit Desk(gf::StableId id) : Control(std::move(id)), surface(create()) {
        if (!surface) {
            throw std::runtime_error("Missing live surface");
        }
    }
    void install(const std::shared_ptr<Desk>& self) {
        lettering = gf::make_control<material_text::Lettering>(gf::StableId("euclid.lettering"));
        for (int i = 0; i < count; ++i) {
            const Command c{self, i};
            gf::StableId id{std::string(keys[i].id)};
            if (i >= circum && i <= grid) {
                const std::shared_ptr<TickPart> tick =
                    gf::make_control<TickPart>(std::move(id), c, std::string(keys[i].title));
                subscriptions[i] = (*tick).checked_changed().subscribe(c);
                children[i] = tick;
            } else {
                const std::shared_ptr<KeyPart> key =
                    gf::make_control<KeyPart>(std::move(id), c, std::string(keys[i].title));
                subscriptions[i] = (*key).clicked().subscribe(c);
                children[i] = key;
            }
            add_child(children[i]);
        }
        add_child(lettering);
        reflect();
    }
    [[nodiscard]] pocket_reference::materials::SceneProbe probe() const override {
        pocket_reference::materials::SceneProbe p{};
        p.device_width = std::uint32_t(w);
        p.device_height = std::uint32_t(h);
        p.client = client_rectangle();
        p.surface = surface;
        p.lettering = lettering;
        p.labels = (*lettering).labels().size();
        p.steps = steps;
        p.published = published;
        const gf::Rect r = client_rectangle();
        const Point a = model.current.pts[0];
        p.vertex = point_to_window({a.x * r.width / slate::width, a.y * r.height / slate::height});
        return p;
    }
    void on_attached_to_window() override {
        Control::on_attached_to_window();
        gf::Window* const owner = window();
        if (!owner) {
            return;
        }
        if (!(*owner).queue_live_surface_presentation(shared_from_this(), surface)) {
            throw std::runtime_error("Surface registration failed");
        }
        pacer = std::make_unique<gf::LiveSurfacePacer>(surface);
        (*pacer).connect_ready((*owner).dispatcher(), Ready{std::static_pointer_cast<Desk>(shared_from_this())});
        if (pending) {
            (*pacer).arm();
        } else {
            (*pacer).idle();
        }
    }
    void on_detached_from_window() noexcept override {
        // The connection ends with the pacer: no grant posted to the old
        // window runs.
        pacer.reset();
        Control::on_detached_from_window();
    }
    void arrange(gf::Rect r) override {
        arrange_self(r);
        set_child_layout(lettering, {0, 0, r.width, r.height});
        (*lettering).set_mapping(r.width / slate::width, {0, 0});
        for (int i = 0; i < count; ++i) {
            if (model.empty && i != bare) {
                continue;
            }
            const Box b = model.empty ? Box{0, 0, slate::width, slate::height} : model.bounds(i);
            set_child_layout(children[i], {b.x * r.width / slate::width, b.y * r.height / slate::height,
                                           b.w * r.width / slate::width, b.h * r.height / slate::height});
        }
        if (!window() || r.empty()) {
            return;
        }
        const double scale = (*window()).scale();
        const int nx = int(std::clamp(std::round(r.width * scale), 1., 3072.)),
                  ny = int(std::clamp(std::round(r.height * scale), 1., 2048.));
        if (nx != w || ny != h) {
            gf::LiveSurfaceDescription d{};
            d.width = nx;
            d.height = ny;
            d.opaque = true;
            d.pacing = gf::LivePacing::display;
            if (!(*surface).reconfigure(d)) {
                return;
            }
            w = nx;
            h = ny;
            // The first frame at a new size is drawn now, before the
            // window shows it.
            pending = whole;
            copy_frame();
        }
    }
    void on_paint(gf::Painter& p, gf::Rect) override { p.draw_live_surface(surface, client_rectangle()); }
    // A grant from the pacer: the window showed the last frame (or the
    // desk was armed). Draw what is pending; idle when nothing is.
    void step() {
        if (!pacer) {
            return;
        }
        const gf::LivePacingResult plan = (*pacer).plan(gf::FrameClock::now());
        if (plan.outcome != gf::LivePacingOutcome::frame && plan.outcome != gf::LivePacingOutcome::deadline) {
            return;
        }
        ++steps;
        copy_frame();
        if (!pending) {
            (*pacer).idle();
        }
    }
    void invoke(int i) {
        if (syncing || i >= vertexA) {
            return;
        }
        const bool wasEmpty = model.empty;
        model.action(i);
        reflect();
        if (model.empty && !wasEmpty && window()) {
            static_cast<void>((*window()).request_focus(children[bare]));
        }
        invalidate(gf::Dirty::arrange);
        schedule(whole);
    }
    bool key(int i, std::uint32_t code) {
        if (model.empty && (code == gf::PhysicalKey::left || code == gf::PhysicalKey::right)) {
            invoke(code == gf::PhysicalKey::left ? school : stone);
            return true;
        }
        if (model.empty && code == gf::PhysicalKey::escape) {
            invoke(bare);
            return true;
        }
        if (i < vertexA) {
            return false;
        }
        Point d{};
        if (code == gf::PhysicalKey::up) {
            d.y = -4;
        } else if (code == gf::PhysicalKey::down) {
            d.y = 4;
        } else if (code == gf::PhysicalKey::left) {
            d.x = -4;
        } else if (code == gf::PhysicalKey::right) {
            d.x = 4;
        } else {
            return false;
        }
        const Drawing before = model.current;
        if (model.nudge(i - vertexA, d)) {
            model.remember(before);
            reflect();
            invalidate(gf::Dirty::arrange);
            schedule(header | work);
        }
        return true;
    }
    void on_pointer_preview(gf::PointerEvent& e) override {
        Control::on_pointer_preview(e);
        if (model.empty) {
            return;
        }
        const Point p = map(point_from_window(e.position));
        const int id = model.pick(p);
        if (e.action == gf::PointerAction::down) {
            model.pressed = id;
            activePreset = model.current.shape;
            model.begin(id, p);
            schedule(section(id));
        } else if (e.action == gf::PointerAction::move) {
            if (model.drag >= 0) {
                // A move redraws the construction only. The vertex parts
                // are placed again when the drag ends, not per event.
                if (model.move(p)) {
                    if (model.initial.shape >= 0 && model.initial.shape == activePreset) {
                        activePreset = -1;
                        schedule(header);
                    }
                    schedule(work);
                }
            } else if (id != model.hover) {
                const int old = model.hover;
                model.hover = id;
                schedule(section(old) | section(id));
            }
        } else if (e.action == gf::PointerAction::up) {
            const int old = model.pressed;
            model.pressed = -1;
            if (model.drag >= 0) {
                model.move(p);
                model.end();
                reflect();
                invalidate(gf::Dirty::arrange);
                schedule(header | work);
            }
            schedule(section(old));
        }
    }
    void on_mouse_leave() override {
        Control::on_mouse_leave();
        const int old = model.hover;
        model.hover = -1;
        schedule(section(old));
    }
};
void Ready::operator()() const {
    const std::shared_ptr<Desk> d = desk.lock();
    if (d) {
        (*d).step();
    }
}
void Command::operator()(gf::ButtonBase&) const {
    const std::shared_ptr<Desk> d = desk.lock();
    if (d) {
        (*d).invoke(id);
    }
}
void Command::operator()(bool) const {
    const std::shared_ptr<Desk> d = desk.lock();
    if (d) {
        (*d).invoke(id);
    }
}
bool Command::key(std::uint32_t code) const {
    const std::shared_ptr<Desk> d = desk.lock();
    return d && (*d).key(id, code);
}
// The instrument has a fixed metric. Fit it uniformly inside a native
// window, even when its owner makes that window very wide or tall.
class Mount final : public gf::Control, public pocket_reference::materials::ProbedScene {
    std::shared_ptr<Desk> desk;

  public:
    Mount(gf::StableId id, std::shared_ptr<Desk> child) : Control(std::move(id)), desk(std::move(child)) {}
    [[nodiscard]] pocket_reference::materials::SceneProbe probe() const override { return (*desk).probe(); }
    void mount() { add_child(desk); }
    void arrange(gf::Rect r) override {
        arrange_self(r);
        const double unit = std::max(0., std::min(r.width / slate::width, r.height / slate::height));
        const double w = slate::width * unit, h = slate::height * unit;
        set_child_layout(desk, {(r.width - w) / 2, (r.height - h) / 2, w, h});
    }
    void on_paint(gf::Painter& painter, gf::Rect) override {
        painter.fill_rect(client_rectangle(), gf::Color::rgba(15, 27, 24, 255));
    }
};
} // namespace
std::unique_ptr<gf::Window> make_window() {
    const std::shared_ptr<Desk> root = gf::make_control<Desk>(gf::StableId("euclid"));
    (*root).install(root);
    const std::shared_ptr<Mount> mount = gf::make_control<Mount>(gf::StableId("euclid.frame"), root);
    (*mount).mount();
    std::unique_ptr<gf::Window> window = std::make_unique<gf::Window>(mount, gf::Size{1110, 740});
    (*window).perform_layout();
    return window;
}
} // namespace euclid
namespace pocket_reference::materials {
std::unique_ptr<gui_forms::Window> make_euclid() { return euclid::make_window(); }
} // namespace pocket_reference::materials
