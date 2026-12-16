#include "FlowView.hpp"

#include <gtest/gtest.h>
#include <QFileInfo>
#include <QGuiApplication>
#include <QLocale>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>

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

void checkMotion(QQuickWindow* window, FlowView* view, bool expected)
{
    const auto frame = [=] {
        const auto image = window->grabWindow();
        const auto area = view->mapRectToScene(view->boundingRect());
        const auto scale = image.devicePixelRatio();
        return image.copy(QRectF(area.topLeft() * scale, area.size() * scale).toAlignedRect());
    };
    QTest::qWait(100); // Let the display change reach the render thread.
    const auto first = frame();
    ASSERT_FALSE(first.isNull());
    QTest::qWait(150);
    const auto second = frame();
    ASSERT_FALSE(second.isNull());
    EXPECT_EQ(first != second, expected) << "Window visibility " << window->visibility();
}
} // namespace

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
        auto* area = findItem(window->contentItem(), "referenceArea");
        auto* lift = findItem(window->contentItem(), "liftMetric");
        ASSERT_TRUE(range && cpRange && area && lift);
        EXPECT_EQ(lift->property("title").toString(), "Lift");
        ASSERT_TRUE(area->setProperty("text", "0,25"));
        ASSERT_TRUE(QMetaObject::invokeMethod(area, "editingFinished"));
        EXPECT_EQ(area->property("text").toString(), "0.25");
        EXPECT_TRUE(range->property("text").toString().startsWith("Static pressure"));
        EXPECT_TRUE(cpRange->property("text").toString().startsWith("Pressure coefficient"));
        click(window, russian);
        EXPECT_EQ(window->property("status").toString(), "Готово");
        EXPECT_EQ(lift->property("title").toString(), "Подъёмная сила");
        EXPECT_EQ(area->property("text").toString(), "0,25");
        EXPECT_DOUBLE_EQ(area->property("value").toDouble(), 0.25);
        EXPECT_TRUE(range->property("text").toString().startsWith("Статическое давление"));
        EXPECT_TRUE(cpRange->property("text").toString().startsWith("Коэффициент давления"));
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

    auto* box = findItem(window->contentItem(), "shape2");
    auto* run = findItem(window->contentItem(), "runButton");
    auto* lines = findItem(window->contentItem(), "linesToggle");
    auto* motion = findItem(window->contentItem(), "motionToggle");
    auto* spin = findItem(window->contentItem(), "spinToggle");
    auto* pressure = findItem(window->contentItem(), "pressureToggle");
    auto* cp = findItem(window->contentItem(), "cpToggle");
    auto* cpRange = findItem(window->contentItem(), "cpRange");
    auto* legend = findItem(window->contentItem(), "legendTitle");
    ASSERT_TRUE(box && run && lines && motion && spin && pressure && cp && cpRange && legend);
    ASSERT_TRUE(view->hasLines());
    checkMotion(window, view, true);
    click(window, motion);
    checkMotion(window, view, false);
    const auto result = view->result();
    EXPECT_NEAR(result.value("cpMin").toDouble(), result.value("pressureMin").toDouble() / 88.2, 1e-10);
    EXPECT_NEAR(result.value("cpMax").toDouble(), result.value("pressureMax").toDouble() / 88.2, 1e-10);
    click(window, pressure);
    EXPECT_TRUE(pressure->property("checked").toBool());
    EXPECT_FALSE(spin->property("checked").toBool());
    EXPECT_EQ(view->result(), result);
    saveScreenshot(window, "pressure");
    click(window, cp);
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
    checkMotion(window, view, true);
    click(window, spin);
    EXPECT_EQ(view->progress(), 100);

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
    EXPECT_NEAR(forces.value("liftToDrag").toDouble(), lift / drag, 1e-10);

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
    ASSERT_TRUE(referenceArea->setProperty("text", ""));
    ASSERT_TRUE(QMetaObject::invokeMethod(referenceArea, "editingFinished"));
    EXPECT_EQ(liftMetric->property("detail"), originalCl);
    ASSERT_TRUE(elevation->setProperty("value", 0));
    auto* slider = findItem(angle, "parameterSlider");
    ASSERT_NE(slider, nullptr);
    const auto target = slider->mapToScene({slider->width() * 0.74, slider->height() / 2});
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, target.toPoint());
    ASSERT_GT(angle->property("value").toDouble(), 80);
    ASSERT_TRUE(QTest::qWaitFor([&] { return view->progress() == 100; }, 30000));
    EXPECT_NEAR(view->result().value("area").toDouble(), 0.1, 1e-6);
    saveScreenshot(window, "angled");
    checkMotion(window, view, true);
    click(window, slider);
    const auto file = QUrl::fromLocalFile(QFileInfo("examples/Nozzle.stl").absoluteFilePath());
    ASSERT_TRUE(QMetaObject::invokeMethod(window, "openStl", Q_ARG(QVariant, QVariant(file))));
    ASSERT_TRUE(QTest::qWaitFor([&] { return !view->running(); }, 30000));
    EXPECT_TRUE(view->error().isEmpty()) << view->error().toStdString();
    EXPECT_GT(view->result().value("force").toDouble(), 0);
    auto* side = findItem(window->contentItem(), "camera1");
    ASSERT_NE(side, nullptr);
    click(window, side);
    saveScreenshot(window, "nozzle");
    checkMotion(window, view, true);
    click(window, lines);
    EXPECT_FALSE(lines->property("checked").toBool());
    EXPECT_FALSE(motion->isEnabled());
    EXPECT_FALSE(pressure->isEnabled());
    EXPECT_FALSE(cp->isEnabled());
    checkMotion(window, view, false);
    click(window, lines);
    checkMotion(window, view, true);

    // A replacement calculation can finish before events from the old job are delivered.
    click(window, cp);
    view->simulate(1, {}, 500, 300, 200, 30, 0, 0, 14);
    view->simulate(1, {}, 500, 300, 200, 0, 0, 0, 10);
    ASSERT_TRUE(QTest::qWaitFor([&] { return !view->running(); }, 5000));
    EXPECT_EQ(view->result().value("force").toDouble(), 0);
    EXPECT_EQ(view->result().value("lift").toDouble(), 0);
    EXPECT_EQ(view->result().value("sideForce").toDouble(), 0);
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
    EXPECT_EQ(view->progress(), 100);
    EXPECT_FALSE(view->hasLines());
    checkMotion(window, view, false);
    view->simulate(3, {}, 500, 300, 200, 0, 0, 0, 10);
    ASSERT_TRUE(QTest::qWaitFor([&] { return !view->running(); }, 5000));
    EXPECT_FALSE(view->error().isEmpty());
    EXPECT_TRUE(view->result().isEmpty());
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
