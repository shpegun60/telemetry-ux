// The device on this computer: what a firmware will be, before there is a board. MIT.
#include "Device.hpp"
#include <integration/qt/DeviceListener.hpp>
#include <integration/telemetry/v3/IdentityFile.hpp>
#include <QtCore/QCoreApplication>
#include <QtCore/QTimer>
#include <cstdio>
#include <cstdlib>

namespace tcp = telemetry::integration::tcp;
namespace qt = telemetry::integration::qt;

int main(int argc, char** argv)
{
	QCoreApplication application(argc, argv);
	// What it says of itself: a window shows the name when it connects.
	static resource::telemetry::v3::IdentityFile identity;
	(void)identity.set("T-0001", "Thermostat", "Training device", "1.0");
	static tcp::DeviceServer<model, {.files = 1, .pushFields = 8}> server{
	    resource::file(telemetry::protocol::identity::path, identity)};
	qt::DeviceListener listener{server};
	const int port = argc > 1 ? std::atoi(argv[1]) : 5577;
	if (!listener.listen(static_cast<quint16>(port))) {
		std::fprintf(stderr, "Port %d: %s\n", port, qPrintable(listener.errorString()));
		return 1;
	}
	std::printf("The thermostat answers on 127.0.0.1:%d\n", int(listener.port()));
	std::fflush(stdout);

	QTimer work;
	QObject::connect(&work, &QTimer::timeout, [] { thermostat.step(); });
	work.start(100);
	return QCoreApplication::exec();
}
