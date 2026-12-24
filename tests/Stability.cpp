#include "Flow.hpp"
#include "StabilityFixture.hpp"

#include <exception>
#include <iomanip>
#include <initializer_list>
#include <iostream>
#include <locale>
#include <string_view>

namespace
{
void measureWave(double u, float tau, int harmonic, bool alternate)
{
    const auto wave = fixtures::measureWave(u, tau, harmonic, alternate);
    std::cout << u << ',' << tau << ',' << harmonic / 4.0 << ',' << alternate << ',' << wave.start << ','
              << wave.end << ',' << wave.gain << ',' << wave.phaseStep << '\n';
}

void waves()
{
    std::cout << "lattice_u,tau,kx_over_pi,ky_over_pi,amplitude_32,amplitude_544,gain,phase_step_rad\n";
    constexpr double u = 0.055;
    // Pin the original Fast grid (10 cells per L) even if the viewer presets change.
    constexpr auto relaxation = [](double speed, double re) {
        return static_cast<float>(0.5 + 3 * speed * 10 / re);
    };
    constexpr float fast = relaxation(u, 400000);
    measureWave(u, fast, 3, true);
    measureWave(u, fast, 3, false);
    measureWave(u, fast, 1, true);
    measureWave(0, fast, 3, true);
    measureWave(u, relaxation(u, 4000), 3, true);
    measureWave(u, relaxation(u, 400), 3, true);
    measureWave(u / 2, relaxation(u / 2, 400000), 3, true);
}

void tunnels(bool refine)
{
    std::cout << "case,Re,steps,time_U_L,Cd,velocity_change_pct,flux_mismatch_pct,stable_forces,steady\n";
    for (bool empty : {false, true})
    {
        // Match the fine block in the free-stream regression, preserving the box length scale.
        const flow::Settings settings{.shape = refine && empty ? flow::Shape::Sphere : flow::Shape::Box,
                                      .size = {0.5, 0.3, 0.2},
                                      .speed = 12,
                                      .resolution = 10,
                                      .refine = refine};
        auto domain = flow::prepare(settings);
        if (empty)
        {
            fixtures::removeBody(domain);
        }
        for (int extra : {0, 6, 18})
        {
            const auto r = flow::solve(domain, settings.speed, {}, {}, extra, flow::StopRule::AtLimit);
            const auto& c = r.convergence.value();
            std::cout << (empty ? "empty" : "box") << ',' << r.reynolds << ',' << r.steps << ','
                      << r.forceHistory.back().time * settings.speed / domain.length << ',';
            if (!empty)
            {
                std::cout << r.coefficient;
            }
            std::cout << ',' << 100 * c.velocityChange << ',' << 100 * c.fluxImbalance << ','
                      << c.forceStatisticsStable() << ',' << c.steady() << '\n';
        }
    }
}
} // namespace

int main(int argc, char** argv)
{
    try
    {
        std::cout.imbue(std::locale::classic());
        std::cout << std::setprecision(10);
        if (argc == 1)
        {
            waves();
        }
        else if (argc == 2 && std::string_view(argv[1]) == "--tunnel")
        {
            tunnels(false);
        }
        else if (argc == 2 && std::string_view(argv[1]) == "--refined")
        {
            tunnels(true);
        }
        else
        {
            std::cerr << "Usage: FlowStability [--tunnel | --refined]\n";
            return 1;
        }
        std::cout.flush();
        return std::cout ? 0 : 1;
    }
    catch (const std::exception& e)
    {
        std::cerr << "Stability experiment failed: " << e.what() << '\n';
        return 1;
    }
}
