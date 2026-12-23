#include "FlowView.hpp"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlEngine>
#include <QQuickStyle>
#include <QUrl>

#ifdef Q_OS_WIN
extern "C"
{
    __declspec(dllexport) int NvOptimusEnablement = 1;
    __declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}
#endif

int main(int argc, char* argv[])
{
    FlowView::configureGraphics();
    QGuiApplication app(argc, argv);
    QCoreApplication::setOrganizationName("AeroLab");
    QCoreApplication::setApplicationName("AeroLab");
    QQuickStyle::setStyle("Basic");
    qmlRegisterType<FlowView>("AeroLab", 1, 0, "FlowView");

    QQmlApplicationEngine engine;
    engine.load(QUrl(QStringLiteral("qrc:/qml/Main.qml")));
    if (engine.rootObjects().isEmpty())
    {
        return 1;
    }
    return app.exec();
}
