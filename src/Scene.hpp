#pragma once

#include "Flow.hpp"
#include "Slice.hpp"

#include <vtkActor.h>
#include <vtkColorTransferFunction.h>
#include <vtkImageData.h>
#include <vtkNew.h>
#include <vtkObject.h>
#include <vtkPlaneSource.h>
#include <vtkRenderWindow.h>
#include <vtkRenderer.h>

#include <cmath>
#include <memory>
#include <optional>

struct Snapshot
{
    std::shared_ptr<const flow::Surface> surface;
    std::shared_ptr<const flow::Lines> lines;
    double speed = 0;           // Inlet speed in m/s.
    double pressureLimit = 0;   // Symmetric color scale in Pa. Previews have no pressure field.
    double dynamicPressure = 0; // Pa corresponding to Cp = 1
    flow::Vec3 force{};         // Mean drag, side force and lift in the flow frame (N).
    std::shared_ptr<const flow::SliceField> field;

    bool hasLines() const noexcept { return lines && !lines->empty(); }
    double forceMagnitude() const { return std::hypot(force.x, force.y, force.z); }
};

struct Display
{
    enum class Color
    {
        Uniform,
        Vorticity,
        Pressure,
        PressureCoefficient,
        Speed
    };

    bool lines = true;
    Color color = Color::Vorticity;
    bool grid = true;
    bool animated = true;
    bool forces = true;
    bool resultant = false;
    bool slice = false;
    bool sliceOnly = false;
    flow::SlicePlane plane = flow::SlicePlane::XZ;
    double offset = 0; // L along the normal flow axis

    bool usesPressure() const noexcept
    {
        return color == Color::Pressure || color == Color::PressureCoefficient;
    }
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
    // Normalized viewport coordinates, origin at the upper left.
    [[nodiscard]] std::optional<flow::SliceSample> probe(double x, double y) const;

  private:
    void includeForceBounds();
    void updateSlice(Display options, vtkColorTransferFunction* colors);

    vtkNew<vtkRenderer> renderer_;
    vtkNew<vtkActor> body_;
    vtkNew<vtkActor> lines_;
    vtkNew<vtkActor> slice_;
    vtkNew<vtkPlaneSource> sliceSource_;
    vtkNew<vtkImageData> sliceImage_;
    vtkNew<vtkActor> grid_;
    vtkNew<vtkActor> arrows_;
    vtkNew<vtkRenderer> forceRenderer_;
    vtkNew<vtkActor> drag_;
    vtkNew<vtkActor> lift_;
    vtkNew<vtkActor> side_;
    vtkNew<vtkActor> resultant_;
    vtkNew<vtkColorTransferFunction> vorticityColors_;
    vtkNew<vtkColorTransferFunction> pressureColors_;
    vtkNew<vtkColorTransferFunction> speedColors_;
    std::optional<flow::Slice> plane_;
    Display display_;
    Snapshot snapshot_;
};
