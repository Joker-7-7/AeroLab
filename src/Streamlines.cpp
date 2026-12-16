#include "Flow.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace flow
{
namespace
{
double norm(Vec3 v)
{
    return std::sqrt(v.dot(v));
}

std::vector<double> curlMagnitude(const Domain& d, const std::vector<Vec3>& u, double speed)
{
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

struct Field
{
    const Domain& d;
    const std::vector<Vec3>& u;
    const std::vector<double>& curl;
    const std::vector<double>& pressure;
    double speed;

    // Interpolate at fractional lattice positions. A streamline must never
    // continue through the interior of a solid voxel.
    bool sample(Vec3 p, Vec3& tangent, double& spin, double& magnitude, double* localPressure = nullptr) const
    {
        if (!(p.x >= 1 && p.y >= 1 && p.z >= 1 && p.x < d.nx - 2 && p.y < d.ny - 2 && p.z < d.nz - 2))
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

    std::vector<Sample> integrate(Vec3 seed, double distance) const
    {
        constexpr double step = 0.32;
        Vec3 p = (seed - d.origin) * d.resolution;
        double travelTime = 0;
        std::vector<Sample> line;
        for (int i = 0; i * step < distance * d.resolution; ++i)
        {
            Vec3 tangent, midpoint;
            double spin = 0, magnitude = 0, localPressure = 0;
            if (!sample(p, tangent, spin, magnitude, pressure.empty() ? nullptr : &localPressure))
            {
                break;
            }
            const auto local = d.position(p);
            if (local.x > 3.2 || local.x < -2.7)
            {
                break;
            }
            line.push_back({d.surface->frame.toWorld(local), spin, travelTime, localPressure});
            if (!sample(p + tangent * (step / 2), midpoint, spin, magnitude))
            {
                break;
            }
            p = p + midpoint * step;
            travelTime += (step / d.resolution) * (speed / magnitude);
            if (i > 12 &&
                norm(d.surface->frame.toWorld(d.position(p)) - line.front().point) < step / d.resolution)
            {
                break;
            }
        }
        return line;
    }
};
} // namespace

Lines trace(const Domain& d, const std::vector<Vec3>& velocity, double speed,
            const std::vector<double>& pressure)
{
    d.validate();
    if (velocity.size() != d.solid.size() || (!pressure.empty() && pressure.size() != d.solid.size()))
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
    const auto curl = curlMagnitude(d, velocity, speed);
    const Field field{d, velocity, curl, pressure, speed};
    Lines lines;
    auto add = [&](Vec3 seed, double distance) {
        auto line = field.integrate(seed, distance);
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
