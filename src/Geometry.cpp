#include "Flow.hpp"
#include "Lattice.hpp"

#include <vtkAlgorithm.h>
#include <vtkBoundingBox.h>
#include <vtkCellArray.h>
#include <vtkCellData.h>
#include <vtkCleanPolyData.h>
#include <vtkCubeSource.h>
#include <vtkDataArray.h>
#include <vtkDataSet.h>
#include <vtkErrorCode.h>
#include <vtkFeatureEdges.h>
#include <vtkGenericCell.h>
#include <vtkIdList.h>
#include <vtkImageStencilData.h>
#include <vtkNew.h>
#include <vtkPointData.h>
#include <vtkPoints.h>
#include <vtkPolyData.h>
#include <vtkPolyDataEdgeConnectivityFilter.h>
#include <vtkPolyDataNormals.h>
#include <vtkPolyDataToImageStencil.h>
#include <vtkSTLReader.h>
#include <vtkSmartPointer.h>
#include <vtkSphereSource.h>
#include <vtkStaticCellLocator.h>
#include <vtkTriangleFilter.h>
#include <vtkType.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <numbers>
#include <stdexcept>
#include <string>
#include <vector>

namespace flow
{
namespace
{
Frame makeFrame(double azimuth, double elevation)
{
    const double a = azimuth * std::numbers::pi / 180;
    const double e = elevation * std::numbers::pi / 180;
    return {{std::cos(a) * std::cos(e), std::sin(a) * std::cos(e), std::sin(e)},
            {-std::sin(a), std::cos(a), 0},
            {-std::cos(a) * std::sin(e), -std::sin(a) * std::sin(e), std::cos(e)}};
}

vtkSmartPointer<vtkPolyData> readStl(const std::string& path)
{
    if (path.empty())
    {
        throw std::invalid_argument("NoStlFile");
    }

    // vtkSTLReader uses the facet count from the binary header for preallocation.
    // Reject truncated input before a corrupt count can trigger a huge allocation.
    std::ifstream input(std::filesystem::u8path(path), std::ios::binary | std::ios::ate);
    const auto bytes = input.tellg();
    if (!input || bytes < 84)
    {
        throw std::runtime_error("StlOpenFailed");
    }
    input.seekg(0);
    std::array<unsigned char, 84> header{};
    if (!input.read(reinterpret_cast<char*>(header.data()), header.size()))
    {
        throw std::runtime_error("StlHeaderUnreadable");
    }
    if (std::find(header.begin(), header.end(), 0) != header.end())
    {
        const auto count =
            header[80] | (header[81] << 8) | (header[82] << 16) | (std::uint32_t(header[83]) << 24);
        if (count < 4 || 84LL + 50LL * count != static_cast<std::streamoff>(bytes))
        {
            throw std::runtime_error("StlSizeMismatch");
        }
    }

    vtkNew<vtkSTLReader> reader;
    reader->SetFileName(path.c_str());
    reader->MergingOff();
    reader->Update();
    auto* mesh = reader->GetOutput();
    if (reader->GetErrorCode() != vtkErrorCode::NoError || mesh->GetNumberOfPolys() < 4)
    {
        throw std::runtime_error("StlSurfaceUnreadable");
    }

    for (vtkIdType i = 0; i < mesh->GetNumberOfPoints(); ++i)
    {
        double p[3];
        mesh->GetPoint(i, p);
        if (!std::isfinite(p[0]) || !std::isfinite(p[1]) || !std::isfinite(p[2]))
        {
            throw std::runtime_error("StlInvalidCoordinates");
        }
    }

    // Merge only after checking every coordinate, before building any spatial locator.
    vtkNew<vtkCleanPolyData> clean;
    clean->SetInputData(mesh);
    clean->ConvertPolysToLinesOff();
    clean->SetTolerance(0);
    // Keep centering, scaling and rotation in double precision after reading the STL vertices.
    clean->SetOutputPointsPrecision(vtkAlgorithm::DOUBLE_PRECISION);
    clean->Update();
    mesh = clean->GetOutput();
    vtkNew<vtkFeatureEdges> edges;
    edges->SetInputData(mesh);
    edges->FeatureEdgesOff();
    edges->ManifoldEdgesOff();
    edges->BoundaryEdgesOn();
    edges->NonManifoldEdgesOn();
    edges->Update();
    if (edges->GetOutput()->GetNumberOfCells() != 0)
    {
        throw std::runtime_error("StlNotWatertight");
    }

    // Label closed shells before splitting vertices for rendering. Touching at a single
    // vertex does not make two shells a single part.
    vtkNew<vtkPolyDataEdgeConnectivityFilter> shells;
    shells->SetInputData(mesh);
    shells->SetExtractionModeToAllRegions();
    shells->ColorRegionsOn();
    shells->Update();
    return shells->GetOutput();
}

vtkSmartPointer<vtkPolyData> makeMesh(const Settings& s)
{
    if (s.shape == Shape::Stl)
    {
        return readStl(s.stlPath);
    }

    if (s.shape == Shape::Sphere)
    {
        vtkNew<vtkSphereSource> sphere;
        sphere->SetRadius(0.5);
        sphere->SetThetaResolution(80);
        sphere->SetPhiResolution(61);
        sphere->Update();
        return sphere->GetOutput();
    }

    vtkNew<vtkCubeSource> cube;
    cube->SetOutputPointsPrecision(vtkAlgorithm::DOUBLE_PRECISION);
    if (s.shape == Shape::Box)
    {
        cube->SetXLength(s.size.x);
        cube->SetYLength(s.size.y);
        cube->SetZLength(s.size.z);
    }
    else if (s.shape != Shape::Cube)
    {
        throw std::invalid_argument("UnknownShape");
    }

    vtkNew<vtkTriangleFilter> triangles;
    triangles->SetInputConnection(cube->GetOutputPort());
    triangles->Update();
    return triangles->GetOutput();
}

// Keep the render mesh independent from the VTK pipeline used for voxelization.
std::shared_ptr<Surface> extractSurface(vtkPolyData* mesh, Frame frame)
{
    vtkNew<vtkPolyDataNormals> normals;
    normals->SetInputData(mesh);
    normals->SetFeatureAngle(45);
    normals->ConsistencyOn();
    normals->AutoOrientNormalsOn();
    normals->Update();
    auto* data = normals->GetOutput();
    auto* vectors = data->GetPointData()->GetNormals();
    const auto pointCount = data->GetNumberOfPoints();
    if (!vectors || vectors->GetNumberOfComponents() != 3 || vectors->GetNumberOfTuples() != pointCount ||
        pointCount > std::numeric_limits<int>::max())
    {
        throw std::runtime_error("SurfaceNormalsFailed");
    }

    auto surface = std::make_shared<Surface>();
    surface->frame = frame;
    surface->vertices.reserve(pointCount);
    surface->normals.reserve(pointCount);
    for (vtkIdType i = 0; i < pointCount; ++i)
    {
        double p[3], n[3];
        data->GetPoint(i, p);
        vectors->GetTuple(i, n);
        surface->vertices.push_back({p[0], p[1], p[2]});
        surface->normals.push_back({n[0], n[1], n[2]});
    }

    vtkIdType count;
    const vtkIdType* ids;
    auto* cells = data->GetPolys();
    surface->triangles.reserve(cells->GetNumberOfCells());
    cells->InitTraversal();
    while (cells->GetNextCell(count, ids))
    {
        if (count != 3 ||
            !std::all_of(ids, ids + count, [pointCount](vtkIdType id) { return id >= 0 && id < pointCount; }))
        {
            throw std::runtime_error("NotTriangleMesh");
        }
        surface->triangles.push_back(
            {static_cast<int>(ids[0]), static_cast<int>(ids[1]), static_cast<int>(ids[2])});
    }
    return surface;
}

Vec3 boxSize(const Settings& s)
{
    return s.shape == Shape::Cube ? Vec3{s.size.x, s.size.x, s.size.x} : s.size;
}

double projectedArea(const Settings& s, Vec3 axis, vtkPolyData* mesh)
{
    const double length = s.size.x;
    if (s.shape == Shape::Cube || s.shape == Shape::Box)
    {
        const auto size = boxSize(s);
        return std::abs(axis.x) * size.y * size.z + std::abs(axis.y) * size.x * size.z +
               std::abs(axis.z) * size.x * size.y;
    }

    // Sample the STL silhouette independently of the flow grid. The stencil stores x intervals,
    // so overlapping parts count just once and open channels remain holes in the projection.
    constexpr int samples = 512;
    double bounds[6];
    mesh->GetBounds(bounds);
    const double dx = (bounds[1] - bounds[0]) / samples;
    const double dy = (bounds[3] - bounds[2]) / samples;
    const double dz = (bounds[5] - bounds[4]) / samples;
    vtkNew<vtkPolyDataToImageStencil> stencil;
    stencil->SetInputData(mesh);
    stencil->SetOutputOrigin(bounds[0] + dx / 2, bounds[2] + dy / 2, bounds[4] + dz / 2);
    stencil->SetOutputSpacing(dx, dy, dz);
    stencil->SetOutputWholeExtent(0, samples - 1, 0, samples - 1, 0, samples - 1);
    stencil->Update();
    int covered = 0;
    for (int z = 0; z < samples; ++z)
    {
        for (int y = 0; y < samples; ++y)
        {
            int from, to, iter = 0;
            if (stencil->GetOutput()->GetNextExtent(from, to, 0, samples - 1, y, z, iter) && from <= to)
            {
                ++covered;
            }
        }
    }
    return covered * dy * dz * length * length;
}

auto latticePositions(const Grid& d)
{
    // Round the grid origin to exact half-integer lattice coordinates to preserve mirror symmetry.
    const auto first = [&](double x) { return std::round(x * d.resolution - 0.5) + 0.5; };
    const Vec3 origin{first(d.origin.x), first(d.origin.y), first(d.origin.z)};
    return [origin, nx = d.nx, ny = d.ny](int i) {
        return origin + Vec3{double(i % nx), double(i / nx % ny), double(i / (nx * ny))};
    };
}

void prepareSphere(Grid& d, bool resolveWalls)
{
    const auto position = latticePositions(d);
    const double radiusSquared = 0.25 * d.resolution * d.resolution;
    for (int i = 0; i < static_cast<int>(d.solid.size()); ++i)
    {
        const auto p = position(i);
        d.solid[i] = p.dot(p) <= radiusSquared;
    }
    if (!resolveWalls)
    {
        return;
    }
    lattice::forEachWallLink(d, [&](int wall, int fluid, int q) {
        // First root of |p + t*v|^2 = r^2, including diagonal links.
        const auto p = position(fluid), v = position(wall) - p;
        const double a = v.dot(v), b = p.dot(v), c = p.dot(p) - radiusSquared;
        d.wallCuts.push_back({wall, q, (-b - std::sqrt(b * b - a * c)) / a});
    });
}

// Distances in units of L. Built-in shapes have double precision, STL vertices are read as floats.
constexpr double transformTolerance = 8 * std::numeric_limits<double>::epsilon();
constexpr double stlTolerance = std::numeric_limits<float>::epsilon();

void prepareBox(Grid& d, const Frame& frame, Vec3 halfSize, bool resolveWalls)
{
    const auto position = latticePositions(d);
    const auto half = halfSize * d.resolution;
    // Snap roundoff from rotations to the face. Both the mask and the link use the closed box.
    const double tolerance = transformTolerance * d.resolution;
    const auto snap = [tolerance](double x, double h) {
        return std::abs(std::abs(x) - h) <= tolerance ? std::copysign(h, x) : x;
    };
    const auto bodyPosition = [&](int i) {
        const auto p = frame.toWorld(position(i));
        return Vec3{snap(p.x, half.x), snap(p.y, half.y), snap(p.z, half.z)};
    };
    for (int i = 0; i < static_cast<int>(d.solid.size()); ++i)
    {
        const auto p = bodyPosition(i);
        d.solid[i] = std::abs(p.x) <= half.x && std::abs(p.y) <= half.y && std::abs(p.z) <= half.z;
    }
    if (!resolveWalls)
    {
        return;
    }
    // The solid endpoint is inside all three slabs. The last slab entered fixes the first hit.
    const auto entry = [](double from, double to, double h) {
        return std::abs(from) <= h ? 0.0 : (std::abs(from) - h) / std::abs(from - to);
    };
    lattice::forEachWallLink(d, [&](int wall, int fluid, int q) {
        const auto a = bodyPosition(fluid), b = bodyPosition(wall);
        const double fraction =
            std::max({entry(a.x, b.x, half.x), entry(a.y, b.y, half.y), entry(a.z, b.z, half.z)});
        d.wallCuts.push_back({wall, q, fraction});
    });
}

vtkIdType surfaceCell(vtkStaticCellLocator* locator, Vec3 p, vtkGenericCell* cell,
                      double radius = stlTolerance)
{
    double x[] = {p.x, p.y, p.z}, closest[3], dist2;
    vtkIdType id;
    int subId;
    return locator->FindClosestPointWithinRadius(x, radius, closest, cell, id, subId, dist2) ? id : -1;
}

// Return the bounds of the solid nodes contributing to each shell's wall links.
std::vector<vtkBoundingBox> findWallCuts(Grid& d, vtkStaticCellLocator* locator)
{
    const auto position = latticePositions(d);
    const double h = 1.0 / d.resolution;
    auto* mesh = locator->GetDataSet();
    auto* regions = mesh->GetCellData()->GetArray("RegionId");
    if (!regions || regions->GetNumberOfComponents() != 1 ||
        regions->GetNumberOfTuples() != mesh->GetNumberOfCells())
    {
        throw std::runtime_error("StlSurfaceUnreadable");
    }
    // Region ids are contiguous from zero. Only the first contact actually used by the
    // solver counts, even when the link crosses several shells.
    const double lastRegion = regions->GetRange()[1];
    if (!(lastRegion >= 0 && lastRegion < mesh->GetNumberOfCells()) || std::trunc(lastRegion) != lastRegion)
    {
        throw std::runtime_error("StlSurfaceUnreadable");
    }
    std::vector<vtkBoundingBox> support(static_cast<std::size_t>(lastRegion) + 1);
    vtkNew<vtkGenericCell> cell;
    vtkNew<vtkIdList> candidates;
    lattice::forEachWallLink(d, [&](int wall, int fluid, int q) {
        const auto a = position(fluid) * h, b = position(wall) * h;
        const double start[] = {a.x, a.y, a.z}, end[] = {b.x, b.y, b.z};
        // A ray along a face can lie just outside the locator bounds. Include adjacent triangles
        // and take the first contact, even if the far endpoint is itself on another surface.
        vtkBoundingBox box;
        box.AddPoint(a.x, a.y, a.z);
        box.AddPoint(b.x, b.y, b.z);
        box.Inflate(stlTolerance);
        double bounds[6];
        box.GetBounds(bounds);
        locator->FindCellsWithinBounds(bounds, candidates);
        double first = std::numeric_limits<double>::infinity();
        vtkIdType firstCell = -1;
        for (vtkIdType i = 0; i < candidates->GetNumberOfIds(); ++i)
        {
            // The locator returns entire bins. Skip triangles outside this link's bounds.
            const auto id = candidates->GetId(i);
            double cellBounds[6];
            mesh->GetCellBounds(id, cellBounds);
            if (!box.Intersects(vtkBoundingBox(cellBounds)))
            {
                continue;
            }
            mesh->GetCell(id, cell);
            double t, point[3], coords[3];
            int subId;
            if (cell->IntersectWithLine(start, end, stlTolerance, t, point, coords, subId) && t > 0 &&
                t < first)
            {
                first = t;
                firstCell = id;
            }
        }
        if (first > 1)
        {
            // A rounded endpoint may fall just short of the triangle. Never invent a halfway hit.
            firstCell = surfaceCell(locator, b, cell);
            if (firstCell < 0)
            {
                throw std::runtime_error("UnresolvedShape");
            }
            first = 1;
        }
        const double shell = regions->GetTuple1(firstCell);
        if (!(shell >= 0 && shell <= lastRegion) || std::trunc(shell) != shell)
        {
            throw std::runtime_error("StlSurfaceUnreadable");
        }
        support[static_cast<std::size_t>(shell)].AddPoint(b.x, b.y, b.z);
        d.wallCuts.push_back({wall, q, first});
    });
    if (std::ranges::any_of(support, [](const auto& box) { return !box.IsValid(); }))
    {
        throw std::runtime_error("UnresolvedStlComponent");
    }
    return support;
}

bool hasUnresolvedStlDetail(const Grid& d, vtkStaticCellLocator* locator)
{
    // A connected shell can still lose a fin or a narrow channel. Look for an STL surface
    // within half a voxel diagonal of a node surrounded by two layers of the same material.
    // The extra layer avoids flagging ordinary corners. This is a warning, not a proof of loss.
    const double h = 1.0 / d.resolution;
    const double radius = std::sqrt(3.0) * h / 2 + stlTolerance;
    vtkBoundingBox bounds(locator->GetDataSet()->GetBounds());
    bounds.Inflate(radius);
    vtkNew<vtkGenericCell> cell;
    const auto uniform = [&](int center) {
        for (int z = -2; z <= 2; ++z)
        {
            for (int y = -2; y <= 2; ++y)
            {
                const auto row = d.solid.begin() + center + d.index(-2, y, z);
                if (!std::all_of(row, row + 5, [&](auto value) { return value == d.solid[center]; }))
                {
                    return false;
                }
            }
        }
        return true;
    };
    const auto origin = latticePositions(d)(0);
    for (int z = 2; z < d.nz - 2; ++z)
    {
        for (int y = 2; y < d.ny - 2; ++y)
        {
            for (int x = 2; x < d.nx - 2; ++x)
            {
                const auto p = (origin + Vec3{double(x), double(y), double(z)}) * h;
                if (bounds.ContainsPoint(p.x, p.y, p.z) && uniform(d.index(x, y, z)) &&
                    surfaceCell(locator, p, cell, radius) >= 0)
                {
                    return true;
                }
            }
        }
    }
    return false;
}

void voxelize(Grid& d, vtkPolyData* mesh, vtkStaticCellLocator* locator)
{
    const auto position = latticePositions(d);
    const double h = 1.0 / d.resolution;
    const auto origin = position(0) * h;
    vtkNew<vtkPolyDataToImageStencil> stencil;
    stencil->SetInputData(mesh);
    stencil->SetTolerance(0);
    stencil->SetOutputOrigin(origin.x, origin.y, origin.z);
    stencil->SetOutputSpacing(h, h, h);
    stencil->SetOutputWholeExtent(0, d.nx - 1, 0, d.ny - 1, 0, d.nz - 1);
    stencil->Update();

    for (int z = 0; z < d.nz; ++z)
    {
        for (int y = 0; y < d.ny; ++y)
        {
            int from, to, iter = 0;
            while (stencil->GetOutput()->GetNextExtent(from, to, 0, d.nx - 1, y, z, iter))
            {
                if (from <= to)
                {
                    std::fill_n(d.solid.begin() + d.index(from, y, z), to - from + 1, 1);
                }
            }
        }
    }

    // The stencil uses half-open slices. Close the surface explicitly, including edges and vertices.
    vtkBoundingBox bounds(mesh->GetBounds());
    bounds.Inflate(stlTolerance);
    vtkNew<vtkGenericCell> cell;
    for (int i = 0; i < static_cast<int>(d.solid.size()); ++i)
    {
        const auto p = position(i) * h;
        if (!d.solid[i] && bounds.ContainsPoint(p.x, p.y, p.z) && surfaceCell(locator, p, cell) >= 0)
        {
            d.solid[i] = 1;
        }
    }
}

// Grid::index and lattice offsets use signed int even when vector sizes are wider.
std::size_t checkedNodeCount(const Grid& grid)
{
    if (grid.nx <= 0 || grid.ny <= 0 || grid.nz <= 0 ||
        grid.nx > std::numeric_limits<int>::max() / grid.ny / grid.nz)
    {
        throw std::invalid_argument("InvalidDomain");
    }
    return static_cast<std::size_t>(grid.nx * grid.ny * grid.nz);
}

RefinedGrid refinement(const Grid& base, Vec3 extent, double tolerance)
{
    const int n = base.resolution;
    const int pad = (n + 1) / 2;
    // Leave 1 L upstream, 1.5 L downstream and 0.5 L on each side of the bounding box.
    // Rounding at an exact cell boundary must not add another layer on either side.
    const auto half = [n, tolerance](double radius) {
        return static_cast<int>(std::ceil((radius - tolerance) * n));
    };
    const int x = half(extent.x) + n, y = half(extent.y) + pad, z = half(extent.z) + pad;
    RefinedGrid f;
    f.x0 = base.nx / 2 - n - x;
    f.y0 = base.ny / 2 - y;
    f.z0 = base.nz / 2 - z;
    f.nx = 2 * (2 * x + pad) + 2;
    f.ny = 4 * y + 2;
    f.nz = 4 * z + 2;
    f.resolution = 2 * n;
    // Fine centres are +/- 1/4 of a parent spacing from their parent. Index zero is a ghost.
    f.origin = base.position({f.x0 - 0.75, f.y0 - 0.75, f.z0 - 0.75});
    f.solid.resize(checkedNodeCount(f));
    return f;
}

// A connected body may appear as separate strips on a coarse grid. Use the same
// face and edge neighbours as D3Q19. validate() guarantees a fluid boundary.
bool hasDisconnectedSolids(const Grid& grid)
{
    auto remaining = grid.solid;
    const auto seed = std::ranges::find(remaining, 1);
    if (seed == remaining.end())
    {
        return false;
    }
    std::vector<int> pending{static_cast<int>(seed - remaining.begin())};
    *seed = 0;
    while (!pending.empty())
    {
        const int node = pending.back();
        pending.pop_back();
        for (const auto c : lattice::directions)
        {
            const int next = node + grid.index(c.x, c.y, c.z);
            if (remaining[next])
            {
                remaining[next] = 0;
                pending.push_back(next);
            }
        }
    }
    return std::ranges::find(remaining, 1) != remaining.end();
}

void checkWalls(const Grid& g, int margin, const RefinedGrid* block = nullptr)
{
    const int x0 = (block ? block->x0 : 0) + margin, x1 = x0 + (block ? block->width() : g.nx) - 2 * margin;
    const int y0 = (block ? block->y0 : 0) + margin, y1 = y0 + (block ? block->height() : g.ny) - 2 * margin;
    const int z0 = (block ? block->z0 : 0) + margin, z1 = z0 + (block ? block->depth() : g.nz) - 2 * margin;
    for (int z = 0; z < g.nz; ++z)
    {
        for (int y = 0; y < g.ny; ++y)
        {
            const auto row = g.solid.begin() + g.index(0, y, z);
            const bool edge = y < y0 || z < z0 || y >= y1 || z >= z1;
            const auto solid = [](auto cell) { return cell != 0; };
            if (std::any_of(row, row + (edge ? g.nx : x0), solid) ||
                (!edge && std::any_of(row + x1, row + g.nx, solid)))
            {
                throw std::invalid_argument("BoundaryContact");
            }
        }
    }
}
} // namespace

void Domain::validate() const
{
    if (resolution < 6 || resolution > 24 || nx % resolution || ny % resolution || ny != nz ||
        !TunnelSize{nx / resolution, ny / resolution}.valid() || solid.size() != checkedNodeCount(*this) ||
        !surface || !std::isfinite(origin.x) || !std::isfinite(origin.y) || !std::isfinite(origin.z) ||
        !(length >= 0.001 && length <= 100) || !(area > 0) || !std::isfinite(area))
    {
        throw std::invalid_argument("InvalidDomain");
    }
    if (fine)
    {
        const auto& f = *fine;
        const auto fits = [](int start, int count, int limit) {
            return count >= 12 && count % 2 == 0 && start >= 2 && start <= limit - 2 - (count - 2) / 2;
        };
        if (f.resolution != 2 * resolution || !fits(f.x0, f.nx, nx) || !fits(f.y0, f.ny, ny) ||
            !fits(f.z0, f.nz, nz) || f.solid.size() != checkedNodeCount(f))
        {
            throw std::invalid_argument("InvalidDomain");
        }
        const auto shift = f.origin - position({f.x0 - 0.75, f.y0 - 0.75, f.z0 - 0.75});
        if (!(shift.dot(shift) < 1e-24))
        {
            throw std::invalid_argument("InvalidDomain");
        }
        // Two coarse layers overlap the fine grid. All walls must be strictly inside them.
        checkWalls(*this, 2, &f);
        checkWalls(f, 5);
    }
    else
    {
        checkWalls(*this, 1);
    }
}

Domain prepare(const Settings& s)
{
    const auto validLength = [](double x) { return x >= 0.001 && x <= 100; };
    if (!validLength(s.size.x) ||
        (s.shape == Shape::Box && (!validLength(s.size.y) || !validLength(s.size.z))) ||
        !(std::abs(s.azimuth) <= 180) || !(std::abs(s.elevation) <= 90) || s.resolution < 6 ||
        s.resolution > 24 || !s.tunnel.valid())
    {
        throw std::invalid_argument("InvalidSettings");
    }

    auto mesh = makeMesh(s);
    double bounds[6];
    mesh->GetBounds(bounds);
    const Vec3 center{(bounds[0] + bounds[1]) / 2, (bounds[2] + bounds[3]) / 2, (bounds[4] + bounds[5]) / 2};
    const double span = std::max({bounds[1] - bounds[0], bounds[3] - bounds[2], bounds[5] - bounds[4]});
    if (!(span > 0) || bounds[0] == bounds[1] || bounds[2] == bounds[3] || bounds[4] == bounds[5])
    {
        throw std::invalid_argument("ZeroVolume");
    }

    auto* points = mesh->GetPoints();
    for (vtkIdType i = 0; i < points->GetNumberOfPoints(); ++i)
    {
        double p[3];
        points->GetPoint(i, p);
        const auto v = (Vec3{p[0], p[1], p[2]} - center) * (1 / span);
        points->SetPoint(i, v.x, v.y, v.z);
    }
    points->Modified();

    const Frame frame = makeFrame(s.azimuth, s.elevation);
    const int n = s.resolution;
    const double h = 1.0 / n;
    const double length = s.shape == Shape::Box ? std::max({s.size.x, s.size.y, s.size.z}) : s.size.x;
    Domain d;
    d.nx = s.tunnel.length * n;
    d.ny = d.nz = s.tunnel.width * n;
    d.resolution = n;
    // Keep the body one length upstream of the tunnel midpoint. Only the outer padding changes.
    const double lateral = -0.5 * s.tunnel.width + h / 2;
    d.origin = {1 - 0.5 * s.tunnel.length + h / 2, lateral, lateral};
    d.length = length;
    d.surface = extractSurface(mesh, frame);
    d.solid.resize(checkedNodeCount(d));
    if (s.shape == Shape::Sphere)
    {
        d.area = std::numbers::pi * length * length / 4;
        prepareSphere(d, !s.refine);
        if (s.refine)
        {
            d.fine = refinement(d, {0.5, 0.5, 0.5}, transformTolerance);
            prepareSphere(*d.fine, true);
        }
        d.validate();
        return d;
    }

    // Align the lattice with the inlet so even vertical wind has the same boundary conditions.
    for (vtkIdType i = 0; i < points->GetNumberOfPoints(); ++i)
    {
        double p[3];
        points->GetPoint(i, p);
        const auto v = frame.toLocal({p[0], p[1], p[2]});
        points->SetPoint(i, v.x, v.y, v.z);
    }
    points->Modified();

    vtkNew<vtkStaticCellLocator> locator;
    if (s.shape == Shape::Stl)
    {
        locator->SetDataSet(mesh);
        locator->BuildLocator();
    }
    const auto prepareGrid = [&](Grid& grid, bool resolveWalls) {
        if (s.shape == Shape::Stl)
        {
            voxelize(grid, mesh, locator);
        }
        else
        {
            prepareBox(grid, frame, boxSize(s) * (0.5 / length), resolveWalls);
        }
    };
    prepareGrid(d, !s.refine);
    if (s.refine)
    {
        mesh->GetBounds(bounds);
        const auto extent = [&](int i) { return std::max(std::abs(bounds[i]), std::abs(bounds[i + 1])); };
        const double tolerance = s.shape == Shape::Stl ? stlTolerance : transformTolerance;
        d.fine = refinement(d, {extent(0), extent(2), extent(4)}, tolerance);
        prepareGrid(*d.fine, true);
    }
    Grid& walls = d.fine ? static_cast<Grid&>(*d.fine) : d;
    if (std::none_of(walls.solid.begin(), walls.solid.end(), [](auto cell) { return cell != 0; }))
    {
        throw std::runtime_error("UnresolvedShape");
    }
    d.area = projectedArea(s, frame.axial, mesh);
    d.validate();
    if (s.shape == Shape::Box)
    {
        if (hasDisconnectedSolids(walls))
        {
            throw std::runtime_error("DisconnectedBox");
        }
        const double thickness = std::min({s.size.x, s.size.y, s.size.z}) * walls.resolution / length;
        if (thickness < 2)
        {
            d.thinBoxCells = thickness;
        }
    }
    if (s.shape == Shape::Stl)
    {
        const auto support = findWallCuts(walls, locator);
        const auto singleLayer = [](const vtkBoundingBox& box) {
            return box.GetLength(0) == 0 || box.GetLength(1) == 0 || box.GetLength(2) == 0;
        };
        d.stlResolutionWarning = std::ranges::any_of(support, singleLayer) ||
                                 (support.size() == 1 && hasDisconnectedSolids(walls)) ||
                                 hasUnresolvedStlDetail(walls, locator);
    }
    return d;
}
} // namespace flow
