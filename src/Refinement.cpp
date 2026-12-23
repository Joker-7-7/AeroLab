#include "Refinement.hpp"
#include "Flow.hpp"
#include "Lattice.hpp"

#include <algorithm>
#include <span>

#ifdef _OPENMP
#include <omp.h>
#endif

namespace flow::lattice
{
Coupling::Coupling(const Grid& d, const RefinedGrid& f, float coarseTau, float fineTau)
    : row_(f.nx), plane_(row_ * f.ny), scale_(0.5f * (fineTau - 1) / (coarseTau - 1))
{
    for (int z = 0; z < f.nz; ++z)
    {
        for (int y = 0; y < f.ny; ++y)
        {
            for (int x = 0; x < f.nx; ++x)
            {
                if (x && y && z && x < f.nx - 1 && y < f.ny - 1 && z < f.nz - 1)
                {
                    continue;
                }
                // Each fine centre is a quarter parent step from the nearest coarse centre.
                const int parent =
                    d.index(f.x0 + (x + 1) / 2 - 1, f.y0 + (y + 1) / 2 - 1, f.z0 + (z + 1) / 2 - 1);
                ghosts_.push_back({f.index(x, y, z), parent, x % 2 ? -1 : 1, y % 2 ? -d.nx : d.nx,
                                   (z % 2 ? -d.ny : d.ny) * d.nx});
            }
        }
    }

    // Only the two overlapping parent layers are read by the next coarse prediction.
    for (int z = 0; z < f.depth(); ++z)
    {
        for (int y = 0; y < f.height(); ++y)
        {
            for (int x = 0; x < f.width(); ++x)
            {
                if (x < 2 || y < 2 || z < 2 || x >= f.width() - 2 || y >= f.height() - 2 ||
                    z >= f.depth() - 2)
                {
                    parents_.push_back(
                        {d.index(f.x0 + x, f.y0 + y, f.z0 + z), f.index(2 * x + 1, 2 * y + 1, 2 * z + 1)});
                }
            }
        }
    }
}

void Coupling::advanceGhosts(std::span<const Populations> coarse, std::span<Populations> halfStep,
                             std::span<Populations> fullStep) const
{
    // Each ghost appears once and owns its slot in both fine buffers.
#ifdef _OPENMP
    const int threads = std::min(8, omp_get_max_threads());
#pragma omp parallel for schedule(static) num_threads(threads)
#endif
    for (int i = 0; i < static_cast<int>(ghosts_.size()); ++i)
    {
        const auto [child, p, dx, dy, dz] = ghosts_[i];
        const auto blend = [](float a, float b) { return a + 0.25f * (b - a); };
        Populations interpolated;
        for (int q = 0; q < 19; ++q)
        {
            const auto row = [&](int j) { return blend(coarse[j][q], coarse[j + dx][q]); };
            const float bottom = blend(row(p), row(p + dy));
            const float top = blend(row(p + dz), row(p + dz + dy));
            interpolated[q] = blend(bottom, top);
        }
        const auto predicted = rescale(interpolated, scale_);
        for (int q = 0; q < 19; ++q)
        {
            halfStep[child][q] = 0.5f * (predicted[q] + fullStep[child][q]);
        }
        fullStep[child] = predicted;
    }
}

void Coupling::restrictToCoarse(std::span<const Populations> fine, std::span<Populations> coarse) const
{
    // Each entry writes one distinct parent. All child samples are read-only.
#ifdef _OPENMP
    const int threads = std::min(8, omp_get_max_threads());
#pragma omp parallel for schedule(static) num_threads(threads)
#endif
    for (int i = 0; i < static_cast<int>(parents_.size()); ++i)
    {
        const auto [parent, p] = parents_[i];
        Populations averaged;
        for (int q = 0; q < 19; ++q)
        {
            const auto pair = [&](int j) { return fine[j][q] + fine[j + 1][q]; };
            averaged[q] =
                0.125f * ((pair(p) + pair(p + row_)) + (pair(p + plane_) + pair(p + plane_ + row_)));
        }
        coarse[parent] = rescale(averaged, 1 / scale_);
    }
}
} // namespace flow::lattice
