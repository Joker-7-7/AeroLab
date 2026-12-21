# AeroLab architecture

The [CMake targets](../CMakeLists.txt) define the dependency boundaries.
`AeroLab` links to `FlowUi`, which links to `FlowCore`. With
`BUILD_GUI=OFF`, the core and its tests build without Qt. Geometry still
requires VTK.

| Owner | Responsibility |
|---|---|
| [Flow.hpp](../src/Flow.hpp) | Simulation inputs, grids, fields, derived results and the synchronous API |
| [Geometry.cpp](../src/Geometry.cpp) | Validate settings, build the surface and grid masks, resolve wall intersections and compute projected area |
| [Solver.cpp](../src/Solver.cpp), [Lattice.hpp](../src/Lattice.hpp) | Advance the flow, accumulate forces, extract fields and calculate result statistics |
| [Refinement.cpp](../src/Refinement.cpp) | Transfer populations between the base and fine grids |
| [Streamlines.cpp](../src/Streamlines.cpp) | Sample fields and trace streamlines |
| [FlowView.cpp](../src/FlowView.cpp) | Adapt QML inputs, schedule and cancel work, publish results and export force history |
| [ForceChart.qml](../qml/ForceChart.qml) | Plot a snapshot of the completed force history and select visible samples and components |
| [Scene.cpp](../src/Scene.cpp) | Own the VTK rendering state, apply display options and control the camera |
| [Main.cpp](../src/Main.cpp), [Main.qml](../qml/Main.qml) | Start Qt, register the view and compose the interface |

## One simulation

1. On the GUI thread, `FlowView::simulate` converts millimeters to meters
   and maps `GridMode` to the solver's refinement setting. It cancels the
   previous request and queues the new settings and stop token by value
   before emitting `statusChanged`. A signal handler can synchronously
   start a replacement run. The view's pool runs one job at a time.
2. The worker calls `prepare`, `solve` and `trace`. The solver can use OpenMP
   internally. Progress callbacks run synchronously. A preview field is
   borrowed for the callback, so the worker traces it before returning.
3. The worker queues updates to the GUI thread. Each update checks its own
   stop token on delivery. An earlier calculation can finish before its
   queued events arrive. Destruction requests cancellation, clears pending
   jobs and waits for the active worker to stop using the view.
4. The GUI publishes properties and sends snapshots to the scene graph
   through `dispatch_async`. [Snapshot](../src/Scene.hpp) shares immutable
   surfaces and lines. The scene owns its VTK actors and renderers.

The GUI thread owns the completed force history. Opening the plot calls
`FlowView::forceSeries` to copy the same samples used for CSV into columns.
The first sample marked `inAverage` sets the start of the displayed window.
Closing the plot releases this copy. The solver owns the drift diagnostic
and the [time convergence checks](numerical-model.md#time-convergence).
The view passes the selected extension budget with the run settings and
publishes the final measurements, limits and stopping status together.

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

## Test boundaries

[FlowTests](../tests/FlowTests.cpp) exercises geometry, the solver, refinement
and field processing. [ViewerTests](../tests/ViewerTests.cpp) covers Qt and
VTK integration, including replacement runs, localization and rendering.
The latter requires a graphical session.
