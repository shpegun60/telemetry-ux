// The template of tools/create_project.py as a newcomer meets it: the training
// device runs as the program it is, and the window, its files unchanged, is worked
// by hand - connected in its bar, a value, a write, the C++ class, a device that has
// not all the names, one that is taken by another program, one stopped and started
// again. And the device alone: what it takes and refuses, whoever asks. MIT.
#include "Device.hpp"
#include <Telemetry/Program.hpp>
#include <Telemetry/TelemetryCall.hpp>
#include <Telemetry/TelemetryField.hpp>
#include <Telemetry/TelemetryTraces.hpp>
#include <integration/qt/DeviceListener.hpp>
#include <QtCore/QElapsedTimer>
#include <QtCore/QProcess>
#include <QtCore/QRegularExpression>
#include <QtCore/QSettings>
#include <QtCore/QTemporaryDir>
#include <QtGui/QGuiApplication>
#include <QtQml/QQmlApplicationEngine>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtTest/QTest>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <limits>
#include <memory>

namespace ux = telemetry::ux;
namespace qt = telemetry::integration::qt;
namespace tcp = telemetry::integration::tcp;

namespace {
unsigned checks = 0, warnings = 0;
// What the library says of a name in C++ that this device does not have.
QStringList unnamed;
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
	if (text.startsWith(QStringLiteral("Telemetry: No endpoint at path")))
		unnamed << text;
	else if (type != QtDebugMsg && type != QtInfoMsg)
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
	CHECK(Thermostat::accept(21) == Result::Applied && Thermostat::accept(5) == Result::Applied && Thermostat::accept(30) == Result::Applied);
	CHECK(Thermostat::accept(30.5F) == Result::InvalidValue && Thermostat::accept(4) == Result::InvalidValue);
	CHECK(Thermostat::accept(std::numeric_limits<float>::quiet_NaN()) == Result::InvalidValue);
	Thermostat own;
	for (int step = 0; step < 600; ++step)
		own.step();
	// A minute: seconds, and the room on its way to the limit.
	CHECK(own.uptime > 59 && own.uptime < 61 && own.temperature > 20 && own.temperature <= own.limit + 0.1F);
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

// The window's item for which a test holds, through what is seen.
QQuickItem* seen(QQuickItem* root, const std::function<bool(QQuickItem*)>& is)
{
	if (!root->isVisible())
		return nullptr;
	if (is(root))
		return root;
	for (auto* child : root->childItems())
		if (auto* found = seen(child, is))
			return found;
	return nullptr;
}

struct Window {
	std::unique_ptr<QQmlApplicationEngine> engine = std::make_unique<QQmlApplicationEngine>();
	QQuickWindow* shown = nullptr;
	ux::TelemetrySession* session = nullptr;

	Window()
	{
		CHECK(ux::showWindow(*engine, QStringLiteral("Thermostat"), QStringLiteral("Main")));
		shown = qobject_cast<QQuickWindow*>(engine->rootObjects().first());
		session = engine->singletonInstance<ux::TelemetrySession*>("Thermostat", "Device");
		CHECK(shown && session);
	}
	QQuickItem* item(const char* name) const
	{
		return seen(shown->contentItem(), [name](QQuickItem* each) { return each->objectName() == QLatin1String(name); });
	}
	// A Button's or a Label's, by what stands on it.
	QQuickItem* saying(const QString& text) const
	{
		return seen(shown->contentItem(), [&text](QQuickItem* each) { return each->property("text").toString() == text; });
	}
	template<class Element>
	Element& at(const char* path) const
	{
		const auto all = shown->findChildren<Element*>();
		for (auto* each : all)
			if (each->path() == QLatin1String(path))
				return *each;
		CHECK(!"an element of that path");
		std::abort();
	}
	void press(QQuickItem* button) const
	{
		CHECK(button && button->isEnabled());
		button->forceActiveFocus(Qt::TabFocusReason);
		QTest::keyClick(shown, Qt::Key_Space);
	}
	// The address and the port in the bar, then Enter: as a person begins.
	void connect(int port) const
	{
		auto* field = item("connectionPort");
		CHECK(field && field->isEnabled());
		field->forceActiveFocus(Qt::TabFocusReason);
		QTest::keySequence(shown, QKeySequence::SelectAll);
		for (const auto letter : QString::number(port))
			QTest::keyClick(shown, letter.toLatin1());
		QTest::keyClick(shown, Qt::Key_Return);
	}
};

void window(const QString& path)
{
	const auto shots = qEnvironmentVariable("TELEMETRY_SHOTS");
	QProcess program;
	beside = &program;
	const int port = start(program, path, 0);
	auto open = std::make_unique<Window>();
	auto& session = *open->session;
	auto& temperature = open->at<ux::TelemetryField>("room/Temperature");
	auto& limit = open->at<ux::TelemetryField>("room/Limit");
	auto* slider = seen(open->shown->contentItem(), [](QQuickItem* each) { return each->property("from").isValid() && each->property("stepSize").isValid(); });
	CHECK(slider && !slider->isEnabled() && !session.connected() && !session.trying());
	if (!shots.isEmpty())
		CHECK(open->shown->grabWindow().save(shots + QStringLiteral("/starter-0.png")));
	open->connect(port);
	CHECK(await([&] { return temperature.available() && limit.available() && limit.writable(); }) && session.missing().isEmpty());
	CHECK(await([&] { return open->saying(QStringLiteral("Connected to Thermostat")) != nullptr; }));
	CHECK(open->shown->title() == QStringLiteral("Thermostat"));
	CHECK(await([&] { return open->saying(temperature.text() + QStringLiteral(" \u00b0C")) != nullptr; }));
	CHECK(await([&] { return open->saying(QStringLiteral("below the limit")) != nullptr; }));
	// The room warms up: the device works by itself.
	const auto before = temperature.value().toDouble();
	CHECK(await([&] { return temperature.value().toDouble() > before; }));

	// The slider has the device's range, and what it is moved to is taken.
	CHECK(slider->property("from").toDouble() == 5 && slider->property("to").toDouble() == 30 && slider->isEnabled());
	CHECK(slider->property("value").toDouble() == 21.5 && limit.text() == QStringLiteral("21.5"));
	slider->forceActiveFocus(Qt::TabFocusReason);
	QTest::keyClick(open->shown, Qt::Key_Right);
	QTest::keyClick(open->shown, Qt::Key_Right);
	const auto moved = slider->property("value").toDouble();
	CHECK(moved > 21.5 && await([&] { return !limit.writing() && qAbs(limit.value().toDouble() - moved) < 0.001; }) && limit.writeOutcomeText().isEmpty());

	// The class in C++: reads the limit, adds half a degree, writes it, says so.
	open->press(open->saying(QStringLiteral("Warmer")));
	CHECK(await([&] { return open->saying(QStringLiteral("done")) != nullptr; }));
	CHECK(await([&] { return qAbs(limit.value().toDouble() - moved - 0.5) < 0.001; }));
	// Up to the end of the range: the device says no, and so does the window.
	CHECK(limit.write(30) && await([&] { return !limit.writing() && limit.value().toDouble() == 30; }));
	open->press(open->saying(QStringLiteral("Warmer")));
	CHECK(await([&] { return open->saying(QStringLiteral("done")) == nullptr; }) && limit.value().toDouble() == 30);
	auto* said = seen(open->shown->contentItem(), [](QQuickItem* each) { return each->property("text").toString().contains(QStringLiteral("device")) && each->objectName().isEmpty(); });
	CHECK(said);
	std::fprintf(stderr, "past the range: %s\n", qPrintable(said->property("text").toString()));

	// The Command, and the plot with both values.
	open->press(open->saying(QStringLiteral("Restart")));
	CHECK(await([&] { return open->at<ux::TelemetryCommand>("system/Restart").outcome() == ux::Outcome::Done; }));
	auto* plot = open->item("telemetryPlot");
	CHECK(plot && plot->width() > 500 && plot->height() > 200);
	auto& traces = *plot->property("traces").value<ux::WatchTraces*>();
	CHECK(await([&] { return traces.count(QStringLiteral("room/Temperature")) > 5 && traces.count(QStringLiteral("room/Limit")) > 5; }));
	QTest::qWait(300);
	if (!shots.isEmpty())
		CHECK(open->shown->grabWindow().save(shots + QStringLiteral("/starter-1.png")));

	// A small window: nothing goes past its edge.
	open->shown->resize(480, 420);
	QTest::qWait(300);
	const auto corner = plot->mapToItem(open->shown->contentItem(), QPointF(plot->width(), plot->height()));
	CHECK(corner.x() <= 480.5 && corner.y() <= 420.5 && plot->height() > 100);
	open->shown->resize(900, 600);

	// The device stopped and started again: said meanwhile, then everything goes on by itself.
	program.kill();
	CHECK(program.waitForFinished(10000) && await([&] { return !session.connected() && !limit.writable(); }) && !slider->isEnabled());
	CHECK(await([&] { return open->item("connectionProblem") != nullptr; }, 30000) && open->saying(QStringLiteral("Trying again\u2026")));
	CHECK(start(program, path, port) == port);
	CHECK(await([&] { return temperature.available() && limit.text() == QStringLiteral("21.5"); }, 30000) && !open->item("connectionProblem"));

	// Another program has the device: said in words, over and over the same.
	{
		Window second;
		// It remembers the port of the first: the last choice of this program.
		CHECK(second.session->port() == port);
		second.connect(port);
		CHECK(await([&] { return second.item("connectionProblem") != nullptr; }, 30000));
		const auto why = second.item("connectionProblem")->property("text").toString();
		std::fprintf(stderr, "taken: %s\n", qPrintable(why));
		CHECK(why.startsWith(QStringLiteral("Another program is using this device")));
		if (!shots.isEmpty())
			CHECK(second.shown->grabWindow().save(shots + QStringLiteral("/starter-taken.png")));
		second.session->close();
		CHECK(await([&] { return !second.session->trying(); }));
	}
	CHECK(session.connected());
	session.close();
	CHECK(await([&] { return !session.connected(); }));
	program.kill();
	CHECK(program.waitForFinished(10000));
	beside = nullptr;

	// Another firmware, without the limit: connected, and what it has not stands beside it.
	static float reading = 19;
	static constexpr telemetry::Model other{telemetry::group("room", telemetry::field("Temperature", std::cref(reading)))};
	static tcp::DeviceServer<other, {.pushFields = 4}> server;
	qt::DeviceListener listener{server};
	CHECK(listener.listen(0));
	open->connect(listener.port());
	CHECK(await([&] { return session.connected() && open->item("connectionMissing"); }));
	CHECK(open->item("connectionMissing")->property("text") == QStringLiteral("This device has no room/Limit and system/Restart"));
	CHECK(!slider->isEnabled() && !open->saying(QStringLiteral("Restart"))->isEnabled());
	open->press(open->saying(QStringLiteral("Warmer")));
	CHECK(await([&] { return open->saying(QStringLiteral("No endpoint at path \"room/Limit\"")) != nullptr; }));
	// The C++ class's mistake is in the log too, once.
	CHECK(unnamed == QStringList(QStringLiteral("Telemetry: No endpoint at path \"room/Limit\"")));
	if (!shots.isEmpty()) {
		QTest::qWait(300);
		CHECK(open->shown->grabWindow().save(shots + QStringLiteral("/starter-other.png")));
	}
	session.close();
	CHECK(await([&] { return !session.connected(); }));
}
} // namespace

int main(int argc, char** argv)
{
	qInstallMessageHandler(messages);
	QGuiApplication application(argc, argv);
	// Its settings are a file of its own, never this computer's.
	QTemporaryDir folder;
	QSettings::setDefaultFormat(QSettings::IniFormat);
	QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, folder.path());
	QGuiApplication::setOrganizationName(QStringLiteral("Own"));
	QGuiApplication::setApplicationName(QStringLiteral("Thermostat"));
	ux::useTelemetryStyle();
	CHECK(application.arguments().size() == 2);
	device();
	window(application.arguments().at(1));
	std::printf("Qt device checks=%u warnings=%u\n", checks, warnings);
	return warnings == 0 ? 0 : 1;
}
