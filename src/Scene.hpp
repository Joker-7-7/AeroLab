#pragma once

#include "Flow.hpp"

#include <vtkActor.h>
#include <vtkColorTransferFunction.h>
#include <vtkNew.h>
#include <vtkObject.h>
#include <vtkRenderer.h>

struct Snapshot
{
    std::shared_ptr<const flow::Surface> surface;
    std::shared_ptr<const flow::Lines> lines;
    bool flowing = false;
    double pressureLimit = 0;   // Symmetric color scale in Pa. Previews have no pressure field.
    double dynamicPressure = 0; // Pa corresponding to Cp = 1

    bool hasLines() const { return lines && !lines->empty(); }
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
    vtkNew<vtkRenderer> renderer_;
    vtkNew<vtkActor> body_;
    vtkNew<vtkActor> lines_;
    vtkNew<vtkActor> grid_;
    vtkNew<vtkActor> arrows_;
    vtkNew<vtkColorTransferFunction> vorticityColors_;
    vtkNew<vtkColorTransferFunction> pressureColors_;
    Snapshot snapshot_;
};
