// A write that was cut, and the same device there again: its file is read by itself where nobody reads values, and said what it has. Nothing is written by that,
// no question opens for it; another device is not asked, and one that does not say who it is only by a person. MIT.
#include "Program.hpp"
#include <Telemetry/Recording/TelemetryRecorder.hpp>
#include <Telemetry/TelemetryArray.hpp>
#include <Telemetry/TelemetryField.hpp>
#include <Telemetry/TelemetryTraces.hpp>
#include <Telemetry/UX/DeviceFileLive.hpp>
#include <Telemetry/UX/DeviceNames.hpp>
#include <Telemetry/UX/DeviceTree.hpp>
#include <Telemetry/UX/DynamicConfiguratorProvider.hpp>
#include <QtCore/QElapsedTimer>
#include <QtCore/QtEndian>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlQuery>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <numeric>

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
	bool sees(const std::function<bool()>& said) { return files::sees(files, copy(plan), said); }
	// It is being read by itself; false where the computer is too busy for that now, and there is the button.
	bool looks()
	{
		const auto reads = [&] { return files.transfers()->lookProgress() > 0; };
		CHECK(await([&] { return reads() || ways().contains(QStringLiteral("Check it")); }, 8000));
		return reads();
	}
	// It comes to say this: the words with the time taken out, and which ways there are.
	bool comes(const QString& to, const char* with, bool error, int milliseconds = 8000)
	{
		const auto now = [&] { return words().section(QStringLiteral(" Store ("), 0, 0); };
		const auto said = [&] { return now() == to; };
		const bool there = (to.startsWith(QStringLiteral("plan.csv may be")) ? await(said, milliseconds) : files::sees(files, copy(plan), said, milliseconds)) && ways() == QLatin1String(with) && trouble().value(QStringLiteral("error")).toBool() == error && words().contains(QStringLiteral(" Store (127.0.0.1:%1), ").arg(address.port()));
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

// How many of these ask for a piece of that file. How long each is, is asked for the list.
int askedFor(const QList<QByteArray>& requests, int index)
{
	return int(std::count_if(requests.begin(), requests.end(), [&](const QByteArray& each) { return each.size() >= 5 && each[0] == 3 && qFromLittleEndian<quint32>(each.constData() + 1) == quint32(index); }));
}
// What the device has when it is there again, each of the answers, and each way on from it.
void looks()
{
	const auto old = bytesOf(Who::Store, plan);
	{
		// All of it, and kept before the line went: settled, a line in the log, and nothing else.
		Looker p;
		CHECK(p.joins());
		const auto mine = p.cut(Wrong::LosesReadBack);
		CHECK(p.words().startsWith(QStringLiteral("plan.csv: ")) && p.joins() && p.sees([&] { return p.troubles().isEmpty(); }) && p.trouble().isEmpty() && p.untouched() && p.address.held(Who::Store, plan) == mine);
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
		// Locked for a while: a press asks nothing and says why.
		p.files.transfers()->setAllowChanges(false);
		CHECK(p.ways() == QStringLiteral("Write again..., Put away") && !p.goes("write") && p.files.question().isEmpty() && p.files.problem() == QStringLiteral("plan.csv was not written: changes to the device are locked."));
		p.files.transfers()->setAllowChanges(true);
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
		QTest::qWait(back ? 3000 : 0);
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
		CHECK(p.joins() && p.sees([&] { return p.troubles().isEmpty(); }) && p.untouched() && p.address.held(Who::Store, plan) == old);
	}
	{
		// A colleague was there first. The words are of what was sent: the copy is another one by now.
		Looker p;
		CHECK(p.joins());
		const auto mine = p.cut(Wrong::LosesLater);
		p.address.puts(Who::Store, plan, QByteArray(old).replace("20.5", "19.9"));
		CHECK(files::write(p.copy(plan), QByteArray(mine).replace("20.4", "20.3")) && p.joins());
		ux::DeviceBytes::changed();
		CHECK(p.sees([&] { return p.words().contains(QStringLiteral(" is neither what you sent at ")); }) && p.comes(p.words().section(QStringLiteral(" Store ("), 0, 0), "Open the device's file, Write again...", true) && p.untouched());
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
		CHECK(p.joins() && p.sees([&] { return p.words().startsWith(QStringLiteral("plan.csv cannot be read now: ")); }) && p.comes(p.words().section(QStringLiteral(" Store ("), 0, 0), "Check again", true) && p.untouched());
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

// A person calls the boards otherwise, here or in another program, while a write is not settled or is asked about: what stays on the screen is of the
// device, called as it is now, with its ID where another one has that name; and what is said once has the ID.
void looksNamed()
{
	QTemporaryDir own;
	auto& names = ux::DeviceNames::instance();
	names.setFile(own.filePath(QStringLiteral("device-names.json")));
	const auto first = QStringLiteral("S-0001"), second = QStringLiteral("S-0002");
	const auto calls = [&](const QString& id, const char* name) { return names.setName(id, QString::fromUtf8(name)).isEmpty(); };
	{
		Looker p;
		// Over the copy of the first one, whoever is there.
		const auto place = p.copy(plan);
		const auto of = [&](const QString& whose) {
			const auto wanted = QStringLiteral(" %1 (127.0.0.1:%2), ").arg(whose).arg(p.address.port());
			const bool good = p.troubles().size() == 1 && p.troubles().value(0).contains(wanted) && p.files.troubleOf(place).value(QStringLiteral("words")) == p.troubles().value(0);
			if (!good)
				std::printf("  wanted \"%s\"\n  has    %s\n  over   %s\n", qPrintable(wanted), qPrintable(p.troubles().join(QStringLiteral(" | "))), qPrintable(p.files.troubleOf(place).value(QStringLiteral("words")).toString()));
			return good;
		};
		CHECK(calls(first, "Pump 3") && p.joins());
		(void)p.cut(Wrong::LosesLater);
		CHECK(of(QStringLiteral("Pump 3")));
		// Nobody is there.
		const auto log = lines(p.session.log());
		CHECK(calls(first, "Pump 4") && of(QStringLiteral("Pump 4")) && lines(p.session.log()) == log);
		const auto id = p.trouble().value(QStringLiteral("id")).toString();
		p.whom = Who::OtherStore;
		p.address.turn(Who::OtherStore);
		CHECK(p.joins());
		CHECK(calls(second, "Pump 3"));
		std::printf("  %s, \"%s\" is there\n", qPrintable(p.session.connection()->deviceId()), qPrintable(p.files.device()));
		CHECK(p.files.device() == QStringLiteral("Pump 3") && of(QStringLiteral("Pump 4")));
		CHECK(calls(second, "Pump 4") && of(QStringLiteral("Pump 4, ID S-0001")));
		// Said once, and read later.
		for (const char* way : {"check", "open", "write"}) {
			CHECK(!p.files.goOn(id, QLatin1String(way)));
			std::printf("  %s\n", qPrintable(p.files.problem()));
			CHECK(p.files.problem().contains(QStringLiteral("Pump 4, ID S-0001")) && p.untouched());
		}
		CHECK(calls(second, "") && of(QStringLiteral("Pump 4")));
	}
	{
		// The question that is open.
		Writer p;
		CHECK(calls(first, "") && p.joins());
		p.edits(plan, '#');
		CHECK(p.files.write(plan) && p.asksToWrite() && p.fact("device") == QStringLiteral("Store S-0001"));
		const auto number = p.fact("number");
		const auto questions = p.asked.size();
		int told = 0;
		QObject::connect(&p.files, &Files::stateChanged, &p.files, [&] { ++told; });
		CHECK(calls(first, "Pump 3") && p.fact("device") == QStringLiteral("Pump 3") && p.fact("number") == number && p.asked.size() == questions && told > 0);
		CHECK(p.answer(Files::Cancel));
	}
	names.setFile({});
}

// When it does not look by itself, and what makes it stop.
void looksNot()
{
	const auto maybe = [](Looker& p, const char* why, const char* with = "Write again..., Check it (about 1 s)") { return p.comes(QStringLiteral("plan.csv may be part old, part new.%1").arg(QLatin1String(why)), with, true); };
	const auto part = [](Looker& p) { return p.comes(QStringLiteral("plan.csv is part old, part new."), "Write again..., Put back what it had...", true); };
	// Where the computer was too busy for it to be read by itself, once more.
	const auto tries = [](const std::function<bool()>& it) {
		int times = 1;
		while (times < 6 && !it())
			++times;
		CHECK(times < 6);
	};
	{
		// It does not say who it is: never by itself; a person who knows may press, and the answer has the place.
		Looker p(Who::NamelessStore);
		CHECK(p.joins());
		(void)p.cut(Wrong::LosesLater);
		CHECK(p.joins());
		const auto before = p.address.received();
		CHECK(await([&] { return p.words().contains(QStringLiteral("This device does not say which one it is, so it was not checked.")); }, 3000));
		QTest::qWait(3000);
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
		QTest::qWait(3000);
		CHECK(p.address.received() == before && p.troubles().value(0).contains(QStringLiteral("Writing stopped")) && !p.files.goOn(id, QStringLiteral("check")) && p.files.problem().contains(QStringLiteral("this is another device")) && p.untouched());
		std::printf("  %s\n", qPrintable(p.files.problem()));
		p.whom = Who::Store;
		p.address.turn(Who::Store);
		CHECK(p.closes() && p.joins() && part(p) && p.untouched());
	}
	tries([&] {
		// The line goes twice while it is looked at: no third time by itself.
		Looker p;
		CHECK(p.joins());
		(void)p.cut(Wrong::LosesLater);
		for (int time = 0; time < 2; ++time) {
			CHECK(p.joins());
			p.address.slow(40);
			if (!p.looks())
				return false;
			p.address.cut();
			CHECK(await([&] { return !p.session.connected(); }));
			p.address.slow(0);
		}
		CHECK(p.joins() && maybe(p, " The connection went twice while it was checked."));
		const auto before = p.address.received();
		QTest::qWait(3000);
		CHECK(p.address.received() == before && p.goes("check") && part(p) && p.untouched());
		return true;
	});
	{
		// Its reading took more than ten seconds before, each piece of it less than a tenth of one: a button that says how long, and nothing is asked for.
		Looker p;
		CHECK(p.joins());
		const auto mine = p.edits(table, '#');
		CHECK(p.files.write(table) && p.asksToWrite());
		p.address.slow(80);
		p.address.goesWrong(Wrong::LosesFirst);
		CHECK(p.answer(Files::Write) && await([&] { return p.address.written() > 0; }, 40000));
		p.address.slow(0);
		CHECK(p.idle() && await([&] { return !p.session.connected(); }) && p.joins());
		const int index = int(p.session.connection()->discoveredPaths().indexOf(table));
		const auto joined = p.address.requests().size();
		const auto ways = [&] { return p.files.troubleOf(p.copy(table)).value(QStringLiteral("ways")).toList(); };
		CHECK(await([&] { return ways().size() == 2 && ways()[1].toMap().value(QStringLiteral("text")).toString().startsWith(QStringLiteral("Check it (about 1")); }, 3000));
		std::printf("  %s\n", qPrintable(ways()[1].toMap().value(QStringLiteral("text")).toString()));
		QTest::qWait(3000);
		CHECK(askedFor(p.address.requests().sliced(joined), index) == 0 && p.files.goOn(p.files.troubleOf(p.copy(table)).value(QStringLiteral("id")).toString(), QStringLiteral("check")));
		// Only the first piece of it went, and that is as it was.
		CHECK(await([&] { return p.files.troubleOf(p.copy(table)).value(QStringLiteral("words")).toString().startsWith(QStringLiteral("table.bin is as it was before")); }, 20000) && askedFor(p.address.requests().sliced(joined), index) > 100 && mine.size() == 300000);
	}
	tries([&] {
		// A file that a person opens goes first, and it is looked at after that. How far it is, is said where it takes longer than a second; and Cancel is for good.
		Looker p;
		CHECK(p.joins());
		(void)p.cut(Wrong::LosesLater);
		CHECK(p.joins());
		p.address.slow(60);
		if (!p.looks())
			return false;
		CHECK(p.files.open(note) && p.files.transfers()->lookProgress() < 0 && p.files.transfers()->activeCount() == 1 && p.idle());
		++p.tabs;
		// A piece takes too long now for one that nobody waits for; a person does. How long he would is not known by one answer.
		p.address.slow(300);
		const auto* const two = "Write again..., Check it";
		CHECK(maybe(p, "", two) && p.goes("check") && await([&] { return p.words().startsWith(QStringLiteral("Checking plan.csv, ")); }, 8000) && p.ways() == QStringLiteral("Cancel") && p.trouble().value(QStringLiteral("checking")).toBool() && p.trouble().value(QStringLiteral("error")).toBool());
		std::printf("  %s\n", qPrintable(p.words()));
		CHECK(lines(p.session.log()).filter(QStringLiteral("Checking")).isEmpty() && await([&] { return p.result().startsWith(QStringLiteral("Checking, ")) && p.troubles() == QStringList{p.words()}; }, 300));
		CHECK(p.goes("cancel") && maybe(p, "", two) && p.result().startsWith(QStringLiteral("Writing stopped")) && p.files.transfers()->lookProgress() < 0);
		QTest::qWait(400);
		p.address.slow(0);
		const auto before = p.address.received();
		QTest::qWait(3000);
		CHECK(p.address.received() == before && p.untouched() && p.goes("check") && part(p));
		return true;
	});
	tries([&] {
		// Written again before it was looked at: there is nothing to look at any more.
		Looker p;
		CHECK(p.joins());
		const auto mine = p.cut(Wrong::LosesLater);
		CHECK(p.joins());
		// A question stops it too, and while one is there it does not begin.
		p.address.slow(60);
		if (!p.looks())
			return false;
		CHECK(p.files.write(plan) && await([&] { return p.fact("what") == QStringLiteral("write"); }) && p.files.transfers()->lookProgress() < 0);
		p.address.slow(0);
		QTest::qWait(3000);
		CHECK(p.files.transfers()->lookProgress() < 0 && !p.files.goOn(p.trouble().value(QStringLiteral("id")).toString(), QStringLiteral("check")) && p.words().contains(QStringLiteral("Writing stopped")) && p.answer(Files::Write) && p.idle() && p.troubles().isEmpty() && p.address.held(Who::Store, plan) == mine);
		const auto before = p.address.received();
		QTest::qWait(3000);
		CHECK(p.address.received() == before && p.troubles().isEmpty());
		return true;
	});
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

// Who reads values over the connection, each in his way: there before the connection, or begun in the middle of the reading. Some so seldom that nothing of them is on the line for long.
struct Reader {
	const char* what;
	std::function<void(Looker&)> begins;
	std::function<void()> ends;
};
std::vector<Reader> readersOf(QObject& holds)
{
	using Session = telemetry::integration::qt::ConnectionSession;
	const auto paths = QStringList{QStringLiteral("room/Temperature"), QStringLiteral("room/Limit")};
	std::vector<Reader> out;
	const auto add = [&]<class T>(const char* what, std::unique_ptr<T> made, std::function<void(Looker&, T&)> begins) {
		auto kept = std::make_shared<std::unique_ptr<T>>(std::move(made));
		out.push_back({what, [kept, begins](Looker& p) { begins(p, **kept); }, [kept] { kept->reset(); }});
	};
	add("a plot", std::make_unique<ux::TelemetryTraces>(), std::function<void(Looker&, ux::TelemetryTraces&)>([paths](Looker& p, ux::TelemetryTraces& it) {
		it.setInterval(200);
		it.setPaths(paths);
		it.setSession(&p.session);
	}));
	add("a value shown", std::make_unique<ux::TelemetryField>(), std::function<void(Looker&, ux::TelemetryField&)>([paths](Looker& p, ux::TelemetryField& it) {
		it.setPath(paths[0]);
		it.setInterval(20000);
		it.setSession(&p.session);
	}));
	add("an array", std::make_unique<ux::TelemetryArray>(), std::function<void(Looker&, ux::TelemetryArray&)>([](Looker& p, ux::TelemetryArray& it) {
		it.setPath(QStringLiteral("room/Curve"));
		it.setInterval(15000);
		it.setSession(&p.session);
	}));
	for (const bool well : {true, false})
		add(well ? "a recorder" : "a recorder without a file", std::make_unique<ux::TelemetryRecorder>(), std::function<void(Looker&, ux::TelemetryRecorder&)>([paths, well](Looker& p, ux::TelemetryRecorder& it) {
			it.setFile(p.dir.filePath(well ? QStringLiteral("night.sqlite") : QStringLiteral("nowhere/at all/night.sqlite")));
			it.setInterval(30000);
			it.setPaths(paths);
			it.setSession(&p.session);
			it.setActive(true);
		}));
	for (const bool sent : {false, true}) {
		auto of = std::make_shared<QPointer<ux::DynamicConfiguratorProvider>>();
		out.push_back({sent ? "the Watchlist, sent by the device" : "the Watchlist, polled", [&holds, of, paths, sent](Looker& p) {
			auto* provider = p.session.provider();
			*of = provider;
			provider->setWatchPushAllowed(sent);
			(void)provider->addWatchPaths(paths);
			provider->setWatchIntervalMs(300);
			const auto starts = [provider] {
				if (provider->watchReadable())
					provider->startWatch();
			};
			starts();
			QObject::connect(p.session.connection(), &Session::admissionChanged, &holds, [starts] { QTimer::singleShot(0, starts); });
		}, [of] {
			if (*of)
				(*of)->stopWatch();
		}});
	}
	{
		auto view = std::make_shared<std::unique_ptr<QObject>>();
		out.push_back({"values beside the tree", [&holds, view](Looker& p) {
			*view = std::make_unique<QObject>();
			auto* provider = p.session.provider();
			const auto wants = [provider, view] {
				auto* all = provider->endpoints();
				QVariantList rows;
				const std::function<void(const QModelIndex&)> walk = [&](const QModelIndex& at) {
					for (int row = 0; row < all->rowCount(at); ++row) {
						rows << QVariant::fromValue(all->index(row, 0, at));
						walk(all->index(row, 0, at));
					}
				};
				walk({});
				if (*view)
					(void)provider->tree()->previews()->setDemand(view->get(), rows);
			};
			wants();
			QObject::connect(p.session.connection(), &Session::admissionChanged, &holds, [wants] { QTimer::singleShot(0, wants); });
		}, [view] { view->reset(); }});
	}
	{
		auto live = std::make_shared<std::unique_ptr<ux::DeviceFileLive>>();
		out.push_back({"a file shown live", [live](Looker& p) {
			*live = std::make_unique<ux::DeviceFileLive>(p.session.connection(), p.files.list(), note);
			(*live)->setInterval(800);
			(*live)->setRunning(true);
		}, [live] { live->reset(); }});
	}
	// The program itself, which says nothing of it to anybody: by the connection's own calls.
	out.push_back({"the program's own watch", [&holds](Looker& p) {
		auto* connection = p.session.connection();
		const auto asks = [connection] {
			if (connection->pushSupported() && connection->watchState() == Session::WatchState::Off) {
				QString problem;
				(void)connection->watch(QStringList{QStringLiteral("room/Temperature")}, Session::WatchOptions::every(1000), [](const telemetry::integration::read_many::WatchValues&, qint64) {}, &problem);
			}
		};
		asks();
		QObject::connect(connection, &Session::admissionChanged, &holds, [asks] { QTimer::singleShot(0, asks); });
	}, [] {}});
	for (const bool many : {false, true}) {
		auto timer = std::make_shared<std::unique_ptr<QTimer>>();
		out.push_back({many ? "the program's own readMany" : "the program's own read", [timer, many](Looker& p) {
			*timer = std::make_unique<QTimer>();
			auto* connection = p.session.connection();
			const auto asks = [connection, many] {
				if (!connection->ready())
					return;
				if (const std::array<std::uint32_t, 1> ids{connection->endpoint(QStringLiteral("room/Temperature")).id()}; many)
					(void)connection->readMany(ids, [](const telemetry::integration::read_many::ReadManyResult&) noexcept {});
				else
					(void)connection->endpoint(QStringLiteral("room/Temperature")).read([](const telemetry::integration::dynamic::DynamicResult&) noexcept {});
			};
			QObject::connect(timer->get(), &QTimer::timeout, connection, asks);
			(*timer)->start(1500);
			QObject::connect(connection, &Session::admissionChanged, timer->get(), [asks] { QTimer::singleShot(0, asks); });
			asks();
		}, [timer] { timer->reset(); }});
	}
	return out;
}
// Somebody reads values, in whatever way: nothing of the file is asked for then. It is counted at the other end of the line, and not by the clock: what was asked for since.
void looksReaders()
{
	struct Case {
		Looker p;
		QObject holds;
		Reader reader;
		std::size_t which = 0;
		int index = -1;
		// How many requests there were before the connection, and when he began, -1 while he has not.
		qsizetype joined = 0, begun = -1;

		int since(qsizetype from) const { return askedFor(p.address.requests().sliced(from), index); }
		// Only the button, with the words as they were.
		bool stays() const { return p.ways().contains(QStringLiteral("Check it")) && p.words().startsWith(QStringLiteral("plan.csv may be part old, part new.")) && p.files.transfers()->lookProgress() < 0; }
		// What stood there where a wait came to nothing.
		QString stands()
		{
			auto* connection = p.session.connection();
			return QStringLiteral("connected %1, identity %2, busy %3, asked %4 since it joined and %5 since he began, looked at %6, \"%7\", \"%8\"; %9")
			    .arg(QString::number(connected(p.session)), QString::number(int(connection->identityState())), QString::number(connection->busy()), QString::number(index < 0 ? -1 : since(joined)),
			         QString::number(index < 0 || begun < 0 ? -1 : since(begun)), QString::number(p.files.transfers()->lookProgress()), p.words(), p.ways(), lines(p.session.log()).mid(0, 3).join(QStringLiteral(" | ")));
		}
	};
	QObject none;
	const auto ways = readersOf(none);
	std::vector<QString> said(ways.size());
	int beside = 0, middle = 0, after = 0, alone = 0;
	// There before the connection; or begun when so many pieces have been asked for, and the last is on its way.
	const auto round = [&](int when, const std::vector<std::size_t>& whom) {
		std::vector<std::size_t> again;
		std::vector<std::unique_ptr<Case>> all;
		const auto every = [&](const std::function<bool(Case&)>& is, int milliseconds) {
			const bool all_ = await([&] { return std::all_of(all.begin(), all.end(), [&](const auto& each) { return is(*each); }); }, milliseconds);
			for (const auto& each : all)
				if (!all_ && !is(*each))
					std::printf("  %s, begun after %d: not in %d ms: %s\n", ways[each->which].what, when, milliseconds, qPrintable(each->stands()));
			return all_;
		};
		for (const auto which : whom) {
			auto& it = *all.emplace_back(std::make_unique<Case>());
			it.which = which;
			it.reader = readersOf(it.holds)[which];
			CHECK(it.p.joins());
			(void)it.p.cut(Wrong::LosesLater);
			// A piece of it takes some 180 ms: there is time to come in the middle.
			it.p.address.baud(115200);
			if (when < 0)
				it.reader.begins(it.p);
			it.joined = it.p.address.requests().size();
		}
		for (auto& each : all)
			CHECK(each->p.session.open());
		CHECK(every([](Case& it) { return connected(it.p.session); }, 20000));
		for (auto& each : all)
			each->index = int(each->p.session.connection()->discoveredPaths().indexOf(plan));
		if (when > 0) {
			CHECK(every([&](Case& it) {
				if (it.begun < 0 && it.since(it.joined) >= when) {
					it.reader.begins(it.p);
					it.begun = it.p.address.requests().size();
				}
				return it.begun >= 0 || it.stays();
			}, 20000));
			// The computer was too busy for it to be read by itself so far.
			std::erase_if(all, [&](const auto& each) {
				if (each->begun < 0)
					again.push_back(each->which);
				return each->begun < 0;
			});
		}
		CHECK(every([](Case& it) { return it.stays(); }, 12000));
		QTest::qWait(500);
		for (auto& each : all) {
			auto& it = *each;
			const int then = it.since(when < 0 ? it.joined : it.begun);
			said[it.which] += QStringLiteral("%1 %2").arg(when < 0 ? QStringLiteral("there before:") : QStringLiteral(", begun after %1:").arg(when)).arg(then);
			(when < 0 ? beside : after) += then;
			CHECK(it.stays() && it.p.untouched());
			if (when < 0) {
				CHECK(then == 0);
				continue;
			}
			// None once he has asked; one may leave in the turn in which he begins.
			const auto his = it.p.address.requests().sliced(it.begun);
			const auto first = std::find_if(his.begin(), his.end(), [&](const QByteArray& one) { return askedFor({one}, it.index) == 0; });
			CHECK(then <= 1 && first != his.end() && askedFor(his.sliced(first - his.begin()), it.index) == 0);
			++middle;
		}
		if (when > 1)
			return again;
		// They go: it is the button still, and that does it.
		for (auto& each : all) {
			each->reader.ends();
			each->p.session.connection()->stopWatching();
		}
		QTest::qWait(3000);
		for (auto& each : all)
			CHECK(each->stays() && each->p.goes("check"));
		CHECK(every([](Case& it) { return it.p.words().startsWith(QStringLiteral("plan.csv is part old, part new.")); }, 20000));
		for (auto& each : all)
			CHECK(each->p.untouched());
		return again;
	};
	for (const int when : {-1, 1, 3, 5}) {
		std::vector<std::size_t> whom(ways.size());
		std::iota(whom.begin(), whom.end(), std::size_t{0});
		for (int time = 0; time < 4 && !whom.empty(); ++time)
			whom = round(when, whom);
	}
	for (std::size_t which = 0; which < ways.size(); ++which)
		std::printf("  %-36s %s\n", ways[which].what, qPrintable(said[which]));
	// Nobody reads, or nobody does any more: it is read.
	for (const bool was : {false, true}) {
		Looker p;
		CHECK(p.joins());
		p.address.baud(115200);
		(void)p.cut(Wrong::LosesLater);
		auto plot = std::make_unique<ux::TelemetryTraces>();
		if (was) {
			plot->setInterval(100);
			plot->setPaths({QStringLiteral("room/Temperature")});
			plot->setSession(&p.session);
		}
		const auto joined = p.address.requests().size();
		CHECK(files::connects(p.session));
		if (was)
			CHECK(await([&] { return p.address.requests().size() > joined + 20; }));
		plot.reset();
		CHECK(p.joins() && p.comes(QStringLiteral("plan.csv is part old, part new."), "Write again..., Put back what it had...", true) && p.untouched());
		alone += askedFor(p.address.requests().sliced(joined), int(p.session.connection()->discoveredPaths().indexOf(plan)));
	}
	std::printf("  asked for of the file: %d beside %d ways of reading, %d after somebody began in the middle, %d times; %d where nobody reads\n", beside, int(ways.size()), after, middle, alone);
	CHECK(beside == 0 && middle >= int(ways.size()) && alone > 10);
}

// What the button may say, by answers of given times: nothing here waits for a line, or for a computer that is at something else.
void lookTimes()
{
	using Pace = Transfers::Pace;
	using Answer = Transfers::Answer;
	struct Given {
		const char* what;
		qint64 bytes;
		Pace before;
		Answer least, most;
		qint64 from, to;
	};
	for (const auto& it : std::vector<Given>{
	         {"4,800 baud, after a quick write", 5000, {50, 1024}, {41, 85}, {89, 185}, 10000, 11500},
	         {"115,200 baud, 12 ms an answer", 65536, {6200, 2016}, {41, 15.6}, {1049, 103}, 5500, 7000},
	         {"40 ms an answer, and nothing a byte", 5000, {50, 1024}, {41, 40}, {1049, 41}, 200, 400},
	         {"a quick line, two answers that differ by chance", 300000, {900, 1024}, {41, 1}, {281, 16}, 900, 900},
	         {"the same with a whole piece", 300000, {900, 1024}, {41, 1}, {1049, 31}, 900, 900},
	         {"one answer, as before", 300000, {900, 1024}, {41, 5}, {41, 5}, 900, 900},
	         {"one answer, and it was 115,200 baud before and is 9,600 now", 65536, {6200, 2016}, {41, 43}, {41, 43}, 0, 0},
	         {"one answer of 1.5 s", 5000, {50, 1024}, {41, 1500}, {41, 1500}, 0, 0},
	         {"no answer", 5000, {50, 1024}, {}, {}, 50, 50}}) {
		const auto says = Transfers::lookTakes(it.bytes, it.before, it.least, it.most);
		std::printf("  %-62s %lld ms\n", it.what, says);
		CHECK(says >= it.from && says <= it.to);
	}
	// Any line, any file, each of its first answers, and up to 30 ms of chance on either of the two: no time, or what it took before, or what it takes, not half of it and not three times.
	int lines = 0, none = 0;
	double most = 0;
	for (const double size : {500., 5000., 65536., 300000., 4194304.})
		for (const double piece : {512., 1024., 2016.})
			for (const double baud : {1200., 9600., 57600., 115200., 1e6, 1e9})
				for (const double answer : {0., 1., 15., 60., 250., 1500.})
					for (const double later : {16., 64., 256., 1024.})
						for (const auto& [first, second] : {std::pair(0., 0.), std::pair(30., 0.), std::pair(0., 30.), std::pair(7., 30.)}) {
							const double byte = 1e4 / baud, whole = (std::ceil(size / piece) + 1) * answer + byte * (size + std::ceil(size / piece) * 25 + 11);
							const auto takes = [&](double bytes) { return answer + byte * bytes; };
							const double longest = std::min(later, std::min(piece, size)) + 25;
							const auto says = double(Transfers::lookTakes(qint64(size), {qint64(whole), qint64(piece)}, {41, takes(41) + first}, {longest, takes(longest) + second}));
							++lines;
							none += says == 0 && whole >= 1;
							if (says == 0 || says == double(qint64(whole)))
								continue;
							most = std::max(most, says / (whole + 1000));
							CHECK(says <= 3 * whole + 2000 && says >= whole / 2 - 2000);
						}
	std::printf("  %d lines: no time for %d of them, and %.1f times what it takes at the most\n", lines, none, most);
	CHECK(none < lines / 2);
}

// A line that is slower than it was before the write, or that stops answering: only the button, which says how long it would take on this one, or ten seconds and no more. And one that the device
// never keeps is not taken for kept.
void looksLate()
{
	// What the button says, 0 where it says no time.
	const auto button = [](Looker& p) { return p.ways().section(QStringLiteral("(about "), 1).section(QLatin1Char(' '), 0, 0).toInt(); };
	const auto offered = [](Looker& p) { return p.ways().contains(QStringLiteral("Check it")) && p.files.transfers()->lookProgress() < 0; };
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
		CHECK((said == 0 || said >= 8) && took.elapsed() > 10000);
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
		CHECK(took.elapsed() > 9800 && p.untouched() && button(p) >= 1);
		p.address.slow(0);
	}
	{
		// One answer of 1.5 s after a quick write: nobody can tell what was so long in it, and no time is said, for a wrong one is worse.
		Looker p;
		CHECK(p.joins());
		(void)p.cut(Wrong::LosesLater);
		CHECK(p.joins());
		p.address.slow(1500);
		CHECK(await([&] { return offered(p); }, 20000) && p.ways() == QStringLiteral("Write again..., Check it") && p.goes("check") && p.comes(QStringLiteral("plan.csv is part old, part new."), "Write again..., Put back what it had...", true, 40000));
	}
	{
		// The device never keeps this one: it is there, and that is no more than that.
		Looker p;
		CHECK(p.joins());
		const auto mine = p.edits(note, '#');
		CHECK(p.files.write(note) && p.asksToWrite());
		p.ends(Wrong::LosesReadBack, Files::Write);
		const auto words = [&] { return p.files.troubleOf(p.copy(note)).value(QStringLiteral("words")).toString(); };
		CHECK(p.joins() && files::sees(p.files, p.copy(note), [&] { return words().startsWith(QStringLiteral("note.txt has your copy, but may lose it when the device restarts.")); }) && p.untouched() && p.troubles() == QStringList{words()} && p.address.held(Who::Store, note) == mine);
		std::printf("  %s\n", qPrintable(words()));
		p.address.restart(Who::Store);
		CHECK(p.closes() && p.joins() && p.address.held(Who::Store, note) != mine && p.troubles().size() == 1);
	}

}

// The device says not now, for it writes the file itself: by itself it is asked again until it has an answer, or until ten seconds are over, and then a person is. None of that is a refusal.
void looksBusy()
{
	{
		Looker p;
		CHECK(p.joins());
		(void)p.cut(Wrong::LosesLater);
		p.address.busy(4);
		CHECK(p.joins() && p.comes(QStringLiteral("plan.csv is part old, part new."), "Write again..., Put back what it had...", true, 12000) && p.untouched() && p.address.busy() == 0 && p.told.filter(QStringLiteral("cannot be read")).isEmpty());
	}
	Looker p;
	CHECK(p.joins());
	(void)p.cut(Wrong::LosesLater);
	p.address.busy(1000000);
	CHECK(p.joins() && await([&] { return p.files.transfers()->lookProgress() >= 0; }, 5000));
	QElapsedTimer took;
	took.start();
	CHECK(await([&] { return p.files.transfers()->lookProgress() < 0; }, 20000) && took.elapsed() > 8500 && took.elapsed() < 10500);
	const int asked = 1000000 - p.address.busy();
	CHECK(p.ways().startsWith(QStringLiteral("Write again..., Check it")) && p.words().startsWith(QStringLiteral("plan.csv may be part old, part new.")) && p.untouched());
	std::printf("  asked %d times in %lld ms, and then a person is: %s\n", asked, took.elapsed(), qPrintable(p.ways()));
	CHECK(asked >= 10 && asked <= 60);
	// A person's press has the device's own word at once, and the next one asks again.
	CHECK(p.goes("check") && p.sees([&] { return p.words().startsWith(QStringLiteral("plan.csv cannot be read now: the device cannot do it just now, try again in a moment.")); }) && p.ways() == QStringLiteral("Check again") && p.untouched());
	p.address.busy(0);
	CHECK(p.goes("check") && p.comes(QStringLiteral("plan.csv is part old, part new."), "Write again..., Put back what it had...", true) && p.untouched());
}
} // namespace

const std::vector<std::pair<const char*, void (*)()>>& files::lookScenarios()
{
	static const std::vector<std::pair<const char*, void (*)()>> all{{"look", looks}, {"look-named", looksNamed}, {"look-not", looksNot}, {"look-goodbye", looksGoodbye}, {"look-readers", looksReaders}, {"look-times", lookTimes}, {"look-late", looksLate}, {"look-busy", looksBusy}};
	return all;
}
