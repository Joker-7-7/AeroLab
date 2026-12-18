# Coding rules

These rules apply to new and changed code. For choices left open here, see
the [conventions](conventions.md).

## Interfaces and dependencies

- Use C++20 and the repository's [clang-format configuration](../.clang-format).
  Use `.hpp` and `.cpp`, UpperCamelCase for types, camelCase for functions and
  public fields, and a trailing underscore for private data members.
- Keep `FlowCore` usable with `BUILD_GUI=OFF`. Keep Qt out of the core and
  VTK out of its public API. Declare dependencies on the CMake target that
  uses them and expose only those needed by consumers.
- Keep numerical decisions in the core. UI adapters handle unit conversion,
  scheduling and presentation. Preserve the [ownership boundaries](architecture.md).
- Validate input before indexing fields or passing data to a library.
  Report invalid inputs and failed operations explicitly. Keep cancellation
  distinct from failure and from a completed run with zero speed.

## Ownership and threading

- Use RAII. Make borrowing explicit and keep borrowed data within its lifetime.
  A parent-owned QObject must have a single owner. Use VTK lifetime wrappers
  for owned VTK objects.
- Keep simulation work off the GUI thread. Publish properties on the GUI
  thread and update the VTK scene on the scene graph thread. A queued update
  must check that its run is still current before changing the view.
- Share immutable data across threads or transfer ownership. Do not retain
  a solver preview after its callback returns.
- Use stable error codes across the UI boundary. Translate user-facing text
  in QML with `qsTr()` and update the [Russian catalog](../qml/translations/qml_ru.ts).

## Numerical changes and tests

- Document units, coordinate frames, precision choices and the reasons for
  non-obvious constants or tolerances. Preserve the [field layout](numerical-model.md#field-layout).
- For parallel loops, identify which iteration owns each write and how
  reductions combine values. Check affected invariants when changing
  precision, evaluation order or thread scheduling.
- Test observable behavior with independently derived expectations. Include
  the boundary or failure case that could change the result. Cover both
  grid modes for changes to shared field processing.
- Back performance claims with comparable Release measurements and check
  numerical accuracy on the same inputs.
