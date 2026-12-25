#include "Flow.hpp"
#include "FlowView.hpp"
#include "Scene.hpp"
#include "StlFixture.hpp"

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIODevice>
#include <QImage>
#include <QList>
#include <QLocale>
#include <QMetaObject>
#include <QObject>
#include <QOpenGLContext>
#include <QPoint>
#include <QQmlApplicationEngine>
#include <QQmlEngine>
#include <QQmlError>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRectF>
#include <QSGRendererInterface>
#include <QSettings>
#include <QSignalSpy>
#include <QString>
#include <QStringList>
#include <QSurfaceFormat>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>
#include <QVariant>
#include <QWindow>

#include <QQuickVTKItem.h>
#include <vtkActor.h>
#include <vtkActorCollection.h>
#include <vtkCamera.h>
#include <vtkMatrix4x4.h>
#include <vtkNew.h>
#include <vtkRenderWindow.h>
#include <vtkRenderer.h>
#include <vtkRendererCollection.h>

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <iostream>
#include <numbers>
#include <optional>
#include <utility>

namespace
{
// The caller keeps warnings alive until the engine is destroyed.
void collectWarnings(QQmlEngine& engine, QStringList& warnings)
{
    QObject::connect(&engine, &QQmlEngine::warnings, &engine, [&warnings](const QList<QQmlError>& errors) {
        for (const auto& error : errors)
        {
            warnings << error.toString();
        }
    });
}

bool waitForFrame(QQuickWindow* window)
{
    // A minimized window can stop rendering between two test interactions.
    if (window->visibility() == QWindow::Minimized)
    {
        window->showNormal();
    }
    if (!QTest::qWaitForWindowExposed(window, 5000))
    {
        return false;
    }

    // Observe submission on the GUI thread even if rendering finishes before we start waiting.
    bool rendered = false;
    QObject context;
    QObject::connect(
        window, &QQuickWindow::afterFrameEnd, &context, [&rendered] { rendered = true; },
        Qt::QueuedConnection);
    window->update();
    return QTest::qWaitFor([&] { return rendered; }, 5000);
}

void saveScreenshot(QQuickWindow* window, const QString& file)
{
    ASSERT_TRUE(waitForFrame(window));
    const auto image = window->grabWindow();
    ASSERT_FALSE(image.isNull());
    const QString folder = qEnvironmentVariable("AEROLAB_SCREENSHOTS");
    if (!folder.isEmpty())
    {
        EXPECT_TRUE(image.scaled(window->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation)
                        .save(folder + "/" + file + ".png"));
    }
}

QQuickItem* findItem(QQuickItem* item, const QString& name)
{
    if (item->objectName() == name)
    {
        return item;
    }
    for (auto* child : item->childItems())
    {
        if (auto* match = findItem(child, name))
        {
            return match;
        }
    }
    return nullptr;
}

void click(QQuickWindow* window, QQuickItem* item)
{
    const auto center = item->mapToScene(item->boundingRect().center());
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, center.toPoint());
}

void checkForceHistory(FlowView* view, const QUrl& file, int ratio)
{
    const auto result = view->result();
    const int steps = result.value("steps").toInt();
    ASSERT_EQ(result.value("forceSamples").toInt(), ratio * steps);
    const auto series = view->forceSeries();
    const auto timeAxis = series.value("time").toList();
    const auto drag = series.value("drag").toList();
    const auto side = series.value("side").toList();
    const auto lift = series.value("lift").toList();
    ASSERT_EQ(timeAxis.size(), ratio * steps);
    ASSERT_EQ(drag.size(), timeAxis.size());
    ASSERT_EQ(side.size(), timeAxis.size());
    ASSERT_EQ(lift.size(), timeAxis.size());
    ASSERT_TRUE(series.contains("averageStart"));
    const int start = series.value("averageStart").toInt();
    ASSERT_TRUE(view->saveForceHistory(file));
    QFile csv(file.toLocalFile());
    ASSERT_TRUE(csv.open(QIODevice::ReadOnly));
    ASSERT_EQ(csv.readLine().trimmed(), "sample,time_s,drag_N,side_force_N,lift_N,in_average");
    int rows = 0, averaged = 0;
    double previousTime = 0;
    flow::Vec3 sum;
    while (!csv.atEnd())
    {
        const auto fields = csv.readLine().trimmed().split(',');
        ASSERT_EQ(fields.size(), 6);
        ASSERT_LT(rows, timeAxis.size());
        EXPECT_DOUBLE_EQ(timeAxis[rows].toDouble(), fields[1].toDouble());
        EXPECT_DOUBLE_EQ(drag[rows].toDouble(), fields[2].toDouble());
        EXPECT_DOUBLE_EQ(side[rows].toDouble(), fields[3].toDouble());
        EXPECT_DOUBLE_EQ(lift[rows].toDouble(), fields[4].toDouble());
        EXPECT_EQ(rows >= start, fields[5] == "1");
        ++rows;
        ASSERT_EQ(fields[0].toInt(), rows);
        const double time = fields[1].toDouble();
        ASSERT_GT(time, previousTime);
        previousTime = time;
        if (fields[5] == "1")
        {
            ++averaged;
            sum = sum + flow::Vec3{fields[2].toDouble(), fields[3].toDouble(), fields[4].toDouble()};
        }
        else
        {
            ASSERT_EQ(fields[5], "0");
        }
    }
    EXPECT_EQ(rows, ratio * steps);
    ASSERT_GT(averaged, 0);
    EXPECT_EQ(averaged, ratio * 2 * result.value("windowSteps").toInt());
    EXPECT_NEAR(sum.x / averaged, result.value("force").toDouble(), 1e-10);
    const double first = result.value("firstDragMean").toDouble();
    const double second = result.value("secondDragMean").toDouble();
    EXPECT_NEAR((first + second) / 2, sum.x / averaged, 1e-10);
    EXPECT_NEAR(sum.y / averaged, result.value("sideForce").toDouble(), 1e-10);
    EXPECT_NEAR(sum.z / averaged, result.value("lift").toDouble(), 1e-10);
}

QImage modelImage(QQuickWindow* window, FlowView* view)
{
    EXPECT_TRUE(waitForFrame(window));
    const auto image = window->grabWindow();
    // Exclude the toggles and legend. Only the arrows should change over the stationary body.
    const auto center = view->mapToScene(view->boundingRect().center()) * image.devicePixelRatio();
    const auto radius = view->height() * 0.18 * image.devicePixelRatio();
    return image.copy(
        QRectF(center.x() - radius, center.y() - radius, 2 * radius, 2 * radius).toAlignedRect());
}

void checkMotion(QQuickWindow* window, FlowView* view, bool expected)
{
    ASSERT_TRUE(waitForFrame(window));

    const auto frame = [=] {
        const auto image = window->grabWindow();
        const auto viewport = view->mapRectToScene(view->boundingRect());
        // The middle quarter spans the flow from inlet to wake, clear of the QML overlays.
        const auto inset = 0.375 * viewport.height();
        const auto band = viewport.adjusted(0, inset, 0, -inset);
        const auto scale = image.devicePixelRatio();
        return image.copy(QRectF(band.topLeft() * scale, band.size() * scale).toAlignedRect());
    };

    // Allow a queued frame to finish, then require two consecutive matching observations.
    QImage first;
    auto second = frame();
    ASSERT_FALSE(second.isNull());
    int matches = 0;
    const auto observed = [&] {
        // Sample at an interval so a stationary frame can be distinguished from slow motion.
        QTest::qWait(150);
        first = second;
        second = frame();
        const bool valid = !first.isNull() && !second.isNull();
        const bool changed = first != second;
        matches = valid && changed == expected ? matches + 1 : 0;
        return matches >= 2;
    };
    const bool matched = QTest::qWaitFor(observed, 3000);
    if (!matched)
    {
        const QString folder = qEnvironmentVariable("AEROLAB_SCREENSHOTS");
        if (!folder.isEmpty())
        {
            first.save(folder + "/motion-first.png");
            second.save(folder + "/motion-second.png");
        }
    }
    EXPECT_TRUE(matched) << "Expected motion " << expected << ", window visibility " << window->visibility()
                         << ", shape " << window->property("modelName").toString().toStdString()
                         << ", has lines " << view->hasLines() << ", lines visible "
                         << view->property("linesVisible").toBool();
}
} // namespace

TEST(Scene, ForceVectors)
{
    vtkNew<vtkRenderWindow> window;
    vtkNew<Scene> scene;
    scene->initialize(window);
    scene->camera(1, 1.6);
    flow::Settings settings;
    settings.shape = flow::Shape::Box;
    settings.size = {0.5, 0.1, 0.1};
    settings.azimuth = 90;
    Snapshot state;
    state.surface = flow::prepare(settings).surface;
    state.force = {12, -4, -3};
    Display options;
    options.grid = options.lines = false;
    options.resultant = true;
    scene->show(state, options);

    auto* overlay = vtkRenderer::SafeDownCast(window->GetRenderers()->GetItemAsObject(1));
    ASSERT_TRUE(overlay && overlay->GetDraw());
    auto* actors = overlay->GetActors();
    ASSERT_EQ(actors->GetNumberOfItems(), 4);
    actors->InitTraversal();
    const auto tip = [&] {
        auto* actor = actors->GetNextActor();
        EXPECT_TRUE(actor->GetVisibility());
        double point[] = {1, 0, 0, 1};
        actor->GetMatrix()->MultiplyPoint(point, point);
        return flow::Vec3{point[0], point[1], point[2]};
    };
    const auto drag = tip();
    const double scale = drag.y / 12;
    ASSERT_GT(scale, 0);
    const auto check = [scale](flow::Vec3 actual, flow::Vec3 expected) {
        EXPECT_NEAR(actual.x, scale * expected.x, 1e-10);
        EXPECT_NEAR(actual.y, scale * expected.y, 1e-10);
        EXPECT_NEAR(actual.z, scale * expected.z, 1e-10);
    };
    // At 90 degrees, the positive drag and side axes are +Y and -X.
    check(drag, {0, 12, 0});
    check(tip(), {0, 0, -3});
    check(tip(), {4, 0, 0});
    check(tip(), {4, 12, -3});
    auto* camera = overlay->GetActiveCamera();
    EXPECT_GT(camera->GetClippingRange()[1], camera->GetDistance() + drag.y);

    state.force = {};
    scene->show(state, options);
    EXPECT_FALSE(overlay->GetDraw());
}

TEST(Viewer, OpenGL)
{
    const auto requested = QSurfaceFormat::defaultFormat();
    EXPECT_EQ(requested.renderableType(), QSurfaceFormat::OpenGL);
    EXPECT_EQ(requested.profile(), QSurfaceFormat::CoreProfile);
#if defined(Q_OS_MACOS)
    EXPECT_EQ(requested.version(), std::make_pair(4, 1));
#else
    EXPECT_EQ(requested.version(), std::make_pair(4, 6));
#endif

    std::optional<QSurfaceFormat> actual;
    QQuickWindow window;
    window.resize(320, 240);
    auto* view = new FlowView(window.contentItem());
    view->setSize(window.size());
    // VTK dispatch runs on the render thread with the GUI thread blocked.
    view->dispatch_async([&actual](vtkRenderWindow*, QQuickVTKItem::vtkUserData) {
        if (const auto* context = QOpenGLContext::currentContext())
        {
            actual = context->format();
        }
    });
    window.show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(&window, 10000));
    ASSERT_TRUE(QTest::qWaitFor([&] { return actual.has_value(); }));
    std::cout << "OpenGL requested " << requested.majorVersion() << '.' << requested.minorVersion()
              << ", active " << actual->majorVersion() << '.' << actual->minorVersion() << '\n';
    EXPECT_EQ(window.rendererInterface()->graphicsApi(), QSGRendererInterface::OpenGL);
    EXPECT_EQ(actual->renderableType(), QSurfaceFormat::OpenGL);
    EXPECT_EQ(actual->profile(), QSurfaceFormat::CoreProfile);
    EXPECT_GE(actual->version(), requested.version());
}

TEST(Viewer, Language)
{
    QStringList warnings;
    const QUrl mainQml(QStringLiteral("qrc:/qml/Main.qml"));
    {
        QQmlApplicationEngine engine;
        collectWarnings(engine, warnings);
        engine.load(mainQml);
        ASSERT_FALSE(engine.rootObjects().isEmpty());
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
        ASSERT_NE(window, nullptr);
        ASSERT_TRUE(QTest::qWaitForWindowExposed(window, 10000));
        auto* view = window->findChild<FlowView*>("flowView");
        auto* english = findItem(window->contentItem(), "language_en");
        auto* russian = findItem(window->contentItem(), "language_ru");
        auto* speed = findItem(window->contentItem(), "speed");
        ASSERT_TRUE(view && english && russian && speed);
        auto* input = findItem(speed, "parameterInput");
        ASSERT_NE(input, nullptr);
        EXPECT_EQ(window->property("modelName").toString(), "Сфера");
        EXPECT_EQ(input->property("text").toString(), "12,0");

        // Accept either decimal separator, then reformat an already edited field.
        ASSERT_TRUE(input->setProperty("text", "12.5"));
        ASSERT_TRUE(QMetaObject::invokeMethod(input, "editingFinished"));
        ASSERT_EQ(speed->property("value").toDouble(), 12.5);
        EXPECT_EQ(input->property("text").toString(), "12,5");
        ASSERT_TRUE(QTest::qWaitFor([&] { return view->running(); }, 5000));
        click(window, english);
        EXPECT_EQ(input->property("text").toString(), "12.5");
        EXPECT_TRUE(window->property("status").toString().startsWith("Running"));
        ASSERT_TRUE(QTest::qWaitFor([&] { return view->progress() == 100; }, 30000));
        const auto result = view->result();
        auto* range = findItem(window->contentItem(), "pressureRange");
        auto* cpRange = findItem(window->contentItem(), "cpRange");
        auto* viscosity = findItem(window->contentItem(), "viscosityRoundingWarning");
        ASSERT_NE(viscosity, nullptr);
        EXPECT_FALSE(viscosity->isVisible());
        auto* oscillations = findItem(window->contentItem(), "dragOscillationWarning");
        ASSERT_NE(oscillations, nullptr);
        ASSERT_TRUE(result.contains("dragOscillationWarning"));
        EXPECT_FALSE(result.value("dragOscillationWarning").toBool());
        EXPECT_FALSE(oscillations->isVisible());
        EXPECT_TRUE(oscillations->property("text").toString().startsWith("Drag changes sharply"));
        auto* area = findItem(window->contentItem(), "referenceArea");
        auto* lift = findItem(window->contentItem(), "liftMetric");
        auto* vectors = findItem(window->contentItem(), "forcesToggle");
        auto* refinement = findItem(window->contentItem(), "refinementToggle");
        auto* history = findItem(window->contentItem(), "showForceHistory");
        ASSERT_TRUE(range && cpRange && area && lift && vectors && refinement && history);
        EXPECT_EQ(history->property("text").toString(), "Force history");
        EXPECT_EQ(refinement->property("text").toString(), "Local refinement ×2");
        EXPECT_EQ(vectors->property("text").toString(), "Forces");
        EXPECT_EQ(lift->property("title").toString(), "Lift");
        ASSERT_TRUE(area->setProperty("text", "0,25"));
        ASSERT_TRUE(QMetaObject::invokeMethod(area, "editingFinished"));
        EXPECT_EQ(area->property("text").toString(), "0.25");
        EXPECT_TRUE(range->property("text").toString().startsWith("Static pressure"));
        EXPECT_TRUE(cpRange->property("text").toString().startsWith("Pressure coefficient"));
        click(window, russian);
        EXPECT_EQ(window->property("status").toString(), "Готово");
        EXPECT_EQ(lift->property("title").toString(), "Подъёмная сила");
        EXPECT_EQ(vectors->property("text").toString(), "Силы");
        EXPECT_EQ(refinement->property("text").toString(), "Локальное сгущение ×2");
        EXPECT_EQ(history->property("text").toString(), "История сил");
        EXPECT_EQ(area->property("text").toString(), "0,25");
        EXPECT_DOUBLE_EQ(area->property("value").toDouble(), 0.25);
        EXPECT_TRUE(range->property("text").toString().startsWith("Статическое давление"));
        EXPECT_TRUE(cpRange->property("text").toString().startsWith("Коэффициент давления"));
        EXPECT_TRUE(oscillations->property("text").toString().startsWith("Сопротивление резко"));
        EXPECT_EQ(input->property("text").toString(), "12,5");
        EXPECT_EQ(view->result(), result);
        click(window, english);
        EXPECT_EQ(window->title(), "AeroLab · Wind tunnel");
        EXPECT_EQ(window->property("modelName").toString(), "Sphere");
        EXPECT_EQ(window->property("status").toString(), "Ready");
        EXPECT_EQ(input->property("text").toString(), "12.5");
        EXPECT_FALSE(view->running());
        EXPECT_EQ(view->result(), result);
        checkMotion(window, view, true);
        window->resize(1000, 680);
        saveScreenshot(window, "english");

        auto* timeStatus = findItem(window->contentItem(), "timeConvergence");
        auto* automatic = findItem(window->contentItem(), "durationMode1");
        ASSERT_TRUE(timeStatus && automatic);
        EXPECT_TRUE(timeStatus->isVisible());
        EXPECT_FALSE(result.value("stepLimitReached").toBool());
        const int steps = result.value("steps").toInt();
        EXPECT_EQ(steps, result.value("stepLimit").toInt());
        // The button may be below the scroll area at the minimum window height.
        ASSERT_TRUE(QMetaObject::invokeMethod(automatic, "clicked"));
        ASSERT_TRUE(view->running());
        EXPECT_FALSE(timeStatus->isVisible());
        ASSERT_TRUE(QTest::qWaitFor([&] { return !view->running(); }, 60000));
        ASSERT_TRUE(view->error().isEmpty()) << view->error().toStdString();
        const int limit = steps + 6 * (steps / 6);
        EXPECT_EQ(view->result().value("stepLimit").toInt(), limit);
        EXPECT_EQ(view->result().value("steps").toInt(), limit);
        EXPECT_TRUE(view->result().value("stepLimitReached").toBool());
        EXPECT_TRUE(timeStatus->property("text").toString().startsWith("Step limit reached"));
        QTemporaryDir directory;
        ASSERT_TRUE(directory.isValid());
        checkForceHistory(view, QUrl::fromLocalFile(directory.filePath("extended.csv")), 1);
        click(window, russian);
        EXPECT_TRUE(timeStatus->property("text").toString().startsWith("Достигнут лимит шагов"));
        EXPECT_FALSE(view->running());
        saveScreenshot(window, "time-limit");
        click(window, english);

        // An existing failure must be retranslated without running the solver again.
        view->simulate(3, {}, 500, 300, 200, 12, 0, 0, 10);
        ASSERT_TRUE(QTest::qWaitFor([&] { return !view->running(); }, 5000));
        EXPECT_FALSE(timeStatus->isVisible());
        auto* failure = findItem(window->contentItem(), "flowError");
        ASSERT_NE(failure, nullptr);
        EXPECT_EQ(failure->property("text").toString(), "Select an STL file.");
        click(window, russian);
        EXPECT_EQ(failure->property("text").toString(), "Выберите STL-файл.");
        EXPECT_EQ(input->property("text").toString(), "12,5");
        click(window, english);
        EXPECT_EQ(failure->property("text").toString(), "Select an STL file.");

        view->simulate(2, {}, 1000, 500, 10, 12, 0, 11, 10);
        ASSERT_TRUE(QTest::qWaitFor([&] { return !view->running(); }, 5000));
        EXPECT_EQ(view->error(), "DisconnectedBox");
        EXPECT_TRUE(failure->property("text").toString().startsWith("The grid splits"));
        EXPECT_FALSE(history->isEnabled());
        EXPECT_TRUE(view->forceSeries().isEmpty());
        click(window, russian);
        EXPECT_TRUE(failure->property("text").toString().startsWith("На расчётной сетке"));

        view->simulate(0, {}, 20000, 0, 0, 70, 0, 0, 10, FlowView::LocalRefinement);
        ASSERT_TRUE(QTest::qWaitFor([&] { return !view->running(); }, 5000));
        EXPECT_EQ(view->error(), "InsufficientRelaxationPrecision");
        EXPECT_TRUE(failure->property("text").toString().startsWith("При таком числе Рейнольдса"));
        click(window, english);
        EXPECT_TRUE(failure->property("text").toString().startsWith("At this Reynolds number"));

        view->simulate(0, {}, 20000, 0, 0, 40, 0, 0, 10);
        ASSERT_TRUE(QTest::qWaitFor([&] { return !view->running(); }, 30000));
        ASSERT_TRUE(view->error().isEmpty()) << view->error().toStdString();
        EXPECT_TRUE(viscosity->isVisible());
        EXPECT_TRUE(viscosity->property("text").toString().contains("by 92.7%"));
        EXPECT_FALSE(view->result().contains("fineViscosityError"));

        // Keep the 2 m base spacing while reducing the size of the refined test.
        view->simulate(0, {}, 12000, 0, 0, 40, 0, 0, 6, FlowView::LocalRefinement);
        EXPECT_FALSE(viscosity->isVisible());
        ASSERT_TRUE(QTest::qWaitFor([&] { return !view->running(); }, 30000));
        ASSERT_TRUE(view->error().isEmpty()) << view->error().toStdString();
        EXPECT_TRUE(viscosity->isVisible());
        EXPECT_TRUE(viscosity->property("text").toString().contains("92.7% on the base grid and -3.7%"));
        click(window, russian);
        EXPECT_TRUE(viscosity->property("text").toString().contains("92,7 % на базовой сетке"));
        EXPECT_TRUE(viscosity->property("text").toString().contains("-3,7 % на сгущённой"));
        click(window, english);

        auto* thin = findItem(window->contentItem(), "thinBoxWarning");
        ASSERT_NE(thin, nullptr);
        view->simulate(2, {}, 1000, 500, 150, 0, 0, 0, 10);
        ASSERT_TRUE(QTest::qWaitFor([&] { return !view->running(); }, 5000));
        EXPECT_FALSE(viscosity->isVisible());
        EXPECT_FALSE(timeStatus->isVisible());
        EXPECT_TRUE(thin->isVisible());
        EXPECT_TRUE(thin->property("text").toString().contains("1.50"));

        const fixtures::StlFile file;
        const auto url = QUrl::fromLocalFile(QFileInfo(QString::fromStdString(file.path)).absoluteFilePath());
        auto* warning = findItem(window->contentItem(), "stlResolutionWarning");
        ASSERT_NE(warning, nullptr);
        fixtures::writeWedge(file);
        view->simulate(3, url, 1000, 0, 0, 0, 0, 0, 10);
        ASSERT_TRUE(QTest::qWaitFor([&] { return !view->running(); }, 5000));
        EXPECT_EQ(view->progress(), 100);
        EXPECT_FALSE(thin->isVisible());
        EXPECT_TRUE(warning->isVisible());
        EXPECT_TRUE(warning->property("text").toString().startsWith("The grid may miss"));
        click(window, russian);
        EXPECT_TRUE(warning->property("text").toString().startsWith("Сетка может пропускать"));

        fixtures::writeAssembly(file, 0);
        view->simulate(3, url, 1000, 0, 0, 12, 0, 0, 10);
        ASSERT_TRUE(QTest::qWaitFor([&] { return !view->running(); }, 5000));
        EXPECT_EQ(view->error(), "UnresolvedStlComponent");
        EXPECT_TRUE(view->result().isEmpty());
        EXPECT_FALSE(warning->isVisible());
        EXPECT_TRUE(failure->property("text").toString().startsWith("Целая поверхность STL"));
        click(window, english);
        EXPECT_TRUE(failure->property("text").toString().startsWith("The grid misses"));

        auto* about = findItem(window->contentItem(), "aboutButton");
        ASSERT_NE(about, nullptr);
        click(window, about);
        saveScreenshot(window, "english-help");
    }

    QQmlApplicationEngine reopened;
    collectWarnings(reopened, warnings);
    reopened.load(mainQml);
    ASSERT_FALSE(reopened.rootObjects().isEmpty());
    auto* window = qobject_cast<QQuickWindow*>(reopened.rootObjects().front());
    ASSERT_NE(window, nullptr);
    EXPECT_EQ(window->property("modelName").toString(), "Sphere");

    // Committing the text normalizes the displayed dimension and starts a run in meters.
    auto* view = window->findChild<FlowView*>("flowView");
    auto* speed = findItem(window->contentItem(), "speed");
    auto* diameter = findItem(window->contentItem(), "dimensionInput");
    ASSERT_TRUE(view && speed && diameter);
    EXPECT_EQ(diameter->property("text").toString(), "500");
    ASSERT_TRUE(speed->setProperty("value", 0));
    ASSERT_TRUE(diameter->setProperty("text", "000750"));
    ASSERT_TRUE(QMetaObject::invokeMethod(diameter, "editingFinished"));
    EXPECT_EQ(diameter->property("text").toString(), "750");
    ASSERT_TRUE(QTest::qWaitFor([&] { return view->progress() == 100; }, 5000));
    EXPECT_DOUBLE_EQ(view->result().value("area").toDouble(), std::numbers::pi * 0.375 * 0.375);
    EXPECT_TRUE(warnings.empty()) << warnings.join("\n").toStdString();
}

TEST(Viewer, GridStudy)
{
    QStringList warnings;
    QQmlApplicationEngine engine;
    collectWarnings(engine, warnings);
    engine.load(QUrl(QStringLiteral("qrc:/qml/Main.qml")));
    ASSERT_FALSE(engine.rootObjects().isEmpty()) << warnings.join("\n").toStdString();
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
    ASSERT_NE(window, nullptr);
    ASSERT_TRUE(QTest::qWaitForWindowExposed(window, 10000));
    auto* view = window->findChild<FlowView*>("flowView");
    const auto item = [&](const char* name) { return findItem(window->contentItem(), name); };
    auto* compare = item("compareGrids");
    ASSERT_TRUE(view && compare);
    ASSERT_TRUE(QTest::qWaitFor([&] { return compare->isEnabled(); }, 60000));
    const auto original = view->result();
    const auto history = view->forceSeries();
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    const auto file = QUrl::fromLocalFile(directory.filePath("сетки.csv"));
    EXPECT_FALSE(view->saveGridStudy(file));
    click(window, compare);
    ASSERT_TRUE(view->studying()) << warnings.join("\n").toStdString();
    ASSERT_TRUE(QTest::qWaitFor([&] { return view->studyProgress() > 0; }, 30000));
    EXPECT_EQ(view->studyResolution(), 14);
    auto* close = item("closeGridStudy");
    ASSERT_NE(close, nullptr);
    saveScreenshot(window, "grids-running");
    click(window, close);
    ASSERT_TRUE(QTest::qWaitFor([&] { return !view->studying(); }));
    EXPECT_TRUE(view->gridStudy().isEmpty());
    EXPECT_FALSE(view->saveGridStudy(file));
    EXPECT_EQ(view->result(), original);
    EXPECT_EQ(view->forceSeries(), history);

    click(window, compare);
    ASSERT_TRUE(view->studying());
    ASSERT_TRUE(QTest::qWaitFor([&] { return !view->studying(); }, 450000));
    ASSERT_TRUE(view->studyError().isEmpty()) << view->studyError().toStdString();
    EXPECT_EQ(view->studyProgress(), 100);
    const auto report = view->gridStudy();
    const auto rows = report.value("rows").toList();
    ASSERT_EQ(rows.size(), 3);
    EXPECT_EQ(view->result(), original);
    EXPECT_EQ(view->forceSeries(), history);
    ASSERT_TRUE(item("gridReport") && item("gridReport")->isVisible());
    ASSERT_TRUE(item("saveGridStudy") && item("saveGridStudy")->isEnabled());
    EXPECT_EQ(item("gridStudyTitle")->property("text").toString(), "Чувствительность к сетке");
    saveScreenshot(window, "grids");
    for (int j = 0; j < 3; ++j)
    {
        const auto suffix = QString::number(j);
        auto* first = findItem(window->contentItem(), "gridLoad0_" + suffix);
        auto* last = findItem(window->contentItem(), "gridLoad2_" + suffix);
        ASSERT_TRUE(first && last);
        EXPECT_NEAR(first->mapToScene(first->boundingRect().center()).x(),
                    last->mapToScene(last->boundingRect().center()).x(), 1);
    }
    EXPECT_FALSE(view->saveGridStudy(QUrl{}));
    ASSERT_TRUE(view->saveGridStudy(file));
    QFile csv(file.toLocalFile());
    ASSERT_TRUE(csv.open(QIODevice::ReadOnly));
    const auto header = csv.readLine().trimmed().split(',');
    ASSERT_EQ(header.size(), 30);
    double previous = 0;
    for (int i = 0; i < 3; ++i)
    {
        const auto values = csv.readLine().trimmed().split(',');
        ASSERT_EQ(values.size(), header.size());
        EXPECT_EQ(values[0].toInt(), (std::array{10, 14, 20})[i]);
        const auto row = rows[i].toMap();
        const auto loads = row.value("loads").toList();
        ASSERT_EQ(loads.size(), 3);
        for (int j = 0; j < 3; ++j)
        {
            EXPECT_DOUBLE_EQ(values[9 + j].toDouble(), loads[j].toMap().value("force").toDouble());
            EXPECT_DOUBLE_EQ(values[12 + j].toDouble(), loads[j].toMap().value("coefficient").toDouble());
        }
        const double cd = values[12].toDouble();
        EXPECT_GT(cd, 0);
        if (i)
        {
            EXPECT_NEAR(values[16].toDouble(), std::abs(previous - cd), 1e-12);
            EXPECT_NEAR(values[17].toDouble(), 100 * std::abs(previous - cd) / previous, 1e-10);
            EXPECT_FALSE(values[18].isEmpty());
        }
        else
        {
            EXPECT_DOUBLE_EQ(cd, original.value("cd").toDouble());
            EXPECT_TRUE(values[16].isEmpty());
        }
        EXPECT_TRUE(values[21].isEmpty()); // Near-zero lift has no relative difference.
        previous = cd;
    }
    EXPECT_TRUE(csv.atEnd());
    click(window, close);
    window->resize(1000, 680);
    ASSERT_TRUE(waitForFrame(window));
    click(window, item("language_en"));
    click(window, compare);
    EXPECT_FALSE(view->studying());
    EXPECT_EQ(view->gridStudy(), report);
    EXPECT_EQ(item("gridStudyTitle")->property("text").toString(), "Grid sensitivity");
    saveScreenshot(window, "grids-en");
    click(window, close);

    // Neither a failed comparison nor an already queued update may replace the main simulation.
    view->startGridStudy({10, 10, 20});
    ASSERT_TRUE(QTest::qWaitFor([&] { return !view->studying(); }));
    EXPECT_EQ(view->studyError(), "InvalidSettings");
    EXPECT_TRUE(view->gridStudy().isEmpty());
    EXPECT_EQ(view->result(), original);
    QSignalSpy statusChanges(view, &FlowView::statusChanged);
    view->startGridStudy({10, 14});
    EXPECT_EQ(view->studyError(), "InvalidSettings");
    EXPECT_TRUE(statusChanges.isEmpty());
    view->startGridStudy({10, 14, 20});
    ASSERT_TRUE(view->studying());
    view->simulate(0, {}, 500, 300, 200, 0, 0, 0, 10);
    ASSERT_TRUE(QTest::qWaitFor([&] { return !view->running(); }));
    EXPECT_FALSE(compare->isEnabled());
    EXPECT_FALSE(view->studying());
    EXPECT_TRUE(view->studyError().isEmpty());
    EXPECT_TRUE(view->gridStudy().isEmpty());
    EXPECT_FALSE(view->saveGridStudy(file));
    EXPECT_TRUE(warnings.empty()) << warnings.join("\n").toStdString();
}

TEST(Viewer, Comparison)
{
    QStringList warnings;
    QQmlApplicationEngine engine;
    collectWarnings(engine, warnings);
    engine.load(QUrl(QStringLiteral("qrc:/qml/Main.qml")));
    ASSERT_FALSE(engine.rootObjects().isEmpty()) << warnings.join("\n").toStdString();
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
    ASSERT_NE(window, nullptr);
    window->resize(1000, 680);
    ASSERT_TRUE(waitForFrame(window));
    auto* view = window->findChild<FlowView*>("flowView");
    const auto item = [&](const char* name) { return findItem(window->contentItem(), name); };
    auto* compare = item("compareModels");
    auto* clear = item("clearBaseline");
    auto* area = item("referenceArea");
    ASSERT_TRUE(view && compare && clear && area && item("shape2") && item("shape1") && item("elevation"));
    view->cancel();
    EXPECT_FALSE(view->pinBaseline(0));
    EXPECT_FALSE(view->hasBaseline());
    EXPECT_TRUE(view->comparison().isEmpty());
    QSignalSpy baselineChanges(view, &FlowView::baselineChanged);
    ASSERT_TRUE(item("elevation")->setProperty("value", 10));
    click(window, item("shape2"));
    ASSERT_TRUE(QTest::qWaitFor([&] { return compare->isEnabled(); }, 60000));
    ASSERT_TRUE(area->setProperty("text", "0,15"));
    ASSERT_TRUE(QMetaObject::invokeMethod(area, "editingFinished"));
    const auto original = view->result();
    view->startAngleStudy(FlowView::Elevation, -10, 10, 10, 0.15);
    ASSERT_TRUE(view->sweeping());
    EXPECT_FALSE(view->pinBaseline(0));
    ASSERT_TRUE(QTest::qWaitFor([&] { return !view->sweeping(); }, 90000));
    ASSERT_TRUE(view->angleError().isEmpty()) << view->angleError().toStdString();
    EXPECT_FALSE(view->pinBaseline(-1));
    click(window, compare);
    ASSERT_TRUE(view->hasBaseline());
    EXPECT_EQ(baselineChanges.count(), 1);
    EXPECT_EQ(compare->property("text").toString(), "Сравнить A/B");
    EXPECT_EQ(view->result(), original);

    // Neither cancellation nor a failed replacement can publish a stale B or discard the pinned A.
    view->simulate(FlowView::Cube, {}, 500, 300, 200, 12, 0, 10, 10);
    view->cancel();
    EXPECT_TRUE(view->hasBaseline());
    EXPECT_TRUE(view->comparison().isEmpty());
    view->simulate(FlowView::Stl, {}, 500, 300, 200, 12, 0, 10, 10);
    ASSERT_TRUE(QTest::qWaitFor([&] { return !view->running(); }));
    EXPECT_FALSE(view->error().isEmpty());
    EXPECT_TRUE(view->hasBaseline());
    EXPECT_FALSE(compare->isEnabled());
    ASSERT_TRUE(area->setProperty("text", "0,25"));
    ASSERT_TRUE(QMetaObject::invokeMethod(area, "editingFinished"));
    click(window, item("shape1"));
    ASSERT_TRUE(QTest::qWaitFor([&] { return compare->isEnabled(); }, 60000));
    const auto current = view->result();
    const auto history = view->forceSeries();
    EXPECT_TRUE(view->comparison().value("bRows").toList().isEmpty());
    view->startAngleStudy(FlowView::Elevation, -10, 10, 10, 0.25);
    ASSERT_TRUE(view->sweeping());
    ASSERT_TRUE(QTest::qWaitFor([&] { return !view->sweeping(); }, 90000));
    const auto report = view->comparison();
    ASSERT_TRUE(report.contains("a")) << view->angleError().toStdString();
    EXPECT_EQ(report.value("a").toMap().value("shape").toInt(), FlowView::Box);
    EXPECT_EQ(report.value("b").toMap().value("shape").toInt(), FlowView::Cube);
    EXPECT_DOUBLE_EQ(report.value("referenceArea").toDouble(), 0.15);
    const auto metrics = report.value("metrics").toList();
    ASSERT_EQ(metrics.size(), 7);
    const auto drag = metrics[0].toMap();
    EXPECT_DOUBLE_EQ(drag.value("a").toDouble(), original.value("force").toDouble());
    EXPECT_DOUBLE_EQ(drag.value("b").toDouble(), current.value("force").toDouble());
    EXPECT_DOUBLE_EQ(drag.value("delta").toDouble(),
                     current.value("force").toDouble() - original.value("force").toDouble());
    EXPECT_NEAR(metrics[3].toMap().value("b").toDouble() * 88.2 * 0.15, current.value("force").toDouble(),
                1e-8);
    ASSERT_EQ(report.value("aRows").toList().size(), 3);
    ASSERT_EQ(report.value("bRows").toList().size(), 3);
    EXPECT_NEAR(report.value("bRows").toList().back().toMap().value("cd").toDouble() * 88.2 * 0.15,
                current.value("force").toDouble(), 1e-8);
    click(window, compare);
    ASSERT_TRUE(waitForFrame(window));
    ASSERT_TRUE(item("comparisonReport") && item("comparisonDelta0") && item("comparisonSweeps"));
    EXPECT_NE(item("comparisonDelta0")->property("text").toString(), "—");
    EXPECT_TRUE(item("comparisonSweeps")->isEnabled());
    saveScreenshot(window, "comparison-ru");
    click(window, item("comparisonSweeps"));
    ASSERT_TRUE(waitForFrame(window));
    auto* plot = item("comparisonPlot");
    ASSERT_TRUE(plot && item("anglePlotMode0"));
    EXPECT_EQ(plot->property("count").toInt(), 3);
    EXPECT_TRUE(plot->property("comparing").toBool());
    EXPECT_TRUE(plot->property("polar").toBool());
    saveScreenshot(window, "comparison-polar");
    click(window, item("anglePlotMode0"));
    saveScreenshot(window, "comparison-lift");
    auto* canvas = findItem(plot, "anglePlot");
    auto* table = findItem(plot, "angleTable");
    ASSERT_TRUE(canvas && table && item("comparisonRuns"));
    EXPECT_EQ(table->property("currentIndex").toInt(), 2);
    const auto nearFirst = canvas->mapToScene({92, canvas->height() - 50});
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, nearFirst.toPoint());
    EXPECT_EQ(table->property("currentIndex").toInt(), 0);
    click(window, item("comparisonRuns"));
    ASSERT_TRUE(waitForFrame(window));
    ASSERT_TRUE(item("comparisonReport"));
    ASSERT_TRUE(item("closeComparison"));
    click(window, item("closeComparison"));
    EXPECT_EQ(view->result(), current);
    EXPECT_EQ(view->forceSeries(), history);
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    const auto file = QUrl::fromLocalFile(directory.filePath("сравнение.csv"));
    EXPECT_FALSE(view->saveComparison(QUrl{}));
    ASSERT_TRUE(view->saveComparison(file));
    QFile csv(file.toLocalFile());
    ASSERT_TRUE(csv.open(QIODevice::ReadOnly));
    const auto header = csv.readLine().trimmed().split(',');
    for (const auto* column : {"delta_B_minus_A", "change_pct", "shape_A", "shape_B", "size_y_m_A",
                               "size_y_m_B", "reference_area_m2", "base_cells_per_L_B", "drift_warning_A"})
    {
        ASSERT_TRUE(header.contains(column)) << column;
    }
    int rows = 0;
    while (!csv.atEnd())
    {
        const auto cells = csv.readLine().trimmed().split(',');
        ASSERT_EQ(cells.size(), header.size());
        EXPECT_EQ(cells[0], rows < 7 ? "main" : "sweep");
        if (rows == 0)
        {
            EXPECT_EQ(cells[header.indexOf("shape_A")], "Box");
            EXPECT_EQ(cells[header.indexOf("shape_B")], "Cube");
            EXPECT_DOUBLE_EQ(cells[header.indexOf("size_y_m_A")].toDouble(), 0.3);
            EXPECT_TRUE(cells[header.indexOf("size_y_m_B")].isEmpty());
            EXPECT_DOUBLE_EQ(cells[header.indexOf("reference_area_m2")].toDouble(), 0.15);
            EXPECT_EQ(cells[header.indexOf("base_cells_per_L_B")].toInt(), 10);
            EXPECT_DOUBLE_EQ(cells[header.indexOf("delta_B_minus_A")].toDouble(),
                             drag.value("delta").toDouble());
        }
        ++rows;
    }
    EXPECT_EQ(rows, 28);
    csv.close();
    click(window, item("language_en"));
    view->simulate(FlowView::Cube, {}, 500, 300, 200, 6, 0, 10, 10);
    ASSERT_TRUE(QTest::qWaitFor([&] { return compare->isEnabled(); }, 60000));
    click(window, compare);
    ASSERT_TRUE(waitForFrame(window));
    ASSERT_TRUE(item("comparisonMismatch") && item("comparisonDelta0") && item("replaceBaseline"));
    EXPECT_TRUE(item("comparisonMismatch")->property("text").toString().contains("speed"));
    EXPECT_EQ(item("comparisonDelta0")->property("text").toString(), "—");
    EXPECT_FALSE(item("comparisonSweeps")->isEnabled());
    ASSERT_TRUE(view->saveComparison(file));
    ASSERT_TRUE(csv.open(QIODevice::ReadOnly));
    EXPECT_EQ(csv.readLine().trimmed().split(','), header);
    const auto mismatch = csv.readLine().trimmed().split(',');
    ASSERT_EQ(mismatch.size(), header.size());
    EXPECT_TRUE(mismatch[header.indexOf("delta_B_minus_A")].isEmpty());
    EXPECT_TRUE(mismatch[header.indexOf("change_pct")].isEmpty());
    csv.close();
    saveScreenshot(window, "comparison-mismatch");
    click(window, item("replaceBaseline"));
    EXPECT_DOUBLE_EQ(view->comparison().value("referenceArea").toDouble(), 0.25);
    EXPECT_FALSE(view->comparison().value("speedMismatch").toBool());
    ASSERT_TRUE(view->pinBaseline(0));
    EXPECT_DOUBLE_EQ(view->comparison().value("referenceArea").toDouble(),
                     view->result().value("area").toDouble());
    click(window, clear);
    EXPECT_FALSE(view->hasBaseline());
    EXPECT_FALSE(view->saveComparison(file));
    EXPECT_EQ(baselineChanges.count(), 2);
    EXPECT_TRUE(warnings.empty()) << warnings.join("\n").toStdString();
}

TEST(Viewer, AngleStudy)
{
    QStringList warnings;
    QQmlApplicationEngine engine;
    collectWarnings(engine, warnings);
    engine.load(QUrl(QStringLiteral("qrc:/qml/Main.qml")));
    ASSERT_FALSE(engine.rootObjects().isEmpty()) << warnings.join("\n").toStdString();
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
    ASSERT_NE(window, nullptr);
    ASSERT_TRUE(QTest::qWaitForWindowExposed(window, 10000));
    auto* view = window->findChild<FlowView*>("flowView");
    const auto item = [&](const char* name) { return findItem(window->contentItem(), name); };
    auto* open = item("showAngleStudy");
    ASSERT_TRUE(view && open && item("shape2"));
    click(window, item("shape2"));
    ASSERT_TRUE(QTest::qWaitFor([&] { return open->isEnabled(); }, 60000));
    const auto original = view->result();
    const auto history = view->forceSeries();
    EXPECT_NEAR(original.value("area").toDouble(), 0.06, 1e-8);
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    const auto file = QUrl::fromLocalFile(directory.filePath("углы.csv"));
    view->startAngleStudy(FlowView::Elevation, -5, 5, 0, 0.1);
    EXPECT_FALSE(view->sweeping());
    EXPECT_EQ(view->angleError(), "InvalidAngleSweep");
    EXPECT_TRUE(view->angleStudy().isEmpty());
    click(window, open);
    auto* run = item("runAngleStudy");
    auto* save = item("saveAngleStudy");
    auto* close = item("closeAngleStudy");
    auto* first = item("sweepFirst");
    auto* last = item("sweepLast");
    auto* step = item("sweepStep");
    auto* report = item("angleReport");
    ASSERT_TRUE(run && save && close && first && last && step && report && item("angleStudyTitle"));
    EXPECT_EQ(item("angleStudyTitle")->property("text").toString(), "Серия по углам");
    EXPECT_EQ(report->property("count").toInt(), 16);
    EXPECT_FALSE(save->isEnabled());
    saveScreenshot(window, "angle-setup");
    ASSERT_TRUE(first->setProperty("value", 0));
    ASSERT_TRUE(last->setProperty("value", 15));
    EXPECT_FALSE(run->isEnabled());
    auto* stepEdit = findItem(step, "parameterInput");
    ASSERT_TRUE(stepEdit && stepEdit->setProperty("text", "5"));
    ASSERT_TRUE(QMetaObject::invokeMethod(stepEdit, "editingFinished"));
    EXPECT_EQ(report->property("count").toInt(), 4);
    ASSERT_TRUE(run->isEnabled());
    const auto rows = [&] { return view->angleStudy().value("rows").toList(); };
    click(window, run);
    ASSERT_TRUE(view->sweeping()) << warnings.join("\n").toStdString();
    EXPECT_FALSE(first->isEnabled());
    EXPECT_FALSE(view->saveAngleStudy(file));
    view->startValidation();
    view->startGridStudy({10, 14, 20});
    EXPECT_FALSE(view->validating());
    EXPECT_FALSE(view->studying());
    ASSERT_TRUE(QTest::qWaitFor([&] { return rows().size() == 1 || !view->sweeping(); }, 30000));
    ASSERT_TRUE(view->sweeping()) << view->angleError().toStdString();
    click(window, run);
    ASSERT_FALSE(view->sweeping());
    ASSERT_EQ(rows().size(), 1);
    const auto cached = rows().front().toMap();
    EXPECT_DOUBLE_EQ(cached.value("drag").toDouble(), original.value("force").toDouble());
    EXPECT_DOUBLE_EQ(view->angleStudy().value("referenceArea").toDouble(), original.value("area").toDouble());
    EXPECT_TRUE(save->isEnabled());
    ASSERT_TRUE(view->saveAngleStudy(file));
    QFile csv(file.toLocalFile());
    ASSERT_TRUE(csv.open(QIODevice::ReadOnly));
    const auto header = csv.readLine().trimmed().split(',');
    ASSERT_EQ(header.size(), 22);
    EXPECT_EQ(header[8], "reference_area_m2");
    EXPECT_EQ(csv.readLine().trimmed().split(',').size(), header.size());
    EXPECT_TRUE(csv.atEnd());
    csv.close();
    click(window, close);
    click(window, item("language_en"));
    window->resize(1000, 680);
    ASSERT_TRUE(waitForFrame(window));
    click(window, open);
    EXPECT_EQ(run->property("text").toString(), "Resume");
    ASSERT_TRUE(waitForFrame(window));
    // A submitted frame can still have the layout from before the resize. Wait for the dialog's
    // rightmost controls to fit before measuring the parameters and clicking Resume.
    ASSERT_TRUE(QTest::qWaitFor([&] {
        const auto bounds = window->contentItem()->boundingRect();
        return bounds.contains(step->mapRectToScene(step->boundingRect())) &&
               bounds.contains(run->mapRectToScene(run->boundingRect()));
    }));
    qreal edge = 0;
    for (auto* control : {item("sweepElevation"), first, last, step})
    {
        ASSERT_NE(control, nullptr);
        const auto bounds = control->mapRectToScene(control->boundingRect());
        EXPECT_GE(bounds.left(), edge);
        EXPECT_LE(bounds.right(), window->width());
        if (auto* edit = findItem(control, "parameterInput"))
        {
            EXPECT_TRUE(bounds.contains(edit->mapRectToScene(edit->boundingRect())));
        }
        edge = bounds.right();
    }
    QSignalSpy changes(view, &FlowView::angleStudyChanged);
    click(window, run);
    ASSERT_TRUE(view->sweeping());
    ASSERT_TRUE(QTest::qWaitFor([&] { return !view->sweeping(); }, 120000));
    ASSERT_TRUE(view->angleError().isEmpty()) << view->angleError().toStdString();
    EXPECT_EQ(changes.count(), 3);
    EXPECT_EQ(view->angleProgress(), 100);
    ASSERT_EQ(rows().size(), 4);
    EXPECT_EQ(rows()[0].toMap(), cached);
    EXPECT_EQ(view->result(), original);
    EXPECT_EQ(view->forceSeries(), history);
    EXPECT_FALSE(view->saveAngleStudy(QUrl{}));
    ASSERT_TRUE(view->saveAngleStudy(file));
    ASSERT_TRUE(csv.open(QIODevice::ReadOnly));
    EXPECT_EQ(csv.readLine().trimmed().split(','), header);
    for (int i = 0; i < 4; ++i)
    {
        const auto fields = csv.readLine().trimmed().split(',');
        ASSERT_EQ(fields.size(), header.size());
        EXPECT_EQ(fields[0].toDouble(), 0);
        EXPECT_EQ(fields[1].toDouble(), 5 * i);
        EXPECT_DOUBLE_EQ(fields[8].toDouble(), original.value("area").toDouble());
        EXPECT_NEAR(fields[12].toDouble() * 88.2 * 0.06, fields[9].toDouble(), 1e-8);
        EXPECT_DOUBLE_EQ(fields[13].toDouble(), rows()[i].toMap().value("cl").toDouble());
        EXPECT_EQ(fields[16].toInt(), rows()[i].toMap().value("stable").toBool());
        EXPECT_EQ(fields[17].toInt(), rows()[i].toMap().value("steady").toBool());
    }
    EXPECT_TRUE(csv.atEnd());
    auto* plot = item("anglePlot");
    auto* table = item("angleTable");
    ASSERT_TRUE(plot && table);
    ASSERT_TRUE(waitForFrame(window));
    const auto nearFirst = plot->mapToScene({92, plot->height() - 50});
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, nearFirst.toPoint());
    EXPECT_EQ(table->property("currentIndex").toInt(), 0);
    saveScreenshot(window, "angle-sweep");
    for (const auto* name : {"anglePlotMode1", "anglePlotMode2", "anglePlotMode3"})
    {
        ASSERT_TRUE(item(name));
        click(window, item(name));
        ASSERT_TRUE(waitForFrame(window));
    }
    EXPECT_EQ(report->property("mode").toInt(), 3);
    click(window, close);
    click(window, item("language_ru"));
    click(window, open);
    saveScreenshot(window, "angle-polar-ru");
    click(window, close);
    auto* area = item("referenceArea");
    ASSERT_TRUE(area && area->setProperty("text", "0,125"));
    ASSERT_TRUE(QMetaObject::invokeMethod(area, "editingFinished"));
    click(window, open);
    ASSERT_TRUE(item("sweepAzimuth"));
    click(window, item("sweepAzimuth"));
    EXPECT_FALSE(save->isEnabled());
    click(window, run);
    ASSERT_TRUE(view->sweeping());
    ASSERT_TRUE(QTest::qWaitFor([&] { return rows().size() == 1 || !view->sweeping(); }, 30000));
    click(window, close);
    EXPECT_FALSE(view->sweeping());
    ASSERT_EQ(rows().size(), 1);
    EXPECT_EQ(view->angleStudy().value("axis").toInt(), FlowView::Azimuth);
    EXPECT_NEAR(rows()[0].toMap().value("cd").toDouble() * 88.2 * 0.125, original.value("force").toDouble(),
                1e-8);
    view->startAngleStudy(FlowView::Azimuth, 0, 15, 5, 0.125);
    ASSERT_TRUE(view->sweeping());
    view->simulate(0, {}, 500, 300, 200, 0, 0, 0, 10);
    ASSERT_TRUE(QTest::qWaitFor([&] { return !view->running(); }, 10000));
    EXPECT_FALSE(view->sweeping());
    EXPECT_TRUE(view->angleStudy().isEmpty());
    EXPECT_FALSE(view->saveAngleStudy(file));
    EXPECT_FALSE(open->isEnabled());
    EXPECT_TRUE(warnings.empty()) << warnings.join("\n").toStdString();
}

TEST(Viewer, Validation)
{
    QStringList warnings;
    QQmlApplicationEngine engine;
    collectWarnings(engine, warnings);
    engine.load(QUrl(QStringLiteral("qrc:/qml/Main.qml")));
    ASSERT_FALSE(engine.rootObjects().isEmpty()) << warnings.join("\n").toStdString();
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
    ASSERT_NE(window, nullptr);
    ASSERT_TRUE(QTest::qWaitForWindowExposed(window, 10000));
    auto* view = window->findChild<FlowView*>("flowView");
    const auto item = [&](const char* name) { return findItem(window->contentItem(), name); };
    auto* open = item("showValidation");
    ASSERT_TRUE(view && open);
    ASSERT_TRUE(QTest::qWaitFor([&] { return view->progress() == 100 && open->isEnabled(); }, 60000));
    const auto original = view->result();
    const auto history = view->forceSeries();
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    const auto file = QUrl::fromLocalFile(directory.filePath("валидация.csv"));
    click(window, open);
    auto* table = item("validationTable");
    auto* run = item("runValidation");
    auto* close = item("closeValidation");
    auto* save = item("saveValidation");
    ASSERT_TRUE(table && run && close && save);
    const auto completed = [&] { return table->property("completed").toInt(); };
    ASSERT_EQ(view->validationRows().size(), 10);
    EXPECT_EQ(completed(), 0);
    EXPECT_FALSE(save->isEnabled());
    EXPECT_FALSE(view->saveValidation(file));
    QSignalSpy rowChanges(view, &FlowView::validationRowsChanged);
    click(window, run);
    ASSERT_TRUE(view->validating());
    EXPECT_TRUE(rowChanges.isEmpty());
    ASSERT_TRUE(QTest::qWaitFor([&] { return completed() > 0 || !view->validating(); }, 120000));
    ASSERT_TRUE(view->validating()) << view->validationError().toStdString();
    EXPECT_FALSE(view->saveValidation(file));
    click(window, run);
    ASSERT_FALSE(view->validating());
    ASSERT_EQ(completed(), 1);
    EXPECT_EQ(rowChanges.count(), 1);
    EXPECT_TRUE(save->isEnabled());
    const auto first = view->validationRows()[0].toMap();
    EXPECT_TRUE(first.value("measured").toBool());
    EXPECT_FALSE(view->validationRows()[1].toMap().contains("cd"));
    ASSERT_TRUE(view->saveValidation(file));
    QFile csv(file.toLocalFile());
    ASSERT_TRUE(csv.open(QIODevice::ReadOnly));
    const auto header = csv.readLine().trimmed().split(',');
    const auto fields = csv.readLine().trimmed().split(',');
    ASSERT_EQ(header.size(), 24);
    ASSERT_EQ(fields.size(), header.size());
    EXPECT_EQ(fields[0], "Roos-Willmarth-1971");
    EXPECT_DOUBLE_EQ(fields[1].toDouble(), 50.6);
    EXPECT_DOUBLE_EQ(fields[11].toDouble(), first.value("cd").toDouble());
    EXPECT_DOUBLE_EQ(fields[12].toDouble(), 1.58);
    EXPECT_DOUBLE_EQ(fields[14].toDouble(), 100 * first.value("deviation").toDouble());
    EXPECT_EQ(fields[16].toInt(), first.value("withinBand").toBool());
    EXPECT_EQ(fields[18].toInt(), first.value("steady").toBool());
    if (first.contains("fluxWarning"))
    {
        EXPECT_DOUBLE_EQ(fields[20].toDouble(), 100 * first.value("fluxWarning").toDouble());
    }
    EXPECT_TRUE(csv.atEnd());
    saveScreenshot(window, "validation");
    click(window, close);
    window->resize(1000, 680);
    ASSERT_TRUE(waitForFrame(window));
    click(window, item("language_en"));
    click(window, open);
    EXPECT_EQ(item("validationTitle")->property("text").toString(), "Model validation · Sphere drag");
    EXPECT_EQ(run->property("text").toString(), "Resume");
    click(window, run);
    ASSERT_TRUE(view->validating());
    EXPECT_EQ(rowChanges.count(), 1);
    ASSERT_TRUE(QTest::qWaitFor([&] { return completed() > 1 || !view->validating(); }, 120000));
    ASSERT_TRUE(view->validating()) << view->validationError().toStdString();
    saveScreenshot(window, "validation-en");
    click(window, close);
    ASSERT_TRUE(QTest::qWaitFor([&] { return !view->validating(); }));
    EXPECT_EQ(completed(), 2);
    EXPECT_EQ(rowChanges.count(), 2);
    EXPECT_EQ(view->validationRows()[0].toMap(), first);
    EXPECT_EQ(view->result(), original);
    EXPECT_EQ(view->forceSeries(), history);
    view->startValidation();
    ASSERT_TRUE(view->validating());
    view->simulate(0, {}, 500, 300, 200, 0, 0, 0, 10);
    ASSERT_TRUE(QTest::qWaitFor([&] { return !view->running(); }));
    EXPECT_FALSE(view->validating());
    EXPECT_EQ(completed(), 2);
    EXPECT_EQ(view->validationRows()[0].toMap(), first);
    EXPECT_TRUE(warnings.empty()) << warnings.join("\n").toStdString();
}

TEST(Viewer, FlowSlice)
{
    QStringList warnings;
    QQmlApplicationEngine engine;
    collectWarnings(engine, warnings);
    engine.load(QUrl(QStringLiteral("qrc:/qml/Main.qml")));
    ASSERT_FALSE(engine.rootObjects().isEmpty()) << warnings.join("\n").toStdString();
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
    ASSERT_NE(window, nullptr);
    ASSERT_TRUE(waitForFrame(window));
    auto* view = window->findChild<FlowView*>("flowView");
    const auto item = [&](const char* name) { return findItem(window->contentItem(), name); };
    auto* toggle = item("sliceToggle");
    auto* slider = item("sliceSlider");
    auto* probe = item("sliceProbe");
    ASSERT_TRUE(view && toggle && slider && probe && item("sliceOnly") && item("sliceCenter"));
    ASSERT_TRUE(item("sliceXY") && item("sliceYZ") && item("sliceXZ") && item("speedToggle"));
    ASSERT_TRUE(item("azimuth") && item("elevation") && item("refinementToggle") && item("shape2"));
    ASSERT_TRUE(QTest::qWaitFor([&] { return toggle->isEnabled(); }, 30000));
    ASSERT_FALSE(slider->isVisible());
    const auto result = view->result();
    const auto history = view->forceSeries();
    QSignalSpy changes(view, &FlowView::statusChanged);
    click(window, toggle);
    ASSERT_TRUE(waitForFrame(window));
    EXPECT_TRUE(view->property("sliceVisible").toBool());
    EXPECT_EQ(view->property("slicePlane").toInt(), FlowView::XZ);
    ASSERT_TRUE(slider->isVisible());
    click(window, item("speedToggle"));
    EXPECT_EQ(view->property("lineColor").toInt(), FlowView::Speed);
    saveScreenshot(window, "slice-3d");
    click(window, item("linesToggle"));
    click(window, item("sliceOnly"));
    ASSERT_TRUE(waitForFrame(window));
    EXPECT_TRUE(view->property("sliceOnly").toBool());
    const auto speed = modelImage(window, view);
    click(window, item("pressureToggle"));
    EXPECT_EQ(view->property("lineColor").toInt(), FlowView::Pressure);
    EXPECT_NE(modelImage(window, view), speed);
    const auto cursor = view->mapToScene({0.3 * view->width(), 0.5 * view->height()});
    QSignalSpy probes(view, &FlowView::sliceProbed);
    QTest::mouseMove(window, cursor.toPoint());
    const auto reading = [&] { return probe->property("values").toMap(); };
    EXPECT_TRUE(QTest::qWaitFor([&] { return reading().contains("pressure"); }))
        << probes.count() << " probe replies. " << warnings.join("\n").toStdString();
    EXPECT_GT(reading().value("speed").toDouble(), 0);
    EXPECT_NEAR(reading().value("cp").toDouble(), reading().value("pressure").toDouble() / 88.2, 1e-8);
    saveScreenshot(window, "slice-pressure");
    click(window, item("sliceXY"));
    EXPECT_EQ(view->property("slicePlane").toInt(), FlowView::XY);
    click(window, item("sliceYZ"));
    EXPECT_EQ(view->property("slicePlane").toInt(), FlowView::YZ);
    ASSERT_TRUE(waitForFrame(window));
    EXPECT_EQ(slider->property("from").toDouble(), -3);
    EXPECT_EQ(slider->property("to").toDouble(), 5);
    // At X = 0 the middle of the YZ plane is inside the sphere.
    probes.clear();
    const auto middle = view->mapToScene(view->boundingRect().center()).toPoint();
    QTest::mouseMove(window, middle);
    ASSERT_TRUE(QTest::qWaitFor([&] { return !probes.isEmpty(); }));
    EXPECT_TRUE(reading().isEmpty());
    const auto center = modelImage(window, view);
    click(window, slider);
    EXPECT_NEAR(view->property("sliceOffset").toDouble(), 1, 0.05);
    EXPECT_NE(modelImage(window, view), center);
    // Return the pointer from the slider to the wake before requesting another reading.
    QTest::mouseMove(window, middle + QPoint(1, 0));
    ASSERT_TRUE(QTest::qWaitFor([&] { return reading().contains("speed"); }));
    saveScreenshot(window, "slice-wake");
    click(window, item("sliceCenter"));
    EXPECT_EQ(view->property("sliceOffset").toDouble(), 0);
    click(window, item("cpToggle"));
    window->resize(1000, 680);
    click(window, item("language_en"));
    EXPECT_EQ(toggle->property("text").toString(), "Flow slice");
    saveScreenshot(window, "slice-transverse");
    EXPECT_EQ(view->result(), result);
    EXPECT_EQ(view->forceSeries(), history);
    EXPECT_TRUE(changes.isEmpty());

    ASSERT_TRUE(item("azimuth")->setProperty("value", 25));
    ASSERT_TRUE(item("elevation")->setProperty("value", 15));
    ASSERT_TRUE(item("refinementToggle")->setProperty("checked", true));
    click(window, item("shape2"));
    EXPECT_FALSE(view->property("sliceVisible").toBool());
    EXPECT_FALSE(toggle->isEnabled());
    EXPECT_TRUE(reading().isEmpty());
    ASSERT_TRUE(QTest::qWaitFor([&] { return toggle->isEnabled(); }, 45000));
    EXPECT_TRUE(view->property("sliceVisible").toBool());
    click(window, item("sliceXZ"));
    click(window, item("spinToggle"));
    saveScreenshot(window, "slice-refined");
    click(window, toggle);
    EXPECT_FALSE(view->property("sliceVisible").toBool());
    EXPECT_FALSE(slider->isVisible());
    view->simulate(FlowView::Sphere, {}, 500, 300, 200, 0, 0, 0, 10);
    ASSERT_TRUE(QTest::qWaitFor([&] { return !view->running(); }));
    EXPECT_FALSE(toggle->isEnabled());
    EXPECT_TRUE(warnings.empty()) << warnings.join("\n").toStdString();
}

TEST(Viewer, Window)
{
    QStringList warnings;
    QQmlApplicationEngine engine;
    collectWarnings(engine, warnings);
    engine.load(QUrl(QStringLiteral("qrc:/qml/Main.qml")));
    ASSERT_FALSE(engine.rootObjects().isEmpty()) << warnings.join("\n").toStdString();
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
    ASSERT_NE(window, nullptr);
    ASSERT_TRUE(QTest::qWaitForWindowExposed(window, 10000));
    auto* view = window->findChild<FlowView*>("flowView");
    ASSERT_NE(view, nullptr);
    ASSERT_TRUE(QTest::qWaitFor([&] { return !view->running(); }, 30000)) << view->progress();
    EXPECT_TRUE(view->error().isEmpty()) << view->error().toStdString();
    EXPECT_GT(view->result().value("force").toDouble(), 0);
    EXPECT_LT(view->result().value("pressureMin").toDouble(), 0);
    EXPECT_GT(view->result().value("pressureMax").toDouble(), 0);
    saveScreenshot(window, "sphere");

    auto* history = findItem(window->contentItem(), "saveForceHistory");
    ASSERT_TRUE(history && history->isEnabled());
    auto* showHistory = findItem(window->contentItem(), "showForceHistory");
    ASSERT_TRUE(showHistory && showHistory->isEnabled());
    EXPECT_TRUE(view->result().contains("dragDriftWarning"));
    EXPECT_FALSE(view->result().value("dragDriftWarning").toBool());
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    const auto csv = QUrl::fromLocalFile(directory.filePath("силы.csv"));
    EXPECT_FALSE(view->saveForceHistory(QUrl::fromLocalFile(directory.path())));
    EXPECT_FALSE(view->saveForceHistory(QUrl{}));

    auto* box = findItem(window->contentItem(), "shape2");
    auto* run = findItem(window->contentItem(), "runButton");
    auto* lines = findItem(window->contentItem(), "linesToggle");
    auto* motion = findItem(window->contentItem(), "motionToggle");
    auto* grid = findItem(window->contentItem(), "gridToggle");
    auto* spin = findItem(window->contentItem(), "spinToggle");
    auto* pressure = findItem(window->contentItem(), "pressureToggle");
    auto* cp = findItem(window->contentItem(), "cpToggle");
    auto* vectors = findItem(window->contentItem(), "forcesToggle");
    auto* total = findItem(window->contentItem(), "resultantToggle");
    auto* totalRow = findItem(window->contentItem(), "resultantRow");
    ASSERT_TRUE(vectors && total && totalRow);
    EXPECT_TRUE(vectors->property("checked").toBool());
    EXPECT_FALSE(total->property("checked").toBool());
    EXPECT_FALSE(totalRow->isVisible());
    auto* cpRange = findItem(window->contentItem(), "cpRange");
    auto* legend = findItem(window->contentItem(), "legendTitle");
    ASSERT_TRUE(box && run && lines && motion && grid && spin && pressure && cp && cpRange && legend);
    ASSERT_TRUE(view->hasLines());
    const auto result = view->result();
    QSignalSpy statusChanges(view, &FlowView::statusChanged);
    QSignalSpy displayChanges(view, &FlowView::displayChanged);
    EXPECT_EQ(view->property("lineColor").toInt(), FlowView::Vorticity);
    EXPECT_TRUE(view->property("gridVisible").toBool());
    // A binding must follow a programmatic change as well as a button click.
    ASSERT_TRUE(grid->setProperty("checked", false));
    EXPECT_FALSE(view->property("gridVisible").toBool());
    EXPECT_TRUE(view->property("linesVisible").toBool());
    EXPECT_TRUE(view->property("animationEnabled").toBool());
    EXPECT_EQ(displayChanges.count(), 1);
    ASSERT_TRUE(view->setProperty("lineColor", QVariant::fromValue(FlowView::Vorticity)));
    EXPECT_EQ(displayChanges.count(), 1);
    click(window, grid);
    EXPECT_TRUE(view->property("gridVisible").toBool());
    EXPECT_EQ(displayChanges.count(), 2);
    checkMotion(window, view, true);
    click(window, motion);
    ASSERT_FALSE(motion->property("checked").toBool());
    EXPECT_FALSE(view->property("animationEnabled").toBool());
    checkMotion(window, view, false);
    EXPECT_EQ(result.value("resultant"), result.value("force"));
    click(window, total);
    EXPECT_TRUE(view->property("resultantVisible").toBool());
    saveScreenshot(window, "sphere-total");
    const auto summedSphere = modelImage(window, view);
    click(window, vectors);
    EXPECT_FALSE(view->property("forcesVisible").toBool());
    EXPECT_EQ(modelImage(window, view), summedSphere);
    click(window, vectors);
    click(window, total);
    EXPECT_NEAR(result.value("cpMin").toDouble(), result.value("pressureMin").toDouble() / 88.2, 1e-10);
    EXPECT_NEAR(result.value("cpMax").toDouble(), result.value("pressureMax").toDouble() / 88.2, 1e-10);
    click(window, pressure);
    EXPECT_EQ(view->property("lineColor").toInt(), FlowView::Pressure);
    EXPECT_TRUE(pressure->property("checked").toBool());
    EXPECT_FALSE(spin->property("checked").toBool());
    EXPECT_EQ(view->result(), result);
    saveScreenshot(window, "pressure");
    click(window, cp);
    EXPECT_EQ(view->property("lineColor").toInt(), FlowView::PressureCoefficient);
    EXPECT_TRUE(cp->property("checked").toBool());
    EXPECT_FALSE(pressure->property("checked").toBool());
    EXPECT_TRUE(legend->property("text").toString().contains("Cₚ"));
    EXPECT_EQ(view->result(), result);
    saveScreenshot(window, "cp");
    click(window, motion);
    checkMotion(window, view, true);
    click(window, pressure);
    EXPECT_FALSE(cp->property("checked").toBool());
    EXPECT_TRUE(pressure->property("checked").toBool());
    checkMotion(window, view, true);
    click(window, spin);
    EXPECT_FALSE(pressure->property("checked").toBool());
    click(window, spin);
    EXPECT_FALSE(spin->property("checked").toBool());
    EXPECT_EQ(view->property("lineColor").toInt(), FlowView::Uniform);
    checkMotion(window, view, true);
    click(window, spin);
    EXPECT_EQ(view->progress(), 100);
    EXPECT_EQ(view->result(), result);
    EXPECT_TRUE(statusChanges.isEmpty());

    auto* cube = findItem(window->contentItem(), "shape1");
    ASSERT_NE(cube, nullptr);
    click(window, cube);
    ASSERT_TRUE(QTest::qWaitFor([&] { return view->progress() == 100; }, 30000));
    checkMotion(window, view, true);

    click(window, box);
    ASSERT_TRUE(view->running());
    click(window, run);
    EXPECT_FALSE(view->running());
    EXPECT_FALSE(view->hasLines());
    EXPECT_TRUE(view->result().isEmpty());
    EXPECT_FALSE(history->isEnabled());
    EXPECT_FALSE(showHistory->isEnabled());
    EXPECT_TRUE(view->forceSeries().isEmpty());
    EXPECT_FALSE(view->saveForceHistory(csv));
    click(window, run);
    ASSERT_TRUE(QTest::qWaitFor([&] { return view->progress() == 100; }, 30000));
    EXPECT_NEAR(view->result().value("area").toDouble(), 0.06, 1e-6);
    auto* angle = findItem(window->contentItem(), "azimuth");
    auto* elevation = findItem(window->contentItem(), "elevation");
    auto* referenceArea = findItem(window->contentItem(), "referenceArea");
    auto* dragMetric = findItem(window->contentItem(), "dragMetric");
    auto* liftMetric = findItem(window->contentItem(), "liftMetric");
    auto* sideMetric = findItem(window->contentItem(), "sideMetric");
    auto* ratioMetric = findItem(window->contentItem(), "ratioMetric");
    ASSERT_TRUE(angle && elevation && referenceArea && dragMetric && liftMetric && sideMetric && ratioMetric);
    window->resize(1024, 700);
    saveScreenshot(window, "box");
    ASSERT_TRUE(angle->setProperty("value", 25));
    ASSERT_TRUE(elevation->setProperty("value", 15));
    ASSERT_TRUE(QMetaObject::invokeMethod(window, "run"));
    ASSERT_TRUE(QTest::qWaitFor([&] { return view->progress() == 100; }, 30000));
    const auto forces = view->result();
    const double drag = forces.value("force").toDouble();
    const double lift = forces.value("lift").toDouble();
    const double sideForce = forces.value("sideForce").toDouble();
    ASSERT_GT(drag, 0);
    EXPECT_GT(lift, 0);
    EXPECT_GT(sideForce, 0);
    checkForceHistory(view, csv, 1);
    click(window, showHistory);
    auto* chart = findItem(window->contentItem(), "forceChart");
    auto* average = findItem(window->contentItem(), "averagingWindow");
    auto* full = findItem(window->contentItem(), "fullRun");
    auto* closeChart = findItem(window->contentItem(), "closeForceChart");
    ASSERT_TRUE(chart && chart->isVisible() && average && full && closeChart);
    auto* diagnostics = findItem(window->contentItem(), "timeDiagnostics");
    ASSERT_TRUE(diagnostics && diagnostics->isVisible());
    EXPECT_TRUE(diagnostics->property("text").toString().contains("Значение / порог"));
    auto* plotDrag = findItem(chart, "plotDrag");
    auto* plotLift = findItem(chart, "plotLift");
    auto* plotSide = findItem(chart, "plotSide");
    auto* cursor = findItem(chart, "plotCursor");
    ASSERT_TRUE(plotDrag && plotLift && plotSide && cursor);
    EXPECT_EQ(chart->property("first").toInt(), 0);
    EXPECT_EQ(chart->property("last").toInt(), forces.value("forceSamples").toInt() - 1);
    QTest::mouseMove(window, cursor->mapToScene(cursor->boundingRect().center()).toPoint());
    ASSERT_TRUE(QTest::qWaitFor([&] { return cursor->property("containsMouse").toBool(); }, 2000));
    EXPECT_NEAR(chart->property("sample").toInt(), chart->property("last").toInt() / 2.0, 1);
    saveScreenshot(window, "force-history");
    click(window, average);
    EXPECT_EQ(chart->property("first").toInt(), view->forceSeries().value("averageStart").toInt());
    click(window, plotDrag);
    EXPECT_FALSE(plotDrag->property("checked").toBool());
    saveScreenshot(window, "force-window");
    click(window, plotLift);
    EXPECT_FALSE(plotSide->isEnabled());
    click(window, plotLift);
    EXPECT_TRUE(plotSide->isEnabled());
    click(window, plotDrag);
    click(window, full);
    EXPECT_EQ(chart->property("first").toInt(), 0);
    click(window, closeChart);
    ASSERT_TRUE(QTest::qWaitFor([&] { return !chart->isVisible(); }, 2000));
    EXPECT_EQ(view->result(), forces);
    EXPECT_NEAR(forces.value("liftToDrag").toDouble(), lift / drag, 1e-10);
    EXPECT_NEAR(forces.value("resultant").toDouble(), std::hypot(drag, sideForce, lift), 1e-10);

    // A fixed reference area changes only the displayed coefficients.
    const auto originalCl = liftMetric->property("detail");
    const auto originalRatio = ratioMetric->property("value");
    ASSERT_TRUE(referenceArea->setProperty("text", "0.25"));
    ASSERT_TRUE(QMetaObject::invokeMethod(referenceArea, "editingFinished"));
    EXPECT_EQ(view->result(), forces);
    EXPECT_EQ(ratioMetric->property("value"), originalRatio);
    const auto normalized = [](double force) {
        return QLocale("ru_RU").toString(force / (88.2 * 0.25), 'f', 3);
    };
    EXPECT_TRUE(dragMetric->property("detail").toString().endsWith(normalized(drag)));
    EXPECT_TRUE(liftMetric->property("detail").toString().endsWith(normalized(lift)));
    EXPECT_TRUE(sideMetric->property("detail").toString().endsWith(normalized(sideForce)));
    saveScreenshot(window, "forces");
    click(window, lines);
    const auto components = modelImage(window, view);
    ASSERT_FALSE(components.isNull());
    click(window, total);
    EXPECT_TRUE(totalRow->isVisible());
    EXPECT_EQ(totalRow->property("newtons"), forces.value("resultant"));
    saveScreenshot(window, "force-vectors");
    const auto combined = modelImage(window, view);
    click(window, vectors);
    const auto resultant = modelImage(window, view);
    click(window, total);
    const auto hidden = modelImage(window, view);
    EXPECT_NE(components, hidden);
    EXPECT_NE(resultant, hidden);
    EXPECT_NE(combined, components);
    EXPECT_NE(combined, resultant);
    click(window, vectors);
    EXPECT_EQ(modelImage(window, view), components);
    click(window, lines);
    EXPECT_EQ(view->result(), forces);
    EXPECT_EQ(view->progress(), 100);
    ASSERT_TRUE(referenceArea->setProperty("text", ""));
    ASSERT_TRUE(QMetaObject::invokeMethod(referenceArea, "editingFinished"));
    EXPECT_EQ(liftMetric->property("detail"), originalCl);
    ASSERT_TRUE(elevation->setProperty("value", 0));
    auto* slider = findItem(angle, "parameterSlider");
    ASSERT_NE(slider, nullptr);
    const auto target = slider->mapToScene({slider->width() * 0.74, slider->height() / 2});
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, target.toPoint());
    const double degrees = angle->property("value").toDouble();
    ASSERT_GT(degrees, 80);
    ASSERT_TRUE(QTest::qWaitFor([&] { return view->progress() == 100; }, 30000));
    const double radians = degrees * std::numbers::pi / 180;
    const double projected = 0.06 * std::abs(std::cos(radians)) + 0.1 * std::abs(std::sin(radians));
    EXPECT_NEAR(view->result().value("area").toDouble(), projected, 1e-6);
    saveScreenshot(window, "angled");
    checkMotion(window, view, true);
    click(window, slider);
    const auto file = QUrl::fromLocalFile(QFileInfo("examples/Nozzle.stl").absoluteFilePath());
    ASSERT_TRUE(QMetaObject::invokeMethod(window, "openStl", Q_ARG(QVariant, QVariant(file))));
    window->resize(1340, 850);
    ASSERT_TRUE(waitForFrame(window));
    auto* refinement = findItem(window->contentItem(), "refinementToggle");
    ASSERT_TRUE(refinement);
    EXPECT_FALSE(refinement->property("checked").toBool());
    click(window, refinement);
    ASSERT_TRUE(refinement->property("checked").toBool());
    ASSERT_TRUE(view->running());
    ASSERT_TRUE(QTest::qWaitFor([&] { return !view->running(); }, 60000)) << view->progress();
    EXPECT_TRUE(view->error().isEmpty()) << view->error().toStdString();
    EXPECT_GT(view->result().value("cells").toInt(), 128000);
    EXPECT_LT(view->result().value("cells").toInt(), 1024000);
    EXPECT_LT(view->result().value("pressureMin").toDouble(), 0);
    EXPECT_GT(view->result().value("pressureMax").toDouble(), 0);
    EXPECT_GT(view->result().value("force").toDouble(), 0);
    checkForceHistory(view, csv, 2);
    auto* side = findItem(window->contentItem(), "camera1");
    ASSERT_NE(side, nullptr);
    click(window, side);
    saveScreenshot(window, "nozzle");
    checkMotion(window, view, true);
    click(window, lines);
    EXPECT_FALSE(lines->property("checked").toBool());
    EXPECT_FALSE(view->property("linesVisible").toBool());
    EXPECT_TRUE(view->property("animationEnabled").toBool());
    EXPECT_FALSE(motion->isEnabled());
    EXPECT_FALSE(pressure->isEnabled());
    EXPECT_FALSE(cp->isEnabled());
    checkMotion(window, view, false);
    click(window, lines);
    checkMotion(window, view, true);

    // A synchronous restart must not let the first job publish with the replacement's stop token.
    click(window, cp);
    click(window, showHistory);
    ASSERT_TRUE(chart->isVisible());
    EXPECT_EQ(chart->property("last").toInt(), view->result().value("forceSamples").toInt() - 1);
    QObject::connect(
        view, &FlowView::statusChanged, view, [view] { view->simulate(1, {}, 500, 300, 200, 0, 0, 0, 10); },
        Qt::SingleShotConnection);
    view->simulate(1, {}, 500, 300, 200, 30, 0, 0, 14);
    ASSERT_TRUE(QTest::qWaitFor([&] { return !view->running(); }, 5000));
    EXPECT_FALSE(chart->isVisible());
    EXPECT_EQ(chart->property("last").toInt(), -1);
    EXPECT_FALSE(showHistory->isEnabled());
    EXPECT_TRUE(view->forceSeries().isEmpty());
    EXPECT_EQ(view->result().value("force").toDouble(), 0);
    EXPECT_EQ(view->result().value("lift").toDouble(), 0);
    EXPECT_EQ(view->result().value("sideForce").toDouble(), 0);
    EXPECT_EQ(view->result().value("resultant").toDouble(), 0);
    const auto still = modelImage(window, view);
    click(window, total);
    click(window, vectors);
    EXPECT_EQ(modelImage(window, view), still);
    EXPECT_FALSE(view->result().contains("cl"));
    EXPECT_FALSE(view->result().contains("cy"));
    EXPECT_FALSE(view->result().contains("liftToDrag"));
    EXPECT_TRUE(dragMetric->property("detail").toString().endsWith("—"));
    EXPECT_TRUE(liftMetric->property("detail").toString().endsWith("—"));
    EXPECT_TRUE(sideMetric->property("detail").toString().endsWith("—"));
    EXPECT_EQ(ratioMetric->property("value").toString(), "—");
    EXPECT_EQ(view->result().value("pressureMin").toDouble(), 0);
    EXPECT_EQ(view->result().value("pressureMax").toDouble(), 0);
    EXPECT_FALSE(view->result().contains("cpMin"));
    EXPECT_FALSE(view->result().contains("cpMax"));
    EXPECT_TRUE(cpRange->property("text").toString().endsWith("—"));
    EXPECT_FALSE(legend->isVisible());
    EXPECT_EQ(view->result().value("steps").toInt(), 0);
    EXPECT_EQ(view->result().value("forceSamples").toInt(), 0);
    EXPECT_FALSE(history->isEnabled());
    EXPECT_FALSE(view->saveForceHistory(csv));
    EXPECT_EQ(view->progress(), 100);
    EXPECT_FALSE(view->hasLines());
    checkMotion(window, view, false);
    view->simulate(3, {}, 500, 300, 200, 0, 0, 0, 10);
    ASSERT_TRUE(QTest::qWaitFor([&] { return !view->running(); }, 5000));
    EXPECT_FALSE(view->error().isEmpty());
    EXPECT_TRUE(view->result().isEmpty());
    EXPECT_FALSE(totalRow->isVisible());
    view->cancel();
    EXPECT_TRUE(view->error().isEmpty());
    statusChanges.clear();
    view->cancel();
    EXPECT_TRUE(statusChanges.isEmpty());
    EXPECT_TRUE(warnings.empty()) << warnings.join("\n").toStdString();

    // Exercise destruction with an active job.
    view->simulate(0, {}, 500, 300, 200, 12, 0, 0, 20);
    ASSERT_TRUE(QTest::qWaitFor([&] { return view->progress() > 0 && view->running(); }, 10000));
}

int main(int argc, char** argv)
{
    FlowView::configureGraphics();
    QGuiApplication app(argc, argv);
    QTemporaryDir settings;
    if (!settings.isValid())
    {
        return 1;
    }
    QCoreApplication::setOrganizationName("AeroLabTests");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
    QQuickStyle::setStyle("Basic");
    qmlRegisterType<FlowView>("AeroLab", 1, 0, "FlowView");
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
