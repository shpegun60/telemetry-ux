// The log's models without a window and without a device (Telemetry/UX/EventLog.hpp): many events in one turn,
// writes that join, an operation told once and at its end, Clear and its Undo, an event found again by its number,
// what the filter finds, the day over a row, the file, and events from another thread. Each scenario by
// its name. MIT.
#include <Telemetry/UX/EventLog.hpp>
#include <QtTest/QAbstractItemModelTester>
#include <QtCore/QCoreApplication>
#include <QtCore/QElapsedTimer>
#include <QtCore/QEventLoop>
#include <QtCore/QFile>
#include <QtCore/QTemporaryDir>
#include <QtCore/QTimer>
#include <cstdio>
#include <functional>
#include <thread>
#include <utility>
#include <vector>

using namespace telemetry::ux;

namespace {
unsigned count = 0;
struct Failed {};

void check(bool ok, int line, const char* what)
{
	++count;
	if (!ok) {
		std::printf("  line %d: %s\n", line, what);
		throw Failed{};
	}
}
#define CHECK(...) check(bool(__VA_ARGS__), __LINE__, #__VA_ARGS__)

bool await(const std::function<bool()>& done, int milliseconds = 10000)
{
	QElapsedTimer deadline;
	deadline.start();
	QTimer wake;
	wake.start(5);
	while (!done() && deadline.elapsed() < milliseconds)
		QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents);
	return done();
}

// What was posted is in.
void turn()
{
	QCoreApplication::processEvents();
}

LogEvent event(const QString& text, int severity = Severity::Info, const QString& source = QStringLiteral("Program"))
{
	LogEvent out;
	out.severity = severity;
	out.source = source;
	out.text = text;
	return out;
}

const QDateTime noon(QDate(2026, 12, 26), QTime(12, 0));

LogEvent write(const char* path, const char* value, int second = 0, Outcome outcome = Outcome::Done, const char* words = "written")
{
	LogEvent out;
	out.result = outcome;
	out.source = QStringLiteral("Field");
	out.kind = QStringLiteral("value");
	out.path = QString::fromLatin1(path);
	out.values = QStringLiteral("= ") + QString::fromLatin1(value);
	out.text = QString::fromUtf8(words);
	out.join = true;
	out.time = noon.addSecs(second);
	return out;
}

QString line(const LogModel& log, int row)
{
	return log.index(row).data(LogModel::LineRole).toString();
}

// Ten thousand in one turn are one change of the model, and the newest two thousand of them stay.
void once()
{
	LogModel log;
	LogFilterModel shown(&log);
	QAbstractItemModelTester tester(&log, QAbstractItemModelTester::FailureReportingMode::Fatal);
	int came = 0, told = 0;
	QObject::connect(&shown, &QAbstractItemModel::rowsInserted, &log, [&] { ++came; });
	QObject::connect(&log, &LogModel::added, &log, [&] { ++told; });
	log.append(Severity::Info, QStringLiteral("Test"), QStringLiteral("before"));
	for (int each = 0; each < 10000; ++each)
		log.post(event(QString::number(each)));
	CHECK(log.count() == 1 && came == 1);
	// The whole log has them already: a program that ends saves it now.
	CHECK(log.text().contains(QStringLiteral("  9999\n")));
	turn();
	CHECK(log.count() == LogModel::maxEntries && came == 2 && told == 10001 && log.dropped());
	CHECK(line(log, 0) == QStringLiteral("9999") && line(log, log.count() - 1) == QStringLiteral("8000"));
	// One that is recorded meanwhile comes after what was posted before it.
	log.post(event(QStringLiteral("first")));
	log.append(Severity::Error, QStringLiteral("Test"), QStringLiteral("second"));
	CHECK(line(log, 0) == QStringLiteral("second") && line(log, 1) == QStringLiteral("first") && log.errorCount() == 1);
	turn();
	CHECK(log.count() == LogModel::maxEntries);
	// What the log cost, for whoever reads the output.
	QElapsedTimer taken;
	taken.start();
	for (int each = 0; each < 100000; ++each)
		log.post(event(QString::number(each)));
	turn();
	std::printf("  100,000 lines in one turn, over a filter: %lld ms\n", static_cast<long long>(taken.elapsed()));
}

// The size of a turn that adds a thousand lines, and one line at a time with a turn for each.
void cost()
{
	const auto run = [](const char* what, bool posted, const std::function<LogEvent(int)>& make) {
		LogModel log;
		LogFilterModel shown(&log);
		shown.setText(QStringLiteral("room refused"));
		for (int each = 0; each < LogModel::maxEntries; ++each)
			log.append(Severity::Info, QStringLiteral("Test"), QStringLiteral("filled"));
		QElapsedTimer taken;
		taken.start();
		for (int each = 0; each < 1000; ++each) {
			log.post(make(each));
			if (!posted)
				turn();
		}
		turn();
		std::printf("  1,000 %-34s %6.2f ms\n", what, double(taken.nsecsElapsed()) / 1e6);
	};
	run("lines, one turn", true, [](int each) { return event(QString::number(each)); });
	run("lines, a turn for each", false, [](int each) { return event(QString::number(each)); });
	run("writes that join, one turn", true, [](int each) { return write("room/Limit", QByteArray::number(each).constData()); });
	run("writes that join, a turn for each", false, [](int each) { return write("room/Limit", QByteArray::number(each).constData()); });
	run("refusals, a turn for each", false,
	    [](int each) { return write("room/Limit", QByteArray::number(each).constData(), 0, Outcome::Refused, "refused · no"); });
	CHECK(true);
}

void joined()
{
	LogModel log;
	QAbstractItemModelTester tester(&log, QAbstractItemModelTester::FailureReportingMode::Fatal);
	std::vector<QVariantMap> told;
	QObject::connect(&log, &LogModel::added, &log, [&](const QVariantMap& each) { told.push_back(each); });
	for (int each = 0; each < 37; ++each)
		log.post(write("room/Limit", QByteArray::number(each).constData(), each));
	turn();
	CHECK(log.count() == 1 && line(log, 0) == QStringLiteral("room/Limit = 36  written 37 times, last at 12:00:36"));
	CHECK(log.index(0).data(LogModel::TimeRole).toDateTime() == noon);
	// Each was an event, and is told as that one.
	CHECK(told.size() == 37 && told[4].value(QStringLiteral("line")) == QStringLiteral("room/Limit = 4  written") &&
	      told[4].value(QStringLiteral("time")).toDateTime() == noon.addSecs(4) &&
	      told[4].value(QStringLiteral("number")) == log.last().value(QStringLiteral("number")));
	// Two sliders at once: a line each.
	log.post(write("room/Fan", "1", 37));
	log.post(write("room/Limit", "40", 38));
	log.post(write("room/Fan", "2", 39));
	turn();
	CHECK(log.count() == 2 && line(log, 0) == QStringLiteral("room/Fan = 2  written 2 times, last at 12:00:39") &&
	      line(log, 1) == QStringLiteral("room/Limit = 40  written 38 times, last at 12:00:38"));
	// A refusal has a line of its own, each of them, and what follows it begins anew.
	log.post(write("room/Limit", "99", 40, Outcome::Refused, "refused · the device does not take this value"));
	log.post(write("room/Limit", "99", 40, Outcome::Refused, "refused · the device does not take this value"));
	log.post(write("room/Limit", "20", 41));
	turn();
	CHECK(log.count() == 5 && log.errorCount() == 2 && line(log, 0) == QStringLiteral("room/Limit = 20  written"));
	// Something else happened in between: it keeps its place, and the write its own.
	log.post(event(QStringLiteral("Pump started")));
	log.post(write("room/Limit", "21", 42));
	turn();
	CHECK(log.count() == 7 && line(log, 0) == QStringLiteral("room/Limit = 21  written"));
	// Ten seconds without one, and a minute since the first: a new line.
	log.post(write("room/Limit", "22", 51));
	log.post(write("room/Limit", "23", 61));
	turn();
	CHECK(log.count() == 8 && line(log, 1) == QStringLiteral("room/Limit = 22  written 2 times, last at 12:00:51"));
	for (int each = 62; each < 130; each += 4)
		log.post(write("room/Limit", "24", each));
	turn();
	CHECK(log.count() == 9);
	// Lines of the same path that nobody said may join stay apart.
	auto alone = write("room/Limit", "25", 130);
	alone.join = false;
	log.post(alone);
	log.post(alone);
	turn();
	CHECK(log.count() == 11);
	// A press that comes to nothing, again and again: nobody was asked, so it is no refusal of the device's, and one line counts them.
	LogEvent press;
	press.severity = Severity::Error;
	press.source = QStringLiteral("Files");
	press.text = QStringLiteral("plan.csv was not written: changes to the device are locked.");
	press.join = true;
	for (int each = 0; each < 10; ++each) {
		press.time = noon.addSecs(140 + each);
		log.post(press);
	}
	turn();
	CHECK(log.count() == 12 && log.errorCount() == 3 && line(log, 0) == QStringLiteral("plan.csv was not written: changes to the device are locked. 10 times, last at 12:02:29"));
	// Two sources with the same words: a line each, also in turns.
	LogEvent stuck;
	stuck.severity = Severity::Error;
	stuck.text = QStringLiteral("Stuck");
	stuck.join = true;
	for (int each = 0; each < 6; ++each) {
		stuck.source = each % 2 == 0 ? QStringLiteral("Valve 1") : QStringLiteral("Valve 2");
		stuck.time = noon.addSecs(160 + each);
		log.post(stuck);
	}
	turn();
	const auto source = [&log](int row) { return log.index(row).data(LogModel::SourceRole).toString(); };
	CHECK(log.count() == 14 && log.errorCount() == 5 && source(0) == QStringLiteral("Valve 2") && source(1) == QStringLiteral("Valve 1"));
	CHECK(line(log, 0) == QStringLiteral("Stuck 3 times, last at 12:02:45") && line(log, 1) == QStringLiteral("Stuck 3 times, last at 12:02:44"));
}

// An operation is told once: when its outcome is known, also when its line stood there under way (F9).
void outcome()
{
	LogModel log;
	QAbstractItemModelTester tester(&log, QAbstractItemModelTester::FailureReportingMode::Fatal);
	QStringList told;
	QObject::connect(&log, &LogModel::added, &log, [&](const QVariantMap& each) { told << each.value(QStringLiteral("line")).toString(); });
	const auto call = [&log](const char* key, Outcome result, const char* words) {
		LogEvent out;
		out.result = result;
		out.key = QString::fromLatin1(key);
		out.path = QStringLiteral("system/Restart");
		out.text = QString::fromUtf8(words);
		log.post(out);
		turn();
	};
	call("1", Outcome::None, "executing…");
	call("1", Outcome::Done, "executed");
	CHECK(log.count() == 1 && told == QStringList{QStringLiteral("system/Restart  executed")});
	call("2", Outcome::None, "executing…");
	CHECK(log.count() == 1);
	CHECK(await([&] { return log.count() == 2; }) && told.size() == 1 && line(log, 0) == QStringLiteral("system/Restart  executing…"));
	log.post(event(QStringLiteral("meanwhile")));
	turn();
	call("2", Outcome::Refused, "refused · no");
	CHECK(log.count() == 3 && line(log, 1) == QStringLiteral("system/Restart  refused · no") && log.errorCount() == 1);
	CHECK(told.size() == 3 && told.back() == QStringLiteral("system/Restart  refused · no"));
	// A later word on it changes the line and is no new event.
	call("2", Outcome::Refused, "refused · no · it holds 3");
	CHECK(told.size() == 3 && line(log, 1).endsWith(QStringLiteral("it holds 3")) && log.errorCount() == 1);
	// Under way while the log is cleared: its end is there, and Undo brings no line back that waits for ever.
	call("3", Outcome::None, "executing…");
	CHECK(await([&] { return log.count() == 4; }));
	log.clear();
	int offered = log.clearedCount();
	QObject::connect(&log, &LogModel::clearedChanged, &log, [&] { offered = log.clearedCount(); });
	CHECK(offered == 4);
	call("3", Outcome::Done, "executed");
	CHECK(log.count() == 1 && told.size() == 4 && log.clearedCount() == 3 && offered == 3);
	log.undoClear();
	CHECK(log.count() == 4 && !log.text().contains(QStringLiteral("executing")) && line(log, 0) == QStringLiteral("system/Restart  executed"));
	// Many under way at once, most of which end in time.
	for (int each = 0; each < 200; ++each) {
		const auto key = QByteArray::number(1000 + each);
		call(key.constData(), Outcome::None, "executing…");
		if (each % 50)
			call(key.constData(), Outcome::Done, "executed");
	}
	const int before = log.count();
	CHECK(before == 4 + 196);
	CHECK(await([&] { return log.count() == before + 4; }));
	(void)await([] { return false; }, 100);
	CHECK(log.count() == before + 4);
}

// The end of an operation is said, and in at the next turn: a text of the whole log made in between has it once, as it ended,
// in the place and at the time its line has. The same for one that has no line yet.
void between()
{
	LogModel log;
	const auto now = QDateTime::currentDateTime();
	const auto say = [&](const char* key, Outcome result, const char* words, int second) {
		LogEvent out;
		out.result = result;
		out.key = out.path = QString::fromLatin1(key);
		out.text = QString::fromUtf8(words);
		out.time = now.addSecs(second);
		log.post(out);
	};
	const auto lines = [&log] { return log.text().split(QLatin1Char('\n'), Qt::SkipEmptyParts); };
	say("slow", Outcome::None, "executing…", 0);
	turn();
	CHECK(await([&] { return log.count() == 1; }));
	log.post(event(QStringLiteral("meanwhile")));
	turn();
	const auto was = lines();
	CHECK(was.size() == 2 && was[0].endsWith(QStringLiteral("  slow  executing…")));
	say("slow", Outcome::Refused, "refused · no", 60);
	say("new", Outcome::None, "executing…", 61);
	auto text = lines();
	CHECK(text.size() == 2 && text[1] == was[1] && text[0].endsWith(QStringLiteral("  slow  refused · no")) &&
	      text[0].contains(QStringLiteral("  Error  ")) && text[0].first(19) == was[0].first(19));
	say("new", Outcome::Done, "executed", 62);
	say("new", Outcome::Done, "executed · it holds 3", 63);
	text = lines();
	CHECK(text.size() == 3 && text[2].endsWith(QStringLiteral("  new  executed · it holds 3")));
	QTemporaryDir folder;
	QFile saved(folder.filePath(QStringLiteral("log.txt")));
	CHECK(log.saveTo(saved.fileName()).isEmpty() && saved.open(QIODevice::ReadOnly | QIODevice::Text) && QString::fromUtf8(saved.readAll()) == log.text());
	// And at the next turn it is the same.
	turn();
	CHECK(log.count() == 3 && lines() == text);
}

void cleared()
{
	LogModel log;
	QAbstractItemModelTester tester(&log, QAbstractItemModelTester::FailureReportingMode::Fatal);
	log.undoClear();
	log.clear();
	CHECK(log.count() == 0 && log.clearedCount() == 0 && log.clearedText().isEmpty());
	for (int each = 0; each < 15; ++each)
		log.append(each == 3 ? Severity::Error : Severity::Info, QStringLiteral("Test"), QString::number(each));
	const auto third = log.index(11).data(LogModel::NumberRole).toULongLong();
	CHECK(log.rowOf(third) == 11 && log.errorAfter(0).value(QStringLiteral("newer")).toInt() == 11);
	const auto text = log.text();
	log.clear();
	CHECK(log.count() == 0 && log.errorCount() == 0 && log.clearedCount() == 15 && log.clearedText().size() == 5 && log.rowOf(third) == -1);
	CHECK(log.last().isEmpty() && log.errorAfter(0).isEmpty());
	log.append(Severity::Info, QStringLiteral("Test"), QStringLiteral("after"));
	// Nothing to clear away a second time by a press too many: but this is one.
	log.undoClear();
	CHECK(log.count() == 16 && log.errorCount() == 1 && log.clearedCount() == 0 && log.rowOf(third) == 12 &&
	      line(log, 0) == QStringLiteral("after") && log.text().startsWith(text));
	// Kept as long as there is room beside what comes.
	log.clear();
	for (int each = 0; each < LogModel::maxEntries - 6; ++each)
		log.append(Severity::Info, QStringLiteral("Test"), QStringLiteral("new"));
	CHECK(log.clearedCount() == 6 && !log.dropped());
	log.undoClear();
	CHECK(log.count() == LogModel::maxEntries && log.dropped() && log.rowOf(third) == -1);
	log.append(Severity::Info, QStringLiteral("Test"), QStringLiteral("one more"));
	CHECK(log.count() == LogModel::maxEntries);
}

void filtered()
{
	LogModel log;
	LogFilterModel shown(&log);
	const auto rows = [&](const char* text) {
		shown.setText(QString::fromUtf8(text));
		return shown.rowCount();
	};
	log.post(write("room/Limit", "22.0", 0));
	log.post(write("room/Limit", "28.0", 44, Outcome::Refused, "refused · the device does not take this value · it holds 22.0"));
	auto many = event(QStringLiteral("40 values are not on this device"), Severity::Warning, QStringLiteral("Device"));
	for (int each = 1; each <= 40; ++each)
		many.items << QStringLiteral("zone%1/Humidity").arg(each);
	many.time = noon.addSecs(28);
	log.post(many);
	turn();
	CHECK(rows("refused 28") == 1 && rows("28 REFUSED") == 1 && rows("refused 28 field") == 1 && rows("refused 29") == 0);
	// A time as it stands on the screen, and no bare number for one.
	CHECK(rows("12:00:44") == 1 && rows("12:00") == 3 && rows("28") == 2 && rows("44") == 0);
	// Every item of a list, not the first twenty alone (F5).
	CHECK(rows("zone33/") == 1 && rows("zone3/ humidity device") == 1 && rows("zone41") == 0);
	CHECK(rows("  ") == 3 && rows("") == 3);
	shown.setMinimumSeverity(Severity::Warning);
	CHECK(rows("room") == 1 && shown.rowOf(log.index(1).data(LogModel::NumberRole).toULongLong()) == 0 &&
	      shown.rowOf(log.index(2).data(LogModel::NumberRole).toULongLong()) == -1);
	// Nothing found is nothing copied and nothing saved (F10).
	CHECK(rows("nothing") == 0 && log.text(shown.sourceRows()).isEmpty() && log.text().count(QLatin1Char('\n')) == 43);
	// What came after an event, and how bad it was.
	shown.setMinimumSeverity(Severity::Info);
	(void)rows("");
	const auto first = log.index(2).data(LogModel::NumberRole).toULongLong();
	CHECK(shown.after(first).value(QStringLiteral("count")).toInt() == 2 && shown.after(first).value(QStringLiteral("worst")).toInt() == Severity::Error);
	CHECK(shown.after(log.last().value(QStringLiteral("number")).toULongLong()).value(QStringLiteral("count")).toInt() == 0);
	// One without a log shows nothing, and is given one later.
	LogFilterModel later;
	CHECK(later.rowCount() == 0 && later.dayOver(0).isEmpty() && later.after(0).value(QStringLiteral("count")).toInt() == 0);
	later.setLog(&log);
	CHECK(later.rowCount() == 3);
}

void days()
{
	LogModel log;
	LogFilterModel shown(&log);
	const auto at = [&log](const QDateTime& time) {
		auto each = event(time.toString(Qt::ISODate));
		each.time = time;
		log.post(each);
		turn();
	};
	const auto now = QDateTime::currentDateTime(), yesterday = now.addDays(-1);
	const auto day = [](const QDateTime& time) { return time.date().toString(Qt::ISODate); };
	at(yesterday);
	CHECK(shown.dayOver(0) == day(yesterday));
	at(now);
	CHECK(shown.dayOver(0).isEmpty() && shown.dayOver(1) == day(yesterday) && shown.dayOver(2).isEmpty() && shown.dayOver(-1).isEmpty());
	// In whatever order the times are.
	at(yesterday);
	CHECK(shown.dayOver(0) == day(yesterday) && shown.dayOver(1) == day(now) && shown.dayOver(2) == day(yesterday));
}

void file()
{
	QCoreApplication::setApplicationName(QStringLiteral("Own program"));
	LogModel log;
	LogFilterModel shown(&log);
	log.post(write("room/Limit", "28.0", 44, Outcome::Refused, "refused · no"));
	auto listed = event(QStringLiteral("2 values are not on this device"), Severity::Warning, QStringLiteral("Device"));
	listed.items = QStringList{QStringLiteral("zone1/Humidity"), QStringLiteral("zone2/Humidity")};
	listed.time = noon.addDays(1);
	log.post(listed);
	turn();
	// The day is on every line: one cut out of the file still says when.
	const auto lines = QStringLiteral("2026-12-26 12:00:44  Error  Field  room/Limit = 28.0  refused · no\n"
	                                  "2026-12-27 12:00:00  Warning  Device  2 values are not on this device\n"
	                                  "    zone1/Humidity\n    zone2/Humidity\n");
	CHECK(log.text() == lines);
	CHECK(log.fileText().startsWith(QStringLiteral("Log of Own program, saved ")) && log.fileText().endsWith(QStringLiteral(". 2 events.\n\n") + lines));
	log.setDevice(QStringLiteral("Thermostat, kitchen: 1/2"));
	shown.setMinimumSeverity(Severity::Error);
	const auto some = log.fileText(shown.sourceRows(), QStringLiteral("errors only"));
	CHECK(some.startsWith(QStringLiteral("Log of Thermostat, kitchen: 1/2, saved ")) && some.contains(QStringLiteral(". 1 of 2 events, errors only.\n\n2026")) &&
	      !some.contains(QStringLiteral("zone1")));
	CHECK(log.fileName().startsWith(QStringLiteral("Thermostat kitchen 12 log 20")) && log.fileName().endsWith(QStringLiteral(".txt")));
	CHECK(log.fileName(QStringLiteral("Hall log")).startsWith(QStringLiteral("Hall log 20")));
	log.setDevice({});
	CHECK(log.fileName().startsWith(QStringLiteral("Log 20")));
	QTemporaryDir folder;
	const auto path = folder.filePath(QStringLiteral("log.txt"));
	CHECK(log.saveTo(path).isEmpty());
	QFile saved(path);
	CHECK(saved.open(QIODevice::ReadOnly | QIODevice::Text) && QString::fromUtf8(saved.readAll()) == lines);
	CHECK(log.saveTo(folder.filePath(QStringLiteral("no/log.txt"))).contains(QStringLiteral("Could not write ")));
	// Problems are copied with their day too.
	ProblemsModel problems(&log);
	problems.raise(QStringLiteral("a"), Severity::Error, QStringLiteral("Room"), QStringLiteral("Too hot"));
	CHECK(problems.text().startsWith(QDate::currentDate().toString(Qt::ISODate) + QLatin1Char(' ')) && problems.text({0}) == problems.text());
}

void problems()
{
	LogModel log;
	ProblemsModel problems(&log);
	QAbstractItemModelTester tester(&problems, QAbstractItemModelTester::FailureReportingMode::Fatal);
	int told = 0;
	QStringList asked;
	QObject::connect(&problems, &ProblemsModel::changed, &log, [&] { ++told; });
	QObject::connect(&problems, &ProblemsModel::fixAsked, &log, [&](const QString& key) { asked << QStringLiteral("fix ") + key; });
	QObject::connect(&problems, &ProblemsModel::placeAsked, &log, [&](const QString& key) { asked << QStringLiteral("go ") + key; });
	CHECK(problems.first().isEmpty() && !problems.lists() && !problems.offers() && problems.lineOf(QStringLiteral("hot")) == 0);
	problems.raise(QStringLiteral("range"), Severity::Warning, QStringLiteral("Watch"), QStringLiteral("2 values"), {}, {QStringLiteral("a"), QStringLiteral("b")});
	problems.raise(QStringLiteral("hot"), Severity::Error, QStringLiteral("Room"), QStringLiteral("Too hot: 31"));
	problems.offer(QStringLiteral("hot"), QStringLiteral("Lower the limit"), true);
	problems.offer(QStringLiteral("nobody"), QStringLiteral("No"), true);
	CHECK(told == 3 && problems.lists() && problems.offers() && problems.first().value(QStringLiteral("key")) == QStringLiteral("hot") &&
	      problems.first().value(QStringLiteral("fix")) == QStringLiteral("Lower the limit") && problems.first().value(QStringLiteral("place")).toBool());
	// Its line, whatever came since; what it offers stays through new words and another severity.
	const auto line = problems.lineOf(QStringLiteral("hot"));
	log.append(Severity::Info, QStringLiteral("Test"), QStringLiteral("later"));
	problems.raise(QStringLiteral("hot"), Severity::Warning, QStringLiteral("Room"), QStringLiteral("Too hot: 30"));
	CHECK(problems.lineOf(QStringLiteral("hot")) == line && log.rowOf(line) == 1 && log.count() == 3 &&
	      problems.index(1).data(ProblemsModel::FixRole) == QStringLiteral("Lower the limit"));
	problems.fix(QStringLiteral("hot"));
	problems.goTo(QStringLiteral("hot"));
	problems.fix(QStringLiteral("nobody"));
	CHECK(asked == QStringList({QStringLiteral("fix hot"), QStringLiteral("go hot")}));
	// Gone without a word of its own.
	problems.withdraw(QStringLiteral("hot"));
	problems.withdraw(QStringLiteral("hot"));
	CHECK(problems.count() == 1 && log.count() == 3);
}

// Lines from other threads, each with the time it was said.
void threads()
{
	LogModel log;
	std::vector<std::thread> all;
	for (int each = 0; each < 4; ++each)
		all.emplace_back([&log, each] {
			for (int line = 0; line < 300; ++line)
				log.post(event(QString::number(line), Severity::Info, QString::number(each)));
		});
	const auto before = QDateTime::currentDateTime().addSecs(-1);
	turn();
	for (auto& each : all)
		each.join();
	CHECK(await([&] { return log.count() == 1200; }));
	CHECK(log.index(1199).data(LogModel::TimeRole).toDateTime() >= before);
	// Those of one thread in their order.
	QHash<QString, int> last;
	for (int row = log.count() - 1; row >= 0; --row) {
		const auto from = log.index(row).data(LogModel::SourceRole).toString();
		CHECK(log.index(row).data(LogModel::TextRole).toInt() == last.value(from, 0));
		++last[from];
	}
}

// What hears a signal may end the log, or write to it.
void handlers()
{
	const auto end = [](auto signal) {
		auto log = std::make_unique<LogModel>();
		const QPointer<LogModel> alive(log.get());
		QObject::connect(log.get(), signal, log.get(), [&log] { log.reset(); });
		for (int each = 0; alive && each < 3; ++each) {
			log->post(write("m/Rate", "1"));
			log->post(event(QStringLiteral("one"), Severity::Error));
			turn();
			if (alive)
				log->clear();
			if (alive)
				log->undoClear();
		}
		return alive.isNull();
	};
	CHECK(end(&LogModel::countChanged) && end(&LogModel::added) && end(&LogModel::appended) && end(&LogModel::lastChanged) &&
	      end(&LogModel::clearedChanged) && end(&LogModel::deviceChanged) == false);
	// What was cleared has to make room for what comes, and who hears of that ends the log.
	{
		auto full = std::make_unique<LogModel>();
		const QPointer<LogModel> alive(full.get());
		for (int each = 0; each < LogModel::maxEntries; ++each)
			full->append(Severity::Info, QStringLiteral("Test"), QStringLiteral("old"));
		full->clear();
		QObject::connect(full.get(), &LogModel::clearedChanged, full.get(), [&full] { full.reset(); });
		full->append(Severity::Info, QStringLiteral("Test"), QStringLiteral("new"));
		CHECK(!alive);
	}
	LogModel log;
	QAbstractItemModelTester tester(&log, QAbstractItemModelTester::FailureReportingMode::Fatal);
	int again = 0;
	QObject::connect(&log, &LogModel::added, &log, [&](const QVariantMap& each) {
		if (again++ < 3)
			log.append(Severity::Info, QStringLiteral("Echo"), each.value(QStringLiteral("text")).toString());
	});
	for (int each = 0; each < 2; ++each)
		log.post(write("m/Rate", "1"));
	log.post(event(QStringLiteral("two")));
	turn();
	CHECK(log.count() == 5);
	for (int row = 1; row < log.count(); ++row)
		CHECK(log.index(row).data(LogModel::NumberRole).toULongLong() < log.index(row - 1).data(LogModel::NumberRole).toULongLong());
}
} // namespace

int main(int argc, char** argv)
{
	QCoreApplication application(argc, argv);
	const std::vector<std::pair<const char*, void (*)()>> scenarios{
	    {"once", once}, {"cost", cost},         {"joined", joined},   {"outcome", outcome}, {"between", between}, {"cleared", cleared}, {"filtered", filtered},
	    {"days", days}, {"file", file}, {"problems", problems}, {"threads", threads}, {"handlers", handlers}};
	std::setvbuf(stdout, nullptr, _IONBF, 0);
	int failed = 0;
	for (const auto& [name, scenario] : scenarios) {
		if (argc > 1 && QString::fromLatin1(argv[1]) != QLatin1String(name))
			continue;
		try {
			scenario();
			std::printf("ok      %s\n", name);
		} catch (const Failed&) {
			++failed;
			std::printf("FAILED  %s\n", name);
		}
	}
	std::printf("Log models checks=%u warnings=0 failed=%d\n", count, failed);
	return failed ? 1 : 0;
}
