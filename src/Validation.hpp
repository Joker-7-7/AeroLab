#pragma once

#include "Flow.hpp"

#include <span>

namespace flow
{
struct SphereCase
{
    double reynolds;
    double referenceCd;
    bool measured; // False for the Schiller–Naumann correlation.
    int resolution = 10;
    TunnelSize tunnel;
    int extraWindows = 18;
};

struct SphereComparison
{
    SphereCase benchmark;
    double diameter; // m
    double speed;    // m/s
    double time;     // s
    int steps;
    double cd;
    TimeConvergence convergence;

    [[nodiscard]] double relativeError() const { return cd / benchmark.referenceCd - 1; }
    // A project screening band, independent of whether the flow is steady.
    static constexpr double tolerance = 0.10;
    [[nodiscard]] bool withinBand() const;
};

// Immutable reference catalog. Each run uses the production solver and retains only scalar results.
[[nodiscard]] std::span<const SphereCase> sphereCases();
// The callback receives the current case's progress synchronously. Cancellation returns no row.
[[nodiscard]] std::optional<SphereComparison> validateSphere(std::size_t caseIndex, std::stop_token stop = {},
                                                             const std::function<void(int)>& progress = {});
[[nodiscard]] std::string validationCsv(std::span<const SphereComparison> results);
} // namespace flow
