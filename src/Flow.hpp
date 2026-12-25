#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <stop_token>
#include <string>
#include <utility>
#include <vector>

namespace flow
{
struct Vec3
{
    double x = 0, y = 0, z = 0;

    Vec3 operator+(Vec3 b) const { return {x + b.x, y + b.y, z + b.z}; }
    Vec3 operator-(Vec3 b) const { return {x - b.x, y - b.y, z - b.z}; }
    Vec3 operator*(double k) const { return {x * k, y * k, z * k}; }
    double dot(Vec3 b) const { return x * b.x + y * b.y + z * b.z; }
};

struct Frame
{
    Vec3 axial, lateral, up;

    Vec3 toWorld(Vec3 p) const { return axial * p.x + lateral * p.y + up * p.z; }
    Vec3 toLocal(Vec3 p) const { return {p.dot(axial), p.dot(lateral), p.dot(up)}; }
};

enum class Shape
{
    Sphere,
    Cube,
    Box,
    Stl
};

// Dimensions in model lengths. The two expanded tunnels isolate lateral and axial boundary effects.
struct TunnelSize
{
    int length = 8;
    int width = 4; // Square cross-section.

    [[nodiscard]] bool valid() const
    {
        return (length == 8 && (width == 4 || width == 8)) || (length == 12 && width == 4);
    }
};

struct Settings
{
    Shape shape = Shape::Sphere;
    std::string stlPath;      // UTF-8
    Vec3 size{0.5, 0.3, 0.2}; // metres; X is diameter, cube edge or longest STL dimension
    double speed = 12;        // m/s
    double azimuth = 0;       // degrees from +X towards +Y
    double elevation = 0;     // degrees towards +Z
    int resolution = 10;      // cells per longest dimension
    bool refine = false;      // halve cell size around the body and in the near wake
    int maxExtraWindows = 0;  // optional extensions of about L/U each, passed to solve
    TunnelSize tunnel;
};

inline constexpr double airDensity = 1.225;          // kg/m^3
inline constexpr double kinematicViscosity = 1.5e-5; // m^2/s

struct Surface
{
    std::vector<Vec3> vertices; // world coordinates divided by reference length
    std::vector<Vec3> normals;
    std::vector<std::array<int, 3>> triangles;
    Frame frame;
};

struct WallCut
{
    int wall;        // solid node index
    int direction;   // D3Q19 direction from fluid to wall
    double fraction; // distance from the fluid node to the surface, in link lengths
};

struct Grid
{
    int nx = 0, ny = 0, nz = 0;
    int resolution = 0;
    Vec3 origin; // position of the first node in the flow frame, in reference lengths
    std::vector<std::uint8_t> solid;
    std::vector<WallCut> wallCuts; // ordered by (wall, direction), missing links use halfway reflection

    // Also used for signed stencil offsets. Validate the final node before accessing a field.
    int index(int x, int y, int z) const { return (z * ny + y) * nx + x; }
    Vec3 position(Vec3 node) const { return origin + node * (1.0 / resolution); }
};

struct RefinedGrid : Grid
{
    // First covered parent cell. One fine ghost layer surrounds the 2x2x2 children.
    int x0 = 0, y0 = 0, z0 = 0;
    int width() const { return (nx - 2) / 2; }
    int height() const { return (ny - 2) / 2; }
    int depth() const { return (nz - 2) / 2; }
    bool covers(int x, int y, int z) const
    {
        return x >= x0 && x < x0 + width() && y >= y0 && y < y0 + height() && z >= z0 && z < z0 + depth();
    }
};

struct Domain : Grid
{
    double length = 0; // reference length in metres
    double area = 0;   // projected area normal to the flow in m^2
    std::shared_ptr<const Surface> surface;
    std::optional<RefinedGrid> fine;
    bool stlResolutionWarning = false;  // thin, disconnected or locally unresolved shell
    std::optional<double> thinBoxCells; // shortest box dimension in wall cells when thinner than two cells

    std::size_t nodeCount() const { return solid.size() + (fine ? fine->solid.size() : 0); }
    // Throws std::invalid_argument for inconsistent grid storage, placement or wall margins.
    void validate() const;
};

struct Sample
{
    Vec3 point;
    double vorticity;      // |curl(u)| * L / U
    double travelTime = 0; // from the seed, in units of L / U
    double pressure = 0;   // static pressure relative to the free stream, Pa
    double speed = 0;      // local velocity magnitude in m/s
};

using Lines = std::vector<std::vector<Sample>>;

struct ForceSample
{
    double time;      // Physical simulation time at the end of the wall step, s
    double drag;      // N, along incoming velocity
    double sideForce; // N, along Frame::lateral
    double lift;      // N, along Frame::up
    bool inAverage;   // Included in the reported means and drag fluctuation
};

struct DragDrift
{
    double firstMean, secondMean; // N, over the two halves of the averaging window
    bool warning;
};

struct ViscosityRounding
{
    // Signed relative errors in molecular viscosity from storing tau as float. Positive means too high.
    double baseError;
    std::optional<double> fineError; // Only with local refinement.

    [[nodiscard]] bool warning() const;
};

struct TimeConvergence
{
    // Heuristic limits for a short observation interval. They do not measure discretization error.
    static constexpr double coefficientTolerance = 0.01;
    static constexpr double velocityTolerance = 0.001;
    static constexpr double fluxTolerance = 0.01;

    int windowSteps = 0; // Base steps per comparison window, about one L/U.
    int stepLimit = 0;   // Base steps including all allowed extensions.
    // Worst component over the last three windows, normalized by dynamic pressure times projected area.
    double meanChange = 0;
    double deviationChange = 0;
    double peakDeviation = 0;
    // Worst of the last two checks. Both values are dimensionless.
    double velocityChange = 0; // Volume-weighted RMS change over one window divided by inlet speed.
    double fluxImbalance = 0;  // Absolute inlet/outlet mass flux difference divided by inlet flux.

    [[nodiscard]] bool forceStatisticsStable() const;
    [[nodiscard]] bool steady() const;
};

struct Result
{
    double drag = 0;        // N, along incoming velocity
    double coefficient = 0; // Cd, based on the projected area
    double reynolds = 0;
    double fluctuation = 0; // RMS of drag about the mean in N
    int steps = 0;
    // The base grid comes first, followed by the optional fine grid including its ghost layer.
    std::vector<Vec3> velocity;   // in the flow frame, m/s
    std::vector<double> pressure; // final p - p_inlet in Pa. Ignore solid nodes (stored as zero).
    double dynamicPressure = 0;   // free-stream dynamic pressure, Pa

    double lift = 0;      // N, along Frame::up
    double sideForce = 0; // N, along Frame::lateral
    // Cl and Cy use the same projected area as Cd and are undefined without flow.
    std::optional<double> liftCoefficient;
    std::optional<double> sideCoefficient;
    std::optional<double> liftToDrag; // ratio of mean forces, undefined at zero drag
    // One sample per wall step, including both substeps when the grid is refined.
    std::vector<ForceSample> forceHistory;
    // Both diagnostics are absent at zero speed and after cancellation.
    std::optional<ViscosityRounding> viscosityRounding;
    std::optional<TimeConvergence> convergence;

    // Check for large step-to-step oscillations using only the averaging window.
    [[nodiscard]] bool dragOscillationWarning() const;

    // Requires at least two samples per half. Excludes startup and any unmatched middle sample.
    [[nodiscard]] std::optional<DragDrift> dragDrift() const;

    // Minimum and maximum gauge pressure (Pa) over active fluid nodes of the solved domain.
    // Excludes covered parents and fine ghost nodes. Requires a complete pressure field.
    [[nodiscard]] std::pair<double, double> pressureRange(const Domain& domain) const;

    // Applies to both grid nodes and interpolated gauge pressures on streamlines.
    [[nodiscard]] std::optional<double> pressureCoefficient(double gaugePressure) const
    {
        if (dynamicPressure == 0)
        {
            return std::nullopt;
        }
        return gaugePressure / dynamicPressure;
    }
};

// Percent is relative to the step limit. The optional preview is valid only during the callback.
using Progress = std::function<void(int percent, const std::vector<Vec3>* preview)>;
Domain prepare(const Settings& settings);
enum class StopRule
{
    WhenSteady,
    AtLimit // Keep a common observation interval for validation even if steady flow is detected early.
};
// Synchronous. Cancellation returns empty velocity, pressure and force history.
// Zero extra windows keeps the fixed duration. Allow 1 to 18 more windows to seek steady flow.
Result solve(const Domain& domain, double speed, std::stop_token stop = {}, Progress report = {},
             int maxExtraWindows = 0, StopRule rule = StopRule::WhenSteady);
// |curl(u)| L/U for a validated grid level and its velocity subspan in m/s. Requires positive U.
std::vector<double> curlMagnitude(const Grid& grid, std::span<const Vec3> velocity, double speed);
Lines trace(const Domain& domain, const std::vector<Vec3>& velocity, double speed,
            const std::vector<double>& pressure = {});
} // namespace flow
