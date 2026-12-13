// Starts the window; the connection and every panel are Main.qml's. MIT.
#include <QtCore/QCommandLineParser>
#include <QtGui/QGuiApplication>
#include <QtQml/QQmlApplicationEngine>
#include <QtQuickControls2/QQuickStyle>

int main(int argc, char** argv)
{
	QGuiApplication application(argc, argv);
	QCommandLineParser arguments;
	arguments.setApplicationDescription(QStringLiteral("A device's panels, the connection made in QML"));
	arguments.addHelpOption();
	arguments.addOption({QStringLiteral("port"), QStringLiteral("The device's TCP port"), QStringLiteral("port"),
	                     QStringLiteral("5577")});
	arguments.process(application);
	// The panels' own style, which TelemetryUX::qml brings.
	QQuickStyle::setStyle(QStringLiteral("TelemetryDark"));
	QQuickStyle::setFallbackStyle(QStringLiteral("Basic"));
	QQmlApplicationEngine engine;
	engine.setInitialProperties({{QStringLiteral("port"), arguments.value(QStringLiteral("port")).toInt()}});
	engine.loadFromModule("QmlSession", "Main");
	return engine.rootObjects().isEmpty() ? 1 : application.exec();
}
