// What is kept on this computer is written in another thread: the one of the windows, in which values are read and recorded, waits for no disk. What is said of it meanwhile is so at once; a
// write to the device does not begin before it is there; and it is there when the program has ended. A disk that is slow is one that has a lot to write first. MIT.
#include "Program.hpp"
#include <Telemetry/UX/DeviceBytes.hpp>
#include <QtCore/QElapsedTimer>
#include <QtCore/QProcess>
#include <QtCore/QTimer>
#include <QtGui/QGuiApplication>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace ux = telemetry::ux;
using namespace files;

namespace {
// It is at it for some seconds, however quick it is; over() once it has come to the end of it.
struct Busy {
	Busy(const QString& folder, double seconds) : folder(folder)
	{
		CHECK(QDir().mkpath(folder));
		const auto gives = [&](const char* name, int times) {
			for (int at = 0; at < times; ++at)
				CHECK(ux::DeviceBytes::keepLater(folder, folder + QLatin1Char('/') + QLatin1String(name), QStringLiteral("/a.bin"), QByteArray::number(at), QDateTime::currentDateTime()).isEmpty());
		};
		QElapsedTimer clock;
		clock.start();
		gives("first", 40);
		ux::DeviceBytes::finish();
		gives("more", int(40 * seconds * 1e9 / double(std::max<qint64>(1, clock.nsecsElapsed()))));
		gives("last", 1);
	}
	~Busy() { ux::DeviceBytes::finish(); }
	bool over() const { return QFileInfo::exists(folder + QStringLiteral("/.device-bytes/last.json")); }
	QString folder;
};
QString recordOf(const Writer& p, const QString& path)
{
	return p.files.folder() + QLatin1Char('/') + p.folder() + QStringLiteral("/.device-bytes") + path;
}

// A file is read again after a cut, and what it has is said while the disk is at something else.
void keptLater()
{
	Writer p;
	CHECK(p.joins());
	const auto mine = p.edits(plan, '#').replace("20.5", "20.4");
	CHECK(files::write(p.copy(plan), mine) && p.files.write(plan) && p.asksToWrite());
	p.address.goesWrong(Wrong::LosesLater);
	CHECK(p.answer(Files::Write) && p.idle() && await([&] { return !p.session.connected(); }));
	const Busy busy(p.dir.filePath(QStringLiteral("busy")), 6);
	const auto words = [&] { return p.files.troubleOf(p.copy(plan)).value(QStringLiteral("words")).toString(); };
	QElapsedTimer turn;
	qint64 longest = 0;
	QTimer beat;
	beat.setTimerType(Qt::PreciseTimer);
	QObject::connect(&beat, &QTimer::timeout, &beat, [&] { longest = std::max(longest, turn.restart()); });
	CHECK(files::connects(p.session));
	turn.start();
	beat.start(1);
	const bool said = sees(p.files, p.copy(plan), [&] { return words().startsWith(QStringLiteral("plan.csv is part old, part new.")); });
	if (!said)
		std::printf("  %s\n", qPrintable(words()));
	CHECK(said);
	const bool before = !busy.over();
	// It is known at once, for the list, for the tab and for the next write, and not on the disk yet.
	const auto held = p.address.held(Who::Store, plan);
	const auto known = ux::DeviceBytes::reference(p.copy(plan), plan);
	CHECK(before && known && known->bytes == held && !known->written && ux::DeviceBytes::compare(p.copy(plan), plan).known && files::read(recordOf(p, plan)) != held);
	std::printf("  said while the disk was at something else; the longest turn of this thread meanwhile %lld ms\n", longest);
	// The next one is of that.
	CHECK(await([&] { return !p.files.list()->loading(); }) && p.files.goOn(p.files.troubleOf(p.copy(plan)).value(QStringLiteral("id")).toString(), QStringLiteral("write")) && p.asksToWrite("partial") && p.answer(Files::Cancel));
	ux::DeviceBytes::finish();
	CHECK(files::read(recordOf(p, plan)) == held && ux::DeviceBytes::reference(p.copy(plan), plan)->bytes == held);
}

// What the device had is on the disk before the first byte goes; and what comes meanwhile counts.
void firstKept()
{
	enum Comes { Nothing, Cancel, Lock, Reason, Cut, Other };
	for (const auto comes : {Nothing, Cancel, Lock, Reason, Cut, Other}) {
		Writer p;
		CHECK(p.joins());
		const auto old = bytesOf(Who::Store, plan), mine = p.edits(plan, '#'), others = bytesOf(Who::OtherStore, plan);
		CHECK(p.files.write(plan) && p.asksToWrite());
		const Busy busy(p.dir.filePath(QStringLiteral("busy")), 2);
		p.ended.clear();
		CHECK(p.answer(Files::Write));
		// The device's file has been read, and it waits.
		CHECK(await([&] { return p.files.transfers()->activeCount() == 1 && p.files.transfers()->readFirst(p.files.transfers()->idAt(0)).took > 0; }));
		QTest::qWait(30);
		if (busy.over() || p.address.written() > 0 || !p.kept().isEmpty())
			std::printf("  over %d, written %lld, kept %d\n", busy.over(), (long long)p.address.written(), int(p.kept().size()));
		CHECK(!busy.over() && p.address.written() == 0 && p.kept().isEmpty());
		if (comes == Cancel)
			p.files.transfers()->cancelAll();
		if (comes == Lock)
			p.files.transfers()->setAllowChanges(false);
		if (comes == Reason)
			p.files.setWriteBlocked(QStringLiteral("the pump is running"));
		if (comes == Cut)
			p.address.cut();
		if (comes == Other) {
			// Another device at that address, at once.
			p.whom = Who::OtherStore;
			p.address.turn(Who::OtherStore);
			p.address.cut();
			CHECK(await([&] { return !p.session.connected(); }) && files::connects(p.session));
		}
		if (comes != Nothing && comes != Reason)
			CHECK(p.idle() && p.address.written() == 0);
		const bool early = !busy.over();
		CHECK(p.idle());
		const auto result = p.files.transfers()->index(0).data(Transfers::ResultRole).toString();
		std::printf("  %s%s\n", qPrintable(result), early ? "" : " (it had waited for the disk)");
		ux::DeviceBytes::finish();
		if (comes == Nothing) {
			CHECK(p.address.held(Who::Store, plan) == mine && p.kept().size() == 1 && files::read(p.kept().value(0)) == old);
			continue;
		}
		QTest::qWait(50);
		CHECK(p.address.written() == 0 && p.address.held(Who::Store, plan) == old && p.address.held(Who::OtherStore, plan) == others);
		CHECK(result.contains(QLatin1String(comes == Cancel ? "nothing written" : comes == Lock ? "were locked" : comes == Reason ? "Not written: the pump is running" : "Not written: ")));
	}
}

// The disk refuses: what is known stays known until the program ends, and no older word of it is left.
void diskRefuses()
{
	Writer p;
	CHECK(p.joins());
	(void)p.edits(note, '#');
	const auto place = p.copy(note), folder = p.files.folder() + QLatin1Char('/') + p.folder();
	ux::DeviceBytes::finish();
	CHECK(QFileInfo::exists(recordOf(p, note)) && QDir(recordOf(p, {})).removeRecursively() && files::write(recordOf(p, {}).chopped(0), "no folder"));
	QString why;
	QObject here;
	CHECK(ux::DeviceBytes::keepLater(folder, place, note, "of the device", QDateTime::currentDateTime(), false, &here, [&](const QString& words) { why = words; }).isEmpty());
	CHECK(await([&] { return !why.isEmpty(); }) && ux::DeviceBytes::reference(place, note) && ux::DeviceBytes::reference(place, note)->bytes == "of the device" && ux::DeviceBytes::matches(place, note, "of the device"));
	std::printf("  %s\n", qPrintable(why));
	// It lets itself be written again: that is there then.
	CHECK(QFile::remove(recordOf(p, {})) && ux::DeviceBytes::keepBytes(folder, place, note, "and now", QDateTime::currentDateTime()).isEmpty() && files::read(recordOf(p, note)) == "and now" && ux::DeviceBytes::reference(place, note)->bytes == "and now");
	// In order, whichever way each was given; and forgotten is forgotten.
	for (int at = 0; at < 20; ++at)
		CHECK(ux::DeviceBytes::keepLater(folder, place, note, QByteArray::number(at), QDateTime::currentDateTime()).isEmpty() && ux::DeviceBytes::matches(place, note, QByteArray::number(at)));
	ux::DeviceBytes::finish();
	CHECK(files::read(recordOf(p, note)) == "19");
	for (int at = 0; at < 20; ++at)
		CHECK(ux::DeviceBytes::keepLater(folder, place, note, QByteArray::number(at), QDateTime::currentDateTime()).isEmpty());
	CHECK(ux::DeviceBytes::keepBytes(folder, place, note, "here and now", QDateTime::currentDateTime()).isEmpty() && ux::DeviceBytes::matches(place, note, "here and now"));
	ux::DeviceBytes::finish();
	CHECK(files::read(recordOf(p, note)) == "here and now");
	CHECK(ux::DeviceBytes::keepLater(folder, place, note, "last", QDateTime::currentDateTime()).isEmpty());
	ux::DeviceBytes::forget(place);
	CHECK(!ux::DeviceBytes::find(place) && !ux::DeviceBytes::reference(place, note));
	CHECK(ux::DeviceBytes::keepLater(folder, place, note, "after all", QDateTime::currentDateTime()).isEmpty() && ux::DeviceBytes::matches(place, note, "after all"));
	ux::DeviceBytes::finish();
	CHECK(files::read(recordOf(p, note)) == "after all" && ux::DeviceBytes::matches(place, note, "after all"));
	CHECK(ux::DeviceBytes::keepLater(folder, place, note, "last", QDateTime::currentDateTime()).isEmpty());
	ux::DeviceBytes::forget(place);
	ux::DeviceBytes::finish();
	CHECK(!ux::DeviceBytes::find(place) && !QFileInfo::exists(recordOf(p, note)));
}

// Where it still stands after so long it is ended, by who started it: Windows lets nobody else end a process that is ending itself already, not the Task Manager either.
bool isOver(QProcess& program, int milliseconds)
{
	if (program.waitForFinished(milliseconds))
		return true;
	program.kill();
	CHECK(program.waitForFinished(10000));
	return false;
}

// The program ends in the very moment in which it has given it away, in each of the ways in which one can, and often: once it stood for ever then, one time in sixteen.
void endsKept()
{
	QTemporaryDir dir;
	const auto folder = dir.filePath(QStringLiteral("Store [S-0001]"));
	CHECK(QDir().mkpath(folder));
#ifdef Q_OS_WIN
	{
		// That one which stands is ended here, and is not left on anybody's computer.
		QProcess stands;
		stands.start(QCoreApplication::applicationFilePath(), {QStringLiteral("ends"), QStringLiteral("stands"), folder});
		CHECK(!isOver(stands, 2000) && stands.state() == QProcess::NotRunning);
	}
#endif
	constexpr int times = 16;
	int stood = 0;
	for (const auto* how : {"returns", "without windows", "exit()", "exit() in a slot", "two applications", "after the application"}) {
		int least = 20;
		for (int time = 0; time < times; ++time) {
			QProcess program;
			program.start(QCoreApplication::applicationFilePath(), {QStringLiteral("ends"), QLatin1String(how), folder});
			if (!isOver(program, 30000))
				++stood;
			else
				CHECK(program.exitStatus() == QProcess::NormalExit && program.exitCode() == 0);
			int there = 0;
			for (int at = 0; at < 20; ++at) {
				const auto known = ux::DeviceBytes::reference(folder + QStringLiteral("/%1.bin").arg(at));
				CHECK(!known || known->bytes == QByteArray(64 * 1024, char('a' + at)));
				there += known.has_value();
			}
			least = std::min(least, there);
			CHECK(!QFileInfo::exists(folder + QStringLiteral("/.device-bytes")) || QDir(folder + QStringLiteral("/.device-bytes")).removeRecursively());
		}
		std::printf("  %-22s %d times: %d of 20 are on the disk at the least\n", how, times, least);
		CHECK(least == 20 || stood > 0);
	}
	std::printf("  %d stood\n", stood);
	CHECK(stood == 0);
}
} // namespace

int files::endsSo(int argc, char** argv)
{
	const auto how = QByteArrayView(argv[2]);
	const auto folder = QString::fromLocal8Bit(argv[3]);
	const auto keeps = [&](int from, int to) {
		for (int at = from; at < to; ++at)
			(void)ux::DeviceBytes::keepLater(folder, folder + QStringLiteral("/%1.bin").arg(at), QStringLiteral("/a.bin"), QByteArray(64 * 1024, char('a' + at)), QDateTime::currentDateTime());
	};
#ifdef Q_OS_WIN
	if (how == "stands") {
		// As one that waits for a lock whose thread is gone already.
		FlsSetValue(FlsAlloc([](void*) { Sleep(INFINITE); }), &argc);
		return 0;
	}
#endif
	if (how == "two applications") {
		for (const int from : {0, 10}) {
			QGuiApplication application(argc, argv);
			keeps(from, from + 10);
		}
		return 0;
	}
	if (how == "after the application") {
		{
			QGuiApplication application(argc, argv);
			keeps(0, 10);
		}
		keeps(10, 20);
		return 0;
	}
	if (how == "without windows") {
		QCoreApplication application(argc, argv);
		keeps(0, 20);
		return 0;
	}
	QGuiApplication application(argc, argv);
	if (how == "exit() in a slot") {
		QTimer::singleShot(0, &application, [&] {
			keeps(0, 20);
			std::exit(0);
		});
		return application.exec();
	}
	keeps(0, 20);
	if (how == "exit()")
		std::exit(0);
	return 0;
}

const std::vector<std::pair<const char*, void (*)()>>& files::diskScenarios()
{
	static const std::vector<std::pair<const char*, void (*)()>> all{{"disk-later", keptLater}, {"disk-first", firstKept}, {"disk-refuses", diskRefuses}, {"disk-ends", endsKept}};
	return all;
}
