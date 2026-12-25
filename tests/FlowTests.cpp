#include "AngleStudy.hpp"
#include "Comparison.hpp"
#include "Flow.hpp"
#include "GridStudy.hpp"
#include "Lattice.hpp"
#include "Refinement.hpp"
#include "Slice.hpp"
#include "StabilityFixture.hpp"
#include "StlFixture.hpp"
#include "Validation.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <initializer_list>
#include <ios>
#include <iostream>
#include <limits>
#include <numbers>
#include <numeric>
#include <stdexcept>
#include <stop_token>
#include <utility>
#include <vector>

using namespace flow;

namespace
{
using fixtures::StlFile;
using fixtures::writeBlock;

void checkSameWalls(const Grid& actual, const Grid& expected, double tolerance)
{
    ASSERT_EQ(actual.nx, expected.nx);
    ASSERT_EQ(actual.ny, expected.ny);
    ASSERT_EQ(actual.nz, expected.nz);
    ASSERT_EQ(actual.solid, expected.solid);
    ASSERT_EQ(actual.wallCuts.size(), expected.wallCuts.size());
    for (std::size_t i = 0; i < actual.wallCuts.size(); ++i)
    {
        const auto& cut = actual.wallCuts[i];
        ASSERT_EQ(cut.wall, expected.wallCuts[i].wall);
        ASSERT_EQ(cut.direction, expected.wallCuts[i].direction);
        ASSERT_NEAR(cut.fraction, expected.wallCuts[i].fraction, tolerance);
    }
}

Vec3 cutPosition(const Grid& grid, const WallCut& cut)
{
    const auto c = lattice::directions[cut.direction];
    const int i = cut.wall;
    const Vec3 node{double(i % grid.nx), double(i / grid.nx % grid.ny), double(i / (grid.nx * grid.ny))};
    const Vec3 step{double(c.x), double(c.y), double(c.z)};
    return grid.position(node - step * (1 - cut.fraction));
}

void checkBoxCuts(const Domain& d, Vec3 size)
{
    const Grid& grid = d.fine ? static_cast<const Grid&>(*d.fine) : d;
    ASSERT_FALSE(grid.wallCuts.empty());
    std::size_t links = 0;
    lattice::forEachWallLink(grid, [&](int, int, int) { ++links; });
    ASSERT_EQ(grid.wallCuts.size(), links);
    for (const auto& cut : grid.wallCuts)
    {
        ASSERT_GT(cut.fraction, 0);
        ASSERT_LE(cut.fraction, 1);
        const auto p = d.surface->frame.toWorld(cutPosition(grid, cut)) * d.length;
        const double radius =
            std::max({std::abs(p.x) / size.x, std::abs(p.y) / size.y, std::abs(p.z) / size.z});
        ASSERT_NEAR(radius, 0.5, 1e-12);
    }
}
} // namespace

TEST(Geometry, ProjectedAreaTracksDirection)
{
    Settings s;
    s.shape = Shape::Box;
    s.size = {1, 0.6, 0.4};
    const auto alongX = prepare(s);
    EXPECT_NEAR(alongX.area, 0.24, 1e-8);
    EXPECT_EQ(std::count(alongX.solid.begin(), alongX.solid.end(), 1), 240);

    s.azimuth = 90;
    const auto alongY = prepare(s);
    EXPECT_NEAR(alongY.area, 0.4, 1e-8);
    EXPECT_NEAR(alongY.surface->frame.axial.y, 1, 1e-8);
    s.elevation = -90;
    const auto down = prepare(s);
    EXPECT_NEAR(down.area, 0.6, 1e-8);
    EXPECT_NEAR(down.surface->frame.axial.z, -1, 1e-8);

    s.azimuth = 30;
    s.elevation = 0;
    const auto rotated = prepare(s);
    EXPECT_NEAR(rotated.area, 0.24 * std::sqrt(3.0) / 2 + 0.4 / 2, 1e-10);
    checkBoxCuts(rotated, s.size);
}

TEST(Geometry, BoxFacesIncludeBoundaryNodesOnBothSides)
{
    Settings s;
    s.shape = Shape::Box;
    s.resolution = 10;
    for (const double width : {0.499, 0.5, 0.501})
    {
        SCOPED_TRACE(width);
        // At 500 mm the faces pass exactly through the nodes at +/-2.5 lattice steps.
        const int layers = width < 0.5 ? 4 : 6;
        for (const auto size : {Vec3{1, width, 0.4}, Vec3{1, 0.4, width}})
        {
            s.size = size;
            const auto d = prepare(s);
            EXPECT_EQ(std::count(d.solid.begin(), d.solid.end(), 1), 10 * layers * 4);
            checkBoxCuts(d, size);
        }
    }

    s.size = {0.45, 1, 0.4};
    s.azimuth = 90;
    s.refine = true;
    const auto local = prepare(s);
    ASSERT_TRUE(local.fine);
    EXPECT_TRUE(local.wallCuts.empty());
    EXPECT_EQ(std::count(local.fine->solid.begin(), local.fine->solid.end(), 1), 10 * 20 * 8);
    checkBoxCuts(local, s.size);
}

TEST(Geometry, CubeFacesOnOddGridIncludeEdgesAndCorners)
{
    Settings s;
    s.shape = Shape::Cube;
    s.resolution = 9;
    s.elevation = 90;
    const auto d = prepare(s);
    EXPECT_EQ(std::count(d.solid.begin(), d.solid.end(), 1), 10 * 10 * 10);
    checkBoxCuts(d, {s.size.x, s.size.x, s.size.x});
}

TEST(Geometry, SphereIndependentOfRenderMeshOrientation)
{
    Settings s;
    const auto straight = prepare(s);
    s.azimuth = 37;
    s.elevation = 12;
    const auto tilted = prepare(s);
    EXPECT_DOUBLE_EQ(tilted.area, std::numbers::pi / 16);
    EXPECT_EQ(straight.solid, tilted.solid);
    ASSERT_FALSE(tilted.wallCuts.empty());
    ASSERT_EQ(straight.wallCuts.size(), tilted.wallCuts.size());
    for (std::size_t i = 0; i < straight.wallCuts.size(); ++i)
    {
        ASSERT_DOUBLE_EQ(straight.wallCuts[i].fraction, tilted.wallCuts[i].fraction);
    }
}

TEST(Geometry, RejectsInvalidInputAndUnresolvedSolids)
{
    Settings s;
    s.shape = Shape::Box;
    s.size.y = -1;
    EXPECT_THROW(prepare(s), std::invalid_argument);
    s.size = {1, 0.001, 1};
    EXPECT_THROW(prepare(s), std::runtime_error);
    s.azimuth = std::numeric_limits<double>::quiet_NaN();
    EXPECT_THROW(prepare(s), std::invalid_argument);
    s.shape = Shape::Stl;
    s.azimuth = 0;
    EXPECT_THROW(prepare(s), std::invalid_argument);
}

TEST(Geometry, DetectsDisconnectedPlatesOnTheWallGrid)
{
    Settings s;
    s.shape = Shape::Box;
    s.size = {1, 0.5, 0.01};
    s.elevation = 11;
    for (bool refine : {false, true})
    {
        SCOPED_TRACE(refine);
        s.refine = refine;
        try
        {
            prepare(s);
            FAIL() << "The inclined plate breaks into isolated strips";
        }
        catch (const std::runtime_error& error)
        {
            EXPECT_STREQ(error.what(), "DisconnectedBox");
        }
    }

    // At 30 degrees the surface-distance test alone misses the gap between strips.
    const StlFile file;
    {
        auto out = file.open();
        out << "solid plate\n";
        writeBlock(out, {-500, -250, -5}, {500, 250, 5});
        out << "endsolid plate\n";
        out.close();
    }
    s.shape = Shape::Stl;
    s.stlPath = file.path;
    s.elevation = 30;
    s.refine = false;
    EXPECT_TRUE(prepare(s).stlResolutionWarning);
}

TEST(Geometry, ThinBoxWarningUsesShortestDimensionAndWallSpacing)
{
    Settings s;
    s.shape = Shape::Box;
    s.size = {0.5, 1, 0.15};
    const auto coarse = prepare(s);
    ASSERT_TRUE(coarse.thinBoxCells);
    EXPECT_DOUBLE_EQ(*coarse.thinBoxCells, 1.5);
    s.refine = true;
    EXPECT_FALSE(prepare(s).thinBoxCells);
    s.size.x = 0.1;
    EXPECT_FALSE(prepare(s).thinBoxCells);
}

TEST(Geometry, ClosedAndOpenStl)
{
    const StlFile file;
    const auto writeTetra = [&](bool closed) {
        auto out = file.open();
        out << "solid tetra\n";
        const char* p[] = {"10 10 10", "20 10 10", "10 20 10", "10 10 20"};
        const int faces[][3] = {{0, 2, 1}, {0, 1, 3}, {0, 3, 2}, {1, 2, 3}, {0, 2, 1}};
        for (int i = 0; i < 4; ++i)
        {
            out << "facet normal 0 0 0\nouter loop\n";
            // Replace the last face by a duplicate to exercise the edge topology check.
            for (int id : faces[(!closed && i == 3) ? 4 : i])
            {
                out << "vertex " << p[id] << "\n";
            }
            out << "endloop\nendfacet\n";
        }
        out << "endsolid tetra\n";
        out.close();
    };
    Settings s;
    s.shape = Shape::Stl;
    s.stlPath = file.path;
    s.size.x = 2;
    writeTetra(true);
    const auto d = prepare(s);
    EXPECT_EQ(d.surface->triangles.size(), 4);
    EXPECT_NEAR(d.area, 2.0, 0.01);
    EXPECT_NEAR(d.length, 2.0, 1e-8);
    // At N=9 all four faces, including the inclined one, pass through lattice nodes.
    s.resolution = 9;
    const auto aligned = prepare(s);
    // Non-negative integer offsets from the right-angle vertex with x + y + z <= 9.
    EXPECT_EQ(std::count(aligned.solid.begin(), aligned.solid.end(), 1), 220);
    std::size_t links = 0;
    lattice::forEachWallLink(aligned, [&](int, int, int) { ++links; });
    EXPECT_EQ(aligned.wallCuts.size(), links);
    for (const auto& cut : aligned.wallCuts)
    {
        const auto p = cutPosition(aligned, cut);
        ASSERT_NEAR(std::max({-p.x, -p.y, -p.z, p.x + p.y + p.z + 1}), 0.5, 1e-12);
    }
    writeTetra(false);
    EXPECT_THROW(prepare(s), std::runtime_error);
    {
        auto out = file.open(std::ios::binary);
        std::array<char, 84> header{};
        header[83] = 0x7f;
        out.write(header.data(), header.size());
        out.close();
    }
    EXPECT_THROW(prepare(s), std::runtime_error);
}

TEST(Geometry, StlMatchesAnalyticBoxOnBothGrids)
{
    const StlFile file;
    const auto compare = [&](Vec3 size, int resolution, double azimuth, double elevation, bool refine,
                             double scale = 1000) {
        SCOPED_TRACE(::testing::Message()
                     << size.x << ' ' << size.y << ' ' << size.z << " N=" << resolution
                     << " angles=" << azimuth << ' ' << elevation << " refine=" << refine);
        {
            auto out = file.open();
            out << "solid block\n";
            writeBlock(out, size * (-scale / 2), size * (scale / 2));
            out << "endsolid block\n";
            out.close();
        }
        Settings s;
        s.shape = Shape::Box;
        s.size = size;
        s.resolution = resolution;
        s.azimuth = azimuth;
        s.elevation = elevation;
        s.refine = refine;
        const auto box = prepare(s);
        s.shape = Shape::Stl;
        s.stlPath = file.path;
        const auto mesh = prepare(s);
        EXPECT_FALSE(mesh.stlResolutionWarning);
        const double tolerance = scale == 1000 ? 1e-12 : std::numeric_limits<float>::epsilon() * resolution;
        checkSameWalls(mesh, box, tolerance);
        if (refine)
        {
            ASSERT_TRUE(mesh.fine && box.fine);
            checkSameWalls(*mesh.fine, *box.fine, tolerance);
        }
    };
    for (double width : {0.499, 0.5, 0.501})
    {
        compare({1, width, 0.4}, 10, 0, 0, false);
        compare({1, 0.4, width}, 10, 0, 0, false);
    }
    compare({1, 1, 1}, 9, 0, 90, false);
    compare({1, 0.5, 0.4}, 14, 35, 20, false);
    compare({1, 0.45, 0.4}, 10, 90, 0, true);
    // In metres the STL reader rounds 0.35 down and 0.2 up to the nearest float.
    compare({1, 0.7, 0.4}, 10, 0, 0, false, 1);
    compare({1, 0.7, 0.4}, 10, 0, 0, true, 1);
}

TEST(Geometry, StlKeepsCavityOpenUpToItsInnerFaces)
{
    const StlFile file;
    {
        auto out = file.open();
        out << "solid shell\n";
        writeBlock(out, {-500, -500, -500}, {500, 500, 500});
        // Reverse the winding for the inner shell.
        writeBlock(out, {250, 250, 250}, {-250, -250, -250});
        out << "endsolid shell\n";
        out.close();
    }
    Settings s;
    s.shape = Shape::Stl;
    s.stlPath = file.path;
    s.resolution = 10;
    const auto d = prepare(s);
    // Only the four layers strictly between -0.25 and 0.25 belong to the cavity on each axis.
    EXPECT_EQ(std::count(d.solid.begin(), d.solid.end(), 1), 10 * 10 * 10 - 4 * 4 * 4);
    EXPECT_FALSE(d.solid[d.index(30, 20, 20)]);
    for (const auto& cut : d.wallCuts)
    {
        const auto p = cutPosition(d, cut);
        const double radius = std::max({std::abs(p.x), std::abs(p.y), std::abs(p.z)});
        ASSERT_NEAR(radius, radius < 0.4 ? 0.25 : 0.5, 1e-12);
    }
}

TEST(Geometry, StlUsesFirstHitEvenWhenLinkEndsOnAnotherSurface)
{
    const StlFile file;
    {
        auto out = file.open();
        out << "solid blocks\n";
        writeBlock(out, {-500, -200, -200}, {-470, 200, 200});
        writeBlock(out, {-450, -200, -200}, {500, 200, 200});
        out << "endsolid blocks\n";
        out.close();
    }
    Settings s;
    s.shape = Shape::Stl;
    s.stlPath = file.path;
    s.resolution = 10;
    const auto d = prepare(s);
    // The +X link from -0.55 to -0.45 meets surfaces at -0.5, -0.47 and -0.45.
    const int wall = d.index(25, d.ny / 2, d.nz / 2);
    const auto hit = std::find_if(d.wallCuts.begin(), d.wallCuts.end(),
                                  [&](const WallCut& cut) { return cut.wall == wall && cut.direction == 1; });
    ASSERT_NE(hit, d.wallCuts.end());
    EXPECT_NEAR(hit->fraction, 0.5, 1e-12);
}

TEST(Geometry, StlRejectsMissingShellsOnTheWallGrid)
{
    const StlFile file;
    Settings s;
    s.shape = Shape::Stl;
    s.stlPath = file.path;
    s.size.x = 1;
    const auto expectMissing = [&] {
        try
        {
            prepare(s);
            FAIL() << "The block alone must not validate the whole assembly";
        }
        catch (const std::runtime_error& error)
        {
            EXPECT_STREQ(error.what(), "UnresolvedStlComponent");
        }
    };

    // Both 10 mm plates lie between nodes on every preset, even at 40 cells per length.
    fixtures::writeAssembly(file, 0);
    for (int n : {10, 14, 20})
    {
        for (bool refine : {false, true})
        {
            SCOPED_TRACE(::testing::Message() << "N=" << n << " refine=" << refine);
            s.resolution = n;
            s.refine = refine;
            expectMissing();
        }
    }

    s.resolution = 10;
    s.refine = false;
    fixtures::writeAssembly(file, 44);
    expectMissing();
    // At 45 mm a face touches the coarse nodes at x=50 mm. The fine grid misses it.
    fixtures::writeAssembly(file, 45);
    EXPECT_TRUE(prepare(s).stlResolutionWarning);
    s.refine = true;
    expectMissing();

    // Conversely only the fine grid has nodes at x=25 mm.
    fixtures::writeAssembly(file, 25);
    EXPECT_TRUE(prepare(s).stlResolutionWarning);
    s.refine = false;
    expectMissing();
}

TEST(Geometry, StlChecksInnerShellEvenIfOuterBlockCoversIt)
{
    const StlFile file;
    {
        auto out = file.open();
        out << "solid cavity\n";
        fixtures::writeBlock(out, {-500, -500, -500}, {500, 500, 500});
        fixtures::writeBlock(out, {40, 40, 40}, {-40, -40, -40});
        out << "endsolid cavity\n";
        out.close();
    }
    Settings s;
    s.shape = Shape::Stl;
    s.stlPath = file.path;
    s.resolution = 10;
    EXPECT_THROW(prepare(s), std::runtime_error);
    s.refine = true;
    EXPECT_FALSE(prepare(s).stlResolutionWarning);
}

TEST(Geometry, StlWarnsWhenOnlyTheThinEndOfOneShellDisappears)
{
    const StlFile file;
    fixtures::writeWedge(file);
    Settings s;
    s.shape = Shape::Stl;
    s.stlPath = file.path;
    s.resolution = 10;
    for (double angle : {0.0, 90.0})
    {
        s.azimuth = angle;
        s.refine = false;
        EXPECT_TRUE(prepare(s).stlResolutionWarning);
        s.refine = true;
        EXPECT_FALSE(prepare(s).stlResolutionWarning);
    }
}

TEST(Solver, ZeroAndInvalidSpeed)
{
    const auto d = prepare({});
    const auto result = solve(d, 0);
    EXPECT_EQ(result.drag, 0);
    EXPECT_EQ(result.lift, 0);
    EXPECT_EQ(result.sideForce, 0);
    EXPECT_FALSE(result.liftCoefficient);
    EXPECT_FALSE(result.sideCoefficient);
    EXPECT_FALSE(result.liftToDrag);
    EXPECT_EQ(result.coefficient, 0);
    EXPECT_EQ(result.dynamicPressure, 0);
    EXPECT_FALSE(result.pressureCoefficient(0).has_value());
    EXPECT_EQ(result.steps, 0);
    EXPECT_TRUE(result.forceHistory.empty());
    EXPECT_FALSE(result.viscosityRounding);
    EXPECT_FALSE(result.convergence);
    EXPECT_FALSE(result.dragDrift());
    ASSERT_EQ(result.pressure.size(), d.solid.size());
    EXPECT_EQ(result.pressureRange(d), std::make_pair(0.0, 0.0));
    EXPECT_TRUE(std::all_of(result.pressure.begin(), result.pressure.end(), [](double p) { return p == 0; }));
    EXPECT_TRUE(trace(d, result.velocity, 0).empty());
    EXPECT_THROW(solve(d, -1), std::invalid_argument);
    EXPECT_THROW(solve(d, std::numeric_limits<double>::quiet_NaN()), std::invalid_argument);
    EXPECT_THROW(trace(d, {}, 1), std::invalid_argument);
}

TEST(Solver, RejectsRelaxationRoundedToHalfOnEitherGridMode)
{
    Settings s;
    s.size.x = 20;
    for (bool refine : {false, true})
    {
        SCOPED_TRACE(refine);
        s.refine = refine;
        const auto d = prepare(s);
        // At 70 m/s tau rounds to 0.5 on the base grid even though the fine tau is representable.
        try
        {
            solve(d, 70);
            FAIL() << "Expected the loss of molecular viscosity to be reported";
        }
        catch (const std::invalid_argument& error)
        {
            EXPECT_STREQ(error.what(), "InsufficientRelaxationPrecision");
        }
        EXPECT_EQ(solve(d, 0).velocity.size(), d.nodeCount());
        std::stop_source stop;
        EXPECT_NO_THROW(solve(d, 40, stop.get_token(), [&](int, auto*) { stop.request_stop(); }));
        EXPECT_TRUE(stop.stop_requested());
    }
}

TEST(Solver, ViscosityWarningChecksBothSignsAndBothLevels)
{
    ViscosityRounding rounding{0.05, -0.05};
    EXPECT_FALSE(rounding.warning());
    rounding.fineError = -0.051;
    EXPECT_TRUE(rounding.warning());
    rounding.fineError.reset();
    rounding.baseError = -0.051;
    EXPECT_TRUE(rounding.warning());
    rounding.baseError = 0.051;
    EXPECT_TRUE(rounding.warning());
}

TEST(Solver, ReportsViscosityRoundingOnEachActiveGrid)
{
    Settings s;
    s.size.x = 12;
    s.speed = 40;
    s.resolution = 6;
    // Cell widths are 2 m and 1 m. Both relaxation times round to the first float above 0.5.
    // Convert that one step back to physical viscosity using the velocity and length units.
    const double velocityUnit = s.speed / 0.055f;
    const double viscosityPerMetre = std::ldexp(1.0, -24) / 3 * velocityUnit;
    for (bool refine : {false, true})
    {
        SCOPED_TRACE(refine);
        s.refine = refine;
        const auto d = prepare(s);
        const auto r = solve(d, s.speed);
        ASSERT_TRUE(r.viscosityRounding);
        const auto& rounding = *r.viscosityRounding;
        EXPECT_TRUE(rounding.warning());
        EXPECT_NEAR(rounding.baseError, 2 * viscosityPerMetre / kinematicViscosity - 1, 1e-12);
        ASSERT_EQ(rounding.fineError.has_value(), refine);
        if (refine)
        {
            EXPECT_NEAR(*rounding.fineError, viscosityPerMetre / kinematicViscosity - 1, 1e-12);
        }
    }
}

TEST(Geometry, BinaryNozzleRetainsOpenChannel)
{
    Settings s;
    s.shape = Shape::Stl;
    s.stlPath = "examples/Nozzle.stl";
    s.size.x = 1;
    const auto d = prepare(s);
    EXPECT_EQ(d.surface->triangles.size(), 960);
    EXPECT_FALSE(d.stlResolutionWarning);
    EXPECT_GT(d.area, 0.60);
    EXPECT_LT(d.area, 0.76);
    for (int x = 0; x < d.nx; ++x)
    {
        ASSERT_FALSE(d.solid[d.index(x, d.ny / 2, d.nz / 2)]);
    }
    const auto r = solve(d, 12);
    EXPECT_GT(r.drag, 0);
    EXPECT_GT(r.velocity[d.index(34, d.ny / 2, d.nz / 2)].x, 0);
}

TEST(Geometry, NozzleThroatFollowsStlAcrossGrids)
{
    Settings s;
    s.shape = Shape::Stl;
    s.stlPath = "examples/Nozzle.stl";
    s.size.x = 1;
    // Both rims are regular 48-gons. The axial silhouette excludes the through-hole.
    const double area = 24 * std::sin(std::numbers::pi / 24) * (0.5 * 0.5 - 0.18 * 0.18);
    for (const int n : {10, 14, 20})
    {
        SCOPED_TRACE(n);
        s.resolution = n;
        const auto d = prepare(s);
        EXPECT_NEAR(d.area, area, 0.001);
        // Check every transverse link from inside the cylindrical throat, including diagonals.
        int checked = 0;
        std::size_t links = 0;
        lattice::forEachWallLink(d, [&](int wall, int fluid, int q) {
            ASSERT_LT(links, d.wallCuts.size());
            const auto& cut = d.wallCuts[links++];
            ASSERT_EQ(cut.wall, wall);
            ASSERT_EQ(cut.direction, q);
            ASSERT_GT(cut.fraction, 0);
            ASSERT_LE(cut.fraction, 1);
            const auto c = lattice::directions[q];
            const auto p = d.position(
                {double(fluid % d.nx), double(fluid / d.nx % d.ny), double(fluid / (d.nx * d.ny))});
            if (c.x || p.x <= 0.22 || p.x >= 0.5 || std::hypot(p.y, p.z) >= 0.18)
            {
                return;
            }
            const double step = cut.fraction / n;
            // A 48-gon deviates from its circumcircle by up to 0.18 * (1 - cos(pi/48)).
            EXPECT_NEAR(std::hypot(p.y + step * c.y, p.z + step * c.z), 0.18, 0.0004);
            ++checked;
        });
        EXPECT_EQ(d.wallCuts.size(), links);
        EXPECT_GT(checked, 0);
    }
}

TEST(Refinement, LocalWallsMatchUniformFineGrid)
{
    Settings s;
    s.stlPath = "examples/Nozzle.stl";
    for (const auto shape : {Shape::Sphere, Shape::Box, Shape::Stl})
    {
        SCOPED_TRACE(static_cast<int>(shape));
        s.shape = shape;
        s.azimuth = shape == Shape::Box ? 35 : 0;
        s.elevation = shape == Shape::Box ? 20 : 0;
        s.resolution = 10;
        s.refine = true;
        const auto d = prepare(s);
        ASSERT_TRUE(d.fine);
        EXPECT_TRUE(d.wallCuts.empty());
        const auto& f = *d.fine;
        EXPECT_EQ(f.resolution, 2 * d.resolution);
        s.resolution = 20;
        s.refine = false;
        const auto full = prepare(s);
        EXPECT_FALSE(full.fine);
        EXPECT_LT(d.nodeCount(), full.nodeCount());
        EXPECT_DOUBLE_EQ(d.area, full.area);
        EXPECT_EQ(std::count(f.solid.begin(), f.solid.end(), 1),
                  std::count(full.solid.begin(), full.solid.end(), 1));
        ASSERT_FALSE(f.wallCuts.empty());
        ASSERT_EQ(f.wallCuts.size(), full.wallCuts.size());
        for (std::size_t i = 0; i < f.wallCuts.size(); ++i)
        {
            const auto& cut = f.wallCuts[i];
            const int x = cut.wall % f.nx, y = cut.wall / f.nx % f.ny, z = cut.wall / (f.nx * f.ny);
            ASSERT_EQ(full.wallCuts[i].wall,
                      full.index(2 * f.x0 + x - 1, 2 * f.y0 + y - 1, 2 * f.z0 + z - 1));
            ASSERT_EQ(full.wallCuts[i].direction, cut.direction);
            ASSERT_NEAR(full.wallCuts[i].fraction, cut.fraction, 1e-6);
        }
    }
}

TEST(Refinement, ResolvesThinWallAndRejectsMisalignedOrObstructedInterface)
{
    Settings s;
    s.shape = Shape::Box;
    s.size = {1, 0.06, 1};
    EXPECT_THROW(prepare(s), std::runtime_error);
    s.refine = true;
    auto d = prepare(s);
    ASSERT_TRUE(d.fine);
    auto& f = *d.fine;
    EXPECT_EQ(std::count(d.solid.begin(), d.solid.end(), 1), 0);
    EXPECT_FALSE(f.wallCuts.empty());
    f.solid[f.index(4, f.ny / 2, f.nz / 2)] = 1;
    EXPECT_THROW(solve(d, 1), std::invalid_argument);
    f.solid[f.index(4, f.ny / 2, f.nz / 2)] = 0;
    d.solid[d.index(1, 1, 1)] = 1;
    EXPECT_THROW(d.validate(), std::invalid_argument);
    d.solid[d.index(1, 1, 1)] = 0;
    ++f.x0;
    EXPECT_THROW(d.validate(), std::invalid_argument);
    --f.x0;
    f.solid.pop_back();
    EXPECT_THROW(d.validate(), std::invalid_argument);
}

TEST(Refinement, TransfersLinearDensityAcrossAllFacesAndHalfSteps)
{
    Settings s;
    s.resolution = 6;
    s.refine = true;
    const auto d = prepare(s);
    const auto& f = *d.fine;
    const lattice::Coupling coupling(d, f, 0.6f, 0.7f);
    const auto density = [](Vec3 p) { return 1 + .01 * p.x + .02 * p.y + .03 * p.z; };
    const auto linear = [&](const Grid& g) {
        std::vector<lattice::Populations> values(g.solid.size());
        for (int i = 0; i < int(values.size()); ++i)
        {
            const auto p = g.position({double(i % g.nx), double(i / g.nx % g.ny), double(i / (g.nx * g.ny))});
            const float rho = static_cast<float>(density(p));
            for (int q = 0; q < 19; ++q)
            {
                values[i][q] = rho / (q == 0 ? 3 : q <= 6 ? 18 : 36);
            }
            values[i][1] += 0.01f * rho;
            values[i][2] -= 0.01f * rho;
        }
        return values;
    };
    const auto mass = [](const auto& a) { return std::accumulate(a.begin(), a.end(), 0.0); };
    const auto momentum = [](const auto& a) {
        double jx = 0;
        for (int q = 0; q < 19; ++q)
        {
            jx += a[q] * lattice::directions[q].x;
        }
        return jx;
    };
    auto coarse = linear(d);
    auto fine = linear(f);
    const auto previous = fine;
    auto fullStep = previous;
    for (auto& value : coarse)
    {
        value[0] += .04f;
    }
    coupling.advanceGhosts(coarse, fine, fullStep);
    for (int z = 0; z < f.nz; ++z)
    {
        for (int y = 0; y < f.ny; ++y)
        {
            for (int x = 0; x < f.nx; ++x)
            {
                const int i = f.index(x, y, z);
                const bool edge = !x || !y || !z || x == f.nx - 1 || y == f.ny - 1 || z == f.nz - 1;
                ASSERT_NEAR(mass(fine[i]), mass(previous[i]) + (edge ? .02 : 0), 1e-6);
                ASSERT_NEAR(momentum(fine[i]), momentum(previous[i]), 1e-6);
                ASSERT_NEAR(mass(fullStep[i]), mass(previous[i]) + (edge ? .04 : 0), 1e-6);
                ASSERT_NEAR(momentum(fullStep[i]), momentum(previous[i]), 1e-6);
            }
        }
    }
    coupling.restrictToCoarse(fine, coarse);
    for (int z = 0; z < f.depth(); ++z)
    {
        for (int y = 0; y < f.height(); ++y)
        {
            for (int x = 0; x < f.width(); ++x)
            {
                if (std::min({x, y, z, f.width() - 1 - x, f.height() - 1 - y, f.depth() - 1 - z}) >= 2)
                {
                    continue;
                }
                const int i = d.index(f.x0 + x, f.y0 + y, f.z0 + z);
                const auto p = d.position({double(f.x0 + x), double(f.y0 + y), double(f.z0 + z)});
                ASSERT_NEAR(mass(coarse[i]), density(p), 2e-6);
                ASSERT_NEAR(momentum(coarse[i]), 0.02 * density(p), 1e-6);
            }
        }
    }
}

TEST(Solver, WallStressRetainsMassMomentumAndSteadyResponse)
{
    lattice::Populations equilibrium{}, bulk{}, wall{}, accelerated{};
    for (int q = 0; q < 19; ++q)
    {
        equilibrium[q] = 1.f / (q == 0 ? 3 : q <= 6 ? 18 : 36);
    }
    // Perturb normal and shear stresses while preserving unit mass and zero momentum.
    auto in = equilibrium;
    constexpr float d = 1.f / 512;
    in[0] -= 3 * d;
    in[1] += d;
    in[2] += d;
    in[7] += d / 2;
    in[8] += d / 2;
    constexpr float acceleration = 0.01f;
    ASSERT_TRUE(lattice::collide(equilibrium, accelerated, 0.5f, acceleration));
    ASSERT_TRUE(lattice::collide(in, bulk, 0.5f, acceleration));
    lattice::WallStress history;
    ASSERT_TRUE(lattice::collide(in, wall, 0.5f, acceleration, &history));
    double momentum = 0;
    for (int q = 0; q < 19; ++q)
    {
        EXPECT_NEAR(wall[q], 0.5 * (bulk[q] + accelerated[q]), 1e-7);
        momentum += wall[q] * lattice::directions[q].x;
    }
    EXPECT_NEAR(std::accumulate(wall.begin(), wall.end(), 0.0), 1, 1e-6);
    EXPECT_NEAR(momentum, acceleration, 1e-7);
    for (int i = 0; i < 20; ++i)
    {
        ASSERT_TRUE(lattice::collide(in, wall, 0.5f, acceleration, &history));
    }
    for (int q = 0; q < 19; ++q)
    {
        EXPECT_NEAR(wall[q], bulk[q], 1e-7);
    }
}

TEST(Solver, CollisionProjectsMixedMomentsAfterWallFiltering)
{
    // Use all three velocity components at non-unit density and excite all six stresses.
    constexpr double rho = 1.0625;
    constexpr float acceleration = 0.002f;
    constexpr std::array u{0.04, -0.03, 0.02};
    const auto weight = [](int q) { return 1.0 / (q == 0 ? 3 : q <= 6 ? 18 : 36); };
    lattice::Populations in, out;
    for (int q = 0; q < 19; ++q)
    {
        const auto c = lattice::directions[q];
        in[q] = static_cast<float>(weight(q) * rho * (1 + 3 * (c.x * u[0] + c.y * u[1] + c.z * u[2])));
    }
    lattice::WallStress s{0.003f, -0.002f, 0.001f, 0.004f, -0.005f, 0.006f};
    ASSERT_TRUE(lattice::collide(in, out, 0.51f, acceleration, &s));
    const auto scaled = lattice::rescale(out, 0.5f);

    // Evaluate the Hermite expansion directly, independent of the opposite-pair implementation.
    const double stress[3][3] = {{s.xx, s.xy, s.xz}, {s.xy, s.yy, s.yz}, {s.xz, s.yz, s.zz}};
    const std::array v{u[0] + acceleration, u[1], u[2]};
    for (int q = 0; q < 19; ++q)
    {
        SCOPED_TRACE(q);
        const auto [x, y, z] = lattice::directions[q];
        const std::array c{x, y, z};
        double equilibrium = 1, correction = 0;
        for (int i = 0; i < 3; ++i)
        {
            equilibrium += 3 * c[i] * v[i];
            for (int j = 0; j < 3; ++j)
            {
                const double h2 = c[i] * c[j] - (i == j ? 1.0 / 3 : 0);
                equilibrium += 4.5 * h2 * v[i] * v[j];
                correction += 4.5 * h2 * stress[i][j];
                if (i != j)
                {
                    const double h3 = (c[i] * c[i] - 1.0 / 3) * c[j];
                    correction += 13.5 * h3 * (2 * v[i] * stress[i][j] + v[j] * stress[i][i]);
                }
            }
        }
        EXPECT_NEAR(out[q], weight(q) * (rho * equilibrium + correction), 1e-7);
        EXPECT_NEAR(scaled[q], weight(q) * (rho * equilibrium + 0.5 * correction), 1e-7);
    }
}

TEST(Solver, PeriodicShearWaveDoesNotGrowAtHighReynoldsNumber)
{
    // Fast at Re = 400,000. Neither sign pattern in Y should amplify a small transverse wave.
    constexpr double u = 0.055;
    constexpr float tau = static_cast<float>(0.5 + 3 * u * 10 / 400000);
    for (bool alternate : {false, true})
    {
        SCOPED_TRACE(alternate);
        const auto wave = fixtures::measureWave(u, tau, 3, alternate);
        EXPECT_LT(wave.gain, 1);
    }
}

TEST(Solver, WallInterpolationConservesMassAndTransfersMomentum)
{
    Domain d;
    d.nx = 4;
    d.ny = d.nz = 1;
    d.solid = {0, 0, 0, 1};
    const auto check = [&](double fraction, double expected) {
        SCOPED_TRACE(fraction);
        std::array<lattice::Populations, 4> f{};
        f[2][0] = 0.5f;
        f[2][1] = 0.125f;
        f[1][1] = 0.25f;
        f[0][1] = 0.5f;
        f[2][2] = 0.375f;
        f[1][2] = 0.625f;
        const auto link = lattice::makeLink(d, 3, 2, 1, fraction);
        double rest = f[2][0];
        const double impulse = link.reflect(f, rest);
        EXPECT_NEAR(f[3][2], expected, 1e-7);
        EXPECT_DOUBLE_EQ(rest + f[3][2], 0.625);
        EXPECT_NEAR(impulse, 0.125 + expected, 1e-7);
    };
    check(0.25, 0.171875);
    check(0.5, 0.125);
    check(0.75, 23.0 / 120);
    check(1, 5.0 / 24);
    check(0, 0.125);
    d.solid[0] = 1; // Only the linear stencil fits.
    check(0.25, 0.1875);
    d.solid[1] = 1; // One fluid cell between walls.
    check(0.25, 0.125);
    check(0.75, 5.0 / 24);
}

TEST(Solver, LaminarSphereDragImprovesOverHalfwayReflection)
{
    Settings s;
    s.size.x = 0.015;
    s.speed = 0.1;
    auto d = prepare(s);
    const auto curved = solve(d, s.speed);
    d.wallCuts.clear();
    const auto halfway = solve(d, s.speed);
    ASSERT_NEAR(curved.reynolds, 100, 1e-10);
    // Schiller-Naumann for an isolated sphere. Our finite domain still introduces blockage.
    const double reference = 24.0 / 100 * (1 + 0.15 * std::pow(100.0, 0.687));
    EXPECT_LT(std::abs(curved.coefficient - reference), std::abs(halfway.coefficient - reference));
    EXPECT_NEAR(curved.coefficient, reference, 0.25 * reference);
    std::cout << "Re = 100, Cd = " << curved.coefficient << ", halfway Cd = " << halfway.coefficient
              << ", correlation = " << reference << "\n";
}

TEST(Validation, ExpandedTunnelsKeepTheSameWallGeometry)
{
    Settings s;
    s.resolution = 6;
    for (bool refine : {false, true})
    {
        s.refine = refine;
        s.tunnel = {};
        const auto base = prepare(s);
        for (auto size : {TunnelSize{12, 4}, TunnelSize{8, 8}})
        {
            s.tunnel = size;
            const auto expanded = prepare(s);
            EXPECT_EQ(expanded.nx, size.length * s.resolution);
            EXPECT_EQ(expanded.ny, size.width * s.resolution);
            EXPECT_EQ(expanded.nz, expanded.ny);
            EXPECT_EQ(expanded.area, base.area);
            const int dx = (expanded.nx - base.nx) / 2;
            const int dy = (expanded.ny - base.ny) / 2;
            const auto offset = expanded.position({double(dx), double(dy), double(dy)}) - base.origin;
            EXPECT_LT(offset.dot(offset), 1e-24);
            for (int z = 0; z < base.nz; ++z)
            {
                for (int y = 0; y < base.ny; ++y)
                {
                    for (int x = 0; x < base.nx; ++x)
                    {
                        ASSERT_EQ(base.solid[base.index(x, y, z)],
                                  expanded.solid[expanded.index(x + dx, y + dy, z + dy)]);
                    }
                }
            }
            if (refine)
            {
                ASSERT_TRUE(base.fine && expanded.fine);
                checkSameWalls(*expanded.fine, *base.fine, 1e-12);
                const auto shift = expanded.fine->origin - base.fine->origin;
                EXPECT_LT(shift.dot(shift), 1e-24);
            }
            else
            {
                ASSERT_EQ(expanded.wallCuts.size(), base.wallCuts.size());
                for (std::size_t i = 0; i < base.wallCuts.size(); ++i)
                {
                    const auto delta =
                        cutPosition(expanded, expanded.wallCuts[i]) - cutPosition(base, base.wallCuts[i]);
                    ASSERT_LT(delta.dot(delta), 1e-24);
                }
            }
        }
    }
    s.tunnel = {8, 0};
    EXPECT_THROW(prepare(s), std::invalid_argument);
    s.tunnel = {12, 8};
    EXPECT_THROW(prepare(s), std::invalid_argument);
}

TEST(Validation, KeepsMeasurementsSeparateFromCorrelationAndChecksBothErrorSigns)
{
    const auto cases = sphereCases();
    ASSERT_EQ(cases.size(), 10);
    for (const auto& test : cases)
    {
        if (test.measured)
        {
            EXPECT_TRUE((test.reynolds == 50.6 && test.referenceCd == 1.58) ||
                        (test.reynolds == 101 && test.referenceCd == 1.08) ||
                        (test.reynolds == 163 && test.referenceCd == 0.879));
        }
        else
        {
            EXPECT_EQ(test.reynolds, 100);
            EXPECT_NEAR(test.referenceCd, 1.0917310911, 1e-10);
        }
    }
    SphereComparison row{.benchmark = {100, 1.0, false}};
    for (double sign : {-1.0, 1.0})
    {
        row.cd = 1 + sign * 0.10;
        EXPECT_TRUE(row.withinBand());
        EXPECT_NEAR(row.relativeError(), sign * 0.10, 1e-14);
        row.cd = 1 + sign * 0.101;
        EXPECT_FALSE(row.withinBand());
    }
}

TEST(Validation, ComparesMeasuredSphereAtMatchedReAndDuration)
{
    const auto standard = validateSphere(1);
    const auto wider = validateSphere(8);
    ASSERT_TRUE(standard && wider);
    for (const auto* row : {&*standard, &*wider})
    {
        EXPECT_TRUE(row->benchmark.measured);
        EXPECT_EQ(row->benchmark.reynolds, 101);
        EXPECT_NEAR(row->speed * row->diameter / kinematicViscosity, 101, 1e-10);
        EXPECT_EQ(row->steps, row->convergence.stepLimit);
        EXPECT_NEAR(row->time * row->speed / row->diameter, 24, 0.1);
        EXPECT_TRUE(row->convergence.steady());
        EXPECT_NEAR(row->relativeError(), (row->cd - 1.08) / 1.08, 1e-12);
    }
    EXPECT_EQ(standard->steps, wider->steps);
    EXPECT_NEAR(standard->cd, 1.08, 0.25 * 1.08);
    EXPECT_LT(std::abs(wider->relativeError()), std::abs(standard->relativeError()));
}

TEST(Validation, RejectsInvalidCaseAndStopsWithoutReportingPartialValues)
{
    EXPECT_THROW(static_cast<void>(validateSphere(sphereCases().size())), std::invalid_argument);
    std::stop_source stop;
    int last = 0;
    const auto result = validateSphere(0, stop.get_token(), [&](int percent) {
        last = percent;
        stop.request_stop();
    });
    EXPECT_EQ(last, 1);
    EXPECT_FALSE(result);
    EXPECT_FALSE(validateSphere(0, stop.get_token()));
}

TEST(Solver, RejectsInconsistentGridAndWallsAtBoundary)
{
    auto d = prepare({});
    const auto origin = d.origin;
    d.origin.x = std::numeric_limits<double>::quiet_NaN();
    EXPECT_THROW(solve(d, 12), std::invalid_argument);
    d.origin = origin;
    const int width = d.ny;
    d.ny = d.nz = std::numeric_limits<int>::max();
    EXPECT_THROW(d.validate(), std::invalid_argument);
    d.ny = d.nz = width;
    d.solid[0] = 1;
    EXPECT_THROW(solve(d, 12), std::invalid_argument);
    d.solid[0] = 0;
    d.solid.pop_back();
    EXPECT_THROW(solve(d, 12), std::invalid_argument);
}

TEST(Solver, CancellationDoesNotPublishPartialResult)
{
    const auto d = prepare({});
    std::stop_source stop;
    const auto result = solve(d, 5, stop.get_token(), [&](int, auto*) { stop.request_stop(); });
    EXPECT_TRUE(stop.stop_requested());
    EXPECT_TRUE(result.velocity.empty());
    EXPECT_TRUE(result.pressure.empty());
    EXPECT_THROW(static_cast<void>(result.pressureRange(d)), std::invalid_argument);
    EXPECT_TRUE(result.forceHistory.empty());
    EXPECT_FALSE(result.viscosityRounding);
    EXPECT_FALSE(result.convergence);
    EXPECT_FALSE(result.liftCoefficient);
    EXPECT_FALSE(result.sideCoefficient);
    EXPECT_FALSE(result.liftToDrag);
    EXPECT_FALSE(result.pressureCoefficient(0).has_value());
}

TEST(Solver, ForceHistoryCoversStartupAndReproducesReportedLoads)
{
    Settings s;
    s.shape = Shape::Box;
    s.azimuth = 25;
    s.elevation = 15;
    s.resolution = 6;
    for (bool refine : {false, true})
    {
        SCOPED_TRACE(refine);
        s.refine = refine;
        const auto d = prepare(s);
        const auto r = solve(d, s.speed);
        const int ratio = refine ? 2 : 1;
        const int count = ratio * r.steps;
        const int averaged = ratio * 2 * (r.steps / 6);
        const double dt = d.length * 0.055f / (s.speed * ratio * s.resolution);
        ASSERT_GT(averaged, 0);
        ASSERT_EQ(r.forceHistory.size(), count);
        Vec3 sum;
        double halves[2]{};
        double squaredDeviation = 0;
        bool startupDrag = false;
        bool distinctSubsteps = false;
        for (int i = 0; i < count; ++i)
        {
            const auto& sample = r.forceHistory[i];
            ASSERT_NEAR(sample.time, (i + 1) * dt, 1e-12);
            ASSERT_EQ(sample.inAverage, i >= count - averaged);
            ASSERT_TRUE(std::isfinite(sample.drag) && std::isfinite(sample.sideForce) &&
                        std::isfinite(sample.lift));
            if (refine && i % 2 && sample.drag != r.forceHistory[i - 1].drag)
            {
                distinctSubsteps = true;
            }
            if (sample.inAverage)
            {
                sum = sum + Vec3{sample.drag, sample.sideForce, sample.lift};
                halves[i >= count - averaged / 2] += sample.drag;
                const double deviation = sample.drag - r.drag;
                squaredDeviation += deviation * deviation;
            }
            else if (i < count / 6 && std::abs(sample.drag) > 1e-6)
            {
                startupDrag = true;
            }
        }
        EXPECT_TRUE(startupDrag);
        EXPECT_TRUE(!refine || distinctSubsteps);
        EXPECT_NEAR(sum.x / averaged, r.drag, 1e-10);
        EXPECT_NEAR(sum.y / averaged, r.sideForce, 1e-10);
        EXPECT_NEAR(sum.z / averaged, r.lift, 1e-10);
        EXPECT_NEAR(std::sqrt(squaredDeviation / averaged), r.fluctuation, 1e-10);
        const auto drift = r.dragDrift();
        ASSERT_TRUE(drift);
        EXPECT_NEAR(drift->firstMean, halves[0] / (averaged / 2), 1e-10);
        EXPECT_NEAR(drift->secondMean, halves[1] / (averaged / 2), 1e-10);
    }
}

TEST(Solver, TimeChecksDistinguishStableStatisticsFromSteadyFlow)
{
    TimeConvergence check{100, 600, 0.01, 0.01, 0.01, 0.001, 0.01};
    EXPECT_TRUE(check.steady());
    check.meanChange = 0.011;
    EXPECT_FALSE(check.forceStatisticsStable());
    EXPECT_FALSE(check.steady());
    check.meanChange = 0;
    check.deviationChange = 0.011;
    EXPECT_FALSE(check.forceStatisticsStable());
    check.deviationChange = 0;
    check.peakDeviation = 0.011;
    EXPECT_TRUE(check.forceStatisticsStable());
    EXPECT_FALSE(check.steady());
    check.peakDeviation = 0;
    check.velocityChange = 0.0011;
    EXPECT_FALSE(check.steady());
    check.velocityChange = 0;
    check.fluxImbalance = 0.011;
    EXPECT_FALSE(check.steady());
}

namespace
{
// Reconstruct both comparisons from three completed runs, using only physical fields and sample times.
void checkWindowFields(const Domain& d, double speed, const Result& a, const Result& b, const Result& c)
{
    ASSERT_TRUE(c.convergence);
    ASSERT_EQ(c.steps - b.steps, c.convergence->windowSteps);
    ASSERT_EQ(b.steps - a.steps, c.convergence->windowSteps);
    for (const auto* r : {&a, &b, &c})
    {
        ASSERT_EQ(r->velocity.size(), d.nodeCount());
        ASSERT_EQ(r->pressure.size(), d.nodeCount());
        ASSERT_FALSE(r->forceHistory.empty());
    }

    double ab = 0, bc = 0, volume = 0;
    for (std::size_t i = 0; i < d.nodeCount(); ++i)
    {
        const bool fine = i >= d.solid.size();
        const Grid& grid = fine ? static_cast<const Grid&>(*d.fine) : d;
        const int node = static_cast<int>(fine ? i - d.solid.size() : i);
        const int x = node % grid.nx, y = node / grid.nx % grid.ny, z = node / (grid.nx * grid.ny);
        const bool ghost =
            fine && (x == 0 || y == 0 || z == 0 || x == grid.nx - 1 || y == grid.ny - 1 || z == grid.nz - 1);
        if (grid.solid[node] || ghost || (!fine && d.fine && d.fine->covers(x, y, z)))
        {
            continue;
        }
        const auto first = b.velocity[i] - a.velocity[i];
        const auto second = c.velocity[i] - b.velocity[i];
        const double weight = fine ? 1 : 8;
        ab += weight * first.dot(first);
        bc += weight * second.dot(second);
        volume += weight;
    }
    EXPECT_NEAR(c.convergence->velocityChange, std::sqrt(std::max(ab, bc) / volume) / speed, 1e-7);

    const double dx = d.length / (d.fine ? d.fine->resolution : d.resolution);
    const double unit = dx / c.forceHistory.front().time;
    const auto mismatch = [&](const Result& r) {
        const auto flux = [&](std::size_t i) {
            const double density = airDensity + 3 * r.pressure[i] / (unit * unit);
            return density * r.velocity[i].x;
        };
        double in = 0, out = 0;
        for (std::size_t i = 0; i < d.solid.size(); i += d.nx)
        {
            in += flux(i);
            out += flux(i + d.nx - 1);
        }
        return std::abs(1 - out / in);
    };
    EXPECT_NEAR(c.convergence->fluxImbalance, std::max(mismatch(b), mismatch(c)), 1e-10);
}
} // namespace

TEST(Solver, AdaptiveRunPreservesStartupAndMovesTheAveragingWindow)
{
    Settings s;
    s.shape = Shape::Box;
    s.azimuth = 25;
    s.elevation = 15;
    s.resolution = 6;
    for (bool refine : {false, true})
    {
        SCOPED_TRACE(refine);
        s.refine = refine;
        const auto d = prepare(s);
        const auto fixed = solve(d, s.speed);
        ASSERT_TRUE(fixed.convergence);
        ASSERT_FALSE(fixed.convergence->steady());
        const int window = fixed.steps / 6;
        EXPECT_EQ(fixed.convergence->windowSteps, window);
        EXPECT_EQ(fixed.convergence->stepLimit, fixed.steps);
        const auto r = solve(d, s.speed, {}, {}, 1);
        ASSERT_TRUE(r.convergence);
        EXPECT_FALSE(r.convergence->steady());
        EXPECT_EQ(r.convergence->stepLimit, fixed.steps + window);
        EXPECT_EQ(r.steps, fixed.steps + window);
        const int ratio = refine ? 2 : 1;
        const int count = ratio * window;
        ASSERT_EQ(r.forceHistory.size(), ratio * r.steps);
        for (std::size_t i = 0; i < fixed.forceHistory.size(); ++i)
        {
            EXPECT_DOUBLE_EQ(r.forceHistory[i].time, fixed.forceHistory[i].time);
            EXPECT_DOUBLE_EQ(r.forceHistory[i].drag, fixed.forceHistory[i].drag);
        }

        // Recompute the means and population deviations in newtons from the exported samples.
        double shift = 0, deviationShift = 0, peak = 0;
        for (auto component : {&ForceSample::drag, &ForceSample::sideForce, &ForceSample::lift})
        {
            double previousMean = 0, previousSigma = 0;
            for (int w = 3; w >= 1; --w)
            {
                const auto first = r.forceHistory.size() - w * count;
                double sum = 0, squares = 0;
                for (int i = 0; i < count; ++i)
                {
                    const auto& sample = r.forceHistory[first + i];
                    EXPECT_EQ(sample.inAverage, w <= 2);
                    const double force = sample.*component;
                    sum += force;
                    squares += force * force;
                }
                const double mean = sum / count;
                const double sigma = std::sqrt(std::max(0.0, squares / count - mean * mean));
                peak = std::max(peak, sigma);
                if (w != 3)
                {
                    shift = std::max(shift, std::abs(mean - previousMean));
                    deviationShift = std::max(deviationShift, std::abs(sigma - previousSigma));
                }
                if (w == 1 && component == &ForceSample::drag)
                {
                    EXPECT_NEAR(r.drag, (mean + previousMean) / 2, 1e-10);
                }
                previousMean = mean;
                previousSigma = sigma;
            }
        }
        const double scale = r.dynamicPressure * d.area;
        EXPECT_NEAR(r.convergence->meanChange, shift / scale, 1e-10);
        EXPECT_NEAR(r.convergence->deviationChange, deviationShift / scale, 1e-10);
        EXPECT_NEAR(r.convergence->peakDeviation, peak / scale, 1e-10);
        checkWindowFields(d, s.speed, fixed, r, solve(d, s.speed, {}, {}, 2));
    }
}

TEST(Solver, LaminarSphereStopsBetweenTheNominalRunAndTheStepLimit)
{
    Settings s;
    s.size.x = 0.015;
    s.resolution = 6;
    const auto r = solve(prepare(s), 0.1, {}, {}, 18);
    ASSERT_TRUE(r.convergence);
    const auto& check = *r.convergence;
    EXPECT_TRUE(check.steady());
    const int nominal = check.stepLimit - 18 * check.windowSteps;
    EXPECT_GT(r.steps, nominal);
    EXPECT_LT(r.steps, check.stepLimit);
    EXPECT_EQ((r.steps - nominal) % check.windowSteps, 0);
    const auto full = solve(prepare(s), 0.1, {}, {}, 18, StopRule::AtLimit);
    EXPECT_EQ(full.steps, check.stepLimit);
    ASSERT_TRUE(full.convergence);
    EXPECT_TRUE(full.convergence->steady());
}

TEST(Solver, CanCancelDuringAnExtension)
{
    Settings s;
    s.resolution = 6;
    s.refine = true;
    const auto d = prepare(s);
    EXPECT_THROW(solve(d, s.speed, {}, {}, -1), std::invalid_argument);
    EXPECT_THROW(solve(d, s.speed, {}, {}, 19), std::invalid_argument);
    std::stop_source stop;
    int previous = 0;
    const auto progress = [&](int percent, const auto*) {
        EXPECT_GT(percent, previous);
        EXPECT_LT(percent, 100);
        previous = percent;
        if (percent == 90) // One extra window puts the nominal endpoint just below 86%.
        {
            stop.request_stop();
        }
    };
    const auto r = solve(d, s.speed, stop.get_token(), progress, 1);
    EXPECT_EQ(previous, 90);
    EXPECT_EQ(r.steps, 0);
    EXPECT_TRUE(r.forceHistory.empty());
    EXPECT_TRUE(r.velocity.empty());
    EXPECT_TRUE(r.pressure.empty());
    EXPECT_FALSE(r.convergence);
}

TEST(Solver, UniformFlowHasNoDragOrVorticity)
{
    Settings s;
    s.resolution = 6;
    auto d = prepare(s);
    std::fill(d.solid.begin(), d.solid.end(), 0);
    const auto result = solve(d, 10, {}, {}, 6);
    ASSERT_TRUE(result.convergence);
    EXPECT_TRUE(result.convergence->steady());
    EXPECT_EQ(result.steps, 655);
    EXPECT_LT(result.convergence->fluxImbalance, 0.0001);
    EXPECT_DOUBLE_EQ(result.drag, 0);
    EXPECT_DOUBLE_EQ(result.lift, 0);
    EXPECT_DOUBLE_EQ(result.sideForce, 0);
    EXPECT_EQ(result.liftCoefficient, 0.0);
    EXPECT_EQ(result.sideCoefficient, 0.0);
    EXPECT_FALSE(result.liftToDrag);
    ASSERT_EQ(result.pressure.size(), d.solid.size());
    const auto [low, high] = std::minmax_element(result.pressure.begin(), result.pressure.end());
    EXPECT_NEAR(*low, 0, 0.1);
    EXPECT_NEAR(*high, 0, 0.1);
    const auto cp = result.pressureCoefficient(*high);
    ASSERT_TRUE(cp.has_value());
    EXPECT_NEAR(*cp, 0, 0.002);
    const auto center = result.velocity[d.index(18, 12, 12)];
    EXPECT_NEAR(center.x, 10, 0.005);
    EXPECT_NEAR(center.y, 0, 0.001);
    EXPECT_NEAR(center.z, 0, 0.001);
    const auto lines = trace(d, result.velocity, 10);
    ASSERT_FALSE(lines.empty());
    EXPECT_NEAR(lines.front().back().vorticity, 0, 0.001);
}

TEST(Solver, EmptyTunnelStaysSteadyBeyondTheFirstCheckpoint)
{
    Settings s;
    s.resolution = 6;
    for (bool refine : {false, true})
    {
        SCOPED_TRACE(refine);
        s.refine = refine;
        auto d = prepare(s);
        fixtures::removeBody(d);

        // Early stopping would miss late growth between the fine block and the outlet.
        const auto r = solve(d, s.speed, {}, {}, 18, StopRule::AtLimit);
        ASSERT_TRUE(r.convergence);
        EXPECT_EQ(r.steps, r.convergence->stepLimit);
        EXPECT_TRUE(r.convergence->steady());
        // Bound absolute errors too. A stationary but distorted free stream can pass the time checks.
        for (const auto& v : r.velocity)
        {
            const auto error = v - Vec3{s.speed, 0, 0};
            ASSERT_LT(error.dot(error), 0.005 * 0.005);
        }
    }
}

TEST(Solver, DragOscillationWarningSeparatesAlternationFromDrift)
{
    EXPECT_FALSE(Result{}.dragOscillationWarning());
    const auto warns = [](std::array<double, 8> drag) {
        Result r;
        r.drag = std::accumulate(drag.begin(), drag.end(), 0.0) / drag.size();
        r.forceHistory.push_back({0, 1000, 0, 0, false}); // Ignore the startup transient.
        double variance = 0;
        for (double value : drag)
        {
            r.forceHistory.push_back({double(r.forceHistory.size()), value, 0, 0, true});
            variance += (value - r.drag) * (value - r.drag);
        }
        r.fluctuation = std::sqrt(variance / drag.size());
        return r.dragOscillationWarning();
    };
    EXPECT_TRUE(warns({8, 12, 8, 12, 12, 8, 12, 8}));  // Phase reversal cancels the parity means.
    EXPECT_TRUE(warns({5, 10, 7, 12, 9, 14, 11, 16})); // Alternation on a rising baseline.
    EXPECT_FALSE(warns({3, 5, 7, 9, 11, 13, 15, 17}));
    EXPECT_FALSE(warns({99, 101, 99, 101, 99, 101, 99, 101}));
}

TEST(Solver, DragDriftSeparatesMeanShiftFromNoiseAndStartup)
{
    const auto measure = [](std::initializer_list<double> values) {
        Result r;
        r.forceHistory.push_back({0, 1000, 0, 0, false});
        r.drag = std::accumulate(values.begin(), values.end(), 0.0) / values.size();
        double variance = 0;
        for (double value : values)
        {
            r.forceHistory.push_back({double(r.forceHistory.size()), value, 0, 0, true});
            variance += (value - r.drag) * (value - r.drag);
        }
        r.fluctuation = std::sqrt(variance / values.size());
        return r.dragDrift();
    };
    EXPECT_FALSE(measure({1, 2, 3}));
    const auto rising = measure({3, 5, 7, 9, 11, 13, 15, 17});
    ASSERT_TRUE(rising);
    EXPECT_DOUBLE_EQ(rising->firstMean, 6);
    EXPECT_DOUBLE_EQ(rising->secondMean, 14);
    EXPECT_TRUE(rising->warning);
    EXPECT_TRUE(measure({11, 11, 10, 9, 9}).value().warning);
    EXPECT_TRUE(measure({-1, -1, 1, 1}).value().warning);
    EXPECT_FALSE(measure({0, 0, 0, 0}).value().warning);
    EXPECT_FALSE(measure({39, 39, 41, 41}).value().warning);
    EXPECT_FALSE(measure({1, 19, 1, 19, 2, 20, 2, 20}).value().warning);
}

TEST(Refinement, PreservesFreeStreamAndHandlesCancellation)
{
    Settings s;
    s.resolution = 6;
    s.refine = true;
    auto d = prepare(s);
    const auto still = solve(d, 0);
    EXPECT_FALSE(still.viscosityRounding);
    EXPECT_FALSE(still.convergence);
    EXPECT_EQ(still.velocity.size(), d.nodeCount());
    EXPECT_EQ(still.pressure.size(), d.nodeCount());
    EXPECT_TRUE(trace(d, still.velocity, 0, still.pressure).empty());
    std::stop_source stop;
    const auto cancelled = solve(d, s.speed, stop.get_token(), [&](int, const auto* preview) {
        if (preview)
        {
            EXPECT_EQ(preview->size(), d.nodeCount());
            EXPECT_FALSE(trace(d, *preview, s.speed).empty());
            stop.request_stop();
        }
    });
    ASSERT_TRUE(stop.stop_requested());
    EXPECT_TRUE(cancelled.velocity.empty());
    EXPECT_TRUE(cancelled.pressure.empty());
    EXPECT_TRUE(cancelled.forceHistory.empty());
    EXPECT_FALSE(cancelled.viscosityRounding);
    EXPECT_FALSE(cancelled.convergence);

    std::ranges::fill(d.solid, 0);
    std::ranges::fill(d.fine->solid, 0);
    const auto result = solve(d, s.speed, {}, {}, 6);
    ASSERT_TRUE(result.convergence);
    EXPECT_TRUE(result.convergence->steady());
    EXPECT_EQ(result.steps, 655);
    EXPECT_LT(result.convergence->velocityChange, 0.0001);
    EXPECT_EQ(result.drag, 0);
    ASSERT_EQ(result.velocity.size(), d.nodeCount());
    ASSERT_EQ(result.pressure.size(), d.nodeCount());
    for (std::size_t i = 0; i < d.nodeCount(); ++i)
    {
        ASSERT_NEAR(result.pressure[i], 0, 0.1);
        const auto error = result.velocity[i] - Vec3{s.speed, 0, 0};
        ASSERT_LT(error.dot(error), 0.005 * 0.005);
    }
}

TEST(Refinement, SphereForceUsesFineStepAndWakeReachesCoarseGrid)
{
    Settings s;
    s.resolution = 6;
    const auto coarse = solve(prepare(s), s.speed);
    s.refine = true;
    const auto d = prepare(s);
    const auto local = solve(d, s.speed);
    s.refine = false;
    s.resolution *= 2;
    const auto full = solve(prepare(s), s.speed);
    EXPECT_EQ(local.steps, coarse.steps);
    EXPECT_EQ(local.reynolds, full.reynolds);
    // Both runs start at rest. Before information from the interface reaches the
    // wall, every fine impulse must match the uniform grid, including during spin-up.
    ASSERT_GE(local.forceHistory.size(), 4u);
    ASSERT_GE(full.forceHistory.size(), 4u);
    for (std::size_t i = 0; i < 4; ++i)
    {
        SCOPED_TRACE(i);
        EXPECT_DOUBLE_EQ(local.forceHistory[i].time, full.forceHistory[i].time);
        EXPECT_NEAR(local.forceHistory[i].drag, full.forceHistory[i].drag, 1e-8);
    }
    EXPECT_DOUBLE_EQ(local.lift, 0);
    EXPECT_DOUBLE_EQ(local.sideForce, 0);
    EXPECT_NEAR(local.drag, full.drag, 0.12 * full.drag);
    EXPECT_LT(std::abs(local.coefficient - full.coefficient),
              std::abs(coarse.coefficient - full.coefficient));
    const auto& f = *d.fine;
    const int wake = d.index(f.x0 + f.width() + 1, d.ny / 2, d.nz / 2);
    EXPECT_LT(local.velocity[wake].x, 0.95 * s.speed);
    EXPECT_FALSE(trace(d, local.velocity, s.speed, local.pressure).empty());
}

TEST(Refinement, BoxDragDoesNotAlternateBetweenFineSteps)
{
    Settings s;
    s.shape = Shape::Box;
    s.size = {1, 0.5, 0.4};
    s.speed = 12;
    s.resolution = 10;
    s.refine = true;
    const auto r = solve(prepare(s), s.speed);
    ASSERT_GT(r.drag, 0);
    ASSERT_EQ(r.forceHistory.size(), 2u * r.steps);
    double squaredJump = 0;
    int pairs = 0;
    for (std::size_t i = 0; i < r.forceHistory.size(); i += 2)
    {
        const auto& a = r.forceHistory[i];
        const auto& b = r.forceHistory[i + 1];
        ASSERT_EQ(a.inAverage, b.inAverage);
        if (a.inAverage)
        {
            const double jump = b.drag - a.drag;
            squaredJump += jump * jump;
            ++pairs;
        }
    }
    // A signed mean can miss alternating forces that reverse phase within the window.
    ASSERT_GT(pairs, 0);
    EXPECT_LT(std::sqrt(squaredJump / pairs), 0.1 * r.drag);
    EXPECT_LT(r.fluctuation, 0.05 * r.drag);
    EXPECT_FALSE(r.dragOscillationWarning());
}

TEST(Refinement, StreamlinesUseLocalValuesAndCannotCrossFineWalls)
{
    Settings s;
    s.refine = true;
    auto d = prepare(s);
    std::ranges::fill(d.solid, 0);
    std::vector<Vec3> velocity(d.nodeCount(), Vec3{1, 0, 0});
    std::vector<double> pressure(d.nodeCount(), -3);
    std::fill(pressure.begin() + d.solid.size(), pressure.end(), 7);
    std::fill(velocity.begin() + d.solid.size(), velocity.end(), Vec3{2, 0, 0});
    const auto lines = trace(d, velocity, 1, pressure);
    const auto axis = std::find_if(lines.begin(), lines.end(), [](const auto& line) {
        return line.front().point.y == 0 && line.front().point.z == 0;
    });
    ASSERT_NE(axis, lines.end());
    EXPECT_NEAR(axis->front().pressure, -3, 1e-10);
    ASSERT_GT(axis->size(), 2);
    const auto& last = axis->back();
    const auto& before = (*axis)[axis->size() - 2];
    EXPECT_NEAR(last.pressure, 7, 1e-10);
    EXPECT_NEAR(last.point.x, -0.5, 1.0 / d.fine->resolution);
    EXPECT_NEAR(last.point.x - before.point.x, 0.32 / d.fine->resolution, 1e-10);
    EXPECT_NEAR(last.travelTime - before.travelTime, (last.point.x - before.point.x) / 2, 1e-10);
    pressure.resize(d.solid.size());
    EXPECT_THROW(trace(d, velocity, 1, pressure), std::invalid_argument);
    velocity.resize(d.solid.size());
    EXPECT_THROW(trace(d, velocity, 1), std::invalid_argument);
}

TEST(Comparison, FixedAreaAndSignedChangesPreserveMissingAndSmallValues)
{
    RunSnapshot a{}, b{};
    a.result.area = 0.25;
    b.result.area = 0.5;
    a.result.forces = {22.05, -11.025, 0.0001};
    b.result.forces = {44.1, -5.5125, 0};
    a.result.coefficients = {1, -0.5, 0.0001 / 22.05};
    b.result.coefficients = {1, -0.125, 0};
    a.result.liftToDrag = -0.5;
    b.result.liftToDrag = -0.125;
    b.settings.shape = Shape::Box;
    const auto report = compareRuns(a, b, 0.25);
    const auto& m = report.main.metrics;
    EXPECT_EQ(m[0].delta, 22.05);
    EXPECT_EQ(m[0].relative, 1);
    EXPECT_EQ(m[1].relative, 0.5);
    EXPECT_EQ(m[2].delta, -0.0001);
    EXPECT_FALSE(m[2].relative);
    EXPECT_EQ(m[3].a, 1);
    EXPECT_EQ(m[3].b, 2);
    EXPECT_EQ(m[4].delta, 0.25);
    EXPECT_EQ(m[5].b, 0);
    EXPECT_FALSE(m[5].relative);
    EXPECT_EQ(m[6].relative, 0.75);
    a.result.liftToDrag.reset();
    b.result.liftToDrag = 0;
    const auto missing = compareRuns(a, b, 0.5).main.metrics[6];
    EXPECT_FALSE(missing.a);
    EXPECT_EQ(missing.b, 0);
    EXPECT_FALSE(missing.delta);
    EXPECT_FALSE(missing.relative);
    for (double area :
         {0., -1., std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN()})
    {
        EXPECT_THROW(static_cast<void>(compareRuns(a, b, area)), std::invalid_argument);
    }
}

TEST(Comparison, DifferentConditionsKeepValuesButSuppressDeltas)
{
    RunSnapshot a{};
    a.result.forces[0] = 88.2;
    const auto check = [&](Settings settings) {
        auto b = a;
        b.settings = settings;
        const auto report = compareRuns(a, b, 1);
        for (const auto& metric : report.main.metrics)
        {
            EXPECT_FALSE(metric.delta);
            EXPECT_FALSE(metric.relative);
        }
        EXPECT_EQ(report.main.metrics[0].b, 88.2);
        return report;
    };
    EXPECT_TRUE(check({.speed = 6}).speedMismatch);
    EXPECT_EQ(check({.speed = 6}).main.metrics[3].b, 4);
    EXPECT_TRUE(check({.azimuth = 5}).directionMismatch);
    EXPECT_TRUE(check({.elevation = -5}).directionMismatch);
    EXPECT_TRUE(check({.resolution = 14}).gridMismatch);
    EXPECT_TRUE(check({.refine = true}).gridMismatch);
    EXPECT_TRUE(check({.tunnel = {12, 4}}).gridMismatch);
    EXPECT_TRUE(check({.maxExtraWindows = 6}).durationMismatch);
}

TEST(Comparison, AlignsPublishedSweepPointsByDirectionAndRescalesBothSeries)
{
    RunSnapshot a{}, b{};
    a.axis = b.axis = SweepAxis::Elevation;
    b.settings.elevation = 10;
    a.result.forces = {22.05, 0, 0};
    b.result.forces = {44.1, 0, 0};
    for (double angle : {-10., -5., 0., 5., 10.})
    {
        a.points.push_back({0, angle, a.result, {7, 0, 0}});
    }
    for (double angle : {-10., 0., 10.})
    {
        b.points.push_back({0, angle, b.result, {8, 0, 0}});
    }
    const auto result = compareRuns(a, b, 0.25);
    EXPECT_TRUE(result.directionMismatch);
    ASSERT_EQ(result.points.size(), 3);
    EXPECT_EQ(result.points[1].a.elevation, 0);
    EXPECT_EQ(result.points[2].b.elevation, 10);
    EXPECT_EQ(result.points[1].a.coefficients[0], 1);
    EXPECT_EQ(result.points[1].b.coefficients[0], 2);
    EXPECT_EQ(result.points[1].metrics[3].delta, 1);
    b.points.resize(1);
    EXPECT_EQ(compareRuns(a, b, 0.25).points.size(), 1);
    b.points[0].azimuth = 1;
    EXPECT_TRUE(compareRuns(a, b, 0.25).points.empty());
    b.points[0].azimuth = 0;
    b.axis = SweepAxis::Azimuth;
    EXPECT_TRUE(compareRuns(a, b, 0.25).points.empty());
    b.axis = a.axis;
    b.settings.refine = true;
    EXPECT_TRUE(compareRuns(a, b, 0.25).points.empty());
}

TEST(AngleStudy, RequiresReachableEndpointsAndPositiveFixedArea)
{
    AngleSweep sweep{SweepAxis::Elevation, -10, 20, 2, 0.125};
    EXPECT_EQ(sweep.count(), 16);
    sweep.step = 4;
    EXPECT_EQ(sweep.count(), 0);
    sweep = {SweepAxis::Azimuth, -180, 180, 1, 0.125};
    EXPECT_EQ(sweep.count(), 361);
    sweep.axis = SweepAxis::Elevation;
    EXPECT_EQ(sweep.count(), 0);
    sweep = {SweepAxis::Elevation, -90, 90, 180, 0.125};
    EXPECT_EQ(sweep.count(), 2);
    for (const int step : {0, -1, 181, std::numeric_limits<int>::max()})
    {
        sweep.step = step;
        EXPECT_EQ(sweep.count(), 0);
    }
    sweep.step = 1;
    for (const double area :
         {0., -1., std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity()})
    {
        sweep.referenceArea = area;
        EXPECT_EQ(sweep.count(), 0);
    }
    sweep = {SweepAxis::Azimuth, std::numeric_limits<int>::min(), std::numeric_limits<int>::max(), 1, 1};
    EXPECT_EQ(sweep.count(), 0);
    sweep = {static_cast<SweepAxis>(-1), -5, 5, 1, 1};
    EXPECT_EQ(sweep.count(), 0);
}

TEST(AngleStudy, ReusesOriginalAndNormalizesMirroredLoadsOnOneArea)
{
    Settings s{.shape = Shape::Box, .size = {1, 0.5, 0.5}, .resolution = 8};
    for (const auto axis : {SweepAxis::Elevation, SweepAxis::Azimuth})
    {
        const bool tilt = axis == SweepAxis::Elevation;
        SCOPED_TRACE(tilt ? "elevation" : "azimuth");
        s.elevation = tilt ? -25 : 0;
        s.azimuth = tilt ? 0 : -25;
        s.refine = !tilt;
        const auto d = prepare(s);
        const auto r = solve(d, s.speed);
        const GridStudyInput input(s, d, r);
        const AngleSweep sweep{axis, -25, 25, 25, 0.5};
        const auto negative = sweep.run(input, 0, {}, [](int) { ADD_FAILURE() << "Recomputed original"; });
        ASSERT_TRUE(negative);
        EXPECT_EQ(negative->grid.forces, (std::array{r.drag, r.lift, r.sideForce}));
        EXPECT_EQ(negative->grid.liftToDrag, r.liftToDrag);
        EXPECT_EQ(negative->grid.stable, r.convergence->forceStatisticsStable());
        EXPECT_EQ(negative->grid.steady, r.convergence->steady());
        const auto straight = sweep.run(input, 1);
        const auto positive = sweep.run(input, 2);
        ASSERT_TRUE(straight && positive);
        EXPECT_DOUBLE_EQ(straight->grid.area, 0.25);
        EXPECT_GT(positive->grid.area, straight->grid.area);
        EXPECT_EQ(positive->azimuth, tilt ? 0 : 25);
        EXPECT_EQ(positive->elevation, tilt ? 25 : 0);
        const double tolerance = 0.005 * r.drag;
        EXPECT_NEAR(positive->grid.forces[0], r.drag, tolerance);
        EXPECT_NEAR(positive->grid.forces[tilt ? 1 : 2], -(tilt ? r.lift : r.sideForce), tolerance);
        for (const auto* row : {&*negative, &*straight, &*positive})
        {
            EXPECT_EQ(row->grid.wallResolution, s.refine ? 16 : 8);
            for (std::size_t i = 0; i < 3; ++i)
            {
                EXPECT_NEAR(row->coefficients[i] * 88.2 * 0.5, row->grid.forces[i], 1e-10);
            }
        }
    }
}

TEST(AngleStudy, RejectsBadIndexAndCancelsWithoutPartialPoint)
{
    Settings s{.shape = Shape::Box, .azimuth = 15, .resolution = 6, .maxExtraWindows = 1};
    const auto d = prepare(s);
    const GridStudyInput input(s, d, solve(d, s.speed, {}, {}, s.maxExtraWindows));
    const AngleSweep sweep{SweepAxis::Elevation, 0, 5, 5, d.area};
    EXPECT_THROW(static_cast<void>(sweep.run(input, -1)), std::invalid_argument);
    EXPECT_THROW(static_cast<void>(sweep.run(input, 2)), std::invalid_argument);
    std::stop_source stop;
    EXPECT_FALSE(sweep.run(input, 1, stop.get_token(), [&](int percent) {
        if (percent == 5)
        {
            stop.request_stop();
        }
    }));
    EXPECT_TRUE(stop.stop_requested());
    EXPECT_FALSE(sweep.run(input, 0, stop.get_token()));
    auto overflow = sweep;
    overflow.referenceArea = std::numeric_limits<double>::max();
    EXPECT_THROW(static_cast<void>(overflow.run(input, 1, stop.get_token())), std::invalid_argument);
    const auto resumed = sweep.run(input, 1);
    ASSERT_TRUE(resumed);
    EXPECT_EQ(resumed->azimuth, 15);
    EXPECT_EQ(resumed->elevation, 5);
    const int nominal = static_cast<int>(std::ceil(6.0 * s.resolution / 0.055));
    EXPECT_EQ(resumed->grid.steps, nominal + nominal / 6);
}

TEST(GridStudy, ComparesAdjacentLoadsAndUsesAbsoluteBandsNearZero)
{
    std::array<GridSample, 3> samples{};
    for (int i = 0; i < 3; ++i)
    {
        samples[i].resolution = samples[i].wallResolution = 10 + 4 * i;
        samples[i].area = 1;
    }
    samples[0].coefficients = {1.1, 0.01, -0.8};
    samples[1].coefficients = {1, 0, -1};
    samples[2].coefficients = {1.02, -0.001, -1.05};
    samples[1].forces = {20, 0, -20};
    samples[2].forces = {20.4, -0.02, -21};
    const auto study = compareGrids(samples);
    ASSERT_TRUE(study.changes[0][0].relative);
    EXPECT_NEAR(*study.changes[0][0].relative, 0.1 / 1.1, 1e-12);
    EXPECT_EQ(study.changes[0][0].sensitivity, GridSensitivity::High);
    const auto& changes = study.changes[1];
    EXPECT_EQ(study.sensitivity, GridSensitivity::Moderate);
    EXPECT_EQ(changes[0].sensitivity, GridSensitivity::Moderate);
    EXPECT_TRUE(study.nonMonotonic[0]);
    EXPECT_FALSE(study.nonMonotonic[1]);
    EXPECT_FALSE(study.nonMonotonic[2]);
    EXPECT_FALSE(changes[1].relative);
    EXPECT_DOUBLE_EQ(changes[1].coefficient, 0.001);
    EXPECT_DOUBLE_EQ(changes[1].force, 0.02);
    EXPECT_EQ(changes[1].sensitivity, GridSensitivity::Low);
    ASSERT_TRUE(changes[2].relative);
    EXPECT_NEAR(*changes[2].relative, 0.05, 1e-12);
    EXPECT_EQ(changes[2].sensitivity, GridSensitivity::Moderate);

    samples[2].coefficients = {1.019, 0.005, -1.01};
    EXPECT_EQ(compareGrids(samples).changes[1][1].sensitivity, GridSensitivity::Moderate);
    samples[2].coefficients[1] = -0.0051;
    EXPECT_EQ(compareGrids(samples).sensitivity, GridSensitivity::High);
    samples[2].coefficients[1] = 0;
    EXPECT_EQ(compareGrids(samples).sensitivity, GridSensitivity::Low);
    samples[2].coefficients[0] = std::numeric_limits<double>::quiet_NaN();
    EXPECT_THROW(static_cast<void>(compareGrids(samples)), std::runtime_error);
    samples[1].wallResolution *= 2;
    EXPECT_THROW(static_cast<void>(compareGrids(samples)), std::invalid_argument);
}

TEST(GridStudy, ReusesCompletedRunAndPreservesGridModeAndDuration)
{
    Settings s;
    s.shape = Shape::Box;
    s.azimuth = 25;
    s.elevation = 15;
    s.resolution = 7;
    s.maxExtraWindows = 1;
    for (bool refine : {false, true})
    {
        SCOPED_TRACE(refine);
        s.refine = refine;
        const auto d = prepare(s);
        const auto r = solve(d, s.speed, {}, {}, s.maxExtraWindows);
        const GridStudyInput input(s, d, r);
        std::vector<int> started;
        const auto study = input.run({6, 7, 8}, {}, [&](int resolution, int percent) {
            if (!percent)
            {
                started.push_back(resolution);
            }
        });
        ASSERT_TRUE(study);
        EXPECT_EQ(started, (std::vector<int>{6, 8}));
        EXPECT_EQ(study->samples[1].forces, (std::array{r.drag, r.lift, r.sideForce}));
        EXPECT_EQ(study->samples[1].coefficients,
                  (std::array{r.coefficient, *r.liftCoefficient, *r.sideCoefficient}));
        EXPECT_EQ(study->samples[1].stable, r.convergence->forceStatisticsStable());
        EXPECT_EQ(study->samples[1].steady, r.convergence->steady());
        EXPECT_DOUBLE_EQ(study->samples[1].time, r.forceHistory.back().time);
        for (int i = 0; i < 3; ++i)
        {
            const auto& row = study->samples[i];
            EXPECT_EQ(row.resolution, 6 + i);
            EXPECT_EQ(row.wallResolution, (6 + i) * (refine ? 2 : 1));
            const int nominal = static_cast<int>(std::ceil(6.0 * (6 + i) / 0.055));
            EXPECT_EQ(row.steps, nominal + nominal / 6);
            for (std::size_t j = 0; j < row.forces.size(); ++j)
            {
                EXPECT_NEAR(row.forces[j], row.coefficients[j] * r.dynamicPressure * d.area, 1e-10);
            }
        }
    }
}

TEST(GridStudy, RejectsInvalidInputAndDiscardsCancelledSeries)
{
    Settings s;
    s.resolution = 6;
    const auto d = prepare(s);
    EXPECT_THROW(GridStudyInput(s, d, solve(d, 0)), std::invalid_argument);
    const auto result = solve(d, s.speed);
    auto other = s;
    other.speed = std::numeric_limits<double>::infinity();
    EXPECT_THROW(GridStudyInput(other, d, result), std::invalid_argument);
    other.speed = s.speed;
    other.tunnel = {8, 8};
    EXPECT_THROW(GridStudyInput(other, d, result), std::invalid_argument);
    other.tunnel = {12, 4};
    EXPECT_THROW(GridStudyInput(other, d, result), std::invalid_argument);
    const GridStudyInput input(s, d, result);
    for (auto grids : {std::array{6, 6, 8}, std::array{8, 7, 6}, std::array{5, 6, 7}, std::array{6, 7, 25}})
    {
        EXPECT_THROW(static_cast<void>(input.run(grids)), std::invalid_argument);
    }
    std::stop_source stop;
    int last = 0;
    const auto report = [&](int resolution, int percent) {
        EXPECT_EQ(resolution, 7);
        last = percent;
        if (percent == 5)
        {
            stop.request_stop();
        }
    };
    EXPECT_FALSE(input.run({6, 7, 8}, stop.get_token(), report));
    EXPECT_EQ(last, 5);
    EXPECT_FALSE(input.run({6, 7, 8}, stop.get_token()));
}

TEST(GridStudy, RejectsChangedStlBetweenResolutions)
{
    const StlFile file;
    const auto write = [&](double width) {
        auto out = file.open();
        out << "solid block\n";
        writeBlock(out, {-width, -500, -300}, {width, 500, 300});
        out << "endsolid block\n";
        out.close();
    };
    write(400);
    Settings s{.shape = Shape::Stl, .stlPath = file.path, .resolution = 6};
    const auto d = prepare(s);
    const GridStudyInput input(s, d, solve(d, s.speed));
    std::stop_source stop;
    EXPECT_FALSE(input.run({6, 7, 8}, stop.get_token(), [&](int, int percent) {
        if (percent > 0) // The unchanged STL must make it through preparation.
        {
            stop.request_stop();
        }
    }));
    EXPECT_TRUE(stop.stop_requested());
    write(300); // Unchanged frontal area.
    const AngleSweep sweep{SweepAxis::Azimuth, 0, 30, 30, d.area};
    EXPECT_THROW(static_cast<void>(sweep.run(input, 1)), std::runtime_error);
    try
    {
        static_cast<void>(input.run({6, 7, 8}));
        FAIL() << "Compared different geometries";
    }
    catch (const std::runtime_error& error)
    {
        EXPECT_STREQ(error.what(), "StudyModelChanged");
    }
}

class SphereGrid : public ::testing::TestWithParam<int>
{
};

TEST_P(SphereGrid, DragWakeAndStationaryInterior)
{
    Settings s;
    const int n = GetParam();
    s.resolution = n;
    const auto d = prepare(s);
    const auto r = solve(d, s.speed);
    ASSERT_EQ(r.velocity.size(), d.solid.size());
    ASSERT_TRUE(r.viscosityRounding);
    EXPECT_FALSE(r.viscosityRounding->warning());
    ASSERT_EQ(r.pressure.size(), d.solid.size());
    EXPECT_GT(r.drag, 0);
    EXPECT_NEAR(r.lift, 0, 0.01 * r.drag);
    EXPECT_NEAR(r.sideForce, 0, 0.01 * r.drag);
    ASSERT_TRUE(r.liftToDrag);
    EXPECT_NEAR(*r.liftToDrag, 0, 0.01);
    EXPECT_LT(r.fluctuation, 0.1 * r.drag);
    EXPECT_GT(r.coefficient, 0.1);
    EXPECT_LT(r.coefficient, 3.0);
    EXPECT_NEAR(r.drag, 0.5 * airDensity * s.speed * s.speed * d.area * r.coefficient, 1e-8);
    EXPECT_NEAR(r.reynolds, 400000, 1e-6);
    // The first fluid node upstream of the sphere approaches stagnation pressure.
    const double dynamicPressure = 0.5 * airDensity * s.speed * s.speed;
    EXPECT_DOUBLE_EQ(r.dynamicPressure, 88.2);
    EXPECT_EQ(r.pressureCoefficient(dynamicPressure), 1.0);
    EXPECT_EQ(r.pressureCoefficient(-1.5 * dynamicPressure), -1.5);
    EXPECT_NEAR(r.pressure[d.index(0, 2 * n, 2 * n)], 0, 0.01);
    EXPECT_NEAR(r.pressure[d.index(5 * n / 2 - 1, 2 * n, 2 * n)], dynamicPressure, 0.5 * dynamicPressure);
    EXPECT_LT(r.pressure[d.index(38 * n / 10, 2 * n, 2 * n)], 0);
    EXPECT_LT(r.velocity[d.index(38 * n / 10, 2 * n, 2 * n)].x, 0.85 * s.speed);
    for (std::size_t i = 0; i < r.velocity.size(); ++i)
    {
        const auto v = r.velocity[i];
        ASSERT_TRUE(std::isfinite(v.dot(v)));
        ASSERT_TRUE(std::isfinite(r.pressure[i]));
        if (d.solid[i])
        {
            ASSERT_EQ(v.dot(v), 0);
            ASSERT_EQ(r.pressure[i], 0);
        }
    }
    const auto lines = trace(d, r.velocity, s.speed);
    ASSERT_GT(lines.size(), 10);
    double maxSpin = 0;
    for (const auto& line : lines)
    {
        for (const auto& sample : line)
        {
            maxSpin = std::max(maxSpin, sample.vorticity);
            ASSERT_GT(sample.point.dot(sample.point), 0.16);
        }
    }
    EXPECT_GT(maxSpin, 1);
    std::cout << "Sphere N = " << n << ", area = " << d.area << ", Cd = " << r.coefficient
              << ", F = " << r.drag << " N, RMS = " << r.fluctuation << " N, lift = " << r.lift
              << " N, side = " << r.sideForce << " N\n";
}

INSTANTIATE_TEST_SUITE_P(Resolution, SphereGrid, ::testing::Values(10, 14, 20));

TEST(Solver, BoxForcesAreInvariantUnderQuarterTurnAboutFlow)
{
    Settings s;
    s.shape = Shape::Box;
    s.size = {1, 0.5, 0.4};
    s.resolution = 10;
    const auto a = solve(prepare(s), s.speed);
    std::swap(s.size.y, s.size.z);
    const auto b = solve(prepare(s), s.speed);
    ASSERT_GT(a.drag, 0);
    const double tolerance = 1e-4 * a.drag;
    EXPECT_NEAR(a.drag, b.drag, tolerance);
    for (const auto* result : {&a, &b})
    {
        EXPECT_NEAR(result->sideForce, 0, tolerance);
        EXPECT_NEAR(result->lift, 0, tolerance);
    }
}

TEST(Solver, MirroredFlowReversesOnlyTheCorrespondingTransverseForce)
{
    Settings s;
    s.shape = Shape::Box;
    s.size = {1, 0.5, 0.5};
    s.resolution = 8;
    for (bool tilt : {false, true})
    {
        SCOPED_TRACE(tilt ? "elevation" : "azimuth");
        s.azimuth = tilt ? 0 : 25;
        s.elevation = tilt ? 25 : 0;
        const auto d = prepare(s);
        const auto positive = solve(d, s.speed);
        s.azimuth = -s.azimuth;
        s.elevation = -s.elevation;
        const auto negative = solve(prepare(s), s.speed);

        ASSERT_GT(positive.drag, 0);
        const double tolerance = 0.005 * positive.drag;
        EXPECT_NEAR(negative.drag, positive.drag, tolerance);
        EXPECT_GT(tilt ? positive.lift : positive.sideForce, tolerance);
        EXPECT_NEAR(tilt ? positive.sideForce : positive.lift, 0, tolerance);
        EXPECT_NEAR(negative.lift, tilt ? -positive.lift : positive.lift, tolerance);
        EXPECT_NEAR(negative.sideForce, tilt ? positive.sideForce : -positive.sideForce, tolerance);

        ASSERT_TRUE(positive.liftCoefficient && positive.sideCoefficient && positive.liftToDrag);
        const double referenceForce = 0.5 * airDensity * s.speed * s.speed * d.area;
        EXPECT_NEAR(*positive.liftCoefficient, positive.lift / referenceForce, 1e-10);
        EXPECT_NEAR(*positive.sideCoefficient, positive.sideForce / referenceForce, 1e-10);
        EXPECT_NEAR(*positive.liftToDrag, positive.lift / positive.drag, 1e-10);
        ASSERT_TRUE(negative.liftToDrag);
        EXPECT_NEAR(*negative.liftToDrag, negative.lift / negative.drag, 1e-10);
    }
}

TEST(Solver, EqualReynoldsNumberPreservesDragCoefficient)
{
    Settings s;
    s.shape = Shape::Cube;
    s.resolution = 8;
    s.azimuth = 35;
    s.elevation = 20;
    auto d = prepare(s);
    const auto r = solve(d, 10);
    s.size.x *= 2;
    const auto scaled = solve(prepare(s), 5);
    EXPECT_GT(r.drag, 0);
    EXPECT_NEAR(scaled.coefficient, r.coefficient, 1e-5);
    EXPECT_NEAR(scaled.drag, r.drag, 1e-5);
    ASSERT_TRUE(r.liftCoefficient && r.sideCoefficient && r.liftToDrag);
    ASSERT_TRUE(scaled.liftCoefficient && scaled.sideCoefficient && scaled.liftToDrag);
    EXPECT_NEAR(*scaled.liftCoefficient, *r.liftCoefficient, 1e-5);
    EXPECT_NEAR(*scaled.sideCoefficient, *r.sideCoefficient, 1e-5);
    EXPECT_NEAR(*scaled.liftToDrag, *r.liftToDrag, 1e-5);
    // At fixed Re and grid resolution, halving U quarters the gauge pressure in Pa.
    ASSERT_EQ(r.pressure.size(), d.solid.size());
    ASSERT_EQ(scaled.pressure.size(), r.pressure.size());
    const auto peak = std::max_element(r.pressure.begin(), r.pressure.end());
    ASSERT_GT(*peak, 0);
    const auto scaledPeak = scaled.pressure[peak - r.pressure.begin()];
    EXPECT_NEAR(scaledPeak, *peak / 4, 1e-5);
    const auto cp = r.pressureCoefficient(*peak);
    const auto scaledCp = scaled.pressureCoefficient(scaledPeak);
    ASSERT_TRUE(cp && scaledCp);
    EXPECT_NEAR(*cp, *scaledCp, 1e-5);
    std::cout << "Rotated cube Cd = " << r.coefficient << "\n";
}

TEST(Visualization, PressureRangeExcludesSolidNodes)
{
    const auto d = prepare({});
    Result result;
    result.pressure.assign(d.nodeCount(), 3);
    result.pressure.back() = 7;
    const auto solid = std::find(d.solid.begin(), d.solid.end(), 1);
    ASSERT_NE(solid, d.solid.end());
    result.pressure[solid - d.solid.begin()] = 0;

    EXPECT_EQ(result.pressureRange(d), std::make_pair(3.0, 7.0));
}

TEST(Refinement, PressureRangeUsesOnlyActiveFluidNodes)
{
    Settings s;
    s.refine = true;
    const auto d = prepare(s);
    ASSERT_TRUE(d.fine);
    const auto& f = *d.fine;
    const auto offset = d.solid.size();
    Result result;
    result.pressure.assign(d.nodeCount(), 0);
    result.pressure[d.index(f.x0 - 1, f.y0, f.z0)] = -3;
    result.pressure[offset + f.index(1, 1, 1)] = 7;

    // Larger extrema in the covered parent, ghost layer and solid must be ignored.
    result.pressure[d.index(f.x0, f.y0, f.z0)] = -30;
    result.pressure[offset + f.index(0, 1, 1)] = 70;
    const auto solid = std::find(f.solid.begin(), f.solid.end(), 1);
    ASSERT_NE(solid, f.solid.end());
    result.pressure[offset + (solid - f.solid.begin())] = -50;
    EXPECT_EQ(result.pressureRange(d), std::make_pair(-3.0, 7.0));

    result.pressure.resize(offset);
    EXPECT_THROW(static_cast<void>(result.pressureRange(d)), std::invalid_argument);
}

TEST(Visualization, SlicePlanesUseFlowAxesAndInterpolateScalarFields)
{
    const auto d = prepare({.azimuth = 90, .elevation = 20});
    Result r;
    r.velocity.resize(d.nodeCount());
    r.pressure.resize(d.nodeCount());
    for (int z = 0; z < d.nz; ++z)
    {
        for (int y = 0; y < d.ny; ++y)
        {
            for (int x = 0; x < d.nx; ++x)
            {
                const auto p = d.position({double(x), double(y), double(z)});
                const auto i = d.index(x, y, z);
                r.velocity[i] = {5 + 2 * p.y, 0, 0};
                r.pressure[i] = p.x + 2 * p.y + 3 * p.z;
            }
        }
    }
    const SliceField field(d, r, 4);
    // The points below all map to (1, 0.25, -0.5) L, independently of the world frame.
    const auto xy = field.plane(SlicePlane::XY, -0.5);
    const auto xz = field.plane(SlicePlane::XZ, 0.25);
    const auto yz = field.plane(SlicePlane::YZ, 1);
    ASSERT_TRUE(xy && xz && yz);
    for (const auto p : {xy->point(0.5, 0.5625), xz->point(0.5, 0.375), yz->point(0.5625, 0.375)})
    {
        const auto value = field.sample(p);
        ASSERT_TRUE(value);
        EXPECT_NEAR(value->speed, 5.5, 1e-6);
        EXPECT_NEAR(value->pressure, 0, 1e-6);
        EXPECT_NEAR(value->vorticity, 0.5, 1e-6);
    }
    EXPECT_TRUE(field.plane(SlicePlane::YZ, -3));
    EXPECT_TRUE(field.plane(SlicePlane::YZ, 5));
    EXPECT_TRUE(field.sample({-3, -2, -2}));
    EXPECT_TRUE(field.sample({5, 2, 2}));
    EXPECT_FALSE(field.plane(SlicePlane::XY, 2.01));
    EXPECT_FALSE(field.plane(SlicePlane::XZ, std::numeric_limits<double>::quiet_NaN()));
    EXPECT_FALSE(field.sample({5.01, 0, 0}));
    EXPECT_FALSE(field.sample({0, std::numeric_limits<double>::infinity(), 0}));
    EXPECT_FALSE(field.sample({}));
    EXPECT_THROW(SliceField(d, r, 0), std::invalid_argument);
    r.pressure.pop_back();
    EXPECT_THROW(SliceField(d, r, 4), std::invalid_argument);
    r.pressure.push_back(0);
    r.velocity.clear();
    EXPECT_THROW(SliceField(d, r, 4), std::invalid_argument);
}

TEST(Visualization, SliceMasksWallsAndUsesFineInteriorIncludingStagnation)
{
    for (bool refine : {false, true})
    {
        auto d = prepare({.refine = refine});
        Result r;
        r.velocity.assign(d.nodeCount(), {3, 4, 0});
        r.pressure.assign(d.nodeCount(), -3);
        if (d.fine)
        {
            const auto& f = *d.fine;
            for (int z = 1; z < f.nz - 1; ++z)
            {
                for (int y = 1; y < f.ny - 1; ++y)
                {
                    for (int x = 1; x < f.nx - 1; ++x)
                    {
                        const auto i = d.solid.size() + f.index(x, y, z);
                        r.pressure[i] = 7;
                        r.velocity[i] = {};
                    }
                }
            }
        }
        const SliceField field(d, r, 1);
        r = {};
        const auto inlet = field.sample({-3, 0, 0});
        ASSERT_TRUE(inlet);
        EXPECT_NEAR(inlet->speed, 5, 1e-6);
        EXPECT_NEAR(inlet->pressure, -3, 1e-6);
        EXPECT_FALSE(field.sample({0.49, 0, 0}));
        const auto wall = field.sample({0.51, 0, 0});
        ASSERT_TRUE(wall);
        EXPECT_NEAR(wall->pressure, refine ? 7 : -3, 1e-6);
        EXPECT_NEAR(wall->speed, refine ? 0 : 5, 1e-6);
        if (d.fine)
        {
            const auto edge = field.sample(d.fine->position({0.6, 1, 1}));
            ASSERT_TRUE(edge);
            EXPECT_DOUBLE_EQ(edge->pressure, 7);
        }
    }
}

TEST(Visualization, PressureInterpolationExcludesSolidNodes)
{
    const auto d = prepare({});
    std::vector<Vec3> velocity(d.solid.size(), {1, 0, 0});
    std::vector<double> pressure(d.solid.size(), -12.5);
    for (std::size_t i = 0; i < d.solid.size(); ++i)
    {
        if (d.solid[i])
        {
            velocity[i] = {};
            pressure[i] = 0;
        }
    }

    const auto lines = trace(d, velocity, 1, pressure);
    ASSERT_FALSE(lines.empty());
    for (const auto& line : lines)
    {
        for (const auto& sample : line)
        {
            ASSERT_NEAR(sample.pressure, -12.5, 1e-10);
        }
    }
    pressure.pop_back();
    EXPECT_THROW(trace(d, velocity, 1, pressure), std::invalid_argument);
}

TEST(Visualization, TravelTimeUsesLocalVelocityAlongReversedFlow)
{
    Settings s;
    s.azimuth = 90;
    auto d = prepare(s);
    std::fill(d.solid.begin(), d.solid.end(), 0);
    std::vector<Vec3> velocity(d.solid.size());
    std::vector<double> pressure(d.solid.size());
    for (std::size_t i = 0; i < velocity.size(); ++i)
    {
        const double x = d.position({double(i % d.nx), 0, 0}).x;
        velocity[i] = {-s.speed * (1.0 + 0.2 * x), 0, 0};
        pressure[i] = 10 * x;
    }

    const auto lines = trace(d, velocity, s.speed, pressure);
    ASSERT_FALSE(lines.empty());
    const auto& line = lines.front();
    ASSERT_GT(line.size(), 1);
    EXPECT_EQ(line.front().travelTime, 0);
    for (std::size_t i = 1; i < line.size(); ++i)
    {
        // The flow frame's X axis points along world Y.
        const auto& a = line[i - 1];
        const auto& b = line[i];
        EXPECT_NEAR(b.pressure, 10 * b.point.y, 1e-10);
        ASSERT_LT(b.point.y, a.point.y);
        const double mid = (a.point.y + b.point.y) / 2;
        EXPECT_NEAR(b.travelTime - a.travelTime, (a.point.y - b.point.y) / (1.0 + 0.2 * mid), 1e-10);
    }
}

TEST(Visualization, AnalyticRotationHasKnownCurl)
{
    auto d = prepare({});
    std::fill(d.solid.begin(), d.solid.end(), 0);
    std::vector<Vec3> v(d.solid.size());
    for (int z = 0; z < d.nz; ++z)
    {
        for (int y = 0; y < d.ny; ++y)
        {
            for (int x = 0; x < d.nx; ++x)
            {
                const auto p = d.position({double(x), double(y), double(z)});
                v[d.index(x, y, z)] = {1, -p.z, p.y};
            }
        }
    }
    const auto lines = trace(d, v, 1);
    ASSERT_FALSE(lines.empty());
    EXPECT_NEAR(lines.front()[0].vorticity, 2, 1e-6);
}
