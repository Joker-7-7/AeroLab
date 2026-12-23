#pragma once

#include "Flow.hpp"

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <stop_token>

namespace flow
{
// Dynamic pressure times reference area (N). A non-positive or non-finite result cannot scale loads.
[[nodiscard]] inline double referenceForce(double speed, double area) noexcept
{
    return speed > 0 ? 0.5 * airDensity * speed * speed * area : 0;
}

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
    bool driftWarning = false;
    bool oscillationWarning = false;
    std::optional<double> liftToDrag;

    // Divide mean forces by a fixed reference force (N).
    [[nodiscard]] std::array<double, 3> coefficientsFor(double scale) const;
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

    [[nodiscard]] const Settings& settings() const noexcept { return settings_; }
    [[nodiscard]] const GridSample& original() const noexcept { return original_; }
    // Vary only the resolution and flow direction (degrees). Reuse the original point without progress
    // callbacks. Other points check the original STL and release their fields before returning.
    [[nodiscard]] std::optional<GridSample> sample(int resolution, double azimuth, double elevation,
                                                   std::stop_token stop = {},
                                                   const std::function<void(int)>& report = {}) const;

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
