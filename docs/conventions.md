# Conventions

These are preferences for AeroLab. The [coding rules](coding-rules.md)
take precedence. Use these examples for new work and leave unrelated
code in its current style.

## C++

- Name files after their main type or responsibility, as in `FlowView.hpp`
  and `Geometry.cpp`. Use `#pragma once` and keep implementation details in
  the source file.
- Keep the existing `flow` and `flow::lattice` namespaces. Use descriptive
  camelCase constants such as `airDensity`. Short mathematical names work in
  a local formula when their meaning and units are clear.
- Put the matching header first, followed by project, Qt, VTK and standard
  headers. Separate groups with a blank line. Keep file-local helpers in
  an anonymous namespace.
- Use a `struct` for data with independent fields. Use a class when
  operations must preserve an invariant. Prefer the rule of zero so
  members handle cleanup, copying and moves.
- Pass small types such as `flow::Vec3` by value. For larger read-only inputs,
  use `const T&` for an object and `std::span<const T>` for a contiguous
  sequence. Return a result by value. Group related outputs in a named type.
- Prefer direct members, then `std::unique_ptr` for exclusive dynamic
  ownership. Reserve `std::shared_ptr<const T>` for independent readers
  such as the solver and the [render snapshot](../src/Scene.hpp).
- Use `const` and `constexpr` where they express a guarantee. Mark results
  `[[nodiscard]]` when ignoring them is likely a mistake. Use `noexcept`
  only when the implementation and its callees support that contract.
- Use `!flag` for negation. Prefer a scoped enum for mutually exclusive modes
  and named options for independent switches. Avoid long positional lists
  of booleans.
- Follow existing core exceptions for invalid data and failed solves.
  Use `std::optional` for a result that may legitimately be absent, as in
  the [example below](#an-optional-result-in-qml).

The [C++ Core Guidelines](https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines)
explain parameter passing (F.16, F.20), class defaults (C.20), resource
ownership (R.1, R.20), escaping lambdas (F.53) and callbacks under locks (CP.22).

## QML style

- Name component files in UpperCamelCase. Use lower camelCase for IDs,
  properties, signals and functions. Use four spaces, put the opening
  brace on the declaration line and give each binding its own line in
  multiline objects.
- Follow the [Qt declaration order](https://doc.qt.io/qt-6/qml-codingconventions.html)
  where practical. Start with `id`, then properties, signals, functions,
  bindings and children. Qualify references to enclosing objects by ID,
  as in `text: metric.title` in [Metric.qml](../qml/Metric.qml).
- Keep a single owner for each editable value. Bind the control to that
  value and send edits back from a user event such as `onMoved`. Use
  `readonly property` for derived state. A programmatic refresh should
  leave the edit handler idle.
- Follow [FlowView](../src/FlowView.hpp) when exposing a new
  [C++ API to QML](https://doc.qt.io/qt-6/qtqml-cppintegration-exposecppattributes.html).
  Use `Q_INVOKABLE` for actions and on-demand snapshots. Expose modes
  with `Q_ENUM` so QML can refer to names such as `FlowView.UniformGrid`.
- Use concrete types for scalar properties. Reserve `var` for data such
  as a result map or heterogeneous rows. Give handler parameters names,
  use `const` for JavaScript locals and `let` for reassignment. Extract a
  repeated expression into a small named function.
- Keep a local visual detail inline. Extract a component when it has a
  useful interface of its own. Start with a Qt Quick Controls Basic type
  for interactive elements so keyboard and focus behavior are available.
  Give custom controls an [accessible name](https://doc.qt.io/qt-6/accessible-qtquick.html)
  as in [ShapeButton.qml](../qml/ShapeButton.qml).

## An optional result in QML

At zero drag, [the solver](../src/Solver.cpp) leaves `Result::liftToDrag`
empty. A lift of zero with nonzero drag gives a valid ratio of zero.
[FlowView::calculate](../src/FlowView.cpp) tests the optional itself.

```cpp
if (r.liftToDrag)
{
    values.insert("liftToDrag", *r.liftToDrag);
}
```

The metric in [Main.qml](../qml/Main.qml) uses the same key.

```qml
value: root.format(root.numbers.liftToDrag, 3)
```

The formatter displays `—` for an absent key and formats zero as a number.
Using `value_or(0)` or a JavaScript truthiness check would lose that
distinction. See `Solver.ZeroAndInvalidSpeed` in [FlowTests](../tests/FlowTests.cpp)
and `Viewer.Window` in [ViewerTests](../tests/ViewerTests.cpp).

## Performance and organization

- Keep allocations, field copies and logging outside per-node loops where
  practical. Measure before adding complexity to a numerical kernel.
- Keep expensive work out of frequently evaluated bindings. Check their
  cost in the [QML Profiler](https://doc.qt.io/qt-6/qtquick-performance.html).
  Request large snapshots on demand. For example, the force chart only
  calls `forceSeries()` while the plot is visible and data is available.
- Use `vtkNew` for objects the scope or scene owns directly and
  `vtkSmartPointer` for shared VTK lifetimes. Reuse actors and geometry
  when changing visibility, colors or animation.
- Give a new feature its own module or interface when it needs an independent
  lifetime, dependency or implementation. Keep related tests together in
  the existing test targets when their runtime requirements match.
