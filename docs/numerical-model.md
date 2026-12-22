# Numerical model in the code

The README describes the [equations and boundary conditions](../README.md#numerical-model)
and reports [grid sensitivity](../README.md#grid-sensitivity). The contracts
below explain how to interpret the data in [Flow.hpp](../src/Flow.hpp).

## Units and frames

| Quantity | Representation |
|---|---|
| `Settings::size`, `Domain::length` | Meters |
| `Settings::tunnel` | Axial length and both transverse dimensions in units of L |
| `Domain::area` | Projected area in square meters |
| `Settings::azimuth`, `Settings::elevation` | Degrees. At zero angles the axial, lateral and up directions are +X, +Y and +Z |
| `Grid::position` | Flow coordinates in units of the reference length L |
| `Surface::vertices`, `Sample::point` | World coordinates in units of L |
| `Result::velocity`, `Result::pressure` | Flow-frame velocity in m/s and pressure relative to the inlet in Pa |
| `ForceSample` | End of the wall step in seconds and drag, side force and lift in newtons |
| `Sample::travelTime` | Time from the seed in units of L/U, where U is inlet speed |

## Field layout

`Grid::index` uses X as the fastest varying coordinate. A complete velocity
or pressure field contains `Domain::nodeCount()` values. The base grid comes
first. The optional fine grid starts at `domain.solid.size()` and includes
one ghost layer on each face.

Use the same domain that produced the result. Two domains with equal
node counts can have different solid masks.

- `Result::pressureRange` considers fluid nodes outside the refined block
  on the base grid and interior fluid nodes on the fine grid. Solid pressure
  slots hold zero. Including them can bias a range entirely above or below zero.
- [Streamline sampling](../src/Streamlines.cpp) uses the fine grid wherever
  its interpolation stencil fits. Pressure weights are normalized over fluid
  nodes. A sample inside a solid stops the streamline.
- Zero speed produces complete zero fields, an empty force history and
  undefined pressure coefficients. Cancellation returns empty fields.
  For a valid domain, `pressureRange` rejects a field of the wrong size with
  `std::invalid_argument("FieldSizeMismatch")`.

## Time convergence

The [run length controls](../README.md#time-convergence) set the number of
extra windows allowed by `solve`. For a fixed run of B base steps, a window
has W = floor(B / 6) base steps. The first decision is at B and later
decisions are W steps apart. The maximum is B + `maxExtraWindows` × W.
Extension keeps the original startup ramp and both levels' time steps.
`StopRule::WhenSteady` allows an early stop at the first passing decision.
`StopRule::AtLimit` continues to the last decision and reports the checks
at that time, even if they passed earlier.
Every decision follows synchronization of both grids. Zero speed and
cancellation leave `Result::convergence` empty.

`TimeConvergence` stores the worst measurements at the final decision.

- Use the last three disjoint windows of W steps each. Include every wall
  impulse, so a refined window contains 2W samples. Compute each force
  component's mean and population standard deviation in each window.
  Take the largest absolute changes across adjacent windows and the largest
  standard deviation across all three. Divide by the dynamic pressure times
  the projected area. This gives a common scale even near zero lift.
- At each window end, sample velocity in lattice units at the same active
  fluid nodes used by `pressureRange`. Compare successive snapshots using
  `sqrt(sum(V |Δu|²) / sum(V)) / U` with velocity and inlet speed in the
  same units. Fine cells have one eighth of a base cell's volume. Keep one
  previous snapshot with three floats per node. Accumulate in double precision.
- At the last two window ends, sum axial momentum density over each outer
  X face. Equal face cell areas cancel in `abs(in − out) / in`. The lateral
  boundaries impose zero normal velocity. This instantaneous mismatch can
  include transient storage and gives no measure of local interface leakage.

The [thresholds](../README.md#time-convergence) screen for changes on the
scale of a hundredth of a force coefficient and a percent of inlet mass
flow. The velocity check uses a tighter fraction because the wake occupies
only part of the averaging volume. Each of the two comparisons must pass.
Stable force statistics alone do not stop automatic extension.

The last 2W steps of the completed run define the reported force means,
drag fluctuation and `inAverage` flags. The older window used for comparison
does not enter those loads.

## Comparing grids

[GridStudyInput](../src/GridStudy.hpp) varies only the base resolution.
The completed run supplies one sample. Each additional grid uses the
same geometry, velocity, angles, refinement mode and extension budget.
STL preparation reopens the file, so a change to the normalized vertices
or triangle indices invalidates the comparison. The projected area is
independent of resolution and must agree across the series.

For each component and adjacent pair, calculate |ΔF| in newtons and |ΔC|
in projected-area coefficient units. When the preceding coefficient is
large enough, the relative change is |ΔC| / |C_previous|. The
[sensitivity bands](../README.md#comparing-grids) use a denominator floor
near zero to avoid unstable percentages. A reversal requires opposite
signed changes, both at least as large as the absolute low-band boundary.

The force means retain the [time windows](#time-convergence) of the
individual solves. Statistical stability and steady flow are separate
diagnostics. No order of accuracy or extrapolated continuum value is
inferred from the three samples.

## Sphere drag validation

The [validation series](../README.md#physical-validation) uses the same
solver and wall treatment as interactive runs. Set D = Re ν / U with air
kinematic viscosity ν and U = 0.1 m/s. The reported drag coefficient uses
the mean force over the final averaging interval and area πD²/4. Use the
published Reynolds numbers directly, without interpolation.

All cases use uniform cells of size D/N. The standard domain extends from
−3D to +5D in X and from −2D to +2D in Y and Z. The longer domain moves
both axial boundaries out by 2D. The wider domain moves all four transverse
boundaries out by 2D. The body stays at the origin and cell centers near
it retain their positions. Boundary conditions stay the same.

Use `AtLimit` with zero or 18 extra windows for approximately 6 or 24
convective times. The integer step counts depend on N. Compare the actual
`time_U_D` values in the export. Signed error is (Cd / reference_Cd − 1)
and the CSV reports it as a percentage. `within_band` tests the inclusive
coefficient interval. `steady` is an independent final-time diagnostic.
Only rows satisfying both checks count as matches.

## Precision and regression checks

[Lattice populations](../src/Lattice.hpp) use `float`. Wall impulse and
force sums use `double`. [The solver](../src/Solver.cpp) rounds the combined
rest correction once per fluid node. Rounding after each wall link makes
the result depend on visit order and can break mirror symmetry.

For each active level, `solve` checks the stored `float` relaxation time
before stepping. If τ rounds to 0.5, `solve` throws
`std::invalid_argument("InsufficientRelaxationPrecision")`. The base level
has the smaller target τ when local refinement is enabled.

`Result::viscosityRounding` records the signed relative error
`(ν_stored − ν_target) / ν_target` for each active grid. In lattice units,
`ν_stored = (τ − 0.5) / 3` and `ν_target = u_l N / Re`, where `u_l` is the
solver's lattice inlet speed and `N` is that grid's cells per reference length.
The comparison uses double precision and excludes the Smagorinsky contribution.
The [warning](../README.md#grid-and-precision-checks) leaves the time stepping
and reported physical Reynolds number unchanged. Zero speed and cancellation
leave the diagnostic empty.

The [grid checks](../README.md#grid-and-precision-checks) use face and edge
neighbours from D3Q19 to test connectivity. Corner contact alone cannot
join two groups of solid nodes. The test only runs after domain validation
has established a fluid layer around the solid mask.

Use the following [core tests](../tests/FlowTests.cpp) as starting points.

| Change | Behavior to preserve | Test |
|---|---|---|
| Geometry | Detect an inclined plate split across disconnected strips | `Geometry.DetectsDisconnectedPlatesOnTheWallGrid` |
| Precision | Reject loss of molecular viscosity even with a finer wall grid | `Solver.RejectsRelaxationRoundedToHalfOnEitherGridMode` |
| Precision | Detect partial loss of precision independently on each grid | `Solver.ReportsViscosityRoundingOnEachActiveGrid`, `Solver.ViscosityWarningChecksBothSignsAndBothLevels` |
| Drag drift | Compare equal halves without startup samples | `Solver.DragDriftSeparatesMeanShiftFromNoiseAndStartup` |
| Time convergence | Preserve the ramp, shift the averaging window and compare loads on both grids | `Solver.AdaptiveRunPreservesStartupAndMovesTheAveragingWindow` |
| Grid sensitivity | Compare adjacent loads, test near-zero bands and detect reversals | `GridStudy.ComparesAdjacentLoadsAndUsesAbsoluteBandsNearZero` |
| Tunnel size | Preserve solid masks, wall cuts and refinement placement when moving the outer boundaries | `Validation.ExpandedTunnelsKeepTheSameWallGeometry` |
| Sphere drag | Compare matched Re and duration, verify error signs and exclude cancelled runs | `Validation.ComparesMeasuredSphereAtMatchedReAndDuration`, `Validation.KeepsMeasurementsSeparateFromCorrelationAndChecksBothErrorSigns`, `Validation.RejectsInvalidCaseAndStopsWithoutReportingPartialValues` |
| Grid series | Reuse one run, preserve the grid mode, cancel and detect an edited STL | `GridStudy.ReusesCompletedRunAndPreservesGridModeAndDuration`, `GridStudy.RejectsInvalidInputAndDiscardsCancelledSeries`, `GridStudy.RejectsChangedStlBetweenResolutions` |
| Automatic extension | Stop at a synchronized checkpoint or cancel without publishing partial fields | `Solver.LaminarSphereStopsBetweenTheNominalRunAndTheStepLimit`, `Solver.CanCancelDuringAnExtension` |
| Wall reflection | Mass balance and transferred momentum | `Solver.WallInterpolationConservesMassAndTransfersMomentum` |
| Accumulation order | Mirroring the flow reverses only the corresponding transverse force | `Solver.MirroredFlowReversesOnlyTheCorrespondingTransverseForce` |
| Grid coupling | Linear density transfer at both fine substeps | `Refinement.TransfersLinearDensityAcrossAllFacesAndHalfSteps` |
| Force sampling | History reproduces reported means | `Solver.ForceHistoryCoversStartupAndReproducesReportedLoads` |
| Pressure statistics | Ignore solids, covered parents and ghost nodes | `Visualization.PressureRangeExcludesSolidNodes`, `Refinement.PressureRangeUsesOnlyActiveFluidNodes` |

For timing comparisons, record the build configuration, hardware, thread
count, geometry, speed, angles, resolution and refinement setting. Compare
the same workload before and after the change. Check the forces and field
values as well as elapsed time. The sphere comparisons cover drag at the
listed low Reynolds numbers only. They do not establish accuracy for other
shapes, higher Reynolds numbers or local field values.
