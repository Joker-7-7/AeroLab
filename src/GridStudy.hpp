#pragma once

#include "Flow.hpp"

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <stop_token>

namespace flow
{
// Columns are drag, lift and side force, in that order. Coefficients always use projected area.
struct GridSample
{
    int resolution = 0;     // Base cells per model length.
    int wallResolution = 0; // Cells per model length near the wall.
    int steps = 0;
    double time = 0;                // s
    double area = 0;                // m^2
    std::array<double, 3> forces{}; // N
    std::array<double, 3> coefficients{};
    bool stable = false;
    bool steady = false;
    bool geometryWarning = false;
    bool viscosityWarning = false;
};

enum class GridSensitivity
{
    Low,
    Moderate,
    High
};

struct GridChange
{
    double force = 0;               // Absolute difference in N.
    double coefficient = 0;         // Absolute coefficient difference.
    std::optional<double> relative; // Fraction of the coarser magnitude, absent near zero.
    GridSensitivity sensitivity = GridSensitivity::Low;
};

struct GridStudy
{
    std::array<GridSample, 3> samples;
    // Adjacent pairs, then the same three columns as GridSample.
    std::array<std::array<GridChange, 3>, 2> changes;
    std::array<bool, 3> nonMonotonic{};
    GridSensitivity sensitivity = GridSensitivity::Low; // Worst component on the finest pair.
};

// Compare the same physical case in increasing base resolution with a single refinement mode.
[[nodiscard]] GridStudy compareGrids(const std::array<GridSample, 3>& samples);

class GridStudyInput
{
  public:
    // Capture a completed positive-speed run. Only the surface and scalar results survive.
    GridStudyInput(const Settings& settings, const Domain& domain, const Result& result);

    // Report base resolution and percent for each additional solve. Cancellation returns no study.
    using Progress = std::function<void(int resolution, int percent)>;
    [[nodiscard]] std::optional<GridStudy> run(std::array<int, 3> resolutions, std::stop_token stop = {},
                                               Progress report = {}) const;

  private:
    Settings settings_;
    std::shared_ptr<const Surface> surface_;
    GridSample original_;
};
} // namespace flow
