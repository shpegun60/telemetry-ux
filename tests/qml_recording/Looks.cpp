// A connection that broke off while something was recorded is looked for again by itself (TelemetrySession.reconnect), and
// the recording goes on in the run it was. The device is one in this process that goes and comes back. MIT.
#include "Bench.hpp"
#include <Telemetry/Recording/TelemetryHistory.hpp>
#include <Telemetry/Recording/TelemetryRecorder.hpp>
#include <Telemetry/TelemetryLog.hpp>
#include <Telemetry/TelemetrySession.hpp>
#include <Telemetry/UX/LookAgain.hpp>
#include <QtCore/QDir>
#include <QtQml/QQmlApplicationEngine>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlQuery>
#include <algorithm>
#include <cmath>
#include <optional>

namespace ux = telemetry::ux;

namespace bench {
namespace {
// A program that records, and says how it wants its device back.
struct Program {
	std::optional<Device> device;
	const char* serial;
	quint16 port = 0;
	QQmlApplicationEngine engine;
	ux::TelemetrySession* session = nullptr;
	ux::TelemetryRecorder* recorder = nullptr;
	QObject* root = nullptr;
	// When a connection was asked for, in ms from the break; and whether the session ever stopped saying that it tries.
	QElapsedTimer since;
	QList<qint64> asked;
	bool connecting = false, gaveUp = false;

	Program(const QString& folder, const QString& how, const char* id = "REC-0001") : serial(id)
	{
		CHECK(QDir().mkpath(folder));
		device.emplace(serial);
		port = device->listener.port();
		engine.setInitialProperties({{QStringLiteral("port"), int(port)}, {QStringLiteral("folder"), folder}});
		engine.loadData(QStringLiteral(R"(
import QtQml
import Telemetry
import Telemetry.Recording
QtObject {
    property alias port: dev.port
    property string folder
    property bool keep: true
    property TelemetrySession dev: TelemetrySession { id: dev; %1 }
    property TelemetryRecorder recorder: TelemetryRecorder {
        session: dev
        file: folder + "/looks.sqlite"
        paths: ["measure/Voltage"]
        interval: 20
        active: keep
    }
}
)").arg(how).toUtf8(), QUrl(QStringLiteral("qrc:/looks.qml")));
		CHECK(engine.rootObjects().size() == 1);
		root = engine.rootObjects().first();
		session = root->property("dev").value<ux::TelemetrySession*>();
		recorder = root->property("recorder").value<ux::TelemetryRecorder*>();
		QObject::connect(session, &ux::TelemetrySession::stateChanged, root, [this] {
			if (session->connecting() && !connecting && since.isValid())
				asked << since.elapsed();
			connecting = session->connecting();
			gaveUp = gaveUp || (!session->connected() && !session->trying());
		});
		CHECK(session->open() && records(5));
	}
	~Program()
	{
		session->close();
		CHECK(await([&] { return !session->connected() && !session->connecting(); }));
	}
	bool records(double more)
	{
		const auto saved = recorder->saved();
		return await([&] { return recorder->recording() && recorder->saved() >= saved + more; }, 30000);
	}
	void goes()
	{
		asked.clear();
		device.reset();
		since.start();
		CHECK(await([&] { return !session->connected() && !recorder->recording(); }));
		gaveUp = false;
	}
	void comes() { device.emplace(serial, port); }
	QStringList log() const
	{
		QStringList out;
		const auto* lines = session->log()->lines();
		for (int row = lines->rowCount() - 1; row >= 0; --row)
			out << lines->index(row, 0).data(ux::LogModel::LineRole).toString();
		return out;
	}
	int count(const char* what) const
	{
		int out = -1;
		{
			auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("counts"));
			db.setDatabaseName(root->property("folder").toString() + QStringLiteral("/looks.sqlite"));
			QSqlQuery rows(db.open() ? db : QSqlDatabase());
			if (rows.exec(QString::fromLatin1(what)) && rows.next())
				out = rows.value(0).toInt();
		}
		QSqlDatabase::removeDatabase(QStringLiteral("counts"));
		return out;
	}
	int runs() const { return count("SELECT count(*) FROM runs"); }
	// They come into the file with the readings, a moment after.
	bool sessions(int wanted) const
	{
		return await([&] { return count("SELECT count(*) FROM sessions") == wanted; });
	}
};
// Never much earlier than this: a timer of seconds is right to a twentieth. How much later is the computer's affair.
double least(int tries)
{
	return ux::LookAgain::pauseBefore(tries) * 0.94;
}
// Each try begins this long after the one before had failed, and how long one takes is the system's affair.
bool grows(const QList<qint64>& asked)
{
	QStringList said;
	for (const auto each : asked)
		said << QString::number(each);
	std::printf("asked for after %s ms\n", qPrintable(said.join(QStringLiteral(", "))));
	qint64 before = 0;
	for (qsizetype i = 0; i < asked.size(); ++i) {
		if (double(asked[i] - before) < least(int(i)))
			return false;
		before = asked[i];
	}
	return true;
}
const auto whileRecording = QStringLiteral("reconnect: TelemetrySession.WhileRecording");
} // namespace

// The pauses by themselves: 1, 2, 5, 10 s; one pause for all; an end in the middle.
void looksInTime(const QString&)
{
	ux::LookAgain look(nullptr);
	QElapsedTimer clock;
	QList<qint64> due;
	QObject::connect(&look, &ux::LookAgain::due, &look, [&] { due << clock.elapsed(); });
	CHECK(!look.looking());
	clock.start();
	look.start();
	look.start(); // it is looked for already
	CHECK(look.looking() && await([&] { return due.size() == 4; }, 30000));
	const int wanted[]{1000, 2000, 5000, 10000};
	for (int i = 0; i < 4; ++i)
		CHECK(ux::LookAgain::pauseBefore(i) == wanted[i] && double(due[i] - (i ? due[i - 1] : 0)) >= least(i));
	CHECK(ux::LookAgain::pauseBefore(4) == 10000 && ux::LookAgain::pauseBefore(1000) == 10000);
	look.stop();
	due.clear();
	look.setEvery(30);
	QTest::qWait(200);
	CHECK(due.isEmpty() && !look.looking());
	look.start();
	CHECK(await([&] { return due.size() >= 5; }));
	QObject::connect(&look, &ux::LookAgain::due, &look, [&] { look.stop(); });
	const auto last = due.size();
	QTest::qWait(300);
	CHECK(due.size() == last + 1 && !look.looking());
}
// Gone for three seconds: it is said which one is looked for and where, for as long as it is and without a flicker, and the
// same run goes on.
void looksSoon(const QString& folder)
{
	Program program(folder, whileRecording);
	const auto run = program.recorder->runId();
	auto& session = *program.session;
	CHECK(session.lookingFor().isEmpty() && !session.trying());
	program.goes();
	const auto wanted = QStringLiteral("Bench on 127.0.0.1:%1").arg(program.port);
	CHECK(session.trying() && session.lookingFor() == wanted);
	QTest::qWait(3000);
	CHECK(session.trying() && session.lookingFor() == wanted && !session.problem().isEmpty());
	program.comes();
	CHECK(program.records(5) && program.recorder->runId() == run);
	CHECK(!program.gaveUp && grows(program.asked) && session.lookingFor().isEmpty() && !session.trying());
	CHECK(program.runs() == 1 && program.sessions(2) && session.log()->problems()->rowCount() == 0);
	// A connection that has held is looked for after a second again.
	QTest::qWait(ux::LookAgain::longestMs);
	program.goes();
	program.comes();
	CHECK(program.records(5) && program.asked.size() == 1 && program.asked.front() < 4500 && program.runs() == 1);
}
// Gone for forty seconds.
void looksLong(const QString& folder)
{
	Program program(folder, whileRecording);
	const auto run = program.recorder->runId();
	program.goes();
	QTest::qWait(40000);
	CHECK(program.session->trying() && !program.gaveUp && program.asked.size() >= 4 && program.asked.size() <= 6);
	program.comes();
	CHECK(program.records(5) && program.recorder->runId() == run && grows(program.asked) && program.runs() == 1);
	const auto log = program.log();
	std::printf("%s\n", qPrintable(log.join(QLatin1Char('\n'))));
	CHECK(log.size() <= 6);
}
// What is not looked for: a connection that nobody recorded, one that was closed, before a try and in the middle of one,
// and one whose recording was ended while it was looked for.
void looksNot(const QString& folder)
{
	Program program(folder, whileRecording);
	auto& session = *program.session;
	const auto still = [&] {
		const auto before = program.asked.size();
		QTest::qWait(1800);
		return program.asked.size() == before && !session.trying() && !session.connected() && session.lookingFor().isEmpty();
	};
	const auto again = [&] {
		program.comes();
		CHECK(session.open() && program.records(5));
	};
	// In the pause.
	program.goes();
	CHECK(session.trying());
	session.close();
	CHECK(still());
	// By hand it is one attempt, whatever was recorded before.
	CHECK(session.open() && await([&] { return !session.connecting(); }) && still());
	again();
	// In the middle of a try.
	program.goes();
	CHECK(await([&] { return session.connecting(); }));
	session.close();
	CHECK(await([&] { return !session.connecting(); }) && still());
	again();
	// The recording is ended meanwhile.
	program.goes();
	CHECK(session.trying());
	program.root->setProperty("keep", false);
	CHECK(await([&] { return !session.trying(); }) && still());
	program.comes();
	CHECK(session.open() && await([&] { return session.connected(); }));
	program.goes();
	CHECK(still());
	// And it is looked for again as soon as it is asked for anew.
	program.root->setProperty("keep", true);
	again();
	program.goes();
	CHECK(session.trying());
	// Every connection: what cannot be made, too.
	Program every(folder + QStringLiteral("/every"), QStringLiteral("reconnect: TelemetrySession.Always"));
	every.root->setProperty("keep", false);
	CHECK(await([&] { return !every.recorder->recording(); }));
	every.goes();
	CHECK(await([&] { return every.asked.size() >= 1; }) && every.session->trying());
	every.comes();
	CHECK(await([&] { return every.session->connected(); }, 20000));
}
// It comes and goes, ten times: the run is one, nothing is asked for more often than the pauses allow, and the Log has a few
// lines and not forty. The pauses do not begin anew with a connection that did not hold.
void looksFlaps(const QString& folder)
{
	{
		Program program(folder, whileRecording + QStringLiteral("; reconnectInterval: 200"));
		for (int i = 0; i < 10; ++i) {
			program.goes();
			program.comes();
			CHECK(program.records(1));
		}
		const auto log = program.log();
		std::printf("%s\n", qPrintable(log.join(QLatin1Char('\n'))));
		CHECK(program.runs() == 1 && program.sessions(11) && log.size() <= 6);
		CHECK(std::count_if(log.begin(), log.end(), [](const QString& line) { return line.contains(QStringLiteral("broke off 10 times since ")) && line.contains(QStringLiteral("It is back after ")); }) == 1);
		CHECK(program.session->log()->problems()->rowCount() == 0);
	}
	Program program(folder + QStringLiteral("/apart"), whileRecording);
	QElapsedTimer all;
	all.start();
	for (int i = 0; i < 4; ++i) {
		program.goes();
		program.comes();
		CHECK(program.records(1) && program.asked.size() == 1 && double(program.asked.front()) >= least(i));
	}
	CHECK(all.elapsed() >= 16500);
}
// Another device at the same address, and one that says no ID: they are connected and looked for no more. What the
// recording makes of them is the recorder's, as after an open() by hand.
void looksOther(const QString& folder)
{
	for (const char* serial : {"REC-0002", static_cast<const char*>(nullptr)}) {
		Program program(folder + (serial ? QStringLiteral("/other") : QStringLiteral("/none")), whileRecording);
		const auto run = program.recorder->runId();
		program.serial = serial;
		program.goes();
		program.comes();
		CHECK(program.records(3) && !program.session->trying() && program.session->lookingFor().isEmpty());
		CHECK(program.recorder->runId() != run && program.runs() == 2);
	}
}
} // namespace bench
