#include "Flow.hpp"
#include "Lattice.hpp"
#include "Refinement.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <optional>
#include <span>
#include <stdexcept>
#include <stop_token>
#include <utility>
#include <vector>

#ifdef _OPENMP
#include <omp.h>
#endif

namespace flow::lattice
{
// Bouzidi interpolation along the link. Choose all samples before stepping so that
// the streaming loop reads only fluid populations, even in a one-cell gap.
WallLink makeLink(const Grid& d, int wall, int fluid, int q, double fraction)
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

// The equilibrium and the second-order part of a collision share this reconstruction.
// The tensor in m excludes the isotropic pressure rho/3.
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

// Project the mixed third-order Hermite coefficients from the relaxed stress.
// On D3Q19, H_iij = (c_i² - 1/3)c_j and H_kkj both contribute to the same links.
void addThirdOrder(Populations& f, float ux, float uy, float uz, const lattice::WallStress& s)
{
    const float xxy = 2 * ux * s.xy + uy * s.xx, xxz = 2 * ux * s.xz + uz * s.xx;
    const float yyx = 2 * uy * s.xy + ux * s.yy, yyz = 2 * uy * s.yz + uz * s.yy;
    const float zzx = 2 * uz * s.xz + ux * s.zz, zzy = 2 * uz * s.yz + uy * s.zz;

    // Opposite increments preserve even moments. The axial terms cancel the diagonal momentum.
    const auto odd = [&](int q, float value) {
        f[q] += value;
        f[q + 1] -= value;
    };
    odd(1, -0.25f * (yyx + zzx));
    odd(3, -0.25f * (xxy + zzy));
    odd(5, -0.25f * (xxz + yyz));
    const auto plane = [&](int q, float a, float b) {
        odd(q, 0.25f * (a + b));
        odd(q + 2, 0.25f * (a - b));
    };
    plane(7, yyx - 0.5f * zzx, xxy - 0.5f * zzy);
    plane(11, zzx - 0.5f * yyx, xxz - 0.5f * yyz);
    plane(15, zzy - 0.5f * xxy, yyz - 0.5f * xxz);
}
} // namespace

bool lattice::collide(const Populations& in, Populations& out, float tau, float acceleration,
                      WallStress* previous)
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
    WallStress stress{retained * m.xx, retained * m.yy, retained * m.zz,
                      retained * m.xy, retained * m.xz, retained * m.yz};
    if (previous)
    {
        // Near tau = 0.5 the stress can reverse sign almost undamped at each reflection.
        // Time-centre only the non-equilibrium tensor at wall-adjacent fluid sites.
        // A steady stress is a fixed point. Density, momentum and forcing use this step.
        const auto blend = [](float a, float b) { return 0.5f * (a + b); };
        stress = {blend(previous->xx, stress.xx), blend(previous->yy, stress.yy),
                  blend(previous->zz, stress.zz), blend(previous->xy, stress.xy),
                  blend(previous->xz, stress.xz), blend(previous->yz, stress.yz)};
        *previous = stress;
    }

    // Apply the equilibrium difference f_eq(u + du) - f_eq(u) during spin-up.
    m.xx = xx + stress.xx + acceleration * (2 * m.jx + m.rho * acceleration);
    m.yy = yy + stress.yy;
    m.zz = zz + stress.zz;
    m.xy = xy + stress.xy + acceleration * m.jy;
    m.xz = xz + stress.xz + acceleration * m.jz;
    m.yz = yz + stress.yz;
    m.jx += m.rho * acceleration;
    out = reconstruct(m);
    addThirdOrder(out, m.jx * inv, m.jy * inv, m.jz * inv, stress);
    return true;
}

namespace
{
std::vector<WallLink> wallLinks(const Grid& d)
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

struct Level
{
    const Grid& d;
    float tau;
    std::vector<Populations> current, next;
    std::array<int, 19> offsets{};
    std::vector<WallLink> links;
    // Negative for skipped sites, zero for bulk fluid, otherwise a one-based
    // index into wallStress. Each fluid node has one writer regardless of link count.
    std::vector<int> site;
    std::vector<lattice::WallStress> wallStress;

    Level(const Grid& grid, float relaxation, const RefinedGrid* covered = nullptr)
        : d(grid), tau(relaxation), current(d.solid.size(), reconstruct({1, 0, 0, 0, 0, 0, 0, 0, 0, 0})),
          next(current), site(d.solid.size())
    {
        std::ranges::transform(d.solid, site.begin(), [](auto solid) { return solid ? -1 : 0; });
        for (int q = 0; q < 19; ++q)
        {
            const auto c = directions[q];
            offsets[q] = d.index(c.x, c.y, c.z);
        }
        if (!covered)
        {
            links = wallLinks(d);
            for (const auto& link : links)
            {
                if (!site[link.fluid])
                {
                    wallStress.emplace_back();
                    site[link.fluid] = static_cast<int>(wallStress.size());
                }
            }
            return;
        }

        // All solid surfaces are inside the fine block. The coarse prediction needs only
        // its outermost covered layer to interpolate the half-time ghost populations.
        const auto& f = *covered;
        for (int z = 1; z < f.depth() - 1; ++z)
        {
            for (int y = 1; y < f.height() - 1; ++y)
            {
                const int start = d.index(f.x0 + 1, f.y0 + y, f.z0 + z);
                std::fill_n(site.begin() + start, f.width() - 2, -1);
            }
        }
    }

    Vec3 advance(float acceleration, bool outer)
    {
        // Interpolated bounce-back. Write reflected values into unused solid slots
        // before streaming, so each fluid site can pull all its populations unconditionally.
        Vec3 impulse;
        for (std::size_t i = 0; i < links.size();)
        {
            // Round the combined rest correction once per node. Per-link float additions
            // make the result depend on visit order and break mirror symmetry.
            const int fluid = links[i].fluid;
            double rest = current[fluid][0];
            do
            {
                const auto& link = links[i++];
                const double momentum = link.reflect(current, rest);
                const auto c = directions[link.outgoing];
                impulse.x += momentum * c.x;
                impulse.y += momentum * c.y;
                impulse.z += momentum * c.z;
            } while (i < links.size() && links[i].fluid == fluid);
            current[fluid][0] = static_cast<float>(rest);
        }

        // Each z slice owns its output rows and wall history. Any failed collision invalidates the step.
        int invalid = 0;
#ifdef _OPENMP
        const int threads = std::min(8, omp_get_max_threads());
#pragma omp parallel for schedule(static) num_threads(threads) reduction(| : invalid)
#endif
        for (int z = 1; z < d.nz - 1; ++z)
        {
            for (int y = 1; y < d.ny - 1; ++y)
            {
                const int start = d.index(0, y, z);
                for (int i = start + 1; i < start + d.nx - 1; ++i)
                {
                    const int index = site[i];
                    if (index < 0)
                    {
                        continue;
                    }
                    Populations f;
                    for (int q = 0; q < 19; ++q)
                    {
                        f[q] = current[i - offsets[q]][q];
                    }
                    auto* history = index ? &wallStress[index - 1] : nullptr;
                    invalid |= !lattice::collide(f, next[i], tau, acceleration, history);
                }
                if (outer)
                {
                    // A same-step copy reflects a two-step oscillation back towards the fine block.
                    // Average successive interior states to cancel it while preserving steady outflow.
                    // During spin-up use the accelerated state so a uniform flow follows the inlet.
                    const int outlet = start + d.nx - 1;
                    const auto& now = next[outlet - 1];
                    const auto& before = acceleration == 0 ? current[outlet - 1] : now;
                    for (int q = 0; q < 19; ++q)
                    {
                        next[outlet][q] = 0.5f * (now[q] + before[q]);
                    }
                }
            }
        }
        if (invalid)
        {
            throw std::runtime_error("UnstableFlow");
        }
        current.swap(next);

        return impulse;
    }
};

std::vector<Vec3> extractFields(const Domain& d, const Level& base, const std::optional<Level>& fine,
                                double velocityUnit, std::span<double> pressure = {})
{
    std::vector<Vec3> u(d.nodeCount());
    const double pressureScale = airDensity * velocityUnit * velocityUnit / 3;
    const auto extract = [&](const Level& level, std::size_t offset) {
        for (std::size_t i = 0; i < level.current.size(); ++i)
        {
            if (!level.d.solid[i])
            {
                const auto m = moments(level.current[i]);
                u[offset + i] = Vec3{m.jx, m.jy, m.jz} * (velocityUnit / m.rho);
                if (!pressure.empty())
                {
                    pressure[offset + i] = (m.rho - 1.0) * pressureScale;
                }
            }
        }
    };
    extract(base, 0);
    if (!fine)
    {
        return u;
    }

    const auto& f = *d.fine;
    extract(*fine, d.solid.size());
    // Supply meaningful coarse samples inside the patch for existing consumers and
    // centred derivatives at the seam. Never average solid pressure placeholders.
    for (int z = 0; z < f.depth(); ++z)
    {
        for (int y = 0; y < f.height(); ++y)
        {
            for (int x = 0; x < f.width(); ++x)
            {
                const int parent = d.index(f.x0 + x, f.y0 + y, f.z0 + z);
                if (d.solid[parent])
                {
                    continue;
                }
                Vec3 velocity;
                double p = 0;
                int count = 0;
                for (int k = 0; k < 8; ++k)
                {
                    const int child =
                        f.index(2 * x + 1 + (k & 1), 2 * y + 1 + ((k >> 1) & 1), 2 * z + 1 + (k >> 2));
                    if (!f.solid[child])
                    {
                        const auto i = d.solid.size() + child;
                        velocity = velocity + u[i];
                        if (!pressure.empty())
                        {
                            p += pressure[i];
                        }
                        ++count;
                    }
                }
                u[parent] = velocity * 0.125;
                if (!pressure.empty())
                {
                    pressure[parent] = count ? p / count : 0;
                }
            }
        }
    }
    return u;
}
} // namespace

Populations lattice::rescale(const Populations& f, float factor)
{
    // Post-collision non-equilibrium stress scales as (tau - 1) * dt.
    const auto m = moments(f);
    const float inv = 1 / m.rho;
    auto eq = reconstruct({m.rho, m.jx, m.jy, m.jz, m.jx * m.jx * inv, m.jy * m.jy * inv, m.jz * m.jz * inv,
                           m.jx * m.jy * inv, m.jx * m.jz * inv, m.jy * m.jz * inv});
    for (int q = 0; q < 19; ++q)
    {
        eq[q] += factor * (f[q] - eq[q]);
    }
    return eq;
}

bool ViscosityRounding::warning() const
{
    // This heuristic flags a material change in an input parameter. Force accuracy needs a separate check.
    constexpr double limit = 0.05;
    return std::abs(baseError) > limit || (fineError && std::abs(*fineError) > limit);
}

bool Result::dragOscillationWarning() const
{
    // The second difference cancels linear drift. Dividing by four gives the exact
    // amplitude of a step-to-step alternation, even with a sloping baseline.
    double sum = 0;
    std::size_t count = 0;
    for (std::size_t i = 1; i + 1 < forceHistory.size(); ++i)
    {
        const auto& a = forceHistory[i - 1];
        const auto& b = forceHistory[i];
        const auto& c = forceHistory[i + 1];
        if (a.inAverage && b.inAverage && c.inAverage)
        {
            const double oscillation = ((b.drag - a.drag) + (b.drag - c.drag)) * 0.25;
            sum += oscillation * oscillation;
            ++count;
        }
    }
    if (count < 2)
    {
        return false;
    }
    const double amplitude = std::sqrt(sum / count);
    return amplitude > 0.5 * fluctuation && amplitude > 0.05 * std::abs(drag);
}

std::optional<DragDrift> Result::dragDrift() const
{
    const auto count = std::ranges::count_if(forceHistory, &ForceSample::inAverage);
    const auto half = count / 2;
    if (half < 2)
    {
        return std::nullopt;
    }

    double first = 0, second = 0;
    std::ptrdiff_t index = 0;
    for (const auto& sample : forceHistory)
    {
        if (!sample.inAverage)
        {
            continue;
        }
        if (index < half)
        {
            first += sample.drag;
        }
        else if (index >= count - half)
        {
            second += sample.drag;
        }
        ++index;
    }
    first /= half;
    second /= half;
    // Require a material change in mean load and suppress small shifts in a noisy signal.
    const double change = std::abs(second - first);
    return DragDrift{first, second, change > 0.05 * std::abs(drag) && change > 0.5 * fluctuation};
}

bool TimeConvergence::forceStatisticsStable() const
{
    // Absolute coefficient changes remain meaningful when lift or side force crosses zero.
    return meanChange <= coefficientTolerance && deviationChange <= coefficientTolerance;
}

bool TimeConvergence::steady() const
{
    // Repeatable statistics can still describe a fluctuating load or a moving wake.
    return forceStatisticsStable() && peakDeviation <= coefficientTolerance &&
           velocityChange <= velocityTolerance && fluxImbalance <= fluxTolerance;
}

namespace
{
// Visit each physical fluid volume once. Eight fine cells replace a covered parent.
void forEachActiveFluid(const Domain& d, auto visit)
{
    const auto include = [&](const Grid& grid, std::size_t offset, int margin, const RefinedGrid* block) {
        for (int z = margin; z < grid.nz - margin; ++z)
        {
            for (int y = margin; y < grid.ny - margin; ++y)
            {
                for (int x = margin; x < grid.nx - margin; ++x)
                {
                    const int i = grid.index(x, y, z);
                    if (grid.solid[i] || (block && block->covers(x, y, z)))
                    {
                        continue;
                    }
                    visit(offset + i, offset == 0 ? 1.0 : 0.125);
                }
            }
        }
    };
    include(d, 0, 0, d.fine ? &*d.fine : nullptr);
    if (d.fine)
    {
        include(*d.fine, d.solid.size(), 1, nullptr);
    }
}

struct FieldMonitor
{
    std::vector<std::array<float, 3>> previous;
    double previousChange = 0, previousImbalance = 0;

    void sample(const Domain& d, const Level& base, const std::optional<Level>& fine, double inlet,
                TimeConvergence& check)
    {
        // Store one synchronized velocity snapshot in lattice units. Both levels share a velocity scale.
        const bool first = previous.empty();
        if (first)
        {
            previous.resize(d.nodeCount());
        }
        double sum = 0, volume = 0;
        const auto offset = d.solid.size();
        forEachActiveFluid(d, [&](std::size_t i, double weight) {
            const auto m = moments(i < offset ? base.current[i] : fine->current[i - offset]);
            const std::array<float, 3> velocity{m.jx / m.rho, m.jy / m.rho, m.jz / m.rho};
            if (!first)
            {
                for (int k = 0; k < 3; ++k)
                {
                    const double delta = double(velocity[k]) - previous[i][k];
                    sum += weight * delta * delta;
                }
            }
            previous[i] = velocity;
            volume += weight;
        });
        const double change = std::sqrt(sum / volume) / inlet;

        // Outer faces are always coarse. The lateral equilibrium boundaries have zero normal momentum.
        double in = 0, out = 0;
        for (int z = 0; z < d.nz; ++z)
        {
            for (int y = 0; y < d.ny; ++y)
            {
                in += moments(base.current[d.index(0, y, z)]).jx;
                out += moments(base.current[d.index(d.nx - 1, y, z)]).jx;
            }
        }
        const double imbalance = std::abs(in - out) / in;
        if (!std::isfinite(change) || !std::isfinite(imbalance))
        {
            throw std::runtime_error("UnstableFlow");
        }
        check.velocityChange = std::max(previousChange, change);
        check.fluxImbalance = std::max(previousImbalance, imbalance);
        previousChange = change;
        previousImbalance = imbalance;
    }
};

// Each adjacent pair must agree. Keep both fine impulses in their original order.
void compareLoads(TimeConvergence& check, std::span<const Vec3> impulses, double referenceImpulse)
{
    const auto largest = [](Vec3 v) { return std::max({std::abs(v.x), std::abs(v.y), std::abs(v.z)}); };
    const auto count = impulses.size() / 3;
    Vec3 previousMean, previousDeviation;
    check.meanChange = check.deviationChange = check.peakDeviation = 0;
    for (std::size_t i = 0; i < 3; ++i)
    {
        const auto window = impulses.subspan(i * count, count);
        Vec3 sum;
        for (auto force : window)
        {
            sum = sum + force;
        }
        const Vec3 mean = sum * (1.0 / count);
        Vec3 squared;
        for (auto force : window)
        {
            const auto delta = force - mean;
            squared = squared + Vec3{delta.x * delta.x, delta.y * delta.y, delta.z * delta.z};
        }
        const Vec3 deviation{std::sqrt(squared.x / count), std::sqrt(squared.y / count),
                             std::sqrt(squared.z / count)};
        if (i > 0)
        {
            check.meanChange = std::max(check.meanChange, largest(mean - previousMean) / referenceImpulse);
            check.deviationChange =
                std::max(check.deviationChange, largest(deviation - previousDeviation) / referenceImpulse);
        }
        check.peakDeviation = std::max(check.peakDeviation, largest(deviation) / referenceImpulse);
        previousMean = mean;
        previousDeviation = deviation;
    }
}
} // namespace

std::pair<double, double> Result::pressureRange(const Domain& d) const
{
    d.validate();
    if (pressure.size() != d.nodeCount())
    {
        throw std::invalid_argument("FieldSizeMismatch");
    }

    // The inlet corner is always fluid and outside the refinement block.
    double low = pressure.front(), high = low;
    forEachActiveFluid(d, [&](std::size_t i, double) {
        low = std::min(low, pressure[i]);
        high = std::max(high, pressure[i]);
    });
    return {low, high};
}

Result solve(const Domain& d, double speed, std::stop_token stop, Progress report, int maxExtraWindows,
             StopRule rule)
{
    d.validate();
    if (speed != 0 && !(speed >= 0.1 && speed <= 70))
    {
        throw std::invalid_argument("SpeedOutOfRange");
    }
    if (maxExtraWindows < 0 || maxExtraWindows > 18 ||
        (rule != StopRule::WhenSteady && rule != StopRule::AtLimit))
    {
        throw std::invalid_argument("InvalidSettings");
    }
    if (stop.stop_requested())
    {
        return {};
    }
    Result result;
    if (speed == 0)
    {
        result.velocity.resize(d.nodeCount());
        result.pressure.resize(d.nodeCount());
        return result;
    }

    result.reynolds = speed * d.length / kinematicViscosity;
    const int ratio = d.fine ? 2 : 1;
    const int wallResolution = ratio * d.resolution;
    const double dx = d.length / wallResolution;
    // Keep Mach small and match the physical Reynolds number with nu_l = (tau-0.5)/3.
    const float inlet = static_cast<float>(std::min(0.055, 0.12 * result.reynolds / wallResolution));
    const auto relaxation = [&](int resolution) {
        const float tau = static_cast<float>(0.5 + 3 * inlet * resolution / result.reynolds);
        // Rounding to 0.5 removes molecular viscosity from the collision model.
        if (tau <= 0.5f)
        {
            throw std::invalid_argument("InsufficientRelaxationPrecision");
        }
        // Compare molecular viscosities in lattice units before adding eddy viscosity.
        const double target = static_cast<double>(inlet) * resolution / result.reynolds;
        const double stored = (tau - 0.5) / 3;
        return std::pair{tau, (stored - target) / target};
    };
    const auto [tau, baseError] = relaxation(d.resolution);
    result.viscosityRounding = ViscosityRounding{baseError, std::nullopt};
    const double velocityUnit = speed / inlet;
    const double wallStepTime = dx / velocityUnit;
    const double forceUnit = airDensity * dx * dx * velocityUnit * velocityUnit;
    const int targetWallSteps = static_cast<int>(std::ceil(6.0 * wallResolution / std::max(0.015f, inlet)));
    const int nominalSteps = (targetWallSteps + ratio - 1) / ratio;
    const int window = nominalSteps / 6;
    const int stepLimit = nominalSteps + maxExtraWindows * window;
    const int firstSnapshot = nominalSteps - 2 * window;
    TimeConvergence check{window, stepLimit};
    FieldMonitor monitor;
    // The final averaging window is known only after the stopping decision.
    std::vector<Vec3> impulses;
    impulses.reserve(ratio * stepLimit);
    result.dynamicPressure = 0.5 * airDensity * speed * speed;
    const double referenceForce = result.dynamicPressure * d.area;

    Level base(d, tau, d.fine ? &*d.fine : nullptr);
    std::optional<Level> fine;
    std::optional<lattice::Coupling> coupling;
    if (d.fine)
    {
        const auto [fineTau, fineError] = relaxation(wallResolution);
        result.viscosityRounding->fineError = fineError;
        fine.emplace(*d.fine, fineTau);
        coupling.emplace(d, *d.fine, tau, fineTau);
    }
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
    // Sample the same smooth ramp as a uniform grid at the wall resolution.
    // Splitting each coarse increment equally excites an alternating wall impulse.
    const int rampSteps = targetWallSteps / 6;
    const int rampEnd = (rampSteps + ratio - 1) / ratio;
    const auto inletAt = [=](int wallStep) {
        const float t = std::min(1.f, float(wallStep) / rampSteps);
        return inlet * t * t * (3 - 2 * t);
    };
    int previous = 0;
    for (int step = 1; step <= stepLimit; ++step)
    {
        if (stop.stop_requested())
        {
            return {};
        }

        const int wallStep = step * ratio;
        const float start = inletAt(wallStep - ratio);
        const float end = inletAt(wallStep);
        // Fill both alternating boundary buffers with the final inlet state.
        if (step <= rampEnd + 1)
        {
            const auto eq = reconstruct({1, end, 0, 0, end * end, 0, 0, 0, 0, 0});
            for (const int i : farField)
            {
                base.next[i] = eq;
            }
        }

        const auto impulse = base.advance(end - start, true);
        if (fine)
        {
            const float mid = inletAt(wallStep - 1);
            impulses.push_back(fine->advance(mid - start, false));
            if (stop.stop_requested())
            {
                return {};
            }
            // Both fine boundaries use the same prediction before restriction changes
            // the overlapping parents. The second advance swaps in the full-step ghosts.
            coupling->advanceGhosts(base.current, fine->current, fine->next);
            impulses.push_back(fine->advance(end - mid, false));
            coupling->restrictToCoarse(fine->current, base.current);
        }
        else
        {
            impulses.push_back(impulse);
        }

        const int percent = 100 * step / stepLimit;
        if (report && percent > previous && percent < 100)
        {
            previous = percent;
            if (percent == 10 || percent == 48)
            {
                const auto preview = extractFields(d, base, fine, velocityUnit);
                report(percent, &preview);
            }
            else
            {
                report(percent, nullptr);
            }
        }

        if (step >= firstSnapshot && (step - firstSnapshot) % window == 0)
        {
            if (stop.stop_requested())
            {
                return {};
            }
            monitor.sample(d, base, fine, inlet, check);
            if (step >= nominalSteps)
            {
                compareLoads(check, std::span(impulses).last(3 * ratio * window), referenceForce / forceUnit);
                if (rule == StopRule::WhenSteady && check.steady())
                {
                    break;
                }
            }
        }
    }

    if (stop.stop_requested())
    {
        return {};
    }
    monitor = {}; // Release the comparison field before allocating the final fields.
    result.convergence = check;
    result.steps = static_cast<int>(impulses.size()) / ratio;
    const int samples = 2 * ratio * window;
    Vec3 sum;
    double sumSquaredDrag = 0;
    result.forceHistory.reserve(impulses.size());
    for (std::size_t i = 0; i < impulses.size(); ++i)
    {
        const auto force = impulses[i] * forceUnit;
        const bool inAverage = i >= impulses.size() - samples;
        result.forceHistory.push_back({(i + 1) * wallStepTime, force.x, force.y, force.z, inAverage});
        if (inAverage)
        {
            // Preserve the original accumulation order and units even when the window moves.
            sum = sum + impulses[i];
            sumSquaredDrag += impulses[i].x * impulses[i].x;
        }
    }
    const double meanDrag = sum.x / samples;
    result.drag = forceUnit * meanDrag;
    result.sideForce = forceUnit * (sum.y / samples);
    result.lift = forceUnit * (sum.z / samples);
    const double dragVariance = sumSquaredDrag / samples - meanDrag * meanDrag;
    result.fluctuation = forceUnit * std::sqrt(std::max(0.0, dragVariance));
    result.coefficient = result.drag / referenceForce;
    result.liftCoefficient = result.lift / referenceForce;
    result.sideCoefficient = result.sideForce / referenceForce;
    if (result.drag != 0)
    {
        result.liftToDrag = result.lift / result.drag;
    }
    result.pressure.resize(d.nodeCount());
    result.velocity = extractFields(d, base, fine, velocityUnit, result.pressure);
    if (stop.stop_requested())
    {
        return {};
    }
    return result;
}
} // namespace flow
