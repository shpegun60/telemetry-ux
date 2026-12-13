// Starts Main.qml; the connection and the widgets are its own. MIT.
#include <QtGui/QGuiApplication>
#include <QtQml/QQmlApplicationEngine>
#include <QtQuickControls2/QQuickStyle>
#include <cstdlib>

int main(int argc, char** argv)
{
	QGuiApplication application(argc, argv);
	QQuickStyle::setStyle("TelemetryDark");
	QQuickStyle::setFallbackStyle("Basic");
	QQmlApplicationEngine engine;
	engine.setInitialProperties({{"port", argc > 1 ? std::atoi(argv[1]) : 5577}});
	engine.loadFromModule("Thermostat", "Main");
	return engine.rootObjects().isEmpty() ? 1 : application.exec();
}
