#pragma once

#include "AngleStudy.hpp"
#include "Flow.hpp"
#include "GridStudy.hpp"

#include <array>
#include <optional>
#include <vector>

namespace flow
{
// Owned, positive-speed results. Only completed points in increasing sweep order are retained.
struct RunSnapshot
{
    Settings settings;
    GridSample result;
    std::optional<SweepAxis> axis;
    std::vector<AngleSample> points;
};

struct MetricChange
{
    std::optional<double> a, b;
    std::optional<double> delta;    // B - A, absent for incompatible runs or missing values.
    std::optional<double> relative; // Fraction of |A|, absent near zero.
};

struct ComparisonPoint
{
    AngleSample a, b;
    // Drag, lift and side force (N), Cd, Cl, Cy and signed L/D.
    std::array<MetricChange, 7> metrics;
};

struct Comparison
{
    bool speedMismatch, gridMismatch, durationMismatch, directionMismatch;
    ComparisonPoint main;
    std::vector<ComparisonPoint> points;
};

// Use one reference area (m²) for all coefficients. Match sweep points by both angles, without interpolation.
[[nodiscard]] Comparison compareRuns(const RunSnapshot& a, const RunSnapshot& b, double referenceArea);
} // namespace flow
