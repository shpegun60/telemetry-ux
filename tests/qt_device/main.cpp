// The starter (S1-D) as a newcomer meets it: the device's own program runs
// beside this one, and its window, unchanged, is worked by hand - the reading,
// the slider, the panels, the device stopped and started again. And the device
// alone: what it takes and refuses, whoever asks. MIT.
#include "Device.hpp"
#include <Telemetry/TelemetryCall.hpp>
#include <Telemetry/TelemetryField.hpp>
#include <Telemetry/TelemetryTraces.hpp>
#include <QtCore/QElapsedTimer>
#include <QtCore/QProcess>
#include <QtCore/QRegularExpression>
#include <QtGui/QGuiApplication>
#include <QtQml/QQmlApplicationEngine>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtQuickControls2/QQuickStyle>
#include <QtTest/QTest>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <limits>

namespace ux = telemetry::ux;

namespace {
unsigned checks = 0, warnings = 0;
// The device's program: it goes with this one, however this one ends.
QProcess* beside = nullptr;

void check(bool ok, int line, const char* what)
{
	++checks;
	if (!ok) {
		std::fprintf(stderr, "Qt device check %u failed at line %d: %s\n", checks, line, what);
		if (beside) {
			beside->kill();
			beside->waitForFinished(5000);
		}
		std::exit(1);
	}
}
#define CHECK(...) check(bool(__VA_ARGS__), __LINE__, #__VA_ARGS__)

void messages(QtMsgType type, const QMessageLogContext&, const QString& text)
{
	if (type != QtDebugMsg && type != QtInfoMsg)
		++warnings;
	std::fprintf(stderr, "Qt: %s\n", qPrintable(text));
}

bool await(const std::function<bool()>& done, int milliseconds = 10000)
{
	QElapsedTimer deadline;
	deadline.start();
	while (!done() && deadline.elapsed() < milliseconds)
		QTest::qWait(5);
	return done();
}

// The device's own rules hold for every program that writes to it.
void device()
{
	using Result = telemetry::WriteResult;
	CHECK(Thermostat::accept({21, Mode::Off}) == Result::Applied && Thermostat::accept({5, Mode::Cooling}) == Result::Applied);
	CHECK(Thermostat::accept({30.5F, Mode::Off}) == Result::InvalidValue && Thermostat::accept({4, Mode::Off}) == Result::InvalidValue);
	CHECK(Thermostat::accept({std::numeric_limits<float>::quiet_NaN(), Mode::Off}) == Result::InvalidValue);
	CHECK(Thermostat::accept({21, static_cast<Mode>(7)}) == Result::InvalidValue);
	Thermostat own;
	for (int step = 0; step < 600; ++step)
		own.step();
	// A minute: seconds, and the room on its way to the target.
	CHECK(own.uptime > 59 && own.uptime < 61 && own.temperature > 20 && own.temperature <= own.settings.target + 0.1F);
	CHECK(own.restart() == telemetry::CommandResult::Executed && own.uptime == 0);
}

// The device's program; the port it says it answers on.
int start(QProcess& program, const QString& path, int port)
{
	program.start(path, {QString::number(port)});
	CHECK(program.waitForStarted(10000) && program.waitForReadyRead(10000));
	const QRegularExpression says(QStringLiteral("answers on 127\\.0\\.0\\.1:(\\d+)"));
	const auto match = says.match(QString::fromUtf8(program.readAllStandardOutput()));
	CHECK(match.hasMatch());
	return match.captured(1).toInt();
}

QQuickItem* named(QQuickItem* root, const QString& name)
{
	if (!root || root->objectName() == name)
		return root;
	for (auto* child : root->childItems())
		if (auto* found = named(child, name))
			return found;
	return nullptr;
}

void window(const QString& path)
{
	QProcess program;
	beside = &program;
	const int port = start(program, path, 0);
	QQmlApplicationEngine engine;
	engine.setInitialProperties({{QStringLiteral("port"), port}});
	engine.loadFromModule("Thermostat", "Main");
	CHECK(engine.rootObjects().size() == 1);
	auto* shown = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
	CHECK(shown);
	auto& session = *shown->findChild<ux::TelemetrySession*>(QStringLiteral("session"));
	auto& temperature = *shown->findChild<ux::TelemetryField*>(QStringLiteral("temperature"));
	auto& target = *shown->findChild<ux::TelemetryField*>(QStringLiteral("target"));
	auto* reading = named(shown->contentItem(), QStringLiteral("reading"));
	auto* slider = named(shown->contentItem(), QStringLiteral("slider"));
	CHECK(reading && slider);
	CHECK(await([&] { return temperature.available() && target.available() && target.writable(); }));
	const QRegularExpression degrees(QStringLiteral("^\\d\\d\\.\\d \u00b0C$"));
	CHECK(degrees.match(reading->property("text").toString()).hasMatch());
	// The room warms up: the device works by itself.
	const auto before = temperature.value().toDouble();
	CHECK(await([&] { return temperature.value().toDouble() > before; }));

	// The slider has the device's range, and what it is moved to is taken.
	CHECK(slider->property("from").toDouble() == 5 && slider->property("to").toDouble() == 30 && slider->isEnabled());
	CHECK(slider->property("value").toDouble() == 21.5 && target.text() == QStringLiteral("21.5"));
	slider->forceActiveFocus(Qt::TabFocusReason);
	QTest::keyClick(shown, Qt::Key_Right);
	QTest::keyClick(shown, Qt::Key_Right);
	CHECK(await([&] { return target.text() == QStringLiteral("22.5") && !target.writing(); }) && target.writeOutcomeText().isEmpty());
	CHECK(slider->property("value").toDouble() == 22.5);

	// Its button restarts the device: the uptime begins again.
	auto& uptime = *shown->findChild<ux::TelemetryField*>(QStringLiteral("uptime"));
	auto& restart = *shown->findChild<ux::TelemetryCommand*>(QStringLiteral("restart"));
	auto* button = named(shown->contentItem(), QStringLiteral("restartButton"));
	CHECK(button && await([&] { return button->isEnabled() && uptime.value().toDouble() > 1.5; }));
	button->forceActiveFocus(Qt::TabFocusReason);
	QTest::keyClick(shown, Qt::Key_Space);
	CHECK(await([&] { return restart.outcome() == ux::Outcome::Done; }) && restart.outcomeText().isEmpty());
	CHECK(await([&] { return uptime.value().toDouble() < 1.5; }));

	// The ready panels beside it: the Watchlist filled, the tree with the device's groups.
	CHECK(session.provider()->watchPaths() == QStringList({QStringLiteral("room/Temperature"), QStringLiteral("room/Settings.target"),
	                                                       QStringLiteral("room/Settings.mode")}));
	for (const auto* panel : {"tree", "watchlist", "plot"}) {
		auto* item = named(shown->contentItem(), QLatin1String(panel));
		CHECK(item && item->isVisible() && item->width() > 150 && item->height() > 150);
	}
	// The plot draws both by itself, the Watchlist stopped.
	auto& traces = *named(shown->contentItem(), QStringLiteral("plot"))->property("traces").value<ux::WatchTraces*>();
	CHECK(!session.provider()->watchActive() && await([&] { return traces.count(QStringLiteral("room/Temperature")) > 5; }));
	CHECK(traces.latest(QStringLiteral("room/Settings.target")) == QVariant(22.5));
	session.provider()->startWatch();
	QTest::qWait(300);
	if (const auto shots = qEnvironmentVariable("TELEMETRY_SHOTS"); !shots.isEmpty())
		shown->grabWindow().save(shots + QStringLiteral("/qt-device.png"));

	// A small window: the plot and the Watchlist shrink, and are not cut off at its edge;
	// the Watchlist shows its four rows (three Fields and the "Add a path" row beneath).
	const auto inside = [&](QQuickItem* item) {
		const auto corner = item->mapToItem(shown->contentItem(), QPointF(item->width(), item->height()));
		return corner.x() <= shown->width() + 0.5 && corner.y() <= shown->height() + 0.5;
	};
	shown->resize(760, 480);
	QTest::qWait(300);
	if (const auto shots = qEnvironmentVariable("TELEMETRY_SHOTS"); !shots.isEmpty())
		shown->grabWindow().save(shots + QStringLiteral("/qt-device-760x480.png"));
	auto* watchlist = named(shown->contentItem(), QStringLiteral("watchlist"));
	auto* plot = named(shown->contentItem(), QStringLiteral("plot"));
	CHECK(watchlist && plot && inside(watchlist) && inside(plot) && plot->width() > 100);
	auto* rows = watchlist->findChild<QQuickItem*>(QStringLiteral("watchlistView"));
	CHECK(rows && rows->property("contentHeight").toDouble() <= rows->height() + 0.5);
	shown->resize(1000, 620);
	QTest::qWait(200);

	// The device stopped and started again: said, then everything goes on.
	program.kill();
	CHECK(program.waitForFinished(10000) && await([&] { return !session.connected() && !temperature.available(); }));
	CHECK(reading->property("text").toString() == QStringLiteral("\u2013") && !slider->isEnabled());
	CHECK(start(program, path, port) == port);
	CHECK(await([&] { return !session.connecting(); }) && session.open());
	CHECK(await([&] { return temperature.available() && target.text() == QStringLiteral("21.5"); }));
	program.kill();
	CHECK(program.waitForFinished(10000));
	beside = nullptr;
}
} // namespace

int main(int argc, char** argv)
{
	qInstallMessageHandler(messages);
	QGuiApplication application(argc, argv);
	QQuickStyle::setStyle(QStringLiteral("TelemetryDark"));
	QQuickStyle::setFallbackStyle(QStringLiteral("Basic"));
	CHECK(application.arguments().size() == 2);
	device();
	window(application.arguments().at(1));
	std::printf("Qt device checks=%u warnings=%u\n", checks, warnings);
	return warnings == 0 ? 0 : 1;
}
