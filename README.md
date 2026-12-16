# AeroLab

AeroLab is an interactive wind tunnel built with C++20, Qt Quick, and VTK. It computes three-dimensional velocity and static pressure fields, the pressure coefficient, drag, lift, side force, their coefficients, the lift-to-drag ratio, projected area and Reynolds number. This first release is designed for comparing shapes and visualizing airflow. Grid convergence and agreement with experimental data remain unverified.

![Streamlines around the Nozzle model at an airspeed of 12 m/s](examples/Nozzle.gif)

*Airflow through and around the [Nozzle model](examples/Nozzle.stl) at 12 m/s. Moving highlights show the direction of flow. Streamline colors indicate vorticity.*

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

## Building and testing

AeroLab requires CMake 3.24 or later. The local build was tested with MSVC 2022 x64, Qt 6.11.0, VTK 9.5 with `GUISupportQtQuick`, and GoogleTest 1.17 built from source. Use `CMAKE_PREFIX_PATH` or the `QT6DIR`, `VTK_DIR`, and `GTest_DIR` environment variables to help CMake find the packages. To run tests on Windows, add the directories containing the Qt and VTK DLLs to `PATH`.

Run these PowerShell commands from the project root. Adjust `GTEST_SOURCE_DIR` to point to your local GoogleTest source tree.

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DGTEST_SOURCE_DIR=D:/libs/googletest/src/googletest
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
cmake --install build --config Release --prefix "$PWD/build/AeroLab"
& "$PWD/build/AeroLab/AeroLab.exe"
```

You can omit `GTEST_SOURCE_DIR` if you have GoogleTest installed for the selected build configuration. The package on the test machine included only Debug libraries, so the Release build used GoogleTest sources. Set `-DBUILD_TESTING=OFF` to build without GoogleTest or Qt Test. Set `-DBUILD_GUI=OFF` to build the solver and its tests without the graphical interface. When OpenMP is available, the solver uses up to eight threads.

The `Viewer.Window`, `Viewer.Language` and `Scene.ForceVectors` tests require a graphical session. Pass `-LE gui` to CTest to skip them. Set `AEROLAB_SCREENSHOTS` to an existing directory to save screenshots from the GUI tests. The three `Resolution/SphereGrid` tests run full simulations and account for most of the test time.

Building the interface requires Qt LinguistTools. The QML source strings are in English. After editing them, run `cmake --build build --config Release --target update_translations` to update the Russian catalog, then translate the new entries in [qml_ru.ts](qml/translations/qml_ru.ts). Qt compiles the catalog and embeds it in the application at build time.

## Windows builds and releases

[GitHub Actions](https://github.com/Joker-7-7/AeroLab/actions/workflows/ci.yml) builds Release x64 on pull requests, pushes to `main`, version tags and manual runs. The workflow uses MSVC 2022, Qt 6.10.3, VTK 9.5.2 and GoogleTest 1.17.0. The first run builds VTK from source. Subsequent runs reuse the cached installation while the Qt version, VTK revision and [module selection](.github/ci/vtk.cmake) stay the same.

The workflow runs the core and GUI tests. The viewer loads the installed Qt and VTK libraries and uses Mesa for software rendering in CI. Successful runs keep two artifacts for seven days.

- `AeroLab-windows-x64-portable.exe` extracts the application to a private temporary directory on each launch and removes it on normal exit. No installation or administrator privileges are required.
- `AeroLab-windows-x64.zip` contains the same application and the sample model. Extract the entire folder and run `AeroLab.exe`. Keep the DLLs and plugins alongside it.

To publish a release, push a tag matching `vMAJOR.MINOR.PATCH`, for example `v0.1.0`. After the tests pass, the release job uploads both artifacts and `SHA256SUMS.txt` to [GitHub Releases](https://github.com/Joker-7-7/AeroLab/releases). Manual runs produce the same artifacts without publishing a release.

## Numerical model

The solver uses a kinetic equation with a relaxation term.

```text
∂fᵢ/∂t + cᵢ · ∇fᵢ = −(fᵢ − fᵢᵉᵠ) / τ
ρ = Σᵢ fᵢ                 ρu = Σᵢ cᵢ fᵢ
```

- **Lattice and fluid properties.** The D3Q19 scheme reconstructs distribution functions from moments up to second order on a cubic lattice. It uses [Latt and Chopard’s regularization](https://arxiv.org/abs/physics/0506157) and a [local Smagorinsky model](https://www.openlb.net/DoxyGen/html/d7/dcf/collisionLES_8h_source.html) with a constant of 0.16. Air density is 1.225 kg/m³ and kinematic viscosity is 1.5 × 10⁻⁵ m²/s.
- **Domain and boundary conditions.** The grid aligns with the flow. The domain measures 8L × 4L × 4L, where L is the largest dimension of the body. The center of the body lies 3L downstream of the inlet. The solver imposes equilibrium distributions at the inlet and lateral boundaries and copies the adjacent layer at the outlet. The inlet speed ramps up smoothly over the first sixth of the time steps.
- **Forces.** `vtkPolyDataToImageStencil` converts the surface into a mask. The solver applies halfway bounce-back and computes the force on the body from [momentum exchange](https://cui.unige.ch/~chopard/CA/aDupuisPhD.pdf#page=95) along reflected lattice links. It converts the axial (D), lateral (Y) and up (L) components to newtons using ρ·Δx²·(U/uₗ)², where uₗ is the inlet speed in lattice units. The lateral axis follows increasing azimuth and the up axis follows increasing elevation. At vertical incidence the selected azimuth still sets the lateral axis.
- **Averaging and coefficients.** All forces are averaged over the final third of the time steps. σ is the standard deviation of drag over that interval. For dynamic pressure q = ½ρU² and reference area S, the coefficients are Cd = D/(qS), Cl = L/(qS) and Cy = Y/(qS). The solver uses the projected voxel area perpendicular to the flow. The viewer can rescale all three coefficients to a fixed S. The [lift-to-drag ratio](https://www1.grc.nasa.gov/beginners-guide-to-aeronautics/lift-to-drag-ratio/) divides mean lift by mean drag, retains the sign and is undefined when drag is zero.
- **Reynolds number.** Re = UL/ν uses the largest body dimension as the reference length. Each simulation runs for a fixed number of steps without checking for steady flow.
- **Static pressure.** The inlet density in lattice units is 1. The solver converts [lattice pressure](https://openlb.gitlab.io/release/content/05_simulation_models.html) to pascals using p − p∞ = (ρₗ − 1) ρ·(U/uₗ)² / 3, where ρₗ is the local lattice density and ρ is the physical air density. At zero speed the entire relative pressure field is zero. Solid nodes are excluded from the range and the interpolation weights are normalized over fluid nodes only.
- **Pressure coefficient.** The [pressure coefficient](https://ocw.mit.edu/courses/2-23-hydrofoils-and-propellers-spring-2007/6f698ed019180565602e04d6a7a71856_kerwin_notes.pdf#page=34) is Cₚ = (p − p∞) / (½ρU²). The denominator uses the inlet speed U for every fluid node. At 12 m/s the inlet dynamic pressure is 88.2 Pa, so a relative pressure of −44.1 Pa gives Cₚ = −0.5.
- **Streamlines.** The midpoint method traces streamlines through the latest velocity field using trilinear interpolation. The default color represents |∇×u|L/U. Red indicates high vorticity in this mode, which can also occur in shear layers. Additional seed points behind the body reveal recirculation.
- **Animation.** The speed at the midpoint of each segment determines its travel time. The animation follows the current velocity field, including reverse flow. Playback time is scaled for visibility. Quadrupling the inlet speed doubles the playback speed.

## Grid sensitivity

The reference case uses a 0.5 m diameter sphere at 12 m/s with zero azimuth and elevation, giving Re = 400,000. The table shows runtimes measured on the test machine using the Release build.

| Preset | Grid | Cell size | Drag force | Cᴅ | Runtime |
|---|---|---:|---:|---:|---:|
| Fast | 80 × 40 × 40 | 50 mm | 16.93 N | 0.960 | 1.6 s |
| Medium | 112 × 56 × 56 | 35.7 mm | 14.48 N | 0.825 | 6.4 s |
| Fine | 160 × 80 × 80 | 25 mm | 12.23 N | 0.702 | 32.6 s |

Doubling the grid resolution reduced the predicted drag by about 28% relative to the coarse grid. A small σ alone does not guarantee accuracy. Make sure wall thicknesses and channel widths span several grid cells. The stair-step representation of the surface, finite domain size, approximate inlet and outlet conditions, and short averaging interval all affect the results. Engineering use requires a grid convergence study and validation against reference data.
