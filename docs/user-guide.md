# Using AeroLab

[Download and first run](../README.md) · [Force history](#force-history)
· [Grid checks](#grid-and-precision-checks) · [Comparing grids](#comparing-grids) · [Angle sweep](#angle-sweep)
· [Comparing models](#comparing-models)

## Load a model

Choose **Sphere**, **Cube** or **Box**, or drop a closed ASCII or binary STL
into the viewport. The **STL** button opens a file picker. Enter dimensions
in millimeters. For an STL, set **Largest dimension** and AeroLab scales the
other two axes proportionally. Vertices on shared edges must coincide.
Repair self-intersections before importing.

The Windows ZIP includes both sample models in `examples`. On macOS, open
**Show Package Contents** on `AeroLab.app` and look in `Contents/Resources/examples`.
If you use the portable EXE, download the STL files from the links below.

Try [Nozzle.stl](../examples/Nozzle.stl) at **1000 mm** and **12 m/s**.
Leave both angles at zero to align the flow with the channel.

To see the [forces on the Manta wing](../examples/MantaForces.png), load
[Manta.stl](../examples/Manta.stl) with the same size, speed and angles.
Select **Medium** and enable **Local refinement ×2**. Turn off **Streamlines**
and leave **Forces** on to see the drag and lift arrows.

Changing dimensions, speed, angles or grid settings starts a new calculation.
AeroLab remembers your choice of **English** or **Русский**. Switching
language updates the number format while the calculation continues.

## Read the flow

Set **Speed** from 0 to 70 m/s. At zero angles, flow follows +X, positive
side force points along +Y and positive lift along +Z. Positive **Azimuth**
turns the flow toward +Y. Positive **Elevation** tilts it toward +Z.
The force axes rotate with the flow.

Drag to rotate, scroll to zoom, or reset the camera with **3D**, **Side**
or **Top**. Changing the view, colors or animation reuses the current result.

- **Speed** colors the local velocity magnitude from zero to 1.5 times the
  inlet speed. Faster flow uses the last color.
- **Vorticity** highlights local rotation, including shear layers.
  Moving highlights follow the air. Turn off **Animation** for a still view.
- **Pressure** shows static pressure relative to the inlet. Blue indicates
  lower pressure and red higher pressure. The scale is symmetric about zero.
- **Cₚ** uses a fixed scale from −1 to +1. More extreme values use the end
  colors. The readout still shows the full range over the final fluid field.

With **Flow slice** off, click the selected color mode again for a single color.

![Pressure builds in front of the sphere and falls in its wake](../examples/SpherePressure.png)

*This earlier build shows a 500 mm sphere at 12 m/s on uniform Fast.
The red arrow shows 11.51 N of mean drag. See the [current reference
runs](validation.md#grid-sensitivity) for updated loads.*

**Forces** shows drag in red, lift in green and side force in blue.
**Total** shows their vector sum in yellow. All arrows share one scale and
start at the bounding box center, which carries no information about the
center of pressure. Zero components have no arrow. A single nonzero component
turns yellow when **Total** is on.

Leave **Reference area** empty to normalize Cd, Cl and Cy by projected area.
To compare angles with one common area, enter a value in m². This immediately
rescales the displayed coefficients. The forces, lift-to-drag ratio and
reported projected area stay the same. Clear the field to restore the default.

At zero speed, forces and relative pressure are zero. Coefficients and L/D
are undefined. There are no force samples to plot or export.

## Flow slices

After a positive-speed run, select **Flow slice** at the bottom right of
the viewport. Choose **XZ** for a side section, **XY** for a top section
or **YZ** for a cross section. These axes rotate with the wind. X follows
the inlet flow, Y points along side force and Z along lift.

Move the slider along the remaining axis. Zero passes through the model
center. L is the largest model dimension. The slider tooltip gives the
offset in millimeters. **Center** returns to zero. For example, on the
default sphere choose **YZ**, set X to 1 L and select **Speed** to see
the wake one diameter downstream of the center.

To reproduce the [Manta wing screenshot](../examples/MantaSlice.png), use
the [Manta run settings](#load-a-model). Turn off **Streamlines**, **Forces**
and **Grid**. Select **Speed** and **XY**, then set Z to −0.14 L (−140 mm).
The two blue bands show slower air behind the wing.

**Slice only** faces the camera toward the plane and hides the surrounding
scene. You can still rotate and zoom. Choose a camera preset to see the
plane in 3D again. The slice shares the streamlines' color scale and can
stay visible when the lines are off. Hover to read all four quantities
on the plane, even through foreground geometry. Solid voxels are cut out
and have no reading. Their outline depends on the wall grid.

The slice shows the final field, while force arrows show averages.
Moving the slice does not run the solver or change the history. The
plane disappears during a replacement run and returns with the next
positive-speed result if still selected.

## Force history

Choose **Box** and enter **500 × 300 × 200 mm**. Set **Azimuth** to **25°**
and **Elevation** to **15°**. Use **12 m/s**, **Fast** and no local
refinement. Open **Force history** when the run finishes.

![The box has an early drag peak before the shaded averaging window](../examples/BoxForceHistory.png)

*The startup peak falls outside the average. In this earlier build,
mean drag is 11.03 N, lift is 2.56 N and side force is 1.97 N.*

Select **Averaging window** to zoom into the shaded part of **Full run**.
Click a legend entry to hide or restore a curve. Move the pointer across
the plot to read individual samples.

Use **CSV** in the top bar before starting another run. Restarting or
cancelling clears the history and closes the plot. The export includes
startup and uses a decimal point in either language.

```csv
sample,time_s,drag_N,side_force_N,lift_N,in_average
```

Samples start at 1. Each row gives the time at the end of a wall step and
the signed forces in newtons. Filter on `in_average = 1` to reproduce the
reported means and drag standard deviation. Local refinement records two
samples per base step.

If the mean shifts between halves of the averaging window, try a longer
run. If drag alternates on consecutive steps, compare grid resolutions
before interpreting the fluctuation as physical. See the
[drag diagnostics](numerical-model.md#drag-diagnostics).

## Grid and precision checks

**Fast**, **Medium** and **Fine** use 10, 14 and 20 cells per model length.
**Local refinement ×2** doubles resolution around the model, in channels
and in the near wake. It costs memory and time. A 1 m model on refined
Fine has 25 mm spacing near the wall.

- **Thin geometry.** Compare thicknesses and gaps with the wall spacing.
  A box thinner than two cells triggers a warning. A disconnected box
  stops the run. A single STL shell split by the grid triggers a warning.
- **Missing STL features.** Thin layers and unresolved patches can trigger
  warnings. Every closed shell, including a cavity, must contribute at least
  one resolved wall contact. Otherwise the run stops. Check the mesh and
  increase resolution. Small details can still escape detection.
- **Viscosity rounding.** An error above 5% in magnitude on either grid
  triggers a warning. Positive values mean the represented viscosity is
  too high. If rounding removes viscosity entirely, increase the base
  resolution or reduce speed or size. Refining only the wall leaves the
  base spacing unchanged.

## Time convergence

One time window is roughly the time air takes to travel one model length
at inlet speed. **Fixed** runs for six windows. **Auto ×2** allows up to
six extra windows and **Auto ×4** up to eighteen. Automatic runs stop early
if the steady flow checks pass. Progress then jumps to 100%.

Open **Force history** for the [last three windows](numerical-model.md#time-convergence).
Stable force statistics can coexist with a changing wake. **Step limit reached**
means at least one steady flow check still failed. Inspect the history and
compare resolutions before relying on a small force difference.

## Comparing grids

After a positive-speed run, **Compare grids** reuses the result and runs
the other two presets with the same refinement and run length settings.
Automatic runs may finish at different physical times. Keep the STL file
unchanged throughout the comparison.

Check the time diagnostics and warnings first. Then compare Cd, Cl and Cy.
Each plot has its own scale. The comparison uses projected area even if
you set a custom area in the main window. The headline reports the most
[sensitive component](numerical-model.md#comparing-grids) from Medium to Fine.

**Export CSV** saves one row per grid. It includes resolution, simulated
time, warnings, forces, coefficients and changes from the preceding grid.
The first row has no changes. Near-zero baselines have no percentage.
The last row records trend reversals.

Press **Escape** or **Cancel comparison** to keep the original scene and
history. You can reopen a completed comparison until the next simulation.

## Angle sweep

After a positive-speed run, open **Angle sweep** beside **Airflow**. Select
**Elevation** or **Azimuth**. The other angle, model, speed, grid and run
length settings stay fixed. Use increasing whole degrees with a step that
reaches **End** exactly. For example, −10° to 20° in 2° steps gives 16
points. Select **Run sweep**. The original run supplies a matching point.
Keep the STL unchanged throughout the sweep.

The area shown at the top applies to every point. Set **Reference area**
in the main window before starting, or leave it blank to fix the area at
the original run's projection. Select a row or click the plot to inspect
the angle, projected area and simulated time. Switch between Cl, Cd, L/D
and the drag polar (Cl versus Cd). The polar connects points in angle order.

Amber markers indicate a [time check](#time-convergence) that failed or a
warning about geometry, viscosity, drag drift or alternating drag. Check the
table and try a longer run or a finer grid before relying on a trend.

**Stop sweep**, **Close** or **Escape** keeps completed points. **Resume**
restarts the interrupted point. **Export CSV** saves completed rows while
stopped, including both angles, both areas, the forces, coefficients and
diagnostic flags. An empty L/D means zero drag. Starting a different sweep
replaces the report. Starting another main simulation clears it.

## Comparing models

1. Finish a run at positive speed. For a curve comparison, complete the
   [angle sweep](#angle-sweep) now. A stopped sweep contributes only its
   finished points.
2. Select **Save as A** beside **Geometry**. This fixes the reference area
   for both models at the current **Reference area** or, if blank, the
   projection of the main run A.
3. Change the shape, dimensions or STL. Keep the same speed, direction,
   grid and run length settings. The current result becomes B. For curves,
   run a sweep on the same axis for B.
4. Open **Compare A/B**. **Main runs** shows the three forces, Cd, Cl, Cy
   and L/D. A negative drag difference means B has less drag. Check the
   flow and geometry warnings on both cards.

The report shows both values when settings differ and explains why the
differences are blank. Percentages use the magnitude of A and are omitted
[near zero](numerical-model.md#comparing-models). **Angle sweeps** overlays
the two curves when at least two directions match. Click either curve to
inspect the same direction on both models. **Export CSV** writes one row
per metric for the main runs and each matched direction, including the
run settings and warning flags.

A survives new runs and cancellations for the current session. Later
sweeps do not update A. Use **Replace A with B** to capture the current
result, reference area and sweep, or **×** beside **Compare A/B** to clear A.

## Validating sphere drag

Open **Validation** and select **Run validation**. The ten cases can take
several minutes. The main simulation and its history stay intact.
**Stop validation** or closing the dialog keeps completed rows for this
session. **Resume** restarts the interrupted case. **Export CSV** saves
completed rows while stopped. **Run again** replaces a complete report.

See [reference results and command-line reproduction](validation.md).
