#include "Flow.hpp"
#include "Lattice.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <numbers>

using namespace flow;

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
    ASSERT_FALSE(rotated.wallCuts.empty());
    size_t links = 0;
    lattice::forEachWallLink(rotated, [&](int, int, int) { ++links; });
    EXPECT_EQ(rotated.wallCuts.size(), links);
    for (const auto& cut : rotated.wallCuts)
    {
        const auto c = lattice::directions[cut.direction];
        const int i = cut.wall - rotated.index(c.x, c.y, c.z);
        const Vec3 node{double(i % rotated.nx), double(i / rotated.nx % rotated.ny),
                        double(i / (rotated.nx * rotated.ny))};
        const Vec3 step{double(c.x), double(c.y), double(c.z)};
        const auto p = rotated.surface->frame.toWorld(rotated.position(node + step * cut.fraction));
        ASSERT_NEAR(std::max({std::abs(p.x), std::abs(p.y) / 0.6, std::abs(p.z) / 0.4}), 0.5, 1e-6);
    }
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
    for (size_t i = 0; i < straight.wallCuts.size(); ++i)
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

TEST(Geometry, ClosedAndOpenStl)
{
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto file = std::filesystem::path("aerolab-tetra-" + std::to_string(stamp) + ".stl");
    const auto writeTetra = [&](bool closed) {
        std::ofstream out(file);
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
    };
    Settings s;
    s.shape = Shape::Stl;
    s.stlPath = file.string();
    s.size.x = 2;
    writeTetra(true);
    const auto d = prepare(s);
    EXPECT_EQ(d.surface->triangles.size(), 4);
    EXPECT_NEAR(d.area, 2.0, 0.01);
    EXPECT_NEAR(d.length, 2.0, 1e-8);
    writeTetra(false);
    EXPECT_THROW(prepare(s), std::runtime_error);
    {
        std::ofstream out(file, std::ios::binary);
        std::array<char, 84> header{};
        header[83] = 0x7f;
        out.write(header.data(), header.size());
    }
    EXPECT_THROW(prepare(s), std::runtime_error);
    std::filesystem::remove(file);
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
    ASSERT_EQ(result.pressure.size(), d.solid.size());
    EXPECT_TRUE(std::all_of(result.pressure.begin(), result.pressure.end(), [](double p) { return p == 0; }));
    EXPECT_TRUE(trace(d, result.velocity, 0).empty());
    EXPECT_THROW(solve(d, -1), std::invalid_argument);
    EXPECT_THROW(solve(d, std::numeric_limits<double>::quiet_NaN()), std::invalid_argument);
    EXPECT_THROW(trace(d, {}, 1), std::invalid_argument);
}

TEST(Geometry, BinaryNozzleRetainsOpenChannel)
{
    Settings s;
    s.shape = Shape::Stl;
    s.stlPath = "examples/Nozzle.stl";
    s.size.x = 1;
    const auto d = prepare(s);
    EXPECT_EQ(d.surface->triangles.size(), 960);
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
        lattice::forEachWallLink(d, [&](int wall, int fluid, int q) {
            const auto c = lattice::directions[q];
            const auto p = d.position(
                {double(fluid % d.nx), double(fluid / d.nx % d.ny), double(fluid / (d.nx * d.ny))});
            if (c.x || p.x <= 0.22 || p.x >= 0.5 || std::hypot(p.y, p.z) >= 0.18)
            {
                return;
            }
            const auto cut = std::find_if(d.wallCuts.begin(), d.wallCuts.end(), [&](const WallCut& link) {
                return link.wall == wall && link.direction == q;
            });
            ASSERT_NE(cut, d.wallCuts.end());
            const double step = cut->fraction / n;
            // A 48-gon deviates from its circumcircle by up to 0.18 * (1 - cos(pi/48)).
            EXPECT_NEAR(std::hypot(p.y + step * c.y, p.z + step * c.z), 0.18, 0.0004);
            ++checked;
        });
        EXPECT_GT(checked, 0);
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

TEST(Solver, RejectsInconsistentGridAndWallsAtBoundary)
{
    auto d = prepare({});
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
    EXPECT_FALSE(result.liftCoefficient);
    EXPECT_FALSE(result.sideCoefficient);
    EXPECT_FALSE(result.liftToDrag);
    EXPECT_FALSE(result.pressureCoefficient(0).has_value());
}

TEST(Solver, UniformFlowHasNoDragOrVorticity)
{
    Settings s;
    s.resolution = 6;
    auto d = prepare(s);
    std::fill(d.solid.begin(), d.solid.end(), 0);
    const auto result = solve(d, 10);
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
    for (size_t i = 0; i < r.velocity.size(); ++i)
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

TEST(Visualization, PressureInterpolationExcludesSolidNodes)
{
    const auto d = prepare({});
    std::vector<Vec3> velocity(d.solid.size(), {1, 0, 0});
    std::vector<double> pressure(d.solid.size(), -12.5);
    for (size_t i = 0; i < d.solid.size(); ++i)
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
    for (size_t i = 0; i < velocity.size(); ++i)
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
    for (size_t i = 1; i < line.size(); ++i)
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
