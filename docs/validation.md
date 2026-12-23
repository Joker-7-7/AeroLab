# Validation and grid sensitivity

[Run the checks in AeroLab](user-guide.md#validating-sphere-drag)
· [Reproduce the CSV](#reproduce-the-csv)
· [Grid sensitivity](#grid-sensitivity)
· [Local refinement](#local-refinement)

## Sphere drag at low Reynolds numbers

The standard tunnel overpredicted the measured drag coefficient in all
three cases. At Re = 101, widening the tunnel reduced the error from
**18.88% to 11.29%** at the same resolution. Increasing the resolution in
the wider tunnel reduced it further to **7.67%**. Only this last case met
both the steady flow criteria and the project's ±10% screening band.
The band is a diagnostic threshold, independent of experimental uncertainty.

The references at Re = 50.6, 101 and 163 come from
[Roos and Willmarth (1971), table 1](https://doi.org/10.2514/3.6164).
The Re = 100 controls use the
[Schiller–Naumann correlation](https://mfix.netl.doe.gov/doc/mfix-exa/guide/latest/tutorials/fluid/steady-flow-around-sphere.html),
`Cd = 24/Re × (1 + 0.15 Re^0.687)`. AeroLab varies diameter D at a fixed
speed U of 0.1 m/s to match Re. The tunnel differs from the experimental
apparatus.

These local Release runs use N uniform cells per diameter. Tunnel dimensions
are multiples of D. The elapsed time `tU/D` counts how many diameters the
inlet flow would travel. Positive errors indicate excess drag.

| Re | N | Tunnel | tU/D | Reference Cd | Solver Cd | Error | Steady |
|---:|---:|:---:|---:|---:|---:|---:|:---:|
| 50.6 | 10 | 8 × 4 × 4 | 23.92 | 1.5800 | 1.8072 | +14.38% | No |
| 101 | 10 | 8 × 4 × 4 | 23.92 | 1.0800 | 1.2840 | +18.88% | Yes |
| 163 | 10 | 8 × 4 × 4 | 23.92 | 0.8790 | 1.0545 | +19.96% | Yes |
| 100 | 10 | 8 × 4 × 4 | 6.00 | 1.0917 | 1.3096 | +19.96% | No |
| 100 | 10 | 8 × 4 × 4 | 23.92 | 1.0917 | 1.2897 | +18.13% | Yes |
| 100 | 14 | 8 × 4 × 4 | 23.96 | 1.0917 | 1.2414 | +13.71% | Yes |
| 100 | 10 | 12 × 4 × 4 | 23.92 | 1.0917 | 1.2711 | +16.43% | Yes |
| 100 | 10 | 8 × 8 × 8 | 23.92 | 1.0917 | 1.2073 | +10.58% | Yes |
| 101 | 10 | 8 × 8 × 8 | 23.92 | 1.0800 | 1.2019 | +11.29% | Yes |
| 101 | 14 | 8 × 8 × 8 | 23.96 | 1.0800 | 1.1628 | +7.67% | Yes |

At Re = 50.6 the mass flow mismatch reached 1.10%. In the short Re = 100
run, velocity changed by 1.48% and the mean force coefficient by 0.015.
Both cases failed the [steady flow checks](numerical-model.md#time-convergence).
Passing those checks alone says little about agreement with measurements.

### Reproduce the CSV

[Build the current source](../README.md#building-and-testing) with or
without the GUI. Run the validation from the repository root in PowerShell.

```powershell
& .\build\Release\FlowValidation.exe > .\build\sphere-validation.csv
```

The [ten cases](../src/Validation.cpp) use the
[prescribed durations](numerical-model.md#sphere-drag-validation) even
if the flow settles early. Progress goes to standard error. The program
writes the CSV to standard output once all cases finish. Exit code 0 means
the report was generated. Check `relative_error_pct`, `within_band` and
`steady` to assess agreement. A calculation or output error returns 1.

## Grid sensitivity

These fixed-duration runs use 12 m/s and zero angles. The 500 mm sphere
has a projected area of 0.19635 m² and Re = 400,000, far above the
experimental comparisons above. The [nozzle](../examples/Nozzle.stl)
has a largest dimension of 1 m and a projected area of 0.68143 m².

| Preset | Uniform grid | Sphere drag | Sphere Cd | Nozzle drag |
|---|---|---:|---:|---:|
| Fast | 80 × 40 × 40 | 11.51 N | 0.665 | 66.68 N |
| Medium | 112 × 56 × 56 | 10.10 N | 0.583 | 61.87 N |
| Fine | 160 × 80 × 80 | 9.32 N | 0.538 | 59.17 N |

Sphere drag changes by 19.1% from Fast to Fine and 7.8% from Medium to
Fine. These differences measure sensitivity to resolution. They provide
no estimate of the error against experiment.

The nozzle throat spans only 3.6 cells on Fast and 7.2 on Fine.
`Geometry.NozzleThroatFollowsStlAcrossGrids` checks wall intersections
against the 48-sided bore. Flow rates through the bore remain unvalidated.

## Local refinement

The refined runs add a fine block around the model. Their node counts include
the entire base grid and the fine grid with its ghost layer. L is the largest
model dimension. The last two columns give the standard deviation of drag
over the averaging window.

| Preset | Cells per L near wall | Stored nodes | Sphere Cd | Nozzle Cd | Sphere σ | Nozzle σ |
|---|---:|---:|---:|---:|---:|---:|
| Fast | 10 | 128,000 | 0.665 | 1.109 | 0.064 N | 0.663 N |
| Fast with local refinement | 20 | 255,008 | 0.541 | 0.952 | 0.091 N | 1.712 N |
| Fine | 20 | 1,024,000 | 0.538 | 0.984 | 0.104 N | 1.767 N |
| Medium with local refinement | 28 | 687,632 | 0.507 | 0.954 | 0.165 N | 4.882 N |
| Fine with local refinement | 40 | 1,978,808 | 0.512 | 0.819 | 0.132 N | 4.399 N |

Refined Fast and uniform Fine have the same wall spacing. Their drag
coefficients differ by 0.6% for the sphere and 3.3% for the nozzle.
Sphere drag varies non-monotonically with refinement. Nozzle drag drops
14.2% from refined Medium to refined Fine. Check more than one resolution
when comparing small differences in force.

<details>
<summary>Historical solver comparisons and alternating drag</summary>

The earlier sphere baseline used halfway reflection and voxel area.
Fast, Medium and Fine gave 16.93, 14.48 and 12.23 N of drag
(Cd = 0.960, 0.825 and 0.702). The Fast to Fine change fell from
27.8% to 19.1% after introducing interpolated reflection, wall
stabilization and analytic projected area together.

For a separate 15 mm sphere at 0.1 m/s (Re = 100),
`Solver.LaminarSphereDragImprovesOverHalfwayReflection` compares wall
treatments on Fast with the same analytic area. Cd falls from 1.533
to 1.310 with interpolation. The correlation gives 1.092.

For a 1 × 0.5 × 0.4 m box at 12 m/s and zero angles on refined Fast,
`6b94df7` gave mean drag of 34.683 N on odd substeps and −3.347 N on even
substeps. With the updated ramp, coupling and wall stabilization the means
are 15.206 and 15.205 N. Overall drag changed from 15.668 to 15.205 N and
σ from 19.084 to 0.046 N. Both runs averaged 724 samples. The built-in box
and its binary STL equivalent gave the same result.

Uniform Fine has the same 50 mm wall spacing. Its box drag changed from
15.692 to 15.601 N and σ from 0.332 to 0.050 N. The difference between
refined Fast and uniform Fine grew from 0.15% to 2.53% relative to Fine.
Suppressing an oscillation alone cannot establish the accuracy of the mean.

Slow drift can still dominate σ. For the nozzle on refined Medium the odd
and even means differ by 0.014 N, yet the two halves of the averaging
window differ by 15.4% of the overall mean.

</details>
