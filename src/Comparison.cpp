#include "Comparison.hpp"
#include "AngleStudy.hpp"
#include "GridStudy.hpp"

#include <cmath>
#include <cstddef>
#include <optional>
#include <stdexcept>

namespace flow
{
namespace
{
MetricChange change(std::optional<double> a, std::optional<double> b, bool comparable, bool relative)
{
    MetricChange result{a, b, {}, {}};
    if ((a && !std::isfinite(*a)) || (b && !std::isfinite(*b)))
    {
        throw std::runtime_error("UnstableFlow");
    }
    if (comparable && a && b)
    {
        result.delta = *b - *a;
        if (!std::isfinite(*result.delta))
        {
            throw std::runtime_error("UnstableFlow");
        }
        if (relative && *a != 0)
        {
            result.relative = *result.delta / std::abs(*a);
            if (!std::isfinite(100 * *result.relative))
            {
                throw std::runtime_error("UnstableFlow");
            }
        }
    }
    return result;
}

ComparisonPoint comparePoint(AngleSample a, AngleSample b, bool comparable)
{
    ComparisonPoint point{a, b, {}};
    // Use the same near-zero band as grid studies. Changing the display area must not change
    // which force percentages are meaningful.
    constexpr double minimumScale = 0.1;
    for (std::size_t i = 0; i < a.grid.forces.size(); ++i)
    {
        const bool relative = std::abs(a.grid.coefficients[i]) >= minimumScale;
        point.metrics[i] = change(a.grid.forces[i], b.grid.forces[i], comparable, relative);
        point.metrics[i + 3] = change(a.coefficients[i], b.coefficients[i], comparable, relative);
    }
    const auto ratio = a.grid.liftToDrag;
    point.metrics[6] =
        change(ratio, b.grid.liftToDrag, comparable, ratio && std::abs(*ratio) >= minimumScale);
    return point;
}
} // namespace

Comparison compareRuns(const RunSnapshot& a, const RunSnapshot& b, double referenceArea)
{
    const auto& x = a.settings;
    const auto& y = b.settings;
    Comparison result{};
    result.speedMismatch = x.speed != y.speed;
    result.gridMismatch = x.resolution != y.resolution || x.refine != y.refine ||
                          x.tunnel.length != y.tunnel.length || x.tunnel.width != y.tunnel.width;
    result.durationMismatch = x.maxExtraWindows != y.maxExtraWindows;
    result.directionMismatch = x.azimuth != y.azimuth || x.elevation != y.elevation;
    const bool compatible = !result.speedMismatch && !result.gridMismatch && !result.durationMismatch;
    const auto sample = [referenceArea](const GridSample& grid, double speed, double azimuth,
                                        double elevation) {
        return AngleSample{azimuth, elevation, grid,
                           grid.coefficientsFor(referenceForce(speed, referenceArea))};
    };
    result.main = comparePoint(sample(a.result, x.speed, x.azimuth, x.elevation),
                               sample(b.result, y.speed, y.azimuth, y.elevation),
                               compatible && !result.directionMismatch);
    if (!compatible || !a.axis || a.axis != b.axis)
    {
        return result;
    }

    // The main runs may differ in the swept angle. Only actual, coincident directions form pairs.
    const auto angle = [axis = *a.axis](const AngleSample& p) {
        return axis == SweepAxis::Elevation ? p.elevation : p.azimuth;
    };
    std::size_t j = 0;
    for (const auto& p : a.points)
    {
        while (j < b.points.size() && angle(b.points[j]) < angle(p))
        {
            ++j;
        }
        if (j == b.points.size())
        {
            break;
        }
        const auto& q = b.points[j];
        if (p.azimuth == q.azimuth && p.elevation == q.elevation)
        {
            result.points.push_back(comparePoint(sample(p.grid, x.speed, p.azimuth, p.elevation),
                                                 sample(q.grid, y.speed, q.azimuth, q.elevation), true));
            ++j;
        }
    }
    return result;
}
} // namespace flow
