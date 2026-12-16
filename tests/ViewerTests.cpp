#include "FlowView.hpp"

#include <gtest/gtest.h>
#include <QFileInfo>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QQuickWindow>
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
    EXPECT_EQ(first != second, expected);
}
} // namespace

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
    ASSERT_FALSE(engine.rootObjects().isEmpty());
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
    ASSERT_NE(window, nullptr);
    ASSERT_TRUE(QTest::qWaitForWindowExposed(window, 10000));
    auto* view = window->findChild<FlowView*>("flowView");
    ASSERT_NE(view, nullptr);
    ASSERT_TRUE(QTest::qWaitFor([&] { return !view->running(); }, 30000)) << view->progress();
    EXPECT_TRUE(view->error().isEmpty()) << view->error().toStdString();
    EXPECT_GT(view->result().value("force").toDouble(), 0);
    saveScreenshot(window, "sphere");

    auto* box = findItem(window->contentItem(), "shape2");
    auto* run = findItem(window->contentItem(), "runButton");
    auto* lines = findItem(window->contentItem(), "linesToggle");
    auto* motion = findItem(window->contentItem(), "motionToggle");
    auto* spin = findItem(window->contentItem(), "spinToggle");
    ASSERT_TRUE(box && run && lines && motion && spin);
    ASSERT_TRUE(view->hasLines());
    checkMotion(window, view, true);
    click(window, motion);
    checkMotion(window, view, false);
    click(window, spin);
    click(window, motion);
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
    window->resize(1024, 700);
    saveScreenshot(window, "box");
    auto* angle = findItem(window->contentItem(), "azimuth");
    ASSERT_NE(angle, nullptr);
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
    checkMotion(window, view, false);
    click(window, lines);
    checkMotion(window, view, true);

    // A replacement calculation can finish before events from the old job are delivered.
    view->simulate(1, {}, 500, 300, 200, 30, 0, 0, 14);
    view->simulate(1, {}, 500, 300, 200, 0, 0, 0, 10);
    ASSERT_TRUE(QTest::qWaitFor([&] { return !view->running(); }, 5000));
    EXPECT_EQ(view->result().value("force").toDouble(), 0);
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
    QQuickStyle::setStyle("Basic");
    qmlRegisterType<FlowView>("AeroLab", 1, 0, "FlowView");
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
