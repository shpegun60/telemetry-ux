// A write that was cut, and the same device there again: its file is read by itself, after everything else, and said what it has. Nothing is written by that,
// no question opens for it and no reading of a value is left out; another device is not asked, and one that does not say who it is only by a person. MIT.
#include "Program.hpp"
#include <Telemetry/Recording/TelemetryRecorder.hpp>
#include <Telemetry/TelemetryTraces.hpp>
#include <Telemetry/UX/DynamicConfiguratorProvider.hpp>
#include <integration/files/Client.hpp>
#include <QtCore/QElapsedTimer>
#include <QtCore/QRandomGenerator>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlQuery>
#include <algorithm>
#include <chrono>
#include <cmath>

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
		// On a busy computer an answer comes late, and a piece that fits but just may not fit: then there is the button.
		enum { No, Yes, Mostly } reads;
	};
	for (const auto& [what, baud, interval, reads] : {Line{"115200, every 500 ms", 115200, 500, Line::Yes}, {"115200, every 250 ms", 115200, 250, Line::Mostly}, {"115200, every 100 ms", 115200, 100, Line::No}, {"921600, every 50 ms", 921600, 50, Line::Mostly}, {"115200, nobody", 115200, 0, Line::Yes}}) {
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
		CHECK(await([&] { return p.words().startsWith(QStringLiteral("plan.csv is part old")) || p.words().startsWith(QStringLiteral("plan.csv may be part old")); }, 20000));
		const bool read = p.words().startsWith(QStringLiteral("plan.csv is part old"));
		CHECK(reads == Line::Mostly || read == (reads == Line::Yes));
		const auto milliseconds = took.elapsed();
		const int during = count() - first;
		std::printf("  %-22s %s after %lld ms; %d readings then, the widest gap %.0f ms\n", what, read ? "read" : "not read", milliseconds, during, widest);
		// One at the end may be on its way; the clock of a busy computer is not that of the line.
		CHECK(p.untouched() && (interval == 0 || (during >= int(milliseconds / interval) - 1 && widest < 1.9 * interval)));
	}
	// Values that the device sends by itself to a program that has asked for them without the library's Watchlist: nobody says when they come, so it is not read, on a quick line neither.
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
		CHECK(await([&] { return p.ways().contains(QStringLiteral("Check it (about 1 s)")); }, 5000) && p.words().startsWith(QStringLiteral("plan.csv may be part old")));
		std::printf("  sent by the device, %-9s not read; %d came, %llu left out\n", baud > 0 ? "115200:" : "no limit:", came, missed);
		CHECK(p.untouched() && came >= 3 && missed == 0);
	}
}

// A line that is slower than it was before the write, or that stops answering: ten seconds and no more, and the button says how long it would take on this one. What was tried is what
// was asked for; and one that the device never keeps is not taken for kept.
void looksLate()
{
	const auto button = [](Looker& p) { return p.ways().section(QStringLiteral("(about "), 1).section(QLatin1Char(' '), 0, 0).toInt(); };
	{
		Looker p;
		CHECK(p.joins());
		(void)p.cut(Wrong::LosesLater);
		p.address.baud(4800);
		CHECK(p.joins() && await([&] { return p.files.transfers()->lookProgress() >= 0; }, 5000));
		QElapsedTimer took;
		took.start();
		CHECK(await([&] { return p.files.transfers()->lookProgress() < 0; }, 12000));
		const auto milliseconds = took.elapsed();
		CHECK(p.words().startsWith(QStringLiteral("plan.csv may be part old, part new.")) && p.untouched() && milliseconds < 10000);
		const int said = button(p);
		took.start();
		CHECK(p.goes("check") && p.comes(QStringLiteral("plan.csv is part old, part new."), "Write again..., Put back what it had...", true, 30000) && p.untouched());
		std::printf("  4800 baud: left to the button after %lld ms, about %d s, and it took %lld ms\n", milliseconds, said, took.elapsed());
		CHECK(std::abs(said * 1000 - int(took.elapsed())) < 1500 && took.elapsed() > 10000);
	}
	{
		Looker p;
		CHECK(p.joins());
		(void)p.cut(Wrong::LosesLater);
		CHECK(p.joins());
		p.address.slow(60);
		CHECK(await([&] { return p.files.transfers()->lookProgress() >= 0; }, 5000));
		QElapsedTimer took;
		took.start();
		CHECK(await([&] { return p.files.transfers()->lookProgress() > 0; }, 5000));
		p.address.slow(12000);
		CHECK(await([&] { return p.files.transfers()->lookProgress() < 0; }, 20000));
		std::printf("  no answer comes: it stopped after %lld ms | %s\n", took.elapsed(), qPrintable(p.ways()));
		CHECK(took.elapsed() > 9800 && took.elapsed() < 10300 && p.untouched() && button(p) >= 1);
		p.address.slow(0);
	}
	{
		// The device never keeps this one: it is there, and that is no more than that.
		Looker p;
		CHECK(p.joins());
		const auto mine = p.edits(note, '#');
		CHECK(p.files.write(note) && p.asksToWrite());
		p.ends(Wrong::LosesReadBack, Files::Write);
		const auto words = [&] { return p.files.troubleOf(p.copy(note)).value(QStringLiteral("words")).toString(); };
		CHECK(p.joins() && await([&] { return words().startsWith(QStringLiteral("note.txt has your copy, but may lose it when the device restarts.")); }, 8000) && p.untouched() && p.troubles() == QStringList{words()} && p.address.held(Who::Store, note) == mine);
		std::printf("  %s\n", qPrintable(words()));
		p.address.restart(Who::Store);
		CHECK(p.closes() && p.joins() && p.address.held(Who::Store, note) != mine && p.troubles().size() == 1);
	}
	{
		// Somebody else has the line the whole time, and it goes twice while it is waited for: nothing was asked for, so that was no try.
		Looker p;
		CHECK(p.joins());
		(void)p.cut(Wrong::LosesLater);
		p.address.baud(115200);
		QTimer stranger;
		QObject::connect(&stranger, &QTimer::timeout, &stranger, [&] {
			if (auto* connection = p.session.connection(); connection && connection->filesSupported())
				(void)telemetry::integration::files::read(*connection, resource::FileIndex(0), resource::Cursor(0), [](const telemetry::integration::files::ReadResult&) noexcept {});
		});
		stranger.start(100);
		for (int time = 0; time < 3; ++time) {
			CHECK(p.joins() && await([&] { return p.files.transfers()->lookProgress() >= 0; }, 5000));
			QTest::qWait(1300);
			CHECK(p.files.transfers()->lookProgress() == 0);
			if (time == 2)
				break;
			p.address.cut();
			CHECK(await([&] { return !p.session.connected(); }));
		}
		stranger.stop();
		CHECK(p.comes(QStringLiteral("plan.csv is part old, part new."), "Write again..., Put back what it had...", true) && p.untouched());
	}
}

// Any pace, any line, whoever polls: a plot, a recorder, the Watchlist, whose values the device sends by itself; there before the cut, begun in the middle of the reading, stopped and
// begun again. Each of them twice at once, with the file read and without it: as many readings, and no gap that is longer. Who begins in the middle waits for the piece that is on its
// way, and for no other.
struct Among {
	enum Kind { Plot, Recorder, Watchlist };
	// Begins once the file is being read.
	static constexpr int meanwhile = -2;
	int seed = 0, baud = 0, interval = 0, from = 0, until = whole, again = whole;
	Kind kind = Plot;
	double piece = 0;
	// The line was quicker before the write than it is after it.
	bool slower = true;
	static constexpr int whole = 9000;
	static double pieceOf(int baud) { return 2084 * 10000.0 / baud; }

	Among(int seed, int baud, int interval, int from, Kind kind) : seed(seed), baud(baud), interval(interval), from(from), kind(kind), piece(pieceOf(baud)) {}
	explicit Among(int seed) : seed(seed), slower(seed % 2 == 0)
	{
		QRandomGenerator chance(quint32(seed) * 2654435761U + 17);
		const auto between = [&](double low, double high) { return low + chance.generateDouble() * (high - low); };
		baud = std::array{9600, 19200, 57600, 115200, 115200, 460800, 921600}[std::size_t(chance.bounded(7))];
		piece = pieceOf(baud);
		// A round of two values is some 200 bytes: what the line cannot carry without a file is nothing to learn from.
		interval = int(std::clamp(piece * between(0.3, 3), std::max(40.0, 3 * 200 * 10000.0 / baud), 2500.0));
		kind = Kind(chance.bounded(3));
		from = chance.bounded(5) < 2 ? -1 : int(between(0, 3000));
		until = chance.bounded(3) == 0 ? std::max(from, 0) + int(between(500, 3000)) : whole;
		again = until < whole && chance.bounded(2) == 0 ? until + int(between(200, 1500)) : whole;
	}
	QString words() const
	{
		return QStringLiteral("%1: %2 baud, %3 every %4 ms, from %5 to %6%7").arg(seed).arg(baud).arg(kind == Plot ? "a plot" : kind == Recorder ? "a recorder" : "the Watchlist").arg(interval)
		    .arg(from == meanwhile ? QStringLiteral("the middle of it") : from < 0 ? QStringLiteral("before it") : QString::number(from)).arg(until)
		    .arg(again < whole ? QStringLiteral(", and again from %1").arg(again) : QString());
	}
};
struct Side {
	Side(const Among& how, bool looks) : how(how), looks(looks)
	{
		p = std::make_unique<Looker>();
		CHECK(p->joins());
		if (!how.slower)
			p->address.baud(how.baud);
		(void)p->cut(Wrong::LosesLater);
		if (!looks)
			CHECK(p->goes("putAway"));
		p->address.baud(how.baud);
		QObject::connect(p->files.transfers(), &Transfers::lookProgressed, &p->files, [this] { pieces.push_back(now()); });
		if (how.from == -1)
			polls(true);
	}
	void polls(bool on)
	{
		const QStringList paths{QStringLiteral("room/Temperature"), QStringLiteral("room/Limit")};
		if (how.kind == Among::Plot) {
			if (!plot) {
				plot = std::make_unique<ux::TelemetryTraces>();
				plot->setInterval(how.interval);
				plot->setSession(&p->session);
			}
			plot->setPaths(on ? paths : QStringList{});
		} else if (how.kind == Among::Recorder) {
			if (!recorder) {
				recorder = std::make_unique<ux::TelemetryRecorder>();
				recorder->setFile(p->dir.filePath(QStringLiteral("night.sqlite")));
				recorder->setInterval(how.interval);
				recorder->setPaths(paths);
				recorder->setSession(&p->session);
			}
			recorder->setActive(on);
		} else {
			auto* provider = p->session.provider();
			if (!watched) {
				watched = true;
				QObject::connect(provider, &ux::DynamicConfiguratorProvider::watchCompleted, &p->files, [this](const ux::WatchFrame&) { ++frames; });
			}
			if (provider->watchCount() == 0) {
				(void)provider->addWatchPaths(paths);
				provider->setWatchIntervalMs(how.interval);
			}
			if (on)
				wantsWatch = true;
			else
				provider->stopWatch();
		}
		polling = on;
		if (on)
			segments.push_back({.from = now()});
		else
			segments.back().until = now();
	}
	// By the clock that a recording has its times from.
	static double now() { return double(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count()) / 1e6; }
	int count() const
	{
		if (how.kind == Among::Plot) {
			int out = 0;
			if (plot)
				QMetaObject::invokeMethod(plot->property("traces").value<QObject*>(), "count", Q_RETURN_ARG(int, out), Q_ARG(QString, QStringLiteral("room/Temperature")));
			return out;
		}
		return frames;
	}
	// A few times a millisecond at best: when a reading has come.
	void turn()
	{
		const double at = now() - began;
		sent |= how.kind == Among::Watchlist && p->session.connection() && p->session.connection()->watchState() == telemetry::integration::qt::ConnectionSession::WatchState::Running;
		sent |= how.kind == Among::Watchlist && p->session.connection() && p->session.connection()->watchState() == telemetry::integration::qt::ConnectionSession::WatchState::Running;
		if (wantsWatch && p->session.provider()->watchReadable()) {
			wantsWatch = false;
			p->session.provider()->startWatch();
		}
		const bool begins = how.from >= 0 ? at >= how.from : how.from == Among::meanwhile && (looks ? p->files.transfers()->lookProgress() > 0 : beside && !beside->segments.empty());
		if (!polling && begins && segments.empty())
			polls(true);
		else if (polling && at >= how.until && how.until < Among::whole && segments.size() == 1)
			polls(false);
		else if (!polling && at >= how.again && how.again < Among::whole && segments.size() == 1)
			polls(true);
		if (const int all = count(); all != seen) {
			seen = all;
			if (polling && !segments.empty())
				segments.back().times.push_back(now());
		}
	}
	// What is there of it, for somebody who looks why: when each piece came, and each reading.
	void tells() const
	{
		QStringList out;
		for (const double each : pieces)
			out << QStringLiteral("[%1]").arg(int(each - began));
		for (const auto& [times, from, until] : segments) {
			out << QStringLiteral("| from %1:").arg(int(from - began));
			for (const double each : times)
				out << QString::number(int(each - began));
			out << QStringLiteral("until %1").arg(int(until - began));
		}
		std::printf("    %s %s\n", looks ? "with it" : "without", qPrintable(out.join(QLatin1Char(' '))));
	}
	void ends()
	{
		if (polling)
			polls(false);
		if (!recorder)
			return;
		// What stands in its file, by the times there.
		const auto file = recorder->file();
		CHECK(await([&] { return !recorder->recording(); }, 5000));
		recorder.reset();
		{
			auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("night"));
			db.setDatabaseName(file);
			QSqlQuery rows(db.open() ? db : QSqlDatabase());
			CHECK(rows.exec(QStringLiteral("SELECT end_ns FROM batches WHERE status=0 ORDER BY end_ns")));
			while (rows.next()) {
				const double time = double(rows.value(0).toLongLong()) / 1e6;
				const auto of = std::find_if(segments.rbegin(), segments.rend(), [&](const Segment& each) { return each.from <= time; });
				if (of != segments.rend())
					of->times.push_back(time);
			}
		}
		QSqlDatabase::removeDatabase(QStringLiteral("night"));
	}
	struct Came {
		int readings = 0, left = 0;
		double widest = 0, waited = 0;
	};
	Came came() const
	{
		Came out;
		for (const auto& [times, from, until] : segments) {
			// It waits until it is stopped, where nothing came.
			out.waited = std::max(out.waited, (times.empty() ? until : times[0]) - from);
			if (times.empty())
				continue;
			out.left += std::max(0, int((until - times.back()) / how.interval) - 1);
			out.readings += int(times.size());
			for (std::size_t each = 1; each < times.size(); ++each) {
				const double gap = times[each] - times[each - 1];
				out.widest = std::max(out.widest, gap);
				out.left += std::max(0, int(std::lround(gap / how.interval)) - 1);
			}
		}
		return out;
	}
	Among how;
	bool looks = false, polling = false, watched = false, wantsWatch = false, sent = false;
	// The same without the file.
	const Side* beside = nullptr;
	std::unique_ptr<Looker> p;
	std::unique_ptr<ux::TelemetryTraces> plot;
	std::unique_ptr<ux::TelemetryRecorder> recorder;
	int frames = 0, seen = 0;
	double began = 0;
	std::vector<double> pieces;
	// From when until when somebody polls, and when his readings came.
	struct Segment {
		std::vector<double> times{};
		double from = 0, until = 0;
	};
	std::vector<Segment> segments;
};
struct Arranged {
	int read = 0, button = 0, busy = 0, again = 0;

	// Those that lost something by the file.
	std::vector<Among> run(const std::vector<Among>& all, bool last)
	{
		std::vector<std::unique_ptr<Side>> sides;
		for (const auto& how : all)
			for (const bool looks : {true, false})
				sides.push_back(std::make_unique<Side>(how, looks));
		for (std::size_t at = 0; at < sides.size(); at += 2)
			sides[at + 1]->beside = sides[at].get();
		for (auto& each : sides)
			CHECK(each->p->session.open());
		for (auto& each : sides)
			CHECK(files::connects(each->p->session));
		for (auto& each : sides) {
			each->began = Side::now();
			each->seen = each->count();
			if (each->polling)
				each->segments.back().from = each->began;
		}
		QElapsedTimer clock;
		clock.start();
		(void)await([&] {
			for (auto& each : sides)
				each->turn();
			return clock.elapsed() > Among::whole;
		}, Among::whole + 2000);
		for (auto& each : sides)
			each->ends();
		std::vector<Among> wrong;
		for (std::size_t at = 0; at < sides.size(); at += 2) {
			auto &with = *sides[at], &without = *sides[at + 1];
			const auto one = with.came(), other = without.came();
			const bool known = with.p->words().startsWith(QStringLiteral("plan.csv is part old"));
			// What the computer itself has left out tells nothing of the file.
			const bool quiet = other.left == 0;
			const double slack = 30 + 0.1 * with.how.interval;
			const bool right = with.p->address.written() == with.p->sent && (known || with.p->ways().contains(QStringLiteral("Check it")) || with.p->files.transfers()->lookProgress() >= 0) &&
			                   (quiet ? one.left == 0 : one.left <= other.left + 3 + other.left / 4) && (!quiet || (one.widest <= std::max(other.widest, double(with.how.interval)) + slack && one.waited <= other.waited + with.how.piece * 1.15 + 2 * slack));
			std::printf("  %s%s; a piece takes %.0f: %s; readings %d and %d without, left out %d and %d, the widest gap %.0f and %.0f, the first after %.0f and %.0f%s\n", qPrintable(with.how.words()), with.sent ? ", sent by the device" : "", with.how.piece, known ? "read" : "a button", one.readings,
				            other.readings, one.left, other.left, one.widest, other.widest, one.waited, other.waited, right ? "" : "  <<<");
			if (!right || qEnvironmentVariableIsSet("TELEMETRY_TELLS")) {
				with.tells();
				without.tells();
			}
			if (!right) {
				if (last)
					std::printf("  %s | %s\n", qPrintable(with.p->words()), qPrintable(with.p->ways()));
				wrong.push_back(with.how);
				continue;
			}
			++(known ? read : button);
			busy += !quiet;
		}
		return wrong;
	}
	// A computer that stood still for a moment: by itself it is another thing, and what is wrong is so again.
	int wrong(const std::vector<Among>& all)
	{
		int bad = 0;
		for (const auto& how : run(all, false)) {
			++again;
			bad += !run({how}, false).empty() && !run({how}, true).empty();
		}
		return bad;
	}
};
// The five that lost some once, and a line that is slower than before with a round every second and a half or two.
void looksBegun()
{
	Arranged all;
	int seed = 0, bad = 0;
	for (const auto kind : {Among::Plot, Among::Recorder}) {
		std::vector<Among> some;
		for (const auto& [baud, interval] : {std::pair(115200, 100), {115200, 50}, {57600, 200}, {921600, 20}, {9600, 1000}})
			some.emplace_back(++seed, baud, interval, Among::meanwhile, kind);
		bad += all.wrong(some);
		some.clear();
		for (const auto& [baud, interval, from] : {std::tuple(9600, 1500, 0), {9600, 1800, 600}, {9600, 2000, 200}, {2400, 2500, 0}, {2400, 2500, 2000}})
			some.emplace_back(++seed, baud, interval, from, kind);
		bad += all.wrong(some);
	}
	std::printf("  %d read beside it, %d left to the button, %d tried again, %d wrong\n", all.read, all.button, all.again, bad);
	CHECK(bad == 0);
}
void looksAmong()
{
	const int seeds = qEnvironmentVariableIntValue("TELEMETRY_SEEDS") > 0 ? qEnvironmentVariableIntValue("TELEMETRY_SEEDS") : 18, first = qEnvironmentVariableIntValue("TELEMETRY_SEED");
	Arranged all;
	int bad = 0;
	for (int from = first; from < first + seeds; from += 6) {
		std::vector<Among> some;
		for (int seed = from; seed < std::min(from + 6, first + seeds); ++seed)
			some.emplace_back(seed);
		bad += all.wrong(some);
	}
	std::printf("  %d read beside it, %d left to the button, %d where the computer itself left some out; %d were tried again, %d wrong\n", all.read, all.button, all.busy, all.again, bad);
	CHECK(bad == 0 && (first != 0 || (all.read >= 1 && all.button >= 1)));
}
} // namespace

const std::vector<std::pair<const char*, void (*)()>>& files::lookScenarios()
{
	static const std::vector<std::pair<const char*, void (*)()>> all{{"look", looks}, {"look-not", looksNot}, {"look-goodbye", looksGoodbye}, {"look-beside", looksBeside}, {"look-late", looksLate}, {"look-begun", looksBegun}, {"look-among", looksAmong}};
	return all;
}
