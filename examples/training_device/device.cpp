// The device on this computer: what a firmware will be, before there is a board. MIT.
#include "Device.hpp"
#include <integration/qt/DeviceListener.hpp>
#include <integration/telemetry/v3/IdentityFile.hpp>
#include <QtCore/QCoreApplication>
#include <QtCore/QTimer>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace tcp = telemetry::integration::tcp;
namespace qt = telemetry::integration::qt;

// The thermostat's next firmware, for trying what a program says to one: the limit is in kelvin.
namespace next {
constexpr float zero = 273.15F;
float limit() noexcept
{
	return thermostat.limit + zero;
}
telemetry::WriteResult setLimit(float asked) noexcept
{
	const auto answer = Thermostat::accept(asked - zero);
	if (answer == telemetry::WriteResult::Applied)
		thermostat.limit = asked - zero;
	return answer;
}
constexpr telemetry::Model model{
    telemetry::group("room",
                     telemetry::field("Temperature", std::cref(thermostat.temperature)).unit("\u00b0C"),
                     telemetry::field<&limit, &setLimit>("Limit").unit("K").range(279, 303)),
    telemetry::group("system",
                     telemetry::field("Uptime", std::cref(thermostat.uptime)).unit("s"),
                     telemetry::command<&Thermostat::restart>("Restart", thermostat))};
} // namespace next

template<const auto& served>
int serve(int port, const char* firmware)
{
	// What it says of itself: a window shows the name when it connects.
	static resource::telemetry::v3::IdentityFile identity;
	(void)identity.set("T-0001", "Thermostat", "Training device", firmware);
	static tcp::DeviceServer<served, {.files = 1, .pushFields = 8}> server{
	    resource::file(telemetry::protocol::identity::path, identity)};
	qt::DeviceListener listener{server};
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

// training-device [port] [next]
int main(int argc, char** argv)
{
	QCoreApplication application(argc, argv);
	const int port = argc > 1 ? std::atoi(argv[1]) : 5577;
	return argc > 2 && std::strcmp(argv[2], "next") == 0 ? serve<next::model>(port, "2.0") : serve<model>(port, "1.0");
}
