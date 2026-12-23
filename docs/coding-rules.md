# Coding rules

These rules apply to new and changed code. Use the [conventions](conventions.md)
for style choices and the [workflow](../AGENTS.md#writing-and-generating-code)
for implementation and verification.

## Interfaces and dependencies

- Target C++20 without compiler extensions. Respect the minimum versions in
  [CMake](../CMakeLists.txt), currently Qt 6.5 for the viewer and VTK 9.3.
  Keep the serial path working when OpenMP is unavailable.
- Keep `FlowCore` usable with `BUILD_GUI=OFF`. Keep Qt out of the core and
  VTK out of its public API. Declare dependencies on the CMake target that
  uses them and expose only those needed by consumers.
- Keep numerical decisions in the core. `FlowView` converts UI units,
  schedules work and publishes results. QML owns interaction and formatting.
  `Scene` owns rendering. Follow the [ownership boundaries](architecture.md)
  when extending an existing feature.

## C++ contracts

- Use `.hpp` and `.cpp` with the repository's [clang-format configuration](../.clang-format).
  Use UpperCamelCase for types and enum values, camelCase for functions and
  public fields, and a trailing underscore for private data members.
- Make headers self-contained. Include what each file uses and keep
  `using namespace` out of headers. Mark overrides with `override`.
- Initialize state before use. Validate QML arguments and file data before
  passing them to libraries, including in release builds. Check finiteness
  and range before narrowing numbers. Check for overflow before multiplying
  dimensions and for bounds before indexing fields.
- Report invalid inputs and failed operations explicitly. Handle core
  exceptions inside worker tasks and [Qt callbacks](https://doc.qt.io/qt-6/exceptionsafety.html).
  Check open, write and commit results when exporting files. Keep cancellation
  distinct from failure and from a completed run with zero speed.

## Ownership and threading

- Use RAII. Treat raw pointers, references and spans as borrows. Keep the
  owner alive and the storage valid for every use. Never put a parent-owned
  `QObject` in an owning smart pointer. Use VTK wrappers for owned VTK objects.
- Run simulations off the GUI thread. Capture job inputs by value, move
  ownership or share immutable data. Never capture a local by reference
  if the task can outlive it.
- Consume a [solver preview](../src/Flow.hpp) within its callback.
  Queue the derived lines, never a pointer or span into the preview.
- Give lambda connections a [Qt context object](https://doc.qt.io/qt-6/signalsandslots.html).
  Check the lifetime of every other capture separately. If a job captures
  `this`, ensure shutdown stops its access before members are destroyed.
- Publish properties on the GUI thread. Capture the run's stop token when
  scheduling work. Use [FlowView::post](../src/FlowView.cpp) to check it
  again on delivery. A replacement can start while an update is queued.
- Finish related state changes before emitting signals. Release locks
  before calling external callbacks or emitting signals. A synchronous
  `statusChanged` handler can start another simulation.
- Access the view's VTK objects only on the scene graph thread through
  [QQuickVTKItem](https://vtk.org/doc/nightly/html/classQQuickVTKItem.html)
  callbacks. Dispatch snapshots by value and restore current display state
  in `initializeVTK` when the scene is recreated.

## Qt and QML

- Expose observable state through [Qt properties](https://doc.qt.io/qt-6/properties.html).
  Use `Q_PROPERTY` with `CONSTANT` for values fixed over the object's lifetime
  and `NOTIFY` for changing values. Emit a notification only when at least
  one property it covers has changed. Keep getters free of side effects.
- Give reusable components explicit inputs with typed `required property`
  declarations where a value is mandatory. Declare the roles a delegate
  consumes, including `index` or `modelData` when needed. Avoid implicit
  access to IDs in the caller.
- Keep [bindings](https://doc.qt.io/qt-6/qtqml-syntax-propertybinding.html)
  free of side effects and cycles. Handle user actions in signal handlers.
  Assigning a value in JavaScript removes an existing binding. Update its
  source when the target must keep following it.
- Let a [Qt Quick layout](https://doc.qt.io/qt-6/qtquicklayouts-overview.html)
  set the geometry of its managed children. Use implicit sizes and
  `Layout.*` hints on those children. Keep anchors inside the child or
  on an outer item whose geometry the layout does not manage.
- Pass stable error codes to QML and map solver errors in
  [FlowError.qml](../qml/FlowError.qml). Use `qsTr()` with English literals
  and [placeholders](https://doc.qt.io/qt-6/i18n-source-translation.html)
  for translated messages. Use the selected locale for display and keep
  CSV output independent of the UI language.
- Add new UI files to `qml_files` in [CMake](../CMakeLists.txt) so the app,
  viewer tests and translation tools see them. Keep runtime type registration
  in [Main.cpp](../src/Main.cpp) and [ViewerTests.cpp](../tests/ViewerTests.cpp)
  in sync. [Update the Russian catalog](../README.md#building-and-testing)
  when source strings or translation contexts change.

## Numerical changes and tests

- Document units, coordinate frames, precision choices and the reasons for
  non-obvious constants or tolerances. Preserve the [field layout](numerical-model.md#field-layout).
- For parallel loops, identify which iteration owns each write and how
  reductions combine values. Check affected invariants when changing
  precision, evaluation order or thread scheduling.
- Test observable behavior with independently derived expectations. Include
  the boundary or failure case that could change the result. Cover both
  grid modes for changes to shared field processing. Justify changes to
  reference values or tolerances independently of the new code's output.
- For asynchronous changes, exercise the affected cancellation, replacement
  or shutdown path. Wait for an observable condition with a timeout. A
  fixed delay cannot establish completion.
- `FlowTests` uses GoogleTest discovery. Add each new `ViewerTests` case
  to the explicit [CTest list](../CMakeLists.txt) under `BUILD_GUI`.
- Back performance claims with [comparable Release measurements](numerical-model.md#precision-and-regression-checks)
  and check numerical accuracy on the same inputs.
