#include "Flow.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <optional>
#include <span>
#include <stdexcept>
#include <utility>
#include <vector>

namespace flow
{
namespace
{
double norm(Vec3 v)
{
    return std::sqrt(v.dot(v));
}
} // namespace

std::vector<double> curlMagnitude(const Grid& d, std::span<const Vec3> u, double speed)
{
    if (u.size() != d.solid.size())
    {
        throw std::invalid_argument("FieldSizeMismatch");
    }
    if (!(speed > 0 && speed <= 70))
    {
        throw std::invalid_argument("InvalidSpeed");
    }
    std::vector<double> curl(u.size());
    const int stride = d.nx * d.ny;
    for (int z = 1; z < d.nz - 1; ++z)
    {
        for (int y = 1; y < d.ny - 1; ++y)
        {
            for (int x = 1; x < d.nx - 1; ++x)
            {
                const int i = d.index(x, y, z);
                if (d.solid[i])
                {
                    continue;
                }
                const Vec3 dx = u[i + 1] - u[i - 1];
                const Vec3 dy = u[i + d.nx] - u[i - d.nx];
                const Vec3 dz = u[i + stride] - u[i - stride];
                curl[i] = norm({dy.z - dz.y, dz.x - dx.z, dx.y - dy.x}) * d.resolution / (2 * speed);
            }
        }
    }
    return curl;
}

namespace
{
struct Field
{
    const Grid& d;
    std::span<const Vec3> u;
    std::span<const double> pressure;
    double speed;
    std::vector<double> curl = curlMagnitude(d, u, speed);

    bool contains(Vec3 p) const
    {
        return p.x >= 1 && p.y >= 1 && p.z >= 1 && p.x < d.nx - 2 && p.y < d.ny - 2 && p.z < d.nz - 2;
    }

    // Interpolate at fractional lattice positions. A streamline must never
    // continue through the interior of a solid voxel.
    bool sample(Vec3 p, Vec3& tangent, double& spin, double& magnitude, double* localPressure = nullptr) const
    {
        if (!contains(p))
        {
            return false;
        }
        const int x = static_cast<int>(p.x), y = static_cast<int>(p.y), z = static_cast<int>(p.z);
        const double fx = p.x - x, fy = p.y - y, fz = p.z - z;
        if (d.solid[d.index(x + (fx >= .5), y + (fy >= .5), z + (fz >= .5))])
        {
            return false;
        }
        Vec3 v;
        spin = 0;
        double weightedPressure = 0, fluidWeight = 0;
        for (int k = 0; k <= 1; ++k)
        {
            for (int j = 0; j <= 1; ++j)
            {
                for (int i = 0; i <= 1; ++i)
                {
                    const double w = (i ? fx : 1 - fx) * (j ? fy : 1 - fy) * (k ? fz : 1 - fz);
                    const int index = d.index(x + i, y + j, z + k);
                    v = v + u[index] * w;
                    spin += curl[index] * w;
                    if (localPressure && !d.solid[index])
                    {
                        weightedPressure += pressure[index] * w;
                        fluidWeight += w;
                    }
                }
            }
        }

        // Pressure is undefined inside walls. The nearest node is fluid, so its weight is positive.
        if (localPressure)
        {
            *localPressure = weightedPressure / fluidWeight;
        }
        magnitude = norm(v);
        if (!std::isfinite(magnitude) || !std::isfinite(spin) || !(magnitude > 0.015 * speed))
        {
            return false;
        }
        tangent = v * (1 / magnitude);
        return true;
    }
};

std::vector<Sample> integrate(const Field& base, const std::optional<Field>& fine, const Frame& frame,
                              Vec3 seed, double distance)
{
    // Keep the trajectory in reference lengths. Select the level independently at the
    // start and midpoint, and never fall back to a coarse fluid cell inside a fine wall.
    const auto select = [&](Vec3 p, Vec3& node) -> const Field& {
        if (fine)
        {
            node = (p - fine->d.origin) * fine->d.resolution;
            if (fine->contains(node))
            {
                return *fine;
            }
        }
        node = (p - base.d.origin) * base.d.resolution;
        return base;
    };
    Vec3 p = seed;
    double travelTime = 0;
    std::vector<Sample> line;
    for (double length = 0; length < distance && p.x <= 3.2 && p.x >= -2.7;)
    {
        Vec3 node, tangent, midpoint;
        double spin = 0, magnitude = 0, localPressure = 0;
        const auto& start = select(p, node);
        if (!start.sample(node, tangent, spin, magnitude, start.pressure.empty() ? nullptr : &localPressure))
        {
            break;
        }
        line.push_back({frame.toWorld(p), spin, travelTime, localPressure, magnitude});
        const double step = 0.32 / start.d.resolution;
        const auto& mid = select(p + tangent * (step / 2), node);
        if (!mid.sample(node, midpoint, spin, magnitude))
        {
            break;
        }
        p = p + midpoint * step;
        travelTime += step * (base.speed / magnitude);
        length += step;
        if (line.size() > 13 && norm(p - seed) < step)
        {
            break;
        }
    }
    return line;
}
} // namespace

Lines trace(const Domain& d, const std::vector<Vec3>& velocity, double speed,
            const std::vector<double>& pressure)
{
    d.validate();
    if (velocity.size() != d.nodeCount() || (!pressure.empty() && pressure.size() != d.nodeCount()))
    {
        throw std::invalid_argument("FieldSizeMismatch");
    }
    if (!(speed >= 0 && speed <= 70))
    {
        throw std::invalid_argument("InvalidSpeed");
    }
    if (speed == 0)
    {
        return {};
    }
    const auto field = [&](const Grid& grid, std::size_t offset) {
        const auto count = grid.solid.size();
        const auto p =
            pressure.empty() ? std::span<const double>{} : std::span(pressure).subspan(offset, count);
        return Field{grid, std::span(velocity).subspan(offset, count), p, speed};
    };
    const auto base = field(d, 0);
    std::optional<Field> fine;
    if (d.fine)
    {
        fine.emplace(field(*d.fine, d.solid.size()));
    }
    Lines lines;
    auto add = [&](Vec3 seed, double distance) {
        auto line = integrate(base, fine, d.surface->frame, seed, distance);
        if (line.size() >= 5)
        {
            lines.push_back(std::move(line));
        }
    };
    for (int y = -2; y <= 2; ++y)
    {
        for (int z = -5; z <= 5; ++z)
        {
            add({-2.65, y * 0.31, z * 0.175 + y * 0.024}, 7.5);
        }
    }

    // Inlet tracers alone cannot enter closed recirculation regions.
    for (int i = 0; i < 12; ++i)
    {
        const double angle = i * std::numbers::pi / 6;
        const double radius = (i % 2 == 0) ? 0.19 : 0.35;
        add({0.77, radius * std::cos(angle), radius * std::sin(angle)}, 3.1);
    }
    return lines;
}
} // namespace flow
