#include "Slice.hpp"

#include "Flow.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>
#include <span>
#include <stdexcept>

namespace flow
{
SliceField::SliceField(const Domain& domain, const Result& result, double speed)
{
    domain.validate();
    if (result.velocity.size() != domain.nodeCount() || result.pressure.size() != domain.nodeCount())
    {
        throw std::invalid_argument("FieldSizeMismatch");
    }
    if (!(speed > 0 && speed <= 70))
    {
        throw std::invalid_argument("InvalidSpeed");
    }
    // Keep only the mask, geometry of the lattice and three display scalars, without the wall links.
    const auto fill = [&](Level& level, const Grid& g, std::size_t offset) {
        level.grid = {g.nx, g.ny, g.nz, g.resolution, g.origin, g.solid, {}};
        const auto velocity = std::span(result.velocity).subspan(offset, g.solid.size());
        const auto curl = curlMagnitude(g, velocity, speed);
        level.values.resize(velocity.size());
        for (std::size_t i = 0; i < velocity.size(); ++i)
        {
            if (!g.solid[i])
            {
                level.values[i] = {static_cast<float>(std::sqrt(velocity[i].dot(velocity[i]))),
                                   static_cast<float>(result.pressure[offset + i]),
                                   static_cast<float>(curl[i])};
            }
        }
    };
    fill(base_, domain, 0);
    if (domain.fine)
    {
        fill(fine_.emplace(), *domain.fine, domain.solid.size());
    }
}

std::optional<Slice> SliceField::plane(SlicePlane plane, double offset) const
{
    const auto& g = base_.grid;
    const auto low = g.position({-0.5, -0.5, -0.5});
    const double length = double(g.nx) / g.resolution;
    const double width = double(g.ny) / g.resolution;
    if (plane == SlicePlane::XY && offset >= low.z && offset <= low.z + width)
    {
        return Slice{{low.x, low.y, offset}, {length, 0, 0}, {0, width, 0}};
    }
    if (plane == SlicePlane::XZ && offset >= low.y && offset <= low.y + width)
    {
        return Slice{{low.x, offset, low.z}, {length, 0, 0}, {0, 0, width}};
    }
    if (plane == SlicePlane::YZ && offset >= low.x && offset <= low.x + length)
    {
        return Slice{{offset, low.y, low.z}, {0, width, 0}, {0, 0, width}};
    }
    return std::nullopt;
}

std::optional<SliceSample> SliceField::sample(Vec3 position) const
{
    const Level* level = &base_;
    // Measure from the tunnel faces first. Subtracting a cell center can round a point
    // exactly on the lower face to a lattice coordinate just below -0.5.
    const auto& base = base_.grid;
    const auto cell = (position - base.position({-0.5, -0.5, -0.5})) * base.resolution;
    if (!(cell.x >= 0 && cell.x <= base.nx && cell.y >= 0 && cell.y <= base.ny && cell.z >= 0 &&
          cell.z <= base.nz))
    {
        return std::nullopt;
    }
    Vec3 p = cell - Vec3{0.5, 0.5, 0.5};
    int margin = 0;
    if (fine_)
    {
        const auto& f = fine_->grid;
        const auto q = (position - f.origin) * f.resolution;
        // The block extends half a cell beyond its interior centers. Never sample ghost values.
        if (q.x >= 0.5 && q.x < f.nx - 1.5 && q.y >= 0.5 && q.y < f.ny - 1.5 && q.z >= 0.5 &&
            q.z < f.nz - 1.5)
        {
            level = &*fine_;
            p = q;
            margin = 1;
        }
    }
    const auto& g = level->grid;
    p = {std::clamp(p.x, double(margin), double(g.nx - 1 - margin)),
         std::clamp(p.y, double(margin), double(g.ny - 1 - margin)),
         std::clamp(p.z, double(margin), double(g.nz - 1 - margin))};
    if (g.solid[g.index(int(p.x + 0.5), int(p.y + 0.5), int(p.z + 0.5))])
    {
        return std::nullopt;
    }
    const int x = std::min(int(p.x), g.nx - 2 - margin);
    const int y = std::min(int(p.y), g.ny - 2 - margin);
    const int z = std::min(int(p.z), g.nz - 2 - margin);
    const double fx = p.x - x, fy = p.y - y, fz = p.z - z;
    SliceSample result{};
    double weight = 0;
    for (int k = 0; k < 2; ++k)
    {
        for (int j = 0; j < 2; ++j)
        {
            for (int i = 0; i < 2; ++i)
            {
                const int index = g.index(x + i, y + j, z + k);
                if (!g.solid[index])
                {
                    const double w = (i ? fx : 1 - fx) * (j ? fy : 1 - fy) * (k ? fz : 1 - fz);
                    const auto& value = level->values[index];
                    result.speed += w * value.speed;
                    result.pressure += w * value.pressure;
                    result.vorticity += w * value.vorticity;
                    weight += w;
                }
            }
        }
    }
    // The nearest voxel is fluid, so the total weight is positive even at a wall.
    return SliceSample{result.speed / weight, result.pressure / weight, result.vorticity / weight};
}
} // namespace flow
