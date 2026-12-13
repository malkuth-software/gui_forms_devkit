#include "drape.hpp"
namespace nacre::drape {
void relax(Box g, int steps, float stiffness, const Field& obstacle, const Field& pressure, Field& z,
           Field& trial, Field& lap, int cols, int rows) {
    const float b = 1 + 30 * stiffness * stiffness, k = .010f, tension = .37f + 1.7f * stiffness * stiffness;
    const float L = k + .5f * tension + .25f * b;
    // .1 is sqrt(k), kept as a literal so the solution's bits stay as captured.
    const float inv = 1 / L, momentum = (std::sqrt(L) - .1f) / (std::sqrt(L) + .1f);
    const Box inner{1, 1, cols - 1, rows - 1};
    g = g.crop(inner);
    const Box band = g.grow(1).crop(inner);

    for (int n = 0; n < steps; ++n) {
        for (int j = band.t; j < band.b; ++j) {
            for (int a = j * cols + band.l; a < j * cols + band.r; ++a) {
                lap[a] =
                    (trial[a - 1] + trial[a + 1] + trial[a - cols] + trial[a + cols] - 4 * trial[a]) * .0625f;
            }
        }
        for (int j = g.t; j < g.b; ++j) {
            for (int a = j * cols + g.l; a < j * cols + g.r; ++a) {
                float d = (lap[a - 1] + lap[a + 1] + lap[a - cols] + lap[a + cols] - 4 * lap[a]) * .0625f;
                float next = std::max(
                    obstacle[a], trial[a] + inv * (tension * lap[a] - b * d + k * (pressure[a] - trial[a])));
                trial[a] = next + momentum * (next - z[a]);
                z[a] = next;
            }
        }
    }
}
} // namespace nacre::drape
