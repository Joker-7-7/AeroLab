#pragma once

#include "Flow.hpp"

#include <array>
#include <span>

namespace flow::lattice
{
// D3Q19. Each odd index and the following even one form an opposite pair.
struct Direction
{
    int x, y, z;
};
inline constexpr std::array<Direction, 19> directions{{{0, 0, 0},
                                                       {1, 0, 0},
                                                       {-1, 0, 0},
                                                       {0, 1, 0},
                                                       {0, -1, 0},
                                                       {0, 0, 1},
                                                       {0, 0, -1},
                                                       {1, 1, 0},
                                                       {-1, -1, 0},
                                                       {1, -1, 0},
                                                       {-1, 1, 0},
                                                       {1, 0, 1},
                                                       {-1, 0, -1},
                                                       {1, 0, -1},
                                                       {-1, 0, 1},
                                                       {0, 1, 1},
                                                       {0, -1, -1},
                                                       {0, 1, -1},
                                                       {0, -1, 1}}};

// A solid node is always at least one lattice step from the outer boundaries.
inline void forEachWallLink(const Grid& d, auto visit)
{
    for (int wall = 0; wall < static_cast<int>(d.solid.size()); ++wall)
    {
        if (!d.solid[wall])
        {
            continue;
        }
        for (int q = 1; q < 19; ++q)
        {
            const auto c = directions[q];
            const int fluid = wall - d.index(c.x, c.y, c.z);
            if (!d.solid[fluid])
            {
                visit(wall, fluid, q);
            }
        }
    }
}

using Populations = std::array<float, 19>;

// Post-collision non-equilibrium stress at one fluid node next to a wall.
struct WallStress
{
    float xx = 0, yy = 0, zz = 0, xy = 0, xz = 0, yz = 0;
};

bool collide(const Populations& in, Populations& out, float tau, float acceleration,
             WallStress* previous = nullptr);

struct WallLink
{
    int fluid, wall, outgoing, incoming;
    int first, second, sampleDirection;
    float firstWeight = 0, secondWeight = 0;

    // Reflect into the unused solid slot. Restore the mass difference locally at zero velocity,
    // leaving the momentum transferred to the stationary wall unchanged.
    double reflect(std::span<Populations> field, double& rest) const
    {
        const float incident = field[fluid][outgoing];
        const float a = field[first][sampleDirection];
        const float b = field[second][sampleDirection];
        const float reflected = incident + firstWeight * (a - incident) + secondWeight * (b - incident);
        field[wall][incoming] = reflected;
        rest += double(incident) - reflected;
        return double(incident) + reflected;
    }
};

WallLink makeLink(const Grid& d, int wall, int fluid, int q, double fraction);
} // namespace flow::lattice
