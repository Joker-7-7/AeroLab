#pragma once

#include "GridStudy.hpp"

#include <array>
#include <functional>
#include <optional>
#include <stop_token>

namespace flow
{
enum class SweepAxis
{
    Elevation,
    Azimuth
};

struct AngleSample
{
    double azimuth, elevation;          // Flow direction in degrees.
    GridSample grid;                    // Retains projected area and the original convergence diagnostics.
    std::array<double, 3> coefficients; // Cd, Cl and Cy on the sweep's fixed reference area.
};

struct AngleSweep
{
    SweepAxis axis;
    int first, last, step; // Inclusive, increasing, whole degrees.
    double referenceArea;  // m^2, fixed for all rows, including a reused point.

    bool operator==(const AngleSweep&) const = default;
    // Zero for an invalid range, an unreachable endpoint or an invalid area.
    [[nodiscard]] int count() const noexcept;
    // Each point is independent. Cancellation returns no row, so resume at the same index.
    [[nodiscard]] std::optional<AngleSample> run(const GridStudyInput& input, int index,
                                                 std::stop_token stop = {},
                                                 const std::function<void(int)>& report = {}) const;
};
} // namespace flow
