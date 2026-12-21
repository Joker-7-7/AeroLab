# Numerical model in the code

The README describes the [equations and boundary conditions](../README.md#numerical-model)
and reports [grid sensitivity](../README.md#grid-sensitivity). The contracts
below explain how to interpret the data in [Flow.hpp](../src/Flow.hpp).

## Units and frames

| Quantity | Representation |
|---|---|
| `Settings::size`, `Domain::length` | Meters |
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
| Wall reflection | Mass balance and transferred momentum | `Solver.WallInterpolationConservesMassAndTransfersMomentum` |
| Accumulation order | Mirroring the flow reverses only the corresponding transverse force | `Solver.MirroredFlowReversesOnlyTheCorrespondingTransverseForce` |
| Grid coupling | Linear density transfer at both fine substeps | `Refinement.TransfersLinearDensityAcrossAllFacesAndHalfSteps` |
| Force sampling | History reproduces reported means | `Solver.ForceHistoryCoversStartupAndReproducesReportedLoads` |
| Pressure statistics | Ignore solids, covered parents and ghost nodes | `Visualization.PressureRangeExcludesSolidNodes`, `Refinement.PressureRangeUsesOnlyActiveFluidNodes` |

For timing comparisons, record the build configuration, hardware, thread
count, geometry, speed, angles, resolution and refinement setting. Compare
the same workload before and after the change. Check the forces and field
values as well as elapsed time. The reference cases measure sensitivity
to discretization. Experimental validation remains open.
