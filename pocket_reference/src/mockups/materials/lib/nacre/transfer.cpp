#include "transfer.hpp"

#include <cstring>
#include <stdexcept>
namespace nacre {
namespace {
Box project(Box b, int w, int h) {
    // The device filter has a finite footprint on both sides of a pixel.
    b = b.grow(std::max({5, (4 * W + w - 1) / w, (4 * H + h - 1) / h})).crop(page);
    return {b.l * w / W, b.t * h / H, (b.r * w + W - 1) / W, (b.b * h + H - 1) / H};
}
} // namespace
#include "../../web/scale.inc"
void Transfer::resize(int w, int h) {
    if (w < 1 || h < 1 || w > 4096 || h > 3072) {
        throw std::invalid_argument("device dimensions");
    }
    axis(u, W, w);
    axis(v, H, h);
    width = w;
    height = h;
    device.resize(w * h);
    intermediate.resize(W * h);
    last.clear();
    last.resize(W * H);
    history = {};
}
Changes Transfer::scale(std::span<const Color> source, const Changes& proposed, Stats& stats) {
    Changes changed{};
    if (source.size() != W * H || !width) {
        throw std::invalid_argument("unconfigured resample");
    }
    // Compare final ink, after quantization. Small movements on a flat
    // shoulder often change only a handful of samples. Trim each band
    // before scheduling either resampling pass or repairing a lease.
    for (int n = 0; n < proposed.count; ++n) {
        const Box b = proposed.patches[n];
        if (b.area() > W * H / 3) {
            for (int y = b.t; y < b.b; ++y) {
                std::copy_n(source.data() + y * W + b.l, b.r - b.l, last.data() + y * W + b.l);
            }
            changed.add(b);
            continue;
        }
        for (int j = b.t; j < b.b; j += 48) {
            const int bottom = std::min(b.b, j + 48);
            Box actual{};
            for (int y = j; y < bottom; ++y) {
                const Color* a = source.data() + y * W;
                Color* old = last.data() + y * W;
                if (!std::memcmp(a + b.l, old + b.l, 4 * (b.r - b.l))) {
                    continue;
                }
                int l = b.l, r = b.r;
                while (l + 16 < r && !std::memcmp(a + l, old + l, 64)) {
                    l += 16;
                }
                while (r - 16 > l && !std::memcmp(a + r - 16, old + r - 16, 64)) {
                    r -= 16;
                }
                std::copy_n(a + l, r - l, old + l);
                actual = actual.unite({l, y, r, y + 1});
            }
            changed.add(actual);
        }
    }
    // Reuse the two filters at every position. A zero-slope shear is a
    // one-axis resample. Offsets keep the phase of the original viewport.
    for (int i = 0; i < changed.count; ++i) {
        const Box b = changed.patches[i], q = project(b, width, height);
        for (int y = q.t; y < q.b; ++y) {
            for (int x = b.l; x < b.r; ++x) {
                intermediate[y * W + x] = filter(source.data() + x + v[y].start * W, W, v[y]);
            }
        }
        stats.scaled += (b.r - b.l) * (q.b - q.t);
    }
    for (int i = 0; i < changed.count; ++i) {
        const Box q = project(changed.patches[i], width, height);
        for (int y = q.t; y < q.b; ++y) {
            for (int x = q.l; x < q.r; ++x) {
                device[y * width + x] = filter(intermediate.data() + y * W + u[x].start, 1, u[x]);
            }
        }
        stats.scaled += q.area();
    }
    return changed;
}
bool Transfer::present(gui_forms::LiveSurface& surface, const Changes& changes, Stats& stats) {
    gui_forms::LiveSurfaceWriteLease lease = surface.try_acquire_write(false);
    if (!lease) {
        return false;
    }
    gui_forms::BorrowedMutableSpan<std::byte> bytes = lease.pixels();
    const std::size_t stride = lease.row_bytes();
    if (lease.width() != unsigned(width) || lease.height() != unsigned(height) ||
        stride < std::size_t(width) * 4 || bytes.size() / height < stride) {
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
    for (int i = 0; i < repairs.count; ++i) {
        Box q = project(repairs.patches[i], width, height);
        for (int y = q.t; y < q.b; ++y) {
            std::memcpy(bytes.data() + y * stride + 4 * q.l, device.data() + y * width + q.l, (q.r - q.l) * 4);
        }
        stats.copied += q.area();
    }
    // Repair and damage differ. Only the latter is new to the presenter.
    Box box{};
    for (int i = 0; i < changes.count; ++i) {
        box = box.unite(project(changes.patches[i], width, height));
    }
    std::uint64_t next =
        lease.publish({double(box.l), double(box.t), double(box.r - box.l), double(box.b - box.t)});
    if (!next) {
        return false;
    }
    history[next % history.size()] = {next, changes};
    return true;
}
} // namespace nacre
