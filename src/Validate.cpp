#include "Validation.hpp"

#include <cstddef>
#include <exception>
#include <iostream>
#include <vector>

int main()
{
    try
    {
        std::vector<flow::SphereComparison> results;
        const auto cases = flow::sphereCases();
        for (std::size_t i = 0; i < cases.size(); ++i)
        {
            std::cerr << "Sphere " << i + 1 << '/' << cases.size() << "  Re=" << cases[i].reynolds
                      << "  N=" << cases[i].resolution << "  " << cases[i].tunnel.length << "x"
                      << cases[i].tunnel.width << "x" << cases[i].tunnel.width << " D" << std::endl;
            results.push_back(flow::validateSphere(i).value());
            const auto& r = results.back();
            std::cerr << "Cd=" << r.cd << "  deviation=" << 100 * r.relativeError() << "%"
                      << (r.convergence.steady() ? "  steady" : "  unsettled") << std::endl;
        }
        std::cout << flow::validationCsv(results) << std::flush;
        return std::cout ? 0 : 1;
    }
    catch (const std::exception& e)
    {
        std::cerr << "Validation failed: " << e.what() << '\n';
        return 1;
    }
}
