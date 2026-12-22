// A recording made and shown from QML (DQ-1f), over a device served in this process
// by the SDK's DeviceListener: what is kept and how often, the device gone and
// back, other values, another file, a file that is none, two writers, the run
// followed as it is written, and the recording read back by itself. MIT.
#include <Telemetry/Recording/RecordedTraces.hpp>
#include <Telemetry/Recording/RecordedValues.hpp>
#include <Telemetry/Recording/RecordingHistory.hpp>
#include <Telemetry/Recording/RecordingStore.hpp>
#include <Telemetry/Recording/TelemetryHistory.hpp>
#include <Telemetry/TelemetryField.hpp>
#include <integration/qt/DeviceListener.hpp>
#include <integration/tcp/DeviceServer.hpp>
#include <integration/telemetry/v3/IdentityFile.hpp>
#include <telemetry/Telemetry.hpp>
#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFileInfo>
#include <QtCore/QStandardPaths>
#include <QtCore/QUuid>
#include <QtCore/QTemporaryDir>
#include <QtGui/QGuiApplication>
#include <QtQml/QQmlApplicationEngine>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtQuickControls2/QQuickStyle>
#include <QtTest/QTest>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <array>
#include <functional>
#include <memory>
#include <optional>

namespace ux = telemetry::ux;
namespace qt = telemetry::integration::qt;
namespace tcp = telemetry::integration::tcp;
namespace rec = telemetry::recording;

namespace {
unsigned checks = 0, warnings = 0;

// What the recorder and the history say when a check fails.
std::function<void()> state;

void check(bool ok, int line, const char* what)
{
	++checks;
	if (!ok) {
		if (state)
			state();
		std::fprintf(stderr, "Qml recording check %u failed at line %d: %s\n", checks, line, what);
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

enum class Mode : std::uint8_t { Idle, Run };
float voltage = 230;
std::uint64_t counter = 9007199254740993ULL;
Mode mode = Mode::Idle;

constexpr telemetry::Model model{
    telemetry::group("measure", telemetry::field("Voltage", voltage).unit("V").range(0, 300), telemetry::field("Counter", counter)),
    telemetry::group("device", telemetry::field("Mode", mode))};

struct Device {
	resource::telemetry::v3::IdentityFile identity;
	tcp::DeviceServer<model, {.rxBytes = 4096, .txBytes = 8192, .files = 1, .pushFields = 8}> server{
	    resource::file(telemetry::protocol::identity::path, identity)};
	qt::DeviceListener listener{server};

	explicit Device(const char* serial = "REC-0001", quint16 port = 0)
	{
		CHECK(identity.set(serial, "Bench", "Test device", "1.0"));
		CHECK(server.fault() == tcp::DeviceServerFault::None && listener.listen(port));
	}
};

constexpr auto voltagePath = "measure/Voltage", counterPath = "measure/Counter", modePath = "device/Mode";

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

	// The sessions of the file, a run's one after another: exactly so many, and
	// no more a while later.
	const auto holds = [&](int sessions) {
		if (!await([&] { return past.runs().size() >= sessions; }))
			return false;
		QTest::qWait(400);
		past.refresh();
		QTest::qWait(400);
		return past.runs().size() == sessions;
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
	CHECK(holds(2));
	const auto again = recorder.saved();
	CHECK(await([&] { return recorder.saved() > again + 2; }));
	// Other values from now on: the run again goes on, with them.
	window->setProperty("kept", QStringList({QLatin1String(voltagePath), QLatin1String(counterPath)}));
	CHECK(await([&] { return recorder.recording() && recorder.saved() > again + 8; }) && recorder.runId() == run);
	CHECK(holds(3));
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
	CHECK(await([&] { return store.progress().state == rec::RecordingStore::State::Recording; }));
	const auto read = [&](qint64 sequence, bool value) {
		ux::WatchFrame frame;
		frame.sequence = sequence;
		frame.startedNs = 200 + sequence * 10;
		frame.completed = {frame.startedNs + 5, 2000};
		frame.native.value = 0;
		frame.operation = ux::WatchOperation::FieldRead;
		frame.phase = ux::WatchCompletionPhase::Current;
		frame.count = 1;
		frame.rows[0].field = 7;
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
	CHECK(store.stop() && await([&] { return store.progress().state != rec::RecordingStore::State::Draining; }));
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
	CHECK(await([&] { return store.progress().state == rec::RecordingStore::State::Recording; }));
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
	CHECK(store.stop() && await([&] { return store.progress().state != rec::RecordingStore::State::Draining; }));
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
} // namespace

int main(int argc, char** argv)
{
	qInstallMessageHandler(messages);
	QStandardPaths::setTestModeEnabled(true);
	QCoreApplication::setOrganizationName(QStringLiteral("Telemetry checks"));
	QCoreApplication::setApplicationName(QStringLiteral("qml-recording-%1").arg(QCoreApplication::applicationPid()));
	QGuiApplication application(argc, argv);
	QQuickStyle::setStyle(QStringLiteral("TelemetryDark"));
	QQuickStyle::setFallbackStyle(QStringLiteral("Basic"));
	const auto own = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
	{
		QTemporaryDir folder;
		CHECK(folder.isValid());
		recording(folder.path());
	}
	alone();
	{
		QTemporaryDir folder;
		CHECK(folder.isValid());
		unreadableMember(folder.path());
	}
	{
		QTemporaryDir folder;
		CHECK(folder.isValid());
		slowReadLast(folder.path());
	}
	QDir(own).removeRecursively();
	std::printf("Qml recording checks=%u warnings=%u\n", checks, warnings);
	return warnings == 0 ? 0 : 1;
}
