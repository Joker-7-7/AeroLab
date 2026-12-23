# Working on AeroLab

Read the [coding rules](docs/coding-rules.md) before editing. They apply
equally to handwritten and generated code. The [conventions](docs/conventions.md)
are preferences. Follow nearby code where the rules leave a choice open.

| Task | Start here |
|---|---|
| Locate an owner, dependency or thread boundary | [Architecture](docs/architecture.md) |
| Change geometry, the solver or field processing | [Numerical model](docs/numerical-model.md) |
| Change a Qt property, control or binding | [Qt and QML rules](docs/coding-rules.md#qt-and-qml) |
| Build, run tests or update translations | [Build instructions](README.md#building-and-testing) |

## Writing and generating code

1. Identify the observable change and what must stay the same. Find the
   owner, a similar implementation, its callers and the relevant tests.
   For a bug, trace the failing input to the first incorrect decision.
2. Verify signatures, QML types, result keys and build targets in the
   source and [CMake](CMakeLists.txt). Check unfamiliar APIs against
   the supported library versions. State any unresolved assumption.
3. Reuse an existing helper or control when it fits. Keep the diff local.
   Justify a new dependency or abstraction with a concrete need. Edit the
   inputs to code generators and leave build outputs alone.
4. Review the actual diff against the original scenario. Trace a changed
   contract through its consumers, including QML, CSV and tests where
   applicable. See the [optional result example](docs/conventions.md#an-optional-result-in-qml).
   Keep unrelated edits and formatting out of the patch.

## Verification

- Build affected targets and run the [relevant tests](docs/architecture.md#test-boundaries).
  Check that CTest selected the intended cases. For documentation alone,
  verify links, examples and referenced names.
- Run `clang-format --dry-run --Werror` on changed C++ files.
- For QML changes, inspect [qmllint](https://doc.qt.io/qt-6/qtqml-tooling-qmllint.html)
  diagnostics when available. Standalone `qmllint` may report an unresolved
  `AeroLab` import because `FlowView` is registered at runtime. Check the
  affected interaction in `ViewerTests` and look for new QML warnings.
- Report the behavior changed, checks run, failures, skipped checks and
  remaining risks. Keep measured results separate from estimates.

## Documentation

Write shared documentation and code comments in English. Keep one source
for each rule and use relative links. Keep local paths out of shared guidance.

Update the architecture notes when ownership or dependencies change. Update
the numerical notes when field layout, units or solver assumptions change.
Keep user-visible behavior, build steps and reference results in the README.
Document non-obvious contracts at their declarations, including borrowed
lifetimes, cancellation and units.
