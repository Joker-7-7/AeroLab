#include "FlowView.hpp"

#include <QLocale>
#include <QSaveFile>
#include <QTextStream>

#include <algorithm>
#include <cmath>
#include <exception>
#include <limits>
#include <utility>

FlowView::FlowView(QQuickItem* parent) : QQuickVTKItem(parent)
{
    pool_.setMaxThreadCount(1);
    connect(this, &FlowView::displayChanged, this, [this] {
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
    cameraView_ = view;
    const auto aspect = width() / std::max(1.0, height());
    dispatch_async([view, aspect](vtkRenderWindow*, vtkUserData data) {
        Scene::SafeDownCast(data)->camera(view, aspect);
    });
}

Display FlowView::displayOptions() const noexcept
{
    Display options{.lines = linesVisible_,
                    .vorticity = lineColor_ == Vorticity,
                    .grid = gridVisible_,
                    .animated = animationEnabled_,
                    .forces = forcesVisible_,
                    .resultant = resultantVisible_};
    if (lineColor_ == Pressure)
    {
        options.pressure = Display::PressureScale::Range;
    }
    else if (lineColor_ == PressureCoefficient)
    {
        options.pressure = Display::PressureScale::Dynamic;
    }
    return options;
}

void FlowView::advanceFlow(double seconds)
{
    flowPhase_ = std::fmod(flowPhase_ + seconds * playbackRate_, 1.0);
    dispatch_async([phase = flowPhase_](vtkRenderWindow*, vtkUserData data) {
        Scene::SafeDownCast(data)->setFlowPhase(phase);
    });
}

void FlowView::present(Snapshot snapshot)
{
    snapshot_ = std::move(snapshot);
    dispatch_async([state = snapshot_, options = displayOptions()](vtkRenderWindow*, vtkUserData data) {
        Scene::SafeDownCast(data)->show(state, options);
    });
}

void FlowView::clearRun()
{
    cancellation_.request_stop();
    pool_.clear();
    progress_ = 0;
    result_.clear();
    forceHistory_.clear();
    error_.clear();
    stlResolutionWarning_ = false;
}

void FlowView::cancel()
{
    clearRun();
    running_ = false;
    present({snapshot_.surface, {}, false});
    emit statusChanged();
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
    if (forceHistory_.empty() || !file.isLocalFile())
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
    csv << "sample,time_s,drag_N,side_force_N,lift_N,in_average\n";
    int number = 0;
    for (const auto& sample : forceHistory_)
    {
        csv << ++number << ',' << sample.time << ',' << sample.drag << ',' << sample.sideForce << ','
            << sample.lift << ',' << int(sample.inAverage) << '\n';
    }
    csv.flush();
    return csv.status() == QTextStream::Ok && output.commit();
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
    clearRun();
    cancellation_ = std::stop_source{};
    // Compress the inlet speed range for playback. Local speed ratios stay unchanged.
    playbackRate_ = std::sqrt(std::max(0.0, speed) / 12.0);
    running_ = true;
    present({});
    // A status handler can synchronously replace this run with another one.
    pool_.start([this, settings, stop = cancellation_.get_token()] { calculate(settings, stop); });
    emit statusChanged();
}

void FlowView::calculate(const flow::Settings& settings, std::stop_token stop)
{
    // Only the GUI thread mutates item state. A queued update from a cancelled
    // calculation must also be ignored if the next one has already started.
    const auto post = [this, stop](auto fn) {
        QMetaObject::invokeMethod(
            this,
            [this, stop, update = std::move(fn)]() mutable {
                if (!stop.stop_requested())
                {
                    update();
                    emit statusChanged();
                }
            },
            Qt::QueuedConnection);
    };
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
        post([this, surface = d.surface, speed = settings.speed, warning = d.stlResolutionWarning] {
            stlResolutionWarning_ = warning;
            present({surface, {}, speed > 0});
        });
        auto makeLines = [&](const std::vector<flow::Vec3>& field, const std::vector<double>& pressure = {}) {
            return std::make_shared<const flow::Lines>(flow::trace(d, field, settings.speed, pressure));
        };
        auto progress = [&](int percent, const std::vector<flow::Vec3>* preview) {
            auto lines = preview ? makeLines(*preview) : nullptr;
            post([this, percent, lines, surface = d.surface] {
                progress_ = percent;
                if (lines)
                {
                    present({surface, lines, true});
                }
            });
        };
        auto r = flow::solve(d, settings.speed, stop, progress, settings.maxExtraWindows);
        if (stop.stop_requested())
        {
            return;
        }
        const auto [pMin, pMax] = r.pressureRange(d);
        Snapshot state{d.surface,          makeLines(r.velocity, r.pressure),
                       settings.speed > 0, std::max(std::abs(pMin), std::abs(pMax)),
                       r.dynamicPressure,  {r.drag, r.sideForce, r.lift}};
        QVariantMap values{{"force", r.drag},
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
        post([this, state, values, history = std::move(r.forceHistory)]() mutable {
            present(state);
            result_ = values;
            forceHistory_ = std::move(history);
            progress_ = 100;
            running_ = false;
        });
    }
    catch (const std::exception& e)
    {
        post([this, message = QString::fromUtf8(e.what())] {
            present({});
            error_ = message;
            stlResolutionWarning_ = false;
            running_ = false;
            progress_ = 0;
        });
    }
}
