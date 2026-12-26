// A device's value read, watched and written by a program of the console: the typed
// reader with no QML and no window, over a device served here; and a log of what became of the
// connection and of the write. MIT.
#include <Telemetry/UX/ConnectionReading.hpp>
#include <Telemetry/UX/EventLog.hpp>
#include <Telemetry/UX/SessionProblems.hpp>
#include <Telemetry/UX/ValueReader.hpp>
#include <integration/qt/DeviceListener.hpp>
#include <integration/tcp/DeviceServer.hpp>
#include <telemetry/Telemetry.hpp>
#include <QtCore/QCoreApplication>
#include <QtCore/QElapsedTimer>
#include <QtCore/QThread>
#include <cstdio>
#include <functional>

namespace ux = telemetry::ux;
namespace {
struct Config {
	float gain = 1;
	std::uint8_t mode = 3;
};
Config config{};
float voltage = 230.5F;
constexpr telemetry::Model model{telemetry::group("m", telemetry::field("Voltage", voltage).unit("V"), telemetry::field("Config", config))};

bool await(const std::function<bool()>& done)
{
	QElapsedTimer deadline;
	deadline.start();
	while (!done() && deadline.elapsed() < 15000) {
		QCoreApplication::processEvents();
		QThread::msleep(1);
	}
	return done();
}

struct Shown final : ux::ValueClient {
	ux::ValueState state;
	int interval = 20;
	int wantedInterval() const override
	{
		return interval;
	}
	void take(const ux::ValueState& now) override
	{
		state = now;
	}
};
} // namespace

int main(int argc, char** argv)
{
	QCoreApplication application(argc, argv);
	telemetry::integration::tcp::DeviceServer<model, {.rxBytes = 4096, .txBytes = 8192}> server;
	telemetry::integration::qt::DeviceListener listener{server};
	if (!listener.listen())
		return 1;
	telemetry::integration::qt::ConnectionSession session;
	ux::ConnectionReading reading(session);
	ux::ValueReader reader(reading);
	reader.allow(true);
	ux::LogModel log;
	ux::ProblemsModel problems(&log);
	ux::SessionProblems adapter(&session, &problems);
	reader.tellWrites([&log](const ux::WriteNews& news) {
		ux::LogEvent event;
		event.result = news.outcome;
		event.path = news.path;
		event.values = QStringLiteral("= ") + news.value;
		event.text = news.words;
		event.key = QString::number(news.number);
		log.post(event);
	});
	Shown volts, gain, nothing;
	const auto voltagePath = QStringLiteral("m/Voltage"), gainPath = QStringLiteral("m/Config.gain"), nothingPath = QStringLiteral("m/Nothing");
	volts.state = reader.add(voltagePath, volts);
	gain.state = reader.add(gainPath, gain);
	nothing.state = reader.add(nothingPath, nothing);
	const auto say = [](const char* what, bool good) {
		std::printf("%s: %s\n", what, good ? "yes" : "no");
		return good;
	};
	bool good = session.connectTcpReference(QStringLiteral("127.0.0.1"), listener.port());
	good = good && say("read", await([&] { return volts.state.available && gain.state.available; }) &&
	                               volts.state.text == QStringLiteral("230.5") && volts.state.unit == QStringLiteral("V"));
	good = good && say("no such path", !nothing.state.available && nothing.state.problem == QStringLiteral("This device has no m/Nothing."));
	voltage = 231;
	good = good && say("read again", await([&] { return volts.state.text == QStringLiteral("231"); }));
	good = good && say("written", reader.write(gainPath, 2.5).isEmpty() &&
	                                  await([&] { return !gain.state.writing && gain.state.value == QVariant(2.5); }) &&
	                                  config.gain == 2.5F && config.mode == 3);
	session.disconnect();
	good = good && say("the device gone", await([&] { return !volts.state.available; }) && volts.state.text == QStringLiteral("231"));
	good = good && session.connectTcpReference(QStringLiteral("127.0.0.1"), listener.port());
	good = good && say("and back", await([&] { return volts.state.available && gain.state.available; }));
	good = good && say("in the log", await([&] { return log.count() == 1; }) && log.newest() == QStringLiteral("m/Config.gain = 2.5  written"));
	listener.close();
	good = good && say("its loss too", await([&] { return problems.errorCount() == 1; }) && log.count() == 2 && log.errorCount() == 1);
	reader.remove(voltagePath, volts);
	reader.remove(gainPath, gain);
	reader.remove(nothingPath, nothing);
	std::puts(good ? "reading works" : "reading does not work");
	return good ? 0 : 1;
}
