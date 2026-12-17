#include "Flow.hpp"
#include "Lattice.hpp"

#include <vtkCellArray.h>
#include <vtkCleanPolyData.h>
#include <vtkCubeSource.h>
#include <vtkDataArray.h>
#include <vtkErrorCode.h>
#include <vtkFeatureEdges.h>
#include <vtkGenericCell.h>
#include <vtkImageStencilData.h>
#include <vtkNew.h>
#include <vtkPointData.h>
#include <vtkPolyData.h>
#include <vtkPolyDataNormals.h>
#include <vtkPolyDataToImageStencil.h>
#include <vtkSTLReader.h>
#include <vtkSmartPointer.h>
#include <vtkSphereSource.h>
#include <vtkStaticCellLocator.h>
#include <vtkTriangleFilter.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <numbers>
#include <stdexcept>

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
    return mesh;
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
    if (!vectors || data->GetNumberOfPoints() > std::numeric_limits<int>::max())
    {
        throw std::runtime_error("SurfaceNormalsFailed");
    }

    auto surface = std::make_shared<Surface>();
    surface->frame = frame;
    surface->vertices.reserve(data->GetNumberOfPoints());
    surface->normals.reserve(data->GetNumberOfPoints());
    for (vtkIdType i = 0; i < data->GetNumberOfPoints(); ++i)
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
        if (count != 3)
        {
            throw std::runtime_error("NotTriangleMesh");
        }
        surface->triangles.push_back(
            {static_cast<int>(ids[0]), static_cast<int>(ids[1]), static_cast<int>(ids[2])});
    }
    return surface;
}

double projectedArea(const Settings& s, Vec3 axis, vtkPolyData* mesh)
{
    const double length = s.size.x;
    if (s.shape == Shape::Cube || s.shape == Shape::Box)
    {
        const auto size = s.shape == Shape::Cube ? Vec3{length, length, length} : s.size;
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

void prepareSphere(Grid& d, bool resolveWalls)
{
    // Round the grid origin to exact half-integer lattice coordinates to preserve mirror symmetry.
    const auto first = [&](double x) { return std::round(x * d.resolution - 0.5) + 0.5; };
    const Vec3 origin{first(d.origin.x), first(d.origin.y), first(d.origin.z)};
    const auto position = [&](int i) {
        return origin + Vec3{double(i % d.nx), double(i / d.nx % d.ny), double(i / (d.nx * d.ny))};
    };
    const double radiusSquared = 0.25 * d.resolution * d.resolution;
    for (int i = 0; i < static_cast<int>(d.solid.size()); ++i)
    {
        const auto p = position(i);
        d.solid[i] = p.dot(p) < radiusSquared;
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

void findWallCuts(Grid& d, vtkPolyData* mesh)
{
    // Both endpoints and the mesh are in the flow frame, in reference lengths.
    vtkNew<vtkStaticCellLocator> locator;
    locator->SetDataSet(mesh);
    locator->BuildLocator();
    vtkNew<vtkGenericCell> cell;
    const auto position = [&](int i) {
        return d.position({double(i % d.nx), double(i / d.nx % d.ny), double(i / (d.nx * d.ny))});
    };
    lattice::forEachWallLink(d, [&](int wall, int fluid, int q) {
        const auto a = position(fluid), b = position(wall);
        const double start[] = {a.x, a.y, a.z}, end[] = {b.x, b.y, b.z};
        double fraction, point[3], coords[3];
        int subId;
        vtkIdType cellId;
        if (locator->IntersectWithLine(start, end, 1e-9, fraction, point, coords, subId, cellId, cell) &&
            fraction > 0 && fraction <= 1)
        {
            d.wallCuts.push_back({wall, q, fraction});
        }
    });
}

void voxelize(Grid& d, vtkPolyData* mesh)
{
    const double h = 1.0 / d.resolution;
    vtkNew<vtkPolyDataToImageStencil> stencil;
    stencil->SetInputData(mesh);
    stencil->SetOutputOrigin(d.origin.x, d.origin.y, d.origin.z);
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
}

RefinedGrid refinement(const Grid& base, Vec3 extent)
{
    const int n = base.resolution;
    const int pad = (n + 1) / 2;
    // Leave 1 L upstream, 1.5 L downstream and 0.5 L on each side of the bounding box.
    const auto half = [n](double radius) { return static_cast<int>(std::ceil(radius * n)); };
    const int x = half(extent.x) + n, y = half(extent.y) + pad, z = half(extent.z) + pad;
    RefinedGrid f;
    f.x0 = 3 * n - x;
    f.y0 = 2 * n - y;
    f.z0 = 2 * n - z;
    f.nx = 2 * (2 * x + pad) + 2;
    f.ny = 4 * y + 2;
    f.nz = 4 * z + 2;
    f.resolution = 2 * n;
    // Fine centres are +/- 1/4 of a parent spacing from their parent. Index zero is a ghost.
    f.origin = base.position({f.x0 - 0.75, f.y0 - 0.75, f.z0 - 0.75});
    f.solid.resize(f.nx * f.ny * f.nz);
    return f;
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
    if (resolution < 6 || resolution > 24 || nx != 8 * resolution || ny != 4 * resolution ||
        nz != 4 * resolution || solid.size() != static_cast<size_t>(nx * ny * nz) || !surface ||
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
            !fits(f.z0, f.nz, nz) || f.solid.size() != static_cast<size_t>(f.nx * f.ny * f.nz))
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
        s.resolution > 24)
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
    d.nx = 8 * n;
    d.ny = d.nz = 4 * n;
    d.resolution = n;
    d.origin = {-3 + h / 2, -2 + h / 2, -2 + h / 2};
    d.length = length;
    d.surface = extractSurface(mesh, frame);
    d.solid.resize(d.nx * d.ny * d.nz);
    if (s.shape == Shape::Sphere)
    {
        d.area = std::numbers::pi * length * length / 4;
        prepareSphere(d, !s.refine);
        if (s.refine)
        {
            d.fine = refinement(d, {0.5, 0.5, 0.5});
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

    voxelize(d, mesh);
    if (s.refine)
    {
        mesh->GetBounds(bounds);
        const auto extent = [&](int i) { return std::max(std::abs(bounds[i]), std::abs(bounds[i + 1])); };
        d.fine = refinement(d, {extent(0), extent(2), extent(4)});
        voxelize(*d.fine, mesh);
    }
    Grid& walls = d.fine ? static_cast<Grid&>(*d.fine) : d;
    if (std::none_of(walls.solid.begin(), walls.solid.end(), [](auto cell) { return cell != 0; }))
    {
        throw std::runtime_error("UnresolvedShape");
    }
    d.area = projectedArea(s, frame.axial, mesh);
    d.validate();
    findWallCuts(walls, mesh);
    return d;
}
} // namespace flow
