# AeroLab architecture

The [CMake targets](../CMakeLists.txt) define the dependency boundaries.
`AeroLab` links to `FlowUi`, which links to `FlowCore`. With
`BUILD_GUI=OFF`, the core, `FlowValidation`, the optional `FlowStability`
experiment and the core tests build without Qt. Geometry still requires VTK.

| Owner | Responsibility |
|---|---|
| [Flow.hpp](../src/Flow.hpp) | Simulation inputs, grids, fields, derived results and the synchronous API |
| [Geometry.cpp](../src/Geometry.cpp) | Validate settings, build the surface and grid masks, resolve wall intersections and compute projected area |
| [Solver.cpp](../src/Solver.cpp), [Lattice.hpp](../src/Lattice.hpp) | Advance the flow, accumulate forces, extract fields and calculate result statistics |
| [GridStudy.cpp](../src/GridStudy.cpp) | Reuse a completed case, run additional grids sequentially and compare mean loads |
| [AngleStudy.cpp](../src/AngleStudy.cpp) | Validate the angle range and normalize each point on a fixed area |
| [Comparison.cpp](../src/Comparison.cpp) | Check run settings, match sweep directions and calculate A/B differences |
| [Validation.cpp](../src/Validation.cpp) | Define the sphere cases, run one case, compare drag and serialize completed results |
| [Validate.cpp](../src/Validate.cpp) | Run the full series from the command line and write CSV to standard output |
| [Stability.cpp](../tests/Stability.cpp) | Export [wave and tunnel diagnostics](validation.md#long-runs-at-high-reynolds-number) using the [same controls as FlowTests](../tests/StabilityFixture.hpp) |
| [Refinement.cpp](../src/Refinement.cpp) | Transfer populations between the base and fine grids |
| [Streamlines.cpp](../src/Streamlines.cpp) | Sample fields and trace streamlines |
| [Slice.cpp](../src/Slice.cpp) | Store final display scalars and sample planes in the flow frame |
| [FlowView.cpp](../src/FlowView.cpp) | Adapt QML inputs, schedule and cancel work, publish results and export CSV files |
| [GridReport.qml](../qml/GridReport.qml) | Plot coefficients, display force changes and surface warnings for a completed comparison |
| [AngleReport.qml](../qml/AngleReport.qml) | Plot the angle sweep and drag polar, select points and show diagnostics |
| [ComparisonReport.qml](../qml/ComparisonReport.qml) | Show the two main results, their diagnostics and differences |
| [ValidationTable.qml](../qml/ValidationTable.qml) | Show reference values, active case progress and separate checks for steady flow and drag agreement |
| [ForceChart.qml](../qml/ForceChart.qml) | Plot a snapshot of the completed force history and select visible samples and components |
| [Scene.cpp](../src/Scene.cpp) | Own the VTK rendering state, apply display options and control the camera |
| [Main.cpp](../src/Main.cpp), [Main.qml](../qml/Main.qml) | Start Qt, register the view and compose the interface |

Both the viewer and its tests call `FlowView::configureGraphics` before
constructing `QGuiApplication`. It selects the Qt Quick backend through
VTK, then applies the [OpenGL version](../README.md#building-and-testing)
to the default surface format while preserving VTK's framebuffer settings.

[FlowView](../src/FlowView.hpp) exposes the core's shape identifiers to
QML as an enum. The density label and uniform grid dimensions use its
constant properties backed by `flow::airDensity` and `flow::TunnelSize`.

## One simulation

1. On the GUI thread, `FlowView::simulate` converts millimeters to meters
   and maps `GridMode` to the solver's refinement setting. It cancels the
   previous request and queues the new settings and stop token by value
   before notifying observers. Replacing a run at zero progress can leave
   all exposed properties unchanged, in which case no signal is needed.
   A `statusChanged` handler can synchronously start a replacement run.
   The view's pool runs one job at a time.
2. The worker calls `prepare`, `solve` and `trace`. The solver can use OpenMP
   internally. Progress callbacks run synchronously. A preview field is
   borrowed for the callback, so the worker traces it before returning.
3. The worker queues updates to the GUI thread. Each update checks its own
   stop token on delivery. An earlier calculation can finish before its
   queued events arrive. Destruction requests cancellation, clears pending
   jobs and waits for the active worker to stop using the view.
4. The GUI publishes properties and sends snapshots to the scene graph
   through `dispatch_async`. [Snapshot](../src/Scene.hpp) shares immutable
   surfaces, lines and the final slice field. The scene owns its VTK actors and renderers.

The GUI thread owns the completed force history. Opening the plot calls
`FlowView::forceSeries` to copy the same samples used for CSV into columns.
The first sample marked `inAverage` sets the start of the displayed window.
Closing the plot releases this copy. The solver owns the drift diagnostic
and the [time convergence checks](numerical-model.md#time-convergence).
The view passes the selected extension budget with the run settings and
publishes the final measurements, limits and stopping status together.

## Comparing grids

After a positive-speed solve the view keeps a [GridStudyInput](../src/GridStudy.hpp)
with the original settings, a scalar summary and a shared immutable surface.
The same worker pool runs the comparison with a new stop token. Each
additional solve releases its domain and fields before the next one starts.
The worker reports progress for the active grid and posts only the complete
comparison. It never replaces the scene or the original force history.

The GUI holds the [grid comparison](numerical-model.md#comparing-grids)
until the next simulation. Cancelling a comparison invalidates its queued
updates. Replacing the main run also discards the input and comparison.

## Sweeping angles

The [angle sweep](numerical-model.md#angle-sweep) shares the completed
run's `GridStudyInput` with grid comparisons. Both use `sample` to reuse
the original point or solve a new one and verify STL geometry. The view
runs one sweep at a time on the same pool, mutually exclusive with grid
comparison and validation. Each completed row is posted with its stop
token. Only published rows count toward resume. The GUI retains them
until the next main simulation or a replacement sweep. The original scene
and history stay intact.

## Comparing models

On the GUI thread, `FlowView::pinBaseline` copies the current settings,
original grid sample and published sweep points into a
[RunSnapshot](../src/Comparison.hpp). The view stores A and its reference
area independently of `GridStudyInput`. Replacing or cancelling the main run
can release the old surface, fields and force history while A remains
available until replaced, cleared or the view is destroyed.

The dialog and CSV export call [compareRuns](numerical-model.md#comparing-models)
on demand with A and the completed current run B. Neither action schedules
a solve. The overlay supplies two matched lists to `AngleReport.qml`.

## Validating sphere drag

The GUI and command line use the same [case catalog and CSV format](../src/Validation.hpp).
Each call to `validateSphere` owns its domain and fields and returns a scalar
comparison. No geometry, field or reference area comes from the main simulation.

`FlowView::startValidation` runs the cases in order on the existing worker
pool. Each completed row is queued to the GUI thread with the series stop
token. Cancellation discards pending updates and preserves the rows already
published. The next run starts at the first missing row. Starting again
after a full series clears all rows. Closing the application drops the cache.

## Display options

QML binds the independent toggles to `linesVisible`, `gridVisible`,
`animationEnabled`, `forcesVisible` and `resultantVisible`. Color buttons
select one `lineColor` mode. On `displayChanged`, the view sends a copy of
the current `Display` options to the scene. The same options apply to new
snapshots and to a recreated scene. Changing them preserves the current
simulation and force history.

The core determines which nodes contribute to the pressure range. The view
chooses the symmetric display limit. The scene applies the color map.
See the [field layout](numerical-model.md#field-layout) for the selection rules.

Only the completed positive-speed main run builds a [slice field](../src/Slice.hpp)
on the worker. It owns the grid masks and three floats per node. Previews,
study rows and pinned comparisons do not retain slices. The scene updates
a plane texture when the field, plane, offset or color changes. To probe a
point, the scene inverts the parallel projection of the two plane edges.
The GUI checks the request number before displaying the reply. A newer
probe, display change, camera preset or snapshot invalidates pending replies.

## Test boundaries

[FlowTests](../tests/FlowTests.cpp) exercises geometry, the solver, refinement
and field processing. [ViewerTests](../tests/ViewerTests.cpp) covers Qt and
VTK integration, including replacement runs, localization and rendering.
The latter requires a graphical session.

## Packaging and releases

[CI](../.github/workflows/ci.yml) archives the project and GoogleTest once
per run. The [platform jobs](../.github/workflows/test.yml) build and test
Windows x64 and macOS arm64 packages from the same sources. See the workflow
for toolchain versions and the [VTK configuration](../.github/ci/vtk.cmake)
for enabled modules. Successful builds keep artifacts for seven days.

Both ZIP packages include the Nozzle and Manta STL models.

- The [Windows ZIP](../.github/ci/package.ps1) includes the runtime DLLs
  and plugins. The [portable launcher](../.github/ci/portable.nsi)
  extracts the same files into a temporary directory for each run and
  removes them on normal exit.
- The [macOS script](../.github/ci/package-macos.sh) bundles Qt and VTK,
  verifies the ad hoc signature and launches the unpacked app with the
  build-time libraries unavailable.

To publish, update the version in [CMakeLists.txt](../CMakeLists.txt),
commit it and push an annotated `vMAJOR.MINOR.PATCH` tag with release notes.
Only a version tag push triggers [publication](../.github/workflows/publish.yml)
after both platforms pass. GitHub generates notes for lightweight tags.
The [release](https://github.com/Joker-7-7/AeroLab/releases) contains the
three packages and `SHA256SUMS.txt`. Manual runs only build and test packages.
