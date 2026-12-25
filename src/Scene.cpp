#include "Scene.hpp"
#include "Flow.hpp"

#include <vtkActor.h>
#include <vtkArrowSource.h>
#include <vtkBoundingBox.h>
#include <vtkCamera.h>
#include <vtkCellArray.h>
#include <vtkColorTransferFunction.h>
#include <vtkCommand.h>
#include <vtkDataObject.h>
#include <vtkFloatArray.h>
#include <vtkImageData.h>
#include <vtkLight.h>
#include <vtkMapper.h>
#include <vtkNew.h>
#include <vtkObjectFactory.h>
#include <vtkPlaneSource.h>
#include <vtkPointData.h>
#include <vtkPoints.h>
#include <vtkPolyData.h>
#include <vtkPolyDataMapper.h>
#include <vtkProperty.h>
#include <vtkRenderWindow.h>
#include <vtkRenderer.h>
#include <vtkShaderProperty.h>
#include <vtkTexture.h>
#include <vtkTubeFilter.h>
#include <vtkType.h>
#include <vtkUniforms.h>

#include <algorithm>
#include <cmath>
#include <numbers>

vtkStandardNewMacro(Scene);

namespace
{
vtkIdType append(vtkPoints* points, flow::Vec3 p)
{
    return points->InsertNextPoint(p.x, p.y, p.z);
}

void setMesh(vtkActor* actor, vtkPoints* vertices, vtkCellArray* polygons, vtkFloatArray* normals = nullptr)
{
    vtkNew<vtkPolyData> data;
    data->SetPoints(vertices);
    data->SetPolys(polygons);
    if (normals)
    {
        data->GetPointData()->SetNormals(normals);
    }
    vtkNew<vtkPolyDataMapper> mapper;
    mapper->SetInputData(data);
    actor->SetMapper(mapper);
}

void makeBody(vtkActor* actor, const flow::Surface& mesh)
{
    vtkNew<vtkPoints> points;
    vtkNew<vtkCellArray> triangles;
    vtkNew<vtkFloatArray> normals;
    normals->SetNumberOfComponents(3);
    points->Allocate(mesh.vertices.size());
    normals->Allocate(3 * mesh.normals.size());
    triangles->AllocateEstimate(mesh.triangles.size(), 3);
    for (const auto& p : mesh.vertices)
    {
        append(points, p);
    }
    for (const auto& n : mesh.normals)
    {
        normals->InsertNextTuple3(n.x, n.y, n.z);
    }
    for (const auto& t : mesh.triangles)
    {
        const vtkIdType ids[] = {t[0], t[1], t[2]};
        triangles->InsertNextCell(3, ids);
    }
    setMesh(actor, points, triangles, normals);
    auto* material = actor->GetProperty();
    material->SetColor(0.78, 0.84, 0.94);
    material->SetAmbient(0.14);
    material->SetDiffuse(0.82);
    material->SetSpecular(0.28);
    material->SetSpecularPower(34);
    material->SetInterpolationToPhong();
}

void makeGrid(vtkActor* actor)
{
    vtkNew<vtkPoints> points;
    vtkNew<vtkCellArray> lines;
    for (int i = -10; i <= 10; ++i)
    {
        const double a = i * 0.4;
        const vtkIdType x[] = {append(points, {a, -4, -1.05}), append(points, {a, 4, -1.05})};
        const vtkIdType y[] = {append(points, {-4, a, -1.05}), append(points, {4, a, -1.05})};
        lines->InsertNextCell(2, x);
        lines->InsertNextCell(2, y);
    }
    vtkNew<vtkPolyData> data;
    data->SetPoints(points);
    data->SetLines(lines);
    vtkNew<vtkPolyDataMapper> mapper;
    mapper->SetInputData(data);
    actor->SetMapper(mapper);
    actor->GetProperty()->SetColor(0.23, 0.33, 0.45);
    actor->GetProperty()->SetOpacity(0.38);
    actor->GetProperty()->LightingOff();
    actor->PickableOff();
}

void configureFlowShader(vtkActor* actor)
{
    auto* shader = actor->GetShaderProperty();
    shader->AddVertexShaderReplacement(
        "//VTK::Color::Dec", true, "//VTK::Color::Dec\nin float travelPhase;\nout float linePhase;\n", false);
    shader->AddVertexShaderReplacement("//VTK::Color::Impl", true,
                                       "//VTK::Color::Impl\nlinePhase = travelPhase;\n", false);
    shader->AddFragmentShaderReplacement("//VTK::Color::Dec", true,
                                         "//VTK::Color::Dec\nin float linePhase;\n", false);
    // Keep VTK's scalar colors and lighting. A bright front fades back along the streamline.
    shader->AddFragmentShaderReplacement("//VTK::Light::Impl", true, R"(
        //VTK::Light::Impl
        if (flowAnimated != 0)
        {
            float lag = fract(flowPhase - linePhase);
            float pulse = smoothstep(0.0, 0.02, lag) * (1.0 - smoothstep(0.02, 0.30, lag));
            vec3 color = gl_FragData[0].rgb * (0.68 + 0.42 * pulse);
            gl_FragData[0].rgb = mix(color, vec3(1.0), 0.85 * pow(pulse, 4.0));
        }
    )",
                                         false);
}

void makeLines(vtkActor* actor, const flow::Lines& curves)
{
    vtkNew<vtkPoints> points;
    vtkNew<vtkCellArray> cells;
    vtkNew<vtkFloatArray> spin;
    spin->SetName("Vorticity");
    vtkNew<vtkFloatArray> speed;
    speed->SetName("Speed");
    vtkNew<vtkFloatArray> pressure;
    pressure->SetName("Pressure");
    vtkNew<vtkFloatArray> phase;
    phase->SetName("TravelPhase");
    for (const auto& line : curves)
    {
        // Stagger the pulses so parallel lines don't flash in sync at the inlet.
        const double offset = std::fmod(cells->GetNumberOfCells() * std::numbers::phi, 1.0);
        constexpr double period = 1.4; // L / U
        cells->InsertNextCell(static_cast<int>(line.size()));
        for (const auto& sample : line)
        {
            cells->InsertCellPoint(append(points, sample.point));
            spin->InsertNextValue(static_cast<float>(sample.vorticity));
            speed->InsertNextValue(static_cast<float>(sample.speed));
            pressure->InsertNextValue(static_cast<float>(sample.pressure));
            phase->InsertNextValue(static_cast<float>(sample.travelTime / period + offset));
        }
    }

    vtkNew<vtkPolyData> data;
    data->SetPoints(points);
    data->SetLines(cells);
    data->GetPointData()->AddArray(spin);
    data->GetPointData()->AddArray(speed);
    data->GetPointData()->AddArray(pressure);
    data->GetPointData()->AddArray(phase);

    vtkNew<vtkTubeFilter> tubes;
    tubes->SetInputData(data);
    tubes->SetNumberOfSides(7);
    tubes->SetRadius(0.0045);
    tubes->CappingOn();

    vtkNew<vtkPolyDataMapper> mapper;
    mapper->SetInputConnection(tubes->GetOutputPort());
    mapper->MapDataArrayToVertexAttribute("travelPhase", phase->GetName(),
                                          vtkDataObject::FIELD_ASSOCIATION_POINTS);
    mapper->SetScalarModeToUsePointFieldData();
    mapper->UseLookupTableScalarRangeOn();
    actor->SetMapper(mapper);
    actor->GetProperty()->SetColor(0.18, 0.75, 0.97);
    actor->GetProperty()->SetAmbient(0.77);
    actor->GetProperty()->SetDiffuse(0.23);
    actor->PickableOff();
}

// Small arrowheads at the inlet stay aligned with the actual wind after camera rotations.
void makeArrows(vtkActor* actor, const flow::Frame& frame)
{
    vtkNew<vtkPoints> points;
    vtkNew<vtkCellArray> triangles;
    for (int j = -2; j <= 2; ++j)
    {
        const flow::Vec3 base{-2.15, 0, j * 0.35};
        const auto tip = append(points, frame.toWorld(base + flow::Vec3{0.12, 0, 0}));
        constexpr int sides = 12;
        for (int i = 0; i < sides; ++i)
        {
            const double a = 2 * std::numbers::pi * i / sides;
            append(points, frame.toWorld(base + flow::Vec3{0, 0.03 * std::cos(a), 0.03 * std::sin(a)}));
            const vtkIdType face[] = {tip, tip + 1 + i, tip + 1 + (i + 1) % sides};
            triangles->InsertNextCell(3, face);
        }
    }
    setMesh(actor, points, triangles);
    actor->GetProperty()->SetColor(0.65, 0.92, 1.0);
    actor->GetProperty()->LightingOff();
    actor->PickableOff();
}

void makeForceArrow(vtkActor* actor, flow::Vec3 force, double total, flow::Vec3 color, double width = 1)
{
    // The model's longest dimension is one. Keep the same length scale for all four arrows.
    const double length = 1.35 * (std::hypot(force.x, force.y, force.z) / total);
    if (length == 0)
    {
        actor->SetMapper(nullptr);
        return;
    }

    vtkNew<vtkArrowSource> arrow;
    arrow->SetShaftResolution(20);
    arrow->SetTipResolution(24);
    arrow->SetShaftRadius(width * std::min(0.022, 0.07 * length));
    arrow->SetTipRadius(width * std::min(0.07, 0.21 * length));
    arrow->SetTipLength(std::min(0.38, 0.18 / length));
    vtkNew<vtkPolyDataMapper> mapper;
    mapper->SetInputConnection(arrow->GetOutputPort());
    actor->SetMapper(mapper);

    // vtkArrowSource points along +X from the origin, the model's bounding-box center.
    constexpr double degrees = 180.0 / std::numbers::pi;
    actor->SetScale(length, 1, 1);
    actor->SetOrientation(0, -degrees * std::atan2(force.z, std::hypot(force.x, force.y)),
                          degrees * std::atan2(force.y, force.x));
    actor->GetProperty()->SetColor(color.x, color.y, color.z);
    actor->GetProperty()->SetAmbient(0.78);
    actor->GetProperty()->SetDiffuse(0.22);
    actor->PickableOff();
}
} // namespace

void Scene::initialize(vtkRenderWindow* window)
{
    vorticityColors_->AddRGBPoint(0.0, 0.18, 0.68, 0.98);
    vorticityColors_->AddRGBPoint(0.5, 0.23, 0.88, 0.88);
    vorticityColors_->AddRGBPoint(1.7, 0.99, 0.80, 0.35);
    vorticityColors_->AddRGBPoint(3.5, 1.00, 0.35, 0.21);
    pressureColors_->ClampingOn();

    window->AddRenderer(renderer_);
    renderer_->SetBackground(0.055, 0.091, 0.143);
    renderer_->SetBackground2(0.092, 0.147, 0.222);
    renderer_->GradientBackgroundOn();
    renderer_->UseFXAAOn();
    renderer_->AutomaticLightCreationOff();
    auto light = [this](flow::Vec3 p, flow::Vec3 color, double intensity) {
        vtkNew<vtkLight> source;
        source->SetLightTypeToCameraLight();
        source->SetPosition(p.x, p.y, p.z);
        source->SetColor(color.x, color.y, color.z);
        source->SetIntensity(intensity);
        renderer_->AddLight(source);
    };
    light({-0.65, 0.9, 1}, {1, 0.99, 0.96}, 1.0);
    light({0.7, 0.2, 0.4}, {0.52, 0.7, 1}, 0.52);
    light({0.6, 0.4, -0.75}, {0.55, 0.95, 1.0}, 0.95);

    makeGrid(grid_);
    configureFlowShader(lines_);
    renderer_->AddActor(grid_);
    renderer_->AddActor(body_);
    renderer_->AddActor(slice_);
    vtkNew<vtkPolyDataMapper> sliceMapper;
    sliceMapper->SetInputConnection(sliceSource_->GetOutputPort());
    slice_->SetMapper(sliceMapper);
    vtkNew<vtkTexture> texture;
    texture->SetInputData(sliceImage_);
    texture->SetColorModeToDirectScalars();
    texture->InterpolateOn();
    texture->RepeatOff();
    slice_->SetTexture(texture);
    slice_->PickableOff();
    slice_->GetProperty()->LightingOff();
    renderer_->AddActor(lines_);
    renderer_->AddActor(arrows_);

    // Share camera motion but clear the depth buffer so the body cannot hide short vectors.
    window->SetNumberOfLayers(2);
    forceRenderer_->SetLayer(1);
    forceRenderer_->SetActiveCamera(renderer_->GetActiveCamera());
    forceRenderer_->InteractiveOff();
    window->AddRenderer(forceRenderer_);
    forceRenderer_->AddActor(drag_);
    forceRenderer_->AddActor(lift_);
    forceRenderer_->AddActor(side_);
    forceRenderer_->AddActor(resultant_);
    renderer_->AddObserver(vtkCommand::ResetCameraClippingRangeEvent, this, &Scene::includeForceBounds);
}

void Scene::includeForceBounds()
{
    if (!forceRenderer_->GetDraw())
    {
        return;
    }
    // The interactor fits depth to the main layer after every rotation. Include the arrows
    // even when the streamlines and grid are hidden. The explicit bounds overload emits no event.
    vtkBoundingBox bounds(renderer_->ComputeVisiblePropBounds());
    bounds.AddBounds(forceRenderer_->ComputeVisiblePropBounds());
    double combined[6];
    bounds.GetBounds(combined);
    renderer_->ResetCameraClippingRange(combined);
}

void Scene::show(const Snapshot& s, Display options)
{
    if (s.surface && s.surface != snapshot_.surface)
    {
        makeBody(body_, *s.surface);
        makeArrows(arrows_, s.surface->frame);
    }
    if (s.hasLines() && s.lines != snapshot_.lines)
    {
        makeLines(lines_, *s.lines);
    }
    const double total = s.forceMagnitude();
    if (s.surface && total > 0 && std::isfinite(total))
    {
        const auto& frame = s.surface->frame;
        makeForceArrow(drag_, frame.axial * s.force.x, total, {1, 0.32, 0.29});
        makeForceArrow(lift_, frame.up * s.force.z, total, {0.15, 0.90, 0.46});
        makeForceArrow(side_, frame.lateral * s.force.y, total, {0.20, 0.51, 1});
        makeForceArrow(resultant_, frame.toWorld(s.force), total, {1, 0.83, 0.26}, 1.25);
    }
    if (snapshot_.field != s.field)
    {
        plane_.reset();
        sliceImage_->Initialize();
    }
    snapshot_ = s;
    setDisplay(options);
}

void Scene::updateSlice(Display options, vtkColorTransferFunction* colors)
{
    const bool visible = options.slice && snapshot_.field && snapshot_.surface;
    slice_->SetVisibility(visible);
    if (!visible)
    {
        return;
    }
    slice_->GetProperty()->SetOpacity(options.sliceOnly ? 1.0 : 0.84);
    if (plane_ && display_.slice && display_.plane == options.plane && display_.offset == options.offset &&
        display_.color == options.color)
    {
        return;
    }
    plane_ = snapshot_.field->plane(options.plane, options.offset);
    if (!plane_)
    {
        slice_->VisibilityOff();
        return;
    }
    const auto& plane = *plane_;
    const auto& frame = snapshot_.surface->frame;
    const auto origin = frame.toWorld(plane.origin);
    const auto right = frame.toWorld(plane.point(1, 0));
    const auto top = frame.toWorld(plane.point(0, 1));
    sliceSource_->SetOrigin(origin.x, origin.y, origin.z);
    sliceSource_->SetPoint1(right.x, right.y, right.z);
    sliceSource_->SetPoint2(top.x, top.y, top.z);

    // Four texels per base cell align the mask with both coarse and fine cell faces.
    const int density = 4 * snapshot_.field->resolution();
    const int width = static_cast<int>(density * std::sqrt(plane.horizontal.dot(plane.horizontal)));
    const int height = static_cast<int>(density * std::sqrt(plane.vertical.dot(plane.vertical)));
    const auto* dimensions = sliceImage_->GetDimensions();
    if (dimensions[0] != width || dimensions[1] != height)
    {
        sliceImage_->SetDimensions(width, height, 1);
        sliceImage_->AllocateScalars(VTK_UNSIGNED_CHAR, 4);
    }
    auto* pixel = static_cast<unsigned char*>(sliceImage_->GetScalarPointer());
    const bool pressure = options.usesPressure();
    for (int j = 0; j < height; ++j)
    {
        for (int i = 0; i < width; ++i, pixel += 4)
        {
            const auto value = snapshot_.field->sample(plane.point((i + 0.5) / width, (j + 0.5) / height));
            if (!value)
            {
                std::fill_n(pixel, 4, 0);
                continue;
            }
            const double scalar = pressure                                 ? value->pressure
                                  : options.color == Display::Color::Speed ? value->speed
                                                                           : value->vorticity;
            const auto* rgb = colors->MapValue(scalar);
            std::copy_n(rgb, 3, pixel);
            pixel[3] = 255;
        }
    }
    sliceImage_->Modified();
}

void Scene::setDisplay(Display options)
{
    const bool isolate = options.slice && options.sliceOnly && snapshot_.field;
    body_->SetVisibility(!isolate && snapshot_.surface != nullptr);
    lines_->SetVisibility(!isolate && options.lines && snapshot_.hasLines());
    lines_->GetShaderProperty()->GetFragmentCustomUniforms()->SetUniformi("flowAnimated", options.animated);
    using Color = Display::Color;
    const bool pressure = options.usesPressure();
    // Cp is linear in gauge pressure. Mapping +/-q to the endpoints gives a fixed Cp scale of +/-1.
    const double limit =
        options.color == Color::PressureCoefficient ? snapshot_.dynamicPressure : snapshot_.pressureLimit;
    if (pressure && limit > 0 && pressureColors_->GetRange()[1] != limit)
    {
        pressureColors_->RemoveAllPoints();
        pressureColors_->AddRGBPoint(-limit, 0.20, 0.36, 1.00);
        pressureColors_->AddRGBPoint(-0.3 * limit, 0.19, 0.68, 1.00);
        pressureColors_->AddRGBPoint(0, 0.61, 0.70, 0.79);
        pressureColors_->AddRGBPoint(0.3 * limit, 1.00, 0.67, 0.26);
        pressureColors_->AddRGBPoint(limit, 1.00, 0.28, 0.20);
    }
    const double speed = snapshot_.speed;
    if (options.color == Color::Speed && speed > 0 && speedColors_->GetRange()[1] != 1.5 * speed)
    {
        speedColors_->RemoveAllPoints();
        speedColors_->AddRGBPoint(0, 0.10, 0.14, 0.39);
        speedColors_->AddRGBPoint(0.5 * speed, 0.12, 0.45, 0.91);
        speedColors_->AddRGBPoint(speed, 0.12, 0.80, 0.71);
        speedColors_->AddRGBPoint(1.25 * speed, 0.99, 0.84, 0.35);
        speedColors_->AddRGBPoint(1.5 * speed, 1.00, 0.35, 0.21);
    }
    auto* colors = pressure                        ? pressureColors_.GetPointer()
                   : options.color == Color::Speed ? speedColors_.GetPointer()
                                                   : vorticityColors_.GetPointer();
    if (auto* mapper = lines_->GetMapper())
    {
        mapper->SetScalarVisibility(pressure ? limit > 0 : options.color != Color::Uniform);
        mapper->SelectColorArray(pressure                        ? "Pressure"
                                 : options.color == Color::Speed ? "Speed"
                                                                 : "Vorticity");
        mapper->SetLookupTable(colors);
    }
    updateSlice(options, colors);
    display_ = options;
    arrows_->SetVisibility(!isolate && options.lines && speed > 0);
    grid_->SetVisibility(!isolate && options.grid);
    const double total = snapshot_.forceMagnitude();
    forceRenderer_->SetDraw(!isolate && snapshot_.surface && total > 0 && std::isfinite(total) &&
                            (options.forces || options.resultant));
    // Let the resultant replace a coincident component to avoid coplanar arrow caps.
    const auto visible = [options, total](double component) {
        return options.forces && component != 0 && (!options.resultant || std::abs(component) < total);
    };
    drag_->SetVisibility(visible(snapshot_.force.x));
    lift_->SetVisibility(visible(snapshot_.force.z));
    side_->SetVisibility(visible(snapshot_.force.y));
    resultant_->SetVisibility(options.resultant);
    renderer_->ResetCameraClippingRange();
}

void Scene::setFlowPhase(double phase)
{
    lines_->GetShaderProperty()->GetFragmentCustomUniforms()->SetUniformf("flowPhase",
                                                                          static_cast<float>(phase));
}

std::optional<flow::SliceSample> Scene::probe(double x, double y) const
{
    if (!plane_ || !slice_->GetVisibility() || !snapshot_.field || !snapshot_.surface)
    {
        return std::nullopt;
    }
    // The viewer uses parallel projection. Invert the projected edges to pick the slice
    // independently of the model, force arrows and streamlines in front of it.
    const auto project = [&](flow::Vec3 p) {
        auto point = snapshot_.surface->frame.toWorld(p);
        renderer_->SetWorldPoint(point.x, point.y, point.z, 1);
        renderer_->WorldToDisplay();
        const auto* screen = renderer_->GetDisplayPoint();
        return flow::Vec3{screen[0], screen[1], 0};
    };
    const auto origin = project(plane_->origin);
    const auto right = project(plane_->point(1, 0)) - origin;
    const auto up = project(plane_->point(0, 1)) - origin;
    const auto* size = renderer_->GetSize();
    const auto cursor = flow::Vec3{x * size[0], (1 - y) * size[1], 0} - origin;
    const double det = right.x * up.y - right.y * up.x;
    if (std::abs(det) < 1e-6)
    {
        return std::nullopt;
    }
    const double u = (cursor.x * up.y - cursor.y * up.x) / det;
    const double v = (right.x * cursor.y - right.y * cursor.x) / det;
    if (!(u >= 0 && u <= 1 && v >= 0 && v <= 1))
    {
        return std::nullopt;
    }
    return snapshot_.field->sample(plane_->point(u, v));
}

void Scene::camera(int view, double aspect)
{
    auto* c = renderer_->GetActiveCamera();
    c->ParallelProjectionOn();
    if (view == 3 && plane_ && snapshot_.surface)
    {
        const auto& frame = snapshot_.surface->frame;
        const auto center = frame.toWorld(plane_->point(0.5, 0.5));
        const auto normal = display_.plane == flow::SlicePlane::XY   ? frame.up
                            : display_.plane == flow::SlicePlane::YZ ? frame.axial
                                                                     : frame.lateral * -1;
        const auto eye = center + normal * 10;
        const auto up = frame.toWorld(plane_->vertical);
        c->SetFocalPoint(center.x, center.y, center.z);
        c->SetPosition(eye.x, eye.y, eye.z);
        c->SetViewUp(up.x, up.y, up.z);
        const auto& h = plane_->horizontal;
        c->SetParallelScale(0.53 *
                            std::max(std::sqrt(up.dot(up)), std::sqrt(h.dot(h)) / std::max(0.6, aspect)));
        renderer_->ResetCameraClippingRange();
        return;
    }
    c->SetFocalPoint(0.15, 0, 0);
    if (view == 1)
    {
        c->SetPosition(0.15, -8, 0);
    }
    else if (view == 2)
    {
        c->SetPosition(0.15, 0, 8);
    }
    else
    {
        c->SetPosition(-3.3, -9, 3.25);
    }
    c->SetViewUp(0, view == 2 ? 1 : 0, view == 2 ? 0 : 1);
    c->SetParallelScale(std::max(1.65, 3.22 / std::max(0.6, aspect)));
    renderer_->ResetCameraClippingRange();
}
