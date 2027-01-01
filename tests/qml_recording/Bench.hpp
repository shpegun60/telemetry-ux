// What the scenarios of a recording stand on: a check that says where it failed, waits that say how long they took, a device
// served in this process, a disk that is slow or fails, and a program that writes a recording. MIT.
#pragma once
#include <Telemetry/Recording/RecordingStore.hpp>
#include <integration/qt/DeviceListener.hpp>
#include <integration/tcp/DeviceServer.hpp>
#include <integration/telemetry/v3/IdentityFile.hpp>
#include <telemetry/Telemetry.hpp>
#include <QtCore/QCoreApplication>
#include <QtCore/QElapsedTimer>
#include <QtCore/QLibraryInfo>
#include <QtCore/QMetaEnum>
#include <QtCore/QPluginLoader>
#include <QtCore/QThread>
#include <QtCore/QUuid>
#include <QtSql/QSqlDriver>
#include <QtSql/QSqlDriverPlugin>
#include <QtSql/QSqlError>
#include <QtTest/QTest>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <memory>
#include <source_location>

namespace qt = telemetry::integration::qt;
namespace tcp = telemetry::integration::tcp;
namespace rec = telemetry::recording;

namespace bench {
inline unsigned checks = 0, warnings = 0;

// What the recorder and the history say when a check fails.
inline std::function<void()> state;

inline void check(bool ok, int line, const char* what)
{
	++checks;
	if (!ok) {
		if (state)
			state();
		std::fprintf(stderr, "Qml recording check %u failed at line %d: %s\n", checks, line, what);
		// Not exit(): a recording's thread may be at work, and what it works with would be
		// taken away under it. The program crashed there, and hung.
		std::fflush(nullptr);
		std::_Exit(1);
	}
}
#define CHECK(...) check(bool(__VA_ARGS__), __LINE__, #__VA_ARGS__)

inline void messages(QtMsgType type, const QMessageLogContext&, const QString& text)
{
	if (type != QtDebugMsg && type != QtInfoMsg)
		++warnings;
	std::fprintf(stderr, "Qt: %s\n", qPrintable(text));
}

// A wait longer than this one tells of itself: a log then says where the time of a slow machine went.
inline constexpr qint64 longWait = 3000;

inline bool await(const std::function<bool()>& done, int milliseconds = 10000, std::source_location at = std::source_location::current())
{
	QElapsedTimer clock;
	clock.start();
	while (!done() && clock.elapsed() < milliseconds)
		QTest::qWait(5);
	const auto waited = clock.elapsed();
	const bool good = done();
	if (!good || waited > longWait)
		std::printf("line %u: %s after %lld ms\n", unsigned(at.line()), good ? "there" : "given up", waited);
	return good;
}

// A recording is waited for as long as it works, and says every ten seconds what it is at: how
// long it takes is the machine's affair, and run.py ends a scenario that hangs. One that has
// ended without getting there is waited for no longer, and says why.
inline bool waits(const rec::RecordingStore& store, const std::function<bool(const rec::RecordingStore::Progress&)>& there,
           const std::source_location& at)
{
	using State = rec::RecordingStore::State;
	QElapsedTimer clock;
	clock.start();
	for (qint64 next = 10000;;) {
		const auto now = store.progress();
		const bool good = there(now), over = now.state == State::Idle || now.state == State::Finished || now.state == State::Failed;
		const auto waited = clock.elapsed();
		if ((good && waited > longWait) || (!good && (over || waited >= next))) {
			std::printf("line %u: the recording is %s after %lld ms, accepted %lld, committed %lld, waiting %lld, locked for %lld ms, error '%s' %s\n",
			            unsigned(at.line()), QMetaEnum::fromType<State>().valueToKey(int(now.state)), waited, now.accepted, now.committed,
			            qint64(now.queuedItems), now.lockedMs, qPrintable(now.error), qPrintable(now.sqlErrorCode));
			next = waited + 10000;
		}
		if (good || over)
			return good;
		QTest::qWait(5);
	}
}
inline bool reaches(const rec::RecordingStore& store, rec::RecordingStore::State state,
             std::source_location at = std::source_location::current())
{
	return waits(store, [state](const auto& now) { return now.state == state; }, at);
}
// All that was given to it is in the file.
inline bool written(const rec::RecordingStore& store, std::source_location at = std::source_location::current())
{
	return waits(store, [](const auto& now) { return now.committed == now.accepted; }, at);
}

enum class Mode : std::uint8_t { Idle, Run };
inline float voltage = 230;
inline std::uint64_t counter = 9007199254740993ULL;
inline Mode mode = Mode::Idle;

inline constexpr telemetry::Model model{
    telemetry::group("measure", telemetry::field("Voltage", voltage).unit("V").range(0, 300), telemetry::field("Counter", counter)),
    telemetry::group("device", telemetry::field("Mode", mode))};

struct Device {
	resource::telemetry::v3::IdentityFile identity;
	tcp::DeviceServer<model, {.rxBytes = 4096, .txBytes = 8192, .files = 1, .pushFields = 8}> server{
	    resource::file(telemetry::protocol::identity::path, identity)};
	qt::DeviceListener listener{server};

	// Without a serial it is a device that says nothing of who it is.
	explicit Device(const char* serial = "REC-0001", quint16 port = 0)
	{
		CHECK(!serial || identity.set(serial, "Bench", "Test device", "1.0"));
		CHECK(server.fault() == tcp::DeviceServerFault::None && listener.listen(port));
	}
};

inline constexpr auto voltagePath = "measure/Voltage", counterPath = "measure/Counter", modePath = "device/Mode";

// SQLite for every connection of this program, slow for the reader of the history alone: each of its reads
// waits before it begins, as from a slow disk or over a network.
class SlowDriver final : public QSqlDriver {
public:
	static inline std::atomic<unsigned> waitMs = 0;
	static inline std::atomic<int> asked = 0; // reads of the history since the start
	SlowDriver() : real_(plugin()->create(QStringLiteral("QSQLITE"))) {}
	static QSqlDriverPlugin* plugin()
	{
		static QPluginLoader file(QLibraryInfo::path(QLibraryInfo::PluginsPath) + QStringLiteral("/sqldrivers/qsqlite"));
		return qobject_cast<QSqlDriverPlugin*>(file.instance());
	}
	bool hasFeature(DriverFeature feature) const override { return real_->hasFeature(feature); }
	bool open(const QString& database, const QString& user, const QString& password, const QString& host, int port, const QString& options) override
	{
		const bool good = real_->open(database, user, password, host, port, options);
		setOpen(good);
		setOpenError(!good);
		setLastError(real_->lastError());
		return good;
	}
	void close() override
	{
		real_->close();
		setOpen(false);
	}
	QSqlResult* createResult() const override { return real_->createResult(); }
	bool beginTransaction() override
	{
		if (QThread::currentThread()->objectName() == QStringLiteral("history-reader")) {
			++asked;
			QThread::msleep(waitMs);
		}
		return real_->beginTransaction();
	}
	// Whoever writes finds the disk so: SQLite's code of the failure, 0 for none.
	static inline std::atomic<int> failCode = 0;
	bool commitTransaction() override
	{
		const auto name = QThread::currentThread()->objectName();
		if (!failCode || name == QStringLiteral("history-reader") || QThread::currentThread() == qApp->thread())
			return real_->commitTransaction();
		(void)real_->rollbackTransaction();
		setLastError(QSqlError(QStringLiteral("SQLite says"), QStringLiteral("what it is"), QSqlError::TransactionError, QString::number(failCode)));
		return false;
	}
	bool rollbackTransaction() override { return real_->rollbackTransaction(); }
	QVariant handle() const override { return real_->handle(); }

private:
	std::unique_ptr<QSqlDriver> real_;
};
// A run written step by step, as a program beside this one writes it: numbers, load/V0000 and on,
// and a state with a name of its own for its code 1.
struct Writer {
	rec::RecordingStore store;
	rec::RecordingContext context;
	rec::RecordedSession session;
	qint64 sequence = 0;
	static inline const QString number = QStringLiteral("load/V0001"), state = QStringLiteral("load/Mode");

	Writer(const QString& folder, const QString& file, int hour, int numbers, const QString& name)
	{
		session.key = 1;
		session.nativeSession = session.admission = QStringLiteral("1");
		session.fingerprint = QByteArray(8, 's');
		session.monotonicNs = 1000;
		for (int i = 0; i < numbers; ++i)
			session.fields.push_back({quint64(i), QStringLiteral("load/V%1").arg(i, 4, 10, QChar(u'0')), rec::RecordedScalar::F32, false});
		session.fields.push_back({quint64(numbers), state, rec::RecordedScalar::U8, true,
		                          {{QByteArray(1, 0), QStringLiteral("Idle")}, {QByteArray(1, 1), name}}, true});
		for (auto& field : session.fields)
			field.endpoint = quint32(field.id);
		context.folder = folder;
		context.file = file;
		context.runId = QUuid::createUuid().toString(QUuid::WithoutBraces);
		context.sourceId = QStringLiteral("local_1");
		context.sourceConfidence = QStringLiteral("connection-local");
		context.startedUtcMs = session.utcMs = 1'763'200'000'000 + hour * 3'600'000LL;
		context.monotonicOriginNs = 1000;
		context.initialSession = session;
	}
	bool starts() { return store.start(context) && reaches(store, rec::RecordingStore::State::Recording); }
	bool ends() { return store.stop() && reaches(store, rec::RecordingStore::State::Finished); }
	bool begins()
	{
		++session.key;
		return store.beginSession(session);
	}
	qint64 lastNs() const { return 1000 + sequence * 100'000'000; }
	// The state is 1 in every second ten of readings, 0 in the others.
	double lastState() const { return double((sequence - 1) / 10 % 2); }
	// So many requests that came back without a value: their time was over, or the connection.
	bool fails(int times = 1)
	{
		bool good = true;
		for (int i = 1; i <= times && good; ++i) {
			rec::RecordedFrame frame;
			frame.sequence = ++sequence;
			frame.session = session.key;
			frame.startedNs = frame.completedNs = lastNs();
			frame.utcMs = context.startedUtcMs + sequence * 100;
			frame.status = 5;
			frame.disposition = rec::FrameDisposition::Failed;
			frame.count = 2;
			frame.rows[0].field = 1;
			frame.rows[1].field = session.fields.back().id;
			good = store.submit(frame) == rec::RecordingStore::Submission::Queued && (i % 500 != 0 || written(store));
		}
		return good && written(store);
	}
	// So many readings of both values, of the newest session or an older one, all in the file.
	bool reads(int times, qint64 key = 0)
	{
		bool good = true;
		for (int i = 0; i < times && good; ++i) {
			rec::RecordedFrame frame;
			frame.sequence = ++sequence;
			frame.session = key ? key : session.key;
			frame.startedNs = frame.completedNs = lastNs();
			frame.utcMs = context.startedUtcMs + sequence * 100;
			frame.count = 2;
			frame.rows[0].field = 1;
			frame.rows[0].width = 4;
			frame.rows[1].field = session.fields.back().id;
			frame.rows[1].width = 1;
			frame.rows[1].raw = {quint8(lastState())};
			good = store.submit(frame) == rec::RecordingStore::Submission::Queued;
		}
		return good && written(store);
	}
};
// The panel's own scenarios (Panel.cpp), each in a folder of its own.
// Looks.cpp
void looksInTime(const QString& folder);
void looksSoon(const QString& folder);
void looksLong(const QString& folder);
void looksNot(const QString& folder);
void looksFlaps(const QString& folder);
void looksByHand(const QString& folder);
void looksWhere(const QString& folder);
void looksOther(const QString& folder);
// Panel.cpp
void panelSays(const QString& folder);
void panelNarrow(const QString& folder);
void panelSaves(const QString& folder);
void panelStops(const QString& folder);
void panelDays(const QString& folder);
void panelEmpties(const QString& folder);
void panelClocks(const QString& folder);
void panelFinds(const QString& folder);
void panelLaid(const QString& folder);
void panelChanges(const QString& folder);
void panelFolds(const QString& folder);
void panelStyles(const QString& folder);
void panelDevices(const QString& folder);
void panelSessions(const QString& folder);
} // namespace bench
