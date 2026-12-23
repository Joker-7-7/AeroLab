#pragma once

#include "Flow.hpp"

#include <vtkActor.h>
#include <vtkColorTransferFunction.h>
#include <vtkNew.h>
#include <vtkObject.h>
#include <vtkRenderWindow.h>
#include <vtkRenderer.h>

#include <cmath>
#include <memory>

struct Snapshot
{
    std::shared_ptr<const flow::Surface> surface;
    std::shared_ptr<const flow::Lines> lines;
    bool flowing = false;
    double pressureLimit = 0;   // Symmetric color scale in Pa. Previews have no pressure field.
    double dynamicPressure = 0; // Pa corresponding to Cp = 1
    flow::Vec3 force{};         // Mean drag, side force and lift in the flow frame (N).

    bool hasLines() const noexcept { return lines && !lines->empty(); }
    double forceMagnitude() const { return std::hypot(force.x, force.y, force.z); }
};

struct Display
{
    enum class PressureScale
    {
        Off,
        Range,
        Dynamic
    };

    bool lines = true;
    bool vorticity = true;
    bool grid = true;
    bool animated = true;
    bool forces = true;
    bool resultant = false;
    PressureScale pressure = PressureScale::Off;
};

// This object and all of its VTK state live exclusively on the scene graph thread.
class Scene final : public vtkObject
{
  public:
    static Scene* New();
    vtkTypeMacro(Scene, vtkObject);

    void initialize(vtkRenderWindow* window);
    void show(const Snapshot& snapshot, Display options);
    void setDisplay(Display options);
    void setFlowPhase(double phase);
    void camera(int view, double aspect);

  private:
    void includeForceBounds();

    vtkNew<vtkRenderer> renderer_;
    vtkNew<vtkActor> body_;
    vtkNew<vtkActor> lines_;
    vtkNew<vtkActor> grid_;
    vtkNew<vtkActor> arrows_;
    vtkNew<vtkRenderer> forceRenderer_;
    vtkNew<vtkActor> drag_;
    vtkNew<vtkActor> lift_;
    vtkNew<vtkActor> side_;
    vtkNew<vtkActor> resultant_;
    vtkNew<vtkColorTransferFunction> vorticityColors_;
    vtkNew<vtkColorTransferFunction> pressureColors_;
    Snapshot snapshot_;
};
