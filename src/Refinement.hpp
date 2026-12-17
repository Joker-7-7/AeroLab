#pragma once

#include "Lattice.hpp"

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
    // At a half step, interpolate in time against the previous synchronized fine boundary.
    void fillGhosts(std::span<const Populations> coarse, std::span<Populations> fine,
                    std::span<const Populations> previous = {}) const;
    void restrictToCoarse(std::span<const Populations> fine, std::span<Populations> coarse) const;
};

// Both levels store post-collision populations. Keep density and momentum in lattice units.
Populations rescale(const Populations& f, float factor);
} // namespace flow::lattice
