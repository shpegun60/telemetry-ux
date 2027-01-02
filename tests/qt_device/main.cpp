// The template of tools/create_project.py as a newcomer meets it: the training
// device runs as the program it is, and the window, its files unchanged, is worked
// by hand - connected in its bar, a value, a write, the C++ class, a device that has
// not all the names, one that is taken by another program, one stopped and started
// again; everything pressed on a device that counts what it is asked to change. And the
// device alone: what it takes and refuses, whoever asks. Built with STARTER_ONLY_SHOWS
// the window has no `allowChanges: true`, and nothing pressed may reach the device. MIT.
#include "Device.hpp"
#include "Heating.hpp"
#include <Telemetry/Program.hpp>
#include <Telemetry/TelemetryCall.hpp>
#include <Telemetry/TelemetryField.hpp>
#include <Telemetry/TelemetryFiles.hpp>
#include <Telemetry/TelemetryTraces.hpp>
#include <Telemetry/UX/DeviceBytes.hpp>
#include <integration/qt/DeviceListener.hpp>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFile>
#include <QtCore/QProcess>
#include <QtCore/QRegularExpression>
#include <QtCore/QSettings>
#include <QtCore/QTemporaryDir>
#include <QtGui/QGuiApplication>
#include <QtGui/QStyleHints>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlContext>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtTest/QTest>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <string_view>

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

// A device that counts what it is asked to change, and may say no.
namespace counted {
float reading = 19, limit = 21.5F;
int writes = 0, calls = 0;
bool refuses = false;
float get() noexcept { return limit; }
telemetry::WriteResult set(float value) noexcept
{
	++writes;
	if (refuses)
		return telemetry::WriteResult::InvalidValue;
	limit = value;
	return telemetry::WriteResult::Applied;
}
telemetry::CommandResult restart() noexcept
{
	++calls;
	return refuses ? telemetry::CommandResult::Unavailable : telemetry::CommandResult::Executed;
}
constexpr telemetry::Model model{telemetry::group("room", telemetry::field("Temperature", std::cref(reading)),
                                                  telemetry::field<&get, &set>("Limit").range(5, 30)),
                                 telemetry::group("system", telemetry::command<&restart>("Restart"))};
} // namespace counted

#ifndef STARTER_ONLY_SHOWS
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

	// Its settings as a file: whole, and of what it takes, or not at all.
	SettingsFile file;
	const auto text = [&] {
		std::array<std::byte, 64> out{};
		const auto read = file.read(0, out);
		return read.status == resource::Status::Ok && read.eof ? std::string(reinterpret_cast<const char*>(out.data()), read.written) : std::string();
	};
	const auto writes = [&](std::string_view words, std::size_t piece) {
		resource::Cursor at = 0;
		for (;;) {
			const auto part = words.substr(std::size_t(at), piece);
			const bool last = at + part.size() == words.size();
			const auto took = file.write(at, std::as_bytes(std::span(part)), last);
			if (took.status != resource::Status::Ok || last)
				return took.status == resource::Status::Ok && took.complete && took.consumed == part.size();
			at = took.next;
		}
	};
	CHECK(text() == "name,value\nlimit,21.50\nnight,18.00\n" && file.size() == text().size());
	CHECK(writes("name,value\nlimit,05.00\nnight,17.50\n", 64) && thermostat.limit == 5 && thermostat.night == 17.5F && text() == "name,value\nlimit,05.00\nnight,17.50\n");
	CHECK(writes("name,value\nlimit,23.00\nnight,18.00\n", 7) && thermostat.limit == 23 && thermostat.night == 18);
	const auto before = text();
	// Cut in the middle, and begun anew after that.
	const std::string_view other = "name,value\nlimit,24.00\nnight,19.00\n";
	CHECK(file.write(0, std::as_bytes(std::span(other.substr(0, 25))), false).status == resource::Status::Ok && text() == before);
	for (const char* wrong : {"name,value\nlimit,31.00\nnight,18.00\n", "name,value\nlimit,21.50\nnight,04.90\n", "name,value\nlimit, 9.50\nnight,18.00\n", "name,value\nlimit,2x.00\nnight,18.00\n",
	                          "name,value\nlimit,21,50\nnight,18.00\n", "name,value\nlimut,21.50\nnight,18.00\n", "name,value\nlimit,21.50\n", "", "name,value\nlimit,21.50\nnight,18.00\n\n"})
		CHECK(!writes(wrong, 64) && text() == before);
	CHECK(writes(other, 1) && thermostat.limit == 24 && thermostat.night == 19);
	// A piece counts only where the one before it ended: of two writings nothing is put together, whoever begins anew.
	const auto piece = [&](std::string_view words, std::size_t from, std::size_t to) {
		return file.write(resource::Cursor(from), std::as_bytes(std::span(words.substr(from, to - from))), to == words.size()).status;
	};
	const std::string_view third = "name,value\nlimit,26.00\nnight,16.00\n";
	using resource::Status;
	CHECK(piece(other, 0, 20) == Status::Ok && piece(third, 0, 12) == Status::Ok && piece(other, 20, other.size()) == Status::InvalidCursor && piece(third, 12, 24) == Status::Ok &&
	      piece(third, 30, third.size()) == Status::InvalidCursor && thermostat.limit == 24);
	CHECK(piece(third, 24, third.size()) == Status::Ok && thermostat.limit == 26 && thermostat.night == 16);
	// And after the last one the next begins at the beginning, whether it was taken or not.
	CHECK(piece(third, 24, third.size()) == Status::InvalidCursor && !writes("name,value\nlimit,31.00\nnight,18.00\n", 64) && piece(third, 24, third.size()) == Status::InvalidCursor);
	// What is only read and written back changes nothing, however many digits the value has; and beside it what was changed is.
	thermostat.limit = 21.537F;
	thermostat.night = 17.004F;
	CHECK(text() == "name,value\nlimit,21.54\nnight,17.00\n" && writes(text(), 64) && thermostat.limit == 21.537F && thermostat.night == 17.004F);
	CHECK(writes("name,value\nlimit,21.54\nnight,17.01\n", 64) && thermostat.limit == 21.537F && thermostat.night == 17.01F);
	thermostat = {};
}

#endif

// The device's program; the port it says it answers on.
[[maybe_unused]] int start(QProcess& program, const QString& path, int port)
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
	// A Button's or a Label's of the window itself, by what stands on it; the log says the same elsewhere.
	QQuickItem* saying(const QString& text) const
	{
		return seen(shown->contentItem(), [&text](QQuickItem* each) {
			for (auto* at = each; at; at = at->parentItem())
				if (at->objectName() == QStringLiteral("logPanel"))
					return false;
			return each->property("text").toString() == text;
		});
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

// Every control of the window's own, by the mouse and by the keyboard, whether it is off
// or not, and the C++ class by itself, as a script of the program would call it.
int pressEverything(const Window& open)
{
	int pressed = 0;
	const std::function<void(QQuickItem*)> walk = [&](QQuickItem* item) {
		// The bar, the plot, the files and the log are the library's, and held elsewhere.
		if (!item->isVisible() || item->objectName().startsWith(QStringLiteral("connection")) || item->objectName() == QStringLiteral("telemetryPlot") ||
		    item->objectName() == QStringLiteral("logPanel") || item->objectName() == QStringLiteral("filesPanel") || item->objectName() == QStringLiteral("fileTabs"))
			return;
		const bool slides = item->property("stepSize").isValid() && item->property("from").isValid();
		if (slides || item->metaObject()->indexOfSignal("clicked()") >= 0) {
			++pressed;
			const auto at = item->mapToScene(QPointF(item->width() * (slides ? 0.8 : 0.5), item->height() / 2)).toPoint();
			QTest::mouseClick(open.shown, Qt::LeftButton, {}, at);
			QTest::qWait(150);
			if (item->isEnabled())
				item->forceActiveFocus(Qt::TabFocusReason);
			QTest::keyClick(open.shown, slides ? Qt::Key_Left : Qt::Key_Space);
			QTest::qWait(150);
			return;
		}
		const auto children = item->childItems();
		for (auto* child : children)
			walk(child);
	};
	walk(open.shown->contentItem());
	auto* heating = open.shown->findChild<Heating*>();
	CHECK(heating);
	heating->warmer();
	QTest::qWait(300);
	return pressed;
}

void everything()
{
	static tcp::DeviceServer<counted::model, {.files = 1, .pushFields = 4}> server{resource::file("/cfg/settings.csv", settings)};
	qt::DeviceListener listener{server};
	CHECK(listener.listen(0));
	Window open;
	open.connect(listener.port());
	auto& limit = open.at<ux::TelemetryField>("room/Limit");
	CHECK(await([&] { return open.session->connected() && limit.available(); }));
	QTest::qWait(200);
	const int pressed = pressEverything(open);
	std::fprintf(stderr, "%d controls pressed: %d writes, %d calls\n", pressed, counted::writes, counted::calls);
	// The slider, two buttons, and the names of two pages.
	CHECK(pressed == 5);
	auto* heating = open.shown->findChild<Heating*>();
#ifdef STARTER_ONLY_SHOWS
	CHECK(!open.session->allowChanges() && counted::writes == 0 && counted::calls == 0 && counted::limit == 21.5F);
	CHECK(!open.saying(QStringLiteral("Warmer"))->isEnabled() && !open.saying(QStringLiteral("Restart"))->isEnabled());
	CHECK(heating->property("said") == QStringLiteral("This program does not change the device."));
	// Its files can be looked at, and no word of changing one is in the window.
	{
		const QTemporaryDir copies;
		auto& files = *open.session->files();
		files.setFolder(copies.path());
		const auto file = QStringLiteral("/cfg/settings.csv");
		CHECK(files.open(file) && await([&] { return open.item("fileViewerDownload") != nullptr; }));
		QTest::qWait(200);
		CHECK(!open.item("fileViewerWrite") && !open.item("fileViewerEditTools") && !files.writes() && !files.write(file) && files.question().isEmpty() && thermostat.limit == 21.5F);
		open.session->close();
		CHECK(await([&] { return !open.session->connected(); }));
	}
#else
	// The same presses do reach a device where the program may change it.
	CHECK(open.session->allowChanges() && counted::writes >= 3 && counted::calls >= 1 && heating->property("said") == QStringLiteral("done"));

	// Pulled to the end of its range and back, the slider writes once: where it is let go. On the way the number
	// beside it goes along, and the device hears nothing.
	{
		auto* knob = seen(open.shown->contentItem(), [](QQuickItem* each) { return each->property("from").isValid() && each->property("stepSize").isValid(); });
		const auto at = [&](double part) { return knob->mapToScene(QPointF(4 + (knob->width() - 8) * part, knob->height() / 2)).toPoint(); };
		CHECK(limit.write(6) && await([&] { return !limit.writing() && counted::limit == 6; }));
		QTest::qWait(100);
		int before = counted::writes;
		QTest::mousePress(open.shown, Qt::LeftButton, {}, at(0.04));
		for (int step = 1; step <= 20; ++step) {
			QTest::mouseMove(open.shown, at(0.05 * step));
			QTest::qWait(15);
		}
		std::fprintf(stderr, "at the end of the range: %d writes, the number says %s\n", counted::writes - before, open.saying(QStringLiteral("30 ")) ? "30" : "something else");
		CHECK(counted::writes == before && counted::limit == 6 && open.saying(QStringLiteral("30 ")));
		for (int step = 19; step >= 12; --step) {
			QTest::mouseMove(open.shown, at(0.05 * step));
			QTest::qWait(15);
		}
		CHECK(counted::writes == before);
		QTest::mouseRelease(open.shown, Qt::LeftButton, {}, at(0.6));
		CHECK(await([&] { return !limit.writing() && counted::writes > before; }));
		QTest::qWait(300);
		const float stopped = counted::limit;
		CHECK(counted::writes == before + 1 && qAbs(stopped - 20) <= 1 && knob->property("value").toFloat() == stopped && limit.value().toFloat() == stopped);
		CHECK(open.saying(limit.text() + QLatin1Char(' ')) && !knob->property("held").isValid());
		// Clicked where it stands, and pulled away and back to where it was: nothing is asked of the device.
		QTest::mouseClick(open.shown, Qt::LeftButton, {}, at(0.6));
		QTest::mousePress(open.shown, Qt::LeftButton, {}, at(0.6));
		for (const double part : {0.7, 0.9, 0.7, 0.6})
			QTest::mouseMove(open.shown, at(part));
		QTest::mouseRelease(open.shown, Qt::LeftButton, {}, at(0.6));
		QTest::qWait(300);
		CHECK(counted::writes == before + 1 && counted::limit == stopped && knob->property("value").toFloat() == stopped);
		for (int key = 1; key <= 3; ++key) {
			knob->forceActiveFocus(Qt::TabFocusReason);
			QTest::keyClick(open.shown, Qt::Key_Right);
			CHECK(await([&] { return !limit.writing() && counted::writes == before + 1 + key; }) && counted::limit == stopped + 0.5F * key);
		}
		// The wheel does nothing at first; where a program lets the slider take it, a notch is a write, and the number goes along.
		{
			const auto centre = at(0.5);
			const auto notch = [&] {
				QWheelEvent turned(centre, open.shown->mapToGlobal(centre), {}, QPoint(0, -120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
				QCoreApplication::sendEvent(open.shown, &turned);
			};
			notch();
			QTest::qWait(200);
			CHECK(counted::writes == before + 4);
			knob->setProperty("wheelEnabled", true);
			notch();
			CHECK(await([&] { return !limit.writing() && counted::writes == before + 5; }) && counted::limit == stopped + 1);
			QTest::qWait(100);
			CHECK(open.saying(limit.text() + QLatin1Char(' ')) && knob->property("value").toFloat() == counted::limit);
			knob->setProperty("wheelEnabled", false);
			++before;
		}
		// Clicked on the way: there at once, and once.
		QTest::mouseClick(open.shown, Qt::LeftButton, {}, at(0.2));
		(void)await([&] { return !limit.writing() && counted::writes == before + 5; });
		std::fprintf(stderr, "clicked on the way: %d writes more, the limit is %.2f\n", counted::writes - before - 4, double(counted::limit));
		const float clicked = counted::limit;
		CHECK(!limit.writing() && counted::writes == before + 5 && qAbs(clicked - 10) <= 1);
		// The device gone while it is held: nothing is written, not when it is back either, and it stands where the device is.
		QTest::mousePress(open.shown, Qt::LeftButton, {}, at(0.2));
		QTest::mouseMove(open.shown, at(0.5));
		QTest::mouseMove(open.shown, at(0.9));
		listener.disconnectClient();
		CHECK(await([&] { return !knob->isEnabled(); }));
		QTest::mouseRelease(open.shown, Qt::LeftButton, {}, at(0.9));
		CHECK(await([&] { return limit.writable() && limit.available(); }, 30000));
		QTest::qWait(300);
		std::fprintf(stderr, "gone while it was held: %d writes more, the slider stands at %.1f of %.1f\n", counted::writes - before - 5, knob->property("value").toDouble(), double(counted::limit));
		CHECK(counted::writes == before + 5 && counted::limit == clicked && knob->property("value").toFloat() == clicked);
	}

	// What was done last is what the window says of, whoever did it.
	const auto shown = [&](const char* words) { return open.saying(QString::fromUtf8(words)) != nullptr; };
	auto* slider = seen(open.shown->contentItem(), [](QQuickItem* each) { return each->property("from").isValid() && each->property("stepSize").isValid(); });
	const auto slide = [&] {
		slider->forceActiveFocus(Qt::TabFocusReason);
		QTest::keyClick(open.shown, Qt::Key_Left);
		CHECK(await([&] { return !limit.writing(); }));
		QTest::qWait(100);
	};
	const auto warmer = [&] { open.press(open.saying(QStringLiteral("Warmer"))); };
	const auto restart = [&] { open.press(open.saying(QStringLiteral("Restart"))); };
	auto& command = open.at<ux::TelemetryCommand>("system/Restart");
	warmer();
	CHECK(await([&] { return shown("done"); }));
	slide();
	CHECK(limit.writeOutcome() == ux::Outcome::Done && !shown("done"));
	warmer();
	CHECK(await([&] { return shown("done"); }));
	counted::refuses = true;
	slide();
	CHECK(!limit.writeOutcomeText().isEmpty() && open.saying(limit.writeOutcomeText()) && !shown("done"));
	warmer();
	CHECK(await([&] { return shown("the device does not take this value"); }));
	// The log has what the class did, and what the elements did without being asked.
	const auto logged = [&](const char* words) { return await([&] { return open.session->log()->lines()->text().contains(QString::fromUtf8(words)); }); };
	CHECK(logged("  Info  Heating  Half a degree more\n") && logged("  Error  Heating  the device does not take this value\n") &&
	      logged("  Error  Field  room/Limit = "));
	restart();
	CHECK(await([&] { return !command.outcomeText().isEmpty() && open.saying(command.outcomeText()); }) && !shown("the device does not take this value"));
	counted::refuses = false;
	const auto refused = command.outcomeText();
	slide();
	CHECK(limit.writeOutcome() == ux::Outcome::Done && !open.saying(refused));
	// A class whose answer is not there yet does not say the one of before.
	warmer();
	CHECK(!shown("done") && await([&] { return shown("done"); }));
	restart();
	CHECK(await([&] { return command.outcome() == ux::Outcome::Done && !shown("done"); }));
#endif
	open.session->close();
	CHECK(await([&] { return !open.session->connected(); }));
}

#ifndef STARTER_ONLY_SHOWS
// What the page's tables tell a person to write, as it stands there: "what is wanted" and the line. Only those for that file, where one is named.
QList<std::pair<QString, QString>> pageSays(const QString& file)
{
	QFile page(QStringLiteral(TELEMETRY_PAGE));
	CHECK(page.open(QIODevice::ReadOnly));
	QList<std::pair<QString, QString>> out;
	static const QRegularExpression row(QStringLiteral(R"(^\| ([^|]+) \| (?:in `([\w.]+)`[^`]*: )?`([^`]+)`.*\|\r?$)"));
	for (const auto& line : QString::fromUtf8(page.readAll()).split(QLatin1Char('\n')))
		if (const auto it = row.match(line); it.hasMatch() && it.captured(2) == file)
			out.append({it.captured(1), it.captured(3)});
	return out;
}
QString pageSays(const QString& file, const char* wanted)
{
	for (const auto& [what, line] : pageSays(file))
		if (what == QLatin1String(wanted))
			return line;
	std::fprintf(stderr, "The page has no line for: %s\n", wanted);
	CHECK(!"a line of the page");
	return {};
}
// It stands in the window's own file, among its elements.
std::unique_ptr<QObject> inMain(const Window& open, const QString& line)
{
	QQmlComponent written(open.engine.get());
	written.setData("import QtQuick\nimport QtQuick.Controls\nimport Telemetry\nimport Thermostat\n" + line.toUtf8(), QUrl(QStringLiteral("file:///Page.qml")));
	std::unique_ptr<QObject> made(written.create(qmlContext(open.shown)));
	if (!made)
		std::fprintf(stderr, "%s: %s\n", qPrintable(line), qPrintable(written.errorString()));
	CHECK(made);
	return made;
}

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
	CHECK(await([&] { return open->saying(QStringLiteral("the device does not take this value")) != nullptr; }));
	CHECK(!open->saying(QStringLiteral("done")) && limit.value().toDouble() == 30);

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
	open->shown->resize(480, 560);
	QTest::qWait(300);
	auto* log = open->item("logPanel");
	CHECK(log && log->height() > 150);
	if (!shots.isEmpty())
		CHECK(open->shown->grabWindow().save(shots + QStringLiteral("/starter-small.png")));
	for (auto* each : {plot, log}) {
		const auto corner = each->mapToItem(open->shown->contentItem(), QPointF(each->width(), each->height()));
		if (corner.x() > 480.5 || corner.y() > 560.5 || each->height() <= 100)
			std::printf("  %s: to %.0f, %.0f, %.0f high\n", qPrintable(each->objectName()), corner.x(), corner.y(), each->height());
		CHECK(corner.x() <= 480.5 && corner.y() <= 560.5 && each->height() > 100);
	}
	open->shown->resize(900, 600);
	QTest::qWait(300);

	// The device's files, on the page of their own.
	open->press(open->saying(QStringLiteral("Files")));
	CHECK(await([&] { return open->item("filesPanel") && open->item("fileTabs") && open->item("deviceFilesTree"); }) && !open->item("telemetryPlot"));
	QTest::qWait(300);
	if (!shots.isEmpty())
		CHECK(open->shown->grabWindow().save(shots + QStringLiteral("/starter-files.png")));
	// One is opened, changed by another program and written back, with no line of this window's own: asked about, kept as it was, and the slider stands where the file says.
	{
		const QTemporaryDir copies;
		auto& files = *session.files();
		files.setFolder(copies.path());
		const auto file = QStringLiteral("/cfg/settings.csv");
		const auto idle = [&] { return files.transfers()->activeCount() == 0 && files.writing().isEmpty(); };
		// The page's own button, before there is a copy: it asks nothing, and the panel says why.
		const auto button = inMain(*open, pageSays({}, "a button that writes one file"));
		QMetaObject::invokeMethod(button.get(), "clicked");
		CHECK(await([&] { return open->item("fileTabsNotice") != nullptr; }) && files.question().isEmpty());
		std::fprintf(stderr, "the button: %s\n", qPrintable(open->item("fileTabsNotice")->property("said").toString()));
		CHECK(open->item("fileTabsNotice")->property("said").toString().contains(QStringLiteral("open it first")));
		CHECK(files.open(file) && await([&] { return open->item("fileViewerWrite") != nullptr && idle(); }));
		const auto copy = files.deviceFolder() + file;
		const auto puts = [&](const char* to) {
			QFile out(copy);
			CHECK(out.open(QIODevice::WriteOnly) && out.write(QByteArrayLiteral("name,value\nlimit,") + to + "\nnight,18.00\n") == 35);
		};
		const auto changes = [&](const char* to) {
			puts(to);
			CHECK(files.write(file) && await([&] { return open->item("filesQuestionWrite") != nullptr; }));
			QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 50);
		};
		{
			QFile in(copy);
			CHECK(in.open(QIODevice::ReadOnly) && in.readAll() == "name,value\nlimit,30.00\nnight,18.00\n");
		}
		// The page's line that holds a write back: grey, with its reason, while it is too warm, and there again when it is not.
		{
			auto* arrow = open->item("fileViewerWrite");
			puts("21.50");
			ux::DeviceBytes::changed();
			if (!await([&] { return arrow->isEnabled(); }))
				std::fprintf(stderr, "grey: %s / %s\n", qPrintable(arrow->property("disabledReason").toString()), qPrintable(files.whyNotWrite(file)));
			CHECK(arrow->isEnabled());
			const auto holds = inMain(*open, pageSays(QStringLiteral("Main.qml"), "nobody writes a file while it is too warm"));
			CHECK(limit.write(30) && await([&] { return temperature.value().toDouble() >= 28; }, 60000) && await([&] { return !arrow->isEnabled(); }));
			std::fprintf(stderr, "held back at %.1f: %s\n", temperature.value().toDouble(), qPrintable(files.writeBlocked()));
			CHECK(arrow->property("disabledReason").toString().startsWith(QStringLiteral("it is too warm")) && !files.write(file) && files.question().isEmpty());
			CHECK(limit.write(5) && await([&] { return temperature.value().toDouble() < 28; }, 60000) && await([&] { return arrow->isEnabled(); }));
		}
		files.setWriteBlocked({});
		// And each line for Device.qml holds there, without a name that it does not know: a warning fails this check.
		const auto lines = pageSays(QStringLiteral("Device.qml"));
		for (const auto& [what, line] : lines) {
			const auto made = inMain(*open, QStringLiteral("TelemetrySession { ") + line + QStringLiteral(" }"));
			auto* its = qobject_cast<ux::TelemetrySession*>(made.get());
			CHECK(its && (!line.contains(QStringLiteral("writeBlocked")) || its->files()->writeBlocked() == QStringLiteral("the files are only looked at here")) && (!line.startsWith(QStringLiteral("allowChanges")) || !its->allowChanges()));
		}
		std::fprintf(stderr, "%d lines of the page for Device.qml\n", int(lines.size()));
		CHECK(lines.size() >= 4);
		CHECK(limit.write(30) && await([&] { return limit.value().toDouble() == 30; }));
		changes("21.50");
		const auto asks = open->item("filesQuestionWords")->property("text").toString();
		std::fprintf(stderr, "asked: %s\n", qPrintable(asks));
		CHECK(asks.contains(QStringLiteral("limit: 30.00 on the device, 21.50 in your copy")) && limit.value().toDouble() == 30);
		if (!shots.isEmpty())
			CHECK(open->shown->grabWindow().save(shots + QStringLiteral("/starter-write.png")));
		open->press(open->item("filesQuestionWrite"));
		CHECK(await([&] { return idle() && limit.value().toDouble() == 21.5 && slider->property("value").toDouble() == 21.5; }) && files.troubleOf(copy).isEmpty() && files.versionsOf(copy).size() == 1);
		// What the thermostat does not take it refuses, and has what it had.
		changes("31.00");
		open->press(open->item("filesQuestionWrite"));
		CHECK(await([&] { return idle() && !files.troubleOf(copy).isEmpty(); }));
		std::fprintf(stderr, "refused: %s\n", qPrintable(files.troubleOf(copy).value(QStringLiteral("words")).toString()));
		QTest::qWait(300);
		CHECK(limit.value().toDouble() == 21.5);
		if (!shots.isEmpty())
			CHECK(open->shown->grabWindow().save(shots + QStringLiteral("/starter-refused.png")));
		if (auto* leaves = open->item("filesQuestionCancel"))
			open->press(leaves);
	}
	open->press(open->saying(QStringLiteral("Plot")));
	CHECK(await([&] { return open->item("telemetryPlot") != nullptr; }));

	// The device stopped and started again: said meanwhile, then everything goes on by itself.
	program.kill();
	CHECK(program.waitForFinished(10000) && await([&] { return !session.connected() && !limit.writable(); }) && !slider->isEnabled());
	// It was there, so the bar says which one is looked for, and where; and the button ends that.
	const auto looks = QStringLiteral("Looking for Thermostat T-0001 on 127.0.0.1:%1\u2026").arg(port);
	CHECK(await([&] { return open->item("connectionProblem") != nullptr; }, 30000) && open->saying(looks) && open->saying(QStringLiteral("Stop looking")));
	CHECK(start(program, path, port) == port);
	CHECK(await([&] { return temperature.available() && limit.text() == QStringLiteral("21.5"); }, 30000) && !open->item("connectionProblem") && !open->saying(looks));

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
	// A name in C++ that the device does not have is said, and in the log too, once.
	CHECK(!open->saying(QStringLiteral("Warmer"))->isEnabled());
	auto* heating = open->shown->findChild<Heating*>();
	CHECK(heating);
	heating->warmer();
	CHECK(await([&] { return heating->property("said") == QStringLiteral("No endpoint at path \"room/Limit\""); }));
	CHECK(unnamed == QStringList(QStringLiteral("Telemetry: No endpoint at path \"room/Limit\"")));
	if (!shots.isEmpty()) {
		QTest::qWait(300);
		CHECK(open->shown->grabWindow().save(shots + QStringLiteral("/starter-other.png")));
	}
	session.close();
	CHECK(await([&] { return !session.connected(); }));
}
#endif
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
#ifndef STARTER_ONLY_SHOWS
	CHECK(application.arguments().size() == 2);
	device();
	window(application.arguments().at(1));
#endif
	everything();
	std::printf("Qt device checks=%u warnings=%u\n", checks, warnings);
	return warnings == 0 ? 0 : 1;
}
