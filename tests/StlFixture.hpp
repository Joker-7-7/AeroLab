#pragma once

#include "Flow.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <ios>
#include <ostream>
#include <string>
#include <system_error>

namespace fixtures
{
struct StlFile
{
    StlFile() = default;
    StlFile(const StlFile&) = delete;
    StlFile& operator=(const StlFile&) = delete;

    const std::string path =
        "aerolab-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".stl";

    // A fixture write failure must not look like the expected rejection of a malformed STL.
    [[nodiscard]] std::ofstream open(std::ios::openmode mode = std::ios::out) const
    {
        std::ofstream out(path, mode);
        out.exceptions(std::ios::failbit | std::ios::badbit);
        return out;
    }

    ~StlFile()
    {
        std::error_code ec;
        std::filesystem::remove(path, ec);
    }
};

inline void writeBlock(std::ostream& out, flow::Vec3 lo, flow::Vec3 hi, double topWidthScale = 1)
{
    const int faces[][4] = {{0, 2, 3, 1}, {4, 5, 7, 6}, {0, 1, 5, 4},
                            {2, 6, 7, 3}, {0, 4, 6, 2}, {1, 3, 7, 5}};
    for (const auto& face : faces)
    {
        for (int i : {1, 2})
        {
            out << "facet normal 0 0 0\nouter loop\n";
            for (int id : {face[0], face[i], face[i + 1]})
            {
                const double x = (id & 1 ? hi.x : lo.x) * (id & 2 ? topWidthScale : 1);
                out << "vertex " << x << ' ' << (id & 2 ? hi.y : lo.y) << ' ' << (id & 4 ? hi.z : lo.z)
                    << '\n';
            }
            out << "endloop\nendfacet\n";
        }
    }
}

inline void writeAssembly(const StlFile& file, double x)
{
    auto out = file.open();
    out << "solid assembly\n";
    writeBlock(out, {-500, -250, -200}, {500, 250, 200});
    for (double y : {-425, 425})
    {
        writeBlock(out, {x - 5, y - 75, -200}, {x + 5, y + 75, 200});
    }
    out << "endsolid assembly\n";
    out.close();
}

inline void writeWedge(const StlFile& file)
{
    auto out = file.open();
    out << "solid wedge\n";
    // The width tapers from 200 to 60 mm. At 100 mm spacing the upper end disappears.
    writeBlock(out, {-100, -500, -200}, {100, 500, 200}, 0.3);
    out << "endsolid wedge\n";
    out.close();
}
} // namespace fixtures
