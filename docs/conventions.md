# Conventions

These are preferences for AeroLab. The [coding rules](coding-rules.md)
take precedence.

## C++

- Keep the existing `flow` and `flow::lattice` namespaces. Use descriptive
  camelCase constants such as `airDensity`. Short mathematical names work in
  a local formula when their meaning and units are clear.
- Put the matching header first, followed by project, Qt, VTK and standard
  headers. Keep file-local helpers in an anonymous namespace.
- Prefer value types for small data, const references or spans for borrowed
  arrays, and moves for ownership transfer. Reserve shared ownership for
  data with independent consumers, such as a surface shown during a solve.
- Use `const` and `constexpr` where they express a guarantee. Mark results
  `[[nodiscard]]` when ignoring them is likely a mistake. Use `noexcept`
  only when the implementation and its callees support that contract.
- Use `!flag` for negation. Prefer a scoped enum for mutually exclusive modes
  and named options for independent switches. Avoid long positional lists
  of booleans.
- Use `std::optional` for an undefined quantity such as lift-to-drag at zero
  drag. Follow existing core exceptions for invalid data and failed solves.
- Keep allocations, field copies and logging outside per-node loops where
  practical. Measure before adding complexity to a numerical kernel.

## Qt Quick and VTK

- Prefer typed properties and bindings. Emit change notifications when
  corresponding values change. Keep expensive work out of bindings.
- Use `vtkNew` for objects the scope or scene owns directly and
  `vtkSmartPointer` for shared VTK lifetimes. Reuse actors and geometry
  when changing visibility, colors or animation.
- Give a new feature its own module or interface when it needs an independent
  lifetime, dependency or implementation. Keep related tests together in
  the existing test targets when their runtime requirements match.
