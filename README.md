# AeroLab

AeroLab is a desktop wind tunnel for exploring airflow around 3D models.
Drop in an STL, change the wind direction and watch the wake shift.
Compare drag, lift and side force, or export the full force history as CSV.

In a [build from source](#building-and-testing), select **Flow slice** at the
bottom right of the viewport after a run. Move the plane through the wake
and hover to read speed, pressure, Cₚ and vorticity. Select **Slice only**
for an unobstructed view. See [flow slices](docs/user-guide.md#flow-slices).

[Windows x64 portable](https://github.com/Joker-7-7/AeroLab/releases/latest/download/AeroLab-windows-x64-portable.exe)
· [Windows x64 ZIP](https://github.com/Joker-7-7/AeroLab/releases/latest/download/AeroLab-windows-x64.zip)
· [macOS 15+ (Apple silicon)](https://github.com/Joker-7-7/AeroLab/releases/latest/download/AeroLab-macos-arm64.zip)
· [Release notes](https://github.com/Joker-7-7/AeroLab/releases/latest)

![Streamlines through the nozzle bore and around its outer wall](examples/Nozzle.gif)

*Air at 12 m/s flows through the [sample nozzle](examples/Nozzle.stl).
Moving highlights show flow direction. Color shows vorticity.*

## Try the default sphere

On Windows, run the portable EXE or extract the full ZIP and open `AeroLab.exe`.
On macOS, unzip the package and open `AeroLab.app` in Finder.

AeroLab starts with a 500 mm sphere in a 12 m/s airflow. You can switch
between **English** and **Русский** in the top bar.

1. Wait for **Ready**, then select **Pressure**. Look for higher pressure
   in front of the sphere and a low-pressure wake behind it.
2. Open **Force history**. The shaded interval shows which samples contribute
   to the mean drag. Close the plot and select **CSV** to save the run.
3. Switch from **Fast** to **Medium**, then **Fine**. Wait for each run
   to finish. Keep both angles at zero and **Local refinement ×2** off.

With the current source, the sphere gave **11.17 N** of drag on Fast,
**9.69 N** on Medium and **8.97 N** on Fine in the
[reference runs](docs/validation.md#grid-sensitivity).
Changing only the grid reduced the estimate by 20%. When comparing two shapes,
check whether the difference holds on a finer grid.

## Screenshots

<p align="center">
  <a href="examples/SpherePressure.png"><img src="examples/SpherePressure.png" width="32%" alt="Streamlines colored by pressure and a red drag arrow on a 500 mm sphere"></a>
  <a href="examples/MantaSlice.png"><img src="examples/MantaSlice.png" width="32%" alt="A horizontal flow slice shows two bands of slower air behind the Manta wing"></a>
  <a href="examples/BoxForceHistory.png"><img src="examples/BoxForceHistory.png" width="32%" alt="Drag, lift and side force over time with the averaging window shaded"></a>
</p>

*[Pressure around a sphere](docs/user-guide.md#read-the-flow),
[a flow slice behind the Manta wing](docs/user-guide.md#flow-slices) and the
[force history of an angled box](docs/user-guide.md#force-history).
Captured on `main`.*

## How accurate are the results?

Use AeroLab for visual exploration and preliminary comparisons. In three
low-Reynolds-number sphere tests, the standard tunnel overpredicted measured
drag coefficients by **14–19%**. Accuracy for other shapes and higher
Reynolds numbers remains unverified. See the [validation results](docs/validation.md)
and [numerical model](docs/numerical-model.md).

The current desktop build includes the updated collision and outlet
treatment. In [long runs on Fast](docs/validation.md#long-runs-at-high-reynolds-number)
at Re = 400,000, the empty tunnel stayed steady on both grid modes.
With **Auto ×4**, the default sphere and box passed the steady checks on
uniform Fast. With local refinement, both reached the step limit while
the velocity field was still changing.

To automate the comparison, use **Compare grids** in a
[development build](https://github.com/Joker-7-7/AeroLab/actions/workflows/ci.yml).
This feature, **Validation**, [automatic run lengths](docs/user-guide.md#time-convergence),
[angle sweeps](docs/user-guide.md#angle-sweep) and [A/B comparison](docs/user-guide.md#comparing-models)
are available in the source
tree after [v0.3.0](https://github.com/Joker-7-7/AeroLab/releases/tag/v0.3.0).

To compare wind directions, select **Box**, wait for **Ready** and open
**Angle sweep** beside **Airflow**. Try elevation from 0° to 15° in 5° steps.
The plots and CSV use one fixed reference area. Check the warnings for each
point before interpreting the drag polar.

To compare two models, select **Save as A** beside **Geometry** after the
first run. Change the model, keep the flow and solver settings and select
**Compare A/B** when the second run finishes. To overlay two polars, run
an angle sweep for A before saving it and repeat the sweep for B.

## Building and testing

Use a C++20 compiler, CMake 3.24+, Qt 6.5+ (Quick, Quick Controls 2 and
LinguistTools) and VTK 9.3+ with `GUISupportQtQuick`. Tests use GoogleTest
and Qt Test. OpenMP is optional.

On Windows, run from the repository root in PowerShell. Point `CMAKE_PREFIX_PATH`
at the dependencies and add the Qt and VTK DLL directories to `PATH`.
This example uses GoogleTest sources in `../googletest`.

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DGTEST_SOURCE_DIR=../googletest
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
cmake --install build --config Release --prefix "$PWD/build/AeroLab"
& "$PWD/build/AeroLab/AeroLab.exe"
```

<details>
<summary>Build options, graphics, tests and translations</summary>

- CMake also reads `QT6DIR`, `VTK_DIR` and `GTest_DIR`. Omit `GTEST_SOURCE_DIR`
  if GoogleTest is installed for your build configuration.
- Set `-DBUILD_GUI=OFF` to build the solver and `FlowValidation` without Qt.
  VTK is still required. Use `-DBUILD_TESTING=OFF` to omit tests.
- Build [`FlowStability`](docs/validation.md#reproduce-the-experiments)
  separately only to export periodic wave and tunnel diagnostics as CSV.
- The viewer requests OpenGL 4.6 Core on Windows and 4.1 Core on macOS.
  Check the active context with `ctest --test-dir build -C Release -R Viewer.OpenGL -V`.
- GUI tests need a graphical session. Pass `-LE gui` to CTest to skip them.
  Set `AEROLAB_SCREENSHOTS` to an existing directory to capture test images.
- After changing English UI strings, run
  `cmake --build build --config Release --target update_translations`
  and translate new entries in [qml_ru.ts](qml/translations/qml_ru.ts).

If Windows cannot find Qt plugins or QML imports, set `QT6DIR` to the Qt
installation used for the build and retry the GUI tests.

```powershell
$env:QT_PLUGIN_PATH = Join-Path $env:QT6DIR 'plugins'
$env:QML_IMPORT_PATH = Join-Path $env:QT6DIR 'qml'
ctest --test-dir build -C Release -L gui --output-on-failure
```

</details>

[User guide](docs/user-guide.md) · [Architecture](docs/architecture.md)
· [Coding rules](docs/coding-rules.md) · [Conventions](docs/conventions.md)
· [Packaging](docs/architecture.md#packaging-and-releases)
