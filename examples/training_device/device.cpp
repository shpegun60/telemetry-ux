// The device on this computer: what a firmware will be, before there is a board. MIT.
#include "Device.hpp"
#include <integration/qt/DeviceListener.hpp>
#include <integration/telemetry/v3/IdentityFile.hpp>
#include <resource/BytesFile.hpp>
#include <QtCore/QCoreApplication>
#include <QtCore/QTimer>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <span>
#include <string_view>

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
	// A file for people, as a firmware has it: bytes in memory here, in a flash or on a card there.
	static const std::string_view day = "time,event,value\n00:00:00,night,18.0\n07:00:00,day,21.5\n08:12:33,restart,\n09:41:07,limit,22.0\n"
	                                    "11:20:18,window open,19.4\n11:26:51,window closed,18.9\n13:12:44,limit refused,28.0\n22:00:00,night,18.0\n";
	static const resource::BytesFile events{std::as_bytes(std::span(day))};
	static tcp::DeviceServer<served, {.files = 3, .pushFields = 8}> server{
	    resource::file(telemetry::protocol::identity::path, identity),
	    resource::file("/logs/events.csv", events),
	    resource::file("/cfg/settings.csv", settings)};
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
