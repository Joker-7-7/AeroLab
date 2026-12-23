#pragma once

#include "Flow.hpp"
#include "Lattice.hpp"

#include <span>
#include <vector>

namespace flow::lattice
{
// Cell-centred 2:1 interface. The stencil indices are fixed for the duration of a solve.
class Coupling
{
    struct Ghost
    {
        int fine, coarse, dx, dy, dz;
    };
    struct Parent
    {
        int coarse, firstChild;
    };
    std::vector<Ghost> ghosts_;
    std::vector<Parent> parents_;
    int row_, plane_;
    float scale_;

  public:
    Coupling(const Grid& base, const RefinedGrid& fine, float coarseTau, float fineTau);
    // Replace the boundary at t in fullStep with the prediction at t + dt and
    // interpolate the boundary at t + dt/2 into the other fine buffer.
    // Supply distinct, complete buffers for the grids used to construct the coupling.
    void advanceGhosts(std::span<const Populations> coarse, std::span<Populations> halfStep,
                       std::span<Populations> fullStep) const;
    void restrictToCoarse(std::span<const Populations> fine, std::span<Populations> coarse) const;
};

// Both levels store post-collision populations. Keep density and momentum in lattice units.
Populations rescale(const Populations& f, float factor);
} // namespace flow::lattice
