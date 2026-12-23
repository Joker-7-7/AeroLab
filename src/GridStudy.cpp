#include "GridStudy.hpp"
#include "Flow.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <stdexcept>
#include <stop_token>

namespace flow
{
namespace
{
GridSample gridSample(const Domain& d, const Result& r)
{
    if (!r.convergence || !r.liftCoefficient || !r.sideCoefficient || r.forceHistory.empty())
    {
        throw std::invalid_argument("InvalidSettings");
    }
    const auto drift = r.dragDrift();
    return {.resolution = d.resolution,
            .wallResolution = d.fine ? d.fine->resolution : d.resolution,
            .steps = r.steps,
            .time = r.forceHistory.back().time,
            .area = d.area,
            .forces = {r.drag, r.lift, r.sideForce},
            .coefficients = {r.coefficient, *r.liftCoefficient, *r.sideCoefficient},
            .stable = r.convergence->forceStatisticsStable(),
            .steady = r.convergence->steady(),
            .geometryWarning = d.stlResolutionWarning || d.thinBoxCells.has_value(),
            .viscosityWarning = r.viscosityRounding && r.viscosityRounding->warning(),
            .driftWarning = drift && drift->warning,
            .oscillationWarning = r.dragOscillationWarning(),
            .liftToDrag = r.liftToDrag};
}
} // namespace

std::array<double, 3> GridSample::coefficientsFor(double scale) const
{
    if (!(scale > 0) || !std::isfinite(scale))
    {
        throw std::invalid_argument("InvalidSettings");
    }
    std::array<double, 3> values;
    for (std::size_t i = 0; i < values.size(); ++i)
    {
        values[i] = forces[i] / scale;
        if (!std::isfinite(values[i]))
        {
            throw std::runtime_error("UnstableFlow");
        }
    }
    return values;
}

GridStudy compareGrids(const std::array<GridSample, 3>& samples)
{
    // Below 0.1, use absolute bands of 0.002 and 0.005 so tiny transverse loads
    // cannot dominate the assessment through division by a near-zero coefficient.
    constexpr double minimumScale = 0.1, low = 0.02, high = 0.05;
    GridStudy study{samples};
    const int ratio = samples.front().wallResolution == samples.front().resolution ? 1 : 2;
    for (std::size_t i = 0; i < samples.size(); ++i)
    {
        const auto& row = samples[i];
        if (row.resolution < 6 || row.resolution > 24 || row.wallResolution != ratio * row.resolution ||
            (i && row.resolution <= samples[i - 1].resolution) || !(row.area > 0) ||
            !std::isfinite(row.area) || row.area != samples.front().area)
        {
            throw std::invalid_argument("InvalidSettings");
        }
        for (std::size_t j = 0; j < row.coefficients.size(); ++j)
        {
            const double value = row.coefficients[j];
            if (!std::isfinite(value) || !std::isfinite(row.forces[j]))
            {
                throw std::runtime_error("UnstableFlow");
            }
            if (!i)
            {
                continue;
            }
            const auto& previous = samples[i - 1];
            const double base = previous.coefficients[j];
            const double scale = std::max(std::abs(base), minimumScale);
            auto& change = study.changes[i - 1][j];
            change.force = std::abs(row.forces[j] - previous.forces[j]);
            change.coefficient = std::abs(value - base);
            if (std::abs(base) >= minimumScale)
            {
                change.relative = change.coefficient / std::abs(base);
            }
            if (value < base - high * scale || value > base + high * scale)
            {
                change.sensitivity = GridSensitivity::High;
            }
            else if (value <= base - low * scale || value >= base + low * scale)
            {
                change.sensitivity = GridSensitivity::Moderate;
            }
            if (i == samples.size() - 1)
            {
                study.sensitivity = std::max(study.sensitivity, change.sensitivity);
                const double first = base - samples[0].coefficients[j];
                // Ignore reversals smaller than the absolute low band on either interval.
                study.nonMonotonic[j] = std::abs(first) >= low * minimumScale &&
                                        change.coefficient >= low * minimumScale &&
                                        ((first < 0) != (value < base));
            }
        }
    }
    return study;
}

GridStudyInput::GridStudyInput(const Settings& settings, const Domain& domain, const Result& result)
    : settings_(settings), surface_(domain.surface), original_(gridSample(domain, result))
{
    const std::int64_t cells = domain.resolution;
    if (!surface_ || !(settings.speed > 0) || !std::isfinite(settings.speed) ||
        settings.resolution != domain.resolution || settings.refine != domain.fine.has_value() ||
        !settings.tunnel.valid() || domain.nx != cells * settings.tunnel.length ||
        domain.ny != cells * settings.tunnel.width || domain.nz != domain.ny)
    {
        throw std::invalid_argument("InvalidSettings");
    }
}

std::optional<GridSample> GridStudyInput::sample(int resolution, double azimuth, double elevation,
                                                 std::stop_token stop,
                                                 const std::function<void(int)>& report) const
{
    if (stop.stop_requested())
    {
        return std::nullopt;
    }
    if (resolution == original_.resolution && azimuth == settings_.azimuth &&
        elevation == settings_.elevation)
    {
        return original_;
    }
    auto settings = settings_;
    settings.resolution = resolution;
    settings.azimuth = azimuth;
    settings.elevation = elevation;
    if (report)
    {
        report(0);
        if (stop.stop_requested())
        {
            return std::nullopt;
        }
    }
    const auto d = prepare(settings);
    if (stop.stop_requested())
    {
        return std::nullopt;
    }
    // prepare reopens STL files. Compare in model coordinates, before alignment with the flow.
    if (settings.shape == Shape::Stl &&
        (d.surface->triangles != surface_->triangles ||
         !std::ranges::equal(d.surface->vertices, surface_->vertices,
                             [](Vec3 a, Vec3 b) { return a.x == b.x && a.y == b.y && a.z == b.z; })))
    {
        throw std::runtime_error("StudyModelChanged");
    }
    flow::Progress progress;
    if (report)
    {
        progress = [&](int percent, const auto*) { report(percent); };
    }
    const auto r = solve(d, settings.speed, stop, progress, settings.maxExtraWindows);
    if (stop.stop_requested())
    {
        return std::nullopt;
    }
    return gridSample(d, r);
}

std::optional<GridStudy> GridStudyInput::run(std::array<int, 3> resolutions, std::stop_token stop,
                                             Progress report) const
{
    if (resolutions.front() < 6 || resolutions.back() > 24 || resolutions[0] >= resolutions[1] ||
        resolutions[1] >= resolutions[2])
    {
        throw std::invalid_argument("InvalidSettings");
    }
    std::array<GridSample, 3> samples;
    for (std::size_t i = 0; i < resolutions.size(); ++i)
    {
        std::function<void(int)> progress;
        if (report)
        {
            progress = [&](int percent) { report(resolutions[i], percent); };
        }
        const auto row = sample(resolutions[i], settings_.azimuth, settings_.elevation, stop, progress);
        if (!row)
        {
            return std::nullopt;
        }
        samples[i] = *row;
    }
    return compareGrids(samples);
}
} // namespace flow
