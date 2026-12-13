#include "menu.hpp"
#include "geometry.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <gui_forms/animation/animation_timer/animation_timer.hpp>
#include <gui_forms/live_surface.hpp>
#include <gui_forms/types/painter/painter.hpp>
namespace nacre {
namespace gf = gui_forms;
namespace {
class Leaf;
struct Follow {
    std::weak_ptr<Leaf> sheet;
    double y = 0;
    bool nested = false;
    void operator()() const;
    void operator()(const gf::MouseEventArgs&) const { (*this)(); }
    void operator()(gf::PreviewKeyDownEventArgs&) const { (*this)(); }
    void operator()(bool focus) const;
};
struct Dwell {
    std::weak_ptr<Leaf> sheet;
    double row;
    void operator()() const;
    void operator()(gf::PreviewKeyDownEventArgs&) const { (*this)(); }
};
struct Discover {
    std::weak_ptr<Leaf> sheet;
    void operator()(gf::FrameTime now) const;
};
struct Animate {
    std::weak_ptr<Leaf> sheet;
    gf::AnimationTickResult operator()(gf::FrameTime time) const;
};
// The leaf is the first child in painter order, below the real menu
// items. Only the moving impression is republished after opening.
class Leaf final : public gf::Control {
    std::shared_ptr<gf::LiveSurface> pixels;
    std::vector<gf::SubscriptionToken> links;
    gf::AnimationTimer timer;
    gf::FrameTime last{};
    double current = 0, goal = 0;
    float step = 1;
    int w = 0, h = 0;
    std::vector<Color> dry;
    float radius = 14;
    Assembly weight{};
    std::weak_ptr<gf::Control> ownerRoot;
    std::string menu;
    int layer = 0;
    gf::FrameRequestToken discovery;
    gf::FrameTime until{}, openAfter{};
    double overBranch = -1;
    MenuSheet paper;
    std::vector<std::pair<std::weak_ptr<gf::Control>, double>> branches;
    void bake(float width, float height, float scale) {
        step = 1 / scale;
        w = std::clamp(int(std::round(width * scale)), 1, 4096);
        h = std::clamp(int(std::round(height * scale)), 1, 4096);
        dry.resize(w * h);
        gf::LiveSurfaceDescription desc{};
        desc.width = w;
        desc.height = h;
        desc.opaque = true;
        desc.pacing = gf::LivePacing::display;
        pixels = gf::LiveSurface::create(desc);
        std::uint32_t seed = std::uint32_t(gf::FrameClock::now().time_since_epoch().count());
        paper.settle(width, height, layer != 0, seed);
        for (int j = 0; j < h; ++j) {
            for (int i = 0; i < w; ++i) {
                const float x = i * step, y = j * step;
                const Point n = paper.normal_at(x, y);
                const float shade = satin(n.x, n.y) - 8 * bell((height - y) / 2) - 5 * bell((width - x) / 2);
                const float mineral = std::clamp(17 * (n.x - .8f * n.y), -6.f, 6.f);
                const float v = 235 + shade + 10 * (random01(seed) - .5f);
                const int r = std::clamp(int(v + 2 + mineral), 158, 255),
                          g = std::clamp(int(v - .6f * mineral), 158, 255),
                          b = std::clamp(int(v + 3), 158, 255);
                dry[j * w + i] = 0xff000000u | Color(r << 16 | g << 8 | b);
            }
        }
    }
    bool impress(double old, bool initial) {
        if (!pixels) {
            return false;
        }
        gf::LiveSurfaceWriteLease lease = (*pixels).try_acquire_write(!initial);
        if (!lease) {
            return false;
        }
        gf::BorrowedMutableSpan<std::byte> buffer = lease.pixels();
        const std::size_t stride = lease.row_bytes();
        if (stride < std::size_t(w) * 4 || buffer.size() / stride < std::size_t(h)) {
            return false;
        }
        int top = initial ? 0 : std::max(0, int((std::min(old, current) - radius * 1.55) / step));
        int bottom = initial ? h : std::min(h, int((std::max(old, current) + radius * 1.55) / step) + 1);
        weight.origin.y = float(current);
        const Solid& rod = weight.objects.front();
        const Point center = weight.centre(rod);
        for (int j = top; j < bottom; ++j) {
            // The moving load follows the focused control's actual bounds.
            // A rounded end has a different normal from the middle of the rod.
            const float z = (j * step - center.y) / rod.radius.y;
            for (int i = 0; i < w; ++i) {
                const float x = i * step;
                const float lateral = std::max(0.f, std::abs(x - center.x) - rod.radius.x) / rod.radius.y;
                const float d = std::sqrt(z * z + sq(lateral));
                const float tint = smooth((1.13f - d) / .65f);
                const float rise = sat(1 - sq((d - .84f) / .56f));
                const Point n = paper.normal_at(x, j * step);
                const float delta = .215f * rise * rise;
                const float slope = satin(n.x + std::copysign(delta * lateral, x - center.x), n.y + delta * z) -
                                    satin(n.x, n.y);
                const float fade = smooth(x / 9) * smooth(((w - i) * step) / 10);
                const Color v = dry[j * w + i];
                int r = std::clamp(int(float(v >> 16 & 255) + fade * (slope - 47 * tint)), 0, 255);
                int g = std::clamp(int(float(v >> 8 & 255) + fade * (slope - 8 * tint)), 0, 255);
                int b = std::clamp(int(float(v & 255) + fade * (slope - 23 * tint)), 0, 255);
                const Color out = 0xff000000u | Color(r << 16 | g << 8 | b);
                std::memcpy(buffer.data() + stride * j + 4 * i, &out, 4);
            }
        }
        return lease.publish({0, double(top), double(w), double(bottom - top)}) != 0;
    }

  public:
    explicit Leaf(gf::StableId id) : Control(std::move(id)) { set_paint_plane(gf::PaintPlane::overlay); }
    bool hit_test_local(gf::Point) const override { return false; }
    gf::SemanticDescriptor semantic_descriptor() const override { return {}; }
    bool install(const std::shared_ptr<Leaf>& self, const gf::Control::Ptr& panel, float scale) {
        const gf::Rect b = (*panel).requested_bounds();
        if (b.width < 12 || b.height < 12 || !(*panel).child_count()) {
            return false;
        }
        // A popup can be partway through its slide when it first
        // becomes observable. Its rows already have their final layout.
        double height = b.height, inset = 0;
        for (std::size_t i = 0; i < (*panel).child_count(); ++i) {
            const gf::Control::Ptr row = (*panel).child_at(i);
            const gf::Rect r = (*row).requested_bounds();
            const double y = r.y + .5 * r.height;
            if (i == 0) {
                inset = std::max(0., r.y);
                current = goal = y;
                radius = float(r.height) * .47f;
            }
            height = std::max(height, r.y + r.height + inset);
            const gf::SemanticDescriptor desc = (*row).semantic_descriptor();
            bool branch = std::find(desc.actions.begin(), desc.actions.end(), gf::SemanticAction::expand) !=
                          desc.actions.end();
            if (branch) {
                branches.emplace_back(row, y);
                links.push_back((*row).mouse_enter().subscribe(Dwell{self, y}));
                links.push_back((*row).mouse_leave().subscribe(Dwell{self, -1}));
                links.push_back((*row).preview_key_down().subscribe(Dwell{self, -1}));
                links.push_back((*row).mouse_down().subscribe(Follow{self, y, true}));
                links.push_back((*row).preview_key_down().subscribe(Follow{self, y, true}));
            }
            links.push_back((*row).mouse_enter().subscribe(Follow{self, y, branch}));
            links.push_back((*row).focus_observed().subscribe(Follow{self, y, branch}));
        }
        height = std::min(height, 4096.);
        set_requested_bounds({0, 0, b.width, height});
        weight.add({Kind::weight, {float(b.width / 2), 0}, {std::max(1.f, float(b.width / 2) - 17), radius}});
        bake(float(b.width), float(height), scale);
        if (!impress(0, true)) {
            return false;
        }
        (*panel).add_child(self);
        send_to_back();
        (*panel).invalidate(gf::Dirty::layout | gf::Dirty::paint);
        if (std::getenv("STUDIO_STATS")) {
            std::fprintf(stderr, "leaf %d %dx%d\n", layer, w, h);
        }
        return true;
    }
    void on_paint(gf::Painter& p, gf::Rect) override {
        timer.note_painted();
        if (pixels) {
            p.draw_live_surface(pixels, client_rectangle());
        }
    }
    void link(gf::Window& window, std::string_view id, int depth) {
        ownerRoot = window.root();
        menu = id;
        layer = depth;
    }
    // Submenu placement belongs to the command menu. Its dwell clock
    // continues after the selection impression comes to rest. Observe the
    // owner after dispatch, independently of the popup's paint clock.
    void dwell(double row) {
        overBranch = row;
        const gf::Control::Ptr root = ownerRoot.lock();
        if (row >= 0 && root && (*root).attached_window()) {
            const gf::Window& owner = *(*root).attached_window();
            openAfter =
                gf::FrameClock::now() +
                std::chrono::milliseconds(owner.presentation_settings().pointer.menu_show_milliseconds + 22);
        }
    }
    void watch() {
        const gf::Control::Ptr root = ownerRoot.lock();
        if (branches.empty() || !root || !(*root).attached_window()) {
            return;
        }
        gf::Window& host = *(*root).attached_window();
        const gf::FrameTime now = gf::FrameClock::now();
        until =
            now + std::chrono::milliseconds(host.presentation_settings().pointer.menu_show_milliseconds + 150);
        if (!discovery.connected()) {
            discovery =
                host.schedule_ui_timer(*root, std::chrono::milliseconds(22), now + std::chrono::milliseconds(1),
                                       Discover{std::static_pointer_cast<Leaf>(shared_from_this())});
        }
    }
    void discover(gf::FrameTime now) {
        const gf::Control::Ptr root = ownerRoot.lock();
        if (root && (*root).attached_window() && attached_window() &&
            layer + 1 < int(gf::Window::maximum_popup_windows)) {
            for (const std::pair<std::weak_ptr<gf::Control>, double>& item : branches) {
                const gf::Control::Ptr row = item.first.lock();
                if (!row) {
                    continue;
                }
                const gf::SemanticDescriptor d = (*row).semantic_descriptor();
                bool expanded = (unsigned(d.states) & unsigned(gf::SemanticState::expanded)) != 0;
                // Entering a separate host popup can deliver Enter without a
                // subsequent Move. The native dwell starts on Move. If the
                // pointer stayed here and the branch is still closed, issue
                // the row's own Expand once, then let the menu place it.
                if (!expanded && overBranch == item.second && now >= openAfter) {
                    overBranch = -1;
                    expanded = (*row).on_semantic_action(gf::SemanticAction::expand, "");
                    if (!attached_window() || !(*root).attached_window()) {
                        return;
                    }
                }
                if (expanded && dress_menu(*(*root).attached_window(), menu, layer + 1)) {
                    overBranch = -1;
                    follow(item.second, false);
                    discovery.disconnect();
                    return;
                }
            }
        }
        if (now >= until || !attached_window()) {
            discovery.disconnect();
        }
    }
    void follow(double at, bool branch) {
        if (branch) {
            watch();
        }
        if (at == goal) {
            return;
        }
        goal = at;
        if (!timer.started()) {
            last = gf::FrameClock::now();
            timer.start_every_frame(*this, Animate{std::static_pointer_cast<Leaf>(shared_from_this())});
            invalidate(gf::Dirty::paint);
        }
    }
    gf::AnimationTickResult tick(gf::FrameTime now) {
        const double old = current;
        const double dt = std::clamp(std::chrono::duration<double>(now - last).count(), .001, .04);
        last = now;
        current += (goal - current) * (1 - std::exp(-dt / .051));
        if (std::abs(current - goal) < .2) {
            current = goal;
        }
        if (!impress(old, false)) {
            current = old;
            return gf::AnimationTickResult::unchanged;
        }
        invalidate({0, std::max(0., std::min(old, current) - radius * 1.6), double(w) * step,
                    std::abs(old - current) + 3.2 * radius});
        if (current == goal) {
            timer.stop();
        }
        return gf::AnimationTickResult::damaged;
    }
};
void Dwell::operator()() const {
    const std::shared_ptr<Leaf> view = sheet.lock();
    if (view) {
        (*view).dwell(row);
    }
}
void Discover::operator()(gf::FrameTime now) const {
    const std::shared_ptr<Leaf> view = sheet.lock();
    if (view) {
        (*view).discover(now);
    }
}
void Follow::operator()(bool focus) const {
    if (focus) {
        (*this)();
        return;
    }
    const std::shared_ptr<Leaf> view = sheet.lock();
    if (view) {
        (*view).watch();
    }
}
void Follow::operator()() const {
    const std::shared_ptr<Leaf> view = sheet.lock();
    if (view) {
        (*view).follow(y, nested);
    }
}
gf::AnimationTickResult Animate::operator()(gf::FrameTime now) const {
    const std::shared_ptr<Leaf> view = sheet.lock();
    return view ? (*view).tick(now) : gf::AnimationTickResult::unchanged;
}
} // namespace
bool dress_menu(gf::Window& owner, std::string_view id, int depth) {
    gf::Window* popup = owner.popup_window_model(depth);
    gf::Control::Ptr scope = popup ? (*popup).root() : owner.active_focus_scope_root();
    if (!scope) {
        return false;
    }
    const std::string sought = std::string(id) + ".overlay.panel." + std::to_string(depth);
    std::vector<gf::Control::Ptr> list{scope};
    for (std::size_t i = 0; i < list.size(); ++i) {
        const gf::Control::Ptr node = list[i];
        if ((*node).stable_id().value() == sought) {
            for (std::size_t i = 0; i < (*node).child_count(); ++i) {
                if ((*(*node).child_at(i)).stable_id().value() == sought + ".paper") {
                    return true;
                }
            }
            const std::shared_ptr<Leaf> sheet = gf::make_control<Leaf>(gf::StableId(sought + ".paper"));
            (*sheet).link(owner, id, depth);
            return (*sheet).install(sheet, node, float(owner.scale()));
        }
        for (std::size_t j = 0; j < (*node).child_count(); ++j) {
            list.push_back((*node).child_at(j));
        }
    }
    return false;
}
} // namespace nacre
