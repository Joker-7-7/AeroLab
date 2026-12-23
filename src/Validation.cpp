#include "Validation.hpp"
#include "Flow.hpp"

#include <cmath>
#include <cstddef>
#include <functional>
#include <iomanip>
#include <ios>
#include <limits>
#include <locale>
#include <optional>
#include <span>
#include <sstream>
#include <stdexcept>
#include <stop_token>
#include <string>

namespace flow
{
std::span<const SphereCase> sphereCases()
{
    // Roos & Willmarth (1971), Table 1, constant-speed sphere, DOI 10.2514/3.6164.
    // Keep the measured Reynolds numbers. The Re = 100 controls use a separate empirical correlation.
    static const double cd100 = 24.0 / 100 * (1 + 0.15 * std::pow(100.0, 0.687));
    static const SphereCase cases[] = {
        {50.6, 1.58, true},
        {101, 1.08, true},
        {163, 0.879, true},
        {100, cd100, false, 10, {}, 0},
        {100, cd100, false},
        {100, cd100, false, 14},
        {100, cd100, false, 10, {12, 4}},
        {100, cd100, false, 10, {8, 8}},
        {101, 1.08, true, 10, {8, 8}},
        {101, 1.08, true, 14, {8, 8}},
    };
    return cases;
}

bool SphereComparison::withinBand() const
{
    return cd >= benchmark.referenceCd * (1 - tolerance) && cd <= benchmark.referenceCd * (1 + tolerance);
}

std::optional<SphereComparison> validateSphere(std::size_t caseIndex, std::stop_token stop,
                                               const std::function<void(int)>& progress)
{
    const auto cases = sphereCases();
    if (caseIndex >= cases.size())
    {
        throw std::invalid_argument("InvalidSettings");
    }
    if (stop.stop_requested())
    {
        return std::nullopt;
    }
    const auto& test = cases[caseIndex];
    Settings s;
    s.speed = 0.1;
    s.size.x = test.reynolds * kinematicViscosity / s.speed;
    s.resolution = test.resolution;
    s.tunnel = test.tunnel;
    const auto domain = prepare(s);
    Progress report;
    if (progress)
    {
        report = [&](int percent, const auto*) { progress(percent); };
    }
    const auto result = solve(domain, s.speed, stop, report, test.extraWindows, StopRule::AtLimit);
    if (stop.stop_requested())
    {
        return std::nullopt;
    }
    if (!result.convergence || result.forceHistory.empty() || !std::isfinite(result.coefficient) ||
        std::abs(result.reynolds - test.reynolds) > 1e-10)
    {
        throw std::runtime_error("UnstableFlow");
    }
    return SphereComparison{test,
                            domain.length,
                            s.speed,
                            result.forceHistory.back().time,
                            result.steps,
                            result.coefficient,
                            *result.convergence};
}

std::string validationCsv(std::span<const SphereComparison> results)
{
    std::ostringstream csv;
    csv.exceptions(std::ios::badbit | std::ios::failbit);
    csv.imbue(std::locale::classic());
    csv << std::setprecision(std::numeric_limits<double>::max_digits10);
    csv << "reference,Re,diameter_m,speed_m_s,cells_per_D,length_D,width_D,height_D,steps,time_s,time_U_D,"
           "Cd,reference_Cd,delta_Cd,relative_error_pct,band_pct,within_band,stable_forces,steady,"
           "velocity_change_pct,mass_flow_mismatch_pct,mean_change,sd_change,peak_sd\n";
    for (const auto& r : results)
    {
        const auto& c = r.benchmark;
        csv << (c.measured ? "Roos-Willmarth-1971" : "Schiller-Naumann") << ',' << c.reynolds << ','
            << r.diameter << ',' << r.speed << ',' << c.resolution << ',' << c.tunnel.length << ','
            << c.tunnel.width << ',' << c.tunnel.width << ',' << r.steps << ',' << r.time << ','
            << r.time * r.speed / r.diameter << ',' << r.cd << ',' << c.referenceCd << ','
            << r.cd - c.referenceCd << ',' << 100 * r.relativeError() << ',' << 100 * r.tolerance << ','
            << r.withinBand() << ',' << r.convergence.forceStatisticsStable() << ',' << r.convergence.steady()
            << ',' << 100 * r.convergence.velocityChange << ',' << 100 * r.convergence.fluxImbalance << ','
            << r.convergence.meanChange << ',' << r.convergence.deviationChange << ','
            << r.convergence.peakDeviation << '\n';
    }
    return csv.str();
}
} // namespace flow
