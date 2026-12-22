# AeroLab

AeroLab is an interactive wind tunnel built with C++20, Qt Quick, and VTK. It computes three-dimensional velocity and static pressure fields, the pressure coefficient, drag, lift, side force, their coefficients, the lift-to-drag ratio, projected area and Reynolds number. AeroLab is designed for comparing shapes and visualizing airflow. [Physical validation](#physical-validation) covers sphere drag at three low Reynolds numbers. Grid convergence and accuracy for general shapes remain open.

![Streamlines around the Nozzle model at an airspeed of 12 m/s](examples/Nozzle.gif)

*Airflow through and around the [Nozzle model](examples/Nozzle.stl) at 12 m/s. Moving highlights show the direction of flow. Streamline colors indicate vorticity.*

## Example calculations

Both examples use the **Fast** grid (80 × 40 × 40) at 12 m/s with local refinement off.

![Streamlines show higher pressure in front of the sphere and lower pressure in its wake](examples/SpherePressure.png)

*For a 500 mm diameter sphere, static pressure ranges from −81.48 to +103.50 Pa relative to the inlet. The red arrow shows the mean drag of 11.51 N (Cᴅ = 0.665).*

![Drag, lift and side force over time for a rectangular box, with the averaging window shaded](examples/BoxForceHistory.png)

*For a 500 × 300 × 200 mm box at 25° azimuth and 15° elevation, the [force history](#force-history) shows an early peak in drag. Over the shaded final third of the run, mean drag is 11.03 N, lift is 2.56 N and side force is 1.97 N.*

## Running a simulation

Use **Русский** or **English** in the top bar to switch the interface language and number format. AeroLab remembers your choice between sessions. Switching languages leaves the simulation running.

1. Choose **Sphere**, **Cube**, or **Box**. To load your own model, click **STL** or drag the file into the viewport. The `examples` directory includes `Nozzle.stl`, a nozzle with a channel running through it along the X axis.
2. Enter dimensions in millimeters. For an STL model, enter only the **Largest dimension**. AeroLab scales the other two dimensions proportionally. It accepts closed triangle meshes in ASCII or binary STL format. Vertices along shared edges must coincide. AeroLab does not automatically repair self-intersections.
3. Set **Speed** between 0 and 70 m/s, then adjust **Azimuth** and **Elevation**. With both angles at zero, air flows along +X, positive side force points along +Y and positive lift points along +Z. The axes rotate with the flow. Positive azimuth turns the flow toward +Y, and positive elevation tilts it toward +Z. At zero speed all three forces are zero and the coefficients and L/D are undefined.
4. Changing a parameter automatically starts a new simulation. You can stop it or choose a different grid resolution. Click **3D**, **Side**, or **Top** to reset the camera to a preset view. Drag with the left mouse button to rotate the scene and scroll to zoom. Camera movements do not affect the simulation.
5. The highlights follow the airflow along each streamline, speeding up and slowing down with the local flow. Turn off **Animation** to display static streamlines without rerunning the simulation.
6. Select **Pressure** to color streamlines by static pressure relative to the inlet. Blue indicates lower pressure and red indicates higher pressure. The range under the model name covers all fluid nodes on the final step. The color scale is symmetric about zero. Select **Vorticity** to switch back or click the active mode again for a single color. Switching colors reuses the current results.
7. Select **Cₚ** to compare flows on a fixed, dimensionless color scale. Values below −1 and above +1 use the endpoint colors. The numerical range under the model name includes the full extrema. At zero speed Cₚ is undefined and the viewer shows a dash.
8. Leave **Reference area** blank to use the current projected area for Cd, Cl and Cy. For comparisons across angles, enter a fixed area in m², such as the wing planform area. Editing this field updates all three displayed coefficients without running the solver again. The forces, L/D and reported projected area stay the same. Clear the field to restore automatic normalization.
9. **Forces** shows the mean drag (red), lift (green) and side force (blue) on the model. **Total** independently shows their vector sum (yellow). The legend gives values in newtons. All arrows share one scale per run and start at the center of the bounding box for illustration. Their origin does not indicate the center of pressure. Zero forces have no arrow. If only one component is nonzero, **Total** turns its arrow yellow. Rotate the view to separate arrows that overlap in projection.
10. Under **Grid resolution**, enable **Local refinement ×2** to halve the cell size around the model, inside channels and in the near wake. Fast, Medium and Fine then resolve 20, 28 and 40 cells per model length near the body. The option is off by default. It takes more time and memory than the same preset with a uniform grid.
11. Under **Run length**, choose **Fixed** for the original duration or **Auto ×2** or **Auto ×4** to allow more time for the flow to settle. The multiplier sets an upper limit. See [time convergence](#time-convergence).
12. After a run, open **Force history** to plot the three forces over time. Click **CSV** to save the same samples. Starting a new run or cancelling clears the history and closes the plot. At zero speed there are no samples, so both buttons stay disabled.
13. Click **Compare grids** after a positive-speed run to check [sensitivity to resolution](#comparing-grids). This starts two additional solves and can take considerably longer than a Fast run.
14. Open **Validation** and click **Run validation** to [compare sphere drag with published data](#physical-validation). This independent series preserves your simulation and its force history.

### Grid and precision checks

AeroLab checks the solid mask on the grid used for wall forces. With **Local refinement ×2** this is the fine grid. If a box breaks into disconnected pieces, the run stops. A connected box thinner than two cells gets a warning with the thickness in cell widths. A single STL shell that breaks into pieces also gets a warning. A model with several shells can legitimately contain separate parts.

At high Reynolds numbers, rounding the relaxation time can change the molecular viscosity represented on the grid. An amber warning appears after the run if the [relative error](docs/numerical-model.md#precision-and-regression-checks) exceeds 5% in magnitude on either active grid. With local refinement the warning shows both errors. Positive values mean the represented viscosity is too high. This threshold is a diagnostic heuristic. It gives no error bound for the forces or coefficients.

If rounding erases the molecular viscosity entirely, the solver stops before time stepping. Try a higher base resolution or reduce the speed or model size. Local refinement alone leaves the base spacing unchanged.

### STL resolution checks

Each closed shell consists of triangles connected by shared edges. A shell must supply the first surface contact on at least one fluid-to-solid link. If a shell, including an inner cavity, has no such contact, the simulation stops before reporting forces or coefficients.

An amber warning allows the simulation to continue when a shell's wall nodes occupy a single layer along any grid axis or when a local surface patch has no nearby grid boundary. The latter check looks for a surface within half a voxel diagonal of a node whose two surrounding layers are all fluid or all solid. These checks can miss smaller details. Compare results on finer grids and check wall thicknesses and gaps against the grid spacing. For example, a 1 m model on Fine with local refinement has 25 mm spacing near the body.

### Time convergence

**Fixed** is the default and reproduces the duration used for the reference results below. All modes first run for about 6 L/U, where L is the largest model dimension and U is the inlet speed. Each comparison window lasts about L/U. **Auto ×2** allows up to six additional windows and **Auto ×4** up to eighteen. The solver checks after each full window and stops at the first successful check or at the limit. Progress measures the fraction of the allowed steps and jumps to 100% on early completion.

Open **Force history** to see the [measurements](docs/numerical-model.md#time-convergence) for the last three windows. The checks use all three force components and the projected area, even when a fixed reference area is set for display.

- **Stable force statistics** requires the changes in both mean and standard deviation between adjacent windows to stay within 0.01 in force coefficient units.
- **Steady flow criteria met** also requires the largest within-window standard deviation to stay within 0.01, the RMS velocity change within 0.1% of U and the inlet/outlet mass flow mismatch within 1% of inlet flow.
- **Step limit reached** means the automatic run ended with at least one check still failing. The history, fields and averages remain available. Unsteady flow can have repeatable force statistics without reaching a steady state.

These are heuristic checks over a short interval. Slower transients and periodic motion can escape detection. Check the force history and compare grid resolutions separately.

### Comparing grids

**Compare grids** reuses the completed result and runs the other two presets in sequence. Base resolution N is 10, 14 or 20 cells per model length. With **Local refinement ×2** enabled, all three runs use twice that resolution at the wall. Each uses the current run length setting. Automatic runs can stop at different physical times.

The progress bar tracks the active grid. **Cancel comparison** or Escape stops the series and preserves the original scene and force history. Reopen a completed comparison to review or export it without recomputing. Starting a new simulation clears the comparison. If a grid fails, the dialog identifies it and reports the error.

The three plots show Cd, Cl and Cy on independent scales. The comparison uses the projected area even if the main window shows coefficients for a custom area. The table shows mean forces, absolute changes in force and coefficient, and percentage changes relative to the preceding grid. The headline uses the most sensitive component on the Medium to Fine interval.

| Sensitivity | Change relative to the preceding magnitude | Absolute change when the preceding coefficient magnitude is below 0.1 |
|---|---|---|
| Low | Below 2% | Below 0.002 |
| Moderate | 2% to 5% inclusive | 0.002 to 0.005 inclusive |
| High | Above 5% | Above 0.005 |

These are screening thresholds. Check the [force statistics](#time-convergence) for every row. If they are still changing, the difference can include a transient. A reversal of the trend or a geometry or viscosity warning also limits interpretation. A small change on two grids alone cannot establish grid convergence or accuracy against experiment.

**Export CSV** saves one row per grid using a decimal point. It includes base and wall resolution, steps, simulated seconds, projected area, diagnostic flags, all three mean forces and coefficients, absolute changes, percentages and sensitivity bands. First-row changes and percentages near zero are blank. The final row records trend reversals for the series. The main **CSV** button continues to export the original force history.

### Force history

The solver records all wall steps, including the initial ramp, in `flow::Result::forceHistory`. A uniform grid records one sample per displayed step. Local refinement records two consecutive fine samples per base step. The CSV uses commas between fields and a decimal point in either interface language.

The shaded part of **Full run** marks the samples used for the reported loads. Select **Averaging window** to zoom in. Click a force in the legend to hide or restore its curve. The vertical scale follows the visible curves. Move the pointer across the plot to read individual samples.

The plot shows mean drag for each half of the averaging window. A drift warning appears when the absolute difference exceeds both 5% of the absolute mean drag and half the drag standard deviation σ. This flags a change large enough to affect the average relative to the load and its fluctuations. Unsteady flow can also trigger it. A small difference does not establish convergence.

An amber warning indicates that step-to-step changes may inflate the drag standard deviation σ. For each three consecutive drag samples (a, b, c) in the averaging window, AeroLab calculates (2b − a − c) / 4. This cancels a linear trend and recovers the signed amplitude of a period-two oscillation. The warning appears when the root mean square of these values exceeds both half of σ and 5% of the absolute mean drag. These thresholds are diagnostic heuristics. The original samples, means and σ remain intact. Compare multiple resolutions before interpreting σ as a physical fluctuation.

| Column | Meaning |
|---|---|
| `sample` | Sequential sample number, starting at 1 |
| `time_s` | Simulation time in seconds at the end of the wall step |
| `drag_N`, `side_force_N`, `lift_N` | Signed forces in newtons along the flow, lateral and up axes |
| `in_average` | 1 for the samples used in the displayed force means and drag standard deviation, 0 otherwise |

## Building and testing

AeroLab requires CMake 3.24 or later. The local build was tested with MSVC 2022 x64, Qt 6.11.0, VTK 9.5 with `GUISupportQtQuick`, and GoogleTest 1.17 built from source. Use `CMAKE_PREFIX_PATH` or the `QT6DIR`, `VTK_DIR`, and `GTest_DIR` environment variables to help CMake find the packages. To run tests on Windows, add the directories containing the Qt and VTK DLLs to `PATH`.

The viewer requests desktop [OpenGL 4.6 Core](https://registry.khronos.org/OpenGL-Refpages/) for Qt Quick and VTK. On macOS it requests [OpenGL 4.1 Core](https://developer.apple.com/videos/play/wwdc2020/10631/?time=1481), the highest native version. The [actual context](https://doc.qt.io/qt-6/qopenglcontext.html#format) depends on the graphics driver. Run `ctest --test-dir build -C Release -R Viewer.OpenGL -V` to see the requested and active versions.

Run these PowerShell commands from the project root. Adjust `GTEST_SOURCE_DIR` to point to your local GoogleTest source tree.

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DGTEST_SOURCE_DIR=../googletest
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
cmake --install build --config Release --prefix "$PWD/build/AeroLab"
& "$PWD/build/AeroLab/AeroLab.exe"
```

You can omit `GTEST_SOURCE_DIR` if you have GoogleTest installed for the selected build configuration. The package on the test machine included only Debug libraries, so the Release build used GoogleTest sources. Set `-DBUILD_TESTING=OFF` to build without GoogleTest or Qt Test. Set `-DBUILD_GUI=OFF` to build the solver and its tests without the graphical interface. When OpenMP is available, the solver uses up to eight threads.

The `Viewer.OpenGL`, `Viewer.Window`, `Viewer.Language`, `Viewer.GridStudy`, `Viewer.Validation` and `Scene.ForceVectors` tests require a graphical session. Pass `-LE gui` to CTest to skip them. Set `AEROLAB_SCREENSHOTS` to an existing directory to save screenshots from the GUI tests. The three `Resolution/SphereGrid` tests and `Viewer.GridStudy` run full simulations, including the Fine preset.

If the Windows test executable cannot locate Qt plugins or QML imports, set these paths in the test shell. `QT6DIR` must point to the Qt installation used for the build.

```powershell
$env:QT_PLUGIN_PATH = Join-Path $env:QT6DIR 'plugins'
$env:QML_IMPORT_PATH = Join-Path $env:QT6DIR 'qml'
ctest --test-dir build -C Release -L gui --output-on-failure
```

Building the interface requires Qt LinguistTools. The QML source strings are in English. After editing them, run `cmake --build build --config Release --target update_translations` to update the Russian catalog, then translate the new entries in [qml_ru.ts](qml/translations/qml_ru.ts). Qt compiles the catalog and embeds it in the application at build time.

For development, see the [architecture](docs/architecture.md), [coding rules](docs/coding-rules.md) and [conventions](docs/conventions.md).

## GitHub Actions builds and releases

[GitHub Actions](https://github.com/Joker-7-7/AeroLab/actions/workflows/ci.yml) runs on pull requests, pushes to `main`, version tags and manual runs. [Build](.github/workflows/ci.yml) prepares one source archive with AeroLab and GoogleTest 1.17.0. [Test](.github/workflows/test.yml) builds Release packages from that archive in parallel for Windows x64 and macOS arm64.

Windows uses MSVC 2022. The macOS job builds AeroLab with Xcode 26.3 for C++20 `std::stop_token` support. Both jobs use Qt 6.10.3 and VTK 9.5.2. The first run builds VTK from source. Subsequent runs reuse the cached installation while the Qt version, VTK revision and [module selection](.github/ci/vtk.cmake) stay the same.

The workflow runs the core and GUI tests on both platforms. Windows uses Mesa for the GUI tests. On macOS the workflow also verifies the signature and launches the unpacked app with the build-time Qt and VTK directories unavailable. Successful runs keep the packages for seven days.

- `AeroLab-windows-x64-portable.exe` extracts the application to a private temporary directory on each launch and removes it on normal exit. No installation or administrator privileges are required.
- `AeroLab-windows-x64.zip` contains the same application and the sample model. Extract the entire folder and run `AeroLab.exe`. Keep the DLLs and plugins alongside it.
- `AeroLab-macos-arm64.zip` contains `AeroLab.app` for Apple Silicon with macOS 15 or later. Download it from a successful Actions run, extract the ZIP and open the app in Finder. Qt and VTK are bundled. The CI package uses an ad hoc signature and Gatekeeper may require approval through **System Settings → Privacy & Security** after the first launch attempt. Use **Show Package Contents** to find the sample model in `Contents/Resources/examples`.

### Publishing a release

1. Update the project version in [CMakeLists.txt](CMakeLists.txt) and commit the change.
2. Push an annotated tag matching `vMAJOR.MINOR.PATCH`, for example `v0.3.0`. Write the release notes in the tag message. For lightweight tags, GitHub generates the notes.
3. Once both platforms pass, [Publish](.github/workflows/publish.yml) automatically uploads all three packages and `SHA256SUMS.txt` to a single [GitHub release](https://github.com/Joker-7-7/AeroLab/releases). Only a version tag push starts publication. Manual runs build the same packages without publishing.

## Numerical model

See [units, field layout and regression checks](docs/numerical-model.md) for the corresponding C++ data structures and tests.

The solver uses a kinetic equation with a relaxation term.

```text
∂fᵢ/∂t + cᵢ · ∇fᵢ = −(fᵢ − fᵢᵉᵠ) / τ
ρ = Σᵢ fᵢ                 ρu = Σᵢ cᵢ fᵢ
```

- **Lattice and fluid properties.** The D3Q19 scheme reconstructs distribution functions from moments up to second order on a cubic lattice. It uses [Latt and Chopard’s regularization](https://arxiv.org/abs/physics/0506157) and a [local Smagorinsky model](https://www.openlb.net/DoxyGen/html/d7/dcf/collisionLES_8h_source.html) with a constant of 0.16. Air density is 1.225 kg/m³ and kinematic viscosity is 1.5 × 10⁻⁵ m²/s.
- **Wall stabilization.** When the effective relaxation time τₑ is close to 0.5, the collision factor 1 − 1/τₑ is close to −1. A non-equilibrium stress can then alternate in sign with little decay. At each fluid node touching a wall, the solver averages the newly relaxed non-equilibrium stress tensor with that node's previous stored tensor, starting from zero. The solver applies this update once per wall step on both uniform and refined grids. Density, momentum, acceleration and wall impulses retain their own time steps. This stabilization preserves a constant stress in steady state but can attenuate real rapid transients and change mean loads.
- **Domain and boundary conditions.** The grid aligns with the flow. The standard domain measures 8L × 4L × 4L, where L is the largest dimension of the body. The center of the body lies 3L downstream of the inlet. The [validation series](#physical-validation) also tests longer and wider domains. The solver imposes equilibrium distributions at the inlet and lateral boundaries and copies the adjacent layer at the outlet. The inlet speed ramps up smoothly over the first sixth of the fixed duration in every mode.
- **Local refinement.** A fixed rectangular block extends at least 1L upstream, 1.5L downstream and 0.5L to each side of the model in the flow frame. The solver rebuilds the block when the geometry, angle or preset changes. Its position and size stay fixed throughout a run. The fine grid resolves all wall intersections and contributes both force samples for each base step. Each substep uses the change in inlet velocity over its own interval on the same cubic ramp as a uniform grid at the wall resolution.
- **Grid coupling.** Each base step covers two fine steps. Both levels use the same velocity scale and the fine lattice shear viscosity is twice the base value. The solver interpolates the coarse prediction onto the fine ghost layer once. That prediction supplies the end of the step and, averaged with the previous boundary, the midpoint. At synchronization the solver averages eight children per parent in two overlapping layers and rescales the non-equilibrium component in each transfer. Streamlines use the finest available interpolation stencil. Covered parent nodes and ghost nodes are excluded from pressure extrema. Interpolation does not enforce exact flux balance across the interface. [Grid interfaces can introduce numerical disturbances](https://arxiv.org/abs/2004.11863), especially when vortices leave the block.
- **Wall location.** Nodes on the surface, including edges and vertices, belong to the solid on both grid levels. The solver uses analytic geometry for spheres, cubes and boxes. For STL models, `vtkPolyDataToImageStencil` fills the interior and `vtkStaticCellLocator` finds nodes on the triangles. The surface tolerance is about 1.2 × 10⁻⁷ L on all axes to account for single-precision input vertices. On the finest grid each fluid-to-solid link records its first contact with the surface, measured from the fluid node. Preparation fails if an STL wall link cannot be resolved.
- **Wall reflection.** The solver uses [quadratic Bouzidi bounce-back](https://doi.org/10.1063/1.1399290). In narrow gaps it uses linear interpolation when possible and halfway reflection otherwise. A [local mass correction](https://doi.org/10.1103/PhysRevE.97.043305) adds the difference between incident and reflected populations to the rest population, which carries zero momentum.
- **Forces.** The [momentum exchange](https://cui.unige.ch/~chopard/CA/aDupuisPhD.pdf#page=95) on a stationary wall link is the sum of the incident and reflected populations times the incident lattice velocity. The solver converts the axial (D), lateral (Y) and up (L) components to newtons using ρ·Δx²·(U/uₗ)², where uₗ is the inlet speed in lattice units. The lateral axis follows increasing azimuth and the up axis follows increasing elevation. At vertical incidence the selected azimuth still sets the lateral axis.
- **Averaging and coefficients.** All forces are averaged over the last two comparison windows, about the final third of a fixed run. σ is the standard deviation of drag over that interval. For dynamic pressure q = ½ρU² and reference area S, the coefficients are Cd = D/(qS), Cl = L/(qS) and Cy = Y/(qS). The default S is the projected area perpendicular to the flow. Built-in shapes use analytic areas. STL models use a separate 512 × 512 projection of the silhouette, independent of flow resolution. The viewer can rescale all three coefficients to a fixed S. The [lift-to-drag ratio](https://www1.grc.nasa.gov/beginners-guide-to-aeronautics/lift-to-drag-ratio/) divides mean lift by mean drag, retains the sign and is undefined when drag is zero.
- **Reynolds number.** Re = UL/ν uses the largest body dimension as the reference length.
- **Static pressure.** The inlet density in lattice units is 1. The solver converts [lattice pressure](https://openlb.gitlab.io/release/content/05_simulation_models.html) to pascals using p − p∞ = (ρₗ − 1) ρ·(U/uₗ)² / 3, where ρₗ is the local lattice density and ρ is the physical air density. At zero speed the entire relative pressure field is zero. Solid nodes are excluded from the range and the interpolation weights are normalized over fluid nodes only.
- **Pressure coefficient.** The [pressure coefficient](https://ocw.mit.edu/courses/2-23-hydrofoils-and-propellers-spring-2007/6f698ed019180565602e04d6a7a71856_kerwin_notes.pdf#page=34) is Cₚ = (p − p∞) / (½ρU²). The denominator uses the inlet speed U for every fluid node. At 12 m/s the inlet dynamic pressure is 88.2 Pa, so a relative pressure of −44.1 Pa gives Cₚ = −0.5.
- **Streamlines.** The midpoint method traces streamlines through the latest velocity field using trilinear interpolation. The default color represents |∇×u|L/U. Red indicates high vorticity in this mode, which can also occur in shear layers. Additional seed points behind the body reveal recirculation.
- **Animation.** The speed at the midpoint of each segment determines its travel time. The animation follows the current velocity field, including reverse flow. Playback time is scaled for visibility. Quadrupling the inlet speed doubles the playback speed.

## Physical validation

The **Validation** dialog runs ten sphere cases in sequence. Allow several minutes for the full series. **Stop validation** or closing the dialog keeps completed rows in memory. **Resume** restarts the interrupted case. **Export CSV** saves the completed rows once the series stops. **Run again** replaces a complete report.

The [measurements by Roos and Willmarth (1971), table 1](https://doi.org/10.2514/3.6164) give drag coefficients for a sphere moving at constant speed. AeroLab matches Re by varying diameter D at U = 0.1 m/s in air. This compares dimensionless drag without reproducing the experimental apparatus. Separate controls at Re = 100 use the [Schiller–Naumann correlation](https://mfix.netl.doe.gov/doc/mfix-exa/guide/latest/tutorials/fluid/steady-flow-around-sphere.html), Cd = 24/Re × (1 + 0.15 Re^0.687).

The table gives local Release results. N is the number of uniform cells per diameter. Each case runs to its [prescribed duration](docs/numerical-model.md#sphere-drag-validation) even if the flow settles earlier. Positive error means the solver overpredicts drag.

| Reference | Re | N | Domain in D | tU/D | Reference Cd | Solver Cd | Error | Steady flow checks |
|---|---:|---:|:---:|---:|---:|---:|---:|---|
| Experiment | 50.6 | 10 | 8 × 4 × 4 | 23.92 | 1.5800 | 1.8072 | +14.38% | Mass flow mismatch 1.10% |
| Experiment | 101 | 10 | 8 × 4 × 4 | 23.92 | 1.0800 | 1.2840 | +18.88% | Passed |
| Experiment | 163 | 10 | 8 × 4 × 4 | 23.92 | 0.8790 | 1.0545 | +19.96% | Passed |
| Correlation | 100 | 10 | 8 × 4 × 4 | 6.00 | 1.0917 | 1.3096 | +19.96% | Velocity change 1.48%, mean coefficient change 0.015 |
| Correlation | 100 | 10 | 8 × 4 × 4 | 23.92 | 1.0917 | 1.2897 | +18.13% | Passed |
| Correlation | 100 | 14 | 8 × 4 × 4 | 23.96 | 1.0917 | 1.2414 | +13.71% | Passed |
| Correlation | 100 | 10 | 12 × 4 × 4 | 23.92 | 1.0917 | 1.2711 | +16.43% | Passed |
| Correlation | 100 | 10 | 8 × 8 × 8 | 23.92 | 1.0917 | 1.2073 | +10.58% | Passed |
| Experiment | 101 | 10 | 8 × 8 × 8 | 23.92 | 1.0800 | 1.2019 | +11.29% | Passed |
| Experiment | 101 | 14 | 8 × 8 × 8 | 23.96 | 1.0800 | 1.1628 | +7.67% | Passed |

Only the last case meets both the [steady flow criteria](#time-convergence) and the project's ±10% screening band. This band flags discrepancies for investigation. It does not represent experimental uncertainty. The standard domain overpredicts drag at all three measured Reynolds numbers. At Re = 101, doubling the width and height at N = 10 reduces the error by 7.60 percentage points. The last case explores the combined effect of this wider domain and a finer grid. Agreement there cannot establish grid independence or accuracy at high Re.

To reproduce the entire CSV from a Windows Release build, run the following command at the repository root. The `FlowValidation` target also builds with `BUILD_GUI=OFF`.

```powershell
& .\build\Release\FlowValidation.exe > .\build\sphere-validation.csv
```

Progress goes to standard error. The command writes the report to standard output after all cases complete. Exit code 0 means the report was generated, including any discrepancies. An execution or output error returns 1. The CSV includes the signed Cd difference and percentage error, the band check, the [time convergence measurements](docs/numerical-model.md#time-convergence) and the actual step count for each row.

## Grid sensitivity

The reference case uses a 0.5 m diameter sphere at 12 m/s with zero azimuth and elevation, giving Re = 400,000. The historical baseline used halfway reflection and voxel area. The current Release results use interpolated reflection, wall stabilization and the analytic projected area (0.19635 m²). The comparison includes all these changes.

| Preset | Grid | Previous drag | Current drag | Previous Cᴅ | Current Cᴅ |
|---|---|---:|---:|---:|---:|
| Fast | 80 × 40 × 40 | 16.93 N | 11.51 N | 0.960 | 0.665 |
| Medium | 112 × 56 × 56 | 14.48 N | 10.10 N | 0.825 | 0.583 |
| Fine | 160 × 80 × 80 | 12.23 N | 9.32 N | 0.702 | 0.538 |

The change in drag from Fast to Fine fell from 27.8% to 19.1% relative to Fast. The remaining change from Medium to Fine is 7.8% relative to Medium. These differences measure sensitivity to resolution. They do not establish convergence or quantify error against experiment.

For a separate low-speed check, `Solver.LaminarSphereDragImprovesOverHalfwayReflection` uses a 15 mm sphere at 0.1 m/s (Re = 100). With the same Fast grid and analytic area, Cᴅ decreases from 1.533 with halfway reflection to 1.310 with interpolation. The [Schiller–Naumann correlation for an isolated sphere](https://mfix.netl.doe.gov/doc/mfix-exa/guide/latest/tutorials/fluid/steady-flow-around-sphere.html) gives 1.092. The finite domain, boundary conditions and short averaging interval still affect the results.

For `Nozzle.stl` scaled to 1 m at 12 m/s and zero angles, drag is 66.68, 61.87 and 59.17 N on Fast, Medium and Fine. The projected area is 0.68143 m² on all three grids. The narrow channel is only 3.6 cells across on Fast and 7.2 on Fine. The test `Geometry.NozzleThroatFollowsStlAcrossGrids` checks transverse wall intersections against the 48-sided bore. Interpolation cannot recover walls or channels missing from the mask. Flow rates through the bore remain unvalidated.

### Local refinement comparison

The table compares the same sphere and nozzle at 12 m/s. Node counts include the full base grid and the fine grid with its ghost layer. The last two columns give the standard deviation of drag over the averaging window.

| Preset | Cells per L near wall | Stored nodes | Sphere Cᴅ | Nozzle Cᴅ | Sphere σ | Nozzle σ |
|---|---:|---:|---:|---:|---:|---:|
| Fast | 10 | 128,000 | 0.665 | 1.109 | 0.064 N | 0.663 N |
| Fast with local refinement | 20 | 255,008 | 0.541 | 0.952 | 0.091 N | 1.712 N |
| Fine | 20 | 1,024,000 | 0.538 | 0.984 | 0.104 N | 1.767 N |
| Medium with local refinement | 28 | 687,632 | 0.507 | 0.954 | 0.165 N | 4.882 N |
| Fine with local refinement | 40 | 1,978,808 | 0.512 | 0.819 | 0.132 N | 4.399 N |

With the same near-wall spacing, the refined Fast result differs from uniform Fine by 0.6% for the sphere and 3.3% for the nozzle. The difference depends on the geometry and the location of the interface. The sphere results vary non-monotonically with refinement. Nozzle drag falls by 14.2% from refined Medium to refined Fine. Check more than one resolution when comparing small changes in force.

### Alternating drag on fine substeps

For a 1 × 0.5 × 0.4 m box at 12 m/s and zero angles on Fast with local refinement, the previous solver (`6b94df7`) gave mean drag of 34.683 N on odd substeps and −3.347 N on even substeps. With the updated ramp, grid coupling and wall stabilization, these means are 15.206 and 15.205 N. The overall mean changes from 15.668 to 15.205 N and σ falls from 19.084 to 0.046 N. Both runs use all 724 samples in the averaging window. The built-in box and its binary STL equivalent give the same result.

On the uniform Fine grid with the same 50 mm wall spacing, box drag changes from 15.692 to 15.601 N and σ falls from 0.332 to 0.050 N. The difference in mean drag between refined Fast and uniform Fine increases from 0.15% to 2.53% relative to Fine. Reducing the oscillation alone does not establish the accuracy of the mean.

Slow drift can still dominate σ. For the nozzle on Medium with local refinement, the odd and even means differ by 0.014 N, yet the means of the first and second halves of the averaging window differ by 15.4% of the overall mean. A small odd-even difference alone cannot establish steady flow.
