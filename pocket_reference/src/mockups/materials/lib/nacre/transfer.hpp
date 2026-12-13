#pragma once
#include "geometry.hpp"
#include <gui_forms/live_surface.hpp>
namespace nacre {
// A cached separable resample. Keep the first pass; only redo changed
// source rows and changed output columns. Both passes retain the global
// sampling phase, even when a dirty rectangle starts between samples.
class Transfer final {
    int width = 0, height = 0;
    struct Sample {
        int start;
        std::array<float, 4> weight;
    };
    std::vector<Sample> u, v;
    static void axis(std::vector<Sample>& out, int source, int target);
    static Color filter(const Color* at, int step, const Sample& s);
    std::vector<Color> intermediate, device, last;
    struct Record {
        std::uint64_t generation = 0;
        Changes changed;
    };
    std::array<Record, 8> history{};

  public:
    Transfer() = default;
    Transfer(const Transfer&) = delete;
    Transfer& operator=(const Transfer&) = delete;
    ~Transfer();
    void resize(int w, int h);
    Changes scale(std::span<const Color> source, const Changes& changed, Stats& stats);
    bool present(gui_forms::LiveSurface& surface, const Changes& changes, Stats& stats);
    [[nodiscard]] std::span<const Color> pixels() const& { return device; }
    std::span<const Color> pixels() const&& = delete;
};
} // namespace nacre
