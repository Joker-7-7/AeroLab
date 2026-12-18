#include "FlowView.hpp"
#include "StlFixture.hpp"

#include <gtest/gtest.h>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QLocale>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <vtkActorCollection.h>
#include <vtkCamera.h>
#include <vtkMatrix4x4.h>
#include <vtkRendererCollection.h>
#include <vtkRenderWindow.h>

#include <cmath>
#include <numbers>

namespace
{
void saveScreenshot(QQuickWindow* window, const QString& file)
{
    QTest::qWait(150);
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
    EXPECT_EQ(averaged, ratio * 2 * (steps / 6));
    EXPECT_NEAR(sum.x / averaged, result.value("force").toDouble(), 1e-10);
    EXPECT_NEAR(sum.y / averaged, result.value("sideForce").toDouble(), 1e-10);
    EXPECT_NEAR(sum.z / averaged, result.value("lift").toDouble(), 1e-10);
}

QImage modelImage(QQuickWindow* window, FlowView* view)
{
    QTest::qWait(150);
    const auto image = window->grabWindow();
    // Exclude the toggles and legend. Only the arrows should change over the stationary body.
    const auto center = view->mapToScene(view->boundingRect().center()) * image.devicePixelRatio();
    const auto radius = view->height() * 0.18 * image.devicePixelRatio();
    return image.copy(
        QRectF(center.x() - radius, center.y() - radius, 2 * radius, 2 * radius).toAlignedRect());
}

void checkMotion(QQuickWindow* window, FlowView* view, bool expected)
{
    // QML deliberately pauses animation while the test window is minimized.
    if (window->visibility() == QWindow::Minimized)
    {
        window->showNormal();
    }
    ASSERT_TRUE(QTest::qWaitForWindowExposed(window, 5000));
    QSignalSpy rendered(window, &QQuickWindow::frameSwapped);
    window->update();
    ASSERT_TRUE(rendered.wait(5000));

    const auto frame = [=] {
        const auto image = window->grabWindow();
        const auto area = view->mapRectToScene(view->boundingRect());
        const auto scale = image.devicePixelRatio();
        return image.copy(QRectF(area.topLeft() * scale, area.size() * scale).toAlignedRect());
    };
    const auto first = frame();
    ASSERT_FALSE(first.isNull());
    QTest::qWait(150);
    const auto second = frame();
    ASSERT_FALSE(second.isNull());
    EXPECT_EQ(first != second, expected) << "Window visibility " << window->visibility();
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

TEST(Viewer, Language)
{
    const QUrl mainQml(QStringLiteral("qrc:/qml/Main.qml"));
    {
        QQmlApplicationEngine engine;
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
        auto* history = findItem(window->contentItem(), "saveForceHistory");
        ASSERT_TRUE(range && cpRange && area && lift && vectors && refinement && history);
        EXPECT_EQ(history->property("text").toString(), "Force history · CSV");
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
        EXPECT_EQ(history->property("text").toString(), "История сил · CSV");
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

        // An existing failure must be retranslated without running the solver again.
        view->simulate(3, {}, 500, 300, 200, 12, 0, 0, 10);
        ASSERT_TRUE(QTest::qWaitFor([&] { return !view->running(); }, 5000));
        auto* failure = findItem(window->contentItem(), "flowError");
        ASSERT_NE(failure, nullptr);
        EXPECT_EQ(failure->property("text").toString(), "Select an STL file.");
        click(window, russian);
        EXPECT_EQ(failure->property("text").toString(), "Выберите STL-файл.");
        EXPECT_EQ(input->property("text").toString(), "12,5");
        click(window, english);
        EXPECT_EQ(failure->property("text").toString(), "Select an STL file.");

        const fixtures::StlFile file;
        const auto url = QUrl::fromLocalFile(QFileInfo(QString::fromStdString(file.path)).absoluteFilePath());
        auto* warning = findItem(window->contentItem(), "stlResolutionWarning");
        ASSERT_NE(warning, nullptr);
        fixtures::writeWedge(file);
        view->simulate(3, url, 1000, 0, 0, 0, 0, 0, 10);
        ASSERT_TRUE(QTest::qWaitFor([&] { return !view->running(); }, 5000));
        EXPECT_EQ(view->progress(), 100);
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
    reopened.load(mainQml);
    ASSERT_FALSE(reopened.rootObjects().isEmpty());
    EXPECT_EQ(reopened.rootObjects().front()->property("modelName").toString(), "Sphere");
}

TEST(Viewer, Window)
{
    QStringList warnings;
    QQmlApplicationEngine engine;
    QObject::connect(&engine, &QQmlEngine::warnings, &engine, [&](const QList<QQmlError>& errors) {
        for (const auto& error : errors)
        {
            warnings << error.toString();
        }
    });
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
    QTest::qWait(150);
    auto* refinement = findItem(window->contentItem(), "refinementToggle");
    ASSERT_TRUE(refinement);
    EXPECT_FALSE(refinement->property("checked").toBool());
    click(window, refinement);
    ASSERT_TRUE(refinement->property("checked").toBool());
    ASSERT_TRUE(view->running());
    ASSERT_TRUE(QTest::qWaitFor([&] { return !view->running(); }, 30000));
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
    QObject::connect(
        view, &FlowView::statusChanged, view, [view] { view->simulate(1, {}, 500, 300, 200, 0, 0, 0, 10); },
        Qt::SingleShotConnection);
    view->simulate(1, {}, 500, 300, 200, 30, 0, 0, 14);
    ASSERT_TRUE(QTest::qWaitFor([&] { return !view->running(); }, 5000));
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
    EXPECT_TRUE(warnings.empty()) << warnings.join("\n").toStdString();

    // Exercise destruction with an active job.
    view->simulate(0, {}, 500, 300, 200, 12, 0, 0, 20);
    QTest::qWait(45);
}

int main(int argc, char** argv)
{
    QQuickVTKItem::setGraphicsApi();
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
