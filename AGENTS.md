# Working on AeroLab

Read the [coding rules](docs/coding-rules.md) before editing. The
[conventions](docs/conventions.md) are preferences. Keep changes local to
the behavior being changed and follow the surrounding code.

| Task | Start here |
|---|---|
| Locate an owner, dependency or thread boundary | [Architecture](docs/architecture.md) |
| Change geometry, the solver or field processing | [Numerical model](docs/numerical-model.md) |
| Build, run tests or update translations | [Build instructions](README.md#building-and-testing) |

Inspect callers and relevant tests before changing a contract. Run the
affected tests and report what was verified and what could not be run.
Use `clang-format --dry-run --Werror` on changed C++ files.

## Documentation

Write shared documentation and code comments in English. Keep one source
for each rule and use relative links. Keep local paths out of shared guidance.

Update the architecture notes when ownership or dependencies change. Update
the numerical notes when field layout, units or solver assumptions change.
Keep user-visible behavior, build steps and reference results in the README.
Document non-obvious contracts at their declarations, including borrowed
lifetimes, cancellation and units.
