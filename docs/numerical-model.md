# Numerical model

AeroLab uses the lattice Boltzmann method on a three-dimensional grid.
[Flow.hpp](../src/Flow.hpp) defines the inputs and results. See the
[user guide](user-guide.md) for controls and the [reference runs](validation.md)
for measured errors and grid sensitivity.

## Equations and boundary conditions

The D3Q19 lattice has 19 particle velocities per node. The solver uses
a second-order equilibrium and a [local Smagorinsky model](https://www.openlb.net/DoxyGen/html/d7/dcf/collisionLES_8h_source.html)
with a constant of 0.16. The underlying kinetic equation has a relaxation term.

```text
∂fᵢ/∂t + cᵢ · ∇fᵢ = −(fᵢ − fᵢᵉᵠ) / τ
ρ = Σᵢ fᵢ                 ρu = Σᵢ cᵢ fᵢ
```

The physical air density is 1.225 kg/m³ and kinematic viscosity ν is
1.5 × 10⁻⁵ m²/s. The Reynolds number is `Re = UL/ν`, where U is inlet
speed and L is the largest model dimension.

The grid aligns with the flow. In the standard 8L × 4L × 4L tunnel the body
center lies 3L downstream of the inlet. The inlet and lateral faces use
equilibrium distributions. Inlet speed ramps up over the first sixth of
the fixed duration. During acceleration the outlet copies the newly
accelerated interior layer so that a uniform flow follows the ramp.
At constant inlet speed each outlet population is the average of the
two latest values one cell upstream. This cancels a signal that reverses
sign every step and preserves constant outflow. It also delays transients
at the outlet by half a base step, including the outlet flux measurement.

### Collision

Both grids use the same [collision step](../src/Solver.cpp). It extends
[second-order regularization](https://arxiv.org/abs/physics/0506157)
with mixed third-order terms derived from the relaxed non-equilibrium
stress S, after any wall filtering. With lattice velocity u including the
current acceleration and D3Q19 weights w, the added population is

```text
A_iij = 2 u_i S_ij + u_j S_ii                     (i ≠ j, no sum)
Δf_q  = (27/2) w_q Σ_{i≠j} (c_qi² − 1/3) c_qj A_iij
```

The factor 27/2 includes three permutations of each mixed index.
The pure cubic and three-distinct-index Hermite polynomials vanish on
D3Q19. For distinct i, j and k, projecting onto the iij moment gives
`A_iij − A_kkj/2`. Treating the two coefficients as independent raw moments
changes the response to oblique waves. Opposite increments preserve even
moments, and the axial and diagonal contributions cancel in momentum.
At equilibrium S is zero. Grid transfer scales the entire deviation from
the same second-order equilibrium, including this correction.
See the [periodic and tunnel controls](validation.md#long-runs-at-high-reynolds-number).

### Wall treatment

[Geometry](../src/Geometry.cpp) treats surface nodes, edges and vertices
as solid. Built-in shapes use analytic geometry. For STL meshes,
`vtkPolyDataToImageStencil` fills the interior and `vtkStaticCellLocator`
locates surface points within about 1.2 × 10⁻⁷ L to allow for float vertices.

The finest active grid records the first surface contact along each link
from fluid to solid. Every STL link must resolve and every edge-connected
shell must supply a contact. The code flags shells supported by only one
layer along any axis. It also checks for surface patches within half a voxel
diagonal of a node surrounded by two layers of the same material.

The solver uses [quadratic Bouzidi bounce-back](https://doi.org/10.1063/1.1399290).
Narrow gaps fall back to linear interpolation or halfway reflection.
A [local mass correction](https://doi.org/10.1103/PhysRevE.97.043305) adds
the incident minus reflected population to the rest population, which
carries zero momentum.

As the effective relaxation time approaches 0.5, the collision factor
approaches −1. Stress can then alternate in sign with little decay.
At each wall-adjacent fluid node the solver averages the newly relaxed
non-equilibrium stress with the previously stored tensor, initially zero.
It does this once per wall step on both grid modes. Density, momentum,
acceleration and wall impulses retain their own time steps. The filter
preserves constant stress but can damp rapid transients and shift mean loads.

### Local refinement

The fixed fine block extends at least 1L upstream, 1.5L downstream and
0.5L to each side of the model. Geometry, angle and preset determine its
bounds. Each base step covers two fine steps. Both grids use the same
velocity scale. Fine lattice shear viscosity is twice the base value.
Each substep follows its own interval on the cubic inlet ramp.

[Grid coupling](../src/Refinement.cpp) interpolates the coarse prediction
onto the fine ghost layer. The end of the step uses this prediction and
the midpoint averages it with the previous boundary. Synchronization
averages eight children per parent in two overlapping layers. Each transfer
rescales the non-equilibrium component. Flux can differ across the
interface, which can [disturb vortices leaving the block](https://arxiv.org/abs/2004.11863).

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

### Flow slices

[Slices](user-guide.md#flow-slices) use the final values of speed |u| in
m/s, gauge pressure in Pa and the same dimensionless curl magnitude
|∇×u|L/U as the streamlines. The display stores these nodal scalars in
single precision. It interpolates speed magnitudes directly, so opposing
velocities do not cancel. Cₚ uses the main run's dynamic pressure.

Sampling uses the fine grid throughout its block, clamping the stencil to
interior centers at its faces. Outside the block the base field includes
the solver's restricted values for interpolation across the interface.
A solid nearest voxel masks the sample. Trilinear weights are normalized
over fluid nodes only. Stagnation points remain visible. A probe samples
the field directly and is independent of texture resolution and color limits.

## Forces and pressure

The [momentum exchange](https://cui.unige.ch/~chopard/CA/aDupuisPhD.pdf#page=95)
on a stationary wall link is the sum of incident and reflected populations
times the incident lattice velocity. The conversion factor to newtons is
`ρ Δx² (U/uₗ)²`, where ρ is physical air density and uₗ is lattice inlet
speed. The lateral axis follows increasing azimuth and the up axis follows
increasing elevation. At vertical incidence the azimuth still sets the
lateral axis.

Divide each mean force by `qS` to obtain Cd, Cl or Cy, with dynamic
pressure `q = ½ρU²` and reference area S. By default S is the projected
area normal to the flow. Built-in shapes have analytic areas. STL models
use a 512 × 512 silhouette independent of the flow grid. The
[lift-to-drag ratio](https://www1.grc.nasa.gov/beginners-guide-to-aeronautics/lift-to-drag-ratio/)
is signed mean lift divided by mean drag and is undefined at zero drag.

With unit inlet density and local density ρₗ in lattice units,
[lattice pressure](https://openlb.gitlab.io/release/content/05_simulation_models.html)
converts to pascals as `p − p∞ = (ρₗ − 1) ρ (U/uₗ)² / 3`.
The [pressure coefficient](https://ocw.mit.edu/courses/2-23-hydrofoils-and-propellers-spring-2007/6f698ed019180565602e04d6a7a71856_kerwin_notes.pdf#page=34)
is `Cₚ = (p − p∞) / q`. At 12 m/s, q is 88.2 Pa, so −44.1 Pa gives Cₚ = −0.5.

Streamlines follow the latest velocity field using midpoint integration
and trilinear interpolation. Extra seeds behind the body reveal recirculation.
The default color represents `|∇×u|L/U`. Midpoint speed sets segment travel
time, including in reverse flow. Playback scales with the square root of
inlet speed, so quadrupling the speed doubles the animation rate.

## Time convergence

The [run length controls](user-guide.md#time-convergence) set the number of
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

Force statistics are stable when the mean and standard deviation each
change by at most 0.01 in coefficient units. A steady flow also requires
peak standard deviation at most 0.01, RMS velocity change at most 0.1%
of U and mass flow mismatch at most 1%. Both comparisons must pass.
These limits use projected area even when the viewer displays coefficients
for a custom area. A short observation can miss slower transients.

The last 2W steps of the completed run define the reported force means,
drag fluctuation and `inAverage` flags. The older window used for comparison
does not enter those loads.

### Drag diagnostics

[Force history](user-guide.md#force-history) retains the original samples.
Each diagnostic uses only the averaging window and triggers a warning
when its measure exceeds both half the drag standard deviation σ and 5%
of the absolute mean drag.

- **Drift** measures the absolute difference between the means of two
  equal halves. Discard an unmatched middle sample. Each half needs at
  least two samples.
- **Alternation** measures the RMS of `(2b − a − c) / 4` over consecutive
  triples of drag samples. The expression cancels linear drift and recovers
  the signed amplitude of a period-two oscillation. At least two triples
  are required.

## Comparing grids

[GridStudyInput::run](../src/GridStudy.hpp) varies only the base resolution.
The completed run supplies one sample. Each additional grid uses the
same geometry, velocity, angles, refinement mode and extension budget.
STL preparation reopens the file, so a change to the normalized vertices
or triangle indices invalidates the comparison. The projected area is
independent of resolution and must agree across the series.

For each component and adjacent pair, calculate |ΔF| in newtons and |ΔC|
in projected-area coefficient units. The [comparison](user-guide.md#comparing-grids)
classifies changes by the magnitude of the preceding coefficient.

- At or above 0.1, divide |ΔC| by the preceding magnitude. A change below
  2% is low, from 2% through 5% moderate and above 5% high.
- Below 0.1, omit the percentage and use absolute limits of 0.002 and 0.005
  with the same boundary rules.

A trend reversal requires opposite signed changes of at least 0.002 each.

The force means retain the [time windows](#time-convergence) of the
individual solves. Statistical stability and steady flow are separate
diagnostics. No order of accuracy or extrapolated continuum value is
inferred from the three samples.

## Angle sweep

[AngleSweep](../src/AngleStudy.hpp) varies one flow angle in degrees.
Each new direction rebuilds the domain in its own flow frame, including
the local refinement block if enabled. The sweep reports forces in those
rotating axes. Each solve starts independently and applies the same
extension budget. Actual durations may differ.

The sweep divides the three mean forces by the same `qS` at every angle.
S comes from the user's reference area or the projected area of the
original main run, even when that direction lies outside the range.
The [time checks](#time-convergence) keep each point's own projected area.
L/D uses the signed mean forces and is absent at zero drag.

## Comparing models

[compareRuns](../src/Comparison.cpp) divides each mean force by `qS`,
using that run's dynamic pressure and the area fixed when saving A.
This applies to both main runs and every matched sweep point. The
original projected areas and convergence checks stay with each sample.

Differences require equal speeds, flow angles, base resolutions, refinement
modes, tunnel dimensions and extension budgets. The actual simulated times
may differ. For sweeps on the same axis, the comparison pairs completed
points with identical azimuth and elevation, without interpolation. The
main runs can differ in the swept angle.

Each difference is `B − A`. The percentage is `100 (B − A) / |A|`.
For a force and its coefficient, omit percentages when the magnitude of
A's coefficient on its own projected area is below 0.1. This follows the
[grid comparison](#comparing-grids) threshold independently of the chosen
reference area. For L/D, apply the same threshold to `|L/D|` of A.
An undefined ratio on either side leaves both changes empty.

## Sphere drag validation

The [validation series](validation.md#sphere-drag-at-low-reynolds-numbers) uses the same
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
The [warning](user-guide.md#grid-and-precision-checks) leaves the time stepping
and reported physical Reynolds number unchanged. Zero speed and cancellation
leave the diagnostic empty.

The [grid checks](user-guide.md#grid-and-precision-checks) use face and edge
neighbours from D3Q19 to test connectivity. Corner contact alone cannot
join two groups of solid nodes. The test only runs after domain validation
has established a fluid layer around the solid mask.

<details>
<summary>Regression tests by numerical change</summary>

These cases run in [FlowTests](../tests/FlowTests.cpp).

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
| Collision | Check the Hermite expansion, stress scaling across grids and damping of a short wave | `Solver.CollisionProjectsMixedMomentsAfterWallFiltering`, `Solver.PeriodicShearWaveDoesNotGrowAtHighReynoldsNumber` |
| Outlet | Preserve uniform flow past the first steady checkpoint on both grids | `Solver.EmptyTunnelStaysSteadyBeyondTheFirstCheckpoint` |
| Accumulation order | Mirroring the flow reverses only the corresponding transverse force | `Solver.MirroredFlowReversesOnlyTheCorrespondingTransverseForce` |
| Grid coupling | Linear density transfer at both fine substeps | `Refinement.TransfersLinearDensityAcrossAllFacesAndHalfSteps` |
| Force sampling | History reproduces reported means | `Solver.ForceHistoryCoversStartupAndReproducesReportedLoads` |
| Pressure statistics | Ignore solids, covered parents and ghost nodes | `Visualization.PressureRangeExcludesSolidNodes`, `Refinement.PressureRangeUsesOnlyActiveFluidNodes` |

</details>

For timing comparisons, record the build configuration, hardware, thread
count, geometry, speed, angles, resolution and refinement setting. Compare
the same workload before and after the change. Check the forces and field
values as well as elapsed time. The sphere comparisons cover drag at the
listed low Reynolds numbers only. They do not establish accuracy for other
shapes, higher Reynolds numbers or local field values.
