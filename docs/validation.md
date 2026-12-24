# Validation and grid sensitivity

[Run the checks in AeroLab](user-guide.md#validating-sphere-drag)
· [Reproduce the CSV](#reproduce-the-csv)
· [Grid sensitivity](#grid-sensitivity)
· [Local refinement](#local-refinement)
· [Long runs](#long-runs-at-high-reynolds-number)

## Sphere drag at low Reynolds numbers

The standard tunnel overpredicted the measured drag coefficient in all
three cases. At Re = 101, widening the tunnel reduced the error from
**18.55% to 10.99%** at the same resolution. Increasing the resolution in
the wider tunnel reduced it further to **7.49%**. Only this last case met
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
| 50.6 | 10 | 8 × 4 × 4 | 23.92 | 1.5800 | 1.8058 | +14.29% | No |
| 101 | 10 | 8 × 4 × 4 | 23.92 | 1.0800 | 1.2803 | +18.55% | Yes |
| 163 | 10 | 8 × 4 × 4 | 23.92 | 0.8790 | 1.0489 | +19.33% | Yes |
| 100 | 10 | 8 × 4 × 4 | 6.00 | 1.0917 | 1.3057 | +19.60% | No |
| 100 | 10 | 8 × 4 × 4 | 23.92 | 1.0917 | 1.2861 | +17.80% | Yes |
| 100 | 14 | 8 × 4 × 4 | 23.96 | 1.0917 | 1.2392 | +13.50% | Yes |
| 100 | 10 | 12 × 4 × 4 | 23.92 | 1.0917 | 1.2677 | +16.12% | Yes |
| 100 | 10 | 8 × 8 × 8 | 23.92 | 1.0917 | 1.2042 | +10.30% | Yes |
| 101 | 10 | 8 × 8 × 8 | 23.92 | 1.0800 | 1.1987 | +10.99% | Yes |
| 101 | 14 | 8 × 8 × 8 | 23.96 | 1.0800 | 1.1609 | +7.49% | Yes |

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
| Fast | 80 × 40 × 40 | 11.17 N | 0.645 | 64.88 N |
| Medium | 112 × 56 × 56 | 9.69 N | 0.559 | 59.79 N |
| Fine | 160 × 80 × 80 | 8.97 N | 0.518 | 56.50 N |

Sphere drag changes by 19.7% from Fast to Fine and 7.4% from Medium to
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
| Fast | 10 | 128,000 | 0.645 | 1.079 | 0.116 N | 0.328 N |
| Fast with local refinement | 20 | 255,008 | 0.522 | 0.944 | 0.062 N | 2.090 N |
| Fine | 20 | 1,024,000 | 0.518 | 0.940 | 0.069 N | 2.095 N |

Refined Fast and uniform Fine have the same wall spacing. Their drag
coefficients differ by 0.7% for the sphere and 0.5% for the nozzle,
relative to uniform Fine using unrounded values. None of these fixed-duration
runs met all the steady criteria. Both nozzle runs at 20 cells per L
triggered the drag drift warning.

<details>
<summary>Historical solver comparisons and alternating drag</summary>

Before the collision and outlet changes, `9c5231e` gave the following
results with local refinement. Sphere drag varied non-monotonically
and nozzle drag fell 14.2% from refined Medium to refined Fine.

| Refined preset | Cells per L near wall | Stored nodes | Sphere Cd | Nozzle Cd | Sphere σ | Nozzle σ |
|---|---:|---:|---:|---:|---:|---:|
| Fast | 20 | 255,008 | 0.541 | 0.952 | 0.091 N | 1.712 N |
| Medium | 28 | 687,632 | 0.507 | 0.954 | 0.165 N | 4.882 N |
| Fine | 40 | 1,978,808 | 0.512 | 0.819 | 0.132 N | 4.399 N |

The earlier sphere baseline used halfway reflection and voxel area.
Fast, Medium and Fine gave 16.93, 14.48 and 12.23 N of drag
(Cd = 0.960, 0.825 and 0.702). The Fast to Fine change fell from
27.8% to 19.1% after introducing interpolated reflection, wall
stabilization and analytic projected area together.

For a separate 15 mm sphere at 0.1 m/s (Re = 100),
`Solver.LaminarSphereDragImprovesOverHalfwayReflection` compares wall
treatments on Fast with the same analytic area. Cd falls from 1.529
to 1.306 with interpolation. The correlation gives 1.092.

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

## Long runs at high Reynolds number

Two separate effects appeared at Re = 400,000. In `9c5231e` a short
transverse wave grew even in a periodic domain. After correcting the
collision, a refined tunnel still showed a two-step oscillation between
the fine block and the outlet. The current [solver](../src/Solver.cpp)
uses [mixed third-order terms](numerical-model.md#collision) on both grids
and averages the outlet populations over two steps on the base grid.
The [time convergence thresholds](numerical-model.md#time-convergence)
are unchanged.

### Tunnel control

These local Windows x64 Release runs used a 500 × 300 × 200 mm box at
12 m/s, zero angles and Fast (10 base cells per L, Re = 400,000).
The empty tunnel kept the same length scale and outer boundaries with
all solid nodes and wall links removed. Each run used `StopRule::AtLimit`
to sample a prescribed duration even if earlier checks passed.

At 4,349 base steps (tU/L = 23.92), the [RMS change between velocity
snapshots](numerical-model.md#time-convergence) was as follows. The refined
box used its own fine block. The refined empty tunnel retained the fine
block of a 500 mm sphere. Percentages are relative to inlet speed.

| Case | `9c5231e` | Collision change only | Current | Current steady |
|---|---:|---:|---:|:---:|
| Uniform, empty | 8.200% | 0.000092% | 0.000095% | Yes |
| Uniform, box | 10.018% | 0.0214% | 0.0214% | Yes |
| Refined, empty | 9.110% | 1.429% | 0.000092% | Yes |
| Refined, box | 10.333% | 0.810% | 0.182% | No |

The original uniform empty tunnel passed at 1,091 and 2,177 steps.
Automatic stopping would have missed the late growth. In the current
refined box run, force statistics passed while velocity change exceeded
the 0.1% limit. Box Cd changed from 1.164 to 1.150 on uniform Fast and
from 0.971 to 0.872 on refined Fast. These differences do not establish
which drag estimate is closer to experiment.

### Automatic stopping

The [Auto ×4 setting](user-guide.md#time-convergence) stops at the
first passing checkpoint. With the same Fast settings and a 500 mm sphere
or the box above, all four cases had stable force statistics by the end.
Only the two uniform runs passed the 0.1% velocity criterion. These
measurements used four OpenMP threads and a limit of 4,349 base steps.

| Model | Grid | Steps | RMS change | Cd | Steady |
|---|---|---:|---:|---:|:---:|
| Sphere | Uniform | 3,987 | 0.085% | 0.611 | Yes |
| Box | Uniform | 3,082 | 0.090% | 1.154 | Yes |
| Sphere | Refined | 4,349 | 1.049% | 0.488 | No |
| Box | Refined | 4,349 | 0.182% | 0.872 | No |

### Cost per fixed run

These are local medians of four runs after one warmup per solver and grid,
alternating execution order. The box, speed and angles match the tunnel
control. Each run covered 1,091 base steps. Timing covers `solve` only,
on a Ryzen 7 8845HS with eight OpenMP threads, MSVC 19.44 Release, Windows x64.

| Fast grid | `9c5231e` | Current | Change | Previous Cd | Current Cd |
|---|---:|---:|---:|---:|---:|
| Uniform | 1.53 s | 1.73 s | +13% | 1.229 | 1.216 |
| Local refinement | 3.66 s | 4.22 s | +16% | 0.879 | 0.859 |

Neither fixed run reached steady flow with either solver. Both the
per-step cost and the number of steps can change in automatic mode.

### Periodic wave

[FlowStability](../tests/Stability.cpp) and the regression test share an
[8 × 2 periodic tile](../tests/StabilityFixture.hpp) invariant along Z.
All 19 populations stream. The tile calls `lattice::collide` without
acceleration or wall history. At unit density the initial lattice velocity
is `(u, 10⁻⁵ cos(kx x + ky y), 0)`. The gain is the ratio of transverse
momentum Fourier amplitudes at steps 544 and 32. The first 32 steps allow
the initial stress transient to decay.

| Lattice u | Stored τ | kx/π | ky/π | Gain in `9c5231e` | Current gain |
|---:|---:|---:|---:|---:|---:|
| 0.055 | 0.500004113 | 0.75 | 1 | 15.085 | 0.0035 |
| 0.055 | 0.500004113 | 0.75 | 0 | 15.085 | 0.0035 |
| 0.055 | 0.500004113 | 0.25 | 1 | 1.051 | 0.988 |
| 0 | 0.500004113 | 0.75 | 1 | 0.960 | 0.960 |
| 0.055 | 0.500412524 | 0.75 | 1 | 8.688 | 0.020 |
| 0.055 | 0.504124999 | 0.75 | 1 | 0.053 | 0.0034 |
| 0.0275 | 0.500002086 | 0.75 | 1 | 1.993 | 0.270 |

The smallest final amplitudes are around 10⁻⁸ in single precision.
Use these rows to detect growth. Their exact damping ratios depend on
roundoff.

For the original second-order reconstruction in `9c5231e`, ky = 0 or π
makes transverse momentum `j_y` and the second moment `Σ c_x c_y f` a
closed pair. With `b = 1 − 1/τ` and `k = kx`, one linearized step on these
post-collision moments has the following matrix product. The Smagorinsky
correction to stress is second order in the perturbation at equilibrium.

```text
             [    1       0 ] [ (2 + cos k)/3   −i sin k ]
cos(ky) ×    [ (1−b)u     b ] [ −i sin k / 3      cos k  ]
```

For the first baseline row the largest eigenvalue magnitude is 1.005318, predicting
a gain of 15.115. Changing ky from 0 to π reverses the sign each step
without changing the gain. This explains how the alternating pattern can
grow in the bulk. [Wissocq et al., section 5.1](https://arxiv.org/pdf/2006.07353)
report related shear-wave amplification for projected regularization on
two-dimensional lattices. The figures above come from AeroLab.

For the current collision, a linear scan at the first row's u and τ
found no spectral radius above `1 + 10⁻⁷` at the 139,425 wave vectors
`k/π = (a,b,c)/64` with integer components from 0 to 64 and c ≤ b.
The same check found weak growth at higher speeds. For example, with
lattice velocity (0.06, 0.06, 0.06) and `k/π = (3,3,3)/32` the radius
was 1.00000444. These samples cover uniform flow in a periodic domain.
They cannot establish stability in an arbitrary wake.

### Reproduce the experiments

The desktop application already uses the updated solver. To reproduce
the controls, [configure the build](../README.md#building-and-testing)
and build the optional diagnostics target. Each invocation writes CSV.
Exit code 0 means the experiment completed regardless of the measured gain.

```powershell
cmake --build build --config Release --target FlowStability
& .\build\Release\FlowStability.exe > .\build\waves.csv
& .\build\Release\FlowStability.exe --tunnel > .\build\tunnels.csv
& .\build\Release\FlowStability.exe --refined > .\build\refined.csv
```
