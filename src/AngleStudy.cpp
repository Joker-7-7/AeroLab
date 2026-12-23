#include "AngleStudy.hpp"
#include "GridStudy.hpp"

#include <cmath>
#include <functional>
#include <optional>
#include <stdexcept>
#include <stop_token>

namespace flow
{
int AngleSweep::count() const noexcept
{
    const int limit = axis == SweepAxis::Elevation ? 90 : axis == SweepAxis::Azimuth ? 180 : 0;
    if (first < -limit || last > limit || first >= last || step <= 0 || (last - first) % step != 0 ||
        !(referenceArea > 0) || !std::isfinite(referenceArea))
    {
        return 0;
    }
    return (last - first) / step + 1;
}

std::optional<AngleSample> AngleSweep::run(const GridStudyInput& input, int index, std::stop_token stop,
                                           const std::function<void(int)>& report) const
{
    if (index < 0 || index >= count())
    {
        throw std::invalid_argument("InvalidAngleSweep");
    }
    const auto& s = input.settings();
    const double scale = referenceForce(s.speed, referenceArea);
    if (!(scale > 0) || !std::isfinite(scale))
    {
        throw std::invalid_argument("InvalidAngleSweep");
    }
    const int angle = first + index * step;
    const double azimuth = axis == SweepAxis::Azimuth ? angle : s.azimuth;
    const double elevation = axis == SweepAxis::Elevation ? angle : s.elevation;
    const auto grid = input.sample(s.resolution, azimuth, elevation, stop, report);
    if (!grid)
    {
        return std::nullopt;
    }
    return AngleSample{azimuth, elevation, *grid, grid->coefficientsFor(scale)};
}
} // namespace flow
