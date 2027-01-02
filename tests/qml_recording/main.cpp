// A recording made and shown from QML (DQ-1f), over a device served in this process
// by the SDK's DeviceListener: what is kept and how often, the device gone and
// back, other values, another file, a file that is none, two writers, the run
// followed as it is written, and the recording read back by itself. MIT.
#include "Bench.hpp"
#include <Telemetry/Recording/RecordedTraces.hpp>
#include <Telemetry/Recording/RecordedValues.hpp>
#include <Telemetry/Recording/RecordingHistory.hpp>
#include <Telemetry/Recording/RecordingPace.hpp>
#include <Telemetry/Recording/TelemetryHistory.hpp>
#include <Telemetry/TelemetryField.hpp>
#include <Telemetry/UX/TraceView.hpp>
#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFileInfo>
#include <QtCore/QMap>
#include <QtCore/QProcess>
#include <QtCore/QStandardPaths>
#include <QtCore/QTemporaryDir>
#include <QtCore/QThread>
#include <QtCore/QTimer>
#include <QtGui/QClipboard>
#include <QtGui/QGuiApplication>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlContext>
#include <QtQml/QQmlExpression>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtQuickControls2/QQuickStyle>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlError>
#include <QtSql/QSqlQuery>
#include <QtTest/QTest>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <array>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <set>
#include <thread>

namespace ux = telemetry::ux;
using namespace bench;

namespace {
// Every series of a recording, as any program reads it.
QVector<rec::HistorySeries> seriesOf(const QString& path)
{
	rec::RecordingHistory history;
	rec::HistoryRequest request;
	const QFileInfo file(path);
	request.folder = QFileInfo(file.absolutePath()).canonicalFilePath();
	request.file = file.fileName();
	request.mode = rec::HistoryRequest::Mode::Catalog;
	QVector<rec::HistorySeries> all;
	bool done = false;
	QObject::connect(&history, &rec::RecordingHistory::finished, &history, [&](const rec::HistoryResult& result) {
		if (!result.error.isEmpty())
			std::fprintf(stderr, "reading back: %s\n", qPrintable(result.error));
		all = result.seriesList;
		done = true;
	});
	CHECK(history.query(request) != 0 && await([&] { return done; }));
	return all;
}

void recording(const QString& folder)
{
	Device device;
	QQmlApplicationEngine engine;
	engine.setInitialProperties({{QStringLiteral("port"), int(device.listener.port())}, {QStringLiteral("folder"), folder}});
	engine.loadData(R"(
import QtQuick
import Telemetry
import Telemetry.Recording
TelemetryWindow {
    id: window
    width: 900; height: 420; visible: true
    property alias port: dev.port
    property string folder
    property bool keep: false
    property string name: "first.sqlite"
    property list<string> kept: ["measure/Voltage", "device/Mode"]
    property TelemetrySession dev: TelemetrySession { id: dev }
    // Another widget wants it ten times as often.
    property TelemetryField quick: TelemetryField { session: dev; path: "measure/Voltage"; interval: 20 }
    property TelemetryRecorder recorder: TelemetryRecorder {
        id: recorder
        session: dev
        file: window.folder + "/" + window.name
        paths: window.kept
        interval: 200
        active: window.keep
    }
    property TelemetryHistory past: TelemetryHistory { id: past; recorder: recorder }
    TelemetryHistoryPlot {
        objectName: "plot"
        anchors.fill: parent
        history: past
        paths: ["measure/Voltage", "device/Mode"]
    }
}
)", QUrl(QStringLiteral("qrc:/recording.qml")));
	CHECK(engine.rootObjects().size() == 1);
	auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
	CHECK(window);
	auto& session = *window->property("dev").value<ux::TelemetrySession*>();
	auto& recorder = *window->property("recorder").value<ux::TelemetryRecorder*>();
	// The plot's own look into the history.
	auto* plot = window->findChild<QObject*>(QStringLiteral("plot"));
	CHECK(plot && plot->findChild<ux::TelemetryHistoryTraces*>());
	auto& past = *plot->findChild<ux::TelemetryHistoryTraces*>();
	auto& traces = past.watchTraces();
	const auto first = QDir(QFileInfo(folder).canonicalFilePath()).filePath(QStringLiteral("first.sqlite"));
	state = [&] {
		std::fprintf(stderr, "recorder: recording %d saved %.0f run %s problem '%s'\nhistory: %s writing %d busy %d live %s error '%s'\n",
		             recorder.recording(), recorder.saved(), qPrintable(recorder.runId()), qPrintable(recorder.problem()),
		             qPrintable(past.databasePath()), past.writing(), past.busy(), qPrintable(past.liveRunId()), qPrintable(past.problem()));
		for (const auto& each : past.runs())
			std::fprintf(stderr, "  run %s session %lld %s\n", qPrintable(each.toMap().value(QStringLiteral("runId")).toString()),
			             each.toMap().value(QStringLiteral("session")).toLongLong(), qPrintable(each.toMap().value(QStringLiteral("detail")).toString()));
	};

	// The runs of the file, and how many sessions its newest has: exactly so many,
	// and no more a while later.
	const auto holds = [&](int runs, int sessions = 1) {
		const auto newest = [&] { return past.runs().value(0).toMap().value(QStringLiteral("sessions")).toInt(); };
		if (!await([&] { return past.runs().size() >= runs && newest() >= sessions; }))
			return false;
		QTest::qWait(400);
		past.refresh();
		QTest::qWait(400);
		return past.runs().size() == runs && newest() == sessions;
	};

	// Not asked to: nothing is read for it and no file is made.
	CHECK(session.open() && await([&] { return session.connected(); }));
	QTest::qWait(100);
	CHECK(!recorder.recording() && recorder.problem().isEmpty() && recorder.filePath() == first && !QFileInfo::exists(first));
	CHECK(recorder.status() == ux::Status::Idle && past.status() == ux::Status::Idle);
	CHECK(!past.hasDatabase() && past.problem().isEmpty());
	session.close();
	CHECK(await([&] { return !session.connected() && !device.listener.connected(); }));

	// Asked to before there is a device: said, and begun when it comes.
	window->setProperty("keep", true);
	CHECK(await([&] { return recorder.problem() == QStringLiteral("No device is connected."); }) && !recorder.recording());
	CHECK(recorder.status() == ux::Status::NoDevice);
	CHECK(session.open() && await([&] { return recorder.recording(); }) && recorder.problem().isEmpty());
	const auto run = recorder.runId();
	CHECK(!run.isEmpty() && QFileInfo(first).isFile() && await([&] { return recorder.saved() > 3; }));
	CHECK(session.provider()->watchPaths().isEmpty());
	CHECK(recorder.status() == ux::Status::Ok && await([&] { return past.status() == ux::Status::Ok; }));

	// Its own pace, however often the field has the value read: two values at
	// five a second, read apart, are twenty reads in two seconds and not some
	// hundred and ten.
	const auto before = recorder.saved();
	QTest::qWait(2000);
	const auto kept = recorder.saved() - before;
	CHECK(kept >= 8 && kept <= 26);

	// Followed as it is written: the number with its unit, the state by its name.
	CHECK(await([&] { return past.hasDatabase() && past.writing() && traces.count(QLatin1String(voltagePath)) > 5; }));
	CHECK(holds(1) && traces.plotted() == QStringList({QLatin1String(voltagePath), QLatin1String(modePath)}));
	voltage = 245;
	mode = Mode::Run;
	CHECK(await([&] { return traces.latest(QLatin1String(voltagePath)) == QVariant(245.0); }));
	CHECK(await([&] { return traces.stateText(QLatin1String(modePath), traces.latest(QLatin1String(modePath))) == QStringLiteral("Run"); }));
	CHECK(traces.unit(QLatin1String(voltagePath)) == QStringLiteral("V") && traces.bounds(QLatin1String(voltagePath)).size() == 2);
	if (const auto shots = qEnvironmentVariable("TELEMETRY_SHOTS"); !shots.isEmpty()) {
		QTest::qWait(400);
		window->grabWindow().save(shots + QStringLiteral("/qml-history.png"));
	}

	// The device gone and back: the same run goes on.
	device.listener.disconnectClient();
	CHECK(await([&] { return !recorder.recording() && recorder.problem() == QStringLiteral("No device is connected."); }));
	QTest::qWait(300);
	CHECK(await([&] { return !session.connected() && !session.connecting(); }) && session.open());
	CHECK(await([&] { return recorder.recording(); }) && recorder.runId() == run);
	CHECK(holds(1, 2));
	const auto again = recorder.saved();
	CHECK(await([&] { return recorder.saved() > again + 2; }));
	// Other values from now on: the run again goes on, with them.
	window->setProperty("kept", QStringList({QLatin1String(voltagePath), QLatin1String(counterPath)}));
	CHECK(await([&] { return recorder.recording() && recorder.saved() > again + 8; }) && recorder.runId() == run);
	CHECK(holds(1, 3));
	// A path the device has not is said; the others are kept.
	window->setProperty("kept", QStringList({QLatin1String(voltagePath), QLatin1String(counterPath), QStringLiteral("measure/Volts")}));
	CHECK(await([&] { return recorder.problem() == QStringLiteral("This device has no measure/Volts."); }));
	CHECK(recorder.status() == ux::Status::NoSuchPath);
	const auto with = recorder.saved();
	CHECK(await([&] { return recorder.saved() > with + 2; }) && recorder.recording());

	// Another file: the first is whole, the second has a run of its own.
	// The first run's thread is still on its way out when the recorder reacts to its
	// end (held so here, not left to the scheduler): the next is begun at once, not
	// refused and tried again ten seconds later.
	rec::detail::setWorkerExitHook([] { QThread::msleep(300); });
	window->setProperty("kept", QStringList({QLatin1String(counterPath)}));
	window->setProperty("name", QStringLiteral("second.sqlite"));
	CHECK(await([&] { return recorder.recording() && recorder.runId() != run && recorder.saved() > 2; }, 4000));
	rec::detail::setWorkerExitHook({});
	const auto second = recorder.filePath();
	CHECK(second.endsWith(QStringLiteral("/second.sqlite")) && QFileInfo(second).isFile());
	CHECK(await([&] { return past.databasePath() == second; }) && holds(1));

	// The first, read by itself: exact values, what the device declared of them.
	const auto all = seriesOf(first);
	QSet<QString> named;
	qint64 sessions = 0;
	for (const auto& each : all) {
		named.insert(each.path);
		sessions = std::max(sessions, each.session);
		CHECK(each.runId == run && each.sourceId == QStringLiteral("REC-0001") && each.sourceConfidence == QStringLiteral("device"));
		CHECK(each.runState == QStringLiteral("closed"));
		if (each.path == QLatin1String(voltagePath))
			CHECK(each.unit == QStringLiteral("V") && each.scalar == rec::RecordedScalar::F32 && !each.low.isEmpty());
		if (each.path == QLatin1String(modePath))
			CHECK(each.enumeration && each.scalar == rec::RecordedScalar::U8); // its names: the plot above
	}
	CHECK(named == QSet<QString>({QLatin1String(voltagePath), QLatin1String(modePath), QLatin1String(counterPath)}) && sessions >= 3);

	// Stopped: closed and free, the history still there.
	window->setProperty("keep", false);
	CHECK(await([&] { return !recorder.recording(); }) && recorder.problem().isEmpty());
	CHECK(await([&] { return !past.writing(); }) && past.hasDatabase());
	CHECK(await([&] { return QFileInfo(second + QStringLiteral(".lock")).exists() == false; }));
	// Begun again: another run of the same file.
	window->setProperty("keep", true);
	CHECK(await([&] { return recorder.recording() && recorder.saved() > 1; }));
	CHECK(holds(2) && past.writing());

	// What is no recording is left as it was, and said.
	const auto foreign = QDir(folder).filePath(QStringLiteral("notes.sqlite"));
	{
		QFile notes(foreign);
		CHECK(notes.open(QIODevice::WriteOnly) && notes.write("not a database at all") > 0);
	}
	window->setProperty("name", QStringLiteral("notes.sqlite"));
	CHECK(await([&] { return !recorder.recording() && !recorder.problem().isEmpty(); }));
	CHECK(recorder.status() == ux::Status::Failed);
	{
		QFile notes(foreign);
		CHECK(notes.open(QIODevice::ReadOnly) && notes.readAll() == "not a database at all");
	}
	window->setProperty("name", QStringLiteral("notes.txt"));
	CHECK(await([&] { return recorder.problem().contains(QStringLiteral("ends in .sqlite")); }) && recorder.filePath().isEmpty());
	window->setProperty("name", QStringLiteral("none/a.sqlite"));
	CHECK(await([&] { return recorder.problem().startsWith(QStringLiteral("There is no folder")); }));
	window->setProperty("name", QStringLiteral("first.sqlite"));
	CHECK(await([&] { return recorder.recording(); }) && recorder.problem().isEmpty());

	// A second one for the same file is told so, and the first goes on.
	ux::TelemetryRecorder other;
	other.setFile(first);
	other.setPaths({QLatin1String(voltagePath)});
	other.setSession(&session);
	other.setActive(true);
	CHECK(await([&] { return other.problem().contains(QStringLiteral("Another writer")); }) && !other.recording());
	const auto mine = recorder.saved();
	CHECK(await([&] { return recorder.saved() > mine + 2; }));
	other.setActive(false);
	CHECK(await([&] { return other.problem().isEmpty(); }));
	state = {};
}

// A name alone is in the program's own data folder; another device's recording,
// and a recorder that goes while it writes.
void alone()
{
	const auto own = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
	const auto path = QDir(QFileInfo(own).absoluteFilePath()).filePath(QStringLiteral("2026/alone.sqlite"));
	auto device = std::make_unique<Device>();
	ux::TelemetrySession session;
	session.setPort(int(device->listener.port()));
	auto recorder = std::make_unique<ux::TelemetryRecorder>();
	recorder->setSession(&session);
	recorder->setFile(QStringLiteral("2026/alone.sqlite"));
	recorder->setPaths({QLatin1String(voltagePath), QLatin1String(counterPath)});
	recorder->setInterval(50);
	recorder->setActive(true);
	CHECK(session.open() && await([&] { return recorder->recording() && recorder->saved() > 3; }));
	CHECK(QFileInfo(path).isFile() && QFileInfo(recorder->filePath()) == QFileInfo(path));
	const auto run = recorder->runId();
	// Another device at the same address: its values are a run of its own.
	const auto port = device->listener.port();
	device.reset();
	CHECK(await([&] { return !session.connected() && !session.connecting(); }));
	device = std::make_unique<Device>("REC-0002", port);
	CHECK(session.open() && await([&] { return recorder->recording() && recorder->runId() != run && recorder->saved() > 3; }));
	recorder.reset();
	const auto all = seriesOf(path);
	CHECK(all.size() == 4 && all.first().sourceId != all.last().sourceId);
	for (const auto& each : all)
		CHECK(each.runState != QStringLiteral("open") && each.hasSamples);
	// Its history by the name alone, the runs to choose from.
	ux::TelemetryHistory file;
	ux::TelemetryHistoryTraces history;
	history.setHistory(&file);
	history.setPaths({QLatin1String(voltagePath)});
	file.setFile(QStringLiteral("2026/alone.sqlite"));
	CHECK(QFileInfo(file.filePath()) == QFileInfo(path));
	CHECK(await([&] { return history.runs().size() == 2 && history.watchTraces().count(QLatin1String(voltagePath)) > 3; }));
	CHECK(!history.writing() && history.runIndex() == 0 && history.selectRun(1) && history.runIndex() == 1);
	CHECK(await([&] { return !history.loading(); }) && history.watchTraces().count(QLatin1String(voltagePath)) > 3);
	CHECK(history.selectAllRuns() && history.allRuns());

	// Two plots of it, each with its own run and values, over one page.
	QQmlApplicationEngine engine;
	engine.loadData(R"(
import QtQuick
import Telemetry
import Telemetry.Recording
TelemetryWindow {
    id: window
    width: 900; height: 600; visible: true
    property list<string> second: ["measure/Counter"]
    property TelemetryHistory past: TelemetryHistory { id: past; file: "2026/alone.sqlite" }
    Column {
        anchors.fill: parent
        TelemetryHistoryPlot { objectName: "one"; width: parent.width; height: parent.height / 2; history: past; paths: ["measure/Voltage"] }
        TelemetryHistoryPlot { objectName: "two"; width: parent.width; height: parent.height / 2; history: past; paths: window.second }
    }
}
)", QUrl(QStringLiteral("qrc:/two.qml")));
	CHECK(engine.rootObjects().size() == 1);
	auto* window = engine.rootObjects().first();
	const auto look = [&](const char* name) -> ux::TelemetryHistoryTraces& {
		auto* plot = window->findChild<QObject*>(QLatin1String(name));
		CHECK(plot && plot->findChild<ux::TelemetryHistoryTraces*>());
		return *plot->findChild<ux::TelemetryHistoryTraces*>();
	};
	auto &one = look("one"), &two = look("two");
	const QStringList volts{QLatin1String(voltagePath)}, counts{QLatin1String(counterPath)};
	CHECK(await([&] { return one.watchTraces().count(volts[0]) > 3 && two.watchTraces().count(counts[0]) > 3; }));
	CHECK(one.watchTraces().plotted() == volts && two.watchTraces().plotted() == counts);
	CHECK(one.selectRun(1) && one.runIndex() == 1 && two.runIndex() == 0 && two.selectAllRuns() && !one.allRuns());
	CHECK(await([&] { return !one.loading() && !two.loading(); }) && one.runIndex() == 1 && two.allRuns());
	// Each opened whole, from its run's start; every run on the time of day.
	for (auto* each : {&one, &two})
		CHECK(await([&] { return each->view()->property("showAll").toBool() && each->view()->property("fromStart").toBool() == (each == &one); }));
	// A zoom is one plot's, until it shows another run.
	CHECK(QMetaObject::invokeMethod(one.view(), "choosePreset", Q_ARG(int, 10)) && QMetaObject::invokeMethod(two.view(), "choosePreset", Q_ARG(int, 60)));
	CHECK(one.selectRun(0) && await([&] { return one.view()->property("showAll").toBool(); }) && !two.view()->property("showAll").toBool());
	CHECK(one.selectRun(1) && two.selectRun(0) && two.selectAllRuns() && await([&] { return two.view()->property("showAll").toBool(); }));
	if (const auto shots = qEnvironmentVariable("TELEMETRY_SHOTS"); !shots.isEmpty()) {
		QTest::qWait(400);
		qobject_cast<QQuickWindow*>(window)->grabWindow().save(shots + QStringLiteral("/qml-history-two.png"));
	}
	// Other values declared: drawn of the run shown now, and only they.
	window->setProperty("second", QStringList{volts + counts});
	CHECK(await([&] { return two.watchTraces().plotted().size() == 2 && two.watchTraces().count(volts[0]) > 3; }) && two.allRuns());
	window->setProperty("second", volts);
	CHECK(two.watchTraces().plotted() == volts && one.watchTraces().plotted() == volts && one.runIndex() == 1);
	// One taken away leaves the other.
	two.setHistory(nullptr);
	CHECK(await([&] { return !two.hasDatabase(); }) && one.hasDatabase() && one.watchTraces().count(volts[0]) > 3);

	file.setFile(QStringLiteral("2026/none.sqlite"));
	CHECK(await([&] { return !history.hasDatabase(); }) && history.problem().isEmpty());
	// A name that is none is said where it would be shown.
	file.setFile(QStringLiteral("none.txt"));
	CHECK(await([&] { return history.problem().contains(QStringLiteral("ends in .sqlite")); }) && file.filePath().isEmpty());
}
// A device that says who it is four bytes at a time, as over a slow line: a while its values are
// known and its name is not. piece is told where each four begin; mute, it does not let it be read.
struct SlowIdentity : resource::telemetry::v3::IdentityFile {
	std::function<void(resource::Cursor)> piece;
	bool mute = false;

	resource::ReadResult read(resource::Cursor cursor, resource::Output output) const noexcept
	{
		if (piece)
			piece(cursor);
		if (mute)
			return {resource::Status::InternalError, cursor};
		return IdentityFile::read(cursor, output.first(std::min<std::size_t>(output.size(), 4)));
	}
	// Its user may give it another name.
	resource::WriteResult write(resource::Cursor cursor, resource::Input bytes, bool final) noexcept
	{
		std::string_view name;
		if (cursor || !final || check(bytes, name) != resource::Status::Ok || !rename(name))
			return {resource::Status::InvalidData, cursor};
		return {resource::Status::Ok, bytes.size(), std::uint32_t(bytes.size()), true};
	}
};

// The same device after an update of its firmware: what it describes is another thing.
constexpr telemetry::Model updated{
    telemetry::group("measure", telemetry::field("Voltage", voltage).unit("V").range(0, 400), telemetry::field("Counter", counter))};

template<const auto& of = model>
struct SlowDevice {
	SlowIdentity identity;
	tcp::DeviceServer<of, {.rxBytes = 4096, .txBytes = 8192, .files = 1, .pushFields = 8}> server{
	    resource::file(telemetry::protocol::identity::path, identity)};
	qt::DeviceListener listener{server};

	// Without a serial it is a device that says nothing of who it is.
	explicit SlowDevice(const char* serial = "SLOW-1", int port = 0)
	{
		CHECK(!serial || identity.set(serial, "Bench", "Test device", "1.0"));
		CHECK(server.fault() == tcp::DeviceServerFault::None && listener.listen(quint16(port)));
	}
};

// The device gone and back, in the orders of events that chance makes of it, each made to happen
// every time: a run ends for another device or another description and for nothing else, and
// what was read before its file was open is in it.
void returns(const QString& folder)
{
	bool good = true;
	const auto told = [&good](const char* what, bool right) {
		std::printf("%s: %s\n", what, right ? "right" : "WRONG");
		good = good && right;
	};
	// One recorder of one session, with a file of its own.
	struct Recording {
		const QString file;
		ux::TelemetrySession session;
		ux::TelemetryRecorder recorder;

		Recording(const QString& path, int port, int interval) : file(path)
		{
			session.setPort(port);
			recorder.setSession(&session);
			recorder.setFile(file);
			recorder.setPaths({QLatin1String(voltagePath)});
			recorder.setInterval(interval);
			recorder.setActive(true);
		}
		// It records, and has saved something of this connection.
		bool begins()
		{
			if (!session.open() || !await([&] { return !recorder.recording(); }) || !await([&] { return recorder.recording(); }))
				return false;
			const auto had = recorder.saved();
			return await([&] { return recorder.saved() > had + 3; });
		}
		// The connection ends as the recorder has something to look at, which it has each time the
		// file has taken a reading: it looks before the session's reader has told it that the
		// values are gone.
		void cut()
		{
			Q_EMIT session.stateChanged();
			session.connection()->disconnect();
		}
		bool gone()
		{
			// And a while, for what may come of it.
			const bool closed = await([&] { return !session.connected() && !session.connecting() && !recorder.recording(); });
			QTest::qWait(100);
			return closed;
		}
		// The same while the device is saying who it is.
		bool cutShort(SlowDevice<>& device)
		{
			bool reading = false;
			device.identity.piece = [&](resource::Cursor at) {
				if (at != 20)
					return;
				reading = session.connection()->identityState() == qt::ConnectionSession::IdentityState::Reading;
				QTimer::singleShot(0, &session, [this] { cut(); });
			};
			const bool ended = session.open() && await([&] { return reading; }) && gone();
			device.identity.piece = {};
			return ended;
		}
		// The runs of the file, each value of each session once: what they are of and what they have.
		QVector<rec::HistorySeries> written()
		{
			recorder.setActive(false);
			CHECK(await([&] { return !recorder.recording() && !QFileInfo::exists(file + QStringLiteral(".lock")); }));
			return seriesOf(file);
		}
	};
	// Each session has readings, and none of a time before it or its run began.
	const auto whole = [](const rec::HistorySeries& each) {
		return each.hasSamples && each.firstSampleNs >= each.runMonotonicOriginNs && each.firstSampleNs >= each.sessionMonotonicNs &&
		       qAbs(each.runUtcMs - QDateTime::currentMSecsSinceEpoch()) < 600'000;
	};
	const auto oneRun = [&whole](const QVector<rec::HistorySeries>& all, qsizetype sessions, const char* source) {
		return all.size() == sessions && std::all_of(all.cbegin(), all.cend(), [&](const auto& each) {
			return each.runId == all.first().runId && whole(each) &&
			       (source ? each.sourceId == QLatin1String(source) && each.sourceConfidence == QStringLiteral("device")
			               : each.sourceConfidence == QStringLiteral("connection-local"));
		});
	};
	const auto path = [&](const char* name) { return QDir(folder).filePath(QLatin1String(name)); };

	// A device with a name, and one that has none.
	for (const char* serial : {"SLOW-1", static_cast<const char*>(nullptr)}) {
		SlowDevice<> device(serial);
		Recording of(path(serial ? "gone.sqlite" : "unnamed.sqlite"), device.listener.port(), 20);
		CHECK(of.begins());
		const auto run = of.recorder.runId();
		for (int time = 0; time < 3; ++time) {
			of.cut();
			// Once it is opened again at once.
			CHECK((time == 1 || of.gone()) && of.begins());
		}
		told(serial ? "gone and back three times, the same run goes on" : "the same of a device that does not say who it is",
		     of.recorder.runId() == run && oneRun(of.written(), 4, serial));
	}
	// Gone once more while it is saying who it is.
	{
		SlowDevice<> device;
		Recording of(path("again.sqlite"), device.listener.port(), 20);
		CHECK(of.begins());
		const auto run = of.recorder.runId();
		of.cut();
		CHECK(of.gone() && of.cutShort(device) && of.begins());
		told("gone again before it has said who it is, the same run goes on", of.recorder.runId() == run && oneRun(of.written(), 2, "SLOW-1"));
	}
	// The same with nothing recorded yet: no run is begun of a device that is not there.
	{
		SlowDevice<> device;
		Recording of(path("first.sqlite"), device.listener.port(), 20);
		CHECK(of.cutShort(device));
		const bool none = !QFileInfo::exists(of.file) && of.recorder.runId().isEmpty();
		CHECK(of.begins());
		told("gone before it ever said who it is, no run is begun of it", none && oneRun(of.written(), 1, "SLOW-1"));
	}
	// Given another name, which cannot be read back: it is still the device it was.
	{
		SlowDevice<> device;
		Recording of(path("renamed.sqlite"), device.listener.port(), 20);
		CHECK(of.begins());
		const auto run = of.recorder.runId();
		auto& connection = *of.session.connection();
		bool ended = false;
		QObject::connect(&connection, &qt::ConnectionSession::renameFinished, &connection, [&] { ended = true; });
		CHECK(await([&] { return connection.renamable(); }) && connection.rename(QStringLiteral("Other")));
		device.identity.mute = true;
		CHECK(await([&] { return ended; }) && connection.identityState() == qt::ConnectionSession::IdentityState::Unreadable);
		const auto saved = of.recorder.saved();
		CHECK(await([&] { return of.recorder.saved() > saved + 5; }));
		told("its new name cannot be read back, the same run goes on", of.recorder.runId() == run && oneRun(of.written(), 1, "SLOW-1"));
	}
	// One reading of each connection, for the next is due in a minute: it comes while the file is
	// being opened. Then another device at that address, and that one with another description: a
	// run of its own each time, with its one reading.
	{
		auto device = std::make_unique<SlowDevice<>>();
		const int port = device->listener.port();
		Recording of(path("reading.sqlite"), port, 60000);
		// A field shows that reading: how often it was there before the file was open.
		ux::TelemetryField shown;
		int early = 0;
		QObject::connect(&shown, &ux::TelemetryField::availableChanged, &shown, [&] {
			early += shown.available() && !of.recorder.recording();
		});
		shown.setInterval(60000);
		shown.setPath(QLatin1String(voltagePath));
		shown.setSession(&of.session);
		const auto one = [&](double saved) { return of.session.open() && await([&] { return of.recorder.recording() && of.recorder.saved() == saved; }, 5000); };
		const bool first = one(1);
		const auto run = of.recorder.runId();
		of.cut();
		CHECK(of.gone());
		told("the first reading of a connection is in the file, also when the device comes back", one(2) && first && of.recorder.runId() == run);
		device.reset();
		CHECK(of.gone());
		device = std::make_unique<SlowDevice<>>("SLOW-2", port);
		const bool other = one(1);
		const auto second = of.recorder.runId();
		device.reset();
		CHECK(of.gone());
		SlowDevice<updated> same("SLOW-2", port);
		const bool another = one(1);
		const auto all = of.written();
		QMap<QString, QString> sourceOf;
		for (const auto& each : all)
			sourceOf.insert(each.runId, each.sourceId);
		told("another device, or another description, has a run of its own with its first reading",
		     other && another && all.size() == 4 && std::all_of(all.cbegin(), all.cend(), whole) && sourceOf.size() == 3 &&
		         sourceOf.value(run) == QStringLiteral("SLOW-1") && sourceOf.value(second) == QStringLiteral("SLOW-2") &&
		         sourceOf.value(of.recorder.runId()) == QStringLiteral("SLOW-2"));
		std::printf("%d of the 4 readings were there before the file was open\n", early);
	}
	// Another file while it records: a run of its own there, begun then.
	{
		SlowDevice<> device;
		Recording of(path("one.sqlite"), device.listener.port(), 20);
		CHECK(of.begins());
		QTest::qWait(500);
		const auto run = of.recorder.runId();
		const auto two = path("two.sqlite");
		of.recorder.setFile(two);
		CHECK(await([&] { return of.recorder.recording() && of.recorder.runId() != run && of.recorder.saved() > 5; }));
		const auto first = of.written(), second = seriesOf(two);
		told("another file has a run of its own, begun as the first one ended",
		     oneRun(first, 1, "SLOW-1") && oneRun(second, 1, "SLOW-1") && second[0].runMonotonicOriginNs > first[0].firstSampleNs + 400'000'000 &&
		         second[0].firstSampleNs > first[0].lastSampleNs);
	}
	CHECK(good);
}
// A reply that came and could not be read as the value it is of (a member the
// reply lacks, bytes that do not fit): the Watchlist's frame has no value and
// the statuses of the device's own are all zero. It is recorded as the reply that
// cannot be read as it (status 4), the run goes on, and it reads back as a gap.
void unreadableMember(const QString& folder)
{
	rec::RecordedSession session;
	session.key = 1;
	session.nativeSession = QStringLiteral("1");
	session.admission = QStringLiteral("1");
	session.fingerprint = QByteArray::fromHex("0123456789abcdef");
	session.utcMs = 1000;
	session.monotonicNs = 100;
	const auto member = quint64(7) | quint64(1) << 32; // the first value inside Field 7
	rec::RecordedField field{member, QStringLiteral("device/Config.Gain"), rec::RecordedScalar::F32, false};
	field.endpoint = 7;
	session.fields = {field};
	rec::RecordingContext context;
	context.folder = QFileInfo(folder).canonicalFilePath();
	context.file = QStringLiteral("unreadable.sqlite");
	context.runId = QUuid::createUuid().toString(QUuid::WithoutBraces);
	context.sourceId = QStringLiteral("local_1");
	context.sourceConfidence = QStringLiteral("connection-local");
	context.startedUtcMs = 1000;
	context.monotonicOriginNs = 100;
	context.initialSession = session;
	rec::RecordingStore store;
	CHECK(store.start(context));
	CHECK(reaches(store, rec::RecordingStore::State::Recording));
	const auto read = [&](qint64 sequence, bool value) {
		ux::WatchFrame frame;
		frame.sequence = sequence;
		frame.startedNs = 200 + sequence * 10;
		frame.completed = {frame.startedNs + 5, 2000};
		frame.native.value = 0;
		frame.operation = ux::WatchOperation::FieldRead;
		frame.phase = ux::WatchCompletionPhase::Current;
		frame.count = 1;
		frame.rows[0].id = 7;
		frame.rows[0].leaf = 1;
		frame.rows[0].itemStatus = frame.rows[0].valueStatus = 0;
		if (value) {
			const std::array<std::byte, 4> one{std::byte{0}, std::byte{0}, std::byte{0x80}, std::byte{0x3f}};
			frame.rows[0].value.type = {1, ux::WatchScalar::F32, 4, false};
			CHECK(frame.rows[0].value.assign(one.data(), one.size()));
		}
		return ux::recordedFrame(frame, 1);
	};
	CHECK(store.submit(read(1, true)) == rec::RecordingStore::Submission::Queued);
	CHECK(store.submit(read(2, false)) == rec::RecordingStore::Submission::Queued);
	CHECK(store.submit(read(3, true)) == rec::RecordingStore::Submission::Queued);
	CHECK(store.stop() && reaches(store, rec::RecordingStore::State::Finished));
	CHECK(store.progress().state == rec::RecordingStore::State::Finished && store.progress().error.isEmpty() &&
	      store.progress().committed == 3);
	rec::RecordingHistory history;
	rec::HistoryRequest request;
	request.folder = context.folder;
	request.file = context.file;
	request.runId = context.runId;
	request.session = 1;
	request.field = member;
	request.mode = rec::HistoryRequest::Mode::RawRange;
	request.fromNs = 0;
	request.throughNs = 100000;
	std::optional<rec::HistoryResult> result;
	QObject::connect(&history, &rec::RecordingHistory::finished, &history, [&](const rec::HistoryResult& value) { result = value; });
	CHECK(history.query(request) != 0 && await([&] { return result.has_value(); }));
	CHECK(result && result->error.isEmpty() && result->points.size() == 3);
	if (result && result->points.size() == 3) {
		const auto& points = result->points;
		CHECK(points[0].gap == rec::HistoryPoint::Gap::None && points[2].gap == rec::HistoryPoint::Gap::None);
		CHECK(points[1].gap == rec::HistoryPoint::Gap::Status && points[1].itemValueStatus == 4 && points[1].raw.isEmpty());
	}
}
// A read that took long: the pushes that came meanwhile are numbered after it and
// keep their own, earlier times (DynamicWatchlist::makeRoomWaiting), more of them than
// the catalogue looks over for a value's last time. The Trend of the stopped run draws
// the read too: a value it draws in full and one it draws from a page of readings.
// With every run shown, the band of the time nothing was recorded begins after it.
void slowReadLast(const QString& folder)
{
	rec::RecordedSession session;
	session.key = 1;
	session.nativeSession = QStringLiteral("1");
	session.admission = QStringLiteral("1");
	session.fingerprint = QByteArray::fromHex("0123456789abcdef");
	session.utcMs = 1000;
	session.monotonicNs = 1;
	rec::RecordedField field{7, QStringLiteral("measure/Voltage"), rec::RecordedScalar::F32, false};
	field.endpoint = 7;
	rec::RecordedField state{8, QStringLiteral("measure/Ready"), rec::RecordedScalar::Boolean, false};
	state.endpoint = 8;
	session.fields = {field, state};
	rec::RecordingContext context;
	context.folder = QFileInfo(folder).canonicalFilePath();
	context.file = QStringLiteral("slow.sqlite");
	context.runId = QUuid::createUuid().toString(QUuid::WithoutBraces);
	context.sourceId = QStringLiteral("local_1");
	context.sourceConfidence = QStringLiteral("connection-local");
	context.startedUtcMs = 1000;
	context.monotonicOriginNs = 1;
	context.initialSession = session;
	rec::RecordingStore store;
	CHECK(store.start(context));
	CHECK(reaches(store, rec::RecordingStore::State::Recording));
	constexpr qint64 pushes = 25, readAt = 500'000'000;
	for (qint64 sequence = 1; sequence <= 1 + pushes; ++sequence) {
		rec::RecordedFrame frame;
		frame.sequence = sequence;
		frame.session = 1;
		frame.completedNs = sequence == 1 ? readAt : 4'000'000 + (sequence - 2) * 20'000'000;
		frame.startedNs = sequence == 1 ? 2'000'000 : frame.completedNs;
		frame.utcMs = 2000;
		frame.count = 2;
		frame.rows[0].field = 7;
		frame.rows[0].width = 4;
		frame.rows[0].raw = {0, 0, 0x80, 0x3f};
		frame.rows[1].field = 8;
		frame.rows[1].width = 1;
		frame.rows[1].raw = {quint8(sequence == 1)};
		CHECK(store.submit(frame) == rec::RecordingStore::Submission::Queued);
	}
	CHECK(store.stop() && reaches(store, rec::RecordingStore::State::Finished));
	CHECK(store.progress().error.isEmpty() && store.progress().committed == 1 + pushes);
	ux::RecordedTraces traces;
	traces.setFolder(context.folder);
	CHECK(traces.open(context.folder + u'/' + context.file, context.runId));
	const auto settled = [&] { return await([&] { return !traces.busy() && !traces.loading(); }) && traces.problem().isEmpty(); };
	CHECK(settled() && traces.runs().size() == 1);
	CHECK(traces.add(field.path).isEmpty() && traces.add(state.path).isEmpty() && settled());
	const auto* volts = traces.watchTraces().readings(field.path);
	CHECK(volts && volts->size() == 1 + pushes && volts->back().ns == readAt);
	const auto* ready = traces.watchTraces().readings(state.path);
	CHECK(ready && !ready->empty() && ready->back().ns == readAt && ready->back().value == 1);

	// The next run, 600 ms after this one began.
	auto next = context;
	next.runId = QUuid::createUuid().toString(QUuid::WithoutBraces);
	next.startedUtcMs = next.initialSession.utcMs = context.startedUtcMs + 600;
	rec::RecordingStore later;
	CHECK(later.start(next));
	CHECK(await([&] { return later.progress().state == rec::RecordingStore::State::Recording; }));
	constexpr qint64 laterAt = 4'000'000;
	rec::RecordedFrame frame;
	frame.sequence = 1;
	frame.session = 1;
	frame.startedNs = frame.completedNs = laterAt;
	frame.utcMs = 2600;
	frame.count = 1;
	frame.rows[0].field = 7;
	frame.rows[0].width = 4;
	frame.rows[0].raw = {0, 0, 0x80, 0x3f};
	CHECK(later.submit(frame) == rec::RecordingStore::Submission::Queued);
	CHECK(later.stop() && await([&] { return later.progress().state != rec::RecordingStore::State::Draining; }));
	CHECK(later.progress().error.isEmpty() && later.progress().committed == 1);
	const auto band = [&] {
		const auto& pauses = traces.watchTraces().pauses();
		return pauses.size() == 1 && pauses[0].reason == ux::WatchTraces::PauseReason::NotRecorded &&
		       pauses[0].fromNs == readAt && pauses[0].toNs == 600'000'000 + laterAt;
	};
	traces.refresh();
	CHECK(settled() && traces.runs().size() == 2);
	CHECK(traces.selectAllRuns() && settled() && band());
	// And after the file's runs are read again.
	traces.refresh();
	CHECK(settled() && band());
}
// More values than the first read brings: four runs of 4,000, two of them read when they are
// chosen, and the two values read 3,000 times found in every run by their paths.
struct ManyValues {
	static constexpr int runs = 4, values = 4000, readings = 3000;
	QString folder, file = QStringLiteral("many.sqlite");
	const QString one = QStringLiteral("load/V0001"), two = QStringLiteral("load/V0002");

	explicit ManyValues(const QString& root) : folder(QFileInfo(root).canonicalFilePath())
	{
		for (int run = 0; run < runs; ++run) {
			rec::RecordedSession session;
			session.key = 1;
			session.nativeSession = session.admission = QStringLiteral("1");
			session.fingerprint = QByteArray(8, 'm');
			session.monotonicNs = 1000;
			for (int i = 0; i < values; ++i) {
				rec::RecordedField field{quint64(i), QStringLiteral("load/V%1").arg(i, 4, 10, QChar(u'0')), rec::RecordedScalar::F32, false};
				field.endpoint = quint32(i);
				session.fields.push_back(field);
			}
			rec::RecordingContext context;
			context.folder = folder;
			context.file = file;
			context.runId = QUuid::createUuid().toString(QUuid::WithoutBraces);
			context.sourceId = QStringLiteral("local_1");
			context.sourceConfidence = QStringLiteral("connection-local");
			context.startedUtcMs = session.utcMs = 1'763'200'000'000 + run * 3'600'000LL;
			context.monotonicOriginNs = 1000;
			context.initialSession = session;
			rec::RecordingStore store;
			CHECK(store.start(context) && reaches(store, rec::RecordingStore::State::Recording));
			bool queued = true;
			for (qint64 sequence = 1; sequence <= readings; ++sequence) {
				rec::RecordedFrame frame;
				frame.sequence = sequence;
				frame.session = 1;
				frame.startedNs = frame.completedNs = 1000 + sequence * 100'000'000;
				frame.utcMs = context.startedUtcMs + sequence * 100;
				frame.count = 2;
				frame.rows[0].field = 1;
				frame.rows[1].field = 2;
				frame.rows[0].width = frame.rows[1].width = 4;
				queued = queued && store.submit(frame) == rec::RecordingStore::Submission::Queued;
			}
			CHECK(queued && store.stop() && reaches(store, rec::RecordingStore::State::Finished));
		}
	}
};
// Whether a run is one however many sessions it has, as TelemetryHistoryPlot and the client's Trend
// show it, or has an entry for each. Some scenarios are run both ways.
bool asWhole = false;
// How many entries the list of runs has then.
qsizetype entries(qsizetype runs, qsizetype sessions)
{
	return asWhole ? runs : sessions;
}

struct ManyTraces : ux::RecordedTraces {
	explicit ManyTraces(const ManyValues& of, rec::HistoryReader* reader = nullptr) : RecordedTraces(reader)
	{
		if (asWhole)
			setWholeRuns();
		setFolder(of.folder);
	}
	explicit ManyTraces(const QString& folder)
	{
		if (asWhole)
			setWholeRuns();
		setFolder(folder);
	}
	bool settled(int milliseconds = 10000, std::source_location at = std::source_location::current())
	{
		const bool over = await([this] { return !busy() && !loading(); }, milliseconds, at);
		if (!over || !problem().isEmpty())
			std::printf("not settled: busy %d, loading %d, \"%s\"\n", busy(), loading(), qPrintable(problem()));
		return over && problem().isEmpty();
	}
	// The readings drawn of a value, the breaks between runs left out.
	int drawn(const QString& path)
	{
		const auto* kept = watchTraces().readings(path);
		return kept ? int(std::count_if(kept->begin(), kept->end(), [](const auto& reading) { return !std::isnan(reading.value); })) : 0;
	}
	// How often its line is broken.
	int broken(const QString& path)
	{
		const auto* kept = watchTraces().readings(path);
		return kept ? int(kept->size()) - drawn(path) : 0;
	}
};
// From one run to every run and back, again and again: a curve keeps every reading it had.
void backAndForth(const ManyValues& of)
{
	ManyTraces traces(of);
	CHECK(traces.open(of.file) && traces.settled() && traces.runs().size() == of.runs && traces.values().size() == of.values);
	CHECK(traces.add(of.one).isEmpty() && traces.settled() && traces.drawn(of.one) == of.readings);
	for (int time = 1; time <= 4; ++time) {
		CHECK(traces.selectAllRuns() && traces.settled());
		const int all = traces.drawn(of.one);
		std::printf("every run shown for the %d. time: %d of %d readings drawn\n", time, all, of.runs * of.readings);
		CHECK(all == of.runs * of.readings);
		CHECK(traces.selectRun(0) && traces.settled() && traces.drawn(of.one) == of.readings);
	}
}
// Three runs of two parts, each part with values that the other has not, and all of them more than the first read of a file
// brings. Chosen one after the other, each offers all its values: what is known of the run before gives way to the next one.
void everyValueOfEach(const ManyValues& of)
{
	constexpr int runs = 3, values = 3000; // of each part
	rec::RecordingContext context;
	context.folder = of.folder;
	context.file = QStringLiteral("parts.sqlite");
	context.sourceId = QStringLiteral("local_1");
	context.sourceConfidence = QStringLiteral("connection-local");
	context.monotonicOriginNs = 1000;
	for (int run = 0; run < runs; ++run) {
		rec::RecordedSession session;
		session.nativeSession = session.admission = QStringLiteral("1");
		session.monotonicNs = 1000;
		context.runId = QUuid::createUuid().toString(QUuid::WithoutBraces);
		context.startedUtcMs = session.utcMs = 1'763'200'000'000 + run * 3'600'000LL;
		rec::RecordingStore store;
		for (const auto* part : {"first", "second"}) {
			++session.key;
			session.fingerprint = QByteArray(8, *part);
			session.fields.clear();
			for (int i = 0; i < values; ++i) {
				session.fields.push_back({quint64(i), QStringLiteral("%1/V%2").arg(QLatin1String(part)).arg(i, 4, 10, QChar(u'0')), rec::RecordedScalar::F32, false});
				session.fields.back().endpoint = quint32(i);
			}
			context.initialSession = session;
			CHECK(session.key == 1 ? store.start(context) && reaches(store, rec::RecordingStore::State::Recording) : store.beginSession(session));
			rec::RecordedFrame frame;
			frame.sequence = frame.session = session.key;
			frame.startedNs = frame.completedNs = 1000 + session.key * 100'000'000;
			frame.utcMs = context.startedUtcMs + session.key * 100;
			frame.count = 1;
			frame.rows[0].field = 1;
			frame.rows[0].width = 4;
			CHECK(store.submit(frame) == rec::RecordingStore::Submission::Queued && written(store));
		}
		CHECK(store.stop() && reaches(store, rec::RecordingStore::State::Finished));
	}
	ManyTraces traces(of);
	CHECK(traces.open(context.file) && traces.settled() && traces.runs().size() == runs);
	for (int run = 0; run < runs; ++run) {
		CHECK(traces.selectRun(run) && traces.settled());
		const bool all = await([&] { return traces.values().size() == 2 * values; }, 3000);
		std::printf("run %d chosen: %d of %d values offered\n", run + 1, int(traces.values().size()), 2 * values);
		CHECK(all);
	}
}
// A list of values is called by its run's start once, however many runs the file has. Held by the
// time it takes beside the same list in a file of four runs, on the same machine: 60 times as many
// runs, none in the minute of another, may not cost ten times as much.
void namedOnce(const ManyValues& of)
{
	constexpr int runs = 240;
	rec::RecordedSession session;
	session.key = 1;
	session.nativeSession = session.admission = QStringLiteral("1");
	session.fingerprint = QByteArray(8, 'n');
	session.monotonicNs = 1000;
	QVector<rec::RecordedField> all;
	for (int i = 0; i < of.values; ++i) {
		all.push_back({quint64(i), QStringLiteral("load/V%1").arg(i, 4, 10, QChar(u'0')), rec::RecordedScalar::F32, false});
		all.back().endpoint = quint32(i);
	}
	bool written = true;
	for (int run = 0; run < runs && written; ++run) {
		rec::RecordingContext context;
		context.folder = of.folder;
		context.file = QStringLiteral("runs.sqlite");
		context.runId = QUuid::createUuid().toString(QUuid::WithoutBraces);
		context.sourceId = QStringLiteral("local_1");
		context.sourceConfidence = QStringLiteral("connection-local");
		context.startedUtcMs = session.utcMs = 1'763'200'000'000 + run * 3'660'000LL;
		context.monotonicOriginNs = 1000;
		session.fields = run ? QVector<rec::RecordedField>{all.first()} : all;
		context.initialSession = session;
		rec::RecordingStore store;
		written = store.start(context) && reaches(store, rec::RecordingStore::State::Recording) &&
		          store.stop() && reaches(store, rec::RecordingStore::State::Finished);
	}
	CHECK(written);
	const auto quickest = [&](const QString& file, int last) {
		ManyTraces traces(of);
		CHECK(traces.open(file) && traces.settled() && int(traces.runs().size()) == last + 1);
		CHECK(await([&] { return !traces.valuesOf(last).isEmpty(); }));
		qint64 best = std::numeric_limits<qint64>::max();
		for (int i = 0; i < 3; ++i) {
			QElapsedTimer clock;
			clock.start();
			CHECK(traces.valuesOf(last).size() == of.values);
			best = std::min(best, clock.nsecsElapsed());
		}
		return best;
	};
	const auto few = quickest(of.file, of.runs - 1), many = quickest(QStringLiteral("runs.sqlite"), runs - 1);
	std::printf("%d values of another run: %.1f ms among %d runs, %.1f ms among %d\n", of.values, double(few) / 1e6, of.runs,
	            double(many) / 1e6, runs);
	CHECK(many < few * 10);
}
// Every run is shown while one is written, and its list changes three times before the file's runs
// are read again: each session has its part of the curve.
void replacedBetween(const ManyValues& of)
{
	rec::RecordedSession session;
	session.key = 1;
	session.nativeSession = session.admission = QStringLiteral("1");
	session.fingerprint = QByteArray(8, 'r');
	session.monotonicNs = 1000;
	for (int i = 0; i < rec::recordingValues; ++i) {
		session.fields.push_back({quint64(i), QStringLiteral("load/V%1").arg(i, 4, 10, QChar(u'0')), rec::RecordedScalar::F32, false});
		session.fields.back().endpoint = quint32(i);
	}
	// The second of the two values read is a state.
	session.fields[2].scalar = rec::RecordedScalar::U8;
	session.fields[2].enumeration = true;
	session.fields[2].labels = {{QByteArray(1, 0), QStringLiteral("Idle")}, {QByteArray(1, 1), QStringLiteral("Run")}};
	rec::RecordingContext context;
	context.folder = of.folder;
	context.file = QStringLiteral("replaced.sqlite");
	context.sourceId = QStringLiteral("local_1");
	context.sourceConfidence = QStringLiteral("connection-local");
	context.monotonicOriginNs = 1000;
	qint64 sequence = 0;
	const auto read = [&](rec::RecordingStore& store, qint64 key) {
		bool good = true;
		for (int i = 0; i < 10; ++i) {
			rec::RecordedFrame frame;
			frame.sequence = ++sequence;
			frame.session = key;
			frame.startedNs = frame.completedNs = 1000 + sequence * 100'000'000;
			frame.utcMs = context.startedUtcMs + sequence * 100;
			frame.count = 2;
			frame.rows[0].field = 1;
			frame.rows[0].width = 4;
			frame.rows[1].field = 2;
			frame.rows[1].width = 1;
			frame.rows[1].raw = {1};
			good = good && store.submit(frame) == rec::RecordingStore::Submission::Queued;
		}
		return good && written(store);
	};
	const auto begun = [&](rec::RecordingStore& store, qint64 utcMs) {
		sequence = 0;
		context.runId = QUuid::createUuid().toString(QUuid::WithoutBraces);
		context.startedUtcMs = session.utcMs = utcMs;
		context.initialSession = session;
		return store.start(context) && reaches(store, rec::RecordingStore::State::Recording);
	};
	{
		rec::RecordingStore store;
		CHECK(begun(store, 1'763'200'000'000));
		CHECK(read(store, 1));
		CHECK(store.stop());
		CHECK(reaches(store, rec::RecordingStore::State::Finished));
	}
	rec::RecordingStore store;
	CHECK(begun(store, 1'763'203'600'000));
	CHECK(read(store, 1));
	ManyTraces traces(of);
	CHECK(traces.open(context.file) && traces.settled() && traces.selectAllRuns() && traces.settled());
	CHECK(traces.add(of.one).isEmpty() && traces.settled() && traces.drawn(of.one) == 20);
	const auto named = [&] { return traces.watchTraces().stateText(of.two, 1.0) == QStringLiteral("Run"); };
	CHECK(traces.add(of.two).isEmpty() && traces.settled() && named());
	for (qint64 key = 2; key <= 4; ++key) {
		auto next = session;
		next.key = key;
		next.fields.removeLast();
		next.reason = QStringLiteral("watchlist");
		CHECK(store.beginSession(next) && read(store, key));
	}
	traces.refresh();
	CHECK(traces.settled());
	std::printf("three lists between two readings of the runs: %d of 50 readings drawn, %d runs and sessions\n", traces.drawn(of.one),
	            int(traces.runs().size()));
	CHECK(traces.drawn(of.one) == 50 && traces.runs().size() == entries(2, 5));
	// And once more: nothing is counted twice.
	traces.refresh();
	CHECK(traces.settled() && traces.drawn(of.one) == 50 && named());
	// An older list gains readings, and what every run has of the two values is looked up again.
	CHECK(read(store, 3));
	traces.refresh();
	CHECK(traces.settled());
	std::printf("an older list gains ten: %d of 60 readings drawn, the state is called %s\n", traces.drawn(of.one),
	            qPrintable(traces.watchTraces().stateText(of.two, 1.0)));
	CHECK(traces.drawn(of.one) == 60 && named());
	CHECK(store.stop() && reaches(store, rec::RecordingStore::State::Finished));
}
// The list of runs of a recording that is being written, in a file whose reading takes longer than the three
// seconds after which it is read again (MS-1): a session begun meanwhile is in it. Each answer was thrown away
// for the next question's. This scenario alone: the driver it puts in stays.
void slowFile(const QString& folder)
{
	CHECK(SlowDriver::plugin() != nullptr);
	QSqlDatabase::registerSqlDriver(QStringLiteral("QSQLITE"), new QSqlDriverCreator<SlowDriver>);
	for (const unsigned wait : {0U, 3500U}) {
		rec::RecordedSession session;
		session.key = 1;
		session.nativeSession = session.admission = QStringLiteral("1");
		session.fingerprint = QByteArray(8, 's');
		session.utcMs = 1'763'200'000'000;
		session.monotonicNs = 1000;
		session.fields.push_back({1, QStringLiteral("room/Temperature"), rec::RecordedScalar::F32, false});
		rec::RecordingContext context;
		context.folder = folder;
		context.file = QStringLiteral("slow%1.sqlite").arg(wait);
		context.runId = QUuid::createUuid().toString(QUuid::WithoutBraces);
		context.sourceId = QStringLiteral("local_1");
		context.sourceConfidence = QStringLiteral("connection-local");
		context.startedUtcMs = session.utcMs;
		context.monotonicOriginNs = 1000;
		context.initialSession = session;
		rec::RecordingStore store;
		CHECK(store.start(context) && reaches(store, rec::RecordingStore::State::Recording));
		rec::RecordedFrame frame;
		frame.sequence = 1;
		frame.session = 1;
		frame.startedNs = frame.completedNs = 100'001'000;
		frame.utcMs = context.startedUtcMs + 100;
		frame.count = 1;
		frame.rows[0].field = 1;
		frame.rows[0].width = 4;
		CHECK(store.submit(frame) == rec::RecordingStore::Submission::Queued && written(store));

		ManyTraces traces(folder);
		CHECK(traces.open(context.file) && traces.settled() && traces.runs().size() == 1);
		traces.setLiveRunId(context.runId);
		CHECK(traces.settled() && traces.writing());
		SlowDriver::waitMs = wait;
		auto next = session;
		next.key = 2;
		next.reason = QStringLiteral("watchlist");
		CHECK(store.beginSession(next));
		QElapsedTimer clock;
		clock.start();
		const bool listed = await([&] { return traces.runs().size() == 2; }, 20000);
		std::printf("a reading of the file takes %u ms: the session begun is %s after %lld ms\n", wait, listed ? "listed" : "NOT listed", clock.elapsed());
		SlowDriver::waitMs = 0;
		CHECK(listed);
		CHECK(store.stop() && reaches(store, rec::RecordingStore::State::Finished));
	}
}
// A view of more readings than are drawn one by one (16,384 of a value): what is saved, copied and measured of it
// are the lowest and highest of each piece of time, and every place says so, with how many readings they stand for.
// Zoomed in it is every reading, and nothing is said.
void longView(const QString& folder)
{
	constexpr int readings = 20000;
	const auto level = QStringLiteral("load/Level"), mode = QStringLiteral("load/Mode"), slow = QStringLiteral("load/Slow");
	for (int run = 0; run < 2; ++run) {
		rec::RecordedSession session;
		session.key = 1;
		session.nativeSession = session.admission = QStringLiteral("1");
		session.fingerprint = QByteArray(8, 'l');
		session.monotonicNs = 1000;
		session.fields.push_back({1, level, rec::RecordedScalar::F32, false});
		session.fields.push_back({2, mode, rec::RecordedScalar::U8, true});
		session.fields.back().labels = {{QByteArray(1, 0), QStringLiteral("Idle")}, {QByteArray(1, 1), QStringLiteral("Run")}};
		session.fields.push_back({3, slow, rec::RecordedScalar::F32, false});
		for (int i = 0; i < 3; ++i)
			session.fields[i].endpoint = quint32(i + 1);
		rec::RecordingContext context;
		context.folder = folder;
		context.file = QStringLiteral("long.sqlite");
		context.runId = QUuid::createUuid().toString(QUuid::WithoutBraces);
		context.sourceId = QStringLiteral("local_1");
		context.sourceConfidence = QStringLiteral("connection-local");
		context.startedUtcMs = session.utcMs = 1'763'200'000'000 + run * 7'200'000LL;
		context.monotonicOriginNs = 1000;
		context.initialSession = session;
		rec::RecordingStore store;
		CHECK(store.start(context) && reaches(store, rec::RecordingStore::State::Recording));
		for (qint64 sequence = 1; sequence <= readings; ++sequence) {
			rec::RecordedFrame frame;
			frame.sequence = sequence;
			frame.session = 1;
			frame.startedNs = frame.completedNs = 1000 + sequence * 100'000'000;
			frame.utcMs = context.startedUtcMs + sequence * 100;
			frame.count = sequence % 100 ? 2 : 3;
			// 10 once in ten readings and 0 else: the mean is 1, that of the lowest and highest far from it.
			const float value = sequence % 10 ? 0.0F : 10.0F;
			frame.rows[0].field = 1;
			frame.rows[0].width = 4;
			std::memcpy(frame.rows[0].raw.data(), &value, 4);
			frame.rows[1].field = 2;
			frame.rows[1].width = 1;
			frame.rows[1].raw = {quint8(sequence / 1000 % 2)};
			frame.rows[2].field = 3;
			frame.rows[2].width = 4;
			const auto queued = [&] { return store.submit(frame) == rec::RecordingStore::Submission::Queued; };
			CHECK(queued() || (written(store) && queued()));
		}
		CHECK(store.stop() && reaches(store, rec::RecordingStore::State::Finished));
	}
	QQmlApplicationEngine engine;
	engine.setInitialProperties({{QStringLiteral("path"), QDir(folder).filePath(QStringLiteral("long.sqlite"))}, {QStringLiteral("shown"), QStringList{level}}});
	engine.loadData(R"(
import QtQuick
import Telemetry
import Telemetry.Recording
TelemetryWindow {
    id: window
    width: 1000; height: 480; visible: true
    property string path
    property list<string> shown
    property TelemetryHistory past: TelemetryHistory { id: past; file: window.path }
    TelemetryHistoryPlot { objectName: "history"; anchors.fill: parent; history: past; paths: window.shown }
}
)", QUrl(QStringLiteral("qrc:/long.qml")));
	CHECK(engine.rootObjects().size() == 1);
	auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
	auto* history = window->findChild<QObject*>(QStringLiteral("history"));
	auto* plot = window->findChild<QObject*>(QStringLiteral("telemetryHistoryPlot"));
	auto& look = *history->findChild<ux::TelemetryHistoryTraces*>();
	auto* view = plot->property("view").value<QObject*>();
	CHECK(view && QTest::qWaitForWindowExposed(window));
	const auto shows = [&](const QStringList& paths) {
		window->setProperty("shown", paths);
		const bool drawn = await([&] {
			const auto plotted = look.watchTraces().plotted();
			return plotted.size() == paths.size() && !look.busy() && !look.loading() &&
			       std::all_of(paths.begin(), paths.end(), [&](const auto& path) { return look.watchTraces().count(path) > 0; });
		});
		QTest::qWait(200);
		return drawn && await([&] { return !look.busy(); });
	};
	const auto notice = [&] { return plot->property("notice").toString(); };
	// Saves the values and copies them: what is said of each, the rows of the file, and that it is nothing but a table.
	// The file has every reading, whatever is drawn; it is written meanwhile, and said when it is there.
	QString saved, copied, note;
	int rows = 0, drawn = 0;
	const auto takes = [&] {
		const auto file = QDir(folder).filePath(QStringLiteral("out.csv"));
		QVariant done;
		plot->setProperty("notice", QString());
		CHECK(QMetaObject::invokeMethod(plot, "saveValuesTo", Q_RETURN_ARG(QVariant, done), Q_ARG(QVariant, QUrl::fromLocalFile(file))) && done.toBool());
		CHECK(await([&] { return !notice().isEmpty(); }, 60000));
		saved = notice();
		CHECK(QMetaObject::invokeMethod(view, "readingsInRange", Q_RETURN_ARG(int, drawn)));
		QFile out(file);
		CHECK(out.open(QIODevice::ReadOnly | QIODevice::Text));
		const auto bytes = out.readAll();
		// Without its mark a spreadsheet takes UTF-8 for the computer's own letters.
		CHECK(bytes.startsWith("\xEF\xBB\xBFTime of day,"));
		const auto lines = QString::fromUtf8(bytes).trimmed().split(QLatin1Char('\n'));
		rows = int(lines.size()) - 1;
		for (const auto& line : lines)
			CHECK(line.count(QLatin1Char(',')) == lines.first().count(QLatin1Char(',')));
		CHECK(QMetaObject::invokeMethod(plot, "copyValues"));
		copied = notice();
		note = QGuiApplication::clipboard()->text().trimmed().split(QLatin1Char('\n')).last();
		std::printf("  %s\n  %s\n  the copied text ends: %s\n", qPrintable(saved), qPrintable(copied), qPrintable(note.left(120)));
	};
	const auto csvName = [&] {
		QVariant name;
		CHECK(QMetaObject::invokeMethod(plot, "csvName", Q_RETURN_ARG(QVariant, name)));
		return name.toString();
	};
	const auto words = [&](const char* name) {
		const std::function<QQuickItem*(QQuickItem*)> find = [&](QQuickItem* at) -> QQuickItem* {
			if (!at->isVisible())
				return nullptr;
			if (at->objectName() == QLatin1String(name))
				return at;
			for (auto* child : at->childItems())
				if (auto* found = find(child))
					return found;
			return nullptr;
		};
		auto* item = find(window->contentItem());
		return item ? item->property("text").toString() : QString();
	};
	// What the view says of its readings, once it does: how soon the file is read is the computer's affair.
	const auto says = [&](const QString& what) {
		return await([&] {
			QVariantMap range;
			return QMetaObject::invokeMethod(view, "measureRange", Q_RETURN_ARG(QVariantMap, range)) &&
			       range.value(QStringLiteral("held")).toString() == what;
		}, 60000);
	};
	const auto span = [&](int seconds) {
		CHECK(QMetaObject::invokeMethod(view, "choosePreset", Q_ARG(int, seconds ? 600 : 0)));
		if (seconds > 600)
			view->setProperty("spanSeconds", double(seconds));
		QTest::qWait(400);
		CHECK(await([&] { return !look.busy() && !look.loading(); }));
		QTest::qWait(100);
	};

	// The whole run of one number.
	CHECK(await([&] { return history->property("runs").toList().size() == 2; }) && shows({level}));
	const auto of = QStringLiteral("the lowest and highest of 20,000 readings");
	takes();
	CHECK(rows == 20000 && drawn > 4000 && drawn < 10000);
	CHECK(saved == QStringLiteral("Saved 20,000 readings of 1 values to out.csv."));
	CHECK(copied == QStringLiteral("Copied ") + of + QStringLiteral(". Zoom in for every reading."));
	CHECK(note == QStringLiteral("These are ") + of + QStringLiteral(". Zoom in for every reading."));
	plot->setProperty("measuring", true);
	QTest::qWait(200);
	std::printf("  %s\n  %s\n  mean %s, deviation %s\n", qPrintable(words("plotMeasureRange")), qPrintable(words("plotMeasureHeld")),
	            qPrintable(words("plotMeasure_mean")), qPrintable(words("plotMeasure_std")));
	CHECK(words("plotMeasureRange").endsWith(QStringLiteral("%1 rows of 20,000 readings").arg(QLocale().toString(drawn))));
	CHECK(words("plotMeasureHeld") == QStringLiteral("Mean and Std dev marked \u2248 come from ") + of + QStringLiteral(", not from every reading. Zoom in for the exact ones."));
	CHECK(words("plotMeasure_mean").startsWith(QChar(0x2248)) && words("plotMeasure_std").startsWith(QChar(0x2248)));
	CHECK(!words("plotMeasure_min").contains(QChar(0x2248)) && words("plotMeasure_max") == QStringLiteral("10"));
	if (const auto shots = qEnvironmentVariable("TELEMETRY_SHOTS"); !shots.isEmpty())
		for (const int width : {1000, 420}) {
			window->resize(width, 480);
			QTest::qWait(400);
			CHECK(window->grabWindow().save(QDir(shots).filePath(QStringLiteral("long-view-%1.png").arg(width))));
		}
	window->resize(1000, 480);
	QTest::qWait(200);

	// Ten minutes of it: every reading, the true mean, and nothing said.
	span(600);
	CHECK(says({}));
	const bool exact = await([&] {
		return words("plotMeasureHeld").isEmpty() && words("plotMeasure_mean").toDouble() > 0.98 && words("plotMeasure_mean").toDouble() < 1.02;
	}, 60000);
	std::printf("  %s, mean %s\n", qPrintable(words("plotMeasureRange")), qPrintable(words("plotMeasure_mean")));
	CHECK(exact);
	takes();
	CHECK(rows >= 6000 && rows <= 6001 && saved == QStringLiteral("Saved %1 readings of 1 values to out.csv.").arg(QLocale().toString(rows)));
	CHECK(copied == QStringLiteral("Copied %1 readings of 1 values.").arg(QLocale().toString(rows)) && !csvName().contains(QLatin1Char('(')));
	CHECK(note.contains(QLatin1Char('\t')));

	// Half an hour of its thirty-three minutes: how many of them is not known, and not guessed.
	span(1800);
	CHECK(says(QStringLiteral("the lowest and highest")));
	takes();
	CHECK(rows >= 18000 && rows <= 18001 && saved == QStringLiteral("Saved %1 readings of 1 values to out.csv.").arg(QLocale().toString(rows)));
	CHECK(copied == QStringLiteral("Copied the lowest and highest. Zoom in for every reading."));

	// A state is there with its changes, and its times are right; beside a number, and beside a value that is all there.
	span(0);
	CHECK(shows({mode}));
	takes();
	CHECK(rows == 20000 && drawn < 100 && copied == QStringLiteral("Copied the changes among 20,000 readings. Zoom in for every reading."));
	CHECK(words("plotMeasureHeld").isEmpty());
	CHECK(shows({level, mode}));
	takes();
	CHECK(rows == 20000 && saved == QStringLiteral("Saved 20,000 readings of 2 values to out.csv."));
	CHECK(copied == QStringLiteral("Copied the lowest and highest of a number and the changes of a state, out of 40,000 readings. Zoom in for every reading."));
	CHECK(shows({level, slow}));
	takes();
	CHECK(rows == 20000 && copied == QStringLiteral("Copied the lowest and highest of 20,000 readings, and every reading of the rest. Zoom in for every reading."));
	CHECK(shows({slow}));
	takes();
	CHECK(rows == 200 && saved.startsWith(QStringLiteral("Saved 200 readings of 1 values")));

	// Every run on one axis: the readings of both.
	CHECK(shows({level}));
	bool done = false;
	CHECK(QMetaObject::invokeMethod(history, "selectAllRuns", Q_RETURN_ARG(bool, done)) && done);
	CHECK(await([&] { return !look.busy() && !look.loading() && look.watchTraces().count(level) > 0; }));
	span(0);
	takes();
	CHECK(rows == 40000 && saved == QStringLiteral("Saved 40,000 readings of 1 values to out.csv."));
}
// The same of a run that is still being written: what came after it was read is there reading by reading, a state's too,
// and is counted once. And no number is said where it would be a guess: the last hours of this run have few readings.
void grownView(const QString& folder)
{
	const auto level = QStringLiteral("load/Level"), mode = QStringLiteral("load/Mode");
	rec::RecordedSession session;
	session.key = 1;
	session.nativeSession = session.admission = QStringLiteral("1");
	session.fingerprint = QByteArray(8, 'g');
	session.monotonicNs = 1000;
	session.fields.push_back({1, level, rec::RecordedScalar::F32, false});
	session.fields.push_back({2, mode, rec::RecordedScalar::U8, true});
	session.fields.back().labels = {{QByteArray(1, 0), QStringLiteral("Idle")}, {QByteArray(1, 1), QStringLiteral("Run")}};
	session.fields[0].endpoint = 1;
	session.fields[1].endpoint = 2;
	rec::RecordingContext context;
	context.folder = folder;
	context.file = QStringLiteral("grown.sqlite");
	context.runId = QUuid::createUuid().toString(QUuid::WithoutBraces);
	context.sourceId = QStringLiteral("local_1");
	context.sourceConfidence = QStringLiteral("connection-local");
	context.startedUtcMs = session.utcMs = 1'763'200'000'000;
	context.monotonicOriginNs = 1000;
	context.initialSession = session;
	rec::RecordingStore store;
	CHECK(store.start(context) && reaches(store, rec::RecordingStore::State::Recording));
	qint64 sequence = 0, atMs = 0;
	const auto writes = [&](int count, qint64 stepMs) {
		for (int i = 0; i < count; ++i) {
			atMs += stepMs;
			rec::RecordedFrame frame;
			frame.sequence = ++sequence;
			frame.session = 1;
			frame.startedNs = frame.completedNs = 1000 + atMs * 1'000'000;
			frame.utcMs = context.startedUtcMs + atMs;
			frame.count = 2;
			const float value = sequence % 10 ? 0.0F : 10.0F;
			frame.rows[0].field = 1;
			frame.rows[0].width = 4;
			std::memcpy(frame.rows[0].raw.data(), &value, 4);
			frame.rows[1].field = 2;
			frame.rows[1].width = 1;
			frame.rows[1].raw = {quint8(sequence / 1000 % 2)};
			const auto queued = [&] { return store.submit(frame) == rec::RecordingStore::Submission::Queued; };
			CHECK(queued() || (written(store) && queued()));
		}
		CHECK(written(store));
	};
	writes(20000, 100);
	ManyTraces traces(folder);
	CHECK(traces.open(context.file) && traces.settled());
	traces.setLiveRunId(context.runId);
	QQuickWindow window;
	window.resize(800, 400);
	ux::TraceView view;
	view.setParentItem(window.contentItem());
	view.setSize({800, 400});
	window.show();
	CHECK(QTest::qWaitForWindowExposed(&window));
	view.setTraces(&traces.watchTraces());
	traces.setView(&view);
	const auto held = [&](const char* key = "held") { return view.measureRange().value(QLatin1String(key)).toString(); };
	// Once it does: how soon the file is read is the computer's affair.
	const auto says = [&](const QString& what) { return await([&] { return held() == what; }, 60000); };
	const auto span = [&](int seconds) {
		view.choosePreset(seconds);
		QTest::qWait(400);
		return traces.settled();
	};
	const auto has = [&](const QString& path) { return traces.watchTraces().readings(path)->back().ns; };
	CHECK(traces.add(level).isEmpty() && traces.settled() && span(0));
	CHECK(says(QStringLiteral("the lowest and highest of 20,000 readings")));
	const auto before = has(level);
	writes(3000, 100);
	CHECK(await([&] { return has(level) >= before + 299'000'000'000; }, 60000) && traces.settled());
	// Zoomed in and out again what is drawn is put together anew.
	CHECK(span(600) && says({}) && span(0));
	const bool once = says(QStringLiteral("the lowest and highest of 23,000 readings"));
	std::printf("  3,000 readings more: %s\n", qPrintable(held()));
	CHECK(once);

	// A state: those of its readings that came since are all there, and not only its changes.
	traces.remove(level);
	CHECK(traces.add(mode).isEmpty() && traces.settled() && span(0) && says(QStringLiteral("the changes among 23,000 readings")));
	const auto last = has(mode);
	writes(2000, 100);
	CHECK(await([&] { return has(mode) >= last + 199'000'000'000; }, 60000) && traces.settled() && span(60) && says({}));
	std::printf("  a state, its last minute: %d readings, \"%s\"\n", view.readingsInRange(), qPrintable(held()));
	CHECK(view.readingsInRange() >= 600 && view.readingsInRange() <= 601);
	CHECK(span(0) && says(QStringLiteral("the changes among 25,000 readings")));
	traces.remove(mode);

	// Hours with a reading now and then: those in view were as good as all there, and "about 17,000" was said of them.
	writes(100, 200'000);
	traces.refresh();
	CHECK(traces.settled() && store.stop() && reaches(store, rec::RecordingStore::State::Finished));
	ManyTraces after(folder);
	CHECK(after.open(context.file) && after.settled() && after.add(level).isEmpty() && after.settled());
	view.setTraces(&after.watchTraces());
	after.setView(&view);
	CHECK(span(0) && says(QStringLiteral("the lowest and highest of 25,100 readings")) && held("recorded") == QStringLiteral("25,100"));
	view.choosePreset(600);
	view.setProperty("spanSeconds", 19'000.0);
	const bool plain = says(QStringLiteral("the lowest and highest"));
	std::printf("  the last hours: %d rows, %s\n", view.readingsInRange(), qPrintable(held()));
	CHECK(plain && view.readingsInRange() < 100 && held("recorded").isEmpty());
	// And they are a line: that it was read far more often before is no pause between two of these. Wide enough for a
	// row of dots to have room between them.
	window.resize(2400, 400);
	view.setSize({2400, 400});
	const QColor red(Qt::red);
	QVariantList colors;
	for (int i = 0; i < 16; ++i)
		colors << red;
	CHECK(view.setProperty("colors", colors));
	const auto lined = [&](const char* what) {
		QTest::qWait(200);
		const auto picture = window.grabWindow();
		const auto area = view.mapRectToScene(view.property("plotArea").toRectF());
		int columns = 0, drawn = 0;
		for (int x = int(area.left()) + 2; x < int(area.right()) - 2; ++x, ++columns)
			for (int y = int(area.top()) + 4; y < int(area.bottom()) - 4; ++y) {
				const QColor at = picture.pixelColor(x, y);
				if (at.red() > at.green() + 60 && at.red() > at.blue() + 60) {
					++drawn;
					break;
				}
			}
		std::printf("  %s: the line is in %d of %d columns\n", what, drawn, columns);
		if (const auto shots = qEnvironmentVariable("TELEMETRY_SHOTS"); !shots.isEmpty())
			picture.save(shots + QStringLiteral("/qml-grown-%1.png").arg(QString::fromLatin1(what).left(3)));
		return columns > 2000 && drawn >= columns - 30;
	};
	const bool slow = lined("the last hours, a reading every 200 s");
	CHECK(span(0) && says(QStringLiteral("the lowest and highest of 25,100 readings")));
	const bool all = lined("the whole of it");
	CHECK(slow && all);
}
// A saved Trend of a run whose values are still being read, and the user goes to another run, or
// to every run, in that moment: it is plotted there, once, and nothing takes it or what the user
// adds away later.
void goneWhileRead(const ManyValues& of, bool everyRun)
{
	QVariantMap saved;
	{
		ManyTraces traces(of);
		CHECK(traces.open(of.file) && traces.settled() && traces.selectRun(of.runs - 1) && traces.settled());
		CHECK(traces.add(of.two).isEmpty() && traces.settled());
		saved = traces.capture();
	}
	ManyTraces traces(of);
	bool gone = false;
	QObject::connect(&traces, &ux::RecordedTraces::runChanged, &traces, [&] {
		if (!gone && traces.runIndex() == of.runs - 1 && traces.values().isEmpty())
			gone = everyRun ? traces.selectAllRuns() : traces.selectRun(0);
	});
	CHECK(traces.restore(saved) && await([&] { return gone; }) && traces.settled());
	const auto plotted = [&] { return traces.watchTraces().plotted(); };
	std::printf("gone to %s while the saved run was read: %d plotted\n", everyRun ? "every run" : "another run", int(plotted().size()));
	CHECK(traces.allRuns() == everyRun && plotted() == QStringList{of.two});
	CHECK(traces.drawn(of.two) == (everyRun ? of.runs : 1) * of.readings);
	CHECK(traces.add(of.one).isEmpty() && traces.settled());
	const auto now = traces.capture();
	CHECK(now.value(QStringLiteral("plotted")).toStringList() == (QStringList{of.two, of.one}) &&
	      now.value(QStringLiteral("allRuns")).toBool() == everyRun);
	traces.refresh();
	CHECK(traces.settled() && plotted() == (QStringList{of.two, of.one}) && traces.allRuns() == everyRun);
}
// What is added while a saved Trend still waits is refused in words, not taken and then lost when
// the saved one comes: of one run, whose values are read, and of every run, whose parts are.
void addedWhileRead(const ManyValues& of)
{
	ManyTraces first(of);
	CHECK(first.open(of.file) && first.settled() && first.selectRun(of.runs - 1) && first.settled());
	CHECK(first.add(of.two).isEmpty() && first.settled());
	const auto one = first.capture();
	CHECK(first.selectAllRuns() && first.settled());
	for (const auto& saved : {one, first.capture()}) {
		ManyTraces traces(of);
		const bool everyRun = saved.value(QStringLiteral("allRuns")).toBool();
		QStringList why;
		QObject::connect(&traces, &ux::RecordedTraces::runChanged, &traces, [&] {
			if (why.isEmpty() && traces.allRuns() == everyRun && !traces.runs().isEmpty() && traces.watchTraces().plotted().isEmpty())
				why = {traces.add(of.one), everyRun ? QStringLiteral("not offered") : traces.addFromRun(0, of.one)};
		});
		CHECK(traces.restore(saved) && await([&] { return !why.isEmpty(); }) && traces.settled());
		std::printf("added while %s: \"%s\", from another run: \"%s\"; %d plotted\n", everyRun ? "the parts are read" : "the run is read",
		            qPrintable(why[0]), qPrintable(why[1]), int(traces.watchTraces().plotted().size()));
		CHECK(!why[0].isEmpty() && !why[1].isEmpty() && traces.watchTraces().plotted() == QStringList{of.two});
	}
}
// What the Trend says over an empty graph, looked at in every frame that is drawn: that there are
// no readings only when the recording was read and brought none.
struct Words {
	QQmlApplicationEngine engine;
	QQuickWindow* window = nullptr;
	int untrue = 0;
	QStringList said;
	ManyTraces& traces;
	QString path;

	Words(ManyTraces& of, const QString& value) : traces(of), path(value)
	{
		engine.setInitialProperties({{QStringLiteral("look"), QVariant::fromValue<QObject*>(&traces)}});
		engine.loadData(R"(
import QtQuick
import Telemetry
import Telemetry.UX
TelemetryWindow {
    id: window
    width: 900; height: 420; visible: true
    property var look
    TracePlot {
        anchors.fill: parent
        traces: window.look.traces
        recording: true
        writing: window.look.writing
        waitingText: window.look.loading ? "Reading" : "No readings"
    }
}
)", QUrl(QStringLiteral("qrc:/words.qml")));
		CHECK(engine.rootObjects().size() == 1);
		window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
		CHECK(window);
		QObject::connect(window, &QQuickWindow::afterAnimating, window, [this] {
			const auto now = text();
			if (said.isEmpty() || said.last() != now)
				said << now;
			untrue += now == QStringLiteral("No readings");
		});
	}
	QString text() const
	{
		auto* label = window->findChild<QQuickItem*>(QStringLiteral("plotWaiting"));
		return label && label->isVisible() ? label->property("text").toString() : QStringLiteral("(none)");
	}
	// Frames for longer than two looks of the graph, and until the curve is drawn with all its
	// readings.
	bool shows(const char* what, int readings)
	{
		QElapsedTimer clock;
		clock.start();
		const auto shown = [&] { return text() == QStringLiteral("(none)") && traces.drawn(path) == readings; };
		while (clock.elapsed() < 700 || (!shown() && clock.elapsed() < 10000)) {
			window->requestUpdate();
			QTest::qWait(5);
		}
		std::printf("%s: %d of %d readings, %d frames said there are none (%s)\n", what, traces.drawn(path), readings, untrue,
		            qPrintable(said.join(QStringLiteral(" > "))));
		const bool good = shown() && untrue == 0;
		untrue = 0;
		said.clear();
		return good;
	}
};
void saysNothingUntrue(const ManyValues& of)
{
	bool good = true;
	{
		ManyTraces traces(of);
		CHECK(traces.open(of.file) && traces.settled() && traces.add(of.one).isEmpty() && traces.settled());
		Words words(traces, of.one);
		good = words.shows("a run, read before the window", of.readings) && good;
		for (int time = 0; time < 3; ++time) {
			CHECK(traces.selectRun(of.runs - 1 - time));
			good = words.shows("another run chosen", of.readings) && good;
			CHECK(traces.selectAllRuns());
			good = words.shows("every run chosen", of.runs * of.readings) && good;
		}
		traces.refresh();
		good = words.shows("every run, the file's runs read again", of.runs * of.readings) && good;
		// Where there are none it is said, in one run and in every one.
		const auto never = QStringLiteral("load/V0003");
		CHECK(traces.selectRun(0) && traces.settled());
		traces.remove(of.one);
		CHECK(traces.settled() && traces.add(of.two).isEmpty());
		words.path = of.two;
		good = words.shows("a value put on an empty Trend", of.readings) && good;
		CHECK(traces.add(never).isEmpty());
		traces.remove(of.two);
		CHECK(await([&] { return words.text() == QStringLiteral("No readings"); }));
		CHECK(traces.selectAllRuns() && traces.settled() && await([&] { return words.text() == QStringLiteral("No readings"); }));
	}
	// A run whose last reading, or its only one, comes as it ends, when what was asked of the file
	// before is answered and the answer still waits: the list of its values, or a look for new ones.
	rec::RecordedSession session;
	session.key = 1;
	session.nativeSession = session.admission = QStringLiteral("1");
	session.fingerprint = QByteArray(8, 'w');
	session.monotonicNs = 1000;
	session.fields.push_back({1, of.one, rec::RecordedScalar::F32, false});
	session.fields.back().endpoint = 1;
	for (const int before : {0, 1})
		for (const bool followed : {false, true})
			for (const bool everyRun : {false, true}) {
			rec::RecordingContext context;
			context.folder = of.folder;
			context.file = QStringLiteral("short-%1%2%3.sqlite").arg(before).arg(followed).arg(everyRun);
			context.runId = QUuid::createUuid().toString(QUuid::WithoutBraces);
			context.sourceId = QStringLiteral("local_1");
			context.sourceConfidence = QStringLiteral("connection-local");
			context.startedUtcMs = session.utcMs = 1'763'200'000'000;
			context.monotonicOriginNs = 1000;
			context.initialSession = session;
			rec::RecordingStore store;
			CHECK(store.start(context) && reaches(store, rec::RecordingStore::State::Recording));
			const auto reads = [&](qint64 sequence) {
				rec::RecordedFrame frame;
				frame.sequence = sequence;
				frame.session = 1;
				frame.startedNs = frame.completedNs = 1000 + sequence * 100'000'000;
				frame.utcMs = context.startedUtcMs + sequence * 100;
				frame.count = 1;
				frame.rows[0].field = 1;
				frame.rows[0].width = 4;
				return store.submit(frame) == rec::RecordingStore::Submission::Queued;
			};
			CHECK(!before || (reads(1) && written(store)));
			ManyTraces traces(of);
			Words words(traces, of.one);
			const auto ends = [&] {
				QThread::msleep(200);
				const bool queued = reads(before + 1) && store.stop();
				// Ended in the file, while nothing here is told of it yet.
				const auto name = QStringLiteral("look");
				QElapsedTimer clock;
				clock.start();
				bool closed = false;
				while (!closed && clock.elapsed() < 10000) {
					QThread::msleep(20);
					auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name);
					db.setDatabaseName(QDir(of.folder).filePath(context.file));
					db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
					QSqlQuery state(db.open() ? QStringLiteral("SELECT state FROM runs") : QString(), db);
					closed = state.next() && state.value(0).toString() == QStringLiteral("closed");
					state = QSqlQuery();
					db = {};
					QSqlDatabase::removeDatabase(name);
				}
				traces.setLiveRunId({});
				return queued && closed;
			};
			bool ended = false;
			traces.setPreferredPaths({of.one});
			traces.setLiveRunId(context.runId);
			CHECK(traces.open(context.file, context.runId));
			if (followed) {
				CHECK(await([&] { return !traces.runs().isEmpty() && traces.watchTraces().plotted().size() == 1; }));
				if (everyRun)
					CHECK(traces.selectAllRuns());
				QObject::connect(&traces, &ux::RecordedTraces::refreshing, &traces, [&] {
					if (!ended)
						ended = ends();
				});
				CHECK(await([&] { return ended; }));
			} else {
				CHECK(ends());
				if (everyRun)
					CHECK(await([&] { return !traces.runs().isEmpty(); }) && traces.selectAllRuns());
			}
			CHECK(reaches(store, rec::RecordingStore::State::Finished));
			const auto what = QStringLiteral("%1, ended while %2").arg(everyRun ? QStringLiteral("every run") : QStringLiteral("a run"),
			                                                          followed ? QStringLiteral("it was followed") : QStringLiteral("its values were listed"));
			good = words.shows(qPrintable(what), before + 1) && good;
			CHECK(await([&] { return !traces.busy(); }));
		}
	CHECK(good);
}
// Two runs of one value, ten readings each: every run's values are in the first read.
const auto few = QStringLiteral("few.sqlite");
void fewReadings(const ManyValues& of)
{
	for (int run = 0; run < 2; ++run) {
		rec::RecordedSession session;
		session.key = 1;
		session.nativeSession = session.admission = QStringLiteral("1");
		session.fingerprint = QByteArray(8, 'f');
		session.monotonicNs = 1000;
		session.fields.push_back({1, of.one, rec::RecordedScalar::F32, false});
		session.fields.back().endpoint = 1;
		rec::RecordingContext context;
		context.folder = of.folder;
		context.file = few;
		context.runId = QUuid::createUuid().toString(QUuid::WithoutBraces);
		context.sourceId = QStringLiteral("local_1");
		context.sourceConfidence = QStringLiteral("connection-local");
		context.startedUtcMs = session.utcMs = 1'763'200'000'000 + run * 3'600'000LL;
		context.monotonicOriginNs = 1000;
		context.initialSession = session;
		rec::RecordingStore store;
		CHECK(store.start(context) && reaches(store, rec::RecordingStore::State::Recording));
		bool queued = true;
		for (qint64 sequence = 1; sequence <= 10; ++sequence) {
			rec::RecordedFrame frame;
			frame.sequence = sequence;
			frame.session = 1;
			frame.startedNs = frame.completedNs = 1000 + sequence * 100'000'000;
			frame.utcMs = context.startedUtcMs + sequence * 100;
			frame.count = 1;
			frame.rows[0].field = 1;
			frame.rows[0].width = 4;
			queued = queued && store.submit(frame) == rec::RecordingStore::Submission::Queued;
		}
		CHECK(queued && store.stop() && reaches(store, rec::RecordingStore::State::Finished));
	}
}
// A read that fails, at each stage of a Trend: the reading is over then and says why, and once the
// file can be read again, reading its runs again brings what was missing.
void readFails(const ManyValues& of)
{
	rec::HistoryReader reader;
	enum class Way { Gone, Damaged, Held };
	QByteArray whole;
	const auto holder = QStringLiteral("holder");
	// Every page after the first written over; or a program that keeps the file for itself.
	const auto broken = [&](const QString& path, Way way, bool now) {
		if (way == Way::Gone)
			return now ? QFile::rename(path, path + QStringLiteral(".away")) : QFile::rename(path + QStringLiteral(".away"), path);
		if (way == Way::Damaged) {
			constexpr qint64 page = 4096;
			QFile file(path);
			if (!file.open(QIODevice::ReadWrite))
				return false;
			if (now)
				whole = file.readAll();
			const auto rest = now ? QByteArray(whole.size() - page, char(0xff)) : whole.mid(page);
			return file.seek(page) && file.write(rest) == rest.size();
		}
		if (now) {
			auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), holder);
			db.setDatabaseName(path);
			return db.open() && QSqlQuery(db).exec(QStringLiteral("PRAGMA locking_mode=EXCLUSIVE")) &&
			       QSqlQuery(db).exec(QStringLiteral("BEGIN EXCLUSIVE"));
		}
		QSqlDatabase::database(holder, false).close();
		QSqlDatabase::removeDatabase(holder);
		return true;
	};
	// While the reader has no connection to it.
	const auto turns = [&](const QString& file, Way way, bool now) {
		std::optional<bool> done;
		reader.release(of.folder, [&] { done = broken(QDir(of.folder).filePath(file), way, now); });
		const bool good = await([&] { return done.has_value(); }) && *done;
		QTest::qWait(20); // and read again from now on
		return good;
	};
	struct Stage {
		const char* what;
		QString file;
		std::function<bool(ManyTraces&)> go, again;
		int readings;
	};
	const auto refresh = [](ManyTraces& traces) { traces.refresh(); return true; };
	const Stage stages[]{
	    {"the readings of a run", of.file, [](ManyTraces& traces) { return traces.selectRun(1); }, refresh, of.readings},
	    {"the readings of a run, chosen again", of.file, [](ManyTraces& traces) { return traces.selectRun(1); },
	     [](ManyTraces& traces) { return traces.selectRun(1); }, of.readings},
	    {"the values of a run", of.file, [](ManyTraces& traces) { return traces.selectRun(3); }, refresh, of.readings},
	    {"the parts of every run", of.file, [](ManyTraces& traces) { return traces.selectAllRuns(); }, refresh, of.runs * of.readings},
	    {"the readings of every run", few, [](ManyTraces& traces) { return traces.selectAllRuns(); }, refresh, 20},
	    {"the values of another run, for + Value", of.file, [](ManyTraces& traces) { return traces.valuesOf(3).isEmpty(); },
	     [](ManyTraces& traces) { return traces.valuesOf(3).isEmpty(); }, of.readings},
	    {"the runs of the file", few, [](ManyTraces& traces) { traces.refresh(); return true; }, refresh, 10},
	};
	bool good = true;
	for (const auto& [way, called] : {std::pair{Way::Gone, "gone"}, {Way::Damaged, "damaged"}, {Way::Held, "held"}})
		for (const auto& stage : stages) {
			ManyTraces traces(of, &reader);
			CHECK(traces.open(stage.file) && traces.settled() && traces.add(of.one).isEmpty() && traces.settled());
			CHECK(turns(stage.file, way, true) && stage.go(traces) && await([&] { return !traces.busy(); }));
			QTest::qWait(50);
			const bool over = !traces.busy() && !traces.loading();
			const auto why = traces.problem();
			CHECK(turns(stage.file, way, false) && stage.again(traces) && await([&] { return !traces.busy(); }));
			const bool came = await([&] { return !traces.busy() && !traces.loading(); }) && traces.problem().isEmpty() &&
			                  traces.drawn(of.one) == stage.readings;
			std::printf("%s, the file %s: %s, \"%s\"; the file back: %d of %d readings%s\n", stage.what, called,
			            over ? "over" : "STILL READING", qPrintable(why), traces.drawn(of.one), stage.readings, came ? "" : " - NOT RIGHT");
			good = good && over && !why.isEmpty() && came;
		}
	CHECK(good);
}
// Only so many runs and sessions of a file are listed, and an older one has no place on the time
// axis of every run: none of its readings may be drawn, over others that it has nothing to do with.
// The second run grows to as many sessions as are listed, and a third of two comes: the first run,
// whose clock is the axis's, and the second one's first session are listed no more.
void olderThanListed(const ManyValues& of)
{
	rec::RecordedSession session;
	session.nativeSession = session.admission = QStringLiteral("1");
	session.fingerprint = QByteArray(8, 'o');
	session.monotonicNs = 1000;
	session.fields.push_back({1, of.one, rec::RecordedScalar::F32, false});
	session.fields.back().endpoint = 1;
	const auto file = QStringLiteral("sessions.sqlite");
	// A run of so many sessions, ten readings of the value in each.
	const auto recorded = [&](int hour, int sessions) {
		rec::RecordingContext context;
		context.folder = of.folder;
		context.file = file;
		context.runId = QUuid::createUuid().toString(QUuid::WithoutBraces);
		context.sourceId = QStringLiteral("local_1");
		context.sourceConfidence = QStringLiteral("connection-local");
		context.monotonicOriginNs = 1000;
		context.startedUtcMs = session.utcMs = 1'763'200'000'000 + hour * 3'600'000LL;
		session.key = 1;
		context.initialSession = session;
		rec::RecordingStore store;
		bool good = store.start(context) && reaches(store, rec::RecordingStore::State::Recording);
		for (qint64 sequence = 1; good && sequence <= sessions * 10; ++sequence) {
			if (sequence % 10 == 1 && sequence > 1) {
				++session.key;
				good = store.beginSession(session);
			}
			rec::RecordedFrame frame;
			frame.sequence = sequence;
			frame.session = session.key;
			frame.startedNs = frame.completedNs = 1000 + sequence * 100'000'000;
			frame.utcMs = context.startedUtcMs + sequence * 100;
			frame.count = 1;
			frame.rows[0].field = 1;
			frame.rows[0].width = 4;
			good = good && store.submit(frame) == rec::RecordingStore::Submission::Queued;
		}
		return good && store.stop() && reaches(store, rec::RecordingStore::State::Finished);
	};
	CHECK(recorded(0, 1) && recorded(1, 2));
	ManyTraces traces(of);
	CHECK(traces.open(file) && traces.settled() && traces.selectAllRuns() && traces.settled());
	CHECK(traces.add(of.one).isEmpty() && traces.settled() && traces.runs().size() == entries(2, 3) && traces.drawn(of.one) == 30);
	CHECK(!traces.catalogLimited());
	// Its sessions of another value, in one step: a recorder's own would wait for the disk one by one.
	{
		const auto name = QStringLiteral("filler");
		auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name);
		db.setDatabaseName(QDir(of.folder).filePath(file));
		CHECK(db.open() && db.transaction());
		const auto numbers = QStringLiteral("WITH RECURSIVE n(k) AS (SELECT 3 UNION ALL SELECT k+1 FROM n WHERE k<%1) ").arg(rec::recordingSessions - 1);
		const auto as = QStringLiteral("FROM n JOIN %1 s ON s.run=(SELECT max(id) FROM runs) AND s.%2=2");
		CHECK(QSqlQuery(db).exec(numbers + QStringLiteral("INSERT INTO sessions SELECT s.run,n.k,s.native,s.admission,s.fingerprint,s.utc,s.mono_ns ") +
		                         as.arg(QStringLiteral("sessions"), QStringLiteral("key"))));
		CHECK(QSqlQuery(db).exec(numbers + QStringLiteral("INSERT INTO fields SELECT s.run,n.k,s.id,'%1',s.enumeration,s.scalar,s.width,s.endpoint ").arg(of.two) +
		                         as.arg(QStringLiteral("fields"), QStringLiteral("session"))));
		CHECK(db.commit());
		db.close();
		db = {};
		QSqlDatabase::removeDatabase(name);
	}
	CHECK(recorded(2, 2));
	traces.refresh();
	// The list takes 25 s with the sanitizers, as they are set where these checks run by themselves.
	const bool over = traces.settled(180000);
	const auto* readings = traces.watchTraces().readings(of.one);
	const bool ordered = readings && std::is_sorted(readings->begin(), readings->end(), [](const auto& a, const auto& b) { return a.ns < b.ns; });
	std::printf("%d of 4098 runs and sessions listed: %s, %d of 30 readings, %s, %s\n", int(traces.runs().size()),
	            traces.allRuns() ? "every run" : "ONE RUN", traces.drawn(of.one), ordered ? "in their order" : "OUT OF ORDER",
	            traces.catalogLimited() ? "older ones said to be missing" : "NOT SAID");
	CHECK(over && traces.runs().size() == entries(2, rec::recordingSessions) && traces.allRuns() && traces.catalogLimited());
	CHECK(ordered && traces.drawn(of.one) == 30);
	if (!asWhole)
		return;
	// The run of so many sessions by itself: the readings of those that are listed.
	CHECK(traces.selectRun(1) && traces.settled(180000) && !traces.allRuns() && traces.runIndex() == 1);
	CHECK(traces.drawn(of.one) == 10 && traces.selectRun(0) && traces.settled() && traces.drawn(of.one) == 20);
}
// A recording gains one session after another, and each is looked at while it is the newest: the
// values of a few are kept, not of every one, and those of an older one come when it is chosen.
void keptFew(const ManyValues& of)
{
	constexpr int values = rec::recordingValues / 2 + 1, sessions = 8; // the first read brings one session whole
	rec::RecordedSession session;
	session.nativeSession = session.admission = QStringLiteral("1");
	session.fingerprint = QByteArray(8, 'k');
	session.monotonicNs = 1000;
	session.key = 1;
	for (int i = 0; i < values; ++i) {
		session.fields.push_back({quint64(i), QStringLiteral("load/V%1").arg(i, 4, 10, QChar(u'0')), rec::RecordedScalar::F32, false});
		session.fields.back().endpoint = quint32(i);
	}
	rec::RecordingContext context;
	context.folder = of.folder;
	context.file = QStringLiteral("gains.sqlite");
	context.runId = QUuid::createUuid().toString(QUuid::WithoutBraces);
	context.sourceId = QStringLiteral("local_1");
	context.sourceConfidence = QStringLiteral("connection-local");
	context.monotonicOriginNs = 1000;
	context.startedUtcMs = session.utcMs = 1'763'200'000'000;
	context.initialSession = session;
	rec::RecordingStore store;
	CHECK(store.start(context) && reaches(store, rec::RecordingStore::State::Recording));
	ManyTraces traces(of);
	bool looked = traces.open(context.file) && traces.settled();
	for (; looked && session.key <= sessions; ++session.key) {
		rec::RecordedFrame frame;
		frame.sequence = frame.session = session.key;
		frame.startedNs = frame.completedNs = 1000 + session.key * 100'000'000;
		frame.utcMs = context.startedUtcMs + session.key * 100;
		frame.count = 1;
		frame.rows[0].field = 1;
		frame.rows[0].width = 4;
		looked = (session.key == 1 || store.beginSession(session)) && store.submit(frame) == rec::RecordingStore::Submission::Queued &&
		         written(store);
		traces.refresh();
		looked = looked && traces.settled() && traces.runs().size() == entries(1, session.key) && traces.selectRun(0) && traces.settled() &&
		         traces.values().size() == values;
	}
	CHECK(looked);
	if (asWhole) {
		// One run, the values of its older sessions given up: what is drawn is of all of them.
		CHECK(traces.add(of.one).isEmpty() && traces.settled());
		std::printf("a run of %d sessions, of more values than are kept: %d readings drawn, %d values\n", sessions, traces.drawn(of.one),
		            int(traces.values().size()));
		CHECK(traces.drawn(of.one) == sessions && traces.values().size() == values && !traces.catalogLimited());
		CHECK(store.stop() && reaches(store, rec::RecordingStore::State::Finished));
		return;
	}
	// Asked in one go: what is not here is read, and has not come yet.
	int here = 0;
	for (int i = 0; i < sessions; ++i)
		here += traces.valuesOf(i).isEmpty() ? 0 : 1;
	std::printf("%d sessions looked at as they came: the values of %d are kept\n", sessions, here);
	CHECK(here == 4); // the newest, listed whole, and three
	CHECK(traces.settled() && traces.selectRun(sessions - 1) && traces.settled() && traces.values().size() == values);
	CHECK(store.stop() && reaches(store, rec::RecordingStore::State::Finished));
}
// A session's only reading comes after the session was looked at, and after a newer one took its
// place in the first read of the file: it is there, and on the curve, when the file is read again.
// The session is shown all the while, or the newer one is, or every run.
void readLate(const ManyValues& of)
{
	constexpr int values = rec::recordingValues / 2 + 1; // the first read brings one session whole
	enum class Shown { Older, Newer, Every };
	bool good = true;
	for (const auto shown : {Shown::Older, Shown::Newer, Shown::Every}) {
		rec::RecordedSession session;
		session.nativeSession = session.admission = QStringLiteral("1");
		session.fingerprint = QByteArray(8, 'l');
		session.monotonicNs = 1000;
		session.key = 1;
		for (int i = 0; i < values; ++i) {
			session.fields.push_back({quint64(i), QStringLiteral("load/V%1").arg(i, 4, 10, QChar(u'0')), rec::RecordedScalar::F32, false});
			session.fields.back().endpoint = quint32(i);
		}
		rec::RecordingContext context;
		context.folder = of.folder;
		context.file = QStringLiteral("late-%1.sqlite").arg(int(shown));
		context.runId = QUuid::createUuid().toString(QUuid::WithoutBraces);
		context.sourceId = QStringLiteral("local_1");
		context.sourceConfidence = QStringLiteral("connection-local");
		context.monotonicOriginNs = 1000;
		context.startedUtcMs = session.utcMs = 1'763'200'000'000;
		context.initialSession = session;
		rec::RecordingStore store;
		CHECK(store.start(context) && reaches(store, rec::RecordingStore::State::Recording));
		const auto read = [&](qint64 sequence, qint64 key) {
			rec::RecordedFrame frame;
			frame.sequence = sequence;
			frame.session = key;
			frame.startedNs = frame.completedNs = 1000 + sequence * 100'000'000;
			frame.utcMs = context.startedUtcMs + sequence * 100;
			frame.count = 1;
			frame.rows[0].field = 1;
			frame.rows[0].width = 4;
			return store.submit(frame) == rec::RecordingStore::Submission::Queued && written(store);
		};
		ManyTraces traces(of);
		CHECK(traces.open(context.file) && traces.settled() && traces.runs().size() == 1);
		CHECK(traces.add(of.one).isEmpty() && traces.settled() && traces.drawn(of.one) == 0);
		CHECK(shown != Shown::Every || (traces.selectAllRuns() && traces.settled()));
		session.key = 2;
		CHECK(store.beginSession(session) && read(1, 2));
		traces.refresh();
		CHECK(traces.settled() && traces.runs().size() == entries(1, 2));
		CHECK(shown != Shown::Newer || (traces.selectRun(0) && traces.settled() && traces.drawn(of.one) == 1));
		CHECK(read(2, 1) && store.stop() && reaches(store, rec::RecordingStore::State::Finished));
		traces.refresh();
		CHECK(traces.settled());
		if (shown == Shown::Newer && !asWhole)
			CHECK(traces.selectRun(1) && traces.settled());
		const int want = shown == Shown::Every || asWhole ? 2 : 1;
		await([&] { return traces.drawn(of.one) == want; }, 30000);
		const auto list = traces.valuesOf(asWhole ? 0 : 1);
		const bool says = shown == Shown::Every || std::any_of(list.begin(), list.end(), [&](const auto& value) {
			return value.toMap().value(QStringLiteral("path")) == of.one && value.toMap().value(QStringLiteral("hasSamples")).toBool();
		});
		std::printf("a late reading, %s shown: %d of %d drawn, %s\n",
		            shown == Shown::Older ? "its session" : shown == Shown::Newer ? "a newer session" : "every run", traces.drawn(of.one), want,
		            says ? "the list has it" : "THE LIST SAYS THERE IS NONE");
		good = good && says && traces.drawn(of.one) == want;
		// Read again, and nothing is counted twice.
		traces.refresh();
		good = traces.settled() && traces.drawn(of.one) == want && good;
	}
	CHECK(good);
}
// The panel's lists while the recording goes on: the row one stands on stays and is the one that is taken, whatever
// comes above it; a list scrolled with the wheel stands where it is while runs and values come, and opened again it
// shows the row that is marked.
void listsStandStill(const QString& root)
{
	const auto folder = QFileInfo(root).canonicalFilePath(), file = QStringLiteral("lists.sqlite");
	const auto recorded = [&](int hour, int numbers) {
		Writer run(folder, file, hour, numbers, QStringLiteral("Run"));
		return run.starts() && run.reads(5) && run.ends();
	};
	for (int hour = 0; hour < 14; ++hour)
		CHECK(recorded(hour, 30));
	QQmlApplicationEngine engine;
	engine.setInitialProperties({{QStringLiteral("path"), QDir(folder).filePath(file)}});
	engine.loadData(R"(
import QtQuick
import Telemetry
import Telemetry.Recording
TelemetryWindow {
    id: window
    width: 900; height: 620; visible: true
    property string path
    property TelemetryHistory past: TelemetryHistory { id: past; file: window.path }
    TelemetryHistoryPanel { objectName: "panel"; anchors.fill: parent; history: past; paths: ["load/V0001"] }
}
)", QUrl(QStringLiteral("qrc:/lists.qml")));
	CHECK(engine.rootObjects().size() == 1);
	auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
	auto* panel = window->findChild<QQuickItem*>(QStringLiteral("panel"));
	auto& look = *panel->findChild<ux::TelemetryHistoryTraces*>();
	const auto settled = [&] { return await([&] { return !look.busy() && !look.loading(); }); };
	CHECK(QTest::qWaitForWindowExposed(window) && await([&] { return look.runs().size() == 14; }) && settled());
	const auto part = [&](const char* name) { return window->findChild<QQuickItem*>(QLatin1String(name)); };
	const auto click = [&](QQuickItem* item) {
		CHECK(item);
		QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint());
		QTest::qWait(150);
	};
	const auto key = [&](int which) {
		QTest::keyClick(window, Qt::Key(which));
		QTest::qWait(60);
	};
	const auto wheel = [&](QQuickItem* list, int notches) {
		for (int i = 0; i < notches; ++i) {
			QTest::wheelEvent(window, list->mapToScene(QPointF(list->width() / 2, list->height() / 2)).toPoint(), {0, -120});
			QTest::qWait(30);
		}
		QTest::qWait(300);
	};
	// The row at the top of a list, and whether the marked one is in sight.
	const auto top = [](QQuickItem* list) {
		QQuickItem* item = nullptr;
		QMetaObject::invokeMethod(list, "itemAt", Q_RETURN_ARG(QQuickItem*, item), Q_ARG(double, 5), Q_ARG(double, list->property("contentY").toDouble() + 2));
		return item ? item->property("key").toString() : QString();
	};
	const auto inSight = [](QQuickItem* list) {
		auto* item = list->property("currentItem").value<QQuickItem*>();
		const double y = item ? item->y() - list->property("contentY").toDouble() : -1;
		return item && y > -1 && y + item->height() < list->height() + 1;
	};
	const auto marked = [](QQuickItem* list) {
		auto* item = list->property("currentItem").value<QQuickItem*>();
		return item ? item->property("key").toString() : QString();
	};
	bool good = true;
	const auto right = [&](const char* what, bool so) {
		std::printf("%s: %s\n", what, so ? "yes" : "NO");
		good = so && good;
	};

	// The runs, by the keys: three down, and a run comes.
	click(part("trendRunPicker"));
	auto* runs = part("trendRuns");
	CHECK(await([&] { return runs->isVisible() && runs->property("count").toInt() == 14; }));
	for (int i = 0; i < 3; ++i)
		key(Qt::Key_Down);
	const auto stood = marked(runs);
	CHECK(!stood.isEmpty() && recorded(20, 30));
	look.refresh();
	CHECK(await([&] { return runs->property("count").toInt() == 15; }));
	right("a run came above, the mark stays on its run", marked(runs) == stood);
	key(Qt::Key_Return);
	right("Enter takes the run that is marked", await([&] { return look.run().value(QStringLiteral("key")).toString() == stood; }) && settled());
	// By the wheel: the place stays as a run comes; closed and opened again, the marked one is in sight.
	click(part("trendRunPicker"));
	right("the run shown is marked and in sight", marked(runs) == stood && inSight(runs));
	wheel(runs, 12);
	const auto place = top(runs);
	CHECK(!inSight(runs) && recorded(21, 30));
	look.refresh();
	CHECK(await([&] { return runs->property("count").toInt() == 16; }));
	QTest::qWait(100);
	right("scrolled, the list stays where it is", top(runs) == place);
	key(Qt::Key_Escape);
	click(part("trendRunPicker"));
	right("opened again, the marked run is in sight", marked(runs) == stood && inSight(runs));
	key(Qt::Key_Escape);

	// The other runs, their list left with Back and come to again.
	click(part("trendAddValue"));
	click(part("trendFromAnotherRun"));
	auto* others = part("trendOtherRuns");
	CHECK(await([&] { return others->isVisible() && others->property("count").toInt() == 15; }));
	wheel(others, 12);
	click(part("trendOtherBack"));
	click(part("trendFromAnotherRun"));
	right("the other runs again, the marked one in sight", others->property("currentIndex").toInt() == 0 && inSight(others));
	key(Qt::Key_Escape);

	// With every run shown a value comes that none had: the values stay where the wheel left them.
	CHECK(look.selectAllRuns() && settled());
	click(part("trendAddValue"));
	auto* values = part("trendValues");
	CHECK(await([&] { return values->isVisible() && values->property("count").toInt() == 31; }));
	wheel(values, 8);
	const auto value = top(values);
	CHECK(!value.isEmpty() && value != QStringLiteral("load/V0000") && recorded(22, 32));
	look.refresh();
	CHECK(await([&] { return values->property("count").toInt() == 33; }));
	QTest::qWait(100);
	right("scrolled values stay where they are when one comes", top(values) == value);
	auto* filter = part("trendValueFilter");
	filter->setProperty("text", QStringLiteral("V003"));
	right("another filter begins at its first", await([&] { return values->property("count").toInt() == 2; }) && top(values) == QStringLiteral("load/V0030"));
	key(Qt::Key_Escape);
	CHECK(good);
}
// The table of a plot is what is drawn, where it is drawn: a value of another run laid over the one shown stands at
// its own times or at those of this run, as the axis has it, and every run on the time of day.
void savedAsDrawn(const QString& root)
{
	const auto folder = QFileInfo(root).canonicalFilePath(), file = QStringLiteral("drawn.sqlite");
	Writer older(folder, file, 0, 2, QStringLiteral("Run")), newer(folder, file, 2, 2, QStringLiteral("Run"));
	CHECK(older.starts() && older.reads(40) && older.begins() && older.reads(25) && older.ends());
	CHECK(newer.starts() && newer.reads(30) && newer.ends());
	QQuickWindow window;
	window.resize(800, 400);
	ux::TraceView view;
	view.setParentItem(window.contentItem());
	view.setSize({800, 400});
	window.show();
	CHECK(QTest::qWaitForWindowExposed(&window));
	ManyTraces traces(folder);
	view.setTraces(&traces.watchTraces());
	traces.setView(&view);
	CHECK(traces.open(file) && traces.settled() && traces.add(Writer::number).isEmpty() && traces.settled());
	const int other = int(traces.runs().size()) - 1; // the older run, or its first session
	CHECK(await([&] { return !traces.valuesOf(other).isEmpty(); }) && traces.addFromRun(other, Writer::number).isEmpty() &&
	      traces.addFromRun(other, Writer::state).isEmpty() && traces.settled());
	const auto target = QDir(folder).filePath(QStringLiteral("drawn.csv"));
	const auto same = [&](const char* what) {
		view.choosePreset(0);
		QTest::qWait(100);
		CHECK(traces.settled());
		CHECK(view.saveRecorded(QUrl::fromLocalFile(target)).isEmpty() && await([&] { return traces.watchTraces().saver()->saving() < 0; }));
		QFile table(target);
		CHECK(table.open(QIODevice::ReadOnly | QIODevice::Text));
		const auto lines = QString::fromUtf8(table.readAll()).trimmed().split(QLatin1Char('\n'));
		const auto plotted = traces.watchTraces().plotted();
		// Every reading drawn is in its column at its time, and there is no other.
		int wrong = 0, cells = 0, drawn = 0;
		const auto origin = traces.watchTraces().anchor().monotonicNs;
		for (int column = 0; column < plotted.size(); ++column) {
			QMap<QString, double> at;
			for (const auto& each : *traces.watchTraces().readings(plotted[column]))
				if (!std::isnan(each.value))
					at.insert(QString::number(double(each.ns - origin) / 1e9, 'f', 3), each.value);
			drawn += int(at.size());
			for (qsizetype i = 1; i < lines.size(); ++i) {
				const auto row = lines[i].split(QLatin1Char(','));
				const auto cell = row.value(column + 2);
				if (cell.isEmpty())
					continue;
				++cells;
				const auto found = at.constFind(row.value(1));
				const auto name = traces.watchTraces().stateText(plotted[column], found == at.cend() ? -1.0 : *found);
				wrong += found == at.cend() || (name.isEmpty() ? cell.toDouble() != *found : cell != name);
			}
		}
		std::printf("%s: %d readings drawn, %d in the table, %d not where they are drawn; %s\n", what, drawn, cells, wrong, qPrintable(lines.first().mid(1)));
		CHECK(wrong == 0 && cells == drawn && drawn > 60 && lines.first().count(QLatin1Char(',')) == plotted.size() + 1);
	};
	// What can be saved, in this order and no other, each with the values and the rows it will have, and saved so.
	const auto offers = [&](const char* what, const QStringList& wanted) {
		traces.countSavings();
		const auto counted = [&] {
			const auto all = traces.savings();
			return std::all_of(all.begin(), all.end(), [](const QVariant& each) { return each.toMap().value(QStringLiteral("rows")).toDouble() >= 0; });
		};
		CHECK(await(counted));
		QStringList names;
		const auto all = traces.savings();
		for (const auto& each : all) {
			const auto entry = each.toMap();
			const auto name = entry.value(QStringLiteral("what")).toString();
			names << name;
			CHECK(traces.saveReadings(name, QUrl::fromLocalFile(target)).isEmpty() && await([&] { return traces.watchTraces().saver()->saving() < 0; }));
			QFile table(target);
			CHECK(table.open(QIODevice::ReadOnly | QIODevice::Text));
			const auto lines = QString::fromUtf8(table.readAll()).trimmed().split(QLatin1Char('\n'));
			const auto rows = entry.value(QStringLiteral("rows")).toInt(), columns = entry.value(QStringLiteral("values")).toInt();
			const bool about = entry.value(QStringLiteral("about")).toBool();
			const auto time = [](const QString& line) { return QDateTime::fromString(line.section(QLatin1Char(','), 0, 0), QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz")).toMSecsSinceEpoch(); };
			const auto from = entry.value(QStringLiteral("fromUtcMs")).toDouble(), to = entry.value(QStringLiteral("toUtcMs")).toDouble();
			std::printf("%s, %s: %d values, %s%d rows, and %d are written\n", what, qPrintable(name), columns, about ? "about " : "", rows, int(lines.size()) - 1);
			CHECK((about ? rows <= lines.size() - 1 && rows > 0 : rows == lines.size() - 1) && lines.first().count(QLatin1Char(',')) == columns + 1);
			// From its first reading, a tenth of a second after its run began, to its last.
			CHECK(std::abs(double(time(lines.value(1))) - from) <= 101 && std::abs(double(time(lines.last())) - to) <= 101);
		}
		CHECK(names == wanted);
	};
	view.choosePreset(0);
	const QString inView = QStringLiteral("view"), run = QStringLiteral("run"), every = QStringLiteral("all");
	offers("all of a run in view, another's beside it", {inView, run, every});
	view.setShowAll(false);
	view.setSpanSeconds(1.5);
	QTest::qWait(100);
	CHECK(traces.settled());
	offers("a part of it", {inView, run, every});
	view.setFromStart(true);
	same("another run's beside this one's, from the start of each");
	view.setFromStart(false);
	same("the same on the time of day");
	CHECK(traces.selectAllRuns() && traces.settled() && traces.add(Writer::state).isEmpty());
	view.setFromStart(false);
	same("every run");
	offers("every run, each of its values that was read drawn", {run});
	// One of two sessions where they are listed apart: its own times, not those of the run.
	if (!asWhole) {
		CHECK(traces.selectRun(1) && traces.settled());
		view.choosePreset(0);
		QTest::qWait(100);
		offers("the second session of a run", {run});
	}
	CHECK(traces.fileBytes() > 4096);
}
// What goes into a file goes there in the background: of a long run the plot says how far it is and has a way out,
// which leaves nothing; a history writes it for a program that asks, whole, of some values or between two times,
// one at a time, and says how it ended. What goes away meanwhile leaves nothing either.
void savedMeanwhile(const QString& root)
{
	CHECK(SlowDriver::plugin() != nullptr);
	QSqlDatabase::registerSqlDriver(QStringLiteral("QSQLITE"), new QSqlDriverCreator<SlowDriver>);
	const auto folder = QFileInfo(root).canonicalFilePath(), file = QStringLiteral("saved.sqlite");
	Writer older(folder, file, 0, 3, QStringLiteral("Run")), run(folder, file, 24, 3, QStringLiteral("Run"));
	CHECK(older.starts() && older.reads(300) && older.ends() && run.starts());
	for (int i = 0; i < 60; ++i)
		CHECK(run.reads(500));
	CHECK(run.ends());
	QQmlApplicationEngine engine;
	engine.setInitialProperties({{QStringLiteral("path"), QDir(folder).filePath(file)}});
	engine.loadData(R"(
import QtQuick
import Telemetry
import Telemetry.Recording
TelemetryWindow {
    id: window
    width: 900; height: 420; visible: true
    property string path
    property string ended: ""
    property TelemetryHistory past: TelemetryHistory {
        id: past
        file: window.path
        onFinished: (file, problem) => window.ended = file.split("/").pop() + ": " + problem
    }
    TelemetryHistoryPlot { objectName: "history"; anchors.fill: parent; history: past; paths: ["load/V0001", "load/Mode"] }
}
)", QUrl(QStringLiteral("qrc:/saved.qml")));
	CHECK(engine.rootObjects().size() == 1);
	auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
	auto* plot = window->findChild<QQuickItem*>(QStringLiteral("telemetryHistoryPlot"));
	auto& look = *window->findChild<QObject*>(QStringLiteral("history"))->findChild<ux::TelemetryHistoryTraces*>();
	CHECK(QTest::qWaitForWindowExposed(window) && await([&] { return !look.busy() && !look.loading() && look.watchTraces().count(Writer::number) > 0; }));
	const auto evaluated = [&](const QString& text) {
		QQmlExpression expression(qmlContext(window), window, text);
		const auto value = expression.evaluate();
		if (expression.hasError())
			std::printf("  %s\n", qPrintable(expression.error().toString()));
		CHECK(!expression.hasError());
		return value;
	};
	const auto notice = [&] { return plot->property("notice").toString(); };
	const auto at = [&](const char* name) { return QDir(folder).filePath(QLatin1String(name)); };
	const auto rowsOf = [&](const char* name) {
		QFile table(at(name));
		return table.open(QIODevice::ReadOnly) ? int(table.readAll().count('\n')) - 1 : -1;
	};
	const auto files = [&] { return QDir(folder).entryList({QStringLiteral("*.csv*")}, QDir::Files); };
	const auto part = [&](const char* name) { return plot->findChild<QQuickItem*>(QLatin1String(name)); };
	const auto plotSaves = [&](const char* name) {
		QVariant begun;
		return QMetaObject::invokeMethod(plot, "saveValuesTo", Q_RETURN_ARG(QVariant, begun), Q_ARG(QVariant, QUrl::fromLocalFile(at(name)))) && begun.toBool();
	};

	// From a slow disk: said how far it is, and given up. The window goes on.
	SlowDriver::waitMs = 400;
	CHECK(plotSaves("given-up.csv") && notice().isEmpty());
	const bool shown = await([&] {
		return part("plotSaving")->isVisible() && part("plotSavingText")->property("text").toString().startsWith(QStringLiteral("Saving given-up.csv\u2026 "));
	});
	const bool went = await([&] { return look.watchTraces().saver()->saving() > 0; });
	const auto said = part("plotSavingText")->property("text").toString();
	auto* cancel = part("plotSavingCancel");
	QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, cancel->mapToScene(QPointF(cancel->width() / 2, cancel->height() / 2)).toPoint());
	CHECK(await([&] { return !part("plotSaving")->isVisible() && !notice().isEmpty(); }));
	SlowDriver::waitMs = 0;
	std::printf("a long table from a slow disk: \"%s\", then \"%s\", %d files\n", qPrintable(said), qPrintable(notice()), int(files().size()));
	CHECK(shown && went && notice() == QStringLiteral("Cancelled, nothing saved.") && files().isEmpty());

	// Asked for by the program: the newest run whole, every value.
	const auto save = [&](const QString& arguments) {
		window->setProperty("ended", QString());
		const bool good = evaluated(QStringLiteral("past.saveValues(") + arguments + QLatin1Char(')')).toBool();
		CHECK(await([&] { return !window->property("ended").toString().isEmpty(); }, 60000));
		const auto ended = window->property("ended").toString();
		std::printf("  saveValues(\"%s): %s, \"%s\"\n", qPrintable(arguments.section(QLatin1Char('/'), -1)), good ? "begun" : "refused", qPrintable(ended));
		return std::pair(good, ended);
	};
	const auto named = [&](const char* name) { return QLatin1Char('"') + at(name) + QLatin1Char('"'); };
	CHECK(save(named("whole.csv")) == std::pair(true, QStringLiteral("whole.csv: ")) && rowsOf("whole.csv") == 30000);
	CHECK(evaluated(QStringLiteral("past.saving")).toDouble() == -1);
	{
		QFile table(at("whole.csv"));
		CHECK(table.open(QIODevice::ReadOnly) &&
		      QString::fromUtf8(table.readLine()).trimmed() == QStringLiteral("Time of day,Seconds from start,load/Mode,load/V0000,load/V0001,load/V0002"));
	}
	// Of one value between two times, a Date and a number: whichever run it is of.
	const auto from = older.context.startedUtcMs + 10'000, to = older.context.startedUtcMs + 20'000;
	CHECK(save(named("part.csv") + QStringLiteral(", [\"load/V0001\"], new Date(%1), %2").arg(from).arg(to)).first);
	const int between = rowsOf("part.csv");
	CHECK(save(named("since.csv") + QStringLiteral(", [], new Date(%1)").arg(from)).first);
	const int since = rowsOf("since.csv");
	std::printf("  %d rows between two times, %d since the first of them\n", between, since);
	CHECK(between == 101 && since == 201 + 30000); // a reading at each of the times, and both are in it
	// What cannot be is refused in words, and there is an end to hear all the same.
	CHECK(!save(QStringLiteral("\"part.csv\"")).first && !save(named("x.csv") + QStringLiteral(", [], %1, %2").arg(to).arg(from)).first);
	CHECK(save(named("nothing.csv") + QStringLiteral(", [\"load/None\"]")).second == QStringLiteral("nothing.csv: load/None is not in this run"));
	CHECK(save(named("nothing.csv") + QStringLiteral(", [\"load/V0001\", \"load/V001\"]")).second == QStringLiteral("nothing.csv: load/V001 is not in this run"));
	CHECK(save(named("nothing.csv") + QStringLiteral(", [], 1000, 2000")).second == QStringLiteral("nothing.csv: there are no readings in it"));
	// The recording is no place for its own table, by a program or by the plot's menu.
	{
		const auto refused = QStringLiteral(": it is a recording or another database, and a table does not take its place; give the table another name");
		CHECK(save(named("saved.sqlite")).second == file + refused);
		plot->setProperty("notice", QString());
		CHECK(plotSaves("saved.sqlite") && await([&] { return notice() == file + QStringLiteral(" was not saved") + refused + QLatin1Char('.'); }));
		std::printf("  the plot says: \"%s\"\n", qPrintable(notice()));
	}
	CHECK(save(named("whole.csv")) == std::pair(true, QStringLiteral("whole.csv: ")) && rowsOf("whole.csv") == 30000);
	CHECK(files().size() == 3);
	// Two at a time: the first one goes on, and gives way when told to.
	SlowDriver::waitMs = 400;
	CHECK(evaluated(QStringLiteral("past.saveValues(%1)").arg(named("first.csv"))).toBool());
	CHECK(save(named("second.csv")) == std::pair(false, QStringLiteral("second.csv: first.csv is still being saved.")));
	CHECK(evaluated(QStringLiteral("past.saving")).toDouble() >= 0);
	window->setProperty("ended", QString());
	evaluated(QStringLiteral("past.cancelSaving()"));
	CHECK(await([&] { return window->property("ended").toString() == QStringLiteral("first.csv: Cancelled, nothing saved"); }));
	// Another file named, and all of it gone, while two are written.
	CHECK(evaluated(QStringLiteral("past.saveValues(%1)").arg(named("going.csv"))).toBool() && plotSaves("going-too.csv"));
	window->setProperty("path", QString());
	QTest::qWait(150);
	delete window;
	SlowDriver::waitMs = 0;
	QTest::qWait(300);
	std::printf("gone while two were written: %s\n", qPrintable(files().join(QStringLiteral(", "))));
	CHECK(files().size() == 3);
}
// With every run shown a state is called by its name, as one run's is: by the newest run's when two
// runs name it differently, one that came while they are shown included.
void namesOfEvery(const QString& root)
{
	const auto folder = QFileInfo(root).canonicalFilePath(), file = QStringLiteral("names.sqlite");
	Writer oldest(folder, file, 0, 2, QStringLiteral("Run")), older(folder, file, 1, 2, QStringLiteral("On")),
	    newest(folder, file, 2, 2, QStringLiteral("Busy"));
	CHECK(oldest.starts() && oldest.reads(20) && oldest.ends() && older.starts() && older.reads(20) && older.ends());
	ManyTraces traces(folder);
	bool good = true;
	const auto called = [&](const char* what, const QString& name) {
		const bool settled = traces.settled();
		const auto said = traces.watchTraces().stateText(Writer::state, 1.0);
		std::printf("%s: the state is called %s, %s\n", what, qPrintable(said), said == name ? "as it is" : "NOT ITS NAME");
		good = good && settled && said == name;
	};
	CHECK(traces.open(file) && traces.settled() && traces.add(Writer::state).isEmpty());
	called("the newer run", QStringLiteral("On"));
	CHECK(traces.selectRun(1));
	called("the older run", QStringLiteral("Run"));
	CHECK(traces.selectAllRuns());
	called("every run", QStringLiteral("On"));
	CHECK(newest.starts() && newest.reads(20) && newest.ends());
	traces.refresh();
	called("every run and a new one", QStringLiteral("Busy"));
	traces.refresh();
	called("the file's runs read again", QStringLiteral("Busy"));
	CHECK(traces.selectRun(2));
	called("the oldest run", QStringLiteral("Run"));
	CHECK(good);
}
// Forty hours of a reading a second, and the last five of them in view: past what is read one by one, and
// fewer points than pixels. It is a line from edge to edge and not a row of dots, but for the twenty
// minutes nothing was read. The connection went a few times in those hours, and what is read one by one is
// the same as without: four and a half hours of it. And a week, a year: the run says its days, a time on the graph and
// in Measure whose it is, and no label of the axis stands on another.
void days(const QString& root)
{
	const auto folder = QFileInfo(root).canonicalFilePath(), file = QStringLiteral("days.sqlite");
	// Twelve hours, and no more: under the sanitizers a slow computer writes some 900 readings a second.
	constexpr qint64 second = 1'000'000'000, readings = 43200, holeFrom = readings - 10000, holeThrough = holeFrom + 1200;
	// Two such runs: the connection stayed in the first, and went every hour of those five in the second.
	Writer steady(folder, file, 0, 1, QStringLiteral("Run")), loose(folder, file, 100, 1, QStringLiteral("Run"));
	for (auto* run : {&steady, &loose}) {
		CHECK(run->starts());
		bool queued = true;
		for (qint64 at = 1; queued && at <= readings; ++at) {
			if (at > holeFrom && at < holeThrough)
				continue;
			if (run == &loose && at > readings - 18000 && at % 3600 == 0)
				queued = run->begins();
			rec::RecordedFrame frame;
			frame.sequence = ++run->sequence;
			frame.session = run->session.key;
			frame.startedNs = frame.completedNs = 1000 + at * second;
			frame.utcMs = run->context.startedUtcMs + at * 1000;
			frame.count = 1;
			const float value = 20.0F + 5.0F * std::sin(float(at) / 3000.0F);
			frame.rows[0].field = quint64(run->session.fields.first().id);
			frame.rows[0].width = 4;
			std::memcpy(frame.rows[0].raw.data(), &value, 4);
			// No more than the queue has room for: past it the recording would end.
			queued = queued && run->store.submit(frame) == rec::RecordingStore::Submission::Queued && (at % 8000 || written(run->store));
		}
		CHECK(queued && run->ends());
	}
	QQmlApplicationEngine engine;
	engine.setInitialProperties({{QStringLiteral("path"), QDir(folder).filePath(file)}});
	engine.loadData(R"(
import QtQuick
import Telemetry
import Telemetry.Recording
TelemetryWindow {
    id: window
    width: 2000; height: 480; visible: true
    property string path
    property TelemetryHistory past: TelemetryHistory { id: past; file: window.path }
    TelemetryHistoryPlot { objectName: "history"; anchors.fill: parent; history: past; paths: ["load/V0000"] }
}
)", QUrl(QStringLiteral("qrc:/days.qml")));
	CHECK(engine.rootObjects().size() == 1);
	auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
	auto& look = *window->findChild<QObject*>(QStringLiteral("history"))->findChild<ux::TelemetryHistoryTraces*>();
	auto* view = window->findChild<QObject*>(QStringLiteral("telemetryHistoryPlot"))->property("view").value<QQuickItem*>();
	const auto path = QStringLiteral("load/V0000");
	CHECK(view && QTest::qWaitForWindowExposed(window) && await([&] { return !look.busy() && !look.loading() && look.watchTraces().count(path) > 0; }));
	// So many hours up to the end; whether every reading of them is here.
	const auto shows = [&](double hours) {
		CHECK(view->setProperty("showAll", false) && view->setProperty("spanSeconds", hours * 3600));
		QTest::qWait(500);
		CHECK(await([&] { return !look.busy(); }));
		QTest::qWait(300);
		return !look.watchTraces().recordedBetween(path, 1000 + (readings - qint64(hours * 3600)) * second, 1000 + readings * second);
	};
	const auto lined = [&](int run, const char* what) {
		CHECK(look.selectRun(run) && await([&] { return !look.busy() && !look.loading() && look.watchTraces().count(path) > 0; }) && !shows(5));
		const auto picture = window->grabWindow();
		if (const auto shots = qEnvironmentVariable("TELEMETRY_SHOTS"); !shots.isEmpty())
			picture.save(shots + QStringLiteral("/qml-days-%1.png").arg(run));
		const auto area = view->mapRectToScene(view->property("plotArea").toRectF());
		const auto color = view->property("colors").toList().value(look.watchTraces().colorIndex(path)).value<QColor>();
		// The columns of the plot with the curve in them, those of the hole apart.
		const double holeLeft = area.right() - double(readings - holeFrom) / 18000 * area.width(),
		             holeRight = area.right() - double(readings - holeThrough) / 18000 * area.width();
		int columns = 0, drawn = 0, inHole = 0;
		for (int x = int(area.left()) + 2; x < int(area.right()) - 2; ++x) {
			bool here = false;
			for (int y = int(area.top()); y < int(area.bottom()) && !here; ++y) {
				const QColor at = picture.pixelColor(x, y);
				here = std::abs(at.red() - color.red()) + std::abs(at.green() - color.green()) + std::abs(at.blue() - color.blue()) < 240;
			}
			if (x > holeLeft - 6 && x < holeRight + 6) {
				inHole += here && x > holeLeft + 6 && x < holeRight - 6;
				continue;
			}
			++columns;
			drawn += here;
		}
		std::printf("five hours of twelve, a reading a second, %s: the line is in %d of %d columns, %d in the time nothing was read; %d points, %s\n", what,
		            drawn, columns, inHole, view->property("drawnPoints").toInt(), view->property("rawCurves").toInt() ? "drawn one by one" : "a column at a time");
		return drawn >= columns - 2 && inHole == 0;
	};
	const bool one = lined(1, "the connection steady") && view->property("rawCurves").toInt() == 1;
	const bool columns = lined(0, "the connection lost each hour") && view->property("rawCurves").toInt() == 0;
	CHECK(one && columns);
	{
		// A step of the keys' cursor is one that is seen, four pixels, where there is a reading in each; at the end it is the last
		// reading there is. The end on the reference is no span, and what to do is said.
		auto& graph = *qobject_cast<ux::TraceView*>(view);
		CHECK(look.selectRun(1) && await([&] { return !look.busy() && !look.loading(); }) && !shows(5));
		QString failed;
		const auto heard = QObject::connect(&graph, &ux::TraceView::findFailed, &graph, [&](const QString& words) { failed = words; });
		graph.setCursorAt(graph.plotArea().center().x());
		QTest::qWait(100);
		graph.pinReference();
		graph.pinEnd();
		CHECK(!graph.endShown() && failed.startsWith(QStringLiteral("The end stands on the reference.")));
		const auto from = graph.cursorX();
		int steps = 0;
		for (; steps < 10; ++steps)
			graph.stepCursor(1);
		QTest::qWait(100);
		const auto far = graph.cursorX() - from;
		graph.pinEnd();
		std::printf("ten steps of the cursor are %.1f pixels, and the end is %s\n", far, graph.endShown() ? "put" : "NOT PUT");
		CHECK(far >= 38 && far <= 90 && graph.endShown());
		for (; steps < 2000 && graph.cursorUtcMs() < graph.rightUtcMs() - 1; ++steps)
			graph.stepCursor(1);
		CHECK(std::abs(graph.cursorUtcMs() - graph.rightUtcMs()) < 1.5);
		graph.clearEnd();
		graph.clearReference();
		graph.hideCursor();
		QObject::disconnect(heard);
		// The hole of twenty minutes says so at any width when it is pointed at, and its words give way in the band.
		CHECK(look.selectRun(0) && await([&] { return !look.busy() && !look.loading(); }) && !shows(5));
		graph.setGapLineColor(QColor(0x64, 0x7f, 0x9e));
		QTest::qWait(150);
		QStringList words;
		for (double x = graph.plotArea().left(); x < graph.plotArea().right(); x += 1)
			if (const auto said = graph.gapWordsAt(x); !said.isEmpty() && !words.contains(said))
				words << said;
		std::printf("the holes when pointed at: %s\n", qPrintable(words.join(QStringLiteral(" | "))));
		CHECK(words.size() >= 4 && std::all_of(words.begin(), words.end(), [](const auto& each) { return each.startsWith(QStringLiteral("Not recorded ")); }));
		if (const auto shots = qEnvironmentVariable("TELEMETRY_SHOTS"); !shots.isEmpty())
			window->grabWindow().save(shots + QStringLiteral("/qml-holes.png"));
		graph.setGapLineColor(Qt::transparent);
	}
	const bool every = shows(4.5);
	std::printf("four and a half hours of it, in %d sessions: %s\n", int(look.run().value(QStringLiteral("sessions")).toInt()), every ? "every reading" : "NOT EVERY READING");
	CHECK(every);

	// Two readings so many days apart.
	auto* plot = window->findChild<QObject*>(QStringLiteral("telemetryHistoryPlot"));
	const auto apart = [&](int days) {
		const auto name = QStringLiteral("apart-%1.sqlite").arg(days);
		Writer two(folder, name, 0, 1, QStringLiteral("Run"));
		bool good = two.starts();
		for (const qint64 at : {qint64(1), days * 86400LL}) {
			rec::RecordedFrame frame;
			frame.sequence = ++two.sequence;
			frame.session = 1;
			frame.startedNs = frame.completedNs = 1000 + at * second;
			frame.utcMs = two.context.startedUtcMs + at * 1000;
			frame.count = 1;
			frame.rows[0].field = quint64(two.session.fields.first().id);
			frame.rows[0].width = 4;
			good = good && two.store.submit(frame) == rec::RecordingStore::Submission::Queued;
		}
		CHECK(good && two.ends());
		window->setProperty("path", QDir(folder).filePath(name));
		CHECK(await([&] { return look.databasePath().endsWith(name) && !look.busy() && !look.loading() && look.watchTraces().count(path) > 0; }));
		QTest::qWait(200);
		return look.runs().value(0).toMap().value(QStringLiteral("title")).toString();
	};
	// None of the labels under the graph stands on another.
	const auto apartLabels = [&] {
		QTest::qWait(150);
		const auto rects = view->property("timeLabelRects").toList();
		bool clear = rects.size() >= 2;
		for (qsizetype i = 1; i < rects.size(); ++i)
			clear = clear && rects[i].toRectF().left() >= rects[i - 1].toRectF().right();
		return clear;
	};
	const auto start = QDateTime::fromMSecsSinceEpoch(steady.context.startedUtcMs);
	const auto day = [&](int after) { return QLocale().toString(start.addDays(after).date(), QStringLiteral("d MMM")); };
	bool good = true;
	const auto says = [&](const char* what, bool right, const QString& said) {
		std::printf("%s: %s%s\n", what, qPrintable(said), right ? "" : ", NOT RIGHT");
		good = right && good;
	};
	const auto title = apart(7);
	says("a run of a week", title == QStringLiteral("%1 %2 to %3 %4, 7 days").arg(day(0) + start.toString(QStringLiteral(" yyyy")), start.toString(QStringLiteral("HH:mm")),
	                                    day(7) + start.toString(QStringLiteral(" yyyy")), start.toString(QStringLiteral("HH:mm"))), title);
	for (const bool fromStart : {true, false})
		for (const int width : {1000, 340}) {
			window->setWidth(width);
			CHECK(view->setProperty("fromStart", fromStart));
			const bool clear = apartLabels();
			const auto labels = view->property("timeLabels").toStringList();
			says(qPrintable(QStringLiteral("  its axis, %1 px, %2").arg(width).arg(fromStart ? QStringLiteral("from the start") : QStringLiteral("the time of day"))),
			    clear && (fromStart || std::all_of(labels.begin(), labels.end(), [&](const auto& label) {
				    for (int after = 1; after <= 7; ++after)
					    if (label == day(after))
						    return true;
				    return false;
			    })), labels.join(QStringLiteral(" | ")));
		}
	window->setWidth(1000);
	QTest::qWait(100);
	CHECK(QMetaObject::invokeMethod(view, "setCursorAt", Q_ARG(qreal, view->width() - 10)));
	plot->setProperty("measuring", true);
	QTest::qWait(200);
	const auto words = [&](const char* name) {
		auto* item = window->findChild<QObject*>(QLatin1String(name));
		return item ? item->property("text").toString() : QString();
	};
	says("  the cursor at its end", words("plotCursorText").startsWith(day(7) + u' ') || words("plotCursorText").startsWith(day(6) + u' '), words("plotCursorText"));
	says("  Measure", words("plotMeasureRange").contains(day(0) + u' ') && words("plotMeasureRange").contains(day(7) + u' ') &&
	                     words("plotMeasureRange").contains(QStringLiteral(" 167:59:59.000 ")), words("plotMeasureRange"));
	if (const auto shots = qEnvironmentVariable("TELEMETRY_SHOTS"); !shots.isEmpty())
		window->grabWindow().save(shots + QStringLiteral("/qml-week.png"));
	plot->setProperty("measuring", false);
	{
		auto& graph = *qobject_cast<ux::TraceView*>(view);
		const auto frame = [&] {
			graph.update();
			QTest::qWait(120);
		};
		// Three hours of the fourth day: the first label says whose they are, and the day goes from midnight to midnight.
		const auto midnight = [&](int after) { return double(start.date().addDays(after).startOfDay().toMSecsSinceEpoch()); };
		graph.setDated(true);
		graph.showBetween(midnight(4) + 9 * 3'600'000.0, midnight(4) + 12 * 3'600'000.0);
		frame();
		auto days = graph.dayLabels();
		const auto first = graph.timeLabels().value(0);
		says("  three hours of a day", days.size() == 1 && first.endsWith(QLatin1Char('\n') + day(4)) && days[0].toMap().value(QStringLiteral("utcMs")).toDouble() == midnight(4) &&
		                                     days[0].toMap().value(QStringLiteral("untilUtcMs")).toDouble() == midnight(5) &&
		                                     graph.timeLabelRects().value(0).toRectF().contains(days[0].toMap().value(QStringLiteral("rect")).toRectF()),
		     QString(first).replace(QLatin1Char('\n'), QLatin1Char(' ')));
		graph.showBetween(midnight(4), midnight(5));
		frame();
		says("  the whole of it", std::abs(graph.rightUtcMs() - midnight(5)) < 2 && std::abs(graph.spanSeconds() * 1000 - (midnight(5) - midnight(4))) < 2,
		     QDateTime::fromMSecsSinceEpoch(qint64(graph.rightUtcMs())).toString(QStringLiteral("d MMM HH:mm")));
		graph.choosePreset(0);
		graph.setDated(false);
	}
	for (const int days : {20, 60, 400}) {
		const auto said = apart(days);
		const bool clear = apartLabels();
		says(qPrintable(QStringLiteral("a run of %1 days").arg(days)), clear && said.endsWith(QStringLiteral(" %1 days").arg(days)),
		    said + QStringLiteral(": ") + view->property("timeLabels").toStringList().join(QStringLiteral(" | ")));
	}
	CHECK(good);
}
// A long run with a loose cable at its end: one session of 40,000 readings and sixty of ten. The long
// one is drawn as finely as it would be alone, and of the short ones nothing is missing.
void uneven(const QString& root)
{
	const auto folder = QFileInfo(root).canonicalFilePath(), file = QStringLiteral("uneven.sqlite");
	constexpr int readings = 40000, breaks = 60, after = 10;
	Writer run(folder, file, 0, 2, QStringLiteral("Run"));
	CHECK(run.starts());
	for (int i = 0; i < readings / 500; ++i)
		CHECK(run.reads(500));
	const auto longs = run.lastNs();
	for (int i = 0; i < breaks; ++i)
		CHECK(run.begins() && run.reads(after));
	CHECK(run.ends());
	ManyTraces traces(folder);
	QElapsedTimer clock;
	clock.start();
	CHECK(traces.open(file) && traces.settled() && traces.runs().size() == 1 && traces.add(Writer::number).isEmpty() && traces.settled());
	const auto took = clock.elapsed();
	const auto* kept = traces.watchTraces().readings(Writer::number);
	const auto fine = std::count_if(kept->begin(), kept->end(), [&](const auto& each) { return !std::isnan(each.value) && each.ns <= longs; });
	const auto rest = traces.drawn(Writer::number) - fine;
	std::printf("a run of %d sessions read in %lld ms: %lld points of %d readings, and %lld of the last %d, %d pauses\n", breaks + 1, took,
	            qint64(fine), readings, qint64(rest), breaks * after, int(traces.watchTraces().pauses().size()));
	CHECK(fine >= ux::RecordedTraces::overviewBuckets && rest == breaks * after);
	CHECK(traces.watchTraces().pauses().size() == breaks);
}
// Other values were chosen while it recorded: it went on, and that is no break of the run. The line of a value
// that was kept goes on, there is no band and none in the list. Where nothing was recorded for longer than two readings
// there is, with its reason; and where the connection was lost too, that is the reason, though the values are others.
void otherValues(const QString& root)
{
	const auto folder = QFileInfo(root).canonicalFilePath(), file = QStringLiteral("others.sqlite");
	Writer run(folder, file, 0, 3, QStringLiteral("Run"));
	run.context.sourceConfidence = QStringLiteral("device");
	CHECK(run.starts() && run.reads(30));
	const auto of = [&run](const char* why, const char* connection) {
		run.session.reason = QLatin1String(why);
		run.session.nativeSession = QLatin1String(connection);
		return run.begins();
	};
	const auto first = run.session.fields.takeFirst().path;
	CHECK(of("watchlist", "1") && run.reads(20) && of("values", "1") && run.reads(10));
	run.sequence += 40; // four seconds of nothing, with ten readings a second
	CHECK(of("watchlist", "1") && run.reads(10));
	CHECK(of("connection", "2") && of("watchlist", "2") && run.reads(10) && run.ends());
	Writer later(folder, file, 1, 3, QStringLiteral("Run"));
	later.context.sourceConfidence = QStringLiteral("device");
	CHECK(later.starts() && later.reads(5) && later.ends());

	ManyTraces traces(folder);
	const auto said = [](const QVariantList& breaks) {
		QStringList out;
		for (const auto& each : breaks)
			out << each.toMap().value(QStringLiteral("why")).toString();
		return out.join(QStringLiteral(", "));
	};
	const auto bands = [&traces] {
		QStringList out;
		for (const auto& each : traces.watchTraces().pauses())
			out << each.why;
		return out.join(QStringLiteral(", "));
	};
	const auto why = QStringLiteral("other values were chosen, no connection");
	CHECK(traces.open(file) && traces.settled() && traces.runs().size() == 2 && traces.selectRun(1));
	CHECK(traces.settled() && traces.add(Writer::number).isEmpty() && traces.settled());
	const auto entry = traces.runs()[1].toMap();
	std::printf("breaks: %s; bands: %s; the line of %d readings is broken %d times; \"%s\"\n", qPrintable(said(entry.value(QStringLiteral("breaks")).toList())),
	            qPrintable(bands()), traces.drawn(Writer::number), traces.broken(Writer::number), qPrintable(entry.value(QStringLiteral("detail")).toString()));
	CHECK(said(entry.value(QStringLiteral("breaks")).toList()) == why && bands() == why && entry.value(QStringLiteral("wrongs")).toInt() == 0);
	CHECK(traces.drawn(Writer::number) == 80 && traces.broken(Writer::number) == 2);
	CHECK(entry.value(QStringLiteral("detail")).toString().startsWith(QStringLiteral("2 breaks, ")));
	// Of every run on one axis the same, and the hour between the two.
	CHECK(traces.selectAllRuns() && traces.settled() && traces.drawn(Writer::number) == 85);
	std::printf("every run: bands: %s; broken %d times\n", qPrintable(bands()), traces.broken(Writer::number));
	CHECK(bands() == why + QStringLiteral(", ") && traces.broken(Writer::number) == 4);
	// From the run beside it every value it ever recorded can be laid over, one that only its first session had too.
	CHECK(traces.selectRun(0) && traces.settled());
	const auto offered = traces.valuesOf(1);
	QStringList paths;
	for (const auto& each : offered)
		paths << each.toMap().value(QStringLiteral("path")).toString();
	paths.sort();
	std::printf("offered of the other run: %s\n", qPrintable(paths.join(QStringLiteral(", "))));
	CHECK(paths.size() == 4 && paths.contains(first) && paths.removeDuplicates() == 0);
	CHECK(traces.addFromRun(1, first).isEmpty() && traces.addFromRun(1, Writer::number).isEmpty() && traces.settled());
	CHECK(traces.property("wholeRuns").toBool());
}
// A device stops answering, or a sleep costs the connection: the request that was out comes back without a value, half a minute or
// an hour after the last one, and then the connection is given up. The break and its band have all of that time, in a recording
// that was made before this was known too; and a session in which no value came at all lies in the break, however long it was.
void unanswered(const QString& root)
{
	const auto folder = QFileInfo(root).canonicalFilePath(), file = QStringLiteral("unanswered.sqlite");
	Writer run(folder, file, 0, 2, QStringLiteral("Run"));
	run.context.sourceConfidence = QStringLiteral("device");
	run.session.reason = QStringLiteral("connection");
	struct Hole {
		qint64 fromNs, toNs;
	};
	std::vector<Hole> holes;
	const auto again = [&](int connection) {
		run.session.nativeSession = QString::number(connection);
		return run.begins();
	};
	CHECK(run.starts() && run.reads(30));
	holes.push_back({run.lastNs(), 0});
	run.sequence += 319;
	CHECK(run.fails() && again(2));
	run.sequence += 18;
	CHECK(run.reads(1));
	holes.back().toNs = run.lastNs();
	CHECK(run.reads(19));
	holes.push_back({run.lastNs(), 0});
	run.sequence += 36000;
	CHECK(run.fails() && again(3) && run.fails() && again(4) && run.fails() && run.reads(1));
	holes.back().toNs = run.lastNs();
	CHECK(run.reads(9));
	// A device that answers with an error, ten times a second for twenty minutes: to its end, and a whole session of it.
	holes.push_back({run.lastNs(), 0});
	CHECK(run.fails(12000) && again(5) && run.reads(1));
	holes.back().toNs = run.lastNs();
	CHECK(run.reads(9) && again(6));
	holes.push_back({run.sequence * 100'000'000 + 1000, 0});
	CHECK(run.fails(12000) && again(7) && run.reads(1));
	holes.back().toNs = run.lastNs();
	CHECK(run.reads(9) && run.ends());

	ManyTraces traces(folder);
	CHECK(traces.open(file) && traces.settled() && traces.runs().size() == 1 && traces.add(Writer::number).isEmpty() && traces.settled());
	const auto entry = traces.run();
	const auto breaks = entry.value(QStringLiteral("breaks")).toList();
	const auto& bands = traces.watchTraces().pauses();
	std::printf("the list: \"%s\"\n", qPrintable(entry.value(QStringLiteral("detail")).toString()));
	bool right = breaks.size() == 4 && bands.size() == 4;
	for (std::size_t i = 0; i < holes.size(); ++i) {
		const double wanted = double(holes[i].toNs - holes[i].fromNs) / 1e9;
		const auto one = breaks.value(qsizetype(i)).toMap();
		const double listed = (one.value(QStringLiteral("toUtcMs")).toDouble() - one.value(QStringLiteral("fromUtcMs")).toDouble()) / 1000;
		const double band = i < bands.size() ? double(bands[i].toNs - bands[i].fromNs) / 1e9 : 0;
		std::printf("  nothing for %.1f s: %.1f s in the list, \"%s\", and a band of %.1f s\n", wanted, listed, qPrintable(one.value(QStringLiteral("why")).toString()), band);
		right = right && std::abs(listed - wanted) < 0.01 && std::abs(band - wanted) < 0.01 && one.value(QStringLiteral("why")) == QStringLiteral("no connection") && !one.value(QStringLiteral("wrong")).toBool();
	}
	CHECK(right && entry.value(QStringLiteral("detail")).toString() == QStringLiteral("4 breaks, 1 h 41 min in all: no connection"));
	// Of so many requests the reader gives the lowest and the highest of each stretch.
	CHECK(traces.drawn(Writer::number) >= 60);
	// Of every run on one axis the same.
	CHECK(traces.selectAllRuns() && traces.settled() && traces.watchTraces().pauses().size() == 4 &&
	      std::abs(double(traces.watchTraces().pauses()[0].toNs - traces.watchTraces().pauses()[0].fromNs) - double(holes[0].toNs - holes[0].fromNs)) < 1e7);
}
// A value is read once a minute, and others are chosen five seconds after its first reading: whether that is a break nobody
// can tell until the next one comes, so it is one. When it has come there is none, and the line goes on there without the
// recording being opened again: of the run shown, of one laid over it, and with every run on one axis. The run is written
// meanwhile, and its new readings are added to what is drawn.
void breakTakenBack(const QString& root)
{
	const auto folder = QFileInfo(root).canonicalFilePath(), file = QStringLiteral("back.sqlite");
	const auto laid = [](ManyTraces& traces) { return traces.watchTraces().plotted().last(); };
	Writer before(folder, file, 0, 2, QStringLiteral("Run"));
	CHECK(before.starts() && before.reads(20) && before.ends());
	Writer run(folder, file, 1, 2, QStringLiteral("Run"));
	CHECK(run.starts() && run.reads(1));
	run.sequence += 49;
	run.session.reason = QStringLiteral("watchlist");
	CHECK(run.begins() && run.reads(1));
	ManyTraces shown(folder), beside(folder), every(folder);
	for (auto* traces : {&shown, &beside, &every}) {
		traces->setLiveRunId(run.context.runId);
		CHECK(traces->open(file) && traces->settled() && traces->runs().size() == 2);
	}
	CHECK(shown.add(Writer::number).isEmpty() && every.add(Writer::number).isEmpty() && every.selectAllRuns() && beside.selectRun(1) && beside.settled() &&
	      beside.addFromRun(0, Writer::number).isEmpty());
	for (auto* traces : {&shown, &beside, &every})
		CHECK(traces->settled());
	const auto says = [&](const char* when) {
		std::printf("%s: %d break, %d band; the line is broken %d times, laid over another %d, of every run %d\n", when,
		            int(shown.run().value(QStringLiteral("breaks")).toList().size()), int(shown.watchTraces().pauses().size()), shown.broken(Writer::number),
		            beside.broken(laid(beside)), every.broken(Writer::number));
	};
	says("one reading on each side");
	CHECK(shown.run().value(QStringLiteral("breaks")).toList().size() == 1 && shown.watchTraces().pauses().size() == 1 && shown.broken(Writer::number) == 1);
	// The run before ends with one where every run is shown.
	CHECK(beside.broken(laid(beside)) == 1 && every.broken(Writer::number) == 2);
	run.sequence += 599;
	CHECK(run.reads(1));
	beside.refresh(); // the run it shows is not the one that is written, so nobody follows that
	CHECK(await([&] { return shown.drawn(Writer::number) == 3 && beside.drawn(laid(beside)) == 3 && every.drawn(Writer::number) == 23; }));
	// The list is read again every three seconds.
	CHECK(await([&] { return shown.run().value(QStringLiteral("breaks")).toList().isEmpty() && every.runs()[0].toMap().value(QStringLiteral("breaks")).toList().isEmpty() &&
	                         beside.runs()[0].toMap().value(QStringLiteral("breaks")).toList().isEmpty(); }));
	for (auto* traces : {&shown, &beside, &every})
		CHECK(traces->settled());
	says("the next one a minute later");
	CHECK(shown.watchTraces().pauses().empty() && shown.broken(Writer::number) == 0 && beside.broken(laid(beside)) == 0 && every.broken(Writer::number) == 1);
	CHECK(run.ends());
}
// The graph and the table say the same of a run: where the table has a hole longer than its readings lie apart the graph has
// a band and a broken line, and nowhere else. Of runs of every pace, with silences, changed lists and lost connections.
void graphAndTableAgree(const QString& root)
{
	const auto folder = QFileInfo(root).canonicalFilePath(), file = QStringLiteral("agree.sqlite");
	// In tenths of a second: the pace; and where the list was changed, the time without a reading there. Below nothing: the
	// connection was lost for so long.
	const std::pair<int, std::vector<int>> runs[] = {{1, {1, 2, 9, 50, 1, -30, 2}}, {10, {10, 20, 60, 10, -5, 300}}, {100, {120, 200, 900, -200, 100}}, {600, {600, 1200, 6000}}};
	int hour = 0, all = 0;
	for (const auto& [pace, holes] : runs) {
		Writer run(folder, file, hour, 2, QStringLiteral("Run"));
		run.context.sourceConfidence = QStringLiteral("device");
		hour += 24;
		const auto reads = [&run, pace = pace](int times) {
			bool good = true;
			for (int i = 0; i < times && good; ++i) {
				if (i)
					run.sequence += pace - 1;
				good = run.reads(1);
			}
			return good;
		};
		CHECK(run.starts() && reads(12));
		int connection = 1;
		for (const int hole : holes) {
			connection += hole < 0;
			run.session.reason = hole < 0 ? QStringLiteral("connection") : QStringLiteral("watchlist");
			run.session.nativeSession = QString::number(connection);
			run.sequence += std::abs(hole) - 1;
			CHECK(run.begins() && reads(12));
		}
		CHECK(run.ends());
		ManyTraces traces(folder);
		CHECK(traces.open(file) && traces.settled() && traces.add(Writer::number).isEmpty() && traces.settled());
		// The table's rows, in milliseconds from the run's start.
		const auto target = QDir(folder).filePath(QStringLiteral("run-%1.csv").arg(pace));
		CHECK(traces.saveReadings(QStringLiteral("run"), QUrl::fromLocalFile(target)).isEmpty() && await([&] { return QFile::exists(target); }));
		QFile table(target);
		CHECK(table.open(QIODevice::ReadOnly));
		table.readLine();
		std::vector<qint64> rows;
		for (auto line = table.readLine(); !line.isEmpty(); line = table.readLine())
			rows.push_back(qint64(std::llround(line.split(',').value(1).toDouble() * 1000)));
		// The graph's readings beside them, the line broken or not after each.
		const auto anchor = traces.watchTraces().anchor();
		std::vector<std::pair<qint64, bool>> drawn;
		for (const auto& each : *traces.watchTraces().readings(Writer::number)) {
			if (std::isnan(each.value))
				drawn.back().second = true;
			else
				drawn.push_back({qint64(std::llround(double(each.ns - anchor.monotonicNs) / 1e6)), false});
		}
		CHECK(rows.size() == drawn.size() && rows.size() == 12 * (holes.size() + 1));
		int wrong = 0, breaks = 0;
		for (std::size_t i = 0; i + 1 < rows.size(); ++i) {
			const auto hole = rows[i + 1] - rows[i];
			const bool last = (i + 1) % 12 == 0;
			// Longer than about two readings and a hiccup; or the connection was another one.
			const bool wanted = last && (holes[i / 12] < 0 || hole > std::max<qint64>(pace * 100 + 250, pace * 250));
			const auto& bands = traces.watchTraces().pauses();
			const bool band = std::any_of(bands.begin(), bands.end(), [&](const auto& each) {
				return std::llround(double(each.fromNs - anchor.monotonicNs) / 1e6) == rows[i] && std::llround(double(each.toNs - anchor.monotonicNs) / 1e6) == rows[i + 1];
			});
			breaks += wanted;
			if (rows[i] != drawn[i].first || drawn[i].second != wanted || band != wanted) {
				++wrong;
				std::printf("  after %lld ms %lld ms of nothing: %s; the graph has %s line and %s band\n", rows[i], hole, wanted ? "a break" : "none",
				            drawn[i].second ? "a broken" : "one", band ? "a" : "no");
			}
		}
		const auto listed = traces.run().value(QStringLiteral("breaks")).toList().size();
		std::printf("a reading every %.1f s: %d rows, %d breaks, %d in the list, %d bands, %d wrong\n", pace / 10.0, int(rows.size()), breaks, int(listed),
		            int(traces.watchTraces().pauses().size()), wrong);
		CHECK(wrong == 0 && listed == breaks && traces.watchTraces().pauses().size() == std::size_t(breaks));
		all += breaks;
	}
	CHECK(all > 8);
}
// A run is offered with every value it ever recorded, though its sessions together have more than are listed at once: one
// taken off the list long ago too, of the run shown and of another one it is laid over from.
void everyValue(const QString& root)
{
	const auto folder = QFileInfo(root).canonicalFilePath(), file = QStringLiteral("every.sqlite");
	Writer run(folder, file, 0, 5000, QStringLiteral("Run"));
	CHECK(run.starts() && run.reads(5));
	run.session.reason = QStringLiteral("watchlist");
	const auto gone = run.session.fields.takeFirst().path;
	CHECK(run.begins() && run.reads(5) && run.ends());
	Writer later(folder, file, 1, 3, QStringLiteral("Run"));
	CHECK(later.starts() && later.reads(5) && later.ends());
	const auto has = [&](const QVariantList& values) {
		return std::any_of(values.begin(), values.end(), [&](const auto& each) { return each.toMap().value(QStringLiteral("path")) == gone; });
	};
	ManyTraces traces(folder);
	CHECK(traces.open(file) && traces.settled() && traces.runs().size() == 2 && traces.valuesOf(1).size() == 5000);
	CHECK(await([&] { return traces.valuesOf(1).size() == 5001; }) && has(traces.valuesOf(1)) && traces.addFromRun(1, gone).isEmpty() && traces.settled());
	CHECK(traces.selectRun(1) && traces.settled() && await([&] { return traces.values().size() == 5001; }) && has(traces.values()));
	std::printf("offered: %d values of the run, one of them of its first session alone\n", int(traces.values().size()));
	CHECK(traces.add(gone).isEmpty() && traces.settled() && traces.watchTraces().plotted().contains(gone));
	traces.refresh();
	CHECK(traces.settled() && traces.values().size() == 5001);
}
// A long recording followed from a disk where reading the whole of a value takes longer than the half second
// between two looks: once more has come than is kept beside the overview, the whole is read again, and that read
// ends while the recording goes on. Each look asked anew and took its place, for good. It is asked for once and
// not at every look. A state's readings are counted right though one came as the whole was read; and of a state
// that changes at every reading, which is not kept whole, it is said that not all is here.
void followedLong(const QString& root)
{
	CHECK(SlowDriver::plugin() != nullptr);
	QSqlDatabase::registerSqlDriver(QStringLiteral("QSQLITE"), new QSqlDriverCreator<SlowDriver>);
	const auto folder = QFileInfo(root).canonicalFilePath(), file = QStringLiteral("followed.sqlite");
	Writer run(folder, file, 0, 2, QStringLiteral("Run"));
	const auto more = [&run](int readings) {
		for (int i = 0; i < readings; i += 500)
			if (!run.reads(std::min(500, readings - i)))
				return false;
		return true;
	};
	CHECK(run.starts() && more(20000));
	ManyTraces traces(folder);
	CHECK(traces.open(file) && traces.settled());
	traces.setLiveRunId(run.context.runId);
	QQuickWindow window;
	window.resize(800, 400);
	ux::TraceView view;
	view.setParentItem(window.contentItem());
	view.setSize({800, 400});
	window.show();
	CHECK(QTest::qWaitForWindowExposed(&window));
	view.setTraces(&traces.watchTraces());
	traces.setView(&view);
	view.choosePreset(0);
	const auto held = [&] { return view.measureRange().value(QStringLiteral("held")).toString(); };
	const auto newest = [&](const QString& path) {
		const auto* kept = traces.watchTraces().readings(path);
		return kept && !kept->empty() ? kept->back().ns : 0;
	};

	SlowDriver::waitMs = 300;
	CHECK(traces.add(Writer::state).isEmpty());
	int came = 0;
	for (; !traces.settled(20) && came < 1000; ++came)
		CHECK(run.reads(1));
	SlowDriver::waitMs = 0;
	CHECK(await([&] { return newest(Writer::state) == run.lastNs(); }) && traces.settled());
	QTest::qWait(100);
	const auto states = held();
	std::printf("a state of %lld readings, %d of them while it was read: %s\n", run.sequence, came, qPrintable(states));

	traces.remove(Writer::state);
	CHECK(traces.add(Writer::number).isEmpty() && traces.settled() && traces.drawn(Writer::number) <= 4 * ux::RecordedTraces::overviewBuckets);
	SlowDriver::waitMs = 250;
	CHECK(more(17000) && await([&] { return traces.drawn(Writer::number) > 17000; }));
	const auto renewed = [&] { return traces.drawn(Writer::number) < 12000; };
	QElapsedTimer clock;
	clock.start();
	while (!renewed() && clock.elapsed() < 15000) {
		CHECK(run.reads(5));
		QTest::qWait(50);
	}
	const bool ends = renewed();
	std::printf("17,000 readings later: the whole is %s after %lld ms, %d readings drawn\n", ends ? "read again" : "NOT read again", clock.elapsed(),
	            traces.drawn(Writer::number));
	const int before = SlowDriver::asked;
	for (clock.restart(); clock.elapsed() < 3000;) {
		CHECK(run.reads(5));
		QTest::qWait(50);
	}
	const int looks = SlowDriver::asked - before;
	std::printf("the three seconds after that: the file is asked %d times\n", looks);
	SlowDriver::waitMs = 0;
	CHECK(run.ends());

	// Every reading another state.
	Writer all(folder, QStringLiteral("changes.sqlite"), 1, 2, QStringLiteral("Run"));
	CHECK(all.starts());
	bool queued = true;
	for (int i = 1; queued && i <= 70000; ++i) {
		rec::RecordedFrame frame;
		frame.sequence = ++all.sequence;
		frame.session = 1;
		frame.startedNs = frame.completedNs = all.lastNs();
		frame.utcMs = all.context.startedUtcMs + all.sequence * 100;
		frame.count = 1;
		frame.rows[0].field = quint64(all.session.fields.back().id);
		frame.rows[0].width = 1;
		frame.rows[0].raw = {quint8(i % 2)};
		queued = all.store.submit(frame) == rec::RecordingStore::Submission::Queued && (i % 8000 || written(all.store));
	}
	CHECK(queued && all.ends());
	traces.setLiveRunId({});
	CHECK(traces.open(QStringLiteral("changes.sqlite")) && traces.settled() && traces.add(Writer::state).isEmpty() && traces.settled());
	view.choosePreset(0);
	QTest::qWait(200);
	std::printf("70,000 readings, each another state: %d drawn, \"%s\"\n", traces.drawn(Writer::state), qPrintable(held()));
	CHECK(states == QStringLiteral("the changes among %L1 readings").arg(20000 + came));
	CHECK(ends && looks <= 9); // six looks and a list of the runs; it was asked without a pause, eleven times and more
	CHECK(traces.partial() && held() == QStringLiteral("the changes"));
}
// The value of three other sessions is laid over the one shown, and each of the three has its first
// reading after that: one look at the file's runs brings them all. The values of one more session,
// asked for in that moment, come too: neither takes the other's place for good.
void laidLate(const QString& root)
{
	const auto folder = QFileInfo(root).canonicalFilePath(), file = QStringLiteral("laid.sqlite");
	Writer run(folder, file, 0, rec::recordingValues / 2, QStringLiteral("Run")); // the first read brings one session whole
	CHECK(run.starts());
	while (run.session.key < 5)
		CHECK(run.begins());
	CHECK(run.reads(1));
	ManyTraces traces(folder);
	CHECK(traces.open(file) && traces.settled() && traces.runs().size() == 5 && traces.add(Writer::number).isEmpty() && traces.settled());
	CHECK(traces.drawn(Writer::number) == 1);
	for (int i = 1; i <= 3; ++i) {
		CHECK(await([&] { return !traces.valuesOf(i).isEmpty(); }));
		CHECK(traces.addFromRun(i, Writer::number).isEmpty() && traces.settled());
	}
	const auto plotted = traces.watchTraces().plotted();
	const auto here = [&] {
		return int(std::count_if(plotted.begin(), plotted.end(), [&](const auto& path) { return traces.drawn(path) == 1; }));
	};
	CHECK(plotted.size() == 4 && here() == 1);
	CHECK(run.reads(1, 4) && run.reads(1, 3) && run.reads(1, 2));
	bool listed = false;
	QObject::connect(&traces, &ux::RecordedTraces::runsChanged, &traces, [&] { listed = listed || !traces.valuesOf(4).isEmpty(); });
	traces.refresh();
	const bool all = traces.settled() && await([&] { return here() == 4 && listed; });
	std::printf("three values of other sessions, each with a late first reading: %d of 3 drawn, the values of one more session %s\n",
	            here() - 1, listed ? "listed" : "NOT LISTED");
	CHECK(all);
	traces.refresh();
	CHECK(traces.settled() && here() == 4 && run.ends());
}
// A run another program writes: nobody says here that it is written (liveRunId), and it gains
// readings between two looks at the file. Each look, refresh() or open() of the same file, brings
// them, of a number and of a state: of the run shown, of one laid over another, of every run. So
// does a look at an older run with the one written here laid over it, for nobody follows that one.
void gainedBetween(const QString& root)
{
	const auto folder = QFileInfo(root).canonicalFilePath(), file = QStringLiteral("gained.sqlite");
	Writer older(folder, file, 0, 2, QStringLiteral("Run")), run(folder, file, 1, 2, QStringLiteral("Run"));
	CHECK(older.starts() && older.reads(10) && older.ends() && run.starts() && run.reads(10));
	enum class Shown { Itself, Over, OverWritten, Every };
	bool good = true;
	for (const auto shown : {Shown::Itself, Shown::Over, Shown::OverWritten, Shown::Every}) {
		ManyTraces traces(folder);
		CHECK(traces.open(file) && traces.settled() && traces.runs().size() == 2);
		if (shown == Shown::Itself)
			CHECK(traces.add(Writer::number).isEmpty() && traces.add(Writer::state).isEmpty());
		else if (shown == Shown::Every)
			CHECK(traces.selectAllRuns() && traces.settled() && traces.add(Writer::number).isEmpty() && traces.add(Writer::state).isEmpty());
		else
			CHECK(traces.selectRun(1) && traces.settled() && traces.addFromRun(0, Writer::number).isEmpty() &&
			      traces.addFromRun(0, Writer::state).isEmpty());
		if (shown == Shown::OverWritten)
			traces.setLiveRunId(run.context.runId);
		CHECK(traces.settled() && !traces.writing());
		const auto plotted = traces.watchTraces().plotted();
		CHECK(plotted.size() == 2);
		const int others = shown == Shown::Every ? 10 : 0;
		// All of the number's, each once, and the state as it was read last, at the same time.
		const auto all = [&](const char* what) {
			const auto last = [&](const QString& path) {
				const auto* kept = traces.watchTraces().readings(path);
				const auto at = std::find_if(kept->rbegin(), kept->rend(), [](const auto& reading) { return !std::isnan(reading.value); });
				return at == kept->rend() ? ux::TraceReading{} : *at;
			};
			const bool settled = traces.settled();
			const int want = others + int(run.sequence), drawn = traces.drawn(plotted[0]);
			const auto number = last(plotted[0]), state = last(plotted[1]);
			const bool right = settled && drawn == want && state.ns == number.ns && state.value == run.lastState();
			std::printf("%s, %s: %d of %d readings, the state %s\n",
			            shown == Shown::Itself ? "the run shown" : shown == Shown::Over ? "laid over another run"
			            : shown == Shown::OverWritten ? "written here, laid over another run" : "every run", what, drawn, want,
			            right ? "as it is" : "OR ALL OF IT NOT RIGHT");
			good = good && right;
		};
		all("at first");
		CHECK(run.reads(10));
		traces.refresh();
		all("ten more and refresh()");
		traces.refresh();
		all("refresh() with nothing new");
		CHECK(run.reads(10) && traces.open(file));
		all("ten more and open()");
	}
	// More at once than one look adds to a curve as it is: the whole is read again.
	ManyTraces traces(folder);
	CHECK(traces.open(file) && traces.settled() && traces.add(Writer::number).isEmpty() && traces.settled());
	for (int i = 0; i < 4; ++i)
		CHECK(run.reads(10000));
	traces.refresh();
	CHECK(traces.settled());
	const auto* kept = traces.watchTraces().readings(Writer::number);
	const bool ordered = std::is_sorted(kept->begin(), kept->end(), [](const auto& a, const auto& b) { return a.ns < b.ns; });
	std::printf("40000 more: %d drawn, the last of them %s\n", int(kept->size()), kept->back().ns == run.lastNs() ? "the run's last" : "AN EARLIER ONE");
	CHECK(good && ordered && kept->back().ns == run.lastNs() && int(kept->size()) <= 4 * ux::RecordedTraces::overviewBuckets);
	// A look while the whole of the value is still being read, from before the newest reading.
	int came = 0;
	for (int i = 0; i < 5; ++i) {
		ManyTraces meanwhile(folder);
		CHECK(meanwhile.open(file) && meanwhile.settled() && meanwhile.add(Writer::number).isEmpty());
		CHECK(run.reads(1));
		meanwhile.refresh();
		CHECK(meanwhile.settled());
		came += meanwhile.watchTraces().readings(Writer::number)->back().ns == run.lastNs();
	}
	std::printf("one more while the whole was read, five times: it is there %d times\n", came);
	CHECK(came == 5);
	CHECK(run.ends());
}
// A program started again and again over one file: a plot of its page shows the run of the start
// before until the device is there, and from then on the one being written. A run chosen by hand
// stays, whether it was chosen before the recording began or after, or opened by its name, until
// the one written is chosen. The page names two values, and the first start recorded one of them:
// the other is drawn of every run that has it, whatever was shown before.
void startedAgain(const QString& folder)
{
	Device device;
	bool good = true;
	enum class Chosen { None, Before, After, Opened };
	int start = 0, before = 0; // the runs of the starts before
	for (const auto chosen : {Chosen::None, Chosen::None, Chosen::Before, Chosen::After, Chosen::Opened}) {
		QQmlApplicationEngine engine;
		const QStringList one{QLatin1String(voltagePath)}, both{QLatin1String(voltagePath), QLatin1String(counterPath)};
		engine.setInitialProperties({{QStringLiteral("port"), int(device.listener.port())}, {QStringLiteral("folder"), folder},
		                             {QStringLiteral("kept"), start ? both : one}});
		engine.loadData(R"(
import QtQuick
import Telemetry
import Telemetry.Recording
TelemetryWindow {
    id: window
    width: 900; height: 420; visible: true
    property alias port: dev.port
    property string folder
    property list<string> kept
    property TelemetrySession dev: TelemetrySession { id: dev }
    property TelemetryRecorder recorder: TelemetryRecorder {
        id: recorder
        session: dev
        file: window.folder + "/started.sqlite"
        paths: window.kept
        interval: 50
        active: true
    }
    property TelemetryHistory past: TelemetryHistory { id: past; recorder: recorder }
    TelemetryHistoryPlot { objectName: "plot"; anchors.fill: parent; history: past; paths: ["measure/Voltage", "measure/Counter"] }
}
)", QUrl(QStringLiteral("qrc:/started.qml")));
		CHECK(engine.rootObjects().size() == 1);
		auto* window = engine.rootObjects().first();
		auto& session = *window->property("dev").value<ux::TelemetrySession*>();
		auto& recorder = *window->property("recorder").value<ux::TelemetryRecorder*>();
		auto* plot = window->findChild<QObject*>(QStringLiteral("plot"));
		CHECK(plot && plot->findChild<ux::TelemetryHistoryTraces*>());
		auto& look = *plot->findChild<ux::TelemetryHistoryTraces*>();
		// Of the first start's run the one value it has, of any other both.
		const auto draws = [&](bool first) {
			QStringList drawn;
			const bool all = await([&] {
				drawn = look.watchTraces().plotted();
				std::sort(drawn.begin(), drawn.end(), std::greater<>());
				return drawn == (first ? one : both) &&
				       std::all_of(drawn.begin(), drawn.end(), [&](const auto& path) { return look.watchTraces().count(path) > 0; });
			}, 30000);
			if (!all)
				std::printf("%s: drawn is %s\n", first ? "the first start's run" : "a later run", qPrintable(drawn.join(QStringLiteral(", "))));
			return all;
		};
		const auto runs = [&] { return int(plot->property("runs").toList().size()); };
		const auto shown = [&] { return plot->property("run").toMap().value(QStringLiteral("runId")).toString(); };
		const auto select = [&](int index) {
			bool done = false;
			return QMetaObject::invokeMethod(plot, "selectRun", Q_RETURN_ARG(bool, done), Q_ARG(int, index)) && done;
		};
		// The run of the start before, until there is a device.
		CHECK(await([&] { return runs() == before; }) && (!before || plot->property("runIndex").toInt() == 0));
		if (chosen == Chosen::Before)
			CHECK(select(runs() - 1)); // the first start's
		if (chosen == Chosen::Opened) {
			const auto first = plot->property("runs").toList().last().toMap().value(QStringLiteral("runId")).toString();
			CHECK(look.open(QStringLiteral("started.sqlite"), first) && await([&] { return shown() == first; }));
		}
		auto stays = shown();
		CHECK(session.open() && await([&] { return recorder.recording(); }));
		const auto written = recorder.runId();
		CHECK(await([&] { return runs() == before + 1; }));
		if (chosen == Chosen::After) {
			CHECK(await([&] { return shown() == written; }) && select(runs() - 1));
			stays = shown();
		}
		// Enough for the plot to look at the recorder and the file again.
		const auto saved = recorder.saved();
		CHECK(await([&] { return recorder.saved() > saved + 20; }));
		const auto want = chosen == Chosen::None ? written : stays;
		const bool right = await([&] { return shown() == want; }, 30000);
		std::printf("start %d, %s: %s\n", ++start,
		            chosen == Chosen::None      ? "no run chosen"
		            : chosen == Chosen::Before ? "a run chosen before the recording"
		            : chosen == Chosen::After  ? "a run chosen during it"
		                                       : "a run opened by its name",
		            right ? "the run shown is the right one" : "ANOTHER RUN IS SHOWN");
		good = good && right;
		// The device gone and back, the same run going on as another session.
		device.listener.disconnectClient();
		CHECK(await([&] { return !recorder.recording() && !session.connected() && !session.connecting(); }) && session.open());
		CHECK(await([&] { return recorder.recording() && recorder.runId() == written; }));
		const auto again = recorder.saved();
		const auto sessions = [&] { return plot->property("runs").toList().value(0).toMap().value(QStringLiteral("sessions")).toInt(); };
		CHECK(await([&] { return recorder.saved() > again + 20 && (chosen != Chosen::None || sessions() == 2); }) && runs() == before + 1);
		good = good && await([&] { return shown() == want; }, 30000);
		good = draws(start == 1 || chosen != Chosen::None) && good;
		// The one written, by hand: it is followed.
		CHECK(select(0) && await([&] { return shown() == written && plot->property("runIndex").toInt() == 0; }));
		good = draws(start == 1) && good;
		++before;
		session.close();
		CHECK(await([&] { return !session.connected() && !device.listener.connected(); }));
	}
	CHECK(good);
}
// For how long nothing was read before the newest session of the newest run, in ms: what a check may hold of a computer
// that stands still now and then.
qint64 holeAtChange(const QString& file)
{
	qint64 ms = -1;
	{
		auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("hole"));
		db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
		db.setDatabaseName(file);
		CHECK(db.open());
		QSqlQuery rows(db);
		CHECK(rows.exec(QStringLiteral("SELECT (SELECT min(end_ns) FROM batches b WHERE b.run=s.run AND b.session=s.key)-(SELECT max(end_ns) FROM batches b WHERE b.run=s.run AND b.session=s.key-1) "
		                               "FROM sessions s ORDER BY s.run DESC,s.key DESC LIMIT 1")) && rows.next());
		ms = rows.value(0).toLongLong() / 1'000'000;
	}
	QSqlDatabase::removeDatabase(QStringLiteral("hole"));
	return ms;
}
// The connection lost and back again and again while a page of three lines looks on: a run is one
// run, drawn whole from its first reading to its newest with a pause at every break, however long
// each was. Who looks at the last half a minute of it still does, and still follows. A start of
// the program later it is that one run still, and beside the next one too. At no moment is a line drawn across a break: where
// the file is read slowly the band is there first, and the line ends at it until the readings after it have come.
void breaks(const QString& folder)
{
	Device device;
	// One a number has; the other scenarios' is past those.
	const auto exact = std::exchange(counter, 7);
	const QString volts = QLatin1String(voltagePath), counts = QLatin1String(counterPath), modes = QLatin1String(modePath);
	const auto page = [&](QQmlApplicationEngine& engine) {
		engine.setInitialProperties({{QStringLiteral("port"), int(device.listener.port())}, {QStringLiteral("folder"), folder}});
		engine.loadData(R"(
import QtQuick
import Telemetry
import Telemetry.Recording
TelemetryWindow {
    id: window
    width: 900; height: 640; visible: true
    property alias port: dev.port
    property string folder
    property bool keep: true
    property list<string> kept: ["measure/Voltage", "device/Mode"]
    property TelemetrySession dev: TelemetrySession { id: dev }
    property TelemetryRecorder recorder: TelemetryRecorder {
        id: recorder
        session: dev
        file: window.folder + "/breaks.sqlite"
        paths: window.kept
        interval: 50
        active: window.keep
    }
    property TelemetryHistory past: TelemetryHistory { id: past; recorder: recorder }
    TelemetryHistoryPlot { objectName: "plot"; width: 900; height: 320; history: past; paths: ["measure/Voltage", "device/Mode", "measure/Counter"] }
    TelemetryHistoryPlot { objectName: "zoomed"; y: 320; width: 900; height: 320; history: past; paths: ["measure/Voltage"] }
}
)", QUrl(QStringLiteral("qrc:/breaks.qml")));
		CHECK(engine.rootObjects().size() == 1);
		return engine.rootObjects().first();
	};
	const auto look = [](QObject* window, const char* name) {
		auto* plot = window->findChild<QObject*>(QLatin1String(name));
		CHECK(plot && plot->findChild<ux::TelemetryHistoryTraces*>());
		return plot->findChild<ux::TelemetryHistoryTraces*>();
	};
	// How many readings of a value are drawn, and whether they are in their order.
	struct Drawn {
		int readings = 0;
		qint64 firstNs = 0, lastNs = 0;
		bool ordered = true;
		int broken = 0; // how often the line is
	};
	const auto drawn = [](ux::TelemetryHistoryTraces& traces, const QString& path) {
		Drawn out;
		if (const auto* kept = traces.watchTraces().readings(path))
			for (const auto& each : *kept) {
				out.ordered = out.ordered && each.ns >= out.lastNs;
				out.broken += std::isnan(each.value);
				if (std::isnan(each.value))
					continue;
				++out.readings;
				out.firstNs = out.firstNs ? out.firstNs : each.ns;
				out.lastNs = each.ns;
			}
		return out;
	};
	const auto runs = [](const ux::TelemetryHistoryTraces& traces) { return int(traces.runs().size()); };
	const auto shown = [](const ux::TelemetryHistoryTraces& traces) { return traces.run().value(QStringLiteral("runId")).toString(); };
	constexpr int away[] = {0, 1000, 200, 3500};
	int broken = int(std::size(away));
	QString run;
	int whole = 0, countsKept = 0;
	qint64 ended = 0;
	{
		QQmlApplicationEngine engine;
		auto* window = page(engine);
		auto& session = *window->property("dev").value<ux::TelemetrySession*>();
		auto& recorder = *window->property("recorder").value<ux::TelemetryRecorder*>();
		auto& past = *look(window, "plot");
		auto& zoomed = *look(window, "zoomed");
		int changed = 0;
		// Every two readings that were ever drawn joined, at each change of the plots and each frame.
		std::set<std::pair<qint64, qint64>> joined;
		const auto join = [&] {
			for (auto* traces : {&past, &zoomed})
				if (const auto* kept = traces->watchTraces().readings(volts))
					for (std::size_t i = 1; i < kept->size(); ++i)
						if (!std::isnan((*kept)[i - 1].value) && !std::isnan((*kept)[i].value))
							joined.emplace((*kept)[i - 1].ns, (*kept)[i].ns);
		};
		QObject looks;
		for (auto* traces : {&past, &zoomed}) {
			QObject::connect(&traces->watchTraces(), &ux::WatchTraces::appended, &looks, join);
			QObject::connect(&traces->watchTraces(), &ux::WatchTraces::historyChanged, &looks, join);
		}
		QObject::connect(qobject_cast<QQuickWindow*>(window), &QQuickWindow::beforeSynchronizing, &looks, join);
		CHECK(session.open() && await([&] { return recorder.recording() && drawn(past, volts).readings > 5 && drawn(zoomed, volts).readings > 5; }));
		run = recorder.runId();
		const auto began = drawn(past, volts).firstNs;
		CHECK(zoomed.view()->setProperty("showAll", false) && zoomed.view()->setProperty("spanSeconds", 30.0));
		QTest::qWait(50);
		QObject::connect(&zoomed, &ux::RecordedTraces::runChanged, &zoomed, [&] { ++changed; });
		bool good = true;
		// One more session of the run: all of it is there, up to what was recorded since.
		const auto goesOn = [&](const char* what, int breaks) {
			const auto before = drawn(past, volts);
			// The last readings from before the break may come only now, after its band: they are not what follows it.
			const auto follows = [&](ux::TelemetryHistoryTraces& traces) {
				const auto& pauses = traces.watchTraces().pauses();
				return pauses.size() == std::size_t(breaks) && drawn(traces, volts).lastNs > std::max(before.lastNs, pauses.empty() ? 0 : pauses.back().toNs);
			};
			const bool grows = await([&] { return drawn(past, volts).lastNs > before.lastNs + 300'000'000 && follows(past) && follows(zoomed); }, 60000);
			const auto now = drawn(past, volts), beside = drawn(zoomed, volts);
			const auto bands = past.watchTraces().pauses().size();
			const bool right = grows && now.ordered && now.firstNs == began && beside.firstNs == began && now.readings > before.readings &&
			                   bands == std::size_t(breaks) && now.broken >= breaks && runs(past) == 1 && shown(past) == run && past.writing() &&
			                   !zoomed.view()->property("showAll").toBool() && zoomed.view()->property("spanSeconds").toDouble() == 30 &&
			                   zoomed.view()->property("following").toBool() && changed == 0;
			std::printf("%s: %s, %d readings before, %d after from %.1f s on, %d pauses, a line broken %d times, %d entries%s\n", what,
			            right ? "the whole run" : "NOT THE WHOLE RUN", before.readings, now.readings, double(now.firstNs - began) / 1e9, int(bands), now.broken,
			            runs(past), changed ? ", the zoom is lost" : "");
			good = good && right;
		};
		int breaks = 0;
		for (const int time : away) {
			device.listener.disconnectClient();
			CHECK(await([&] { return !recorder.recording() && !session.connected() && !session.connecting(); }));
			QTest::qWait(time);
			// The cable is out and the run goes on when it is back: it has not ended, unexpectedly or not.
			if (const auto now = past.run(); time >= 1000 && now.value(QStringLiteral("unclean")).toBool()) {
				std::printf("while the connection is away the run is called \"%s\"\n", qPrintable(now.value(QStringLiteral("title")).toString()));
				good = false;
			}
			CHECK(time < 1000 || past.run().value(QStringLiteral("detail")).toString().startsWith(QStringLiteral("Goes on when the device is connected again")));
			CHECK(session.open() && await([&] { return recorder.recording(); }) && recorder.runId() == run);
			goesOn(qPrintable(QStringLiteral("a break of %1 ms").arg(time)), ++breaks);
		}
		for (const auto& pause : past.watchTraces().pauses()) {
			const auto across = std::count_if(joined.begin(), joined.end(), [&](const auto& two) { return two.first <= pause.fromNs && two.second >= pause.toNs; });
			std::printf("%s across the break of %.0f ms\n", across ? "A LINE WAS DRAWN" : "no line was ever drawn", double(pause.toNs - pause.fromNs) / 1e6);
			good = good && !across;
		}
		CHECK(good);
		// Another choice of what is kept is a session more and no break: the value kept until now stays drawn, and
		// the new one is.
		const auto modesKept = drawn(past, modes).readings;
		int lineBroken = drawn(past, volts).broken;
		window->setProperty("kept", QStringList({volts, counts}));
		CHECK(await([&] { return recorder.recording() && drawn(past, counts).readings > 5; }));
		// On a computer that stood still in that moment there was a hole, and then it is one: by what is in the file.
		const auto hole = holeAtChange(folder + QStringLiteral("/breaks.sqlite"));
		if (hole > 300) {
			std::printf("nothing was read for %lld ms as the values were chosen\n", hole);
			QTest::qWait(4000); // its band stays or goes with the next readings
			broken += int(past.watchTraces().pauses().size()) - breaks;
			CHECK(broken - breaks <= 1);
			breaks = broken;
			lineBroken = drawn(past, volts).broken;
		}
		goesOn("another choice of values", breaks);
		// With one reading after the change it is a break until the next one: only what is left of it counts.
		CHECK(good && drawn(past, volts).broken <= lineBroken && breaks == broken && drawn(past, modes).readings >= modesKept);
		// Stopped while another program holds the file: the last readings come into it, and so into the
		// plot, after the recording is over.
		{
			auto holds = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("holds"));
			holds.setDatabaseName(folder + QStringLiteral("/breaks.sqlite"));
			CHECK(holds.open() && QSqlQuery(holds).exec(QStringLiteral("BEGIN IMMEDIATE")));
			QTest::qWait(300);
			window->setProperty("keep", false);
			CHECK(await([&] { return !recorder.recording(); }));
			QTest::qWait(300);
			CHECK(QSqlQuery(holds).exec(QStringLiteral("ROLLBACK")));
			holds.close();
		}
		QSqlDatabase::removeDatabase(QStringLiteral("holds"));
		CHECK(await([&] { return !recorder.recording() && !past.writing() && !past.busy() && !past.loading(); }));
		CHECK(await([&] { return !zoomed.busy() && !zoomed.loading() && drawn(zoomed, volts).readings == drawn(past, volts).readings; }));
		whole = drawn(past, volts).readings;
		countsKept = drawn(past, counts).readings;
		ended = drawn(past, volts).lastNs;
		CHECK(int(past.watchTraces().pauses().size()) == broken && runs(past) == 1);
		session.close();
		CHECK(await([&] { return !session.connected() && !device.listener.connected(); }));
	}
	// The next start of the program: before there is a device, the run of the start before, whole.
	QQmlApplicationEngine engine;
	auto* window = page(engine);
	auto& session = *window->property("dev").value<ux::TelemetrySession*>();
	auto& past = *look(window, "plot");
	const auto all = [&] {
		return await([&] { return !past.busy() && !past.loading() && drawn(past, volts).readings == whole; }, 30000) && drawn(past, volts).ordered &&
		       drawn(past, modes).readings >= broken && drawn(past, counts).readings == countsKept && int(past.watchTraces().pauses().size()) == broken;
	};
	const auto entry = [&](int index) { return past.runs().value(index).toMap(); };
	CHECK(await([&] { return runs(past) == 1; }));
	const bool again = all();
	std::printf("a start later: %d of %d readings, %d pauses, \"%s\", %s\n", drawn(past, volts).readings, whole,
	            int(past.watchTraces().pauses().size()), qPrintable(entry(0).value(QStringLiteral("title")).toString()),
	            qPrintable(entry(0).value(QStringLiteral("detail")).toString()));
	CHECK(again && entry(0).value(QStringLiteral("sessions")).toInt() == int(std::size(away)) + 2 && past.runIndex() == 0);
	// Each break with its times and why: the connection. The other choice of values was none.
	{
		const auto holes = entry(0).value(QStringLiteral("breaks")).toList();
		const auto& pauses = past.watchTraces().pauses();
		const auto anchor = past.watchTraces().anchor();
		bool same = holes.size() == broken && int(pauses.size()) == broken && entry(0).value(QStringLiteral("wrongs")).toInt() == 0;
		for (int i = 0; same && i < broken; ++i) {
			const auto hole = holes[i].toMap();
			const auto why = i < int(std::size(away)) ? QStringLiteral("no connection") : QStringLiteral("other values were chosen");
			const auto from = double(anchor.utcMs) + double(pauses[std::size_t(i)].fromNs - anchor.monotonicNs) / 1e6;
			same = hole.value(QStringLiteral("why")).toString() == why && !hole.value(QStringLiteral("wrong")).toBool() &&
			       hole.value(QStringLiteral("toUtcMs")).toDouble() > hole.value(QStringLiteral("fromUtcMs")).toDouble() &&
			       std::abs(hole.value(QStringLiteral("fromUtcMs")).toDouble() - from) < 5 && pauses[std::size_t(i)].why == why && !pauses[std::size_t(i)].wrong;
		}
		CHECK(same && entry(0).value(QStringLiteral("detail")).toString().startsWith(QStringLiteral("%1 breaks, ").arg(broken)) &&
		      entry(0).value(QStringLiteral("detail")).toString().contains(QStringLiteral(" in all: no connection")) &&
		      entry(0).value(QStringLiteral("tooltip")).toString().contains(QStringLiteral("\nNot recorded:\n")));
	}
	// Another run begins: it is followed, and the one before is an entry to go back to, whole.
	CHECK(session.open() && await([&] { return runs(past) == 2 && past.runIndex() == 0 && shown(past) != run && drawn(past, volts).readings > 3; }));
	CHECK(past.watchTraces().pauses().empty());
	CHECK(past.selectRun(1) && past.runIndex() == 1 && shown(past) == run && all());
	device.listener.disconnectClient();
	CHECK(await([&] { return !session.connected() && !session.connecting(); }) && session.open());
	QTest::qWait(1000);
	CHECK(runs(past) == 2 && past.runIndex() == 1 && shown(past) == run && all());
	// Every run on one axis: each break of each of them, and the time between the two.
	CHECK(past.selectAllRuns() && past.allRuns() && past.allRunsEntry().value(QStringLiteral("runs")).toInt() == 2);
	CHECK(await([&] { return drawn(past, volts).readings > whole + 3 && int(past.watchTraces().pauses().size()) == broken + 2; }) && drawn(past, volts).ordered);
	CHECK(past.selectRun(0) && past.runIndex() == 0 && !past.allRuns());
	CHECK(await([&] { return drawn(past, volts).readings > 3 && past.watchTraces().pauses().size() == 1; }) && drawn(past, volts).firstNs > ended);
	counter = exact;
}
// Nothing comes for longer than a few readings are apart, though the connection stands: the computer slept, or the program
// stood still. Whoever polls knows that, and the time is a break with its reason, in the list and on the graph, and no line goes
// over it. A shorter wait is none, nor is the time that the device takes to answer, nor one in which it sends only what has changed.
void silent(const QString& folder)
{
	{
		struct Answer {
			double asked, came; // s by the steady clock
			double slept = 0;   // h until then, where that clock stood still
			bool ours = true;
			qint64 periodMs = 1000;
		};
		const auto run = [](const std::vector<Answer>& answers) {
			rec::RecordingPace pace;
			QString said;
			for (const auto& each : answers) {
				rec::RecordedFrame frame;
				frame.startedNs = qint64(each.asked * 1e9);
				frame.completedNs = qint64(each.came * 1e9);
				const auto slept = qint64(each.slept * 3600e9);
				if (!each.ours)
					pace.alsoCame(frame, slept);
				else
					said += pace.silentBefore(frame, slept, each.periodMs) ? QLatin1Char('!') : QLatin1Char('.');
			}
			return said;
		};
		// Read every so often and answered at once.
		const auto at = [&](std::initializer_list<double> seconds, qint64 periodMs = 1000) {
			std::vector<Answer> answers;
			for (const auto each : seconds)
				answers.push_back({.asked = each - 0.1, .came = each, .periodMs = periodMs});
			return run(answers);
		};
		CHECK(at({1, 2, 3, 4, 604, 605, 606}) == QStringLiteral("....!.."));
		CHECK(at({1, 2, 3, 4, 604, 605, 606}, -1) == QStringLiteral(".......")); // sent when it changes
		CHECK(at({1, 2, 3, 4, 8.5, 9.5}) == QStringLiteral("......"));            // a busy computer
		CHECK(at({60, 120, 180, 240, 400, 460, 1060}, 60000) == QStringLiteral("......!"));
		// One hides no other, however few readings lie between them, and the first readings are as good as any.
		CHECK(at({1, 2, 3, 12, 13, 14, 15, 24, 25}) == QStringLiteral("...!...!."));
		CHECK(at({1, 20, 40, 41}) == QStringLiteral(".!!."));
		CHECK(at({60, 120, 28920, 28980, 36180}, 60000) == QStringLiteral("..!.!"));
		// What the device takes for an answer is its own, each time or once in a round: a slow line is no silence.
		CHECK(run({{0, 7}, {7, 14}, {14, 21}, {21, 28}}) == QStringLiteral("...."));
		CHECK(run({{0, 0.1}, {0.1, 0.2}, {0.2, 6.2}, {6.2, 6.3}, {6.3, 6.4}, {6.4, 12.4}, {12.4, 12.5}}) == QStringLiteral("......."));
		CHECK(run({{0, 0.1}, {1, 30.9}, {31, 31.1}}) == QStringLiteral("..."));
		// Asked before a sleep and answered after it: with a clock that stood still, and with one that went on.
		CHECK(run({{0, 0.1}, {1, 1.3, 8}, {2, 2.1, 8}}) == QStringLiteral(".!."));
		CHECK(run({{0, 0.1}, {1, 28801}, {28802, 28802.1}}) == QStringLiteral(".!."));
		// The values come once in a round of a minute, of a long list on a slow line: the others came all the time, or none did.
		std::vector<Answer> round;
		for (int i = 0; i < 60; ++i)
			round.push_back({double(i), i + 0.9, 0, i % 30 == 0});
		CHECK(run(round) == QStringLiteral(".."));
		round.erase(round.begin() + 10, round.begin() + 20);
		CHECK(run(round) == QStringLiteral(".!"));
		// Asked for less often and then more often: what was due was due by the one before. And another run began: its sleep counts anew.
		CHECK(run({{0, 0.1, 0, true, 60000}, {50, 50.1}, {51, 51.1}}) == QStringLiteral("..."));
		CHECK(run({{0, 0.1, 8}, {1, 1.1, 8}, {2, 2.1}, {3, 3.1}, {13, 13.1}}) == QStringLiteral("....!"));
	}
	Device device;
	const auto exact = std::exchange(counter, 7);
	QQmlApplicationEngine engine;
	engine.setInitialProperties({{QStringLiteral("port"), int(device.listener.port())}, {QStringLiteral("folder"), folder}});
	engine.loadData(R"(
import QtQuick
import Telemetry
import Telemetry.Recording
TelemetryWindow {
    id: window
    width: 900; height: 360; visible: true
    property alias port: dev.port
    property string folder
    property bool keep: true
    property TelemetrySession dev: TelemetrySession { id: dev }
    property TelemetryRecorder recorder: TelemetryRecorder {
        id: recorder
        session: dev
        file: window.folder + "/silent.sqlite"
        paths: ["measure/Voltage"]
        interval: 50
        active: window.keep
    }
    property TelemetryHistory past: TelemetryHistory { id: past; recorder: recorder }
    TelemetryHistoryPlot { objectName: "plot"; anchors.fill: parent; history: past; paths: ["measure/Voltage"] }
}
)", QUrl(QStringLiteral("qrc:/silent.qml")));
	CHECK(engine.rootObjects().size() == 1);
	auto* window = engine.rootObjects().first();
	auto& session = *window->property("dev").value<ux::TelemetrySession*>();
	auto& recorder = *window->property("recorder").value<ux::TelemetryRecorder*>();
	auto& past = *window->findChild<ux::TelemetryHistoryTraces*>();
	const QString volts = QLatin1String(voltagePath);
	const auto readings = [&] { return past.watchTraces().count(volts); };
	const auto goesOn = [&] {
		const auto before = readings();
		return await([&] { return readings() > before + 5; }, 30000);
	};
	// Where the steady clock stands still in a sleep, on Linux, what was slept is asked for beside it.
	qint64 slept = 5'000'000'000;
	rec::detail::setSleptClock([&slept] { return slept; });
	const struct Awake {
		~Awake() { rec::detail::setSleptClock({}); }
	} awake;
	CHECK(session.open() && await([&] { return recorder.recording() && readings() > 5; }));
	const auto id = recorder.runId();
	const auto standStill = [&](int milliseconds) {
		// An answer that is on its way would have taken that long: how fast a device answers nobody knows.
		CHECK(await([&] { return !session.connection()->storage()->inspector.pending(); }));
		QThread::msleep(milliseconds);
	};
	// Two seconds and a half are no silence.
	standStill(2500);
	CHECK(goesOn() && past.watchTraces().pauses().empty());
	// One more after a few readings is another break, and so is a night of sleep: of its eight hours, before the first reading after it.
	constexpr double night = 8 * 3600;
	standStill(6500);
	CHECK(goesOn() && await([&] { return past.watchTraces().pauses().size() == 1; }));
	standStill(6500);
	CHECK(goesOn());
	CHECK(await([&] { return !session.connection()->storage()->inspector.pending(); }));
	slept += qint64(night * 1e9);
	CHECK(goesOn());
	(void)await([&] { return past.watchTraces().pauses().size() == 3; }, 3000);
	QStringList said;
	for (const auto& pause : past.watchTraces().pauses())
		said << QStringLiteral("%1 s, \"%2\", wrong %3").arg(double(pause.toNs - pause.fromNs) / 1e9, 0, 'f', 1).arg(pause.why).arg(pause.wrong);
	std::printf("the computer stood still twice and slept once: %s\n", qPrintable(said.join(QStringLiteral("; "))));
	CHECK(past.watchTraces().pauses().size() == 3);
	for (std::size_t i = 0; i < 3; ++i) {
		const auto& pause = past.watchTraces().pauses()[i];
		const double lasted = double(pause.toNs - pause.fromNs) / 1e9 - (i == 2 ? night : 0);
		CHECK(lasted > (i == 2 ? 0 : 6.4) && lasted < 9 && pause.why == QStringLiteral("nothing came") && !pause.wrong);
	}
	const auto* kept = past.watchTraces().readings(volts);
	bool across = false;
	for (std::size_t i = 1; i < kept->size(); ++i)
		across = across || (!std::isnan((*kept)[i - 1].value) && !std::isnan((*kept)[i].value) && (*kept)[i].ns - (*kept)[i - 1].ns > 5'000'000'000);
	CHECK(!across);
	window->setProperty("keep", false);
	CHECK(await([&] { return !recorder.recording() && !past.writing() && !past.busy() && !past.loading(); }));
	const auto entry = past.runs().value(0).toMap();
	std::printf("the list: \"%s\"\n", qPrintable(entry.value(QStringLiteral("detail")).toString()));
	CHECK(past.runs().size() == 1 && recorder.runId() == id && entry.value(QStringLiteral("breaks")).toList().size() == 3 && entry.value(QStringLiteral("wrongs")).toInt() == 0 &&
	      entry.value(QStringLiteral("detail")).toString().startsWith(QStringLiteral("3 breaks, 8 h")) && entry.value(QStringLiteral("detail")).toString().endsWith(QStringLiteral(" in all: nothing came")));
	session.close();
	CHECK(await([&] { return !session.connected(); }));
	counter = exact;
}
// The same with a disk that is slow to read: for two or three seconds after each break its band is there and the line not yet.
void breaksSlowly(const QString& folder)
{
	CHECK(SlowDriver::plugin() != nullptr);
	QSqlDatabase::registerSqlDriver(QStringLiteral("QSQLITE"), new QSqlDriverCreator<SlowDriver>);
	SlowDriver::waitMs = 250;
	breaks(folder);
	SlowDriver::waitMs = 0;
}
// The disk is full, the file may not be written, another program holds it: the recorder says so, since the last reading
// that is in the file, and what to do; the program's log has it as a problem for as long as it lasts. Tried again in vain
// it is the same stop. When it can write again it is the same run that goes on, whole on the plot with the hole between,
// and the file has the reason; so it is when the device went away meanwhile.
void stoppedByItself(const QString& folder)
{
	CHECK(SlowDriver::plugin() != nullptr);
	QSqlDatabase::registerSqlDriver(QStringLiteral("QSQLITE"), new QSqlDriverCreator<SlowDriver>);
	Device device;
	QQmlApplicationEngine engine;
	engine.setInitialProperties({{QStringLiteral("port"), int(device.listener.port())}, {QStringLiteral("folder"), folder}});
	engine.loadData(R"(
import QtQuick
import Telemetry
import Telemetry.Recording
TelemetryWindow {
    id: window
    width: 900; height: 420; visible: true
    property alias port: dev.port
    property string folder
    property bool keep: true
    property TelemetrySession dev: TelemetrySession { id: dev }
    property TelemetryRecorder recorder: TelemetryRecorder {
        id: recorder
        session: dev
        file: window.folder + "/stops.sqlite"
        paths: ["measure/Voltage"]
        interval: 50
        active: window.keep
    }
    property TelemetryHistory past: TelemetryHistory { id: past; recorder: recorder }
    TelemetryHistoryPlot { objectName: "plot"; anchors.fill: parent; history: past; paths: ["measure/Voltage"] }
}
)", QUrl(QStringLiteral("qrc:/stops.qml")));
	CHECK(engine.rootObjects().size() == 1);
	auto* window = engine.rootObjects().first();
	auto& session = *window->property("dev").value<ux::TelemetrySession*>();
	auto& recorder = *window->property("recorder").value<ux::TelemetryRecorder*>();
	auto& look = *window->findChild<QObject*>(QStringLiteral("plot"))->findChild<ux::TelemetryHistoryTraces*>();
	auto* problems = session.log()->problems();
	const auto volts = QLatin1String(voltagePath);
	// The readings drawn, and the times of the first and the last, in ms of UTC.
	struct Drawn { int readings = 0; double first = 0, last = 0; };
	const auto drawn = [&] {
		Drawn out;
		const auto anchor = look.watchTraces().anchor();
		if (const auto* kept = look.watchTraces().readings(volts))
			for (const auto& each : *kept) {
				if (std::isnan(each.value))
					continue;
				const auto utc = double(anchor.utcMs) + double(each.ns - anchor.monotonicNs) / 1e6;
				out.first = out.readings++ ? out.first : utc;
				out.last = utc;
			}
		return out;
	};
	const auto run = [&] { return look.runs().value(0).toMap(); };
	CHECK(session.open() && await([&] { return recorder.recording() && drawn().readings > 10; }));
	const auto id = recorder.runId();
	const auto began = drawn().first;
	const auto away = [&](const QString& why, const char* what) {
		const bool said = await([&] { return recorder.stopReason() == why; }, 15000);
		std::printf("%s: \"%s\" %s, since %.1f s ago; the log: %d problem, \"%s\"\n", what, qPrintable(recorder.problem()), qPrintable(recorder.stopAdvice()),
		            (double(QDateTime::currentMSecsSinceEpoch()) - recorder.stoppedUtcMs()) / 1000, problems->rowCount(),
		            qPrintable(problems->data(problems->index(0, 0), problems->roleNames().key("text")).toString()));
		return said && !recorder.recording() && recorder.status() == ux::Status::Failed && problems->rowCount() == 1 && recorder.runId() == id;
	};
	// The disk is full: since the last reading that got there.
	SlowDriver::failCode = 13;
	CHECK(away(QStringLiteral("the disk is full"), "a full disk"));
	CHECK(recorder.problem() == QStringLiteral("The disk is full.") && recorder.stopAdvice().startsWith(QStringLiteral("Make room on ")));
	const auto since = recorder.stoppedUtcMs();
	const auto saved = recorder.saved();
	CHECK(await([&] { return !look.busy() && std::abs(drawn().last - since) < 2; }));
	std::printf("stopped: %d of %.0f readings drawn, %d run, \"%s\", \"%s\"\n", drawn().readings, saved, int(look.runs().size()),
	            qPrintable(run().value(QStringLiteral("title")).toString()), qPrintable(run().value(QStringLiteral("detail")).toString()));
	CHECK(look.runs().size() == 1 && !run().value(QStringLiteral("unclean")).toBool() && saved > 0 && drawn().readings == int(saved));
	// Tried again, and now it may not be written: the same stop, since the same time.
	SlowDriver::failCode = 8;
	CHECK(away(QStringLiteral("the file may not be written"), "tried again in vain") && recorder.stoppedUtcMs() == since);
	// It can be written again: the same run goes on, and nothing of it is gone from sight.
	SlowDriver::failCode = 0;
	CHECK(await([&] { return recorder.recording(); }, 15000) && recorder.runId() == id && recorder.stoppedUtcMs() == 0 && recorder.problem().isEmpty());
	CHECK(problems->rowCount() == 0 && recorder.stopReason().isEmpty());
	CHECK(await([&] { return drawn().last > since + 500 && look.watchTraces().pauses().size() == 1; }));
	std::printf("it goes on: %d readings from the first one on, %d session, saved %.0f after %.0f\n", drawn().readings, run().value(QStringLiteral("sessions")).toInt(),
	            recorder.saved(), saved);
	CHECK(look.runs().size() == 1 && drawn().first == began && recorder.saved() > saved && run().value(QStringLiteral("sessions")).toInt() == 2);
	// Another program holds the file, and the device goes while it does.
	SlowDriver::failCode = 5;
	CHECK(away(QStringLiteral("another program holds the file"), "a file that is held"));
	device.listener.disconnectClient();
	CHECK(await([&] { return !session.connected() && !session.connecting(); }));
	SlowDriver::failCode = 0;
	CHECK(session.open() && await([&] { return recorder.recording(); }, 15000) && recorder.runId() == id && problems->rowCount() == 0);
	CHECK(await([&] { return look.watchTraces().pauses().size() == 2; }) && drawn().first == began && look.runs().size() == 1);
	{
		// The list is read again every three seconds, and is behind the plot until then.
		CHECK(await([&] { return run().value(QStringLiteral("breaks")).toList().size() == 2; }));
		const auto holes = run().value(QStringLiteral("breaks")).toList();
		std::printf("the list: %s; %s\n", qPrintable(run().value(QStringLiteral("title")).toString()), qPrintable(run().value(QStringLiteral("detail")).toString()));
		CHECK(holes.size() == 2 && run().value(QStringLiteral("wrongs")).toInt() == 2 && holes[0].toMap().value(QStringLiteral("wrong")).toBool() &&
		      holes[0].toMap().value(QStringLiteral("why")).toString() == QStringLiteral("the file could not be written, it was read-only") &&
		      holes[1].toMap().value(QStringLiteral("why")).toString() == QStringLiteral("another program held the file"));
		CHECK(look.watchTraces().pauses()[0].wrong && look.watchTraces().pauses()[1].why == QStringLiteral("another program held the file"));
	}
	// Told to stop, it is over, whatever was in its way; and what comes then is another run.
	SlowDriver::failCode = 13;
	CHECK(away(QStringLiteral("the disk is full"), "full once more"));
	window->setProperty("keep", false);
	CHECK(await([&] { return recorder.problem().isEmpty() && recorder.stoppedUtcMs() == 0 && problems->rowCount() == 0; }));
	// Neither the program nor the computer stopped, and the file cannot say what did: what it knows is until when it goes.
	CHECK(await([&] { return run().value(QStringLiteral("unclean")).toBool(); }, 2000));
	std::printf("told to stop then: \"%s\"\n", qPrintable(run().value(QStringLiteral("detail")).toString()));
	// The last reading that is in the file, which the plot reads a moment later: at 19:37:59 the two said another minute.
	const auto last = [&] { return run().value(QStringLiteral("endUtcMs")).toDouble(); };
	CHECK(await([&] { return std::abs(last() - drawn().last) < 5; }));
	const auto end = last();
	CHECK(run().value(QStringLiteral("detail")).toString().startsWith(QStringLiteral("Cut short: nothing was written after %1. ")
	                                                                      .arg(QDateTime::fromMSecsSinceEpoch(qint64(end)).toString(QStringLiteral("HH:mm")))));
	SlowDriver::failCode = 0;
	window->setProperty("keep", true);
	CHECK(await([&] { return recorder.recording() && recorder.runId() != id; }));
	window->setProperty("keep", false);
	CHECK(await([&] { return !recorder.recording(); }));
	// The file says why each connection of the run began, to whoever reads it.
	QStringList reasons;
	{
		rec::HistoryReader reader;
		QObject consumer;
		rec::HistoryRequest request;
		request.folder = QFileInfo(folder).canonicalFilePath();
		request.file = QStringLiteral("stops.sqlite");
		request.mode = rec::HistoryRequest::Mode::Catalog;
		bool done = false;
		CHECK(reader.submit(&consumer, request, [&](rec::HistoryResult result) {
			for (const auto& each : std::as_const(result.runs))
				if (each.runId == id)
					reasons.prepend(each.reason);
			done = true;
		}));
		CHECK(await([&] { return done; }));
	}
	std::printf("why its sessions began: %s\n", qPrintable(reasons.join(QStringLiteral(", "))));
	CHECK(reasons == QStringList({QStringLiteral("admission"), QStringLiteral("stopped:readonly"), QStringLiteral("stopped:locked")}));
}
// The disk is full, and a person makes room by moving the recording away: what comes then is in a file of its own, and is a
// run of its own from its first reading on. It had begun with the old one's start.
void movedAway(const QString& root)
{
	CHECK(SlowDriver::plugin() != nullptr);
	QSqlDatabase::registerSqlDriver(QStringLiteral("QSQLITE"), new QSqlDriverCreator<SlowDriver>);
	const auto folder = QFileInfo(root).canonicalFilePath(), path = QDir(folder).filePath(QStringLiteral("room.sqlite"));
	Device device;
	ux::TelemetrySession session;
	session.setPort(int(device.listener.port()));
	ux::TelemetryRecorder recorder;
	recorder.setSession(&session);
	recorder.setFile(path);
	recorder.setPaths({QLatin1String(voltagePath)});
	recorder.setInterval(30);
	recorder.setActive(true);
	CHECK(session.open() && await([&] { return recorder.recording() && recorder.saved() > 3; }));
	const auto first = recorder.runId();
	SlowDriver::failCode = 13;
	CHECK(await([&] { return recorder.stoppedUtcMs() > 0; }, 15000));
	QTest::qWait(1000);
	const auto moved = QDateTime::currentMSecsSinceEpoch();
	bool gone = false;
	CHECK(await([&] { return gone = gone || QFile::rename(path, path + QStringLiteral(".old")); }));
	SlowDriver::failCode = 0;
	CHECK(await([&] { return recorder.recording() && recorder.saved() > 3; }, 15000));
	recorder.setActive(false);
	CHECK(await([&] { return !recorder.recording(); }));
	struct Listed { QString run, reason; qint64 utcMs = 0, session = 0; };
	const auto listed = [&](const QString& file) {
		std::vector<Listed> out;
		{
			auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("moved"));
			db.setDatabaseName(file);
			CHECK(db.open());
			QSqlQuery rows(db);
			CHECK(rows.exec(QStringLiteral("SELECT r.uuid,e.reason,r.utc,s.key FROM sessions s JOIN runs r ON r.id=s.run JOIN events e ON e.run=s.run AND e.session=s.key AND e.kind='session'")));
			while (rows.next())
				out.push_back({rows.value(0).toString(), rows.value(1).toString(), rows.value(2).toLongLong(), rows.value(3).toLongLong()});
		}
		QSqlDatabase::removeDatabase(QStringLiteral("moved"));
		return out;
	};
	const auto before = listed(path + QStringLiteral(".old")), after = listed(path);
	CHECK(before.size() == 1 && before[0].run == first && after.size() == 1);
	std::printf("moved away: the new file has %s, session %lld, \"%s\", begun %lld ms after\n", after[0].run == first ? "THE OLD RUN" : "another run", after[0].session,
	            qPrintable(after[0].reason), after[0].utcMs - moved);
	CHECK(after[0].run != first && recorder.runId() == after[0].run && after[0].session == 1 && after[0].reason == QStringLiteral("admission") && after[0].utcMs >= moved);
}
// A break has the reason it began with, though a session that brought nothing lies in it: the disk was full, and the
// connection went before the first reading after that. A stop comes before a lost connection; and that it may be another
// device since is said where any of them says so.
void reasonsOfABreak(const QString& root)
{
	const auto folder = QFileInfo(root).canonicalFilePath(), file = QStringLiteral("reasons.sqlite");
	Writer run(folder, file, 0, 2, QStringLiteral("Run"));
	CHECK(run.starts() && run.reads(10));
	const auto begins = [&run](const char* why, const char* connection, int readings) {
		run.session.reason = QLatin1String(why);
		run.session.nativeSession = QLatin1String(connection);
		run.sequence += 20;
		return run.begins() && (!readings || run.reads(readings));
	};
	CHECK(begins("stopped:full", "1", 0) && begins("connection", "1", 10));
	CHECK(begins("connection", "1", 0) && begins("stopped:locked", "1", 0) && begins("connection", "1", 10));
	CHECK(begins("connection", "2", 0) && begins("values", "2", 10) && run.ends());
	ManyTraces traces(folder);
	CHECK(traces.open(file) && traces.settled() && traces.runs().size() == 1 && traces.add(Writer::number).isEmpty() && traces.settled());
	const auto entry = traces.runs()[0].toMap();
	const auto breaks = entry.value(QStringLiteral("breaks")).toList();
	const auto& pauses = traces.watchTraces().pauses();
	const std::pair<const char*, bool> wanted[] = {{"the disk was full", true}, {"another program held the file", true},
	                                               {"no connection; the device says no ID, so it may be another one since", false}};
	CHECK(breaks.size() == 3 && pauses.size() == 3);
	bool good = true;
	for (int i = 0; i < 3; ++i) {
		const auto one = breaks[i].toMap();
		const auto& band = pauses[std::size_t(i)];
		std::printf("a break: \"%s\"%s; its band: \"%s\"%s\n", qPrintable(one.value(QStringLiteral("why")).toString()), one.value(QStringLiteral("wrong")).toBool() ? ", wrong" : "",
		            qPrintable(band.why), band.wrong ? ", wrong" : "");
		good = good && one.value(QStringLiteral("why")).toString() == QLatin1String(wanted[i].first) && one.value(QStringLiteral("wrong")).toBool() == wanted[i].second &&
		       band.why == QLatin1String(wanted[i].first) && band.wrong == wanted[i].second;
	}
	CHECK(good && entry.value(QStringLiteral("wrongs")).toInt() == 2);
}
// Two devices without an ID, the connection opened by the program itself and not by the session: at which address nobody
// has said, so what is connected next is another run, though it may be the same place. On one connection it is one run.
void namelessByHand(const QString& root)
{
	Device one(nullptr), other(nullptr);
	ux::TelemetrySession session;
	ux::TelemetryRecorder recorder;
	recorder.setSession(&session);
	recorder.setFile(QDir(QFileInfo(root).canonicalFilePath()).filePath(QStringLiteral("by-hand.sqlite")));
	recorder.setPaths({QLatin1String(voltagePath)});
	recorder.setInterval(100);
	recorder.setActive(true);
	QStringList runs;
	for (auto* device : {&one, &other, &one}) {
		CHECK(session.connection()->connectTcpReference(QStringLiteral("127.0.0.1"), device->listener.port()));
		CHECK(await([&] { return recorder.recording() && recorder.saved() > 3; }, 20000));
		runs << recorder.runId();
		recorder.setPaths({QLatin1String(voltagePath), QLatin1String(modePath)});
		const auto saved = recorder.saved();
		CHECK(await([&] { return recorder.recording() && recorder.saved() > saved + 3; }, 20000) && recorder.runId() == runs.last());
		recorder.setPaths({QLatin1String(voltagePath)});
		// Between two requests: one that is under way would have to be settled at the same address.
		bool gone = false;
		CHECK(await([&] {
			if (!gone && !session.connection()->busy()) {
				gone = true;
				session.connection()->disconnect();
			}
			return gone && !session.connected() && !recorder.recording();
		}));
	}
	std::printf("three connections made by hand: %d runs\n", int(QSet<QString>(runs.cbegin(), runs.cend()).size()));
	CHECK(runs.removeDuplicates() == 0);
	// Opened by the session at one place, and then by hand at another: that is not the place it knows.
	session.setPort(int(one.listener.port()));
	CHECK(session.open() && await([&] { return recorder.recording() && recorder.saved() > 3; }, 20000));
	const auto opened = recorder.runId();
	bool gone = false;
	CHECK(await([&] {
		if (!gone && !session.connection()->busy()) {
			gone = true;
			session.close();
		}
		return gone && !session.connected() && !recorder.recording();
	}));
	CHECK(session.connection()->connectTcpReference(QStringLiteral("127.0.0.1"), other.listener.port()) &&
	      await([&] { return recorder.recording() && recorder.saved() > 3; }, 20000));
	std::printf("opened at one place and by hand at another: %s\n", recorder.runId() == opened ? "THE SAME RUN" : "two runs");
	CHECK(recorder.runId() != opened);
	recorder.setActive(false);
}
// A device that says no ID is taken for the one from before the break at the same address and with the same description,
// for else all before it would be gone from the plot; that it may be another is said wherever the break is, and each
// connection is a session of its own in the file. At another address, or once an ID is said, it is another run.
void nameless(const QString& root)
{
	const auto folder = QFileInfo(root).canonicalFilePath();
	auto device = std::make_unique<Device>(nullptr);
	const auto port = device->listener.port();
	ux::TelemetrySession session;
	session.setPort(int(port));
	ux::TelemetryRecorder recorder;
	recorder.setSession(&session);
	recorder.setFile(QDir(folder).filePath(QStringLiteral("nameless.sqlite")));
	recorder.setPaths({QLatin1String(voltagePath)});
	recorder.setInterval(30);
	recorder.setActive(true);
	ux::TelemetryHistory past;
	past.setRecorder(&recorder);
	ux::TelemetryHistoryTraces look;
	look.setHistory(&past);
	look.setPaths({QLatin1String(voltagePath)});
	const auto connects = [&] { return session.open() && await([&] { return recorder.recording() && recorder.saved() > 3; }, 20000); };
	const auto goes = [&] {
		session.close();
		return await([&] { return !session.connected() && !session.connecting() && !recorder.recording(); });
	};
	const auto run = [&] { return look.runs().value(0).toMap(); };
	const auto why = [&] {
		const auto breaks = run().value(QStringLiteral("breaks")).toList();
		return breaks.isEmpty() ? QString() : breaks.last().toMap().value(QStringLiteral("why")).toString();
	};
	const auto unsure = QStringLiteral("no connection; the device says no ID, so it may be another one since");
	CHECK(connects());
	const auto first = recorder.runId();
	CHECK(goes() && connects() && recorder.runId() == first);
	CHECK(await([&] { return why() == unsure && look.watchTraces().pauses().size() == 1; }));
	std::printf("the same place: \"%s\"\n%s\n", qPrintable(run().value(QStringLiteral("detail")).toString()), qPrintable(run().value(QStringLiteral("tooltip")).toString()));
	CHECK(look.watchTraces().pauses()[0].why == unsure && !look.watchTraces().pauses()[0].wrong);
	CHECK(run().value(QStringLiteral("detail")).toString().endsWith(QStringLiteral(": ") + unsure));
	// Another choice of values on the same connection says nothing of the device, and is no break of its own.
	recorder.setPaths({QLatin1String(voltagePath), QLatin1String(modePath)});
	CHECK(await([&] { return run().value(QStringLiteral("sessions")).toInt() == 3; }, 15000) && recorder.runId() == first);
	CHECK(holeAtChange(recorder.filePath()) > 250 ? why() == QStringLiteral("other values were chosen") || why() == unsure
	                                              : run().value(QStringLiteral("breaks")).toList().size() == 1 && look.watchTraces().pauses().size() == 1);
	// The same firmware somewhere else.
	Device other(nullptr);
	CHECK(goes());
	session.setPort(int(other.listener.port()));
	CHECK(connects());
	std::printf("another place: %s run\n", recorder.runId() == first ? "THE SAME" : "another");
	CHECK(recorder.runId() != first);
	// Where it was, and now it says who it is.
	CHECK(goes());
	session.setPort(int(port));
	CHECK(connects());
	const auto third = recorder.runId();
	device.reset();
	CHECK(await([&] { return !session.connected() && !recorder.recording(); }));
	device = std::make_unique<Device>("REC-0007", port);
	CHECK(connects() && recorder.runId() != third);
	// And one that says it is the same wherever it is: nothing is in doubt.
	const auto fourth = recorder.runId();
	CHECK(goes());
	device = std::make_unique<Device>("REC-0007", quint16(0));
	session.setPort(int(device->listener.port()));
	CHECK(connects() && recorder.runId() == fourth);
	CHECK(await([&] { return why() == QStringLiteral("no connection"); }));
	recorder.setActive(false);
	CHECK(await([&] { return !recorder.recording(); }));
}
// Another program records into the file: its run is the newest and is still going on, is followed as one's own, and is
// said to be another's. Ended by it, it has an end; its program gone without one, it was cut short.
void recordedElsewhere(const QString& root)
{
	const auto folder = QFileInfo(root).canonicalFilePath(), file = QStringLiteral("elsewhere.sqlite");
	Writer before(folder, file, 0, 2, QStringLiteral("Run"));
	CHECK(before.starts() && before.reads(20) && before.ends());
	for (const bool ends : {true, false}) {
		QProcess other;
		// The second one's run begins later than the first one's: it is the newest.
		other.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--writer"), folder, file, ends ? QStringLiteral("24") : QStringLiteral("48")});
		CHECK(other.waitForStarted() && await([&] { return other.canReadLine(); }, 30000));
		ux::TelemetryHistory past;
		ux::TelemetryHistoryTraces look;
		look.setHistory(&past);
		look.setPaths({Writer::number});
		past.setFile(QDir(folder).filePath(file));
		const auto run = [&] { return look.runs().value(0).toMap(); };
		CHECK(await([&] { return run().value(QStringLiteral("elsewhere")).toBool() && look.writing() && look.watchTraces().count(Writer::number) > 0; }, 30000));
		const auto drawn = look.watchTraces().count(Writer::number);
		const bool grows = await([&] { return look.watchTraces().count(Writer::number) > drawn + 5; }, 10000);
		std::printf("another program is at it: \"%s\", \"%s\", %s\n", qPrintable(run().value(QStringLiteral("title")).toString()),
		            qPrintable(run().value(QStringLiteral("detail")).toString()), grows ? "it grows" : "IT STANDS STILL");
		CHECK(grows && run().value(QStringLiteral("title")).toString().endsWith(QStringLiteral(" to now")) &&
		      run().value(QStringLiteral("detail")).toString() == QStringLiteral("Another program is recording it") && !run().value(QStringLiteral("unclean")).toBool());
		if (ends)
			other.closeWriteChannel();
		else
			other.kill();
		CHECK(other.waitForFinished(30000));
		CHECK(await([&] { return !look.writing() && !run().value(QStringLiteral("elsewhere")).toBool(); }, 15000));
		std::printf("  and then: \"%s\", \"%s\"\n", qPrintable(run().value(QStringLiteral("title")).toString()), qPrintable(run().value(QStringLiteral("detail")).toString()));
		CHECK(run().value(QStringLiteral("unclean")).toBool() == !ends &&
		      run().value(QStringLiteral("detail")).toString().startsWith(QStringLiteral("Cut short: nothing was written after ")) == !ends);
	}
}
// The other program: a reading every 50 ms until nobody speaks to it any more.
int writesElsewhere(const QString& folder, const QString& file, int hour)
{
	Writer run(folder, file, hour, 2, QStringLiteral("Run"));
	if (!run.starts() || !run.reads(5))
		return 1;
	std::printf("writing\n");
	std::atomic<bool> over = false;
	std::thread hears([&over] {
		while (std::getchar() != EOF) {}
		over = true;
	});
	while (!over && run.reads(1))
		QTest::qWait(50);
	hears.join();
	return run.ends() ? 0 : 1;
}
// What a plot of one's own (TelemetryHistoryTraces) declares is drawn of every run that has it, a run
// that comes while every run is shown included. What a person takes off stays off, in whatever run is
// shown then, until it is put on again or other values are declared; and a saved choice brings what
// was saved, not the rest of the declared.
void declaredAndTaken(const QString& root)
{
	const auto folder = QFileInfo(root).canonicalFilePath(), file = QStringLiteral("declared.sqlite");
	const auto third = QStringLiteral("load/V0003"); // the later runs have it
	const auto written = [&](int hour, int numbers) {
		Writer run(folder, file, hour, numbers, QStringLiteral("Run"));
		return run.starts() && run.reads(10) && run.ends();
	};
	CHECK(written(0, 2) && written(1, 4));
	ux::TelemetryHistory history;
	history.setFile(folder + u'/' + file);
	ux::TelemetryHistoryTraces look;
	look.setHistory(&history);
	look.setPaths({Writer::number, Writer::state, third});
	bool good = true;
	const auto draws = [&](const char* what, QStringList want) {
		const auto drawn = [&] {
			auto now = look.watchTraces().plotted();
			now.sort();
			return now;
		};
		want.sort();
		// Everything asked for has come, and what is told of it was heard.
		bool right = await([&] { return !look.runs().isEmpty() && !look.busy() && !look.loading(); });
		QCoreApplication::processEvents();
		right = right && drawn() == want;
		std::printf("%s: %s, %s\n", what, qPrintable(drawn().join(QStringLiteral(", "))), right ? "as it should be" : "NOT RIGHT");
		good = good && right;
	};
	const QStringList all{Writer::number, Writer::state, third}, two{Writer::number, Writer::state}, one{Writer::number};
	draws("the later run", all);
	CHECK(look.selectRun(1));
	draws("the first run, without the third", two);
	CHECK(look.selectRun(0));
	draws("the later run again", all);
	// Taken off, here and in every run shown after.
	look.remove(third);
	draws("the third taken off", two);
	look.refresh();
	draws("the runs read again", two);
	CHECK(look.selectRun(1));
	look.remove(Writer::state);
	draws("the state taken off the first run", one);
	const auto saved = look.capture();
	CHECK(look.selectRun(0));
	draws("the later run, two taken off", one);
	CHECK(look.add(Writer::state).isEmpty() && look.selectRun(1));
	draws("the state put on again", two);
	CHECK(look.selectRun(0));
	draws("and still on", two);
	// A saved choice of one value.
	look.setPaths({});
	look.setPaths(all);
	draws("declared anew", all);
	CHECK(look.restore(saved));
	draws("a saved choice of one value", one);
	CHECK(look.selectRun(0));
	draws("another run after it", one);
	// The one that is left is not in every run: the plot is empty there, and stays so.
	look.setPaths({});
	look.setPaths(all);
	draws("declared once more", all);
	look.remove(Writer::state);
	look.remove(Writer::number);
	draws("the third alone", {third});
	CHECK(look.selectRun(1));
	draws("the first run, which has only what was taken off", {});
	CHECK(look.selectRun(0));
	draws("the third alone again", {third});
	// Nothing is left: no run brings any of it back, nor does every run.
	look.remove(third);
	draws("all taken off", {});
	CHECK(look.selectRun(1));
	draws("all taken off, the first run", {});
	CHECK(look.selectAllRuns());
	draws("all taken off, every run", {});
	CHECK(look.selectRun(0) && look.add(Writer::number).isEmpty() && look.selectRun(1));
	draws("one put on again", one);
	// Every run, and a value that comes with a new one.
	const auto later = QStringLiteral("later.sqlite");
	Writer before(folder, later, 0, 2, QStringLiteral("Run")), after(folder, later, 1, 4, QStringLiteral("Run")), last(folder, later, 2, 4, QStringLiteral("Run"));
	CHECK(before.starts() && before.reads(10) && before.ends());
	history.setFile(folder + u'/' + later);
	CHECK(await([&] { return look.databasePath().endsWith(later) && look.runs().size() == 1; }));
	draws("another file", two);
	CHECK(look.selectAllRuns());
	draws("every run", two);
	CHECK(after.starts() && after.reads(10) && after.ends());
	look.refresh();
	draws("every run, the third in a new one", all);
	look.remove(third);
	CHECK(last.starts() && last.reads(10) && last.ends());
	look.refresh();
	draws("every run, the third taken off", two);
	CHECK(good);
}
// The words of the plot of a page of QML: a file that is no recording, and readings that fail.
void saysWhy(const ManyValues& of)
{
	const auto path = QDir(of.folder).filePath(few), away = path + QStringLiteral(".away");
	const auto damaged = QDir(of.folder).filePath(QStringLiteral("damaged.sqlite"));
	{
		QFile file(damaged);
		CHECK(file.open(QIODevice::WriteOnly) && file.write(QByteArray(8192, 'x')) == 8192);
	}
	QQmlApplicationEngine engine;
	engine.setInitialProperties({{QStringLiteral("path"), damaged}});
	engine.loadData(R"(
import QtQuick
import Telemetry
import Telemetry.Recording
TelemetryWindow {
    id: window
    width: 900; height: 420; visible: true
    property string path
    property list<string> shown
    property TelemetryHistory past: TelemetryHistory { id: past; file: window.path }
    TelemetryHistoryPlot { objectName: "plot"; anchors.fill: parent; history: past; paths: window.shown }
}
)", QUrl(QStringLiteral("qrc:/why.qml")));
	CHECK(engine.rootObjects().size() == 1);
	auto* window = engine.rootObjects().first();
	auto* plot = window->findChild<QQuickItem*>(QStringLiteral("plot"));
	CHECK(plot);
	// Every text in sight over the graph.
	const std::function<QStringList(QQuickItem*)> texts = [&](QQuickItem* item) {
		QStringList all;
		if (!item->isVisible())
			return all;
		if (const auto text = item->property("text").toString(); !text.isEmpty())
			all << text;
		for (auto* child : item->childItems())
			all += texts(child);
		return all;
	};
	const auto says = [&] {
		const auto why = plot->property("problem").toString();
		return !why.isEmpty() && texts(plot).contains(why);
	};
	const auto one = [&](const char* what, bool want) {
		const bool right = await([&] { return says() == want && (want || !texts(plot).join(u' ').contains(QStringLiteral("Reading"))); });
		std::printf("%s: \"%s\", %s\n", what, qPrintable(plot->property("problem").toString()), says() ? "said" : "not said");
		return right;
	};
	bool good = one("a file that is no recording", true);
	good = plot->property("problem").toString() == QStringLiteral("This file is not a recording.") && good;
	// Nobody records into this one, so that nothing is recorded yet is not what a person wants to know.
	const auto nowhere = QDir(of.folder).filePath(QStringLiteral("nowhere.sqlite"));
	window->setProperty("path", nowhere);
	CHECK(await([&] { return plot->property("problem").toString().isEmpty(); }));
	const auto missing = QStringLiteral("There is no file %1.").arg(nowhere);
	const bool named = await([&] { return texts(plot).contains(missing); }, 30000);
	std::printf("a file that is not there: \"%s\"\n", qPrintable(texts(plot).last()));
	good = named && good;
	window->setProperty("path", path);
	CHECK(await([&] { return plot->property("problem").toString().isEmpty() && plot->property("values").toList().size() == 1; }));
	// The reader closes a file it has not read for five seconds; until then nobody can move it.
	bool isAway = false;
	CHECK(await([&] { return isAway = isAway || QFile::rename(path, away); }, 15000));
	window->setProperty("shown", QStringList{of.one});
	good = one("readings that fail", true) && good;
	CHECK(QFile::rename(away, path));
	bool chosen = false;
	CHECK(QMetaObject::invokeMethod(plot, "selectRun", Q_RETURN_ARG(bool, chosen), Q_ARG(int, 0)) && chosen);
	good = one("the run chosen again", false) && good;
	CHECK(good);
}
} // namespace

int main(int argc, char** argv)
{
	// A run that is ended from outside has told how far it came.
	std::setvbuf(stdout, nullptr, _IONBF, 0);
	qInstallMessageHandler(messages);
	QStandardPaths::setTestModeEnabled(true);
	QCoreApplication::setOrganizationName(QStringLiteral("Telemetry checks"));
	QCoreApplication::setApplicationName(QStringLiteral("qml-recording-%1").arg(QCoreApplication::applicationPid()));
#ifndef Q_OS_WIN
	// A place where the clocks change, wherever this runs; on Windows it is the computer's own.
	if (argc > 1 && std::strcmp(argv[1], "panel-clocks") == 0)
		qputenv("TZ", "Europe/Berlin");
#endif
	QGuiApplication application(argc, argv);
	// Numbers are compared as text: "20,000", also where the computer has no language of its own.
	QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
	// Two scenarios are of a window in another style, each in a process of its own.
	const auto asked = application.arguments().value(1);
	const auto other = asked == QStringLiteral("panel-basic") ? QStringLiteral("Basic") : asked == QStringLiteral("panel-fusion") ? QStringLiteral("Fusion") : QString();
	QQuickStyle::setStyle(other.isEmpty() ? QStringLiteral("TelemetryDark") : other);
	// Not for Qt's own: a fallback that is named here is taken before Fusion.
	if (other.isEmpty())
		QQuickStyle::setFallbackStyle(QStringLiteral("Basic"));
	const auto own = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
	// Each has a folder of its own, and a process too where run.py runs them.
	const auto inFolder = [](void (*scenario)(const QString&)) {
		return [scenario] {
			const QTemporaryDir folder;
			CHECK(folder.isValid());
			scenario(folder.path());
		};
	};
	const auto ofMany = [](void (*scenario)(const ManyValues&)) {
		return [scenario] {
			const QTemporaryDir folder;
			CHECK(folder.isValid());
			scenario(ManyValues(folder.path()));
		};
	};
	const auto wholly = [](std::function<void()> scenario) {
		return [scenario = std::move(scenario)] {
			asWhole = true;
			scenario();
			asWhole = false;
		};
	};
	const std::pair<const char*, std::function<void()>> scenarios[] = {
	    {"recorder", inFolder(recording)},
	    {"alone", alone},
	    {"returns", inFolder(returns)},
	    {"unreadable", inFolder(unreadableMember)},
	    {"slow", inFolder(slowReadLast)},
	    {"again", inFolder(startedAgain)},
	    {"breaks", inFolder(breaks)},
	    {"breaks-slow", inFolder(breaksSlowly)},
	    {"silent", inFolder(silent)},
	    {"stopped", inFolder(stoppedByItself)},
	    {"nameless", inFolder(nameless)},
	    {"by-hand", inFolder(namelessByHand)},
	    {"moved", inFolder(movedAway)},
	    {"reasons", wholly(inFolder(reasonsOfABreak))},
	    {"elsewhere", inFolder(recordedElsewhere)},
	    {"back", ofMany(backAndForth)},
	    {"every-value", wholly(ofMany(everyValueOfEach))},
	    {"one", ofMany([](const ManyValues& of) { goneWhileRead(of, false); })},
	    {"all", ofMany([](const ManyValues& of) { goneWhileRead(of, true); })},
	    {"added", ofMany(addedWhileRead)},
	    {"named", ofMany(namedOnce)},
	    {"replaced", ofMany(replacedBetween)},
	    {"older", ofMany(olderThanListed)},
	    {"kept", ofMany(keptFew)},
	    {"late", ofMany(readLate)},
	    {"names", inFolder(namesOfEvery)},
	    {"laid", inFolder(laidLate)},
	    {"gained", inFolder(gainedBetween)},
	    {"declared", inFolder(declaredAndTaken)},
	    {"words", ofMany(saysNothingUntrue)},
	    {"fails", ofMany([](const ManyValues& of) { fewReadings(of); readFails(of); })},
	    {"why", ofMany([](const ManyValues& of) { fewReadings(of); saysWhy(of); })},
	    {"long", inFolder(longView)},
	    {"grown", inFolder(grownView)},
	    {"saved", inFolder(savedMeanwhile)},
	    {"lists", inFolder(listsStandStill)},
	    {"drawn", inFolder(savedAsDrawn)},
	    {"drawn-whole", wholly(inFolder(savedAsDrawn))},
	    {"looks-in-time", inFolder(looksInTime)},
	    {"looks-soon", inFolder(looksSoon)},
	    {"looks-long", inFolder(looksLong)},
	    {"looks-not", inFolder(looksNot)},
	    {"looks-flaps", inFolder(looksFlaps)},
	    {"looks-by-hand", inFolder(looksByHand)},
	    {"looks-where", inFolder(looksWhere)},
	    {"looks-other", inFolder(looksOther)},
	    {"panel-says", inFolder(panelSays)},
	    {"panel-narrow", inFolder(panelNarrow)},
	    {"panel-saves", inFolder(panelSaves)},
	    {"panel-stops", inFolder(panelStops)},
	    {"panel-days", inFolder(panelDays)},
	    {"panel-empties", inFolder(panelEmpties)},
	    {"panel-clocks", inFolder(panelClocks)},
	    {"panel-finds", inFolder(panelFinds)},
	    {"panel-laid", inFolder(panelLaid)},
	    {"panel-changes", inFolder(panelChanges)},
	    {"panel-folds", inFolder(panelFolds)},
	    {"panel-sessions", inFolder(panelSessions)},
	    {"panel-devices", inFolder(panelDevices)},
	    {"panel-basic", inFolder(panelStyles)},
	    {"panel-fusion", inFolder(panelStyles)},
	    {"slowfile", inFolder(slowFile)},
	    {"followed", inFolder(followedLong)},
	    {"days", inFolder(days)},
	    {"uneven", wholly(inFolder(uneven))},
	    {"others", wholly(inFolder(otherValues))},
	    {"unanswered", wholly(inFolder(unanswered))},
	    {"every", wholly(inFolder(everyValue))},
	    {"taken-back", wholly(inFolder(breakTakenBack))},
	    {"agree", wholly(inFolder(graphAndTableAgree))},
	    {"back-whole", wholly(ofMany(backAndForth))},
	    {"replaced-whole", wholly(ofMany(replacedBetween))},
	    {"older-whole", wholly(ofMany(olderThanListed))},
	    {"kept-whole", wholly(ofMany(keptFew))},
	    {"late-whole", wholly(ofMany(readLate))},
	    {"gained-whole", wholly(inFolder(gainedBetween))},
	    {"fails-whole", wholly(ofMany([](const ManyValues& of) { fewReadings(of); readFails(of); }))},
	};
	if (const auto given = application.arguments(); given.value(1) == QStringLiteral("--writer"))
		return writesElsewhere(given.value(2), given.value(3), given.value(4).toInt());
	// One by its name; all of them, one after the other, without one; --list says the names.
	const auto only = application.arguments().value(1);
	int ran = 0;
	for (const auto& [name, scenario] : scenarios) {
		if (only == QStringLiteral("--list")) {
			std::printf("%s\n", name);
			continue;
		}
		if (!only.isEmpty() && only != QLatin1String(name))
			continue;
		++ran;
		scenario();
	}
	if (only == QStringLiteral("--list"))
		return 0;
	if (!ran) {
		std::printf("no scenario is called %s\n", qPrintable(only));
		return 2;
	}
	QDir(own).removeRecursively();
	std::printf("Qml recording checks=%u warnings=%u\n", checks, warnings);
	return warnings == 0 ? 0 : 1;
}
