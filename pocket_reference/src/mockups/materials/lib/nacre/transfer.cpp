#include "transfer.hpp"

#include <cstring>
#include <stdexcept>
namespace nacre {
namespace {
bool whole(const Changes& c) {
    for (int i = 0; i < c.count; ++i) {
        if (c.patches[i].l <= 0 && c.patches[i].t <= 0 && c.patches[i].r >= W && c.patches[i].b >= H) {
            return true;
        }
    }
    return false;
}
} // namespace
void Transfer::resize(const Viewport& v) {
    if (v.width < 1 || v.height < 1 || v.width > 4096 || v.height > 3072) {
        throw std::invalid_argument("device dimensions");
    }
    view = v;
    history = {};
}
bool Transfer::present(gui_forms::LiveSurface& surface, const Changes& changes, std::span<const Color> pixels,
                       Stats& stats) {
    const std::size_t w = std::size_t(view.width), h = std::size_t(view.height);
    if (pixels.size() != w * h) {
        throw std::invalid_argument("unconfigured transfer");
    }
    gui_forms::LiveSurfaceWriteLease lease = surface.try_acquire_write(false);
    if (!lease) {
        return false;
    }
    gui_forms::BorrowedMutableSpan<std::byte> bytes = lease.pixels();
    const std::size_t stride = lease.row_bytes();
    if (lease.width() != unsigned(w) || lease.height() != unsigned(h) || stride < w * 4 ||
        bytes.size() / h < stride) {
        throw std::runtime_error("device layout changed");
    }
    const std::uint64_t held = lease.held_generation(), latest = lease.latest_generation();
    Changes repairs = changes;
    if (!held || held > latest || latest - held > history.size()) {
        repairs.add(page);
    } else {
        for (std::uint64_t i = held; i < latest; ++i) {
            const Record& r = history[(i + 1) % history.size()];
            if (r.generation != i + 1) {
                repairs.add(page);
                break;
            }
            for (int j = 0; j < r.changed.count; ++j) {
                repairs.add(r.changed.patches[j]);
            }
        }
    }
    const Box surfaceBox{0, 0, view.width, view.height};
    if (whole(repairs)) {
        for (std::size_t y = 0; y < h; ++y) {
            std::memcpy(bytes.data() + y * stride, pixels.data() + y * w, w * 4);
        }
        stats.copied += w * h;
    } else {
        for (int i = 0; i < repairs.count; ++i) {
            const Box q = view.device(repairs.patches[i]);
            for (int y = q.t; y < q.b; ++y) {
                std::memcpy(bytes.data() + std::size_t(y) * stride + 4 * std::size_t(q.l),
                            pixels.data() + std::size_t(y) * w + std::size_t(q.l), std::size_t(q.r - q.l) * 4);
            }
            stats.copied += std::size_t(q.area());
        }
    }
    // Repair and damage differ. Only the latter is new to the presenter.
    Box box{};
    if (whole(changes)) {
        box = surfaceBox;
    } else {
        for (int i = 0; i < changes.count; ++i) {
            box = box.unite(view.device(changes.patches[i]));
        }
    }
    const std::uint64_t next =
        lease.publish({double(box.l), double(box.t), double(box.r - box.l), double(box.b - box.t)});
    if (!next) {
        return false;
    }
    history[next % history.size()] = {next, changes};
    return true;
}
} // namespace nacre
