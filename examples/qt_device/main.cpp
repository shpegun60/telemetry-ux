// Shows the window; one with a mistake in it shows the mistake.
#include <QtGui/QGuiApplication>
#include <Telemetry/Program.hpp>

int main(int argc, char** argv)
{
	QGuiApplication application(argc, argv);
	QGuiApplication::setOrganizationName("Own");
	QGuiApplication::setApplicationName("Thermostat");
	telemetry::ux::useTelemetryStyle();
	QQmlApplicationEngine engine;
	return telemetry::ux::showWindow(engine, "Thermostat", "Main") ? application.exec() : 1;
}
