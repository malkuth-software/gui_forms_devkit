#pragma once
#include "geometry.hpp"
namespace nacre::drape {
// The sheet solver: a height field z(x, y) on a regular lattice, relaxed
// toward the minimum of the plate energy
//
//     E(z) = b/2 |lap z|^2 + tension/2 |grad z|^2 + k/2 |z - load|^2
//
// subject to z >= obstacle at every node. The sheet is a graph over the
// plane, so it cannot fold over itself: contact is the projection
// z = max(obstacle, z), and no collision search exists.
//
// The iteration is projected gradient with Nesterov's constant momentum
// for a strongly convex quadratic. With the lattice operators scaled by
// 1/16, the energy's Hessian has its spectrum in [k, L] with
// L = k + tension/2 + b/4 (the five-point Laplacian's bound), so the step
// is 1/L and the momentum (sqrt(L) - sqrt(k)) / (sqrt(L) + sqrt(k)). That
// is the optimal first-order rate: about sqrt(L/k) sweeps per factor e of
// error, against L/k for plain gradient descent (11 against 120 at the
// studio's stiffness 0.30).
//
// `g` is the working box of nodes; the ring of nodes around it is held
// fixed, so a box re-solves locally against the rest of the sheet. `z`
// holds the solution, `trial` the extrapolated point and `lap` scratch;
// all four fields are cols x rows. Each sweep costs two five-point
// stencils per node of the box.
void relax(Box g, int steps, float stiffness, const Field& obstacle, const Field& load, Field& z, Field& trial,
           Field& lap, int cols, int rows);
} // namespace nacre::drape
