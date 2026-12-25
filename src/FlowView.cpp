#include "FlowView.hpp"
#include "AngleStudy.hpp"
#include "Comparison.hpp"
#include "Flow.hpp"
#include "GridStudy.hpp"
#include "Scene.hpp"
#include "Slice.hpp"
#include "Validation.hpp"

#include <QEvent>
#include <QFileInfo>
#include <QIODevice>
#include <QList>
#include <QLocale>
#include <QMetaEnum>
#include <QMetaObject>
#include <QQuickItem>
#include <QSaveFile>
#include <QString>
#include <QSurfaceFormat>
#include <QTextStream>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include <QQuickVTKItem.h>
#include <vtkNew.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <exception>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <stop_token>
#include <utility>
#include <vector>

namespace
{
bool saveCsv(const QUrl& file, auto write)
{
    if (!file.isLocalFile())
    {
        return false;
    }
    QSaveFile output(file.toLocalFile());
    if (!output.open(QIODevice::WriteOnly))
    {
        return false;
    }
    QTextStream csv(&output);
    csv.setLocale(QLocale::c());
    csv.setRealNumberPrecision(std::numeric_limits<double>::max_digits10);
    try
    {
        write(csv);
    }
    catch (const std::exception&)
    {
        // The core serializer can throw. Leaving the file uncommitted preserves the previous export.
        return false;
    }
    csv.flush();
    return csv.status() == QTextStream::Ok && output.commit();
}

QString sensitivityName(flow::GridSensitivity value)
{
    switch (value)
    {
    case flow::GridSensitivity::Low:
        return QStringLiteral("low");
    case flow::GridSensitivity::Moderate:
        return QStringLiteral("moderate");
    case flow::GridSensitivity::High:
        return QStringLiteral("high");
    }
    Q_UNREACHABLE();
}
} // namespace

void FlowView::configureGraphics()
{
    QQuickVTKItem::setGraphicsApi();
    // Keep VTK's framebuffer settings and override its default context version.
    auto format = QSurfaceFormat::defaultFormat();
    format.setRenderableType(QSurfaceFormat::OpenGL);
    format.setProfile(QSurfaceFormat::CoreProfile);
#if defined(Q_OS_MACOS)
    format.setVersion(4, 1); // Highest native OpenGL version on macOS.
#else
    format.setVersion(4, 6);
#endif
    QSurfaceFormat::setDefaultFormat(format);
}

FlowView::FlowView(QQuickItem* parent) : QQuickVTKItem(parent)
{
    pool_.setMaxThreadCount(1);
    connect(this, &FlowView::displayChanged, this, [this] {
        ++probeRequest_;
        dispatch_async([options = displayOptions()](vtkRenderWindow*, vtkUserData data) {
            Scene::SafeDownCast(data)->setDisplay(options);
        });
    });
}

FlowView::~FlowView()
{
    cancellation_.request_stop();
    pool_.clear();
    // The worker may post a queued invocation to this item until it returns.
    pool_.waitForDone();
}

bool FlowView::event(QEvent* event)
{
    // VTK 9.5 on Qt 6 forwards even queued QObject calls to the interactor.
    // Preserve Qt's delivery and destruction semantics for non-input events.
    if (event->type() == QEvent::MetaCall || event->type() == QEvent::DeferredDelete)
    {
        return QQuickItem::event(event);
    }
    return QQuickVTKItem::event(event);
}

QQuickVTKItem::vtkUserData FlowView::initializeVTK(vtkRenderWindow* window)
{
    vtkNew<Scene> scene;
    scene->initialize(window);
    scene->show(snapshot_, displayOptions());
    scene->setFlowPhase(flowPhase_);
    scene->camera(cameraView_, width() / std::max(1.0, height()));
    return scene;
}

void FlowView::camera(int view)
{
    ++probeRequest_;
    cameraView_ = view;
    const auto aspect = width() / std::max(1.0, height());
    dispatch_async([view, aspect](vtkRenderWindow*, vtkUserData data) {
        Scene::SafeDownCast(data)->camera(view, aspect);
    });
}

Display FlowView::displayOptions() const noexcept
{
    return {.lines = linesVisible_,
            .color = static_cast<Display::Color>(lineColor_),
            .grid = gridVisible_,
            .animated = animationEnabled_,
            .forces = forcesVisible_,
            .resultant = resultantVisible_,
            .slice = sliceVisible_,
            .sliceOnly = sliceOnly_,
            .plane = static_cast<flow::SlicePlane>(slicePlane_),
            .offset = sliceOffset_};
}

void FlowView::probeSlice(double x, double y)
{
    const auto request = ++probeRequest_;
    if (!sliceVisible_ || !snapshot_.field || !(x >= 0 && x <= 1 && y >= 0 && y <= 1))
    {
        emit sliceProbed({});
        return;
    }
    dispatch_async([this, request, x, y](vtkRenderWindow*, vtkUserData data) {
        const auto sample = Scene::SafeDownCast(data)->probe(x, y);
        QMetaObject::invokeMethod(
            this,
            [this, request, sample] {
                if (request != probeRequest_)
                {
                    return;
                }
                QVariantMap values;
                if (sample && snapshot_.dynamicPressure > 0)
                {
                    values = {{"speed", sample->speed},
                              {"pressure", sample->pressure},
                              {"cp", sample->pressure / snapshot_.dynamicPressure},
                              {"vorticity", sample->vorticity}};
                }
                emit sliceProbed(values);
            },
            Qt::QueuedConnection);
    });
}

void FlowView::advanceFlow(double seconds)
{
    const double phase = flowPhase_ + seconds * playbackRate_;
    if (!std::isfinite(phase))
    {
        return;
    }
    flowPhase_ = std::fmod(phase, 1.0);
    dispatch_async([phase = flowPhase_](vtkRenderWindow*, vtkUserData data) {
        Scene::SafeDownCast(data)->setFlowPhase(phase);
    });
}

void FlowView::present(Snapshot snapshot)
{
    ++probeRequest_;
    snapshot_ = std::move(snapshot);
    dispatch_async([state = snapshot_, options = displayOptions()](vtkRenderWindow*, vtkUserData data) {
        Scene::SafeDownCast(data)->show(state, options);
    });
}

bool FlowView::clearRun()
{
    cancellation_.request_stop();
    pool_.clear();
    clearStudy();
    studyInput_.reset();
    const bool hadAngles = angleSweep_.has_value();
    angleSweep_.reset();
    angleRows_.clear();
    sweeping_ = false;
    angleProgress_ = 0;
    angleError_.clear();
    validating_ = false;
    validationProgress_ = 0;
    progress_ = 0;
    result_.clear();
    forceHistory_.clear();
    error_.clear();
    stlResolutionWarning_ = false;
    return hadAngles;
}

void FlowView::clearStudy()
{
    study_.reset();
    studying_ = false;
    studyResolution_ = 0;
    studyProgress_ = 0;
    studyError_.clear();
}

void FlowView::cancel()
{
    if (!running_ && !validating_ && progress_ == 0 && validationProgress_ == 0 && error_.isEmpty())
    {
        return;
    }
    const bool hadAngles = clearRun();
    running_ = false;
    present({snapshot_.surface});
    emit statusChanged();
    if (hadAngles)
    {
        emit angleStudyChanged();
    }
}

QVariantMap FlowView::forceSeries() const
{
    if (forceHistory_.empty())
    {
        return {};
    }
    QVariantList time, drag, side, lift;
    for (auto* values : {&time, &drag, &side, &lift})
    {
        values->reserve(forceHistory_.size());
    }
    int start = -1;
    for (const auto& sample : forceHistory_)
    {
        if (sample.inAverage && start < 0)
        {
            start = static_cast<int>(time.size());
        }
        time.append(sample.time);
        drag.append(sample.drag);
        side.append(sample.sideForce);
        lift.append(sample.lift);
    }
    return {{"time", time}, {"drag", drag}, {"side", side}, {"lift", lift}, {"averageStart", start}};
}

bool FlowView::saveForceHistory(const QUrl& file) const
{
    return !forceHistory_.empty() && saveCsv(file, [&](QTextStream& csv) {
        csv << "sample,time_s,drag_N,side_force_N,lift_N,in_average\n";
        int number = 0;
        for (const auto& sample : forceHistory_)
        {
            csv << ++number << ',' << sample.time << ',' << sample.drag << ',' << sample.sideForce << ','
                << sample.lift << ',' << int(sample.inAverage) << '\n';
        }
    });
}

void FlowView::startGridStudy(const QList<int>& resolutions)
{
    if (!studyInput_ || studying_ || validating_ || sweeping_)
    {
        return;
    }
    if (resolutions.size() != 3)
    {
        if (studyError_ == "InvalidSettings" && !study_ && studyResolution_ == 0 && studyProgress_ == 0)
        {
            return;
        }
        clearStudy();
        studyError_ = "InvalidSettings";
        emit statusChanged();
        return;
    }
    clearStudy();
    const std::array grids{resolutions[0], resolutions[1], resolutions[2]};
    cancellation_.request_stop();
    cancellation_ = std::stop_source{};
    studying_ = true;
    pool_.start([this, grids, input = *studyInput_, stop = cancellation_.get_token()] {
        try
        {
            const auto report = [this, stop](int resolution, int percent) {
                post(stop, [this, resolution, percent] {
                    studyResolution_ = resolution;
                    studyProgress_ = percent;
                    emit statusChanged();
                });
            };
            if (const auto study = input.run(grids, stop, report))
            {
                post(stop, [this, study] {
                    study_ = study;
                    studyProgress_ = 100;
                    studying_ = false;
                    emit statusChanged();
                });
            }
        }
        catch (const std::exception& e)
        {
            post(stop, [this, error = QString::fromUtf8(e.what())] {
                studyError_ = error;
                studying_ = false;
                emit statusChanged();
            });
        }
    });
    emit statusChanged();
}

void FlowView::cancelGridStudy()
{
    if (studying_)
    {
        cancellation_.request_stop();
        pool_.clear();
        clearStudy();
        emit statusChanged();
    }
}

QVariantMap FlowView::gridStudy() const
{
    if (!study_)
    {
        return {};
    }
    QVariantList rows, reversed;
    for (bool reversal : study_->nonMonotonic)
    {
        reversed.append(reversal);
    }
    for (std::size_t i = 0; i < study_->samples.size(); ++i)
    {
        const auto& row = study_->samples[i];
        QVariantList loads;
        for (std::size_t j = 0; j < row.forces.size(); ++j)
        {
            QVariantMap load{{"force", row.forces[j]}, {"coefficient", row.coefficients[j]}};
            if (i)
            {
                const auto& change = study_->changes[i - 1][j];
                load.insert("deltaForce", change.force);
                load.insert("deltaCoefficient", change.coefficient);
                load.insert("sensitivity", sensitivityName(change.sensitivity));
                if (change.relative)
                {
                    load.insert("relative", *change.relative);
                }
            }
            loads.append(load);
        }
        rows.append(QVariantMap{{"resolution", row.resolution},
                                {"wallResolution", row.wallResolution},
                                {"steps", row.steps},
                                {"time", row.time},
                                {"area", row.area},
                                {"stable", row.stable},
                                {"steady", row.steady},
                                {"geometryWarning", row.geometryWarning},
                                {"viscosityWarning", row.viscosityWarning},
                                {"loads", loads}});
    }
    return {
        {"rows", rows}, {"nonMonotonic", reversed}, {"sensitivity", sensitivityName(study_->sensitivity)}};
}

bool FlowView::saveGridStudy(const QUrl& file) const
{
    if (!study_)
    {
        return false;
    }
    return saveCsv(file, [&](QTextStream& csv) {
        csv << "base_cells_per_L,wall_cells_per_L,steps,time_s,projected_area_m2,"
               "force_statistics_stable,"
               "steady,geometry_warning,viscosity_warning,drag_N,lift_N,side_force_N,Cd,Cl,Cy,"
               "abs_delta_drag_N,abs_delta_Cd,relative_Cd_pct,Cd_sensitivity,"
               "abs_delta_lift_N,abs_delta_Cl,relative_Cl_pct,Cl_sensitivity,"
               "abs_delta_side_N,abs_delta_Cy,relative_Cy_pct,Cy_sensitivity,"
               "Cd_non_monotonic,Cl_non_monotonic,Cy_non_monotonic\n";
        for (std::size_t i = 0; i < study_->samples.size(); ++i)
        {
            const auto& row = study_->samples[i];
            csv << row.resolution << ',' << row.wallResolution << ',' << row.steps << ',' << row.time << ','
                << row.area << ',' << int(row.stable) << ',' << int(row.steady) << ','
                << int(row.geometryWarning) << ',' << int(row.viscosityWarning);
            for (double force : row.forces)
            {
                csv << ',' << force;
            }
            for (double coefficient : row.coefficients)
            {
                csv << ',' << coefficient;
            }
            for (std::size_t j = 0; j < row.forces.size(); ++j)
            {
                if (i == 0)
                {
                    csv << ",,,,";
                    continue;
                }
                const auto& change = study_->changes[i - 1][j];
                csv << ',' << change.force << ',' << change.coefficient << ',';
                if (change.relative)
                {
                    csv << 100 * *change.relative;
                }
                csv << ',' << sensitivityName(change.sensitivity);
            }
            for (bool reversed : study_->nonMonotonic)
            {
                csv << ',';
                if (i + 1 == study_->samples.size())
                {
                    csv << int(reversed);
                }
            }
            csv << '\n';
        }
    });
}

int FlowView::angleCount(SweepAxis axis, int first, int last, int step, double area) const
{
    return flow::AngleSweep{static_cast<flow::SweepAxis>(axis), first, last, step, area}.count();
}

void FlowView::startAngleStudy(SweepAxis axis, int first, int last, int step, double area)
{
    if (!studyInput_ || studying_ || validating_ || sweeping_)
    {
        return;
    }
    const flow::AngleSweep sweep{static_cast<flow::SweepAxis>(axis), first, last, step, area};
    const int count = sweep.count();
    if (!count)
    {
        if (angleError_ != "InvalidAngleSweep")
        {
            angleError_ = "InvalidAngleSweep";
            emit statusChanged();
        }
        return;
    }
    const bool reset = angleSweep_ != sweep || static_cast<int>(angleRows_.size()) == count;
    if (reset)
    {
        angleRows_.reserve(count);
        angleRows_.clear();
        angleSweep_ = sweep;
    }
    cancellation_.request_stop();
    cancellation_ = std::stop_source{};
    const auto stop = cancellation_.get_token();
    sweeping_ = true;
    angleProgress_ = 0;
    angleError_.clear();
    pool_.start([this, stop, sweep, count, input = *studyInput_, next = static_cast<int>(angleRows_.size())] {
        try
        {
            const auto progress = [this, stop](int percent) {
                post(stop, [this, percent] {
                    if (angleProgress_ != percent)
                    {
                        angleProgress_ = percent;
                        emit statusChanged();
                    }
                });
            };
            for (int i = next; i < count; ++i)
            {
                const auto row = sweep.run(input, i, stop, progress);
                if (!row)
                {
                    return;
                }
                post(stop, [this, stop, result = *row, done = i + 1 == count] {
                    angleRows_.push_back(result);
                    sweeping_ = !done;
                    angleProgress_ = done ? 100 : 0;
                    emit angleStudyChanged();
                    if (!stop.stop_requested())
                    {
                        emit statusChanged();
                    }
                });
            }
        }
        catch (const std::exception& e)
        {
            post(stop, [this, error = QString::fromUtf8(e.what())] {
                sweeping_ = false;
                angleError_ = error;
                emit statusChanged();
            });
        }
    });
    if (reset)
    {
        emit angleStudyChanged();
    }
    if (!stop.stop_requested())
    {
        emit statusChanged();
    }
}

void FlowView::cancelAngleStudy()
{
    if (sweeping_)
    {
        cancellation_.request_stop();
        pool_.clear();
        sweeping_ = false;
        angleProgress_ = 0;
        emit statusChanged();
    }
}

namespace
{
QVariantMap pointValues(const flow::AngleSample& point)
{
    const auto& g = point.grid;
    QVariantMap row{{"azimuth", point.azimuth},
                    {"elevation", point.elevation},
                    {"area", g.area},
                    {"time", g.time},
                    {"drag", g.forces[0]},
                    {"lift", g.forces[1]},
                    {"sideForce", g.forces[2]},
                    {"cd", point.coefficients[0]},
                    {"cl", point.coefficients[1]},
                    {"cy", point.coefficients[2]},
                    {"stable", g.stable},
                    {"steady", g.steady},
                    {"geometryWarning", g.geometryWarning},
                    {"viscosityWarning", g.viscosityWarning},
                    {"driftWarning", g.driftWarning},
                    {"oscillationWarning", g.oscillationWarning}};
    if (g.liftToDrag)
    {
        row.insert("liftToDrag", *g.liftToDrag);
    }
    return row;
}

QVariantMap runValues(const flow::RunSnapshot& run, const flow::AngleSample& point)
{
    const auto& s = run.settings;
    auto values = pointValues(point);
    values.insert("shape", static_cast<int>(s.shape));
    if (s.shape == flow::Shape::Stl)
    {
        values.insert("fileName", QFileInfo(QString::fromStdString(s.stlPath)).fileName());
    }
    QVariantList size{s.size.x * 1000};
    if (s.shape == flow::Shape::Box)
    {
        size.append(s.size.y * 1000);
        size.append(s.size.z * 1000);
    }
    values.insert("sizeMm", size);
    values.insert("speed", s.speed);
    values.insert("resolution", s.resolution);
    values.insert("refine", s.refine);
    values.insert("extraWindows", s.maxExtraWindows);
    values.insert("points", static_cast<int>(run.points.size()));
    if (run.axis)
    {
        values.insert("axis", static_cast<int>(*run.axis));
    }
    return values;
}
} // namespace

QVariantMap FlowView::angleStudy() const
{
    if (!angleSweep_)
    {
        return {};
    }
    QVariantList rows;
    rows.reserve(angleRows_.size());
    for (const auto& point : angleRows_)
    {
        rows.append(pointValues(point));
    }
    return {{"axis", static_cast<int>(angleSweep_->axis)},
            {"first", angleSweep_->first},
            {"last", angleSweep_->last},
            {"step", angleSweep_->step},
            {"referenceArea", angleSweep_->referenceArea},
            {"rows", rows}};
}

bool FlowView::saveAngleStudy(const QUrl& file) const
{
    if (sweeping_ || !angleSweep_ || angleRows_.empty())
    {
        return false;
    }
    return saveCsv(file, [&](QTextStream& csv) {
        csv << "azimuth_deg,elevation_deg,speed_m_s,base_cells_per_L,wall_cells_per_L,steps,time_s,"
               "projected_area_m2,reference_area_m2,drag_N,lift_N,side_force_N,Cd,Cl,Cy,lift_to_drag,"
               "stable,steady,geometry_warning,viscosity_warning,drift_warning,oscillation_warning\n";
        for (const auto& point : angleRows_)
        {
            const auto& g = point.grid;
            csv << point.azimuth << ',' << point.elevation << ',' << studyInput_->settings().speed << ','
                << g.resolution << ',' << g.wallResolution << ',' << g.steps << ',' << g.time << ',' << g.area
                << ',' << angleSweep_->referenceArea << ',';
            for (double force : g.forces)
            {
                csv << force << ',';
            }
            for (double coefficient : point.coefficients)
            {
                csv << coefficient << ',';
            }
            if (g.liftToDrag)
            {
                csv << *g.liftToDrag;
            }
            csv << ',' << int(g.stable) << ',' << int(g.steady) << ',' << int(g.geometryWarning) << ','
                << int(g.viscosityWarning) << ',' << int(g.driftWarning) << ',' << int(g.oscillationWarning)
                << '\n';
        }
    });
}

bool FlowView::canCompare() const noexcept
{
    return studyInput_ && !running_ && !studying_ && !sweeping_ && !validating_;
}

flow::RunSnapshot FlowView::currentRun() const
{
    return {studyInput_->settings(), studyInput_->original(),
            angleSweep_ ? std::optional{angleSweep_->axis} : std::nullopt, angleRows_};
}

bool FlowView::pinBaseline(double referenceArea)
{
    if (!canCompare() || referenceArea < 0 || !std::isfinite(referenceArea))
    {
        return false;
    }
    const double area = referenceArea > 0 ? referenceArea : studyInput_->original().area;
    const bool notify = !baseline_;
    try
    {
        const double scale = flow::referenceForce(studyInput_->settings().speed, area);
        static_cast<void>(studyInput_->original().coefficientsFor(scale));
        baseline_ = currentRun();
        baselineArea_ = area;
    }
    catch (const std::exception&)
    {
        return false;
    }
    if (notify)
    {
        emit baselineChanged();
    }
    return true;
}

void FlowView::clearBaseline()
{
    if (baseline_)
    {
        baseline_.reset();
        baselineArea_ = 0;
        emit baselineChanged();
    }
}

QVariantMap FlowView::comparison() const
{
    if (!baseline_ || !canCompare())
    {
        return {};
    }
    try
    {
        const auto current = currentRun();
        const auto report = flow::compareRuns(*baseline_, current, baselineArea_);
        QVariantList metrics, aRows, bRows;
        for (const auto& metric : report.main.metrics)
        {
            QVariantMap row;
            if (metric.a)
            {
                row.insert("a", *metric.a);
            }
            if (metric.b)
            {
                row.insert("b", *metric.b);
            }
            if (metric.delta)
            {
                row.insert("delta", *metric.delta);
            }
            if (metric.relative)
            {
                row.insert("relative", *metric.relative);
            }
            metrics.append(row);
        }
        for (const auto& pair : report.points)
        {
            aRows.append(pointValues(pair.a));
            bRows.append(pointValues(pair.b));
        }
        return {{"a", runValues(*baseline_, report.main.a)},
                {"b", runValues(current, report.main.b)},
                {"referenceArea", baselineArea_},
                {"speedMismatch", report.speedMismatch},
                {"gridMismatch", report.gridMismatch},
                {"durationMismatch", report.durationMismatch},
                {"directionMismatch", report.directionMismatch},
                {"metrics", metrics},
                {"aRows", aRows},
                {"bRows", bRows}};
    }
    catch (const std::exception& e)
    {
        return {{"error", QString::fromUtf8(e.what())}};
    }
}

bool FlowView::saveComparison(const QUrl& file) const
{
    if (!baseline_ || !canCompare())
    {
        return false;
    }
    return saveCsv(file, [&](QTextStream& csv) {
        const auto current = currentRun();
        const auto report = flow::compareRuns(*baseline_, current, baselineArea_);
        csv << "case,reference_area_m2,metric,A,B,delta_B_minus_A,change_pct";
        for (const char side : {'A', 'B'})
        {
            for (const auto* column :
                 {"shape", "size_x_m", "size_y_m", "size_z_m", "azimuth_deg", "elevation_deg", "speed_m_s",
                  "projected_m2", "base_cells_per_L", "wall_cells_per_L", "max_extra_windows", "time_s",
                  "stable", "steady", "geometry_warning", "viscosity_warning", "drift_warning",
                  "oscillation_warning"})
            {
                csv << ',' << column << '_' << side;
            }
        }
        csv << '\n';
        const auto shapes = QMetaEnum::fromType<Shape>();
        const auto writeRun = [&](const flow::Settings& s, const flow::AngleSample& point) {
            const auto& g = point.grid;
            csv << ',' << shapes.valueToKey(static_cast<int>(s.shape)) << ',' << s.size.x << ',';
            if (s.shape == flow::Shape::Box)
            {
                csv << s.size.y << ',' << s.size.z;
            }
            else
            {
                csv << ',';
            }
            csv << ',' << point.azimuth << ',' << point.elevation << ',' << s.speed << ',' << g.area << ','
                << g.resolution << ',' << g.wallResolution << ',' << s.maxExtraWindows << ',' << g.time << ','
                << int(g.stable) << ',' << int(g.steady) << ',' << int(g.geometryWarning) << ','
                << int(g.viscosityWarning) << ',' << int(g.driftWarning) << ',' << int(g.oscillationWarning);
        };
        const auto writePoint = [&](const char* name, const flow::ComparisonPoint& pair) {
            static constexpr std::array names{"drag_N", "lift_N", "side_force_N", "Cd",
                                              "Cl",     "Cy",     "lift_to_drag"};
            for (std::size_t i = 0; i < pair.metrics.size(); ++i)
            {
                const auto& m = pair.metrics[i];
                csv << name << ',' << baselineArea_ << ',' << names[i];
                for (const auto& value : {m.a, m.b, m.delta})
                {
                    csv << ',';
                    if (value)
                    {
                        csv << *value;
                    }
                }
                csv << ',';
                if (m.relative)
                {
                    csv << 100 * *m.relative;
                }
                writeRun(baseline_->settings, pair.a);
                writeRun(current.settings, pair.b);
                csv << '\n';
            }
        };
        writePoint("main", report.main);
        for (const auto& pair : report.points)
        {
            writePoint("sweep", pair);
        }
    });
}

QVariantList FlowView::validationRows() const
{
    QVariantList rows;
    const auto cases = flow::sphereCases();
    for (std::size_t i = 0; i < cases.size(); ++i)
    {
        const auto& c = cases[i];
        QVariantMap row{{"re", c.reynolds},
                        {"reference", c.referenceCd},
                        {"measured", c.measured},
                        {"resolution", c.resolution},
                        {"length", c.tunnel.length},
                        {"width", c.tunnel.width},
                        {"duration", 6 + c.extraWindows}};
        if (i < validation_.size())
        {
            const auto& r = validation_[i];
            row.insert("cd", r.cd);
            row.insert("time", r.time * r.speed / r.diameter);
            row.insert("deviation", r.relativeError());
            row.insert("withinBand", r.withinBand());
            row.insert("steady", r.convergence.steady());
            if (r.convergence.fluxImbalance > r.convergence.fluxTolerance)
            {
                row.insert("fluxWarning", r.convergence.fluxImbalance);
            }
            if (r.convergence.velocityChange > r.convergence.velocityTolerance)
            {
                row.insert("velocityWarning", r.convergence.velocityChange);
            }
        }
        rows.append(row);
    }
    return rows;
}

void FlowView::startValidation()
{
    if (running_ || studying_ || validating_ || sweeping_)
    {
        return;
    }
    cancellation_.request_stop();
    cancellation_ = std::stop_source{};
    const bool resetRows = validation_.size() == flow::sphereCases().size();
    if (resetRows)
    {
        validation_.clear();
    }
    validating_ = true;
    validationError_.clear();
    validationProgress_ = 0;
    const auto stop = cancellation_.get_token();
    pool_.start([this, stop, first = validation_.size()] {
        try
        {
            const auto progress = [this, stop](int percent) {
                post(stop, [this, percent] {
                    validationProgress_ = percent;
                    emit statusChanged();
                });
            };
            const auto count = flow::sphereCases().size();
            for (std::size_t i = first; i < count; ++i)
            {
                const auto row = flow::validateSphere(i, stop, progress);
                if (!row)
                {
                    return;
                }
                post(stop, [this, stop, result = *row, last = i + 1 == count] {
                    validation_.push_back(result);
                    validating_ = !last;
                    validationProgress_ = last ? 100 : 0;
                    emit validationRowsChanged();
                    if (!stop.stop_requested())
                    {
                        emit statusChanged();
                    }
                });
            }
        }
        catch (const std::exception& e)
        {
            post(stop, [this, error = QString::fromUtf8(e.what())] {
                validating_ = false;
                validationError_ = error;
                emit statusChanged();
            });
        }
    });
    if (resetRows)
    {
        emit validationRowsChanged();
    }
    if (!stop.stop_requested())
    {
        emit statusChanged();
    }
}

void FlowView::cancelValidation()
{
    if (validating_)
    {
        cancellation_.request_stop();
        pool_.clear();
        validating_ = false;
        validationProgress_ = 0;
        emit statusChanged();
    }
}

bool FlowView::saveValidation(const QUrl& file) const
{
    if (validating_ || validation_.empty())
    {
        return false;
    }
    return saveCsv(
        file, [&](QTextStream& csv) { csv << QString::fromStdString(flow::validationCsv(validation_)); });
}

void FlowView::simulate(int shape, const QUrl& file, double xMm, double yMm, double zMm, double speed,
                        double azimuth, double elevation, int resolution, GridMode mode, int maxExtraWindows)
{
    const flow::Settings settings{.shape = static_cast<flow::Shape>(shape),
                                  .stlPath = file.toLocalFile().toStdString(),
                                  .size = {xMm / 1000, yMm / 1000, zMm / 1000},
                                  .speed = speed,
                                  .azimuth = azimuth,
                                  .elevation = elevation,
                                  .resolution = resolution,
                                  .refine = mode == LocalRefinement,
                                  .maxExtraWindows = maxExtraWindows};
    const bool notify = !running_ || progress_ != 0 || stlResolutionWarning_;
    const bool hadAngles = clearRun();
    cancellation_ = std::stop_source{};
    // Compress the inlet speed range for playback. Local speed ratios stay unchanged.
    playbackRate_ = std::sqrt(std::max(0.0, speed) / 12.0);
    running_ = true;
    present({});
    // A status handler can synchronously replace this run with another one.
    pool_.start([this, settings, stop = cancellation_.get_token()] { calculate(settings, stop); });
    if (notify)
    {
        emit statusChanged();
    }
    if (hadAngles)
    {
        emit angleStudyChanged();
    }
}

void FlowView::post(std::stop_token stop, std::function<void()> update)
{
    // Only the GUI thread mutates item state. A queued update from a cancelled
    // calculation must also be ignored if the next one has already started.
    QMetaObject::invokeMethod(
        this,
        [stop, update = std::move(update)] {
            if (!stop.stop_requested())
            {
                update();
            }
        },
        Qt::QueuedConnection);
}

void FlowView::calculate(const flow::Settings& settings, std::stop_token stop)
{
    try
    {
        if (stop.stop_requested())
        {
            return;
        }
        const auto d = flow::prepare(settings);
        if (stop.stop_requested())
        {
            return;
        }
        post(stop, [this, surface = d.surface, speed = settings.speed, warning = d.stlResolutionWarning] {
            present({surface, {}, speed});
            if (stlResolutionWarning_ != warning)
            {
                stlResolutionWarning_ = warning;
                emit statusChanged();
            }
        });
        auto makeLines = [&](const std::vector<flow::Vec3>& field, const std::vector<double>& pressure = {}) {
            return std::make_shared<const flow::Lines>(flow::trace(d, field, settings.speed, pressure));
        };
        auto progress = [&](int percent, const std::vector<flow::Vec3>* preview) {
            auto lines = preview ? makeLines(*preview) : nullptr;
            post(stop, [this, percent, lines, surface = d.surface, speed = settings.speed] {
                progress_ = percent;
                if (lines)
                {
                    present({surface, lines, speed});
                }
                emit statusChanged();
            });
        };
        auto r = flow::solve(d, settings.speed, stop, progress, settings.maxExtraWindows);
        if (stop.stop_requested())
        {
            return;
        }
        const auto [pMin, pMax] = r.pressureRange(d);
        Snapshot state{d.surface,         makeLines(r.velocity, r.pressure),
                       settings.speed,    std::max(std::abs(pMin), std::abs(pMax)),
                       r.dynamicPressure, {r.drag, r.sideForce, r.lift}};
        QVariantMap values{{"speed", settings.speed},
                           {"length", d.length},
                           {"force", r.drag},
                           {"lift", r.lift},
                           {"sideForce", r.sideForce},
                           {"resultant", state.forceMagnitude()},
                           {"cd", r.coefficient},
                           {"pressureMin", pMin},
                           {"pressureMax", pMax},
                           {"pressureLimit", state.pressureLimit},
                           {"area", d.area},
                           {"re", r.reynolds},
                           {"rms", r.fluctuation},
                           {"dragOscillationWarning", r.dragOscillationWarning()},
                           {"steps", r.steps},
                           {"forceSamples", static_cast<int>(r.forceHistory.size())},
                           {"cells", static_cast<int>(d.nodeCount())}};
        if (d.thinBoxCells)
        {
            values.insert("thinBoxCells", *d.thinBoxCells);
        }
        if (r.convergence)
        {
            const auto& c = *r.convergence;
            values.insert("steady", c.steady());
            values.insert("forceStatisticsStable", c.forceStatisticsStable());
            values.insert("stepLimitReached",
                          settings.maxExtraWindows > 0 && !c.steady() && r.steps == c.stepLimit);
            values.insert("stepLimit", c.stepLimit);
            values.insert("windowSteps", c.windowSteps);
            values.insert("meanChange", c.meanChange);
            values.insert("deviationChange", c.deviationChange);
            values.insert("peakDeviation", c.peakDeviation);
            values.insert("velocityChange", c.velocityChange);
            values.insert("fluxImbalance", c.fluxImbalance);
            values.insert("coefficientTolerance", c.coefficientTolerance);
            values.insert("velocityTolerance", c.velocityTolerance);
            values.insert("fluxTolerance", c.fluxTolerance);
        }
        if (r.viscosityRounding && r.viscosityRounding->warning())
        {
            values.insert("baseViscosityError", r.viscosityRounding->baseError);
            if (r.viscosityRounding->fineError)
            {
                values.insert("fineViscosityError", *r.viscosityRounding->fineError);
            }
        }
        if (const auto drift = r.dragDrift())
        {
            values.insert("firstDragMean", drift->firstMean);
            values.insert("secondDragMean", drift->secondMean);
            values.insert("dragDriftWarning", drift->warning);
        }
        if (r.liftCoefficient && r.sideCoefficient)
        {
            values.insert("cl", *r.liftCoefficient);
            values.insert("cy", *r.sideCoefficient);
        }
        if (r.liftToDrag)
        {
            values.insert("liftToDrag", *r.liftToDrag);
        }
        const auto cpMin = r.pressureCoefficient(pMin);
        const auto cpMax = r.pressureCoefficient(pMax);
        if (cpMin && cpMax)
        {
            values.insert("cpMin", *cpMin);
            values.insert("cpMax", *cpMax);
        }
        std::optional<flow::GridStudyInput> input;
        if (settings.speed > 0)
        {
            input.emplace(settings, d, r);
            state.field = std::make_shared<const flow::SliceField>(d, r, settings.speed);
        }
        post(stop,
             [this, state, values, input = std::move(input), history = std::move(r.forceHistory)]() mutable {
                 present(state);
                 result_ = values;
                 forceHistory_ = std::move(history);
                 studyInput_ = std::move(input);
                 progress_ = 100;
                 running_ = false;
                 emit statusChanged();
             });
    }
    catch (const std::exception& e)
    {
        post(stop, [this, message = QString::fromUtf8(e.what())] {
            present({});
            error_ = message;
            stlResolutionWarning_ = false;
            running_ = false;
            progress_ = 0;
            emit statusChanged();
        });
    }
}
