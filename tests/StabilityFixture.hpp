#pragma once

#include "Flow.hpp"
#include "Lattice.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <numbers>
#include <stdexcept>

namespace fixtures
{
// Preserve the prepared domain and any refinement interface for a free-stream control.
inline void removeBody(flow::Domain& domain)
{
    const auto clear = [](flow::Grid& grid) {
        std::ranges::fill(grid.solid, 0);
        grid.wallCuts.clear();
    };
    clear(domain);
    if (domain.fine)
    {
        clear(*domain.fine);
    }
}

struct WaveMeasurement
{
    double start, end, gain, phaseStep;
};

// A periodic 8 x 2 tile, invariant along Z. All 19 directions still stream and collide.
// harmonic is the X harmonic on eight sites. alternate reverses the sign on the second row.
inline WaveMeasurement measureWave(double u, float tau, int harmonic, bool alternate)
{
    using flow::lattice::directions;
    using flow::lattice::Populations;
    constexpr int nx = 8, ny = 2;
    using Tile = std::array<Populations, nx * ny>;
    Tile current;
    const auto advance = [&] {
        Tile next;
        for (int y = 0; y < ny; ++y)
        {
            for (int x = 0; x < nx; ++x)
            {
                Populations incoming;
                for (std::size_t q = 0; q < directions.size(); ++q)
                {
                    const int sx = (x - directions[q].x + nx) % nx;
                    const int sy = (y - directions[q].y + ny) % ny;
                    incoming[q] = current[sy * nx + sx][q];
                }
                if (!flow::lattice::collide(incoming, next[y * nx + x], tau, 0))
                {
                    throw std::runtime_error("Unstable periodic flow");
                }
            }
        }
        current.swap(next);
    };

    std::array<std::complex<double>, nx * ny> phase;
    for (int i = 0; i < nx * ny; ++i)
    {
        const double angle = 2 * std::numbers::pi * harmonic * (i % nx) / nx;
        phase[i] = std::polar(1.0, -angle) * (alternate && i >= nx ? -1.0 : 1.0);
        const double v = 1e-5 * phase[i].real();
        // Unit-density equilibrium, with a small transverse velocity in lattice units.
        for (std::size_t q = 0; q < directions.size(); ++q)
        {
            const auto c = directions[q];
            const double w = 1.0 / (q == 0 ? 3 : q <= 6 ? 18 : 36);
            const double cu = c.x * u + c.y * v;
            current[i][q] = static_cast<float>(w * (1 + 3 * cu + 4.5 * cu * cu - 1.5 * (u * u + v * v)));
        }
    }
    const auto projection = [&] {
        std::complex<double> sum{};
        for (std::size_t i = 0; i < current.size(); ++i)
        {
            double jy = 0;
            for (std::size_t q = 0; q < directions.size(); ++q)
            {
                jy += directions[q].y * current[i][q];
            }
            sum += phase[i] * jy;
        }
        return sum * (2.0 / current.size());
    };

    // Let the initial stress transient decay before measuring growth over 512 steps.
    for (int i = 0; i < 32; ++i)
    {
        advance();
    }
    const auto start = projection();
    advance();
    const auto following = projection();
    for (int i = 1; i < 512; ++i)
    {
        advance();
    }
    const auto end = projection();
    if (!(std::abs(start) > 0) || !(std::abs(following) > 0) || !std::isfinite(std::abs(start)) ||
        !std::isfinite(std::abs(following)) || !std::isfinite(std::abs(end)))
    {
        throw std::runtime_error("Invalid wave projection");
    }
    return {std::abs(start), std::abs(end), std::abs(end / start), std::arg(following / start)};
}
} // namespace fixtures
