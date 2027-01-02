// The panel of what was recorded, TelemetryHistoryPanel, in a window: what it says in each state, where its controls stand
// at each width and that the keys stay on them, what it saves and says of it, a stop and what is left of one, the days of
// a long run, the history taken from under it, its fold, and its lists in a window of another style. MIT.
#include "Bench.hpp"
#include <Telemetry/Recording/RecordingHistory.hpp>
#include <Telemetry/Recording/TelemetryHistory.hpp>
#include <Telemetry/UX/DeviceNames.hpp>
#include <Telemetry/UX/TraceView.hpp>
#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QScopeGuard>
#include <QtCore/QTemporaryDir>
#include <QtCore/QTimeZone>
#include <QtGui/QAccessible>
#include <QtGui/QFocusEvent>
#include <QtGui/QGuiApplication>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlContext>
#include <QtQml/QQmlExpression>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlQuery>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>

namespace ux = telemetry::ux;
// What a press or a key brings is there a frame later, or on a slow computer some.
#define SOON(...) CHECK(await([&] { return bool(__VA_ARGS__); }))

namespace bench {
namespace {
const QString dots = QStringLiteral("\u2026");

// A window with the panel in it, looked at and pressed as a person does.
struct Shown {
	QQmlApplicationEngine engine;
	QQuickWindow* window = nullptr;
	QQuickItem* panel = nullptr;

	explicit Shown(const char* qml, const QVariantMap& given = {})
	{
		engine.setInitialProperties(given);
		engine.loadData(QByteArray("import QtQuick\nimport QtQuick.Controls\nimport QtQuick.Layouts\nimport Telemetry\nimport Telemetry.UX\nimport Telemetry.Recording\n") + qml,
		                QUrl(QStringLiteral("qrc:/panel.qml")));
		CHECK(engine.rootObjects().size() == 1);
		window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
		panel = window->findChild<QQuickItem*>(QStringLiteral("panel"));
		CHECK(window && panel && QTest::qWaitForWindowExposed(window));
		// What it looked like when a check failed.
		state = [this] {
			const auto& at = look();
			std::printf("the panel: %d px, state \"%s\", %d runs of \"%s\", problem \"%s\", missing %d, busy %d; \"%s\" \"%s\"\n", window->width(),
			            qPrintable(find("historyState")->property("kind").toString()), int(at.runs().size()), qPrintable(at.databasePath()), qPrintable(at.problem()),
			            at.missing(), at.busy(), qPrintable(text("historyEmptyText")), qPrintable(text("historyLineText")));
			picture("failed");
		};
	}
	~Shown() { state = {}; }
	ux::TelemetryHistoryTraces& look() const { return *panel->findChild<ux::TelemetryHistoryTraces*>(); }
	ux::TraceView& graph() const { return *qobject_cast<ux::TraceView*>(find("historyPlot")->property("view").value<QQuickItem*>()); }
	bool settled() const { return await([&] { return !look().busy() && !look().loading(); }, 30000); }
	QObject* object(const char* name) const { return window->findChild<QObject*>(QLatin1String(name)); }
	QQuickItem* find(const char* name) const { return window->findChild<QQuickItem*>(QLatin1String(name)); }
	// Those of that name that are seen, and the first of them; null where none is.
	QList<QQuickItem*> all(const char* name, const QQuickItem* in = nullptr) const
	{
		QList<QQuickItem*> out;
		const std::function<void(const QQuickItem*)> walk = [&](const QQuickItem* item) {
			const auto kids = item->childItems();
			for (auto* each : kids) {
				if (!each->isVisible() || each->width() <= 0)
					continue;
				if (each->objectName() == QLatin1String(name))
					out << each;
				walk(each);
			}
		};
		walk(in ? in : window->contentItem());
		return out;
	}
	QQuickItem* seen(const char* name, const QQuickItem* in = nullptr) const { return all(name, in).value(0); }
	QString text(const char* name, const char* in = nullptr) const
	{
		const auto* at = in ? seen(in) : nullptr;
		if (in && !at)
			return {};
		const auto* item = seen(name, at);
		return item ? item->property("text").toString() : QString();
	}
	// Whether these words are seen in what is called so.
	bool saysIn(const char* name, const QString& words) const
	{
		const auto* in = seen(name);
		bool found = false;
		const std::function<void(const QQuickItem*)> walk = [&](const QQuickItem* item) {
			found = found || (item->isVisible() && item->property("text").toString() == words);
			const auto kids = item->childItems();
			for (const auto* each : kids)
				walk(each);
		};
		if (in)
			walk(in);
		return found;
	}
	QRectF box(const QQuickItem* item) const { return item->mapRectToScene(QRectF(0, 0, item->width(), item->height())); }
	void press(QQuickItem* item)
	{
		CHECK(item);
		QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, box(item).center().toPoint());
		QTest::qWait(120);
	}
	void press(const char* name)
	{
		auto* item = seen(name);
		if (!item)
			std::printf("nothing called %s is seen\n", name);
		press(item);
	}
	void key(int which, Qt::KeyboardModifiers with = Qt::NoModifier)
	{
		QTest::keyClick(window, Qt::Key(which), with);
		QTest::qWait(60);
	}
	bool open(const char* popup) const
	{
		const auto* list = object(popup);
		return list && list->property("opened").toBool();
	}
	QVariant does(const QString& script) const
	{
		QQmlExpression expression(qmlContext(window), window, script);
		const auto value = expression.evaluate();
		if (expression.hasError())
			std::printf("  %s\n", qPrintable(expression.error().toString()));
		CHECK(!expression.hasError());
		return value;
	}
	QString spoken(const char* name) const
	{
		auto* item = seen(name);
		auto* said = item ? QAccessible::queryAccessibleInterface(item) : nullptr;
		return said ? said->text(QAccessible::Name) : QString();
	}
	void size(int width, int height)
	{
		window->resize(width, height);
		QTest::qWait(60);
	}
	void picture(const char* name) const
	{
		if (const auto shots = qEnvironmentVariable("TELEMETRY_SHOTS"); !shots.isEmpty())
			window->grabWindow().save(shots + QStringLiteral("/panel-%1.png").arg(QLatin1String(name)));
	}
};

constexpr auto recorded = R"(
TelemetryWindow {
    id: window
    width: 880; height: 420; visible: true
    property alias port: dev.port
    property string folder
    property var paths: ["measure/Voltage"]
    property bool keep: true
    property bool own: true
    property string other: ""
    property TelemetrySession dev: TelemetrySession { id: dev }
    property TelemetryRecorder recorder: TelemetryRecorder {
        id: recorder
        session: dev
        file: window.folder + "/own.sqlite"
        paths: window.paths
        interval: 50
        active: window.keep
    }
    property TelemetryHistory past: TelemetryHistory { id: past; recorder: window.own ? recorder : null; file: window.other }
    TelemetryHistoryPanel { id: panel; objectName: "panel"; anchors.fill: parent; history: past; paths: ["measure/Voltage"] }
}
)";

// A finished run of one value, a reading a second, between two times and with holes where it was away.
bool wrote(const QString& folder, const QString& file, qint64 startUtcMs, qint64 seconds, qint64 step = 1, const QVector<std::pair<qint64, qint64>>& holes = {})
{
	Writer run(folder, file, 0, 2, QStringLiteral("Run"));
	run.context.startedUtcMs = run.session.utcMs = startUtcMs;
	run.context.initialSession = run.session;
	if (!run.starts())
		return false;
	bool good = true;
	auto hole = holes.cbegin();
	for (qint64 at = 1, count = 0; good && at <= seconds; at += step, ++count) {
		if (hole != holes.cend() && at > hole->first) {
			at = hole->second;
			++hole;
			run.session.reason = QStringLiteral("connection");
			good = run.begins();
		}
		rec::RecordedFrame frame;
		frame.sequence = ++run.sequence;
		frame.session = run.session.key;
		frame.startedNs = frame.completedNs = 1000 + at * 1'000'000'000;
		frame.utcMs = startUtcMs + at * 1000;
		frame.count = 1;
		const float value = 20.0F + 2.0F * std::sin(float(at) / 5000.0F);
		frame.rows[0].field = quint64(run.session.fields.first().id);
		frame.rows[0].width = 4;
		std::memcpy(frame.rows[0].raw.data(), &value, 4);
		good = good && run.store.submit(frame) == rec::RecordingStore::Submission::Queued && ((count + 1) % 8000 || written(run.store));
	}
	return good && run.ends();
}
int rowsOf(const QString& file)
{
	QFile table(file);
	return table.open(QIODevice::ReadOnly) ? int(table.readAll().count('\n')) - 1 : -1;
}
} // namespace

// Every state of a recording is said in words, and what is not so is not: no device, not told to record, a device without
// the values, with some of them, recording; a file that is absent, comes, is none, is of another version; no history.
void panelSays(const QString& root)
{
	const auto folder = QFileInfo(root).canonicalFilePath();
	Device device;
	Shown shown(recorded, {{QStringLiteral("port"), int(device.listener.port())}, {QStringLiteral("folder"), folder}});
	auto& session = *shown.window->property("dev").value<ux::TelemetrySession*>();
	const auto says = [&](const char* what, const QString& state, const QString& middle, const QString& more) {
		const bool good = await([&] { return shown.text("historyStateWord") == state && shown.text("historyEmptyText") == middle && shown.text("historyEmptyMore") == more; }, 12000);
		std::printf("%s: [%s] \"%s\" \"%s\"%s\n", what, qPrintable(shown.text("historyStateWord")), qPrintable(shown.text("historyEmptyText")),
		            qPrintable(shown.text("historyEmptyMore")), good ? "" : ", NOT SO");
		return good;
	};
	const auto nothing = QStringLiteral("Nothing is recorded yet.");
	CHECK(says("no device", QStringLiteral("No device"), nothing, QStringLiteral("Recording begins when the device is connected.")));
	CHECK(!shown.seen("trendRunPicker") && !shown.seen("historySave") && !shown.seen("historyLineText"));
	shown.window->setProperty("keep", false);
	CHECK(says("not told to", QStringLiteral("Not recording"), nothing, QStringLiteral("This program is not recording now.")));
	shown.window->setProperty("paths", QStringList{QStringLiteral("measure/None"), QStringLiteral("measure/Other")});
	shown.window->setProperty("keep", true);
	CHECK(session.open());
	CHECK(says("none of the values", QStringLiteral("Not recording"),
	           QStringLiteral("Nothing is recorded: the device is connected, and it has none of the values this program records."),
	           QStringLiteral("Recording begins when the device has one of them. Their names are in the program, in paths of its TelemetryRecorder.")));
	CHECK(await([&] { return shown.text("historyMissed") == QStringLiteral("measure/None") && shown.all("historyMissed").size() == 2; }));

	// Some of them: it records, and says which it does not, until that is put away.
	shown.window->setProperty("paths", QStringList{QStringLiteral("measure/Voltage"), QStringLiteral("measure/None")});
	CHECK(await([&] { return shown.text("historyLineText", "historyMissedLine") == QStringLiteral("measure/None is not recorded: this device has no such value. The others are."); }));
	SOON(shown.text("historyStateWord") == QStringLiteral("Recording") && shown.find("historyState")->property("kind").toString() == QStringLiteral("part"));
	shown.press(shown.seen("historyLineClose", shown.seen("historyMissedLine")));
	CHECK(await([&] { return !shown.seen("historyMissedLine"); }));
	shown.window->setProperty("paths", QStringList{QStringLiteral("measure/Voltage")});
	CHECK(await([&] { return shown.find("historyState")->property("kind").toString() == QStringLiteral("on") && shown.seen("plotFollow"); }));
	SOON(shown.find("historyState")->property("tip").toString() == QStringLiteral("Recording into own.sqlite.") && shown.look().runs().size() == 1);
	std::printf("recording: the run is \"%s\", spoken \"%s\"\n", qPrintable(shown.text("trendRunPicker")), qPrintable(shown.spoken("trendRunPicker")));
	SOON(shown.spoken("trendRunPicker").startsWith(QStringLiteral("Run, Today ")) && shown.spoken("historyState") == QStringLiteral("Recording"));
	shown.picture("recording");
	// None again, with a run in the file: the night would be as empty, so it is a red line.
	shown.window->setProperty("paths", QStringList{QStringLiteral("measure/None")});
	const auto none = QStringLiteral("Not recording: the device is connected, and has none of the values this program records: measure/None. What is shown was recorded before.");
	CHECK(await([&] { return shown.text("historyLineText", "historyStopped") == none; }) && shown.text("historyStateWord") == QStringLiteral("Not recording"));
	SOON(!shown.seen("historyLineClose", shown.seen("historyStopped")) && shown.seen("plotView"));

	// A file alone. Of one that is absent it says so, and has it once it is there.
	const auto at = [&](const char* name) { return QDir(folder).filePath(QLatin1String(name)); };
	const auto file = [&](const char* name) {
		shown.window->setProperty("other", at(name));
		shown.window->setProperty("own", false);
	};
	const auto native = [](const QString& path) { return QDir::toNativeSeparators(path); };
	file("later.sqlite");
	CHECK(says("no such file", {}, QStringLiteral("There is no file %1.").arg(native(at("later.sqlite"))), QStringLiteral("It is shown as soon as it is there.")));
	CHECK(wrote(folder, QStringLiteral("later.sqlite"), 1'763'200'000'000, 600));
	CHECK(await([&] { return shown.look().runs().size() == 1 && shown.seen("trendRunPicker"); }, 12000) && shown.settled());
	SOON(!shown.seen("historyState") && !shown.seen("historyEmptyText"));
	// Another run comes into it, by a program that nobody here knows of.
	CHECK(wrote(folder, QStringLiteral("later.sqlite"), 1'763'300'000'000, 300));
	CHECK(await([&] { return shown.look().runs().size() == 2 && shown.look().runIndex() == 0; }, 12000));
	std::printf("another run came: %d runs, \"%s\" is shown\n", int(shown.look().runs().size()), qPrintable(shown.text("trendRunPicker")));
	// It has none of the values the program draws: what it has is in + Value.
	CHECK(await([&] { return shown.saysIn("plotEmpty", QStringLiteral("measure/Voltage was not recorded in this run. + Value has the 3 that were.")); }));
	{
		QFile notes(at("notes.sqlite"));
		CHECK(notes.open(QIODevice::WriteOnly) && notes.write("these are my notes, and no recording at all") > 0);
	}
	const auto version = [&](const char* name, int to) {
		CHECK(QFile::copy(at("later.sqlite"), at(name)));
		{
			auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("patch"));
			db.setDatabaseName(at(name));
			CHECK(db.open());
			CHECK(QSqlQuery(db).exec(to ? QStringLiteral("PRAGMA user_version=%1").arg(to) : QStringLiteral("PRAGMA application_id=7")));
		}
		QSqlDatabase::removeDatabase(QStringLiteral("patch"));
	};
	version("newer.sqlite", 99);
	version("old.sqlite", 3);
	version("other.sqlite", 0);
	const auto is = [&](const char* name, const char* words) {
		file(name);
		return says(name, {}, QString::fromUtf8(words), native(at(name)));
	};
	CHECK(is("notes.sqlite", "This file is not a recording.") && is("other.sqlite", "This file is not a recording."));
	CHECK(is("newer.sqlite", "A newer program recorded this file, and it cannot be read here. This program needs an update."));
	CHECK(is("old.sqlite", "This file is of an older format and is not read any more."));
	// Without a history: the lines, and in the output where in the program.
	shown.does(QStringLiteral("panel.history = null"));
	CHECK(await([&] { return shown.text("historyEmptyText") == QStringLiteral("This panel was not told what to show. The lines in the program:"); }));
	SOON(shown.text("historyCode").contains(QStringLiteral("TelemetryHistoryPanel { history: past }")));
}

// From a wide window to the narrowest and back: each control is there once, the state is in sight at every width and whole
// where it has room, nothing stands over another, the keys stay on what they were on, and an open list stays open.
void panelNarrow(const QString& root)
{
	const auto folder = QFileInfo(root).canonicalFilePath();
	Device device;
	Shown shown(recorded, {{QStringLiteral("port"), int(device.listener.port())}, {QStringLiteral("folder"), folder}});
	auto& session = *shown.window->property("dev").value<ux::TelemetrySession*>();
	CHECK(session.open() && await([&] { return shown.seen("plotFollow") && shown.look().watchTraces().count(QStringLiteral("measure/Voltage")) > 5; }));
	const QVector<int> widths{1200, 880, 730, 721, 700, 520, 405, 395, 340, 320, 280, 300, 399, 460, 719, 724, 1000, 1200};
	const auto stands = [&](const char* what, int width) {
		const auto one = [&](const char* name) {
			const auto found = shown.all(name);
			return found.size() == 1 ? found[0] : nullptr;
		};
		QVector<std::pair<const char*, QQuickItem*>> all;
		for (const auto* name : {"historyName", "trendRunPicker", "trendAddValue", "plotMeasureToggle", "historyState", "historySave", "plotBack"})
			all.push_back({name, one(name)});
		bool good = true;
		for (const auto& [name, item] : all) {
			const bool there = item && QRectF(0, 0, width, shown.window->height()).adjusted(-0.5, 0, 0.5, 0).contains(shown.box(item));
			if (!there)
				std::printf("%s, %d px: %s is NOT THERE\n", what, width, name);
			good = there && good;
			for (const auto& [other, beside] : all)
				if (item && beside && item != beside && shown.box(item).adjusted(1, 1, -1, -1).intersects(shown.box(beside))) {
					std::printf("%s, %d px: %s stands over %s\n", what, width, name, other);
					good = false;
				}
		}
		return good;
	};
	bool good = true;
	shown.seen("trendRunPicker")->forceActiveFocus(Qt::TabFocusReason);
	int kept = 0;
	QStringList words;
	for (const int width : widths) {
		shown.size(width, 420);
		good = await([&] { return stands("recording", width); }) && good;
		// A turn after the control has its new place.
		kept += await([&] { return shown.window->activeFocusItem() && shown.window->activeFocusItem() == shown.seen("trendRunPicker"); });
		words << QStringLiteral("%1 %2").arg(width).arg(shown.seen("historyStateWord") ? QStringLiteral("word") : QStringLiteral("sign"));
	}
	std::printf("the keys stayed on the run at %d of %d widths; the state: %s\n", kept, int(widths.size()), qPrintable(words.join(QStringLiteral(", "))));
	CHECK(good && kept == widths.size());
	// Its word gives way last, and only where there is no room for it.
	CHECK(std::count_if(words.begin(), words.end(), [](const auto& each) { return each.endsWith(QStringLiteral("sign")); }) <= 3);
	// An open list stays while the window is drawn narrow and wide.
	shown.press("trendRunPicker");
	SOON(shown.open("trendRunPopup"));
	SOON(shown.text("historyRunsTitle") == QStringLiteral("Runs, each from a start of recording to its end"));
	int stayed = 0;
	for (const int width : widths) {
		shown.size(width, 420);
		stayed += shown.open("trendRunPopup");
	}
	std::printf("the list of runs stayed open at %d of %d widths\n", stayed, int(widths.size()));
	CHECK(stayed == widths.size());
	shown.key(Qt::Key_Escape);
	CHECK(await([&] { return !shown.open("trendRunPopup") && shown.window->activeFocusItem() == shown.seen("trendRunPicker"); }));
	// The first line and the graph, by F6, and the lists by Enter.
	shown.key(Qt::Key_F6);
	SOON(shown.window->activeFocusItem() == &shown.graph());
	shown.key(Qt::Key_F6);
	SOON(shown.window->activeFocusItem() == shown.seen("trendRunPicker"));
	for (const auto& [button, list] : {std::pair{"trendRunPicker", "trendRunPopup"}, {"trendAddValue", "trendValuePopup"}, {"historySave", "historySaveList"}}) {
		shown.seen(button)->forceActiveFocus(Qt::TabFocusReason);
		shown.key(Qt::Key_Return);
		CHECK(await([&] { return shown.open(list); }));
		shown.key(Qt::Key_Escape);
		CHECK(await([&] { return !shown.open(list); }));
	}
	// What can be saved stands still while its list is open, though the recording goes on.
	shown.press("historySave");
	CHECK(await([&] { return shown.open("historySaveList") && shown.text("historySaveDetail").endsWith(QStringLiteral(" rows")); }));
	const auto offered = shown.text("historySaveDetail");
	const auto count = shown.look().watchTraces().count(QStringLiteral("measure/Voltage"));
	CHECK(await([&] { return shown.look().watchTraces().count(QStringLiteral("measure/Voltage")) > count + 10; }) && shown.text("historySaveDetail") == offered);
	std::printf("offered while it is recorded: \"%s\"\n", qPrintable(offered));
	CHECK(offered.contains(QStringLiteral(" to now, ")));
	shown.key(Qt::Key_Escape);
	// Larger letters, and no device: another word, no Follow.
	session.close();
	CHECK(await([&] { return shown.text("historyStateWord") == QStringLiteral("No device"); }));
	const auto body = shown.does(QStringLiteral("Type.body"));
	for (const double points : {13.0, body.toDouble()}) {
		shown.does(QStringLiteral("Type.body = %1").arg(points));
		const auto wide = points / body.toDouble();
		for (const int width : {1200, 700, 460, 320, 280, 1200}) {
			shown.size(int(width * wide), int(420 * wide));
			good = await([&] { return stands("no device", int(width * wide)); }) && good;
		}
	}
	CHECK(good);
	shown.size(320, 420);
	QTest::qWait(300);
	shown.picture("narrow");
}

// What goes into a file is said before it is asked where: which readings, from when to when, how many rows; and so many are
// in it. How far it is, how it ended, once more what failed, and the way out; the program's log has the file.
void panelSaves(const QString& root)
{
	CHECK(SlowDriver::plugin() != nullptr);
	QSqlDatabase::registerSqlDriver(QStringLiteral("QSQLITE"), new QSqlDriverCreator<SlowDriver>);
	const auto folder = QFileInfo(root).canonicalFilePath();
	const auto start = QDateTime(QDate(2026, 3, 3), QTime(8, 0)).toMSecsSinceEpoch();
	CHECK(wrote(folder, QStringLiteral("room.sqlite"), start, 40000, 1, {{20000, 20600}}));
	Shown shown(R"(
TelemetryWindow {
    id: window
    width: 880; height: 420; visible: true
    property string file
    property TelemetryHistory past: TelemetryHistory { id: past; file: window.file }
    TelemetryHistoryPanel { objectName: "panel"; anchors.fill: parent; history: past; paths: ["load/V0000"] }
}
)", {{QStringLiteral("file"), QDir(folder).filePath(QStringLiteral("room.sqlite"))}});
	CHECK(await([&] { return shown.look().runs().size() == 1; }) && shown.settled());
	auto* saves = shown.object("historySaves");
	auto* dialog = shown.object("historySaveDialog");
	const auto target = [&](const char* name) { return QDir(folder).filePath(QLatin1String(name)); };
	// The desktop's window is answered with a file of the check's own folder.
	const auto answer = [&](const char* name) {
		CHECK(await([&] { return dialog->property("visible").toBool(); }));
		const auto offered = QUrl(dialog->property("selectedFile").toString()).fileName();
		QMetaObject::invokeMethod(dialog, "close");
		CHECK(await([&] { return !dialog->property("visible").toBool(); }));
		// A platform without a desktop does not give the keys back to the window behind it.
		shown.window->requestActivate();
		if (!shown.window->activeFocusItem()) {
			QFocusEvent back(QEvent::FocusIn, Qt::ActiveWindowFocusReason);
			QCoreApplication::sendEvent(shown.window, &back);
		}
		QTest::qWait(60);
		QVariant begun;
		CHECK(QMetaObject::invokeMethod(saves, "begin", Q_RETURN_ARG(QVariant, begun), Q_ARG(QVariant, saves->property("asked")),
		                                Q_ARG(QVariant, QUrl::fromLocalFile(target(name)))));
		return offered;
	};
	const auto lists = [&] {
		shown.press("historySave");
		CHECK(await([&] { return shown.open("historySaveList") && !shown.text("historySaveDetail").isEmpty(); }));
		CHECK(await([&] {
			const auto all = shown.seen("historySave")->property("shown").toList();
			return !all.isEmpty() && std::none_of(all.begin(), all.end(), [](const auto& each) { return each.toMap()[QStringLiteral("pending")].toBool(); });
		}));
		QTest::qWait(60);
		QStringList out;
		for (const auto* what : {"historySave_view", "historySave_run", "historySave_all"})
			if (auto* row = shown.seen(what))
				out << QStringLiteral("%1 %2").arg(row->property("text").toString(), shown.text("historySaveDetail", what));
		return out;
	};
	const auto entry = [&](const char* what) { return shown.seen(what)->property("entry").toMap(); };
	const auto note = [&] { return shown.text("historyLineText", "historyNote"); };
	// The whole of it in view: what is in view is not said twice. One value of three was read: no row of all of them either.
	lists();
	SOON(!shown.seen("historySave_view") && shown.seen("historySave_run") && !shown.seen("historySave_all"));
	std::printf("%s %s\n", qPrintable(entry("historySave_run")[QStringLiteral("text")].toString()), qPrintable(entry("historySave_run")[QStringLiteral("detail")].toString()));
	SOON(entry("historySave_run")[QStringLiteral("text")] == QStringLiteral("The whole run") + dots);
	SOON(entry("historySave_run")[QStringLiteral("detail")].toString().endsWith(QStringLiteral(" 08:00 to 19:06, 39,401 rows")));
	shown.key(Qt::Key_Return);
	CHECK(answer("whole.csv") == QStringLiteral("room 2026-03-03 0800.csv"));
	CHECK(await([&] { return note().startsWith(QStringLiteral("Every reading saved in whole.csv: 39,401 rows, ")); }, 30000) && rowsOf(target("whole.csv")) == 39401);
	SOON(shown.text("historyLineLink", "historyNote") == QStringLiteral("Show in folder"));
	shown.press(shown.seen("historyLineClose", shown.seen("historyNote")));
	SOON(!shown.seen("historyNote"));
	// An hour of it, from the graph's own menu by the same name, though the view moves on while it is asked where.
	const auto utc = [&](double hours) { return double(start) + hours * 3'600'000; };
	shown.graph().showBetween(utc(2), utc(3));
	CHECK(shown.settled());
	QTest::qWait(100);
	lists();
	SOON(entry("historySave_view")[QStringLiteral("detail")].toString().endsWith(QStringLiteral(" 10:00 to 11:00, 3,601 rows")));
	shown.key(Qt::Key_Escape);
	CHECK(QMetaObject::invokeMethod(shown.find("historyPlot"), "savingRequested", Q_ARG(QString, QStringLiteral("view"))));
	shown.graph().choosePreset(0);
	CHECK(shown.settled());
	CHECK(answer("hour.csv") == QStringLiteral("room 2026-03-03 1000.csv"));
	CHECK(await([&] { return note().startsWith(QStringLiteral("Every reading saved in hour.csv: 3,601 rows, ")); }) && rowsOf(target("hour.csv")) == 3601);
	const auto names = shown.find("historyPlot")->property("savings").toList();
	SOON(names.size() == 1 && names[0].toMap()[QStringLiteral("text")] == QStringLiteral("Save the whole run as CSV") + dots);
	// From a slow disk: how far it is, the picture of the disk grey meanwhile, and given up nothing is left.
	SlowDriver::waitMs = 300;
	lists();
	shown.key(Qt::Key_Return);
	(void)answer("given-up.csv");
	CHECK(await([&] { return shown.text("historyLineText", "historySaving").startsWith(QStringLiteral("Saving given-up.csv") + dots); }));
	SOON(!shown.seen("historySave")->isEnabled() && shown.seen("historySave")->property("disabledReason").toString() == QStringLiteral("given-up.csv is being saved"));
	SOON(!shown.seen("plotSaving")); // the panel says it, not the plot too
	shown.picture("saving");
	shown.press(shown.seen("historyLineLink", shown.seen("historySaving")));
	CHECK(await([&] { return note() == QStringLiteral("Cancelled, nothing saved."); }) && !QFile::exists(target("given-up.csv")) && shown.seen("historySave")->isEnabled());
	SlowDriver::waitMs = 0;
	// It cannot be written there: why, and once more when it can.
	lists();
	shown.key(Qt::Key_Return);
	(void)answer("not there/x.csv");
	CHECK(await([&] { return note().startsWith(QStringLiteral("x.csv was not saved: there is no folder ")) && note().endsWith(QStringLiteral(". Nothing of it is left.")); }));
	CHECK(shown.text("historyLineLink", "historyNote") == QStringLiteral("Try again") && QDir(folder).mkdir(QStringLiteral("not there")));
	shown.press(shown.seen("historyLineLink", shown.seen("historyNote")));
	CHECK(await([&] { return note().startsWith(QStringLiteral("Every reading saved in x.csv: 39,401 rows")); }, 30000) && rowsOf(target("not there/x.csv")) == 39401);
	// Over the recording itself: never. It is as it was, and another name is asked for.
	lists();
	shown.key(Qt::Key_Return);
	(void)answer("room.sqlite");
	CHECK(await([&] { return note() == QStringLiteral("room.sqlite was not saved: it is a recording or another database, and a table does not take its place; give the table another name."); }));
	CHECK(shown.text("historyLineLink", "historyNote") == QStringLiteral("Give it another name"));
	shown.picture("refused");
	shown.press(shown.seen("historyLineLink", shown.seen("historyNote")));
	(void)answer("better.csv");
	CHECK(await([&] { return note().startsWith(QStringLiteral("Every reading saved in better.csv: 39,401 rows")); }, 30000) && rowsOf(target("better.csv")) == 39401);
	QStringList left = QDir(folder).entryList({QStringLiteral("*.csv*")}, QDir::Files);
	std::printf("the files: %s\n", qPrintable(left.join(QStringLiteral(", "))));
	CHECK(left == QStringList({QStringLiteral("better.csv"), QStringLiteral("hour.csv"), QStringLiteral("whole.csv")}));
}

// The disk full: since when, why, what is safe, what is lost and what to do, whole at every width; the folded line says it
// too. When it can write again the same run goes on, and a line says what is missing until it is put away; its link shows it.
void panelStops(const QString& root)
{
	CHECK(SlowDriver::plugin() != nullptr);
	QSqlDatabase::registerSqlDriver(QStringLiteral("QSQLITE"), new QSqlDriverCreator<SlowDriver>);
	const auto folder = QFileInfo(root).canonicalFilePath();
	Device device;
	Shown shown(recorded, {{QStringLiteral("port"), int(device.listener.port())}, {QStringLiteral("folder"), folder}});
	auto& session = *shown.window->property("dev").value<ux::TelemetrySession*>();
	auto& recorder = *shown.window->property("recorder").value<ux::TelemetryRecorder*>();
	const auto volts = QStringLiteral("measure/Voltage");
	const auto kind = [&] { return shown.find("historyState")->property("kind").toString(); };
	CHECK(session.open() && await([&] { return shown.seen("plotFollow") && shown.look().watchTraces().count(volts) > 10; }));
	const auto id = recorder.runId();
	SlowDriver::failCode = 13;
	CHECK(await([&] { return kind() == QStringLiteral("failed"); }, 15000));
	const auto words = [&] { return shown.text("historyLineText", "historyStopped"); };
	const auto minute = QDateTime::fromMSecsSinceEpoch(qint64(recorder.stoppedUtcMs())).toString(QStringLiteral("HH:mm"));
	CHECK(await([&] { return !words().isEmpty(); }));
	std::printf("%s\n", qPrintable(words()));
	CHECK(words().startsWith(QStringLiteral("Not recording since %1: the disk is full. All before is in the file; what is read meanwhile is lost. Tried again every 10 s. Make room on ").arg(minute)));
	CHECK(shown.text("historyStateWord") == QStringLiteral("Not recording") && !shown.seen("historyLineClose", shown.seen("historyStopped")));
	// What stands on the first line keeps its place, and no word is cut: at any width, in larger letters.
	for (const double points : {10.0, 13.0}) {
		shown.does(QStringLiteral("Type.body = %1").arg(points));
		for (const int width : {880, 520, 320, 280}) {
			shown.size(int(width * points / 10), 500);
			auto* line = shown.seen("historyLineText", shown.seen("historyStopped"));
			CHECK(await([&] { return line->isVisible() && !line->property("truncated").toBool() && line->height() >= line->implicitHeight() - 0.5 &&
			                         shown.box(line).right() <= shown.window->width() && shown.seen("historyState"); }));
		}
	}
	shown.does(QStringLiteral("Type.body = 10"));
	shown.size(880, 420);
	// The last reading that is drawn is where the recorder says the file ends.
	shown.panel->setProperty("folded", true);
	CHECK(await([&] { return shown.text("historyLastLine") == QStringLiteral("Not recording since %1: the disk is full").arg(minute) && !shown.seen("historyStopped"); }));
	SlowDriver::failCode = 0;
	CHECK(await([&] { return recorder.recording() && kind() == QStringLiteral("on"); }, 15000) && recorder.runId() == id);
	CHECK(await([&] { return shown.text("historyLastLine").startsWith(QStringLiteral("Recording. Not recorded from ")); }));
	shown.panel->setProperty("folded", false);
	const auto after = [&] { return shown.text("historyLineText", "historyAfterStop"); };
	CHECK(await([&] { return after().endsWith(QStringLiteral(": the disk was full. Recording goes on.")); }) && !shown.seen("historyStopped") && shown.look().runs().size() == 1);
	std::printf("%s\n", qPrintable(after()));
	// The line ends where the band begins and goes on where it ends.
	double short_ = 0, late = 0;
	const auto edges = [&] {
		const auto& traces = shown.look().watchTraces();
		if (traces.pauses().size() != 1)
			return false;
		const auto pause = traces.pauses().front();
		qint64 before = 0, next = 0;
		for (const auto& each : *traces.readings(volts))
			if (!std::isnan(each.value)) {
				if (each.ns <= pause.fromNs)
					before = each.ns;
				else if (!next)
					next = each.ns;
			}
		short_ = double(pause.fromNs - before) / 1e9;
		late = double(next - pause.toNs) / 1e9;
		return before == pause.fromNs && next == pause.toNs && pause.wrong;
	};
	const bool touches = await(edges);
	std::printf("the line ends %.3f s before the band and goes on %.3f s after it\n", short_, late);
	CHECK(touches);
	shown.press(shown.seen("historyLineLink", shown.seen("historyAfterStop")));
	const auto hole = shown.look().runs()[0].toMap()[QStringLiteral("breaks")].toList()[0].toMap();
	SOON(!shown.graph().showAll() && shown.graph().rightUtcMs() - shown.graph().spanSeconds() * 1000 < hole[QStringLiteral("fromUtcMs")].toDouble() &&
	      shown.graph().rightUtcMs() > hole[QStringLiteral("toUtcMs")].toDouble());
	shown.picture("after");
	shown.press(shown.seen("historyLineClose", shown.seen("historyAfterStop")));
	CHECK(await([&] { return !shown.seen("historyAfterStop"); }));
	// The next one is said again.
	SlowDriver::failCode = 5;
	CHECK(await([&] { return words().contains(QStringLiteral("another program holds the file.")) && words().endsWith(QStringLiteral("Close the other program: a backup or a database viewer, say.")); }, 15000));
	SlowDriver::failCode = 0;
	CHECK(await([&] { return after().contains(QStringLiteral("another program held the file")); }, 15000));
}

// What a list of the panel shows goes while Qt still makes the rows below the ones in sight, a few in every turn: a filter
// that nothing matches, a list that is closed at once and opened over another file, runs that are taken out of the file. It
// is done at every millisecond in which that can be.
void panelEmpties(const QString& root)
{
	const auto folder = QFileInfo(root).canonicalFilePath();
	const auto recorded = [&](const char* file, int runs, int numbers) {
		for (int hour = 0; hour < runs; ++hour) {
			Writer run(folder, QLatin1String(file), hour, numbers, QStringLiteral("Run"));
			CHECK(run.starts() && run.reads(3) && run.ends());
		}
	};
	constexpr int many = 40;
	recorded("many.sqlite", many, 40);
	recorded("few.sqlite", 2, 3);
	Shown shown(R"(
TelemetryWindow {
    id: window
    width: 880; height: 520; visible: true
    property string file
    property TelemetryHistory past: TelemetryHistory { id: past; file: window.file }
    TelemetryHistoryPanel { objectName: "panel"; anchors.fill: parent; history: past; paths: ["load/V0000"] }
}
)", {{QStringLiteral("file"), QDir(folder).filePath(QStringLiteral("many.sqlite"))}});
	const auto is = [&](const char* file, int runs) {
		shown.window->setProperty("file", file ? QDir(folder).filePath(QLatin1String(file)) : QString());
		return await([&] { return shown.look().runs().size() == runs; }) && shown.settled();
	};
	// So many ms of turns, without a sleep in them.
	const auto turns = [](double ms) {
		QElapsedTimer clock;
		clock.start();
		while (double(clock.nsecsElapsed()) < ms * 1e6)
			QCoreApplication::processEvents();
	};
	const auto opens = [&](const char* popup, bool open) {
		// What is saved is asked for as its button opens it.
		if (open && QLatin1String(popup) == QLatin1String("historySaveList"))
			QMetaObject::invokeMethod(shown.object("historySave"), "open");
		else
			QMetaObject::invokeMethod(shown.object(popup), open ? "open" : "close");
	};
	CHECK(is("many.sqlite", many));
	QTest::qWait(300);
	const auto stands = [&](const char* what, int times, const std::function<void(double)>& act) {
		QStringList at;
		for (int i = 0; i < times; ++i) {
			const auto before = warnings;
			act(i);
			QTest::qWait(30);
			if (warnings != before)
				at << QString::number(i);
		}
		std::printf("%s: %s\n", what, at.isEmpty() ? "nothing said" : qPrintable(QStringLiteral("Qt warned after %1 ms").arg(at.join(QStringLiteral(", ")))));
		std::fflush(stdout);
		return at.isEmpty();
	};
	bool good = true;
	auto* filter = shown.object("trendValueFilter");
	CHECK(filter);
	opens("trendValuePopup", true);
	QTest::qWait(100);
	good = stands("the values, and a filter that none matches", 40, [&](double ms) {
		filter->setProperty("text", QStringLiteral("load"));
		turns(ms);
		filter->setProperty("text", QStringLiteral("nothing of this"));
		QTest::qWait(10);
		filter->setProperty("text", QStringLiteral("V0001"));
	}) && good;
	opens("trendValuePopup", false);
	QTest::qWait(100);
	for (const auto& [what, popup] : {std::pair{"the values", "trendValuePopup"}, {"the runs", "trendRunPopup"}, {"what is saved", "historySaveList"}})
		good = stands(qPrintable(QStringLiteral("%1, closed at once and opened over another file").arg(QLatin1String(what))), 25, [&](double ms) {
			opens(popup, true);
			turns(ms);
			opens(popup, false);
			CHECK(is("few.sqlite", 2));
			opens(popup, true);
			turns(20);
			opens(popup, false);
			CHECK(is("many.sqlite", many));
		}) && good;
	// Their list goes with its button.
	for (const auto& [what, popup] : {std::pair{"the runs, and the file is cleared", "trendRunPopup"}, {"the values, and the file is cleared", "trendValuePopup"}, {"what is saved, and the file is cleared", "historySaveList"}})
		good = stands(what, 25, [&](double ms) {
			opens(popup, true);
			turns(ms);
			CHECK(is(nullptr, 0));
			opens(popup, false);
			CHECK(is("many.sqlite", many));
		}) && good;
	// Runs that another program takes out of the file while the list is open, and scrolled.
	good = stands("the runs, and all but two are taken out of the file", 15, [&](double ms) {
		const auto file = QStringLiteral("taken%1.sqlite").arg(int(ms));
		CHECK(QFile::copy(QDir(folder).filePath(QStringLiteral("many.sqlite")), QDir(folder).filePath(file)));
		CHECK(is(qPrintable(file), many) && shown.look().selectRun(many - 1) && shown.settled()); // the one that stays
		opens("trendRunPopup", true);
		QTest::qWait(60);
		auto* list = shown.object("trendRuns");
		{
			auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("takes"));
			db.setDatabaseName(QDir(folder).filePath(file));
			CHECK(db.open());
			QSqlQuery query(db);
			for (const auto* table : {"samples", "batches", "fields", "sessions"})
				(void)query.exec(QStringLiteral("DELETE FROM %1 WHERE run>2").arg(QLatin1String(table)));
			CHECK(query.exec(QStringLiteral("DELETE FROM runs WHERE id>2")));
		}
		QSqlDatabase::removeDatabase(QStringLiteral("takes"));
		shown.look().refresh();
		double y = 0;
		CHECK(await([&] {
			if (shown.look().runs().size() == many)
				list->setProperty("contentY", y = y > 3000 ? 0 : y + 97);
			return shown.look().runs().size() == 2;
		}));
		CHECK(shown.open("trendRunPopup") && await([&] { return list->property("count").toInt() == 2; }));
		opens("trendRunPopup", false);
	}) && good;
	CHECK(good);
}

// + Value finds as the Device tree and the "+ Add" rows do: by segments, with "/" and "." alike and anything between them, the best
// match first; and a group's name means the values in it.
void panelFinds(const QString& root)
{
	const auto folder = QFileInfo(root).canonicalFilePath();
	{
		Writer run(folder, QStringLiteral("finds.sqlite"), 0, 1, QStringLiteral("Run"));
		const auto one = run.session.fields.first();
		run.session.fields.clear();
		quint64 id = 0;
		for (const auto* path : {"metrology/harmonics/phaseA/H3", "metrology/harmonics/phaseA/H13", "metrology/harmonics/phaseB/H3", "device/Config.Gain", "device/Config.Mode", "motor/Speed", "motor/MaxSpeed", "speed/Limit"}) {
			auto field = one;
			field.id = id++;
			field.path = QLatin1String(path);
			run.session.fields.push_back(field);
		}
		run.context.initialSession = run.session;
		CHECK(run.starts());
		rec::RecordedFrame frame;
		frame.sequence = ++run.sequence;
		frame.session = run.session.key;
		frame.startedNs = frame.completedNs = 1'000'001'000;
		frame.utcMs = run.context.startedUtcMs + 1000;
		for (quint64 at = 0; at < id; ++at) {
			frame.rows[at].field = at;
			frame.rows[at].width = 4;
		}
		frame.count = int(id);
		CHECK(run.store.submit(frame) == rec::RecordingStore::Submission::Queued && run.ends());
	}
	Shown shown(R"(
TelemetryWindow {
    id: window
    width: 880; height: 520; visible: true
    property string file
    property TelemetryHistory past: TelemetryHistory { id: past; file: window.file }
    TelemetryHistoryPanel { objectName: "panel"; anchors.fill: parent; history: past; paths: ["motor/Speed"] }
}
)", {{QStringLiteral("file"), QDir(folder).filePath(QStringLiteral("finds.sqlite"))}});
	CHECK(await([&] { return shown.look().runs().size() == 1; }) && shown.settled());
	shown.press("trendAddValue");
	auto* filter = shown.object("trendValueFilter");
	CHECK(await([&] { return shown.open("trendValuePopup") && shown.seen("trendValue_0"); }) && filter);
	const auto finds = [&](const char* text) {
		filter->setProperty("text", QString::fromUtf8(text));
		QTest::qWait(60);
		QStringList out;
		for (int row = 0; row < 8; ++row)
			if (auto* each = shown.seen(qPrintable(QStringLiteral("trendValue_%1").arg(row))))
				out << each->property("path").toString();
		std::printf("  \"%s\": %s\n", text, qPrintable(out.join(QStringLiteral(" | "))));
		return out;
	};
	CHECK(finds("").size() == 8);
	CHECK(finds("metrology / harm.H3") == QStringList({"metrology/harmonics/phaseA/H3", "metrology/harmonics/phaseB/H3"}));
	CHECK(finds("phaseA/h3") == QStringList({"metrology/harmonics/phaseA/H3"}));
	CHECK(finds("3") == QStringList({"metrology/harmonics/phaseA/H13", "metrology/harmonics/phaseA/H3", "metrology/harmonics/phaseB/H3"}));
	// The name that begins with it, then the one that has it, then what is in a group of that name.
	CHECK(finds("speed") == QStringList({"motor/Speed", "motor/MaxSpeed", "speed/Limit"}));
	CHECK(finds("device") == QStringList({"device/Config.Gain", "device/Config.Mode"}));
	CHECK(finds("config") == QStringList({"device/Config.Gain", "device/Config.Mode"}));
	CHECK(finds("device/Config.Mode") == QStringList({"device/Config.Mode"}));
	CHECK(finds("/").size() == 8 && !shown.seen("trendValuesSimilar"));
	CHECK(finds("nothing like it").isEmpty() && shown.seen("trendValuesNone") && !shown.seen("trendValuesSimilar"));
	// Typed in haste: the nearest ones under a word that says so, and none of them is gone to until somebody does.
	CHECK(finds("mtrspd") == QStringList({"motor/Speed", "motor/MaxSpeed"}));
	auto* list = shown.seen("trendValues");
	CHECK(shown.text("trendValuesSimilar") == QStringLiteral("No recorded value matches. Similar:") && !shown.seen("trendValuesNone") && list && list->property("currentIndex").toInt() == -1);
	CHECK(list->height() >= list->property("contentHeight").toDouble()); // both are in sight, and no bar says that there are more
	shown.picture("similar");
	auto* typed = shown.seen("trendValueFilter");
	typed->forceActiveFocus(Qt::TabFocusReason);
	shown.key(Qt::Key_Return);
	CHECK(shown.look().watchTraces().plotted().size() == 1);
	shown.key(Qt::Key_Down);
	CHECK(list->property("currentIndex").toInt() == 0);
	shown.key(Qt::Key_Space);
	CHECK(await([&] { return shown.look().watchTraces().plotted().isEmpty(); })); // motor/Speed was drawn from the start
	CHECK(finds("max").size() == 1 && !shown.seen("trendValuesSimilar") && list->property("currentIndex").toInt() == 0);
}

// A day as the names of runs say it: with the year where it is another one than this.
QString dayNamed(const QDate& day)
{
	return QLocale().toString(day, day.year() == QDate::currentDate().year() ? QStringLiteral("d MMM") : QStringLiteral("d MMM yyyy"));
}

// Every time has its day: under the first label and each day's, and beside the run where another day is in view. A press on a
// day shows it from midnight to midnight, also the one of 23 hours; D and the Page keys turn them.
void panelDays(const QString& root)
{
	const auto folder = QFileInfo(root).canonicalFilePath();
	const QDate first(2026, 3, 2);
	const auto start = first.startOfDay().addSecs(8 * 3600).toMSecsSinceEpoch();
	CHECK(wrote(folder, QStringLiteral("week.sqlite"), start, 7 * 86400, 60));
	Shown shown(R"(
TelemetryWindow {
    id: window
    width: 880; height: 420; visible: true
    property string file
    property TelemetryHistory past: TelemetryHistory { id: past; file: window.file }
    TelemetryHistoryPanel { objectName: "panel"; anchors.fill: parent; history: past; paths: ["load/V0000"] }
}
)", {{QStringLiteral("file"), QDir(folder).filePath(QStringLiteral("week.sqlite"))}});
	CHECK(await([&] { return shown.look().runs().size() == 1; }) && shown.settled());
	QTest::qWait(200);
	auto& graph = shown.graph();
	const auto name = [](const QDate& day) { return QLocale().toString(day, QStringLiteral("d MMM")); };
	const auto shows = [&](const QDate& day) {
		const auto from = day.startOfDay().toMSecsSinceEpoch(), to = day.addDays(1).startOfDay().toMSecsSinceEpoch();
		return !graph.showAll() && std::abs(graph.rightUtcMs() - double(to)) < 2 && std::abs(graph.spanSeconds() * 1000 - double(to - from)) < 2;
	};
	const auto dayLink = [&](const QDate& day) -> QQuickItem* {
		for (auto* each : shown.all("plotDay"))
			if (each->property("day").toMap()[QStringLiteral("text")] == name(day))
				return each;
		return nullptr;
	};
	const auto run = [&] { return shown.text("trendRunPicker"); };
	CHECK(run() == QStringLiteral("%1 08:00").arg(dayNamed(first)) && await([&] { return dayLink(first.addDays(3)); }));
	shown.press(dayLink(first.addDays(3)));
	std::printf("a day pressed: \"%s\"\n", qPrintable(run()));
	SOON(shows(first.addDays(3)) && run() == QStringLiteral("%1 08:00, at %2").arg(dayNamed(first), dayNamed(first.addDays(3))));
	graph.forceActiveFocus(Qt::TabFocusReason);
	shown.key(Qt::Key_PageDown);
	SOON(shows(first.addDays(4)));
	shown.key(Qt::Key_PageUp);
	shown.key(Qt::Key_PageUp);
	SOON(shows(first.addDays(2)));
	// Part of a day, then D: the whole of it. The day the run began is not said beside it.
	graph.showBetween(double(start) + 3'600'000, double(start) + 7'200'000);
	// The pointer's place is of another day now: the picture knows it once it is drawn.
	SOON(std::abs(graph.rightUtcMs() - double(start) - 7'200'000) < 2 && !shown.find("historyPlot")->property("cursorInView").toBool());
	QTest::qWait(60);
	shown.key(Qt::Key_D);
	SOON(shows(first) && run() == QStringLiteral("%1 08:00").arg(dayNamed(first)));
	shown.key(Qt::Key_4);
	SOON(graph.showAll());
	// The spans are the week's: "1 day" is one from midnight to midnight.
	shown.key(Qt::Key_3);
	SOON(shows(first.addDays(7)));
	shown.key(Qt::Key_4);

	// A reading in seconds, the last to be there, and none before: no number without its time.
	SOON(!shown.seen("plotChipValue"));

	// The day the clocks change, where they do.
	const auto zone = QTimeZone::systemTimeZone();
	const auto change = zone.nextTransition(QDateTime(QDate(2026, 1, 15), QTime(12, 0)));
	if (change.atUtc.isValid()) {
		const auto day = change.atUtc.toLocalTime().date();
		CHECK(wrote(folder, QStringLiteral("clocks.sqlite"), day.addDays(-3).startOfDay().toMSecsSinceEpoch(), 6 * 86400, 60));
		shown.window->setProperty("file", QDir(folder).filePath(QStringLiteral("clocks.sqlite")));
		CHECK(await([&] { return shown.look().databasePath().endsWith(QStringLiteral("clocks.sqlite")) && shown.look().runs().size() == 1; }) && shown.settled());
		CHECK(await([&] { return dayLink(day.addDays(-1)); }));
		shown.press(dayLink(day.addDays(-1)));
		SOON(shows(day.addDays(-1)));
		graph.forceActiveFocus(Qt::TabFocusReason);
		shown.key(Qt::Key_PageDown);
		std::printf("the clocks change on %s: %.0f h are shown\n", qPrintable(name(day)), graph.spanSeconds() / 3600);
		SOON(shows(day) && std::abs(graph.spanSeconds() - 86400) > 1000);
		shown.key(Qt::Key_PageDown);
		SOON(shows(day.addDays(1)));
	} else {
		std::printf("the clocks do not change here\n");
	}

	// A day under the first label, and none over another, however long the run and however narrow the place.
	bool good = true;
	for (const int days : {1, 7, 40, 400}) {
		const auto file = QStringLiteral("d%1.sqlite").arg(days);
		CHECK(wrote(folder, file, start, days * 86400LL, std::max(60, days * 86400 / 4000)));
		shown.window->setProperty("file", QDir(folder).filePath(file));
		CHECK(await([&] { return shown.look().databasePath().endsWith(file) && shown.look().runs().size() == 1; }) && shown.settled());
		for (const int width : {320, 520, 880, 1200}) {
			shown.size(width, 420);
			QTest::qWait(150);
			const auto rects = graph.timeLabelRects();
			const auto labels = graph.timeLabels();
			const auto places = graph.dayLabels();
			bool clear = !rects.isEmpty() && !places.isEmpty() && rects[0].toRectF().contains(places[0].toMap()[QStringLiteral("rect")].toRectF());
			for (qsizetype i = 1; i < rects.size(); ++i)
				clear = clear && rects[i].toRectF().left() >= rects[i - 1].toRectF().right();
			if (!clear || width == 320)
				std::printf("%d days at %d px: %s%s\n", days, width, qPrintable(QString(labels.join(QStringLiteral(" | "))).replace(QLatin1Char('\n'), QLatin1Char(' '))), clear ? "" : ", NOT CLEAR");
			good = clear && good;
		}
	}
	CHECK(good);
}

// The clocks go forward in spring and back in autumn: each mark of the axis stands where a clock on the wall said its time,
// before the change and after it. An hour that there was not has no mark, one that there was twice has both.
void panelClocks(const QString& root)
{
	const auto folder = QFileInfo(root).canonicalFilePath();
	const auto zone = QTimeZone::systemTimeZone();
	const auto local = [](double utcMs) { return QDateTime::fromMSecsSinceEpoch(qint64(utcMs)); };
	auto from = QDateTime(QDate(2026, 1, 15), QTime(12, 0));
	if (!zone.nextTransition(from).atUtc.isValid()) {
		std::printf("the clocks do not change here\n");
		return;
	}
	Shown shown(R"(
TelemetryWindow {
    id: window
    width: 1200; height: 420; visible: true
    property string file
    property TelemetryHistory past: TelemetryHistory { id: past; file: window.file }
    TelemetryHistoryPanel { objectName: "panel"; anchors.fill: parent; history: past; paths: ["load/V0000"] }
}
)", {});
	bool good = true;
	for (int nth = 0; nth < 2; ++nth) {
		const auto change = zone.nextTransition(from);
		CHECK(change.atUtc.isValid());
		from = change.atUtc.addDays(1);
		const auto at = change.atUtc.toMSecsSinceEpoch();
		const auto day = local(double(at)).date();
		const auto file = QStringLiteral("clocks%1.sqlite").arg(nth);
		CHECK(wrote(folder, file, day.addDays(-3).startOfDay().toMSecsSinceEpoch(), 7 * 86400, 60));
		shown.window->setProperty("file", QDir(folder).filePath(file));
		CHECK(await([&] { return shown.look().databasePath().endsWith(file) && shown.look().runs().size() == 1; }) && shown.settled());
		auto& graph = shown.graph();
		const int moved = change.offsetFromUtc - zone.offsetFromUtc(change.atUtc.addSecs(-1));
		std::printf("%s: the clocks go %s\n", qPrintable(day.toString(Qt::ISODate)), moved > 0 ? "forward" : "back");
		// As much as there is, and then less and less of it, with the change in the middle and near either end.
		for (const double hours : {168.0, 72.0, 30.0, 24.0, 12.0, 9.0, 6.0, 3.0, 1.0, 0.3})
			for (const double before : {0.5, 0.1, 0.9}) {
				const double left = double(at) - hours * before * 3'600'000, right = left + hours * 3'600'000;
				graph.showBetween(left, right);
				QTest::qWait(60);
				const auto area = graph.plotArea();
				const double perPx = graph.spanSeconds() * 1000 / area.width(), begins = graph.rightUtcMs() - graph.spanSeconds() * 1000;
				const auto labels = graph.timeLabels();
				const auto rects = graph.timeLabelRects();
				QStringList wrong;
				for (qsizetype i = 0; i < labels.size(); ++i) {
					const auto box = rects[i].toRectF();
					const auto time = local(begins + (box.center().x() - area.left()) * perPx);
					const auto text = labels[i].section(QLatin1Char('\n'), 0, 0);
					// The time on the label, or the day, and how far from there it stands.
					const auto clock = QTime::fromString(text, text.size() > 5 ? QStringLiteral("HH:mm:ss") : QStringLiteral("HH:mm"));
					const auto midnight = clock.isValid() ? 0 : std::min(std::abs(time.date().startOfDay().msecsTo(time)), std::abs(time.date().addDays(1).startOfDay().msecsTo(time)));
					const auto off = clock.isValid() ? std::abs(time.time().msecsSinceStartOfDay() - clock.msecsSinceStartOfDay()) : int(midnight);
					if (std::min(off, 86'400'000 - off) > 2 * perPx)
						wrong << QStringLiteral("%1 at %2").arg(labels[i].simplified(), time.toString(QStringLiteral("d MMM HH:mm:ss")));
					if (i && box.left() < rects[i - 1].toRectF().right())
						wrong << QStringLiteral("%1 over %2").arg(labels[i].simplified(), labels[i - 1].simplified());
				}
				// A day's link is the day, from midnight to midnight, and stands under a time of it.
				const auto places = graph.dayLabels();
				for (const auto& each : places) {
					const auto link = each.toMap();
					const auto under = local(begins + (link[QStringLiteral("rect")].toRectF().center().x() - area.left()) * perPx + 2 * perPx).date();
					if (QLocale().toString(under, QStringLiteral("d MMM")) != link[QStringLiteral("text")].toString().section(QLatin1Char(' '), 0, 1) ||
					    link[QStringLiteral("utcMs")].toDouble() != double(under.startOfDay().toMSecsSinceEpoch()) ||
					    link[QStringLiteral("untilUtcMs")].toDouble() != double(under.addDays(1).startOfDay().toMSecsSinceEpoch()))
						wrong << QStringLiteral("the link %1 under %2").arg(link[QStringLiteral("text")].toString(), under.toString(Qt::ISODate));
				}
				// By the hour every hour is there, by what a clock said at each.
				if (hours == 9.0 || hours == 12.0) {
					QStringList said, all;
					for (const auto& label : labels)
						said << label.section(QLatin1Char('\n'), 0, 0);
					for (qint64 hour = qint64(std::ceil(begins / 3'600'000)) * 3'600'000; double(hour) <= graph.rightUtcMs(); hour += 3'600'000)
						all << local(double(hour)).toString(QStringLiteral("HH:mm"));
					// The edge may cut the first and the last.
					const auto inside = all.join(QLatin1Char(' ')), seen = said.join(QLatin1Char(' '));
					if (said.size() < all.size() - 2 || !inside.contains(seen))
						wrong << QStringLiteral("the hours are %1, and the axis has %2").arg(inside, seen);
				}
				if (!wrong.isEmpty() || (hours == 9.0 && before == 0.5))
					std::printf("  %g h, %g of them before: %s%s\n", hours, before, qPrintable(labels.join(QStringLiteral(" | ")).replace(QLatin1Char('\n'), QLatin1Char(' '))),
					            wrong.isEmpty() ? "" : qPrintable(QStringLiteral("\n    WRONG: ") + wrong.join(QStringLiteral("; "))));
				good = good && wrong.isEmpty() && !labels.isEmpty();
			}
		shown.picture(nth ? "clocks-autumn" : "clocks-spring");
		// The axis says how far from UTC the time in view is, and both where the clocks change in it.
		const auto distance = [&](double left, double right) {
			graph.showBetween(left, right);
			QTest::qWait(60);
			QVariant said;
			CHECK(QMetaObject::invokeMethod(shown.find("historyPlot"), "utcOffset", Q_RETURN_ARG(QVariant, said)));
			return said.toString();
		};
		const auto words = [&](qint64 utcMs) { return QStringLiteral("UTC") + local(double(utcMs)).toOffsetFromUtc(local(double(utcMs)).offsetFromUtc()).toString(Qt::ISODate).right(6).replace(QLatin1Char('-'), QChar(0x2212)); };
		constexpr double hour = 3'600'000;
		const auto before = distance(double(at) - 30 * hour, double(at) - 6 * hour), over = distance(double(at) - 6 * hour, double(at) + 6 * hour), after = distance(double(at) + 6 * hour, double(at) + 30 * hour);
		std::printf("  the axis: %s; %s; %s\n", qPrintable(before), qPrintable(over), qPrintable(after));
		good = good && before == words(at - 1) && after == words(at) && over == QStringLiteral("%1, then %2").arg(before, after) && before != after;
	}
	CHECK(good);
}

// A value of an earlier run laid over this one: both from their start by themselves, for by the clock they are days apart, and a
// line says so with the way back. With the last of them the axis goes back, but not where a person has chosen it since.
void panelLaid(const QString& root)
{
	const auto folder = QFileInfo(root).canonicalFilePath();
	const auto start = QDateTime(QDate(2026, 3, 3), QTime(8, 0)).toMSecsSinceEpoch();
	CHECK(wrote(folder, QStringLiteral("a.sqlite"), start, 3000, 1, {{1000, 1200}}) && wrote(folder, QStringLiteral("a.sqlite"), start + 5 * 86'400'000LL, 4000));
	Shown shown(R"(
TelemetryWindow {
    id: window
    width: 880; height: 520; visible: true
    property string folder
    TelemetryHistory { id: past; file: window.folder + "/a.sqlite" }
    TelemetryHistoryPanel { objectName: "panel"; anchors.fill: parent; history: past; paths: ["load/V0000"] }
}
)", {{QStringLiteral("folder"), folder}});
	auto& look = shown.look();
	CHECK(await([&] { return look.runs().size() == 2; }) && shown.settled() && !look.fromStart());
	const auto day = QLocale().toString(QDate(2026, 3, 3), QStringLiteral("d MMM"));
	const auto laid = QStringLiteral("load/V0000 \u00b7 %1 08:00").arg(day);
	const auto lay = [&] {
		shown.press("trendAddValue");
		CHECK(await([&] { return shown.open("trendValuePopup"); }));
		// One other run: straight to its values.
		shown.press("trendFromAnotherRun");
		const auto row = [&]() -> QQuickItem* {
			for (const auto* name : {"trendValue_0", "trendValue_1", "trendValue_2"})
				if (auto* each = shown.seen(name); each && each->property("path").toString() == QStringLiteral("load/V0000"))
					return each;
			return nullptr;
		};
		CHECK(await([&] { return row() != nullptr && !look.busy(); }));
		QTest::qWait(100);
		shown.press(row());
		shown.key(Qt::Key_Escape);
		CHECK(await([&] { return look.watchTraces().isPlotted(laid); }) && shown.settled());
	};
	const auto note = [&] { return shown.text("historyLineText", "historyNote"); };
	lay();
	std::printf("laid over it: %s; \"%s\"\n", qPrintable(look.watchTraces().plotted().join(QStringLiteral(", "))), qPrintable(note()));
	// All of it, on both sides of its break.
	const auto* kept = look.watchTraces().readings(laid);
	const auto drawn = std::count_if(kept->begin(), kept->end(), [](const auto& each) { return !std::isnan(each.value); });
	CHECK(look.fromStart() && shown.graph().fromStart() && note() == QStringLiteral("Both runs are drawn from their start.") && drawn == 2801);
	look.remove(laid);
	CHECK(await([&] { return !look.fromStart() && note().isEmpty(); }));
	lay();
	shown.press(shown.seen("historyLineLink", shown.seen("historyNote")));
	CHECK(await([&] { return !look.fromStart() && !shown.graph().fromStart() && note().isEmpty(); }) && look.watchTraces().isPlotted(laid));
	look.remove(laid);
	// The person's own choice of the axis stays, whatever is laid and taken off.
	shown.graph().setFromStart(true);
	CHECK(await([&] { return look.fromStart(); }));
	lay();
	SOON(note().isEmpty());
	look.remove(laid);
	QTest::qWait(100);
	SOON(look.fromStart());
}

// The history changed, taken away and given back, the recorder gone, another file named while a table is saved: the panel
// shows what there is, a table that was being saved leaves nothing, and nothing is said in the output.
void panelChanges(const QString& root)
{
	CHECK(SlowDriver::plugin() != nullptr);
	QSqlDatabase::registerSqlDriver(QStringLiteral("QSQLITE"), new QSqlDriverCreator<SlowDriver>);
	const auto folder = QFileInfo(root).canonicalFilePath();
	CHECK(wrote(folder, QStringLiteral("a.sqlite"), 1'763'200'000'000, 30000) && wrote(folder, QStringLiteral("b.sqlite"), 1'763'300'000'000, 500));
	Device device;
	Shown shown(R"(
TelemetryWindow {
    id: window
    width: 880; height: 420; visible: true
    property alias port: dev.port
    property string folder
    property string file: folder + "/a.sqlite"
    property int shows: 0
    property bool records: false
    property TelemetrySession dev: TelemetrySession { id: dev }
    property Loader made: Loader { active: window.records; sourceComponent: TelemetryRecorder { session: dev; file: window.folder + "/own.sqlite"; paths: ["measure/Voltage"]; interval: 50; active: true } }
    property TelemetryHistory first: TelemetryHistory { id: first; file: window.file }
    property TelemetryHistory second: TelemetryHistory { id: second; recorder: window.made.item }
    TelemetryHistoryPanel { objectName: "panel"; anchors.fill: parent; history: window.shows === 0 ? first : window.shows === 1 ? second : null; paths: ["load/V0000", "measure/Voltage"] }
}
)", {{QStringLiteral("port"), int(device.listener.port())}, {QStringLiteral("folder"), folder}});
	auto& session = *shown.window->property("dev").value<ux::TelemetrySession*>();
	const auto is = [&](const char* file) {
		return await([&] {
			return shown.look().databasePath().endsWith(QLatin1String(file)) && !shown.look().runs().isEmpty() && !shown.look().busy() && shown.seen("plotView");
		}, 20000);
	};
	const auto save = [&](const char* name) {
		QVariant begun;
		return QMetaObject::invokeMethod(shown.object("historySaves"), "begin", Q_RETURN_ARG(QVariant, begun), Q_ARG(QVariant, QStringLiteral("run")),
		                                 Q_ARG(QVariant, QUrl::fromLocalFile(QDir(folder).filePath(QLatin1String(name))))) && begun.toBool();
	};
	const auto files = [&] { return QDir(folder).entryList({QStringLiteral("*.csv*")}, QDir::Files).size(); };
	CHECK(is("a.sqlite"));
	SlowDriver::waitMs = 200;
	CHECK(save("one.csv") && await([&] { return shown.seen("historySaving"); }));
	shown.window->setProperty("file", QDir(folder).filePath(QStringLiteral("b.sqlite")));
	SlowDriver::waitMs = 0;
	CHECK(is("b.sqlite") && await([&] { return !shown.seen("historySaving"); }));
	QTest::qWait(300);
	std::printf("another file while a table was saved: %s\n", files() ? "a table is there" : "no table is left");
	// The recording's own: the table begun from the file before is whole or not at all.
	CHECK(files() == 0 || rowsOf(QDir(folder).filePath(QStringLiteral("one.csv"))) == 30000);
	for (int round = 0; round < 3; ++round) {
		// With a list open, which goes with its button.
		const std::pair<const char*, const char*> lists[] = {{"trendRunPicker", "trendRunPopup"}, {"trendAddValue", "trendValuePopup"}, {"historySave", "historySaveList"}};
		shown.press(lists[round].first);
		CHECK(await([&] { return shown.open(lists[round].second); }));
		shown.window->setProperty("shows", 2);
		CHECK(await([&] { return !shown.open(lists[round].second); }));
		CHECK(await([&] { return shown.text("historyEmptyText").startsWith(QStringLiteral("This panel was not told what to show.")); }));
		shown.window->setProperty("shows", 0);
		CHECK(is("b.sqlite"));
	}
	shown.window->setProperty("records", true);
	shown.window->setProperty("shows", 1);
	CHECK(session.open() && is("own.sqlite") && await([&] { return shown.text("historyStateWord") == QStringLiteral("Recording"); }));
	// Its recorder goes, with the list of runs open.
	shown.press("trendRunPicker");
	shown.window->setProperty("records", false);
	CHECK(await([&] { return !shown.seen("historyState"); }));
	QTest::qWait(200);
	shown.key(Qt::Key_Escape);
	shown.window->setProperty("shows", 0);
	CHECK(is("b.sqlite"));
	SlowDriver::waitMs = 200;
	CHECK(save("two.csv"));
	delete shown.window;
	SlowDriver::waitMs = 0;
	QTest::qWait(300);
	CHECK(!QFile::exists(QDir(folder).filePath(QStringLiteral("two.csv"))));
}

// The name folds the panel only where that gives somebody room: in a column with something else that fills it, and always
// when it is folded. Two of them in one column fold and open again.
void panelFolds(const QString& root)
{
	const auto folder = QFileInfo(root).canonicalFilePath();
	CHECK(wrote(folder, QStringLiteral("a.sqlite"), 1'763'200'000'000, 500));
	Shown shown(R"(
TelemetryWindow {
    id: window
    width: 880; height: 640; visible: true
    property string folder
    property bool two: false
    TelemetryHistory { id: past; file: window.folder + "/a.sqlite" }
    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        TelemetryHistoryPanel { objectName: "panel"; history: past; paths: ["load/V0000"] }
        TelemetryHistoryPanel { objectName: "second"; visible: window.two; title: "Another"; history: past; paths: ["load/V0001"] }
        Label { text: "the program's own" }
    }
}
)", {{QStringLiteral("folder"), folder}});
	CHECK(await([&] { return shown.look().runs().size() == 1; }) && shown.settled());
	const auto tall = [&](const char* name) { return shown.find(name)->height(); };
	// It fills the window alone: a name, no arrow.
	SOON(!shown.seen("panelFold") && shown.text("historyName") == QStringLiteral("History") && tall("panel") > 500);
	shown.window->setProperty("two", true);
	CHECK(await([&] { return shown.all("panelFold").size() == 2; }));
	QTest::qWait(100);
	auto* second = shown.find("second");
	shown.press(shown.seen("panelFold", shown.panel));
	CHECK(await([&] { return tall("panel") < 40 && tall("second") > 500; }));
	std::printf("folded: \"%s\"\n", qPrintable(shown.text("historyLastLine")));
	SOON(shown.text("historyLastLine").contains(QStringLiteral(" to ")) && !shown.seen("plotView", shown.panel));
	// The one that is left fills the window: folded it would give room to nobody, and has no arrow. The program may fold it
	// all the same, and then each has its own to come back by, with the keys too.
	SOON(!shown.seen("panelFold", second) && shown.text("historyName", "second") == QStringLiteral("Another"));
	second->setProperty("folded", true);
	CHECK(await([&] { return tall("second") < 40 && tall("panel") < 40 && shown.seen("panelFold", second) && shown.seen("panelFold", shown.panel); }));
	shown.picture("folded");
	shown.seen("panelFold", second)->forceActiveFocus(Qt::TabFocusReason);
	shown.key(Qt::Key_Return);
	CHECK(await([&] { return tall("second") > 500 && tall("panel") < 40; }));
	// Folded there is the arrow, whatever else there is.
	shown.window->setProperty("two", false);
	CHECK(await([&] { return shown.seen("panelFold", shown.panel); }));
	shown.press(shown.seen("panelFold", shown.panel));
	CHECK(await([&] { return tall("panel") > 500 && shown.seen("plotView", shown.panel); }));
	// Without a name there is neither.
	shown.panel->setProperty("title", QString());
	CHECK(await([&] { return !shown.seen("panelFold") && !shown.seen("historyName") && shown.seen("trendRunPicker"); }));
}

// Traces of a program's own, made in C++, list a run by its sessions: the list does not say that each row is a run.
void panelSessions(const QString& root)
{
	const auto folder = QFileInfo(root).canonicalFilePath();
	CHECK(wrote(folder, QStringLiteral("room.sqlite"), QDateTime(QDate(2026, 3, 3), QTime(8, 0)).toMSecsSinceEpoch(), 600, 1, {{200, 260}}));
	ux::RecordedTraces own;
	own.setFolder(folder);
	CHECK(own.open(QStringLiteral("room.sqlite")) && await([&] { return !own.busy() && own.runs().size() == 2; }));
	Shown shown(R"(
TelemetryWindow {
    id: window
    width: 880; height: 420; visible: true
    property var own
    TelemetryHistoryPanel { objectName: "panel"; anchors.fill: parent; traces: window.own }
}
)", {{QStringLiteral("own"), QVariant::fromValue(&own)}});
	shown.press("trendRunPicker");
	SOON(shown.open("trendRunPopup") && shown.seen("trendRun_1") && !shown.seen("historyRunsTitle"));
}

// Runs of several devices: each device has its name over its runs, the one recorded last first, as it is called now; and
// beside them the newest run of each recording that the host has beside this file. Of one device alone nothing is said.
void panelDevices(const QString& root)
{
	const auto folder = QFileInfo(root).canonicalFilePath();
	QTemporaryDir own;
	auto& names = ux::DeviceNames::instance();
	names.setFile(own.filePath(QStringLiteral("device-names.json")));
	const auto done = qScopeGuard([&] { names.setFile({}); });
	const auto pump = QStringLiteral("1D003F001251333239353333"), other = QStringLiteral("2A004B001251333239353333"), third = QStringLiteral("3B005C001251333239353333");
	const auto file = [&](const char* name, const std::vector<std::pair<int, QString>>& runs) {
		for (const auto& [hour, id] : runs) {
			Writer run(folder, QLatin1String(name), hour, 2, QStringLiteral("Run"));
			if (!id.isEmpty()) {
				run.context.sourceId = id;
				run.context.sourceConfidence = QStringLiteral("device");
			}
			CHECK(run.starts() && run.reads(30) && run.ends());
		}
	};
	file("bench.sqlite", {{0, pump}, {5, other}, {10, pump}, {12, {}}, {14, pump}});
	file("one.sqlite", {{0, pump}, {5, pump}});
	file("beside.sqlite", {{3, third}, {20, third}});
	struct Host : ux::RecordedTraces {
		Host() { setWholeRuns(); }
		using ux::RecordedTraces::setBeside;
		using ux::RecordedTraces::setKnownDevices;
	} host;
	host.setFolder(folder);
	CHECK(names.setName(pump, QStringLiteral("Pump %1 3")).isEmpty());
	CHECK(host.open(QStringLiteral("bench.sqlite")) && await([&] { return !host.busy() && host.runs().size() == 5; }));
	Shown shown(R"(
TelemetryWindow {
    id: window
    width: 880; height: 620; visible: true
    property var own
    TelemetryHistoryPanel { objectName: "panel"; anchors.fill: parent; traces: window.own }
}
)", {{QStringLiteral("own"), QVariant::fromValue(&host)}});
	state = {};
	const auto opens = [&](bool there) {
		// The button has another width with other words: pressed as that changes, it is not let go on it.
		QTest::qWait(60);
		if (shown.open("trendRunPopup") != there)
			shown.press("trendRunPicker");
		SOON(shown.open("trendRunPopup") == there);
		QTest::qWait(60);
	};
	// From the top: a heading, and how many runs under it: "Pump 3: 3".
	const auto listed = [&] {
		auto* list = qobject_cast<QQuickItem*>(shown.object("trendRuns"));
		QList<std::pair<double, QString>> all;
		for (auto* heading : shown.all("trendRunsOf", list))
			all.append({shown.box(heading).y(), heading->property("text").toString()});
		for (int at = 0; at < 12; ++at)
			if (auto* row = shown.seen(qPrintable(QStringLiteral("trendRun_%1").arg(at)), list))
				all.append({shown.box(row).y(), QString()});
		std::sort(all.begin(), all.end());
		QStringList out;
		int under = 0;
		for (const auto& [y, text] : std::as_const(all)) {
			if (!text.isEmpty()) {
				out << text + QStringLiteral(": 0");
				under = 0;
			} else if (!out.isEmpty()) {
				out.last().replace(QStringLiteral(": %1").arg(under), QStringLiteral(": %1").arg(under + 1));
				++under;
			} else {
				out << QStringLiteral("a run without a heading");
			}
		}
		return out;
	};
	const auto is = [&](const QStringList& wanted) {
		const bool good = await([&] { return listed() == wanted; }, 3000);
		if (!good)
			std::printf("  listed: %s\n", qPrintable(listed().join(QStringLiteral(" | "))));
		return good;
	};
	opens(true);
	shown.picture("devices");
	CHECK(is({QStringLiteral("Pump %1 3: 3"), QStringLiteral("Without an ID: 1"), QStringLiteral("2A004B0012\u20263333: 1")}));
	// Called otherwise while the list is open; and one that has said its own name.
	CHECK(names.setName(pump, QStringLiteral("Pump 3")).isEmpty() && is({QStringLiteral("Pump 3: 3"), QStringLiteral("Without an ID: 1"), QStringLiteral("2A004B0012\u20263333: 1")}));
	host.setKnownDevices({QVariantMap{{QStringLiteral("id"), other}, {QStringLiteral("name"), QStringLiteral("Inverter 2")}, {QStringLiteral("keeps"), true}}});
	CHECK(is({QStringLiteral("Pump 3: 3"), QStringLiteral("Without an ID: 1"), QStringLiteral("Inverter 2: 1")}));
	// A row is that row: the last one, by the keys, is the inverter's; and its button says whose it is, with the time first.
	auto* list = qobject_cast<QQuickItem*>(shown.object("trendRuns"));
	QTest::keyClick(shown.window, Qt::Key_End);
	while (list->property("currentIndex").toInt() < 4)
		QTest::keyClick(shown.window, Qt::Key_Down);
	QTest::keyClick(shown.window, Qt::Key_Return);
	SOON(host.run().value(QStringLiteral("device")) == other && !shown.open("trendRunPopup"));
	std::printf("  %s\n", qPrintable(shown.text("trendRunPicker")));
	SOON(shown.text("trendRunPicker").endsWith(QStringLiteral(" \u00b7 Inverter 2")) && shown.find("trendRunPicker")->property("tooltip").toString().startsWith(QStringLiteral("Inverter 2\n")));
	shown.picture("devices-chosen");
	// What lies beside this file: its newest run, under the name of its device, and a press shows it.
	host.setBeside({QVariantMap{{QStringLiteral("key"), QStringLiteral("beside.sqlite")}, {QStringLiteral("device"), third}, {QStringLiteral("runs"), 2},
	                            {QStringLiteral("startUtcMs"), 1'763'200'000'000 + 20 * 3'600'000LL}, {QStringLiteral("endUtcMs"), 1'763'200'003'000 + 20 * 3'600'000LL}}});
	opens(true);
	CHECK(is({QStringLiteral("3B005C0012\u20263333: 1"), QStringLiteral("Pump 3: 3"), QStringLiteral("Without an ID: 1"), QStringLiteral("Inverter 2: 1")}) && !shown.seen("trendRunsNote"));
	shown.picture("devices-beside");
	// The mark is where it was, on the run that is shown, though a heading has come over it.
	auto* again = qobject_cast<QQuickItem*>(shown.object("trendRuns"));
	if (again->property("currentIndex").toInt() != 5)
		std::printf("  the mark is on row %d\n", again->property("currentIndex").toInt());
	CHECK(again->property("currentIndex").toInt() == 5);
	CHECK(shown.saysIn("trendRun_0", QStringLiteral("The newest of 2 runs")));
	// It is being written: here, by another program, or it waits for its device; or it was cut short. Never as if it had ended. And there are
	// more of them than the host has looked at.
	const auto lies = [&](bool open, bool elsewhere, const QString& note) {
		host.setBeside({QVariantMap{{QStringLiteral("key"), QStringLiteral("beside.sqlite")}, {QStringLiteral("device"), third}, {QStringLiteral("runs"), 1}, {QStringLiteral("runId"), QStringLiteral("other-run")},
		                            {QStringLiteral("open"), open}, {QStringLiteral("elsewhere"), elsewhere}, {QStringLiteral("startUtcMs"), 1'763'200'000'000 + 20 * 3'600'000LL}, {QStringLiteral("endUtcMs"), 1'763'200'000'000 + 20 * 3'600'000LL}}}, note);
		const auto row = host.beside().value(0).toMap();
		return row.value(QStringLiteral("title")).toString() + QStringLiteral(" | ") + row.value(QStringLiteral("detail")).toString();
	};
	const auto ended = lies(false, false, {});
	CHECK(ended.endsWith(QStringLiteral(", 0 s | ")) && lies(true, false, {}).contains(QStringLiteral(" | Cut short: nothing was written after ")));
	CHECK(lies(true, true, {}).endsWith(QStringLiteral(" to now | Another program is recording it")));
	host.setLiveRunId(QStringLiteral("other-run"));
	CHECK(lies(true, false, QStringLiteral("The 40 newest of 73 recordings")).endsWith(QStringLiteral(" to now | Recording")));
	SOON(shown.saysIn("trendRun_0", host.beside().value(0).toMap().value(QStringLiteral("title")).toString()) && shown.saysIn("trendRun_0", QStringLiteral("Recording")));
	auto* rows = qobject_cast<QQuickItem*>(shown.object("trendRuns"));
	QMetaObject::invokeMethod(rows, "positionViewAtEnd");
	SOON(shown.seen("trendRunsNote") && shown.text("trendRunsNote") == QStringLiteral("The 40 newest of 73 recordings"));
	shown.picture("devices-note");
	QMetaObject::invokeMethod(rows, "positionViewAtBeginning");
	host.setLiveRunId({});
	// Two that are called the same are two: one without a name has its ID there, and the other one is called so.
	CHECK(names.setName(pump, QStringLiteral("3B005C0012\u20263333")).isEmpty());
	SOON(listed().filter(QStringLiteral("3B005C0012\u20263333")).size() == 2);
	CHECK(names.setName(pump, QStringLiteral("Pump 3")).isEmpty());
	shown.press("trendRun_0");
	SOON(host.databasePath().endsWith(QStringLiteral("beside.sqlite")) && !host.busy() && host.runs().size() == 2 && host.run().value(QStringLiteral("device")) == third && !shown.open("trendRunPopup"));
	// One device alone: nothing is said of it.
	host.setBeside({});
	CHECK(host.open(QStringLiteral("one.sqlite")) && await([&] { return !host.busy() && host.runs().size() == 2; }) && !host.ofSeveral());
	// Nor does another recording of it, or one of nobody beside one of nobody, change the list.
	host.setBeside({QVariantMap{{QStringLiteral("key"), QStringLiteral("beside.sqlite")}, {QStringLiteral("device"), pump}, {QStringLiteral("runs"), 1}}});
	CHECK(!host.ofSeveral() && host.beside().isEmpty());
	opens(true);
	SOON(shown.seen("trendRun_1") && !shown.seen("trendRun_2") && !shown.seen("trendRunsOf") && !shown.text("trendRunPicker").contains(QStringLiteral("Pump")));
	opens(false);
}

// In a window of another style, as Qt's wizard makes it, every word of the panel and of its lists is read: its colour and
// the ground's are the Theme's both. The run of this scenario's name says the style.
void panelStyles(const QString& root)
{
	const auto folder = QFileInfo(root).canonicalFilePath();
	CHECK(wrote(folder, QStringLiteral("a.sqlite"), 1'763'200'000'000, 500) && wrote(folder, QStringLiteral("a.sqlite"), 1'763'300'000'000, 500, 1, {{200, 260}}));
	Shown shown(R"(
Window {
    id: window
    width: 880; height: 480; visible: true; color: "white"
    property string folder
    readonly property color ground: Theme.surface
    TelemetryHistory { id: past; file: window.folder + "/a.sqlite" }
    TelemetryHistoryPanel { objectName: "panel"; anchors.fill: parent; history: past; paths: ["load/V0000"] }
}
)", {{QStringLiteral("folder"), folder}});
	CHECK(await([&] { return shown.look().runs().size() == 2; }) && shown.settled());
	const auto light = [](const QColor& color) {
		const auto part = [](double value) { return value <= 0.03928 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4); };
		return 0.2126 * part(color.redF()) + 0.7152 * part(color.greenF()) + 0.0722 * part(color.blueF());
	};
	const auto ground = shown.window->property("ground").value<QColor>();
	bool good = true;
	const auto read = [&](const char* button, const char* list) {
		shown.press(button);
		CHECK(await([&] { return shown.open(list); }));
		QTest::qWait(200);
		auto* content = shown.object(list)->property("contentItem").value<QQuickItem*>();
		int words = 0;
		std::function<void(QQuickItem*)> walk = [&](QQuickItem* item) {
			if (!item->isVisible())
				return;
			const auto text = item->property("text").toString();
			const auto color = item->property("color");
			if (!text.isEmpty() && color.isValid() && item->isEnabled() && !item->inherits("QQuickAbstractButton")) {
				const auto a = light(color.value<QColor>()), b = light(ground);
				const auto ratio = (std::max(a, b) + 0.05) / (std::min(a, b) + 0.05);
				++words;
				if (ratio < 4.5) {
					std::printf("%s: \"%s\" has %.1f:1\n", list, qPrintable(text), ratio);
					good = false;
				}
			}
			for (auto* child : item->childItems())
				walk(child);
		};
		walk(content);
		std::printf("%s: %d texts read\n", list, words);
		CHECK(words > 2);
		shown.picture(list);
		shown.key(Qt::Key_Escape);
	};
	read("trendRunPicker", "trendRunPopup");
	read("trendAddValue", "trendValuePopup");
	read("historySave", "historySaveList");
	CHECK(good);
}
} // namespace bench
