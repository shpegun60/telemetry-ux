// A write that was cut, and the same device there again: its file is read by itself, after everything else, and said what it has. Nothing is written by that,
// no question opens for it and no reading of a value is left out; another device is not asked, and one that does not say who it is only by a person. MIT.
#include "Program.hpp"
#include <Telemetry/TelemetryTraces.hpp>
#include <QtCore/QElapsedTimer>
#include <algorithm>

namespace ux = telemetry::ux;
using namespace files;

namespace {
struct Looker : Writer {
	explicit Looker(Who who = Who::Store) : Writer(who)
	{
		QObject::connect(&files, &Files::troubleChanged, &files, [this] { told << words(); });
	}
	// All that was said of it over the file.
	QStringList told;

	// The copy is another one from its first line to its last, is written, and it goes wrong so. Nobody has pressed anything since. What was sent then.
	QByteArray cut(Wrong how)
	{
		const auto mine = edits(plan, '#').replace("20.5", "20.4");
		CHECK(files::write(copy(plan), mine));
		ux::DeviceBytes::changed();
		CHECK(files.write(plan) && asksToWrite());
		ends(how, Files::Write);
		return mine;
	}
	void ends(Wrong how, Files::Answer by)
	{
		address.goesWrong(how);
		CHECK(answer(by) && idle() && await([&] { return !session.connected(); }) && troubles().size() == 1);
		sent = address.written();
		questions = int(asked.size());
		tabs = files.opened()->rowCount();
	}
	QVariantMap trouble() const { return files.troubleOf(copy(plan)); }
	QString words() const { return trouble().value(QStringLiteral("words")).toString(); }
	// "Write again..., Put away"
	QString ways() const
	{
		QStringList out;
		for (const auto& each : trouble().value(QStringLiteral("ways")).toList())
			out << each.toMap().value(QStringLiteral("text")).toString().replace(QStringLiteral("\u2026"), QStringLiteral("..."));
		return out.join(QStringLiteral(", "));
	}
	bool goes(const char* way) { return files.goOn(trouble().value(QStringLiteral("id")).toString(), QLatin1String(way)); }
	// Nothing was written, asked or opened since the cut.
	bool untouched() const
	{
		const bool so = address.written() == sent && int(asked.size()) == questions && files.question().isEmpty() && files.opened()->rowCount() == tabs;
		if (!so)
			std::printf("  %lld written, %d asked, %d opened\n", address.written() - sent, int(asked.size()) - questions, files.opened()->rowCount() - tabs);
		return so;
	}
	// It comes to say this, of itself: the words with the time taken out, and which ways there are.
	bool comes(const QString& to, const char* with, bool error, int milliseconds = 8000)
	{
		const auto now = [&] { return words().section(QStringLiteral(" Store ("), 0, 0); };
		const bool there = await([&] { return now() == to; }, milliseconds) && ways() == QLatin1String(with) && trouble().value(QStringLiteral("error")).toBool() == error && words().contains(QStringLiteral(" Store (127.0.0.1:%1), ").arg(address.port()));
		if (!there)
			std::printf("  wanted %s | %s\n  has    %s | %s | %s\n", qPrintable(to), with, qPrintable(words()), qPrintable(ways()), trouble().value(QStringLiteral("error")).toBool() ? "error" : "warning");
		// The same among the problems, with the first way as the link and the second beside it; and on its row in Transfers.
		const auto severity = problems()->index(rowOf(keys().value(0)), 0).data(ux::ProblemsModel::SeverityRole).toInt();
		const auto also = problems()->index(rowOf(keys().value(0)), 0).data(ux::ProblemsModel::AlsoRole).toString().replace(QStringLiteral("\u2026"), QStringLiteral("..."));
		return there && troubles() == QStringList{words()} && (severity >= 2) == error && (also.isEmpty() || QLatin1String(with).endsWith(also)) && also.isEmpty() == !QLatin1String(with).contains(QLatin1Char(',')) &&
		       problems()->fixOf(keys().value(0)).replace(QStringLiteral("\u2026"), QStringLiteral("...")) == QLatin1String(with).toString().section(QStringLiteral(", "), 0, 0);
	}
	// Of the last that was written.
	QString result()
	{
		int row = files.transfers()->rowCount() - 1;
		while (row > 0 && !files.transfers()->index(row).data(Transfers::UploadRole).toBool())
			--row;
		return files.transfers()->index(row).data(Transfers::ResultRole).toString();
	}

	qint64 sent = 0;
	int questions = 0, tabs = 0;
};

// What the device has when it is there again, each of the answers, and each way on from it.
void looks()
{
	const auto old = bytesOf(Who::Store, plan);
	{
		// All of it, and kept before the line went: settled, a line in the log, and nothing else.
		Looker p;
		CHECK(p.joins());
		const auto mine = p.cut(Wrong::LosesReadBack);
		CHECK(p.words().startsWith(QStringLiteral("plan.csv: ")) && p.joins() && await([&] { return p.troubles().isEmpty(); }, 8000) && p.trouble().isEmpty() && p.untouched() && p.address.held(Who::Store, plan) == mine);
		const auto line = lines(p.session.log()).filter(QStringLiteral("checked at")).value(0);
		std::printf("  %s\n  %s\n", qPrintable(line), qPrintable(p.result()));
		CHECK(line.startsWith(QStringLiteral("Files  plan.csv has what you sent at ")) && line.endsWith(QStringLiteral(". What it had is kept as ") + native(p.kept().value(0))) && p.result().startsWith(QStringLiteral("Written \u00b7 checked at ")) && p.files.whyNotWrite(plan) == QStringLiteral("your copy is the same as the device's file"));
	}
	{
		// Its keeping was not heard of: what stands there says nothing of a restart.
		Looker p;
		CHECK(p.joins());
		(void)p.cut(Wrong::LosesSave);
		CHECK(p.joins() && p.comes(QStringLiteral("plan.csv has your copy, but may lose it when the device restarts."), "Write again..., Put away", false) && p.untouched() && p.result().startsWith(QStringLiteral("Written, and may be lost when the device restarts \u00b7 checked at ")) && p.told.filter(QStringLiteral("Checking")).isEmpty());
		CHECK(p.goes("write") && p.asksToWrite("unkept") && p.answer(Files::Write) && p.idle() && p.troubles().isEmpty());
	}
	{
		// It has started anew and forgotten it. That the change was not made stays until somebody acts.
		Looker p;
		CHECK(p.joins());
		(void)p.cut(Wrong::LosesLater);
		p.address.restart(Who::Store);
		CHECK(p.joins() && p.comes(QStringLiteral("plan.csv is as it was before: nothing of your copy is there."), "Write again..., Put away", false) && p.untouched() && p.address.held(Who::Store, plan) == old);
		CHECK(p.goes("write") && p.asksToWrite("failed") && p.fact("before").toString().isEmpty() && p.answer(Files::Cancel));
		CHECK(p.goes("putAway") && p.troubles().isEmpty() && p.trouble().isEmpty() && p.quiet() && p.address.written() == p.sent);
	}
	for (const bool back : {false, true}) {
		// Part of each, and what it had can go back; the copy was changed since, and that makes no difference to it.
		Looker p;
		CHECK(p.joins());
		const auto mine = p.cut(Wrong::LosesLater);
		if (back) {
			CHECK(files::write(p.copy(plan), QByteArray(mine).replace("20.4", "20.3")));
			ux::DeviceBytes::changed();
		}
		CHECK(p.joins() && p.comes(QStringLiteral("plan.csv is part old, part new."), "Write again..., Put back what it had...", true) && p.untouched() && p.result().startsWith(QStringLiteral("Part old, part new \u00b7 checked at ")));
		// And then nothing goes on by itself: no row, no word and no line of the log is another one.
		int moved = 0;
		QTest::qWait(60);
		const auto log = lines(p.session.log());
		QObject hears;
		QObject::connect(p.files.transfers(), &Transfers::dataChanged, &hears, [&] { ++moved; });
		QObject::connect(&p.files, &Files::troubleChanged, &hears, [&] { ++moved; });
		QTest::qWait(back ? 2500 : 0);
		if (const auto now = lines(p.session.log()); moved > 0 || now != log)
			std::printf("  %d times said again, %s\n", moved, qPrintable(now.mid(0, now.size() - log.size()).join(QStringLiteral(" | "))));
		CHECK(moved == 0 && lines(p.session.log()) == log);
		CHECK((back ? p.goes("putBack") : p.goes("write")) && p.asksToWrite("partial") && p.fact("before") == p.kept().value(0) && p.fact("other").toBool() == back);
		if (!back) {
			CHECK(p.answer(Files::Write) && p.idle() && p.address.held(Who::Store, plan) == mine && p.troubles().isEmpty());
			continue;
		}
		// And that is cut too: it is looked at as well.
		p.ends(Wrong::LosesFirst, Files::PutBack);
		CHECK(p.joins() && p.comes(QStringLiteral("plan.csv is part old, part new."), "Put it back again...", true) && p.untouched());
		CHECK(p.goes("write") && p.asksToWrite("partial") && p.fact("back").toBool());
		p.ends(Wrong::LosesReadBack, Files::PutBack);
		CHECK(p.joins() && await([&] { return p.troubles().isEmpty(); }, 8000) && p.untouched() && p.address.held(Who::Store, plan) == old);
	}
	{
		// A colleague was there first. The words are of what was sent: the copy is another one by now.
		Looker p;
		CHECK(p.joins());
		const auto mine = p.cut(Wrong::LosesLater);
		p.address.puts(Who::Store, plan, QByteArray(old).replace("20.5", "19.9"));
		CHECK(files::write(p.copy(plan), QByteArray(mine).replace("20.4", "20.3")) && p.joins());
		ux::DeviceBytes::changed();
		CHECK(await([&] { return p.words().contains(QStringLiteral(" is neither what you sent at ")); }, 8000) && p.comes(p.words().section(QStringLiteral(" Store ("), 0, 0), "Open the device's file, Write again...", true) && p.untouched());
		std::printf("  %s\n", qPrintable(p.words()));
		// Another device's file of that name is not what is meant.
		const auto id = p.trouble().value(QStringLiteral("id")).toString();
		CHECK(p.turns(Who::OtherStore) && !p.files.goOn(id, QStringLiteral("open")) && p.files.problem().contains(QStringLiteral("this is another device")) && p.idle() && p.files.opened()->rowCount() == p.tabs && p.turns(Who::Store));
		CHECK(p.goes("open") && p.idle() && p.files.opened()->rowCount() == p.tabs + 1 && p.address.written() == p.sent && p.trouble().size() > 0);
		CHECK(p.goes("write") && p.asksToWrite("changed") && p.answer(Files::Write) && p.idle() && p.troubles().isEmpty());
	}
	{
		// It cannot be read; then it can, and a press looks again.
		Looker p;
		CHECK(p.joins());
		(void)p.cut(Wrong::LosesLater);
		p.address.breaks(plan);
		CHECK(p.joins() && await([&] { return p.words().startsWith(QStringLiteral("plan.csv cannot be read now: ")); }, 8000) && p.comes(p.words().section(QStringLiteral(" Store ("), 0, 0), "Check again", true) && p.untouched());
		std::printf("  %s\n", qPrintable(p.words()));
		p.address.breaks({});
		QTest::qWait(800);
		CHECK(p.words().startsWith(QStringLiteral("plan.csv cannot be read now")) && p.goes("check") && p.comes(QStringLiteral("plan.csv is part old, part new."), "Write again..., Put back what it had...", true) && p.untouched());
	}
	{
		// Another firmware, which does not have it.
		Looker p;
		CHECK(p.joins());
		(void)p.cut(Wrong::LosesLater);
		p.address.turn(Who::EmptyStore);
		CHECK(p.connects() && p.comes(QStringLiteral("plan.csv is not on the device now."), "Check again", true) && p.untouched());
		CHECK(p.goes("check") && p.comes(QStringLiteral("plan.csv is not on the device now."), "Check again", true));
		p.address.turn(Who::Store);
		CHECK(p.closes() && p.joins() && p.goes("check") && p.comes(QStringLiteral("plan.csv is part old, part new."), "Write again..., Put back what it had...", true) && p.untouched());
	}
}

// When it does not look by itself, and what makes it stop.
void looksNot()
{
	const auto maybe = [](Looker& p, const char* why) { return p.comes(QStringLiteral("plan.csv may be part old, part new.%1").arg(QLatin1String(why)), "Write again..., Check it (about 1 s)", true); };
	const auto part = [](Looker& p) { return p.comes(QStringLiteral("plan.csv is part old, part new."), "Write again..., Put back what it had...", true); };
	{
		// It does not say who it is: never by itself; a person who knows may press, and the answer has the place.
		Looker p(Who::NamelessStore);
		CHECK(p.joins());
		(void)p.cut(Wrong::LosesLater);
		CHECK(p.joins());
		const auto before = p.address.received();
		CHECK(await([&] { return p.words().contains(QStringLiteral("This device does not say which one it is, so it was not checked.")); }, 3000));
		QTest::qWait(2500);
		std::printf("  %s | %s\n", qPrintable(p.words()), qPrintable(p.ways()));
		CHECK(p.address.received() == before && p.untouched() && p.ways() == QStringLiteral("Write again..., Check it (about 1 s)"));
		CHECK(p.goes("check") && await([&] { return p.words().startsWith(QStringLiteral("plan.csv is part old, part new. 127.0.0.1:%1, checked at ").arg(p.address.port())); }, 5000) && p.untouched());
	}
	{
		// Another one first: that is not it, and nothing of its is read. Then the first one again.
		Looker p;
		CHECK(p.joins());
		(void)p.cut(Wrong::LosesLater);
		const auto id = p.trouble().value(QStringLiteral("id")).toString();
		p.whom = Who::OtherStore;
		p.address.turn(Who::OtherStore);
		CHECK(p.joins());
		const auto before = p.address.received();
		QTest::qWait(2500);
		CHECK(p.address.received() == before && p.troubles().value(0).contains(QStringLiteral("Writing stopped")) && !p.files.goOn(id, QStringLiteral("check")) && p.files.problem().contains(QStringLiteral("this is another device")) && p.untouched());
		std::printf("  %s\n", qPrintable(p.files.problem()));
		p.whom = Who::Store;
		p.address.turn(Who::Store);
		CHECK(p.closes() && p.joins() && part(p) && p.untouched());
	}
	{
		// The line goes twice while it is looked at: no third time by itself.
		Looker p;
		CHECK(p.joins());
		(void)p.cut(Wrong::LosesLater);
		for (int time = 0; time < 2; ++time) {
			CHECK(p.joins());
			p.address.slow(150);
			CHECK(await([&] { return p.files.transfers()->lookProgress() > 0; }, 8000));
			p.address.cut();
			CHECK(await([&] { return !p.session.connected(); }));
			p.address.slow(0);
		}
		CHECK(p.joins() && maybe(p, " The connection went twice while it was checked."));
		const auto before = p.address.received();
		QTest::qWait(2500);
		CHECK(p.address.received() == before && p.goes("check") && part(p) && p.untouched());
	}
	{
		// Its reading took more than ten seconds before: a button that says how long.
		Looker p;
		CHECK(p.joins());
		(void)p.edits(plan, '#');
		CHECK(files::write(p.copy(plan), files::read(p.copy(plan)).replace("20.5", "20.4")) && p.files.write(plan) && p.asksToWrite());
		p.address.slow(2700);
		p.address.goesWrong(Wrong::LosesLater);
		CHECK(p.answer(Files::Write) && await([&] { return p.address.written() > 0; }, 30000));
		p.address.slow(0);
		CHECK(p.idle() && await([&] { return !p.session.connected(); }) && p.joins());
		p.sent = p.address.written();
		p.questions = int(p.asked.size());
		p.tabs = p.files.opened()->rowCount();
		CHECK(await([&] { return p.ways().contains(QStringLiteral("Check it (about 1")); }, 3000));
		std::printf("  %s | %s\n", qPrintable(p.words()), qPrintable(p.ways()));
		const auto before = p.address.received();
		QTest::qWait(2500);
		CHECK(p.address.received() == before && p.goes("check") && part(p) && p.untouched());
	}
	{
		// A file that a person opens goes first, and it is looked at after that. How far it is, is said where it takes longer than a second; and Cancel is for good.
		Looker p;
		CHECK(p.joins());
		(void)p.cut(Wrong::LosesLater);
		CHECK(p.joins());
		p.address.slow(300);
		CHECK(await([&] { return p.files.transfers()->lookProgress() > 0; }, 8000) && p.files.open(note) && p.files.transfers()->lookProgress() < 0 && p.files.transfers()->activeCount() == 1 && p.idle());
		++p.tabs;
		CHECK(await([&] { return p.words().startsWith(QStringLiteral("Checking plan.csv, ")); }, 8000) && p.ways() == QStringLiteral("Cancel") && p.trouble().value(QStringLiteral("checking")).toBool() && p.trouble().value(QStringLiteral("error")).toBool());
		std::printf("  %s\n", qPrintable(p.words()));
		CHECK(lines(p.session.log()).filter(QStringLiteral("Checking")).isEmpty() && await([&] { return p.result().startsWith(QStringLiteral("Checking, ")) && p.troubles() == QStringList{p.words()}; }, 300));
		CHECK(p.goes("cancel") && maybe(p, "") && p.result().startsWith(QStringLiteral("Writing stopped")) && p.files.transfers()->lookProgress() < 0);
		QTest::qWait(400);
		p.address.slow(0);
		const auto before = p.address.received();
		QTest::qWait(2500);
		CHECK(p.address.received() == before && p.untouched() && p.goes("check") && part(p));
	}
	{
		// Written again before it was looked at: there is nothing to look at any more.
		Looker p;
		CHECK(p.joins());
		const auto mine = p.cut(Wrong::LosesLater);
		CHECK(p.joins());
		// A question stops it too, and while one is there it does not begin.
		p.address.slow(300);
		CHECK(await([&] { return p.files.transfers()->lookProgress() >= 0; }, 8000) && p.files.write(plan) && await([&] { return p.fact("what") == QStringLiteral("write"); }) && p.files.transfers()->lookProgress() < 0);
		p.address.slow(0);
		QTest::qWait(2000);
		CHECK(p.files.transfers()->lookProgress() < 0 && !p.files.goOn(p.trouble().value(QStringLiteral("id")).toString(), QStringLiteral("check")) && p.words().contains(QStringLiteral("Writing stopped")) && p.answer(Files::Write) && p.idle() && p.troubles().isEmpty() && p.address.held(Who::Store, plan) == mine);
		const auto before = p.address.received();
		QTest::qWait(2000);
		CHECK(p.address.received() == before && p.troubles().isEmpty());
	}
}

// Whoever hears of it may take the whole session away in that very moment, while the file is read and as it is judged. All of them at once, for each has to wait.
void looksGoodbye()
{
	using Hears = std::function<void(ux::TelemetrySession&, const std::function<void()>&)>;
	const auto of = [](auto signal) -> Hears { return [signal](ux::TelemetrySession& session, const std::function<void()>& go) { QObject::connect(session.files(), signal, session.files(), [go] { go(); }); }; };
	const auto ofRows = [](auto signal) -> Hears { return [signal](ux::TelemetrySession& session, const std::function<void()>& go) { QObject::connect(session.files()->transfers(), signal, session.files(), [go] { go(); }); }; };
	const auto ofProblems = [](auto signal) -> Hears { return [signal](ux::TelemetrySession& session, const std::function<void()>& go) { QObject::connect(session.log()->problems(), signal, session.files(), [go] { go(); }); }; };
	const std::vector<Hears> heard{of(&Files::troubleChanged), of(&Files::copiesChanged), of(&Files::writingChanged), ofRows(&Transfers::lookProgressed), ofRows(&Transfers::dataChanged),
	                               ofProblems(&ux::ProblemsModel::changed), ofProblems(&ux::ProblemsModel::dataChanged), ofProblems(&ux::ProblemsModel::rowsRemoved)};
	struct Guest {
		Address address{Who::Store};
		QTemporaryDir dir;
		std::unique_ptr<ux::TelemetrySession> session;
		const Hears* hears = nullptr;
		int left = 0;
		bool listens = false, went = false;
	};
	std::vector<std::unique_ptr<Guest>> guests;
	for (const auto how : {Wrong::LosesLater, Wrong::LosesReadBack})
		for (const auto& hears : heard)
			for (int skip = 0; skip < 3; ++skip) {
				auto guest = std::make_unique<Guest>();
				guest->hears = &hears;
				guest->left = skip;
				guest->session = std::make_unique<ux::TelemetrySession>();
				auto& session = *guest->session;
				session.setPort(guest->address.port());
				session.setAllowChanges(true);
				auto* files = session.files();
				files->setFolder(guest->dir.filePath(QStringLiteral("devices")));
				QObject::connect(files, &Files::asked, files, [] {});
				const auto copy = guest->dir.filePath(QStringLiteral("devices/")) + files::folderOf(Who::Store) + plan;
				CHECK(files::connects(session) && files->open(plan) && await([&] { return !files->list()->loading(); }) && files::idle(*files) && files::write(copy, files::read(copy).replace("20.5", "20.4")));
				ux::DeviceBytes::changed();
				guest->address.goesWrong(how);
				CHECK(files->write(plan) && await([&] { return files->question().value(QStringLiteral("what")) == QStringLiteral("write"); }) && files->answer(files->question().value(QStringLiteral("number")).toInt(), Files::Write));
				CHECK(files::idle(*files) && await([&] { return !session.connected(); }));
				guests.push_back(std::move(guest));
			}
	int acted = 0;
	for (const auto& each : guests)
		CHECK(each->session->open());
	(void)await([&] {
		for (const auto& each : guests)
			if (each->session && !each->listens && each->session->files()->transfers()->lookProgress() >= 0) {
				each->listens = true;
				(*each->hears)(*each->session, [&acted, guest = each.get()] {
					if (guest->left-- != 0 || guest->went)
						return;
					guest->went = true;
					++acted;
					files::poison(true);
					guest->session.reset();
				});
			}
		return std::all_of(guests.begin(), guests.end(), [](const auto& each) { return !each->session || (each->listens && each->session->files()->transfers()->lookProgress() < 0); });
	}, 9000);
	QTest::qWait(20);
	files::poison(false);
	const auto listened = std::count_if(guests.begin(), guests.end(), [](const auto& each) { return each->listens; });
	std::printf("  %d looked at, %d went meanwhile\n", int(listened), acted);
	CHECK(listened == qsizetype(guests.size()) && acted >= 16);
}

// Beside a poll of two values over a serial line: none of its readings is left out for that; and where there is no room for a piece of 2 KiB it is not read.
void looksBeside()
{
	struct Line {
		const char* what;
		int baud, interval;
		bool reads;
	};
	for (const auto& [what, baud, interval, reads] : {Line{"115200, every 250 ms", 115200, 250, true}, {"115200, every 100 ms", 115200, 100, false}, {"921600, every 50 ms", 921600, 50, true}, {"115200, nobody", 115200, 0, true}}) {
		Looker p;
		CHECK(p.joins());
		p.address.baud(baud);
		ux::TelemetryTraces values;
		values.setSession(&p.session);
		if (interval > 0) {
			values.setInterval(interval);
			values.setPaths({QStringLiteral("room/Temperature"), QStringLiteral("room/Limit")});
		}
		(void)p.cut(Wrong::LosesLater);
		CHECK(p.joins());
		auto* traces = values.property("traces").value<QObject*>();
		const auto count = [&] {
			int out = 0;
			CHECK(traces && QMetaObject::invokeMethod(traces, "count", Q_RETURN_ARG(int, out), Q_ARG(QString, QStringLiteral("room/Temperature"))));
			return out;
		};
		CHECK(interval == 0 || await([&] { return count() > 3; }));
		// From one round to the next, as they arrive.
		QElapsedTimer took, since;
		double widest = 0;
		int seen = count();
		QTimer watch;
		watch.setTimerType(Qt::PreciseTimer);
		QObject::connect(&watch, &QTimer::timeout, &watch, [&] {
			if (const int now = count(); now != seen) {
				widest = since.isValid() ? std::max(widest, double(since.nsecsElapsed()) / 1e6) : 0;
				since.start();
				seen = now;
			}
		});
		watch.start(2);
		took.start();
		const int first = count();
		CHECK(await([&] { return p.words().startsWith(reads ? QStringLiteral("plan.csv is part old") : QStringLiteral("plan.csv may be part old")); }, 20000));
		const auto milliseconds = took.elapsed();
		const int during = count() - first;
		std::printf("  %-22s %s after %lld ms; %d readings then, the widest gap %.0f ms\n", what, reads ? "read" : "not read", milliseconds, during, widest);
		// One at the end may be on its way; the clock of a busy computer is not that of the line.
		CHECK(p.untouched() && (interval == 0 || (during >= int(milliseconds / interval) - 1 && widest < 1.9 * interval)));
	}
	// Values that the device sends by itself: behind a piece of 180 ms it would leave some out, so it is not read there; and on a quick line it is.
	for (const int baud : {115200, 0}) {
		Looker p;
		CHECK(p.joins());
		p.address.baud(baud);
		(void)p.cut(Wrong::LosesLater);
		CHECK(p.joins());
		int came = 0;
		quint64 missed = 0;
		QString problem;
		auto* connection = p.session.connection();
		using Session = telemetry::integration::qt::ConnectionSession;
		CHECK(await([&] { return connection->pushSupported(); }) && connection->watch(QStringList{QStringLiteral("room/Temperature")}, Session::WatchOptions::every(100), [&](const telemetry::integration::read_many::WatchValues& values, qint64) {
			++came;
			missed += values.missed;
		}, &problem));
		CHECK(await([&] { return p.words().startsWith(baud > 0 ? QStringLiteral("plan.csv may be part old") : QStringLiteral("plan.csv is part old")); }, 20000));
		std::printf("  sent by the device, %-9s %s; %d came, %llu left out\n", baud > 0 ? "115200:" : "no limit:", baud > 0 ? "not read" : "read", came, missed);
		CHECK(p.untouched() && came >= 10 && missed == 0);
	}
}
} // namespace

const std::vector<std::pair<const char*, void (*)()>>& files::lookScenarios()
{
	static const std::vector<std::pair<const char*, void (*)()>> all{{"look", looks}, {"look-not", looksNot}, {"look-goodbye", looksGoodbye}, {"look-beside", looksBeside}};
	return all;
}
