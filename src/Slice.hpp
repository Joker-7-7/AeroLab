#pragma once

#include "Flow.hpp"

#include <optional>
#include <vector>

namespace flow
{
enum class SlicePlane
{
    XY,
    XZ,
    YZ
};

struct Slice
{
    // Flow-frame origin and full edges in units of model length L. u and v run from 0 to 1.
    Vec3 origin, horizontal, vertical;
    Vec3 point(double u, double v) const { return origin + horizontal * u + vertical * v; }
};

struct SliceSample
{
    double speed, pressure, vorticity; // m/s, gauge Pa and |curl(u)| L/U
};

// Immutable scalar fields for the completed main run. No borrowed solver storage.
class SliceField
{
  public:
    SliceField(const Domain& domain, const Result& result, double speed);

    [[nodiscard]] int resolution() const noexcept { return base_.grid.resolution; }
    // Signed displacement from the model center along the missing flow axis, in L.
    [[nodiscard]] std::optional<Slice> plane(SlicePlane plane, double offset) const;
    // Position in flow coordinates (L). No value inside solid voxels or outside the tunnel.
    [[nodiscard]] std::optional<SliceSample> sample(Vec3 position) const;

  private:
    struct Node
    {
        float speed, pressure, vorticity;
    };
    struct Level
    {
        Grid grid;
        std::vector<Node> values;
    };
    Level base_;
    std::optional<Level> fine_;
};
} // namespace flow
