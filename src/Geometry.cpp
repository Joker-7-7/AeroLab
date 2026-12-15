#include "Flow.hpp"

#include <vtkCellArray.h>
#include <vtkCleanPolyData.h>
#include <vtkCubeSource.h>
#include <vtkDataArray.h>
#include <vtkErrorCode.h>
#include <vtkFeatureEdges.h>
#include <vtkImageStencilData.h>
#include <vtkNew.h>
#include <vtkPointData.h>
#include <vtkPolyData.h>
#include <vtkPolyDataNormals.h>
#include <vtkPolyDataToImageStencil.h>
#include <vtkSTLReader.h>
#include <vtkSmartPointer.h>
#include <vtkSphereSource.h>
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
        throw std::invalid_argument("Выберите STL-файл.");
    }

    // vtkSTLReader uses the facet count from the binary header for preallocation.
    // Reject truncated input before a corrupt count can trigger a huge allocation.
    std::ifstream input(std::filesystem::u8path(path), std::ios::binary | std::ios::ate);
    const auto bytes = input.tellg();
    if (!input || bytes < 84)
    {
        throw std::runtime_error("Не удалось открыть STL или файл слишком короткий.");
    }
    input.seekg(0);
    std::array<unsigned char, 84> header{};
    if (!input.read(reinterpret_cast<char*>(header.data()), header.size()))
    {
        throw std::runtime_error("Не удалось прочитать заголовок STL.");
    }
    if (std::find(header.begin(), header.end(), 0) != header.end())
    {
        const auto count =
            header[80] | (header[81] << 8) | (header[82] << 16) | (std::uint32_t(header[83]) << 24);
        if (count < 4 || 84LL + 50LL * count != static_cast<std::streamoff>(bytes))
        {
            throw std::runtime_error("Размер бинарного STL не соответствует числу треугольников.");
        }
    }

    vtkNew<vtkSTLReader> reader;
    reader->SetFileName(path.c_str());
    reader->MergingOff();
    reader->Update();
    auto* mesh = reader->GetOutput();
    if (reader->GetErrorCode() != vtkErrorCode::NoError || mesh->GetNumberOfPolys() < 4)
    {
        throw std::runtime_error("Не удалось прочитать замкнутую поверхность STL.");
    }

    for (vtkIdType i = 0; i < mesh->GetNumberOfPoints(); ++i)
    {
        double p[3];
        mesh->GetPoint(i, p);
        if (!std::isfinite(p[0]) || !std::isfinite(p[1]) || !std::isfinite(p[2]))
        {
            throw std::runtime_error("STL содержит некорректные координаты.");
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
        throw std::runtime_error("В STL есть разрывы или неманифолдные рёбра. Нужна замкнутая модель.");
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
        throw std::invalid_argument("Неизвестный тип объекта.");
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
        throw std::runtime_error("Не удалось подготовить нормали поверхности.");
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
            throw std::runtime_error("Ожидалась треугольная сетка.");
        }
        surface->triangles.push_back(
            {static_cast<int>(ids[0]), static_cast<int>(ids[1]), static_cast<int>(ids[2])});
    }
    return surface;
}
} // namespace

void Domain::validate() const
{
    if (resolution < 6 || resolution > 24 || nx != 8 * resolution || ny != 4 * resolution ||
        nz != 4 * resolution || solid.size() != static_cast<size_t>(nx * ny * nz) || !surface ||
        !(length >= 0.001 && length <= 100) || !(area > 0) || !std::isfinite(area))
    {
        throw std::invalid_argument("Некорректная расчётная область.");
    }

    // Every solid node must have all 18 lattice neighbours inside the domain.
    for (int z = 0; z < nz; ++z)
    {
        for (int y = 0; y < ny; ++y)
        {
            const auto row = solid.begin() + index(0, y, z);
            const bool edge = !y || !z || y == ny - 1 || z == nz - 1;
            if (row[0] || row[nx - 1] ||
                (edge && std::any_of(row, row + nx, [](auto cell) { return cell != 0; })))
            {
                throw std::invalid_argument("Объект касается границы расчётной области.");
            }
        }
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
        throw std::invalid_argument("Проверьте размеры, углы и разрешение сетки.");
    }

    auto mesh = makeMesh(s);
    double bounds[6];
    mesh->GetBounds(bounds);
    const Vec3 center{(bounds[0] + bounds[1]) / 2, (bounds[2] + bounds[3]) / 2, (bounds[4] + bounds[5]) / 2};
    const double span = std::max({bounds[1] - bounds[0], bounds[3] - bounds[2], bounds[5] - bounds[4]});
    if (!(span > 0) || bounds[0] == bounds[1] || bounds[2] == bounds[3] || bounds[4] == bounds[5])
    {
        throw std::invalid_argument("Модель должна иметь ненулевой объём.");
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
    Domain d{8 * n,
             4 * n,
             4 * n,
             n,
             {-3 + h / 2, -2 + h / 2, -2 + h / 2},
             length,
             0,
             {},
             extractSurface(mesh, frame)};
    // Align the lattice with the inlet so even vertical wind has the same boundary conditions.
    for (vtkIdType i = 0; i < points->GetNumberOfPoints(); ++i)
    {
        double p[3];
        points->GetPoint(i, p);
        const auto v = frame.toLocal({p[0], p[1], p[2]});
        points->SetPoint(i, v.x, v.y, v.z);
    }
    points->Modified();

    vtkNew<vtkPolyDataToImageStencil> stencil;
    stencil->SetInputData(mesh);
    stencil->SetOutputOrigin(d.origin.x, d.origin.y, d.origin.z);
    stencil->SetOutputSpacing(h, h, h);
    stencil->SetOutputWholeExtent(0, d.nx - 1, 0, d.ny - 1, 0, d.nz - 1);
    stencil->Update();

    d.solid.resize(d.nx * d.ny * d.nz);
    int projected = 0;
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
            const auto row = d.solid.begin() + d.index(0, y, z);
            projected += std::find(row, row + d.nx, 1) != row + d.nx;
        }
    }
    if (!projected)
    {
        throw std::runtime_error("Объект не попал в сетку. Увеличьте разрешение или толщину.");
    }
    d.area = projected * (length * h) * (length * h);
    return d;
}
} // namespace flow
