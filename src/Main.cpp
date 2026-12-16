#include "FlowView.hpp"

#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickStyle>

int main(int argc, char* argv[])
{
    QQuickVTKItem::setGraphicsApi();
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
