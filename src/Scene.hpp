#pragma once

#include "Flow.hpp"

#include <vtkActor.h>
#include <vtkNew.h>
#include <vtkObject.h>
#include <vtkRenderer.h>

struct Snapshot
{
    std::shared_ptr<const flow::Surface> surface;
    std::shared_ptr<const flow::Lines> lines;
    bool flowing = false;

    bool hasLines() const { return lines && !lines->empty(); }
};

struct Display
{
    bool lines = true;
    bool vorticity = true;
    bool grid = true;
    bool animated = true;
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
    Snapshot snapshot_;
};
