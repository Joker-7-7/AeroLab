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
    scene->show(snapshot_, display_);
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

void FlowView::setDisplay(bool lines, LineColor color, bool grid, bool animated, bool forces, bool resultant)
{
    display_ = {lines, color == Vorticity, grid, animated, forces, resultant};
    if (color == Pressure)
    {
        display_.pressure = Display::PressureScale::Range;
    }
    else if (color == PressureCoefficient)
    {
        display_.pressure = Display::PressureScale::Dynamic;
    }
    dispatch_async([options = display_](vtkRenderWindow*, vtkUserData data) {
        Scene::SafeDownCast(data)->setDisplay(options);
    });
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
    dispatch_async([state = snapshot_, options = display_](vtkRenderWindow*, vtkUserData data) {
        Scene::SafeDownCast(data)->show(state, options);
    });
}

void FlowView::cancel()
{
    cancellation_.request_stop();
    pool_.clear();
    running_ = false;
    progress_ = 0;
    result_.clear();
    forceHistory_.clear();
    error_.clear();
    stlResolutionWarning_ = false;
    present({snapshot_.surface, {}, false});
    emit statusChanged();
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
                        double azimuth, double elevation, int resolution, bool refine)
{
    cancellation_.request_stop();
    pool_.clear();
    cancellation_ = std::stop_source{};
    const flow::Settings settings{static_cast<flow::Shape>(shape),
                                  file.toLocalFile().toStdString(),
                                  {xMm / 1000, yMm / 1000, zMm / 1000},
                                  speed,
                                  azimuth,
                                  elevation,
                                  resolution,
                                  refine};
    // Compress the inlet speed range for playback. Local speed ratios stay unchanged.
    playbackRate_ = std::sqrt(std::max(0.0, speed) / 12.0);
    running_ = true;
    progress_ = 0;
    result_.clear();
    forceHistory_.clear();
    error_.clear();
    stlResolutionWarning_ = false;
    present({});
    emit statusChanged();
    pool_.start([this, settings, stop = cancellation_.get_token()] { calculate(settings, stop); });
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
        auto r = flow::solve(d, settings.speed, stop, progress);
        if (stop.stop_requested())
        {
            return;
        }
        // Exclude solid placeholders, covered parents and fine ghost nodes from the colour range.
        double pMin = r.pressure.front(), pMax = pMin;
        const auto includePressure = [&](const flow::Grid& grid, size_t offset, int margin) {
            for (int z = margin; z < grid.nz - margin; ++z)
            {
                for (int y = margin; y < grid.ny - margin; ++y)
                {
                    for (int x = margin; x < grid.nx - margin; ++x)
                    {
                        const int i = grid.index(x, y, z);
                        if (!grid.solid[i] && !(offset == 0 && d.fine && d.fine->covers(x, y, z)))
                        {
                            pMin = std::min(pMin, r.pressure[offset + i]);
                            pMax = std::max(pMax, r.pressure[offset + i]);
                        }
                    }
                }
            }
        };
        includePressure(d, 0, 0);
        if (d.fine)
        {
            includePressure(*d.fine, d.solid.size(), 1);
        }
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
