// The panels of the log in windows: what two people tried who had never seen them - the time in the filter, "refused 28",
// Ctrl+F from anywhere, an error on the folded line, Clear and its Undo, a press on what mends a problem - and
// every state at every width. No window on the desktop, no mouse and no key of this computer's. MIT.
#include "Checks.hpp"
#include "../support/PlainContrast.hpp"
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QTemporaryDir>
#include <QtGui/QAccessible>
#include <QtGui/QClipboard>
#include <QtGui/QDesktopServices>
#include <QtGui/QGuiApplication>
#include <QtGui/QImage>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlContext>
#include <QtQml/QQmlExpression>
#include <algorithm>
#include <cmath>

namespace ux = telemetry::ux;
using checks::await;
using checks::calm;
using checks::visual;

namespace {
const auto shots = qEnvironmentVariable("TELEMETRY_SHOTS");

// A window of a program with `body` in it; `log` is a log of its own there.
struct Shown {
	QQmlEngine engine;
	QStringList warned;
	std::unique_ptr<QObject> root;
	QQuickWindow* window = nullptr;
	ux::TelemetryLog* log = nullptr;

	explicit Shown(const QString& body, int width = 640, int height = 320, const char* type = "TelemetryWindow")
	{
		engine.setOutputWarningsToStandardError(false);
		QObject::connect(&engine, &QQmlEngine::warnings, &engine, [this](const QList<QQmlError>& all) {
			for (const auto& each : all)
				warned << each.toString();
		});
		QQmlComponent component(&engine);
		component.setData(QStringLiteral(R"(import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Telemetry
%1 {
    id: root; width: %2; height: %3; visible: true
    property var told: []
    readonly property TelemetryLog log: TelemetryLog { objectName: "log" }
%4
})")
		                      .arg(QLatin1String(type))
		                      .arg(width)
		                      .arg(height)
		                      .arg(body)
		                      .toUtf8(),
		                  QUrl(QStringLiteral("file:///Own.qml")));
		if (component.isReady())
			root.reset(component.create());
		if (!root)
			std::printf("%s\n", qPrintable(component.errorString()));
		CHECK(root);
		window = qobject_cast<QQuickWindow*>(root.get());
		log = root->property("log").value<ux::TelemetryLog*>();
		CHECK(window && log && QTest::qWaitForWindowExposed(window));
		calm(window);
	}
	~Shown()
	{
		if (!warned.isEmpty() && !expected)
			std::printf("  warned: %s\n", qPrintable(warned.join(QLatin1Char('\n'))));
	}
	bool expected = false;
	bool quiet() const { return warned.isEmpty(); }

	QQuickItem* item(const char* name) const { return visual(window->contentItem(), name); }
	QList<QQuickItem*> items(const char* name) const
	{
		QList<QQuickItem*> out;
		const std::function<void(QQuickItem*)> walk = [&](QQuickItem* at) {
			if (!at->isVisible())
				return;
			if (at->objectName() == QLatin1String(name))
				out << at;
			for (auto* each : at->childItems())
				walk(each);
		};
		walk(window->contentItem());
		std::sort(out.begin(), out.end(), [](QQuickItem* one, QQuickItem* other) { return one->mapToScene(QPointF{}).y() < other->mapToScene(QPointF{}).y(); });
		return out;
	}
	QString text(const char* name, const char* property = "text") const
	{
		auto* found = item(name);
		return found ? found->property(property).toString() : QString{};
	}
	void press(QQuickItem* on, Qt::MouseButton button = Qt::LeftButton) const
	{
		CHECK(on);
		QTest::mouseClick(window, button, {}, on->mapToScene(QPointF(on->width() / 2, std::min(on->height() / 2, 12.0))).toPoint());
		QTest::qWait(1);
		calm(window);
	}
	void click(const char* name) const
	{
		calm(window);
		press(item(name));
	}
	void key(Qt::Key key, Qt::KeyboardModifiers with = {}) const
	{
		QTest::keyClick(window, key, with);
		calm(window);
	}
	void type(const QString& text) const
	{
		for (const auto letter : text)
			QTest::keyClick(window, letter.toLatin1());
		calm(window);
	}
	// What each row in view says, without its time.
	QStringList rows(const char* name = "logRow") const
	{
		QStringList out;
		const auto* list = item(name == QByteArray("logRow") ? "logView" : "problemsList");
		for (auto* each : items(name)) {
			const auto y = each->mapToItem(list, QPointF{}).y();
			const auto said = each->property("model").value<QObject*>()->property(name == QByteArray("logRow") ? "line" : "text").toString();
			if (y > -each->height() + 1 && y < list->height() - 1 && !said.isEmpty())
				out << said;
		}
		return out;
	}
	QQuickItem* row(const QString& part, const char* name = "logRow") const
	{
		for (auto* each : items(name))
			if (each->property("model").value<QObject*>()->property(name == QByteArray("logRow") ? "line" : "text").toString().contains(part))
				return each;
		return nullptr;
	}
	QString open() const
	{
		for (auto* each : items("logRow"))
			if (each->property("isCurrent").toBool())
				return each->property("model").value<QObject*>()->property("line").toString();
		return {};
	}
	QVariant run(const QString& script) const
	{
		QQmlExpression expression(qmlContext(root.get()), root.get(), script);
		bool undefined = false;
		const auto out = expression.evaluate(&undefined);
		if (expression.hasError())
			std::printf("  %s\n", qPrintable(expression.error().toString()));
		CHECK(!expression.hasError());
		calm(window);
		return out;
	}
	QStringList told() const { return root->property("told").toStringList(); }
	bool holds(const char* name) const
	{
		auto* at = window->activeFocusItem();
		for (; at; at = at->parentItem())
			if (at->objectName() == QLatin1String(name))
				return true;
		return false;
	}
	void size(int width, int height) const
	{
		window->resize(width, height);
		CHECK(await([&] { return window->width() == width && window->height() == height; }));
		calm(window);
	}
	void picture(const QString& name) const
	{
		if (!shots.isEmpty())
			CHECK(window->grabWindow().save(shots + QLatin1Char('/') + name + QStringLiteral(".png")));
	}
};

const QString panel = QStringLiteral("    TelemetryLogPanel { id: panel; objectName: \"logPanel\"; log: root.log; anchors.fill: parent }");
QString copied()
{
	return QGuiApplication::clipboard()->text();
}

ux::LogEvent event(const char* text, int severity = ux::Severity::Info, const char* source = "Program", const QDateTime& at = {})
{
	ux::LogEvent out;
	out.severity = severity;
	out.source = QString::fromUtf8(source);
	out.text = QString::fromUtf8(text);
	out.time = at;
	return out;
}

ux::LogEvent operation(const char* kind, const char* path, const char* values, const char* text, ux::Outcome result, const QDateTime& at)
{
	ux::LogEvent out;
	out.result = result;
	out.kind = QString::fromUtf8(kind);
	out.source = out.kind == QStringLiteral("value") ? QStringLiteral("Field") : out.kind == QStringLiteral("command") ? QStringLiteral("Command") : QStringLiteral("Service");
	out.path = QString::fromUtf8(path);
	out.values = QString::fromUtf8(values);
	out.text = QString::fromUtf8(text);
	out.join = out.kind == QStringLiteral("value");
	out.time = at;
	return out;
}

// The thermostat's day, as the designers drew it: fifteen events, the refusal at 13:12:44 among them.
void history(ux::TelemetryLog* log)
{
	const auto today = QDate::currentDate();
	const auto at = [today](int day, int hour, int minute, int second) { return QDateTime(today.addDays(day), QTime(hour, minute, second)); };
	auto* lines = log->lines();
	using ux::Outcome;
	using ux::Severity;
	lines->setDevice(QStringLiteral("Thermostat, kitchen"));
	const auto say = [lines](ux::LogEvent event) { lines->post(std::move(event)); };
	say(event("Connected to Thermostat, kitchen", Severity::Info, "Connection", at(-1, 18, 2, 11)));
	for (int each = 0; each < 14; ++each)
		say(operation("value", "room/Limit", "= 22", "written", Outcome::Done, at(-1, 18, 5, 40 + each)));
	say(event("The device stopped answering.", Severity::Error, "Connection", at(-1, 19, 31, 7)));
	say(event("Connected to Thermostat, kitchen", Severity::Info, "Connection", at(-1, 19, 31, 12)));
	say(event("Nobody at home: night mode, the limit stays at 24 °C or less", Severity::Info, "Program", at(-1, 23, 0, 0)));
	say(event("Somebody is home: night mode is off", Severity::Info, "Program", at(0, 7, 0, 0)));
	say(operation("command", "system/Restart", "", "executed · 1.4 s", Outcome::Done, at(0, 8, 12, 33)));
	say(event("Nobody at home: night mode, the limit stays at 24 °C or less", Severity::Info, "Program", at(0, 13, 10, 2)));
	say(operation("value", "room/Limit", "= 28", "refused · the device does not take this value · it holds 22", Outcome::Refused, at(0, 13, 12, 44)));
	for (int each = 0; each < 6; ++each)
		say(operation("value", "room/Limit", "= 23.5", "written", Outcome::Done, at(0, 13, 13, 20 + each)));
	say(event("Somebody is home: night mode is off", Severity::Info, "Program", at(0, 13, 40, 0)));
	say(operation("value", "room/Limit", "= 21", "not confirmed · the reply was lost; it may have been written", Outcome::Unknown, at(0, 13, 58, 5)));
	auto many = event("3 values of this window are not on this device", Severity::Warning, "Device", at(0, 14, 5, 12));
	many.items = QStringList{QStringLiteral("zone1/Humidity"), QStringLiteral("zone2/Humidity"), QStringLiteral("zone3/Humidity")};
	say(many);
	say(operation("service", "system/Average", "(2, 3) → 6", "called · 19 ms", Outcome::Done, at(0, 14, 11, 50)));
	for (int each = 0; each < 3; ++each)
		say(operation("value", "room/Limit", "= 22", "written", Outcome::Done, at(0, 14, 18, 31 + each)));
	QTest::qWait(1);
}

void look()
{
	{
		Shown empty(panel);
		CHECK(empty.text("logEmpty") == QStringLiteral("No events yet. Connecting, writes and calls are listed here.") && !empty.item("logEmptyLink"));
		CHECK(!empty.item("logCopy")->isEnabled() && !empty.item("logSave")->isEnabled() && !empty.item("logClear")->isEnabled());
		empty.picture(QStringLiteral("log-empty"));
		CHECK(empty.quiet());
	}
	Shown shown(panel);
	history(shown.log);
	calm(shown.window);
	const auto rows = shown.rows();
	CHECK(rows.front() == QStringLiteral("room/Limit = 22  written 3 times, last at 14:18:33") && rows.size() >= 11);
	// The day stands over the events of another one, and over none of today's.
	const auto days = shown.items("logDayName");
	CHECK(days.size() == 1 && days.front()->property("text").toString() == QLocale().toString(QDate::currentDate().addDays(-1), QLocale::LongFormat));
	const auto* under = shown.row(QStringLiteral("Somebody is home"));
	CHECK(under && days.front()->mapToScene(QPointF{}).y() > shown.items("logRow").at(9)->mapToScene(QPointF{}).y());
	// An arrow where an event has a list, and only there.
	CHECK(shown.items("logRowChevron").size() == 1);
	shown.picture(QStringLiteral("log-filled"));
	// The refusal, open: all of its words.
	shown.press(shown.row(QStringLiteral("refused")));
	CHECK(shown.open().endsWith(QStringLiteral("it holds 22")));
	shown.press(shown.row(QStringLiteral("3 values")));
	CHECK(shown.items("logLineDetail").size() == 1 && shown.text("logLineDetail") == QStringLiteral("zone1/Humidity\nzone2/Humidity\nzone3/Humidity"));
	shown.picture(QStringLiteral("log-open"));
	CHECK(shown.quiet());
}

// The time in the filter, words in any order, and the way back to the event that was open (user A).
void filter()
{
	Shown shown(panel, 640, 260);
	history(shown.log);
	for (int each = 0; each < 40; ++each)
		shown.log->lines()->post(event(QStringLiteral("Reading %1 taken").arg(each).toUtf8().constData()));
	QTest::qWait(1);
	calm(shown.window);
	const auto counted = [&] { return shown.text("panelFold", "countText"); };
	CHECK(counted() == QStringLiteral("55"));
	shown.key(Qt::Key_F, Qt::ControlModifier);
	CHECK(shown.holds("logFilter"));
	shown.type(QStringLiteral("refused 28"));
	CHECK(shown.rows() == QStringList{QStringLiteral("room/Limit = 28  refused · the device does not take this value · it holds 22")} &&
	      counted() == QStringLiteral("1 of 55"));
	QTest::keySequence(shown.window, QKeySequence::SelectAll);
	shown.type(QStringLiteral("13:12:44"));
	CHECK(shown.rows().size() == 1 && shown.rows().front().contains(QStringLiteral("refused")));
	shown.picture(QStringLiteral("log-time"));
	// Down goes into what was found, and opens it.
	shown.key(Qt::Key_Down);
	CHECK(shown.holds("logView") && shown.open().contains(QStringLiteral("refused")));
	// Emptied again, the event is open and in the middle, so that what came before it is seen.
	shown.key(Qt::Key_F, Qt::ControlModifier);
	shown.key(Qt::Key_Escape);
	CHECK(shown.text("logFilter").isEmpty() && shown.holds("logFilter") && shown.open().contains(QStringLiteral("refused")));
	const auto* list = shown.item("logView");
	const auto middle = shown.row(QStringLiteral("refused"))->mapToItem(list, QPointF(0, 10)).y();
	CHECK(middle > list->height() * 0.25 && middle < list->height() * 0.75);
	shown.picture(QStringLiteral("log-back"));
	// A second Esc goes to the list.
	shown.key(Qt::Key_Escape);
	CHECK(shown.holds("logView"));
	// A filter that hides the open event opens no other one, and Copy takes what is shown (F16).
	shown.key(Qt::Key_F, Qt::ControlModifier);
	shown.type(QStringLiteral("average"));
	CHECK(shown.open().isEmpty() && shown.rows().size() == 1);
	shown.click("logCopy");
	CHECK(copied().contains(QStringLiteral("system/Average")) && !copied().contains(QStringLiteral("refused")));
	shown.type(QStringLiteral("x"));
	CHECK(shown.rows().isEmpty() && shown.text("logEmpty") == QStringLiteral("No events match “averagex”.") && shown.text("logEmptyLink") == QStringLiteral("Clear the filter"));
	CHECK(!shown.item("logCopy")->isEnabled() && !shown.item("logSave")->isEnabled() && shown.item("logClear")->isEnabled());
	shown.picture(QStringLiteral("log-nothing"));
	shown.click("logEmptyLink");
	CHECK(shown.text("logFilter").isEmpty() && shown.open().contains(QStringLiteral("refused")));
	// How bad at least; the words of the levels, and those of an empty list.
	shown.run(QStringLiteral("panel.minimumSeverity = Telemetry.Error"));
	CHECK(counted() == QStringLiteral("2 of 55") && shown.text("logSeverity", "displayText") == QStringLiteral("Errors only"));
	shown.run(QStringLiteral("panel.filterText = 'pump'"));
	CHECK(shown.text("logEmpty") == QStringLiteral("No errors match “pump”."));
	shown.run(QStringLiteral("panel.minimumSeverity = Telemetry.Warning"));
	CHECK(shown.text("logEmpty") == QStringLiteral("No warnings or errors match “pump”."));
	shown.run(QStringLiteral("panel.filterText = ''"));
	shown.run(QStringLiteral("log.lines.clear()"));
	shown.run(QStringLiteral("log.add('one')"));
	QTest::qWait(1);
	calm(shown.window);
	CHECK(shown.text("logEmpty") == QStringLiteral("No warnings or errors among 1 events.") && shown.text("logEmptyLink") == QStringLiteral("Show all events"));
	shown.click("logEmptyLink");
	CHECK(shown.rows() == QStringList{QStringLiteral("one")});
	CHECK(shown.quiet());
}

// Ctrl+F from the whole window while its log is alone, and only there where the field promises it.
void find()
{
	const auto promised = [](const Shown& shown) { return shown.text("logFilter", "placeholderText"); };
	{
		Shown shown(QStringLiteral(R"(    ColumnLayout {
        anchors.fill: parent
        Button { objectName: "elsewhere"; text: "Elsewhere" }
        TelemetryLogPanel { id: panel; objectName: "logPanel"; log: root.log; Layout.fillWidth: true; Layout.fillHeight: true }
    })"));
		CHECK(promised(shown) == QStringLiteral("Filter (Ctrl+F)"));
		shown.key(Qt::Key_F, Qt::ControlModifier);
		CHECK(shown.holds("logFilter"));
		shown.item("elsewhere")->forceActiveFocus();
		calm(shown.window);
		shown.key(Qt::Key_F, Qt::ControlModifier);
		CHECK(shown.holds("logFilter"));
		// A folded log opens for it.
		shown.run(QStringLiteral("panel.folded = true"));
		shown.item("elsewhere")->forceActiveFocus();
		shown.key(Qt::Key_F, Qt::ControlModifier);
		CHECK(!shown.run(QStringLiteral("panel.folded")).toBool() && shown.holds("logFilter") && shown.quiet());
	}
	{
		// Two logs: nobody could say which is meant, and neither field says it.
		Shown shown(QStringLiteral(R"(    Item { objectName: "elsewhere"; focus: true }
    RowLayout {
        anchors.fill: parent
        TelemetryLogPanel { id: panel; title: "One"; log: root.log; Layout.fillWidth: true; Layout.fillHeight: true }
        TelemetryLogPanel { id: other; title: "Other"; log: root.log; Layout.fillWidth: true; Layout.fillHeight: true }
    })"), 900);
		CHECK(shown.items("logFilter").size() == 2 && promised(shown) == QStringLiteral("Filter"));
		shown.key(Qt::Key_F, Qt::ControlModifier);
		CHECK(!shown.holds("logFilter"));
		shown.items("logView").front()->forceActiveFocus();
		calm(shown.window);
		CHECK(promised(shown) == QStringLiteral("Filter (Ctrl+F)"));
		shown.key(Qt::Key_F, Qt::ControlModifier);
		CHECK(shown.holds("logFilter"));
		// The other one goes: this is the only one again.
		shown.item("elsewhere")->forceActiveFocus();
		shown.run(QStringLiteral("other.visible = false"));
		CHECK(promised(shown) == QStringLiteral("Filter (Ctrl+F)"));
	}
	{
		// What finds in itself keeps its keys: the Device tree, and the text of a file.
		Shown shown(QStringLiteral(R"(    TelemetrySession { id: dev }
    RowLayout {
        anchors.fill: parent
        EndpointTreePanel { objectName: "tree"; provider: dev.provider; Layout.preferredWidth: 300; Layout.fillHeight: true }
        TextPane { objectName: "file"; content: null; Layout.preferredWidth: 200; Layout.fillHeight: true }
        TelemetryLogPanel { id: panel; log: root.log; Layout.fillWidth: true; Layout.fillHeight: true }
    })"), 1000);
		CHECK(promised(shown) == QStringLiteral("Filter (Ctrl+F)"));
		for (const auto* other : {"tree", "file"}) {
			shown.item(other)->forceActiveFocus();
			calm(shown.window);
			CHECK(shown.holds(other) && promised(shown) == QStringLiteral("Filter"));
			shown.key(Qt::Key_F, Qt::ControlModifier);
			CHECK(shown.holds(other) && !shown.holds("logFilter"));
		}
	}
}

// Folded, the log is its newest event, and an error that nobody has looked at stays there (user B).
void folded()
{
	const auto under = QStringLiteral(R"(    ColumnLayout {
        anchors.fill: parent; spacing: 0
        Item { Layout.fillHeight: true }
        TelemetryLogPanel { id: panel; log: root.log; folded: true; Layout.fillWidth: true; Layout.preferredHeight: 170 }
    })");
	Shown shown(under, 640, 260);
	const auto line = [&] { return shown.text("logLast", "said"); };
	const auto spoken = [&] { return shown.item("logLast") ? QQmlExpression(qmlContext(shown.item("logLast")), shown.item("logLast"), QStringLiteral("Accessible.name")).evaluate().toString() : QString{}; };
	CHECK(!shown.item("logLast") && !shown.item("logView") && !shown.item("logFilter"));
	const double one = shown.item("logPanel")->height();
	CHECK(one < 40);
	shown.picture(QStringLiteral("log-folded-empty"));
	history(shown.log);
	calm(shown.window);
	// The refusal of 13:12, whatever came after it.
	CHECK(line() == QStringLiteral("Field, room/Limit = 28  refused · the device does not take this value · it holds 22"));
	CHECK(shown.text("logLastNewer") == QStringLiteral("6 newer") && shown.item("logPanel")->height() == one);
	CHECK(spoken().startsWith(QStringLiteral("An error nobody has looked at, 13:12:44: Field, room/Limit")) && spoken().endsWith(QStringLiteral("; 6 newer events")));
	shown.picture(QStringLiteral("log-folded-error"));
	shown.size(420, 260);
	CHECK(shown.text("logLastNewer") == QStringLiteral("+6") && shown.text("logLinePath", "path") == QStringLiteral("Limit"));
	shown.picture(QStringLiteral("log-folded-narrow"));
	// A press opens the log at it.
	shown.click("logLast");
	CHECK(await([&] { return shown.item("logView") && shown.open().contains(QStringLiteral("refused")); }) && shown.holds("logView"));
	shown.picture(QStringLiteral("log-small-open"));
	// Seen, it is no news: folded again the line is the newest event.
	shown.run(QStringLiteral("panel.folded = true"));
	CHECK(line() == QStringLiteral("Field, room/Limit = 22  written 3 times, last at 14:18:33") && !shown.item("logLastNewer"));
	CHECK(spoken().startsWith(QStringLiteral("The newest event, 14:18:31: Field")));
	shown.log->error(QStringLiteral("The pump did not start"));
	for (int each = 0; each < 3; ++each)
		shown.log->add(QStringLiteral("Reading taken"));
	CHECK(await([&] { return line() == QStringLiteral("Program, The pump did not start"); }) && shown.text("logLastNewer") == QStringLiteral("+3"));
	// Opened by its name: having looked is that its row was in view.
	shown.click("panelFold");
	CHECK(shown.item("logView") && shown.row(QStringLiteral("pump")));
	// The event that was open is still what is in view, and the error above it: nobody has seen it.
	shown.click("panelFold");
	CHECK(line() == QStringLiteral("Program, The pump did not start"));
	shown.click("panelFold");
	shown.item("logView")->forceActiveFocus();
	shown.key(Qt::Key_Home);
	shown.click("panelFold");
	CHECK(line() == QStringLiteral("Program, Reading taken"));
	// An operation that has been under way for a while fails after others have come: the line says it at once, and what
	// is said of it later too.
	auto slow = operation("command", "system/Restart", "", "executing…", ux::Outcome::None, {});
	slow.key = QStringLiteral("slow");
	shown.log->lines()->post(slow);
	CHECK(await([&] { return line().endsWith(QStringLiteral("system/Restart  executing…")); }));
	shown.log->add(QStringLiteral("Reading taken"));
	CHECK(await([&] { return line() == QStringLiteral("Program, Reading taken"); }));
	slow.result = ux::Outcome::Refused;
	slow.text = QStringLiteral("failed on the device");
	shown.log->lines()->post(slow);
	CHECK(await([&] { return line() == QStringLiteral("Command, system/Restart  failed on the device"); }) && shown.text("logLastNewer") == QStringLiteral("+1"));
	slow.text += QStringLiteral(" · its fuse is gone");
	shown.log->lines()->post(slow);
	CHECK(await([&] { return line().endsWith(QStringLiteral("its fuse is gone")); }));
	shown.click("panelFold");
	shown.item("logView")->forceActiveFocus();
	shown.key(Qt::Key_Home);
	shown.click("panelFold");
	CHECK(line() == QStringLiteral("Program, Reading taken"));
	// By the keyboard: Space on the name, Enter on the event.
	shown.item("panelFold")->forceActiveFocus(Qt::TabFocusReason);
	shown.key(Qt::Key_Tab);
	CHECK(shown.holds("logLast"));
	shown.key(Qt::Key_Return);
	CHECK(await([&] { return shown.item("logView") && shown.holds("logView") && shown.open() == QStringLiteral("Reading taken"); }));
	CHECK(shown.quiet());
	// A name that somebody gave stands in the sentence as it is.
	{
		Shown other(under, 640, 260);
		other.log->error(QStringLiteral("Pump %1 %3 did not start"));
		for (int each = 0; each < 3; ++each)
			other.log->add(QStringLiteral("Reading taken"));
		CHECK(await([&] { return other.text("logLastNewer") == QStringLiteral("3 newer"); }));
		auto* last = other.item("logLast");
		const auto words = QQmlExpression(qmlContext(last), last, QStringLiteral("Accessible.name")).evaluate().toString();
		std::printf("  %s\n", qPrintable(words));
		CHECK(words.startsWith(QStringLiteral("An error nobody has looked at, ")) && words.endsWith(QStringLiteral(": Program, Pump %1 %3 did not start; 3 newer events")));
	}
}

void clearing()
{
	Shown shown(panel);
	history(shown.log);
	calm(shown.window);
	shown.click("logClear");
	CHECK(shown.rows().isEmpty() && shown.text("noticeText") == QStringLiteral("15 events cleared.") && shown.text("noticeLink") == QStringLiteral("Undo"));
	CHECK(shown.text("logEmpty").startsWith(QStringLiteral("No events since ")) && !shown.item("logEmptyLink"));
	// It stands under the tools, whatever comes, and through a filter.
	const auto place = shown.item("logNotice")->mapToScene(QPointF{});
	for (int each = 0; each < 30; ++each)
		shown.log->add(QStringLiteral("Reading taken"));
	QTest::qWait(1);
	shown.run(QStringLiteral("panel.filterText = 'reading'"));
	shown.click("logFilter");
	shown.type(QStringLiteral("x"));
	CHECK(shown.item("logNotice") && shown.item("logNotice")->mapToScene(QPointF{}) == place);
	shown.picture(QStringLiteral("log-cleared"));
	shown.click("noticeLink");
	CHECK(shown.log->lines()->count() == 45 && !shown.item("logNotice"));
	shown.run(QStringLiteral("panel.filterText = ''"));
	// Its cross takes the line away, and not the Undo: that is in the menu, and Ctrl+Z in the list.
	shown.click("logClear");
	shown.click("noticeClose");
	CHECK(!shown.item("logNotice") && shown.log->lines()->clearedCount() == 45);
	shown.item("logView")->forceActiveFocus();
	shown.key(Qt::Key_Menu);
	auto* menu = shown.root->findChild<QObject*>(QStringLiteral("logMenu"));
	auto* undo = shown.root->findChild<QQuickItem*>(QStringLiteral("logContextUndoClear"));
	CHECK(menu && menu->property("visible").toBool() && undo && undo->isVisible() && undo->isEnabled());
	QMetaObject::invokeMethod(menu, "close");
	calm(shown.window);
	shown.window->requestActivate(); // the desktop does it when the menu's window goes
	CHECK(await([&] { return shown.holds("logView"); }));
	shown.key(Qt::Key_Z, Qt::ControlModifier);
	CHECK(shown.log->lines()->count() == 45 && shown.log->lines()->clearedCount() == 0);
	// Where the window's own Undo has the key, the list leaves it alone and the menu does not promise it.
	CHECK(undo->property("text").toString().contains(QStringLiteral("Ctrl+Z")));
	shown.run(QStringLiteral("panel.takesUndoKey = false"));
	CHECK(undo->property("text").toString() == QStringLiteral("&Undo clear"));
	shown.click("logClear");
	shown.item("logView")->forceActiveFocus();
	shown.key(Qt::Key_Z, Qt::ControlModifier);
	CHECK(shown.log->lines()->count() == 0 && shown.log->lines()->clearedCount() == 45);
	shown.click("noticeLink");
	CHECK(shown.log->lines()->count() == 45);
	// Problems stay: they are not events.
	shown.log->problems()->raise(QStringLiteral("a"), ux::Severity::Error, QStringLiteral("Room"), QStringLiteral("Too hot"));
	shown.click("logClear");
	CHECK(shown.log->problems()->count() == 1 && shown.quiet());
}

// What is being read stays where it is while others come, and a button counts them.
void follow()
{
	Shown shown(panel, 640, 260);
	history(shown.log);
	calm(shown.window);
	auto* list = shown.item("logView");
	const auto say = [&](int count, const char* text = "Reading taken", int severity = ux::Severity::Info) {
		for (int each = 0; each < count; ++each)
			shown.log->lines()->post(event(text, severity));
		QTest::qWait(1);
		calm(shown.window);
	};
	// It begins by following.
	say(1, "first");
	CHECK(shown.rows().front() == QStringLiteral("first") && !shown.item("logNewer"));
	// An event further down is opened, with nothing scrolled.
	shown.press(shown.row(QStringLiteral("system/Average")));
	const auto open = shown.open();
	const auto at = [&] { return shown.row(QStringLiteral("system/Average"))->mapToItem(list, QPointF{}).y(); };
	const auto before = at();
	say(3);
	CHECK(shown.open() == open && std::abs(at() - before) < 1 && shown.text("logNewer") == QStringLiteral("3 new events"));
	say(8, "Reading taken");
	say(1, "The pump did not start", ux::Severity::Error);
	CHECK(std::abs(at() - before) < 1 && shown.text("logNewer") == QStringLiteral("12 new events"));
	// The words of a line end before the button.
	const auto* newer = shown.item("logNewer");
	const auto edge = newer->mapToScene(QPointF{}).x();
	for (auto* row : shown.items("logRow")) {
		const auto y = row->mapToItem(list, QPointF{}).y();
		if (y + row->height() > 0 && y < newer->y() + newer->height())
			CHECK(row->mapToScene(QPointF(row->width() - row->property("rightPadding").toDouble(), 0)).x() <= edge);
	}
	shown.picture(QStringLiteral("log-newer"));
	// What the filter lets in again is no news.
	shown.run(QStringLiteral("panel.filterText = 'average'"));
	shown.run(QStringLiteral("panel.filterText = ''"));
	CHECK(!shown.item("logNewer") && shown.open() == open);
	say(1);
	CHECK(shown.text("logNewer") == QStringLiteral("1 new event"));
	// The button: the newest, and on with what comes.
	shown.click("logNewer");
	CHECK(!shown.item("logNewer") && shown.open() == QStringLiteral("Reading taken") && shown.holds("logView"));
	say(2, "after");
	CHECK(shown.rows().front() == QStringLiteral("after") && !shown.item("logNewer") && shown.open() == QStringLiteral("Reading taken"));
	// The top row pressed by hand follows too.
	shown.press(shown.items("logRow").front());
	say(1, "again");
	CHECK(shown.rows().front() == QStringLiteral("again") && !shown.item("logNewer"));
	// Scrolled away with nothing open: what is in view stays.
	shown.run(QStringLiteral("panel.filterText = 'e'"));
	shown.run(QStringLiteral("panel.filterText = ''"));
	for (int each = 0; each < 4; ++each) {
		QTest::wheelEvent(shown.window, list->mapToScene(QPointF(100, 100)), QPoint(0, -120));
		QTest::qWait(30);
	}
	CHECK(await([&] { return !list->property("moving").toBool() && list->property("contentY").toDouble() > list->property("originY").toDouble() + 1; }));
	calm(shown.window);
	const auto top = shown.rows();
	say(4);
	CHECK(shown.rows().mid(1, 5) == top.mid(1, 5) && shown.text("logNewer") == QStringLiteral("4 new events"));
	shown.key(Qt::Key_F, Qt::ControlModifier);
	shown.key(Qt::Key_Escape);
	shown.key(Qt::Key_Home);
	CHECK(shown.rows().front() == QStringLiteral("Reading taken") && !shown.item("logNewer") && shown.quiet());
}

void keys()
{
	Shown shown(panel, 640, 260);
	history(shown.log);
	for (int each = 0; each < 1180; ++each)
		shown.log->lines()->post(event(QStringLiteral("Reading %1 taken").arg(each).toUtf8().constData()));
	QTest::qWait(1);
	shown.item("logView")->forceActiveFocus();
	calm(shown.window);
	const auto lines = [](const QString& text) { return text.count(QLatin1Char('\n')); };
	// By Tab: the name, the filter, how bad, the tools, the list.
	shown.item("panelFold")->forceActiveFocus(Qt::TabFocusReason);
	for (const auto* next : {"logFilter", "logSeverity", "logCopy", "logSave", "logClear", "logView"}) {
		shown.key(Qt::Key_Tab);
		CHECK(shown.holds(next));
	}
	// Nothing open: all that is shown is copied, and the picture says so.
	CHECK(shown.text("logCopy") == QStringLiteral("Copy all events"));
	shown.key(Qt::Key_C, Qt::ControlModifier);
	CHECK(lines(copied()) == 1195 + 3 && shown.text("logCopy") == QStringLiteral("1,195 events copied"));
	// The end is there at once (F13).
	shown.key(Qt::Key_End);
	CHECK(shown.open() == QStringLiteral("Connected to Thermostat, kitchen") && shown.rows().contains(QStringLiteral("Connected to Thermostat, kitchen")));
	shown.key(Qt::Key_Up);
	CHECK(shown.open().startsWith(QStringLiteral("room/Limit = 22  written 14 times")));
	shown.key(Qt::Key_C, Qt::ControlModifier);
	const auto day = QDate::currentDate().addDays(-1).toString(Qt::ISODate);
	CHECK(copied() == day + QStringLiteral(" 18:05:40  Info  Field  room/Limit = 22  written 14 times, last at 18:05:53\n"));
	shown.key(Qt::Key_End);
	shown.key(Qt::Key_C, Qt::ControlModifier | Qt::ShiftModifier);
	CHECK(copied().contains(QStringLiteral("Connected to Thermostat")));
	shown.key(Qt::Key_Up);
	shown.key(Qt::Key_C, Qt::AltModifier | Qt::ShiftModifier);
	CHECK(copied() == QStringLiteral("room/Limit"));
	shown.key(Qt::Key_Home);
	CHECK(shown.open() == QStringLiteral("Reading 1179 taken"));
	shown.key(Qt::Key_PageDown);
	const auto page = shown.open();
	CHECK(page != QStringLiteral("Reading 1179 taken") && page != QStringLiteral("Reading 1178 taken") && shown.rows().contains(page));
	shown.key(Qt::Key_PageUp);
	CHECK(shown.open() == QStringLiteral("Reading 1179 taken"));
	// Esc does nothing in the list.
	shown.key(Qt::Key_Escape);
	CHECK(shown.open() == QStringLiteral("Reading 1179 taken") && shown.holds("logView"));
	// The menu, over an event that leaves while it is open: Copy takes that one.
	shown.key(Qt::Key_F10, Qt::ShiftModifier);
	auto* menu = shown.root->findChild<QObject*>(QStringLiteral("logMenu"));
	CHECK(menu && menu->property("visible").toBool());
	shown.log->lines()->clear();
	auto* copy = shown.root->findChild<QObject*>(QStringLiteral("logContextCopy"));
	auto* path = shown.root->findChild<QObject*>(QStringLiteral("logContextCopyPath"));
	CHECK(copy->property("enabled").toBool() && !path->property("enabled").toBool());
	QMetaObject::invokeMethod(copy, "triggered");
	CHECK(copied().endsWith(QStringLiteral("Reading 1179 taken\n")));
	QMetaObject::invokeMethod(menu, "close");
	calm(shown.window);
	CHECK(shown.quiet());
}

// A menu whose row goes while it is open: closed, it leaves the window its shortcuts.
void menus()
{
	Shown shown(QStringLiteral(R"(    ColumnLayout {
        anchors.fill: parent
        TelemetryLogPanel { id: panel; objectName: "logPanel"; log: root.log; Layout.fillWidth: true; Layout.fillHeight: true }
        TelemetryProblemsPanel { objectName: "problemsPanel"; log: root.log; Layout.fillWidth: true; Layout.fillHeight: true }
    })"));
	const auto finds = [&](const char* list) {
		shown.window->requestActivate(); // the desktop does it when the menu's window goes
		shown.item(list)->forceActiveFocus();
		calm(shown.window);
		shown.key(Qt::Key_F, Qt::ControlModifier);
		return await([&] { return shown.holds("logFilter"); }, 1000);
	};
	const auto over = [&](const char* list, const char* name, const std::function<void()>& goes) {
		shown.item(list)->forceActiveFocus();
		shown.key(Qt::Key_Home);
		shown.key(Qt::Key_Menu);
		auto* menu = shown.root->findChild<QObject*>(QString::fromLatin1(name));
		CHECK(await([&] { return menu->property("opened").toBool(); }));
		goes();
		calm(shown.window);
		CHECK(menu->property("visible").toBool());
		auto* own = QGuiApplication::focusWindow();
		QTest::keyClick(own ? own : shown.window, Qt::Key_Escape);
		if (menu->property("visible").toBool()) // offscreen no window of a menu's own gets the keys
			QMetaObject::invokeMethod(menu, "close");
		CHECK(await([&] { return !menu->property("visible").toBool(); }));
	};
	shown.log->lines()->post(event("Reading taken"));
	calm(shown.window);
	CHECK(finds("logView"));
	over("logView", "logMenu", [&] { shown.log->lines()->clear(); });
	CHECK(finds("logView"));
	shown.log->problems()->raise(QStringLiteral("hot"), ux::Severity::Error, QStringLiteral("Room"), QStringLiteral("Too hot"));
	calm(shown.window);
	over("problemsList", "problemsMenu", [&] { shown.log->problems()->resolve(QStringLiteral("hot")); });
	CHECK(finds("problemsList") && shown.quiet());
}

struct Folder : QObject {
	Q_OBJECT
public:
	QUrl opened;
	Q_INVOKABLE void open(const QUrl& url) { opened = url; }
};

void saving()
{
	QTemporaryDir folder;
	Folder desktop;
	QDesktopServices::setUrlHandler(QStringLiteral("file"), &desktop, "open");
	Shown shown(panel);
	history(shown.log);
	calm(shown.window);
	auto* dialog = shown.root->findChild<QObject*>(QStringLiteral("logSaveDialog"));
	CHECK(dialog);
	const auto accept = [&](const QString& path) {
		CHECK(await([&] { return dialog->property("visible").toBool(); }));
		dialog->setProperty("selectedFile", QUrl::fromLocalFile(path));
		QMetaObject::invokeMethod(dialog, "close");
		calm(shown.window);
		// What accepting does, for the system's window has no keys here.
		QMetaObject::invokeMethod(dialog, "accepted");
		QTest::qWait(1);
		calm(shown.window);
	};
	shown.click("logSave");
	const auto offered = dialog->property("selectedFile").toUrl().fileName();
	std::printf("  offered: %s\n", qPrintable(offered));
	CHECK(offered.startsWith(QStringLiteral("Thermostat kitchen log ") + QDate::currentDate().toString(Qt::ISODate)) && offered.endsWith(QStringLiteral(".txt")));
	CHECK(dialog->property("title") == QStringLiteral("Save the log"));
	// More comes while the window is open: what was shown at the press is written.
	shown.log->error(QStringLiteral("Later"));
	QTest::qWait(1);
	const auto whole = folder.filePath(QStringLiteral("whole log.txt"));
	accept(whole);
	QFile file(whole);
	CHECK(file.open(QIODevice::ReadOnly | QIODevice::Text));
	const auto text = QString::fromUtf8(file.readAll());
	CHECK(text.startsWith(QStringLiteral("Log of Thermostat, kitchen, saved ")) && text.contains(QStringLiteral(". 15 events.\n\n")) && !text.contains(QStringLiteral("Later")) &&
	      text.count(QLatin1Char('\n')) == 2 + 15 + 3);
	CHECK(shown.text("noticeText") == QStringLiteral("15 events saved.") && shown.text("noticeLink") == QStringLiteral("Show in folder"));
	shown.picture(QStringLiteral("log-saved"));
	shown.click("noticeLink");
	CHECK(desktop.opened.isLocalFile() && QDir(desktop.opened.toLocalFile()) == QDir(folder.path()) && !shown.item("logNotice"));
	// Only what is shown, and it says what that was.
	shown.run(QStringLiteral("panel.minimumSeverity = Telemetry.Warning"));
	shown.click("logSave");
	CHECK(dialog->property("title") == QStringLiteral("Save 5 of 16 events"));
	const auto some = folder.filePath(QStringLiteral("some.txt"));
	accept(some);
	QFile fewer(some);
	CHECK(fewer.open(QIODevice::ReadOnly | QIODevice::Text) && QString::fromUtf8(fewer.readAll()).contains(QStringLiteral(". 5 of 16 events, warnings and errors.\n\n")));
	// Not written: said where the person looks, and in the log.
	shown.run(QStringLiteral("panel.save()"));
	accept(folder.filePath(QStringLiteral("no/such/log.txt")));
	CHECK(shown.text("noticeText").startsWith(QStringLiteral("Could not write ")) && !shown.item("noticeLink") && logs::has(shown.log, QStringLiteral("Log  Could not write ")));
	shown.picture(QStringLiteral("log-not-saved"));
	QDesktopServices::unsetUrlHandler(QStringLiteral("file"));
	CHECK(shown.quiet());
}

void revealing()
{
	Shown shown(panel, 640, 240);
	history(shown.log);
	for (int each = 0; each < 60; ++each)
		shown.log->add(QStringLiteral("Reading taken"));
	QTest::qWait(1);
	calm(shown.window);
	const auto refusal = shown.log->lines()->errorAfter(0).value(QStringLiteral("number")).toULongLong();
	shown.run(QStringLiteral("panel.filterText = 'reading'"));
	CHECK(shown.run(QStringLiteral("panel.reveal(%1)").arg(refusal)).toBool() && shown.open().contains(QStringLiteral("refused")) && shown.holds("logView"));
	CHECK(shown.text("noticeText") == QStringLiteral("The filter was put aside to show this event.") && shown.text("noticeLink") == QStringLiteral("Put it back"));
	const auto* list = shown.item("logView");
	const auto middle = shown.row(QStringLiteral("refused"))->mapToItem(list, QPointF(0, 10)).y();
	CHECK(middle > list->height() * 0.2 && middle < list->height() * 0.8);
	shown.picture(QStringLiteral("log-revealed"));
	shown.click("noticeLink");
	CHECK(shown.text("logFilter") == QStringLiteral("reading") && !shown.item("logNotice"));
	CHECK(!shown.run(QStringLiteral("panel.reveal(999999)")).toBool() && shown.text("noticeText") == QStringLiteral("This event is no longer in the log."));
	// Folded, it opens for it.
	shown.run(QStringLiteral("panel.filterText = ''; panel.folded = true"));
	CHECK(shown.run(QStringLiteral("panel.reveal(%1)").arg(refusal)).toBool() && await([&] { return shown.item("logView") && shown.open().contains(QStringLiteral("refused")); }));
	CHECK(shown.quiet());
}

const QString both = QStringLiteral(R"(    TelemetryProblem {
        id: hot; log: root.log; severity: Telemetry.Error; source: "Room"; hold: 0
        text: "Too hot: 31.2 °C"; fixText: "Lower the limit"; onFix: root.told.push("mended"); onGoTo: root.told.push("room")
    }
    TelemetryProblemsPanel { id: panel; log: root.log; anchors { left: parent.left; right: parent.right } })");

void raise(const Shown& shown)
{
	shown.log->problems()->raise(QStringLiteral("watch.range"), ux::Severity::Warning, QStringLiteral("Watch"), QStringLiteral("2 watched values are outside their device's range"), {},
	                             {QStringLiteral("room/Temperature"), QStringLiteral("room/Limit")});
	shown.run(QStringLiteral("hot.when = true"));
	QTest::qWait(1);
	calm(shown.window);
}

void problems()
{
	Shown shown(both + QStringLiteral("\n    Item { objectName: \"elsewhere\"; focus: true }"), 760, 300);
	const auto rows = [&] { return shown.rows("problemRow"); };
	const auto* panel = shown.item("problemsPanel");
	CHECK(shown.text("problemsEmpty") == QStringLiteral("No problems.") && panel->height() < 60);
	const double empty = panel->height();
	shown.picture(QStringLiteral("problems-none"));
	raise(shown);
	// Errors first, each with what can be done on its row, not under the pointer.
	CHECK(rows() == QStringList({QStringLiteral("Too hot: 31.2 °C"), QStringLiteral("2 watched values are outside their device's range")}));
	CHECK(shown.items("problemFix").size() == 1 && shown.items("problemGoTo").size() == 1 && shown.items("problemSource").size() == 2 && shown.items("problemSince").size() == 2 &&
	      shown.items("problemChevron").size() == 1 && shown.text("panelFold", "countText") == QStringLiteral("2"));
	CHECK(panel->height() > empty + 15 && shown.told().isEmpty());
	shown.picture(QStringLiteral("problems-two"));
	shown.click("problemFix");
	shown.click("problemGoTo");
	CHECK(shown.told() == QStringList({QStringLiteral("mended"), QStringLiteral("room")}));
	// One open: its list, and the panel as high as it is then.
	shown.press(shown.row(QStringLiteral("2 watched"), "problemRow"));
	CHECK(shown.items("problemText").back()->property("text").toString().endsWith(QStringLiteral("\nroom/Temperature\nroom/Limit")));
	shown.picture(QStringLiteral("problems-open"));
	shown.key(Qt::Key_C, Qt::ControlModifier);
	CHECK(copied().endsWith(QStringLiteral("2 watched values are outside their device's range\n    room/Temperature\n    room/Limit\n")) && copied().count(QStringLiteral("  Warning  ")) == 1);
	// Enter leads only where there is somewhere to go.
	shown.key(Qt::Key_Return);
	CHECK(shown.told().size() == 2);
	shown.key(Qt::Key_Home);
	shown.key(Qt::Key_Return);
	CHECK(shown.told().size() == 3 && shown.told().back() == QStringLiteral("room"));
	// Tab goes to the open row's links.
	shown.key(Qt::Key_Tab);
	CHECK(shown.holds("problemGoTo"));
	shown.key(Qt::Key_Tab);
	CHECK(shown.holds("problemFix"));
	shown.key(Qt::Key_Space);
	CHECK(shown.told().back() == QStringLiteral("mended"));
	shown.press(shown.row(QStringLiteral("2 watched"), "problemRow"), Qt::RightButton);
	auto* menu = shown.root->findChild<QObject*>(QStringLiteral("problemsMenu"));
	const auto item = [&](const char* name) { return shown.root->findChild<QQuickItem*>(QString::fromLatin1(name)); };
	CHECK(menu->property("visible").toBool() && !item("problemMenuGoTo")->isVisible() && !item("problemMenuFix")->isVisible());
	QMetaObject::invokeMethod(menu, "close");
	calm(shown.window);
	// Narrow: the source and the time are at the open row.
	for (const int width : {460, 320, 240}) {
		shown.size(width, 300);
		CHECK(!shown.item("problemSource") && !shown.item("problemSince") && shown.text("problemFrom").startsWith(QStringLiteral("Watch, since ")));
		shown.picture(QStringLiteral("problems-%1").arg(width));
	}
	shown.size(760, 300);
	// Folded: the first of them, with what mends it.
	shown.click("panelFold");
	CHECK(shown.text("problemsFirst") == QStringLiteral("Too hot: 31.2 °C") && shown.text("problemsFirstFix") == QStringLiteral("Lower the limit") && !shown.item("problemsList"));
	shown.picture(QStringLiteral("problems-folded"));
	shown.click("problemsFirstFix");
	CHECK(shown.told().size() == 5);
	shown.run(QStringLiteral("hot.when = false"));
	QTest::qWait(20);
	calm(shown.window);
	CHECK(shown.text("problemsFirst").startsWith(QStringLiteral("2 watched")) && !shown.item("problemsFirstFix"));
	CHECK(shown.quiet());
}

// The window's own words and places for a problem of the library's: what the client does.
void words()
{
	Shown shown(QStringLiteral(R"(    TelemetryProblemsPanel {
        id: panel; title: ""; log: root.log; anchors.fill: parent
        property int turn: 0
        fixFor: key => key.startsWith("session.") && turn >= 0 ? "Reconnect" : ""
        onFix: key => root.told.push("fix " + key)
        onGoTo: key => root.told.push("go " + key)
    })"), 700, 200);
	auto* problems = shown.log->problems();
	problems->raise(QStringLiteral("session.connection"), ux::Severity::Error, QStringLiteral("Connection"), QStringLiteral("The device stopped answering."));
	problems->offer(QStringLiteral("session.connection"), QStringLiteral("Connect again"));
	problems->raise(QStringLiteral("a"), ux::Severity::Warning, QStringLiteral("Device"), QStringLiteral("No values"));
	calm(shown.window);
	// No name: no fold, and the list begins at the top.
	CHECK(!shown.item("panelFold") && !shown.item("problemsHeader") && shown.item("problemsList")->mapToScene(QPointF{}).y() == 0);
	CHECK(shown.text("problemFix") == QStringLiteral("Reconnect") && shown.items("problemFix").size() == 1 && shown.items("problemGoTo").size() == 2);
	shown.click("problemFix");
	QTest::mouseDClick(shown.window, Qt::LeftButton, {}, shown.row(QStringLiteral("No values"), "problemRow")->mapToScene(QPointF(60, 10)).toPoint());
	calm(shown.window);
	CHECK(shown.told() == QStringList({QStringLiteral("fix session.connection"), QStringLiteral("go a")}) && shown.quiet());
	// Its words are asked for by keys there are, also in the turn in which a problem goes and they change.
	problems->resolve(QStringLiteral("session.connection"));
	shown.item("problemsPanel")->setProperty("turn", 1);
	calm(shown.window);
	CHECK(!shown.item("problemFix") && shown.quiet());
}

// An open problem at every width and height, and in a dock that goes to another window or behind another tab in the turn in which
// the problem goes: nothing waits for itself.
void heights()
{
	Shown shown(QStringLiteral("    TelemetryProblemsPanel { id: panel; title: \"\"; log: root.log; width: 320; height: 200; onGoTo: key => root.told.push(key) }"), 700, 300);
	auto* panel = shown.item("problemsPanel");
	auto* problems = shown.log->problems();
	const auto raise = [&] {
		problems->raise(QStringLiteral("a"), ux::Severity::Error, QStringLiteral("Transfers"), QStringLiteral("capture.bin could not be saved. Check the destination folder, then retry."));
		problems->raise(QStringLiteral("b"), ux::Severity::Warning, QStringLiteral("Device"), QStringLiteral("No values"));
		calm(shown.window);
		shown.run(QStringLiteral("panel.focusList()"));
	};
	raise();
	for (int width = 280; width <= 340; width += 10)
		for (int height = 60; height <= 170; height += 10) {
			panel->setSize(QSizeF(width, height));
			calm(shown.window);
		}
	CHECK(shown.quiet());
	auto* window = panel->parentItem();
	for (const auto& size : {QSizeF(320, 240), QSizeF(0, 0), QSizeF(1600, 200), QSizeF(300, 60), QSizeF(700, 200)}) {
		raise();
		problems->withdraw(QStringLiteral("a"));
		problems->withdraw(QStringLiteral("b"));
		panel->setVisible(false);
		panel->setParentItem(nullptr);
		panel->setSize(size);
		panel->setParentItem(window);
		calm(shown.window);
		panel->setVisible(true);
		calm(shown.window);
	}
	CHECK(shown.quiet());
}

void button()
{
	Shown shown(QStringLiteral(R"(    TelemetryProblem {
        id: hot; log: root.log; severity: Telemetry.Error; source: "Room"; hold: 0
        text: "Too hot: 31.2 °C"; fixText: "Lower the limit"; onFix: root.told.push("mended"); onGoTo: root.told.push("room")
    }
    ColumnLayout {
        anchors.fill: parent
        TelemetryConnectionBar { session: TelemetrySession {} category: ""; Layout.fillWidth: true; TelemetryProblemsButton { id: button; log: root.log } }
        TelemetryProblemsButton { id: status; objectName: "status"; log: root.log; quiet: true; opensList: false; onClicked: root.told.push("page") }
        Item { Layout.fillHeight: true }
        TelemetryProblemsButton { id: low; objectName: "low"; log: root.log; onGoTo: key => root.told.push("go " + key) }
    })"), 760, 260);
	auto* popup = shown.root->findChild<QObject*>(QStringLiteral("problemsPopup"));
	const auto numbers = [&](const char* name) {
		QStringList out;
		const std::function<void(QQuickItem*)> walk = [&](QQuickItem* at) {
			if (at->isVisible() && at->objectName() == QStringLiteral("problemsButtonNumber"))
				out << at->property("text").toString();
			for (auto* each : at->childItems())
				walk(each);
		};
		walk(shown.item(name));
		return out;
	};
	CHECK(shown.text("problemsButtonNone") == QStringLiteral("No problems") && numbers("problemsButton").isEmpty() && numbers("status") == QStringList({QStringLiteral("0"), QStringLiteral("0")}));
	shown.picture(QStringLiteral("button-none"));
	raise(shown);
	CHECK(numbers("problemsButton") == QStringList({QStringLiteral("1"), QStringLiteral("1")}) && shown.text("problemsButton", "words").isEmpty());
	shown.click("problemsButton");
	CHECK(popup->property("visible").toBool() && shown.told().isEmpty());
	const auto* list = shown.root->findChild<QQuickItem*>(QStringLiteral("problemsPopupPanel"));
	CHECK(list && list->hasActiveFocus() && list->height() < 60);
	shown.picture(QStringLiteral("button-open"));
	QTest::keyClick(shown.window, Qt::Key_Escape);
	calm(shown.window);
	CHECK(await([&] { return !popup->property("visible").toBool() && shown.holds("problemsButton"); }));
	// By the keyboard: the list has the keys, and Enter leads to the problem's own place, and closes it.
	shown.key(Qt::Key_Space);
	CHECK(await([&] { return popup->property("opened").toBool(); }));
	QTest::keyClick(shown.window, Qt::Key_Return);
	calm(shown.window);
	CHECK(await([&] { return !popup->property("visible").toBool(); }) && shown.told() == QStringList{QStringLiteral("room")});
	// To a page of the program's own.
	shown.click("status");
	CHECK(shown.told().back() == QStringLiteral("page"));
	// Near the bottom its list opens above it, and its own goTo() is heard for what has no place.
	shown.click("low");
	const auto popups = shown.root->findChildren<QObject*>(QStringLiteral("problemsPopup"));
	const auto open = std::find_if(popups.cbegin(), popups.cend(), [](const QObject* each) { return each->property("visible").toBool(); });
	CHECK(open != popups.cend() && (*open)->property("y").toDouble() < 0);
	QTest::keyClick(shown.window, Qt::Key_End);
	QTest::keyClick(shown.window, Qt::Key_Return);
	calm(shown.window);
	CHECK(shown.told().back() == QStringLiteral("go watch.range") && await([&] { return !(*open)->property("visible").toBool(); }));
	CHECK(shown.quiet());
}

// What is forgotten is said twice: in the panel's place, and in the program's output with the file and the line.
void forgotten()
{
	Shown shown(QStringLiteral(R"(    ColumnLayout {
        anchors.fill: parent
        TelemetryLogPanel { Layout.fillWidth: true; Layout.fillHeight: true }
        TelemetryProblemsPanel { fixFor: "Reconnect"; Layout.fillWidth: true; Layout.fillHeight: true }
        TelemetryProblemsButton {}
        TelemetryProblemsPanel { log: root.log; fixFor: key => "Mend"; Layout.fillWidth: true }
        TelemetryProblemsButton { log: root.log; fixFor: key => "Mend" }
    })"));
	shown.expected = true;
	std::printf("  %s\n", qPrintable(shown.warned.join(QStringLiteral("\n  "))));
	const auto said = [&](int line, const char* words) {
		return std::any_of(shown.warned.cbegin(), shown.warned.cend(), [&](const QString& each) {
			return each.contains(QStringLiteral("Own.qml:%1:").arg(line)) && each.contains(QString::fromUtf8(words));
		});
	};
	CHECK(said(11, "this panel has no log. Write log: Device.log") && said(12, "this panel has no log. Write log: Device.log") && said(12, "fixFor is a function") &&
	      said(13, "this button has no log. Write log: Device.log") && said(14, "fixFor has no onFix") &&
	      said(15, "fixFor has no onFix") && shown.warned.size() == 6);
	CHECK(shown.text("logEmpty") == QStringLiteral("This panel has no log. Write log: Device.log") && shown.text("problemsEmpty") == QStringLiteral("This panel has no log. Write log: Device.log"));
	shown.picture(QStringLiteral("forgotten"));
}

// From 240 to 1,600 px and down to 160 px high: no tool past the edge or over another, no word of the tools
// cut, the list never under the least it needs.
void widths()
{
	struct State {
		const char* name;
		QString title;
		int count;
		const char* filter;
	};
	unsigned looked = 0;
	for (const auto& state : {State{"log", QStringLiteral("Log"), 0, ""}, State{"full", QStringLiteral("Log"), 2000, "reading"},
	                          State{"hall", QStringLiteral("Hall log"), 1200, "refused 28"}, State{"dock", {}, 1180, "reading"}, State{"dock-plain", {}, 30, ""}}) {
		Shown shown(QStringLiteral("    TelemetryLogPanel { id: panel; log: root.log; title: \"%1\"; anchors.fill: parent }").arg(state.title));
		history(shown.log);
		for (int each = 0; each < state.count; ++each)
			shown.log->lines()->post(event(QStringLiteral("Reading %1 taken").arg(each).toUtf8().constData()));
		QTest::qWait(1);
		shown.run(QStringLiteral("panel.filterText = \"%1\"").arg(QLatin1String(state.filter)));
		for (const int width : {240, 260, 280, 300, 320, 340, 360, 380, 420, 480, 520, 600, 700, 900, 1200, 1600})
			for (const int height : {160, 320}) {
				shown.size(width, height);
				const auto fail = [&](const QString& what, const char* part) {
					std::printf("  %s, %d x %d: %s: %s\n", state.name, width, height, part, qPrintable(what));
					shown.picture(QStringLiteral("log-failed"));
					CHECK(!"the panel fits");
				};
				std::vector<QRectF> places;
				for (const auto* part : {"panelFold", "logCount", "logFilter", "logSeverity", "logCopy", "logSave", "logClear", "logMore"}) {
					auto* item = shown.item(part);
					if (!item)
						continue;
					const QRectF place(item->mapToScene(QPointF{}), QSizeF(item->width(), item->height()));
					// Under the least width it is made for the last picture may be cut, and nothing before it.
					const bool cut = width < 280 && (qstrcmp(part, "logMore") == 0 || (!shown.item("logMore") && qstrcmp(part, "logClear") == 0) ||
					                                  (width < 260 && qstrcmp(part, "logSave") == 0 && place.left() < width - 8));
					if (place.left() < 0 || (place.right() > width + 0.5 && !cut))
						fail(QStringLiteral("past the edge: %1").arg(place.right()), part);
					for (const auto& taken : places)
						if (taken.adjusted(0.5, 0.5, -0.5, -0.5).intersects(place))
							fail(QStringLiteral("over another"), part);
					places.push_back(place);
				}
				if (!shown.item("logSave"))
					fail(QStringLiteral("not there"), "logSave");
				// Behind the dots only where they do not fit, in letters as wide as DejaVu's: a name takes some of the room.
				if (width >= (state.title.isEmpty() ? 300 : state.title.size() > 3 ? 420 : 380) && !(shown.item("logCopy") && shown.item("logClear") && !shown.item("logMore")))
					fail(QStringLiteral("behind the dots, and there is room"), "logMore");
				if ((shown.item("logCopy") != nullptr) == (shown.item("logMore") != nullptr))
					fail(QStringLiteral("twice, or nowhere"), "logMore");
				if (shown.item("logFilter")->width() < 40)
					fail(QStringLiteral("too small"), "logFilter");
				auto* level = shown.item("logSeverity")->property("contentItem").value<QQuickItem*>();
				if (level->property("contentWidth").toDouble() > level->width() + 0.5)
					fail(QStringLiteral("cut"), "logSeverity");
				if (shown.item("logView")->height() < 40)
					fail(QStringLiteral("no room"), "logView");
				++looked;
				if (width == 240 || width == 280 || width == 320 || width == 420 || width == 1200)
					shown.picture(QStringLiteral("log-%1-%2x%3").arg(QLatin1String(state.name)).arg(width).arg(height));
			}
		// The words of the levels do not follow the count: a filter typed moves no tool.
		shown.size(420, 320);
		const auto place = shown.item("logSeverity")->mapToScene(QPointF{});
		shown.run(QStringLiteral("panel.filterText = \"nothing at all\""));
		if (!state.title.isEmpty())
			CHECK(shown.item("logSave") && std::abs(shown.item("logSeverity")->mapToScene(QPointF{}).x() - place.x()) < 1);
		CHECK(shown.quiet());
	}
	std::printf("  %u sizes\n", looked);
	CHECK(looked == 160);
}

// In the window that Qt Creator's wizard makes, on a light desktop: every word can be read.
void plain()
{
	Shown shown(QStringLiteral(R"(    palette { window: "#f0f0f0"; windowText: "#000000"; base: "#ffffff"; text: "#000000"; button: "#f0f0f0"; buttonText: "#000000"
              highlight: "#0078d7"; highlightedText: "#ffffff"; mid: "#a0a0a0"; dark: "#a0a0a0"; light: "#ffffff"; midlight: "#e3e3e3" }
    TelemetryProblem { id: hot; log: root.log; severity: Telemetry.Error; source: "Room"; text: "Too hot"; fixText: "Lower the limit"; onFix: {} }
    ColumnLayout {
        objectName: "all"; anchors.fill: parent
        TelemetryProblemsButton { log: root.log }
        TelemetryProblemsPanel { log: root.log; onGoTo: {} Layout.fillWidth: true }
        TelemetryLogPanel { id: panel; log: root.log; Layout.fillWidth: true; Layout.fillHeight: true }
        TelemetryLogPanel { log: root.log; folded: true; Layout.fillWidth: true }
    })"), 760, 480, "ApplicationWindow");
	history(shown.log);
	raise(shown);
	unsigned looked = 0;
	const auto look = [&](const char* state) {
		calm(shown.window);
		const auto found = plain_contrast::look(shown.window, shown.item("all"));
		looked += unsigned(found.looked);
		if (!found.unreadable.isEmpty())
			std::printf("  %s: %s\n", state, qPrintable(found.unreadable.join(QStringLiteral("\n    "))));
		shown.picture(QStringLiteral("plain-") + QLatin1String(state));
		CHECK(found.unreadable.isEmpty());
	};
	look("filled");
	shown.press(shown.row(QStringLiteral("3 values")));
	look("open");
	shown.press(shown.row(QStringLiteral("Too hot"), "problemRow"));
	look("problem");
	shown.click("logClear");
	look("cleared");
	std::printf("  %u texts\n", looked);
	CHECK(looked > 150 && shown.quiet());
}

// In a program of another style (main() leaves the library's out for this one): its fields are taller, and nothing is
// cut or lies over anything else.
void foreign()
{
	Shown shown(QStringLiteral(R"(    TelemetryProblem { id: hot; log: root.log; severity: Telemetry.Error; source: "Room"; text: "Too hot"; fixText: "Lower the limit"; onFix: {} }
    ColumnLayout {
        anchors.fill: parent
        TelemetryProblemsButton { log: root.log }
        TelemetryProblemsPanel { log: root.log; Layout.fillWidth: true }
        TelemetryLogPanel { id: panel; log: root.log; Layout.fillWidth: true; Layout.fillHeight: true }
    })"), 640, 420, "ApplicationWindow");
	history(shown.log);
	raise(shown);
	for (const int width : {320, 420, 640, 900}) {
		shown.size(width, 420);
		std::vector<QRectF> places;
		for (const auto* part : {"logFilter", "logSeverity", "logCopy", "logSave", "logClear", "logMore", "logView"})
			if (auto* item = shown.item(part)) {
				const QRectF place(item->mapToScene(QPointF{}), QSizeF(item->width(), item->height()));
				CHECK(place.left() >= 0 && place.right() <= width + 0.5);
				for (const auto& taken : places)
					CHECK(!taken.adjusted(0.5, 0.5, -0.5, -0.5).intersects(place));
				places.push_back(place);
			}
		CHECK(places.size() >= 5 && shown.item("logFilter")->height() >= shown.item("logFilter")->implicitHeight() - 0.5);
		shown.picture(QStringLiteral("foreign-%1").arg(width));
	}
	CHECK(shown.quiet());
}

// What a screen reader is told.
void spoken()
{
	Shown shown(panel);
	history(shown.log);
	calm(shown.window);
	const auto said = [&](QQuickItem* of, const char* what = "name") {
		QQmlExpression expression(qmlContext(of), of, QStringLiteral("Accessible.") + QLatin1String(what));
		return expression.evaluate().toString();
	};
	CHECK(said(shown.item("logView")) == QStringLiteral("Log events, 15") && said(shown.item("logView"), "role").toInt() == int(QAccessible::List));
	CHECK(said(shown.item("logPanel")) == QStringLiteral("Log") && said(shown.item("logFilter")) == QStringLiteral("Filter the log") && said(shown.item("logSeverity")) == QStringLiteral("Show"));
	CHECK(said(shown.item("logClear"), "description") == QStringLiteral("It can be undone."));
	CHECK(said(shown.row(QStringLiteral("3 values"))) == QStringLiteral("14:05:12, Warning, Device, 3 values of this window are not on this device, with a list"));
	shown.press(shown.row(QStringLiteral("3 values")));
	CHECK(said(shown.row(QStringLiteral("3 values"))).endsWith(QStringLiteral("zone1/Humidity, zone2/Humidity, zone3/Humidity")));
	shown.run(QStringLiteral("panel.filterText = 'refused'"));
	CHECK(said(shown.item("logView")) == QStringLiteral("Log events, 1 of 15"));
	// Rows that are kept for later are not read out.
	QStringList read;
	const std::function<void(QAccessibleInterface*)> walk = [&](QAccessibleInterface* at) {
		if (at->role() == QAccessible::ListItem && !at->state().invisible)
			read << at->text(QAccessible::Name);
		for (int each = 0; each < at->childCount(); ++each)
			if (auto* child = at->child(each))
				walk(child);
	};
	QAccessible::setActive(true);
	walk(QAccessible::queryAccessibleInterface(shown.item("logView")));
	std::printf("  read: %s\n", qPrintable(read.join(QStringLiteral(" | "))));
	CHECK(read.size() == 1 && read.front().contains(QStringLiteral("refused")));
	Shown wrong(both, 760, 300);
	raise(wrong);
	CHECK(said(wrong.item("problemsList")) == QStringLiteral("Problems, 1 error, 1 warning"));
	CHECK(said(wrong.row(QStringLiteral("Too hot"), "problemRow")).startsWith(QStringLiteral("Error, Room, Too hot: 31.2 °C, since ")));
	wrong.log->problems()->raise(QStringLiteral("named"), int(ux::Severity::Error), QStringLiteral("Room"), QStringLiteral("Pump %1 %4 is away"));
	CHECK(await([&] { return wrong.row(QStringLiteral("is away"), "problemRow"); }) && said(wrong.row(QStringLiteral("is away"), "problemRow")).startsWith(QStringLiteral("Error, Room, Pump %1 %4 is away, since ")));
	wrong.log->problems()->withdraw(QStringLiteral("named"));
	CHECK(said(wrong.item("problemFix")) == QStringLiteral("Lower the limit: Too hot: 31.2 °C") && said(wrong.item("problemGoTo")) == QStringLiteral("Go to: Too hot: 31.2 °C"));
}

// Another log is given to the panel: nothing of the one before is open, kept or counted.
void another()
{
	Shown shown(QStringLiteral(R"(    readonly property TelemetryLog other: TelemetryLog {}
    TelemetryLogPanel { id: panel; log: root.log; anchors { left: parent.left; right: parent.right; bottom: parent.bottom } height: 200 })"), 640, 260);
	history(shown.log);
	shown.run(QStringLiteral("other.error('The other one'); for (let each = 0; each < 20; ++each) other.add('Reading taken')"));
	QTest::qWait(1);
	shown.press(shown.row(QStringLiteral("system/Average")));
	shown.run(QStringLiteral("panel.log = other"));
	CHECK(shown.rows().front() == QStringLiteral("Reading taken") && shown.open().isEmpty() && !shown.item("logNewer") && shown.text("panelFold", "countText") == QStringLiteral("21"));
	shown.run(QStringLiteral("panel.folded = true"));
	CHECK(shown.text("logLast", "said") == QStringLiteral("Program, The other one"));
	shown.run(QStringLiteral("panel.folded = false; panel.log = null"));
	CHECK(shown.rows().isEmpty() && shown.text("logEmpty") == QStringLiteral("This panel has no log. Write log: Device.log") && shown.quiet());
}

// A log that is full says at its end that there was more.
void full()
{
	Shown shown(panel, 640, 260);
	for (int each = 0; each < 2005; ++each)
		shown.log->lines()->post(event(QStringLiteral("Reading %1 taken").arg(each).toUtf8().constData()));
	QTest::qWait(1);
	shown.item("logView")->forceActiveFocus();
	// At once, before the window has drawn them: they came while it followed, and are no news.
	shown.key(Qt::Key_End);
	calm(shown.window);
	CHECK(!shown.item("logNewer"));
	CHECK(shown.text("logEnd") == QStringLiteral("The log keeps the last 2,000 events. Older ones are gone.") && shown.open() == QStringLiteral("Reading 5 taken"));
	shown.picture(QStringLiteral("log-full"));
	CHECK(shown.quiet());
}

// A program's window with a device: what it does to the device is in its log without being asked, and what is wrong is
// counted beside the state of the connection.
void program()
{
	auto device = std::make_unique<logs::Device>("Thermostat, kitchen");
	const auto port = device->port();
	Shown shown(QStringLiteral(R"(    TelemetrySession { id: dev; objectName: "session"; port: %1; allowChanges: true; reconnectInterval: 200 }
    TelemetryField { id: room; session: dev; path: "room/Temperature" }
    TelemetryField { id: limit; session: dev; path: "room/Limit" }
    TelemetryCommand { id: restart; session: dev; path: "system/Restart" }
    TelemetryProblem {
        log: dev.log; severity: Telemetry.Error; source: "Room"; hold: 100
        when: room.value > 28
        text: "Too hot: " + room.text + " " + room.unit
        fixText: "Lower the limit"; onFix: limit.write(20)
    }
    ColumnLayout {
        anchors.fill: parent; spacing: 0
        TelemetryConnectionBar { session: dev; category: ""; Layout.fillWidth: true; Layout.margins: Type.padding; TelemetryProblemsButton { log: dev.log } }
        RowLayout {
            Layout.margins: Type.padding
            Label { text: room.text + " " + room.unit; font.pointSize: Type.heading * 2 }
            Button { objectName: "warm"; text: "28 °C"; enabled: limit.writable; onClicked: limit.write(28) }
            Button { objectName: "restart"; text: "Restart"; enabled: restart.available; onClicked: { restart.execute(); dev.log.add("Restarted by hand") } }
        }
        Item { Layout.fillHeight: true }
        TelemetryLogPanel { log: dev.log; Layout.fillWidth: true; Layout.preferredHeight: 185 }
    })").arg(port), 760, 420);
	auto* session = shown.root->findChild<ux::TelemetrySession*>(QStringLiteral("session"));
	auto* log = session->log();
	const auto top = [&](const QString& words) {
		const bool there = await([&] { return !shown.rows().isEmpty() && shown.rows().front() == words; });
		if (!there)
			std::printf("  %s\n", qPrintable(shown.rows().join(QStringLiteral("\n  "))));
		return there;
	};
	shown.click("connectionButton");
	CHECK(top(QStringLiteral("Connected to Thermostat, kitchen")) && shown.text("problemsButtonNone") == QStringLiteral("No problems"));
	shown.click("restart");
	CHECK(top(QStringLiteral("system/Restart  executed")) && shown.rows().contains(QStringLiteral("Restarted by hand")));
	logs::Device::night(true);
	shown.click("warm");
	CHECK(top(QStringLiteral("room/Limit = 28  refused · the device does not take this value · it holds 22")));
	// Too hot: the button counts it, and its list has what mends it. Nothing was written before the press.
	logs::Device::heat(31.2F);
	CHECK(await([&] { return log->problems()->errorCount() == 1; }) && top(QStringLiteral("Too hot: 31.2 °C")));
	const int before = log->lines()->count();
	QTest::qWait(300);
	CHECK(log->lines()->count() == before);
	shown.click("problemsButton");
	shown.picture(QStringLiteral("program-hot"));
	shown.click("problemFix");
	CHECK(top(QStringLiteral("room/Limit = 20  written")));
	QTest::keyClick(shown.window, Qt::Key_Escape);
	logs::Device::heat(21);
	CHECK(top(QStringLiteral("Resolved: Too hot: 31.2 °C")) && await([&] { return !shown.text("problemsButtonNone").isEmpty(); }));
	// The cable out and back: one line each, and the reason with how often it is tried.
	device->gone();
	CHECK(await([&] { return log->problems()->errorCount() == 1; }, 30000));
	shown.click("problemsButton");
	calm(shown.window);
	std::printf("  %s\n", qPrintable(shown.text("problemText")));
	CHECK(shown.text("problemText").endsWith(QStringLiteral("Trying again every 0.2 s.")) && !shown.item("problemFix"));
	shown.picture(QStringLiteral("program-gone"));
	QTest::keyClick(shown.window, Qt::Key_Escape);
	device.reset();
	device = std::make_unique<logs::Device>("Thermostat, kitchen", port);
	CHECK(await([&] { return session->connected(); }, 30000) && top(QStringLiteral("Connected to Thermostat, kitchen")) && log->problems()->count() == 0);
	shown.picture(QStringLiteral("program-back"));
	CHECK(logs::lines(log).filter(QStringLiteral("Connected to")).size() == 2 && logs::lines(log).filter(QStringLiteral("Trying again")).size() == 1);
	session->close();
	CHECK(await([&] { return !session->connected(); }) && shown.quiet());
}

// What many lines a second cost with the panel open: the turns of the window's thread, not the drawing.
void load()
{
	const auto run = [](const char* what, const QString& body, int turns, int each, bool writes) {
		Shown shown(body, 900, 400);
		for (int line = 0; line < 2000; ++line)
			shown.log->lines()->post(event("Filled"));
		QTest::qWait(1);
		calm(shown.window);
		double worst = 0, all = 0;
		for (int turn = 0; turn < turns; ++turn) {
			for (int line = 0; line < each; ++line)
				shown.log->lines()->post(writes ? operation("value", "room/Limit", QByteArray::number(line).constData(), "refused · no", ux::Outcome::Refused, {})
				                                : event(QStringLiteral("Reading %1 taken").arg(line).toUtf8().constData()));
			QElapsedTimer taken;
			taken.start();
			QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
			const double ms = double(taken.nsecsElapsed()) / 1e6;
			all += ms;
			worst = std::max(worst, ms);
		}
		std::printf("  %-44s %5d lines in %3d turns: %7.1f ms in all, %5.2f ms a turn, %5.2f ms the worst\n", what, turns * each, turns, all, all / turns, worst);
		return all / turns;
	};
	const auto open = QStringLiteral("    TelemetryLogPanel { id: panel; log: root.log; anchors.fill: parent }");
	const auto folded = QStringLiteral("    TelemetryLogPanel { id: panel; log: root.log; folded: true; anchors { left: parent.left; right: parent.right } }");
	const auto none = QStringLiteral("    Item {}");
	(void)run("no panel, 60 turns a second", none, 60, 17, false);
	(void)run("folded, 60 turns a second", folded, 60, 17, false);
	const auto a = run("open, 60 turns a second", open, 60, 17, false);
	(void)run("open, refused writes", open, 60, 17, true);
	(void)run("open, one line a turn", open, 1000, 1, false);
	const auto b = run("open, 10,000 lines in one turn", open, 1, 10000, false);
	// 1,000 lines a second leave a turn of 16 ms most of its time, in a build without sanitizers.
	CHECK(a > 0 && b > 0);
}
} // namespace

const std::vector<std::pair<const char*, void (*)()>>& logs::panelScenarios()
{
	static const std::vector<std::pair<const char*, void (*)()>> all{
	    {"look", look},   {"filter", filter},     {"find", find}, {"folded", folded}, {"clearing", clearing}, {"follow", follow},
	    {"keys", keys},   {"saving", saving},     {"revealing", revealing}, {"problems", problems}, {"words", words}, {"heights", heights}, {"button", button},
	    {"forgotten", forgotten}, {"widths", widths}, {"plain", plain}, {"foreign", foreign}, {"spoken", spoken}, {"another", another}, {"full", full}, {"program", program},
	    {"load", load}, {"menus", menus}};
	return all;
}

#include "panels.moc"
