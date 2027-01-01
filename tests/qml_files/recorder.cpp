// What a recorder keeps, on a line that can be held up: every reading at its pace, also the one after a late one, and by another pace, list or file from the moment in which it is changed. MIT.
#include "Program.hpp"
#include <Telemetry/Recording/TelemetryRecorder.hpp>
#include <QtCore/QTimer>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlQuery>
#include <algorithm>
#include <chrono>
#include <cmath>

namespace ux = telemetry::ux;
using namespace files;

namespace {
// When each reading came that stands in a recording, in milliseconds.
double nowMs() { return double(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count()) / 1e6; }
std::vector<double> recorded(const QString& file)
{
	std::vector<double> out;
	{
		auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("night"));
		db.setDatabaseName(file);
		QSqlQuery rows(db.open() ? db : QSqlDatabase());
		CHECK(rows.exec(QStringLiteral("SELECT end_ns FROM batches WHERE status=0 ORDER BY end_ns")));
		while (rows.next())
			out.push_back(double(rows.value(0).toLongLong()) / 1e6);
	}
	QSqlDatabase::removeDatabase(QStringLiteral("night"));
	return out;
}
// Every third answer comes late, by a quarter of the interval: the reading after it stands in the recording as well. Until 1.13.0 it did not.
void recordsLate()
{
	constexpr int interval = 400, rounds = 24;
	Program p(Who::Kitchen);
	CHECK(p.connects());
	const auto file = p.dir.filePath(QStringLiteral("night.sqlite"));
	ux::TelemetryRecorder recorder;
	recorder.setFile(file);
	recorder.setInterval(interval);
	recorder.setPaths({QStringLiteral("room/Temperature")});
	recorder.setSession(&p.session);
	recorder.setActive(true);
	CHECK(await([&] { return recorder.saved() > 0; }));
	int round = 0;
	QTimer each;
	each.setTimerType(Qt::PreciseTimer);
	QObject::connect(&each, &QTimer::timeout, &each, [&] { p.address.slow(++round % 3 == 0 ? interval / 4 : 0); });
	each.start(interval);
	CHECK(await([&] { return round >= rounds; }, 2 * rounds * interval));
	recorder.setActive(false);
	CHECK(await([&] { return !recorder.recording() && recorder.saved() >= rounds / 2; }, 5000));
	const auto times = recorded(file);
	int late = 0, left = 0;
	for (std::size_t at = 1; at < times.size(); ++at) {
		const double gap = (times[at] - times[at - 1]) / interval;
		late += gap > 1.15;
		left += int(std::lround(gap)) - 1;
	}
	std::printf("  every %d ms, every third answer %d ms late: %d readings, %d that came late, %d left out\n", interval, interval / 4, int(times.size()), late, left);
	// One may be the computer's own.
	CHECK(late >= 5 && left <= 1);
}
// The pace is another one in the middle of a recording, or the list, the file, the connection, or it pauses: from then on it is recorded as it is wanted then, and nothing waits for what was
// due before.
void recordsChanges()
{
	struct Change {
		const char* what;
		int before, after;
		std::function<void(Program&, ux::TelemetryRecorder&)> does;
	};
	const auto file = [](Program& p) { return p.dir.filePath(QStringLiteral("night.sqlite")); };
	const std::vector<Change> changes{
	    {"every 30 s, then every 200 ms", 30000, 200, [](Program&, ux::TelemetryRecorder& it) { it.setInterval(200); }},
	    {"every 5 s, then every 100 ms", 5000, 100, [](Program&, ux::TelemetryRecorder& it) { it.setInterval(100); }},
	    {"every 100 ms, then every 400 ms", 100, 400, [](Program&, ux::TelemetryRecorder& it) { it.setInterval(400); }},
	    {"stopped and begun again", 200, 200, [](Program&, ux::TelemetryRecorder& it) { it.setActive(false); QTest::qWait(500); it.setActive(true); }},
	    {"stopped, and quicker when it goes on", 30000, 200, [](Program&, ux::TelemetryRecorder& it) { it.setActive(false); it.setInterval(200); QTest::qWait(300); it.setActive(true); }},
	    {"one value more", 200, 200, [](Program&, ux::TelemetryRecorder& it) { it.setPaths({QStringLiteral("room/Temperature"), QStringLiteral("room/Limit")}); }},
	    {"the connection lost and back", 200, 200, [](Program& p, ux::TelemetryRecorder&) { p.address.cut(); CHECK(await([&] { return !p.session.connected(); }) && p.connects()); }},
	    {"another file", 200, 200, [](Program& p, ux::TelemetryRecorder& it) { it.setFile(p.dir.filePath(QStringLiteral("other.sqlite"))); }},
	};
	bool good = true;
	for (const auto& [what, before, after, does] : changes) {
		Program p(Who::Kitchen);
		CHECK(p.connects());
		ux::TelemetryRecorder recorder;
		recorder.setFile(file(p));
		recorder.setInterval(before);
		recorder.setPaths({QStringLiteral("room/Temperature")});
		recorder.setSession(&p.session);
		recorder.setActive(true);
		CHECK(await([&] { return recorder.saved() > 0; }));
		QTest::qWait(700);
		does(p, recorder);
		const double changed = nowMs();
		QTest::qWait(2000);
		const double until = nowMs();
		recorder.setActive(false);
		CHECK(await([&] { return !recorder.recording(); }, 5000));
		const auto times = recorded(recorder.file());
		const auto first = std::find_if(times.begin(), times.end(), [&](double time) { return time >= changed; });
		const int rows = int(std::count_if(first, times.end(), [&](double time) { return time <= until; })), wanted = int((until - changed) / after);
		const double waited = first == times.end() ? until - changed : *first - changed;
		// The first may have come before it went on here.
		const bool right = waited <= 1.6 * after + 60 && rows >= wanted * 8 / 10 - 1 && rows <= wanted + 2;
		good = good && right;
		std::printf("  %-38s the first after %.0f ms, %d rows of %d%s\n", what, waited, rows, wanted, right ? "" : "  <<<");
	}
	CHECK(good);
}
} // namespace

const std::vector<std::pair<const char*, void (*)()>>& files::recordScenarios()
{
	static const std::vector<std::pair<const char*, void (*)()>> all{{"record-late", recordsLate}, {"record-changes", recordsChanges}};
	return all;
}
