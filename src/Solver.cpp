#include "Flow.hpp"
#include "Lattice.hpp"

#include <algorithm>
#include <cmath>
#include <span>
#include <stdexcept>

#ifdef _OPENMP
#include <omp.h>
#endif

namespace flow::lattice
{
// Bouzidi interpolation along the link. Choose all samples before stepping so that
// the streaming loop reads only fluid populations, even in a one-cell gap.
WallLink makeLink(const Domain& d, int wall, int fluid, int q, double fraction)
{
    const int opposite = q % 2 ? q + 1 : q - 1;
    WallLink link{fluid, wall, q, opposite, fluid, fluid, q};
    if (fraction == 0.5 || !(fraction > 0 && fraction <= 1))
    {
        return link;
    }

    const auto c = directions[q];
    const auto upstream = [&](int steps) {
        const int x = fluid % d.nx - steps * c.x;
        const int y = fluid / d.nx % d.ny - steps * c.y;
        const int z = fluid / (d.nx * d.ny) - steps * c.z;
        if (x < 0 || x >= d.nx || y < 0 || y >= d.ny || z < 0 || z >= d.nz)
        {
            return -1;
        }
        const int i = d.index(x, y, z);
        return d.solid[i] ? -1 : i;
    };

    const int next = upstream(1);
    if (fraction < 0.5)
    {
        // Interpolate outgoing populations before reflection.
        if (next < 0)
        {
            return link;
        }
        link.first = next;
        const int far = upstream(2);
        if (far < 0)
        {
            link.firstWeight = float(1 - 2 * fraction);
        }
        else
        {
            link.second = far;
            link.firstWeight = float(1 - 4 * fraction * fraction);
            link.secondWeight = float(-fraction * (1 - 2 * fraction));
        }
    }
    else
    {
        // Interpolate in the return direction after reflection.
        link.sampleDirection = opposite;
        if (next < 0)
        {
            link.firstWeight = float(1 - 0.5 / fraction);
        }
        else
        {
            link.second = next;
            link.firstWeight = float((2 * fraction - 1) / fraction);
            link.secondWeight = float((1 - 2 * fraction) / (1 + 2 * fraction));
        }
    }
    return link;
}
} // namespace flow::lattice

namespace flow
{
namespace
{
using lattice::directions;
using lattice::Populations;
using lattice::WallLink;

struct Moments
{
    float rho, jx, jy, jz;
    float xx, yy, zz, xy, xz, yz;
};

Moments moments(const Populations& f)
{
    // Pair sums are even moments, differences are odd moments.
    const float x = f[1] + f[2], y = f[3] + f[4], z = f[5] + f[6];
    const float xy = f[7] + f[8], xmy = f[9] + f[10];
    const float xz = f[11] + f[12], xmz = f[13] + f[14];
    const float yz = f[15] + f[16], ymz = f[17] + f[18];
    const float a = f[7] - f[8], b = f[9] - f[10];
    const float c = f[11] - f[12], d = f[13] - f[14];
    const float e = f[15] - f[16], g = f[17] - f[18];
    return {f[0] + (x + y + z) + ((xy + xmy) + (xz + xmz) + (yz + ymz)),
            f[1] - f[2] + (a + b) + (c + d),
            f[3] - f[4] + (a - b) + (e + g),
            f[5] - f[6] + (c - d) + (e - g),
            x + (xy + xmy) + (xz + xmz),
            y + (xy + xmy) + (yz + ymz),
            z + (xz + xmz) + (yz + ymz),
            xy - xmy,
            xz - xmz,
            yz - ymz};
}

// Reconstruct the Hermite expansion through second order. The tensor in m
// excludes the isotropic pressure rho/3. Higher non-equilibrium modes are discarded.
Populations reconstruct(const Moments& m)
{
    const float base = m.rho - 1.5f * (m.xx + m.yy + m.zz);
    Populations out;
    out[0] = base / 3;
    auto pair = [&](int i, float j, float stress, float weight) {
        const float even = base + 4.5f * stress;
        out[i] = weight * (even + 3 * j);
        out[i + 1] = weight * (even - 3 * j);
    };
    constexpr float axis = 1.f / 18, diagonal = 1.f / 36;
    pair(1, m.jx, m.xx, axis);
    pair(3, m.jy, m.yy, axis);
    pair(5, m.jz, m.zz, axis);
    pair(7, m.jx + m.jy, m.xx + m.yy + 2 * m.xy, diagonal);
    pair(9, m.jx - m.jy, m.xx + m.yy - 2 * m.xy, diagonal);
    pair(11, m.jx + m.jz, m.xx + m.zz + 2 * m.xz, diagonal);
    pair(13, m.jx - m.jz, m.xx + m.zz - 2 * m.xz, diagonal);
    pair(15, m.jy + m.jz, m.yy + m.zz + 2 * m.yz, diagonal);
    pair(17, m.jy - m.jz, m.yy + m.zz - 2 * m.yz, diagonal);
    return out;
}

bool collide(const Populations& in, Populations& out, float tau, float acceleration)
{
    auto m = moments(in);
    if (!(m.rho > 0.7f && m.rho < 1.3f))
    {
        return false;
    }
    const float inv = 1 / m.rho;
    const float p = m.rho / 3;
    const float xx = m.jx * m.jx * inv, yy = m.jy * m.jy * inv, zz = m.jz * m.jz * inv;
    const float xy = m.jx * m.jy * inv, xz = m.jx * m.jz * inv, yz = m.jy * m.jz * inv;
    m.xx -= p + xx;
    m.yy -= p + yy;
    m.zz -= p + zz;
    m.xy -= xy;
    m.xz -= xz;
    m.yz -= yz;

    // Local Smagorinsky eddy viscosity from the non-equilibrium momentum flux.
    constexpr float cs = 0.16f;
    const float norm =
        std::sqrt(m.xx * m.xx + m.yy * m.yy + m.zz * m.zz + 2 * (m.xy * m.xy + m.xz * m.xz + m.yz * m.yz));
    const float tauEff = 0.5f * (tau + std::sqrt(tau * tau + 18 * std::sqrt(2.f) * cs * cs * norm * inv));
    const float retained = 1 - 1 / tauEff;
    // Apply the equilibrium difference f_eq(u + du) - f_eq(u) during spin-up.
    m.xx = xx + retained * m.xx + acceleration * (2 * m.jx + m.rho * acceleration);
    m.yy = yy + retained * m.yy;
    m.zz = zz + retained * m.zz;
    m.xy = xy + retained * m.xy + acceleration * m.jy;
    m.xz = xz + retained * m.xz + acceleration * m.jz;
    m.yz = yz + retained * m.yz;
    m.jx += m.rho * acceleration;
    out = reconstruct(m);
    return true;
}

std::vector<WallLink> wallLinks(const Domain& d)
{
    std::vector<WallLink> links;
    links.reserve(d.wallCuts.size());
    auto cut = d.wallCuts.begin();
    lattice::forEachWallLink(d, [&](int wall, int fluid, int q) {
        double fraction = 0.5;
        // Match by node and direction since a caller can edit the mask after preparation.
        while (cut != d.wallCuts.end() && (cut->wall < wall || (cut->wall == wall && cut->direction < q)))
        {
            ++cut;
        }
        if (cut != d.wallCuts.end() && cut->wall == wall && cut->direction == q)
        {
            fraction = cut->fraction;
            ++cut;
        }
        links.push_back(lattice::makeLink(d, wall, fluid, q, fraction));
    });
    std::ranges::sort(links, {}, &WallLink::fluid);
    return links;
}

std::vector<Vec3> extractFields(const Domain& d, const std::vector<Populations>& f, double velocityUnit,
                                std::span<double> pressure = {})
{
    std::vector<Vec3> u(f.size());
    // D3Q19 has c_s^2 = 1/3 and the imposed free-stream density is 1 in lattice units.
    const double pressureScale = airDensity * velocityUnit * velocityUnit / 3;
    for (size_t i = 0; i < f.size(); ++i)
    {
        if (!d.solid[i])
        {
            const auto m = moments(f[i]);
            u[i] = Vec3{m.jx, m.jy, m.jz} * (velocityUnit / m.rho);
            if (!pressure.empty())
            {
                pressure[i] = (m.rho - 1.0) * pressureScale;
            }
        }
    }
    return u;
}
} // namespace

Result solve(const Domain& d, double speed, std::stop_token stop, Progress report)
{
    d.validate();
    if (speed != 0 && !(speed >= 0.1 && speed <= 70))
    {
        throw std::invalid_argument("SpeedOutOfRange");
    }
    if (stop.stop_requested())
    {
        return {};
    }
    Result result;
    if (speed == 0)
    {
        result.velocity.resize(d.solid.size());
        result.pressure.resize(d.solid.size());
        return result;
    }

    result.reynolds = speed * d.length / kinematicViscosity;
    const double dx = d.length / d.resolution;
    // Keep Mach small and match the physical Reynolds number with nu_l = (tau-0.5)/3.
    const float inlet = static_cast<float>(std::min(0.055, 0.12 * result.reynolds / d.resolution));
    const float tau = static_cast<float>(0.5 + 3 * inlet * d.resolution / result.reynolds);
    const double velocityUnit = speed / inlet;
    const double forceUnit = airDensity * dx * dx * velocityUnit * velocityUnit;
    const int steps = static_cast<int>(std::ceil(6.0 * d.resolution / std::max(0.015f, inlet)));
    const int averaging = 2 * (steps / 6);

    const auto rest = reconstruct({1, 0, 0, 0, 0, 0, 0, 0, 0, 0});
    std::vector<Populations> current(d.solid.size(), rest), next = current;
    std::vector<int> farField;
    for (int z = 0; z < d.nz; ++z)
    {
        for (int y = 0; y < d.ny; ++y)
        {
            for (int x = 0; x < d.nx; ++x)
            {
                if (!x || !y || !z || y == d.ny - 1 || z == d.nz - 1)
                {
                    farField.push_back(d.index(x, y, z));
                }
            }
        }
    }
    const int rampSteps = steps / 6;
    std::array<int, 19> offsets{};
    for (int q = 0; q < 19; ++q)
    {
        const auto c = directions[q];
        offsets[q] = d.index(c.x, c.y, c.z);
    }
    const auto links = wallLinks(d);
    Vec3 sum;
    double sumSquaredDrag = 0;
    float previousInlet = 0;
    int previous = 0;
#ifdef _OPENMP
    const int threads = std::min(8, omp_get_max_threads());
#endif
    for (int step = 1; step <= steps; ++step)
    {
        if (stop.stop_requested())
        {
            return {};
        }

        // A sudden start excites a slowly decaying odd/even pressure mode at the wall.
        float acceleration = 0;
        if (step <= rampSteps + 1)
        {
            const float t = std::min(1.f, float(step) / rampSteps);
            const float u = inlet * t * t * (3 - 2 * t);
            acceleration = u - previousInlet;
            previousInlet = u;
            const auto eq = reconstruct({1, u, 0, 0, u * u, 0, 0, 0, 0, 0});
            for (const int i : farField)
            {
                next[i] = eq;
            }
        }

        // Interpolated bounce-back. Write reflected values into unused solid slots
        // before streaming, so each fluid site can pull all its populations unconditionally.
        const bool measure = step > steps - averaging;
        Vec3 impulse;
        for (size_t i = 0; i < links.size();)
        {
            // Round the combined rest correction once per node. Per-link float additions
            // make the result depend on visit order and break mirror symmetry.
            const int fluid = links[i].fluid;
            double rest = current[fluid][0];
            do
            {
                const auto& link = links[i++];
                const double momentum = link.reflect(current, rest);
                if (measure)
                {
                    const auto c = directions[link.outgoing];
                    impulse.x += momentum * c.x;
                    impulse.y += momentum * c.y;
                    impulse.z += momentum * c.z;
                }
            } while (i < links.size() && links[i].fluid == fluid);
            current[fluid][0] = static_cast<float>(rest);
        }
        if (measure)
        {
            sum = sum + impulse;
            sumSquaredDrag += impulse.x * impulse.x;
        }

        // Equilibrium at inlet and far sides. Zero streamwise gradient at outlet.
        int invalid = 0;
#ifdef _OPENMP
#pragma omp parallel for schedule(static) num_threads(threads) reduction(| : invalid)
#endif
        for (int z = 1; z < d.nz - 1; ++z)
        {
            for (int y = 1; y < d.ny - 1; ++y)
            {
                const int start = d.index(0, y, z);
                for (int i = start + 1; i < start + d.nx - 1; ++i)
                {
                    if (d.solid[i])
                    {
                        continue;
                    }
                    Populations f;
                    for (int q = 0; q < 19; ++q)
                    {
                        f[q] = current[i - offsets[q]][q];
                    }
                    invalid |= !collide(f, next[i], tau, acceleration);
                }
                next[start + d.nx - 1] = next[start + d.nx - 2];
            }
        }
        if (invalid)
        {
            throw std::runtime_error("UnstableFlow");
        }
        current.swap(next);

        const int percent = 100 * step / steps;
        if (report && percent > previous && percent < 100)
        {
            previous = percent;
            if (percent == 10 || percent == 48)
            {
                const auto preview = extractFields(d, current, velocityUnit);
                report(percent, &preview);
            }
            else
            {
                report(percent, nullptr);
            }
        }
    }

    const double meanDrag = sum.x / averaging;
    result.drag = forceUnit * meanDrag;
    result.sideForce = forceUnit * (sum.y / averaging);
    result.lift = forceUnit * (sum.z / averaging);
    const double dragVariance = sumSquaredDrag / averaging - meanDrag * meanDrag;
    result.fluctuation = forceUnit * std::sqrt(std::max(0.0, dragVariance));
    result.dynamicPressure = 0.5 * airDensity * speed * speed;
    const double referenceForce = result.dynamicPressure * d.area;
    result.coefficient = result.drag / referenceForce;
    result.liftCoefficient = result.lift / referenceForce;
    result.sideCoefficient = result.sideForce / referenceForce;
    if (result.drag != 0)
    {
        result.liftToDrag = result.lift / result.drag;
    }
    result.pressure.resize(d.solid.size());
    result.velocity = extractFields(d, current, velocityUnit, result.pressure);
    result.steps = steps;
    return result;
}
} // namespace flow
