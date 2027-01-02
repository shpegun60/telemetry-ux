// A copy that goes back to the device: only after a person has said so, each time; what the device had is kept first; and whatever
// goes wrong on the way, a refusal, a line that is cut at any place, a device that starts anew or cannot keep it, is said, with whose it
// was, and there is a way on. After each the bytes on the device, of the copy and of what was kept are compared, and no byte has come to a file of
// the device that nobody had ordered. MIT.
#include "Program.hpp"
#include <Telemetry/UX/DeviceBytes.hpp>
#include <QtCore/QCryptographicHash>
#include <QtCore/QDirIterator>
#include <QtCore/QRandomGenerator>
#include <QtCore/QRegularExpression>
#include <QtCore/QThread>
#include <array>
#include <atomic>
#include <cstring>

namespace ux = telemetry::ux;
using namespace files;

namespace {
const char* const wrongNames[] = {"nothing", "first piece, no answer", "third piece, no answer", "last piece, no answer", "kept, no answer", "read back, no answer", "refuses the first", "refuses the third", "cannot keep it", "starts anew"};

// Asked, each time and with what is to be known of it; not written where that is not the answer, where nobody asks, where the program does not
// change the device or has a reason of its own, and where the device does not let it.
void writeAsked()
{
	Writer p;
	CHECK(p.joins() && p.files.writes());
	std::printf("  %s\n", qPrintable(p.files.whyNotWrite(plan)));
	CHECK(p.files.whyNotWrite(plan) == QStringLiteral("there is no copy of it on this computer yet: open it first"));
	CHECK(!p.files.write(plan) && p.files.problem() == QStringLiteral("plan.csv was not written: there is no copy of it on this computer yet: open it first."));
	CHECK(p.files.open(plan) && p.idle() && p.files.whyNotWrite(plan) == QStringLiteral("your copy is the same as the device's file") && !p.files.write(plan));
	const auto old = bytesOf(Who::Store, plan), mine = p.edits(plan, '#');
	CHECK(mine.size() == everything && p.files.whyNotWrite(plan).isEmpty() && p.files.write(plan) && p.asksToWrite());
	CHECK(p.fact("name") == QStringLiteral("plan.csv") && p.fact("path") == plan && p.fact("file") == p.copy(plan) && p.fact("size").toLongLong() == everything && p.fact("changed").toLongLong() == 1 &&
	      p.fact("known").toBool() && !p.fact("edited").toBool() && !p.fact("since").toBool() && p.fact("device") == QStringLiteral("Store S-0001") && p.fact("place") == QStringLiteral("127.0.0.1:%1").arg(p.address.port()) &&
	      p.fact("unsure").toString().isEmpty() && p.fact("readAt").toDateTime().isValid());
	// Any answer but Write is none; and what is asked about something else is no answer to this.
	p.ended.clear();
	CHECK(p.answer(Files::Replace) && p.quiet() && p.address.written() == 0 && p.ended == QStringList{plan + QStringLiteral(": Cancelled")});
	CHECK(p.files.write(plan) && p.asksToWrite() && p.answer(Files::PutBack) && p.files.write(plan) && p.asksToWrite() && p.answer(Files::Cancel) && p.quiet() && p.address.written() == 0);
	// Changed after the question: it was about other bytes, and is asked anew.
	CHECK(p.files.write(plan) && p.asksToWrite());
	auto later = mine;
	later[10] = '%';
	CHECK(files::write(p.copy(plan), later) && p.answer(Files::Write) && p.asksToWrite() && p.fact("since").toBool() && p.fact("changed").toLongLong() == 2 && p.quiet() && p.address.written() == 0);
	p.ended.clear();
	CHECK(p.answer(Files::Write) && p.idle() && p.address.written() == everything && p.address.held(Who::Store, plan) == later && p.ended == QStringList{plan + QStringLiteral(": ")});
	// What it had is here, and the copy is known as what the device has.
	CHECK(p.kept().size() == 1 && files::read(p.kept().value(0)) == old && Transfers::copyState(p.copy(plan), plan).value(QStringLiteral("written")).toBool() && p.problems()->count() == 0);
	std::printf("  %s\n", qPrintable(lines(p.session.log()).value(0)));
	CHECK(says(p.session.log(), QStringLiteral("Files  /cfg/plan.csv written to Store (127.0.0.1:%1): Written \u00b7 checked. What it had is kept as %2").arg(p.address.port()).arg(native(p.kept().value(0)))));
	// It lives on after a restart.
	p.address.restart(Who::Store);
	CHECK(p.address.held(Who::Store, plan) == later);

	// Edits that are not saved are counted in, saved, and go along.
	CHECK(await([&] { return !p.session.connected(); }) && p.joins());
	auto* content = p.files.opened()->contentFor(p.copy(plan));
	// One file has one tab, however it is opened: with two there would be two of its edits.
	const auto tabs = p.files.opened()->rowCount();
	auto other = QDir::toNativeSeparators(p.copy(plan));
	const auto round = QFileInfo(p.copy(plan)).absolutePath() + QStringLiteral("/../cfg/plan.csv");
#ifdef Q_OS_WIN
	other = other.toUpper();
#endif
	for (const auto& each : {other, round})
		CHECK(p.files.opened()->open(each) == p.files.opened()->rowOf(p.copy(plan)) && p.files.opened()->rowOf(each) == p.files.opened()->rowOf(p.copy(plan)));
	CHECK(p.files.opened()->open(p.copy(plan)) == p.files.opened()->rowOf(p.copy(plan)) && p.files.opened()->rowCount() == tabs && p.files.opened()->contentFor(p.copy(plan))->devicePath() == plan);
	content->reload();
	content->setEditing(true);
	CHECK(content->overwrite(20, "&") && p.files.write(plan) && p.asksToWrite() && p.fact("edited").toBool() && p.fact("changed").toLongLong() == 1);
	const auto edited = content->bytes();
	CHECK(p.fact("kept").toMap().value(QStringLiteral("count")).toInt() == 1 && p.fact("kept").toMap().value(QStringLiteral("size")).toLongLong() == everything);
	CHECK(p.answer(Files::Write) && p.idle() && !content->modified() && files::read(p.copy(plan)) == edited && p.address.held(Who::Store, plan) == edited && p.address.written() == 2 * everything);
	// How much is kept by now, and where.
	const auto kept = p.files.keptFiles();
	CHECK(kept.value(QStringLiteral("count")).toInt() == 2 && kept.value(QStringLiteral("size")).toLongLong() == 2 * everything && QFileInfo(kept.value(QStringLiteral("folder")).toString()).isDir());
	std::printf("  %s\n", qPrintable(lines(p.session.log()).value(0)));
	CHECK(await([&] { return lines(p.session.log()).filter(QStringLiteral(", one of 2 earlier files of this device, ")).size() == 1; }, 2000));
	// Another program wrote there meanwhile, so they cannot be saved: nothing goes.
	content->setEditing(true);
	CHECK(content->overwrite(20, "+") && files::write(p.copy(plan), later) && p.files.write(plan) && p.asksToWrite() && p.answer(Files::Write) && p.idle() && p.quiet() && p.address.written() == 2 * everything);
	std::printf("  %s\n", qPrintable(p.files.problem()));
	CHECK(p.files.problem().startsWith(QStringLiteral("plan.csv was not written: your copy could not be saved: ")) && files::read(p.copy(plan)) == later);
	content->discard();
	content->reload();

	// The program's own reason, and the gate: while it is asked, too.
	(void)p.edits(note, '#');
	CHECK(p.files.write(note) && p.asksToWrite());
	p.files.setWriteBlocked(QStringLiteral("the pump is running"));
	CHECK(p.files.whyNotWrite(note) == QStringLiteral("the pump is running") && p.answer(Files::Write) && p.quiet() && p.files.problem() == QStringLiteral("note.txt was not written: the pump is running."));
	CHECK(!p.files.write(note) && p.files.question().isEmpty());
	p.files.setWriteBlocked({});
	CHECK(p.files.write(note) && p.asksToWrite());
	p.session.setAllowChanges(false);
	CHECK(!p.files.writes() && p.answer(Files::Write) && p.quiet() && p.files.problem() == QStringLiteral("note.txt was not written: this program does not change the device.") && !p.files.write(note));
	p.session.setAllowChanges(true);
	// One that the device never keeps: it goes there, and that is said.
	const auto sent = p.address.written();
	CHECK(p.files.write(note) && p.asksToWrite() && p.answer(Files::Write) && p.idle() && p.address.written() == sent + 24 && p.address.held(Who::Store, note).contains('#') && p.problems()->count() == 0);
	CHECK(await([&] { return lines(p.session.log()).filter(QStringLiteral("/cfg/note.txt written to Store (")).filter(QStringLiteral("kept until the device restarts")).size() == 1; }, 2000));
	// One that is only read, one of another length, one that is not there, one of the connection's own.
	(void)p.edits(fixed, '#');
	CHECK(p.files.whyNotWrite(fixed) == QStringLiteral("the device does not let it be written") && !p.files.write(fixed));
	CHECK(files::write(p.copy(note), "short"));
	std::printf("  %s\n", qPrintable(p.files.whyNotWrite(note)));
	CHECK(p.files.whyNotWrite(note).startsWith(QStringLiteral("your copy is 5\u00a0B and the device's file ")) && !p.files.write(note));
	CHECK(p.files.whyNotWrite(QStringLiteral("/cfg/none.txt")) == QStringLiteral("the device does not list it now") && !p.files.write(QStringLiteral("/cfg/none.txt")));
	CHECK(p.files.whyNotWrite(QStringLiteral("/telemetry/identity.bin")) == QStringLiteral("it holds the device's name and is not written here") && !p.files.write(QStringLiteral("/telemetry/identity.bin")));
	CHECK(p.closes() && p.files.whyNotWrite(plan) == QStringLiteral("the connection ended") && !p.files.write(plan) && p.address.written() == 2 * everything + 24);

	// Nobody there who asks: nothing goes.
	Writer alone(Who::Store, false);
	CHECK(alone.joins());
	(void)alone.edits(plan, '#');
	CHECK(!alone.files.write(plan) && alone.quiet() && alone.address.written() == 0);
	std::printf("  %s\n", qPrintable(alone.files.problem()));
	CHECK(alone.files.problem() == QStringLiteral("plan.csv was not written: each write to the device is asked about, and nothing in this program asks."));
}

// A colleague changed it there since: nothing is written, and it is asked about next. Told to, it goes, and his is kept.
void writeOver()
{
	Writer p;
	CHECK(p.joins());
	const auto mine = p.edits(plan, '#');
	p.address.change(Who::Store, plan, '!');
	const auto his = p.address.held(Who::Store, plan);
	CHECK(p.files.write(plan) && p.asksToWrite() && p.answer(Files::Write) && p.idle() && p.asksToWrite("changed"));
	std::printf("  %s\n", qPrintable(p.troubles().value(0)));
	CHECK(p.address.written() == 0 && p.address.held(Who::Store, plan) == his && p.kept().isEmpty() && p.troubles().size() == 1);
	CHECK(p.answer(Files::Cancel) && p.quiet() && p.address.written() == 0);
	// From its problem, by its link: the question, and no more than that.
	p.presses();
	CHECK(p.asksToWrite("changed") && p.quiet() && p.address.written() == 0);
	CHECK(p.answer(Files::Write) && p.idle() && p.address.held(Who::Store, plan) == mine && p.address.written() == everything);
	CHECK(p.kept().size() == 1 && files::read(p.kept().value(0)) == his && p.troubles().isEmpty() && p.files.question().isEmpty());
	// And from its row in Transfers.
	(void)p.edits(plan, '=');
	p.address.change(Who::Store, plan, '?');
	CHECK(p.files.write(plan) && p.asksToWrite() && p.answer(Files::Write) && p.idle() && p.asksToWrite("changed") && p.answer(Files::Cancel));
	const auto row = p.files.transfers()->idAt(p.files.transfers()->rowCount() - 1);
	CHECK(p.files.writeAgain(row) && p.asksToWrite("changed") && p.answer(Files::Cancel) && p.quiet() && p.address.written() == everything && !p.files.writeAgain(QStringLiteral("none")));
	// What the device has cannot be kept here: then it does not go.
	CHECK(QFile::remove(p.kept().value(0)) && QDir(p.files.folder() + QLatin1Char('/') + p.folder() + QStringLiteral("/device versions")).removeRecursively());
	CHECK(files::write(p.files.folder() + QLatin1Char('/') + p.folder() + QStringLiteral("/device versions"), "a file where the folder would be"));
	CHECK(p.files.writeAgain(row) && p.asksToWrite("changed") && p.answer(Files::Write) && p.idle() && p.quiet() && p.address.written() == everything);
	std::printf("  %s\n", qPrintable(p.troubles().value(0)));
	CHECK(p.troubles().value(0).contains(QStringLiteral("Not written: what the device has could not be kept on this computer first")));
}

// Everything that can go wrong once it is on its way, and each way on after it.
void writeCut()
{
	const auto old = bytesOf(Who::Store, plan);
	for (int each = int(Wrong::LosesFirst); each <= int(Wrong::Restarts); ++each)
		for (const bool back : {false, true}) {
			const auto how = Wrong(each);
			Writer p;
			CHECK(p.joins());
			const auto mine = p.edits(plan, '#');
			CHECK(p.files.write(plan) && p.asksToWrite());
			p.address.goesWrong(how);
			CHECK(p.answer(Files::Write) && p.idle());
			QTest::qWait(30);
			const auto there = p.address.held(Who::Store, plan);
			const bool cut = !p.session.connected();
			const auto said = p.troubles().value(0);
			if (!back)
				std::printf("  %-24s %s\n", wrongNames[each], qPrintable(said.isEmpty() ? lines(p.session.log()).value(0).left(120) : said));
			// Whatever became of it: the copy is mine, and what the device had is here.
			const bool refusedAtOnce = how == Wrong::RefusesFirst;
			CHECK(files::read(p.copy(plan)) == mine && p.kept().size() == 1 && files::read(p.kept().value(0)) == old);
			const bool lost = how == Wrong::LosesFirst || how == Wrong::LosesLater || how == Wrong::LosesLast || how == Wrong::LosesSave || how == Wrong::LosesReadBack || how == Wrong::Restarts;
			CHECK(cut == lost);
			// What the device was left with.
			const qsizetype whole = how == Wrong::LosesFirst ? 1024 : how == Wrong::LosesLater ? 3072 : how == Wrong::RefusesLater ? 2048 : refusedAtOnce || how == Wrong::Restarts ? 0 : everything;
			CHECK(there == mine.left(whole) + old.mid(whole));
			// Said, with whose it is and where it was, and it stays while nobody does anything.
			const char* const after = refusedAtOnce ? "failed" : how == Wrong::LosesSave || how == Wrong::LosesReadBack ? "unchecked" : how == Wrong::Full ? "unkept" : "partial";
			{
				CHECK(p.troubles().size() == 1 && said.startsWith(QStringLiteral("plan.csv: ")) && said.contains(QStringLiteral(". Store (127.0.0.1:%1), ").arg(p.address.port())));
				CHECK(how == Wrong::LosesSave || how == Wrong::LosesReadBack ? said.contains(QStringLiteral("not checked")) : refusedAtOnce ? said.contains(QStringLiteral("Not written")) : how == Wrong::Full ? said.contains(QStringLiteral("may be lost when the device restarts: there is no room on the device")) : how == Wrong::RefusesLater ? said.contains(QStringLiteral(": there is no room on the device for the rest. The device's plan.csv may now be part old, part new")) : said.contains(QStringLiteral("part old, part new")));
			}
			// Whoever waits for the end of it hears that it was none.
			CHECK(p.ended.size() > 0 && p.ended.last().startsWith(plan + QStringLiteral(": ")) && p.ended.last().size() > plan.size() + 10);
			// Nothing goes again by itself: not while it is asked, not after a break, not when it is there again. What is read then by itself has looks.cpp: here a person is quicker.
			const auto sent = p.address.written();
			if (cut) {
				CHECK(p.files.question().isEmpty() && p.joins() && p.address.written() == sent && p.troubles().value(0) == said);
				p.presses();
			}
			if (!cut && !std::strcmp(after, "partial"))
				CHECK(p.asksToWrite(after));
			else if (!cut)
				p.presses();
			CHECK(p.asksToWrite(after));
			const auto before = p.fact("before").toString();
			CHECK(p.quiet() && p.address.written() == sent && before == (refusedAtOnce ? QString{} : p.kept().value(0)));
			// Nothing was touched: there is nothing to put back, and whoever answers that all the same has said no.
			if (refusedAtOnce && back) {
				CHECK(p.answer(Files::PutBack) && p.idle() && p.quiet() && p.address.written() == sent && p.troubles().size() == 1);
				continue;
			}
			// On from here: the copy once more, or what had been there.
			CHECK(p.answer(back ? Files::PutBack : Files::Write) && p.idle());
			QTest::qWait(30);
			if (const auto now = p.address.held(Who::Store, plan); now != (back ? old : mine) || p.address.written() != sent + everything)
				std::printf("  %s, %s: the device has %s, %lld bytes came, %s; %s\n", wrongNames[each], back ? "put back" : "again", now == mine ? "mine" : now == old ? "its own" : "neither", p.address.written() - sent,
				            qPrintable(p.troubles().join(QStringLiteral(" | "))), qPrintable(p.files.problem()));
			CHECK(p.address.held(Who::Store, plan) == (back ? old : mine) && p.address.written() == sent + everything);
			CHECK(p.troubles().isEmpty() && files::read(p.copy(plan)) == mine && files::read(p.kept().value(0)) == old && p.files.question().isEmpty());
			// The copy is told what the device has now.
			const auto state = Transfers::copyState(p.copy(plan), plan);
			CHECK(state.value(QStringLiteral("known")).toBool() && state.value(QStringLiteral("differs")).toLongLong() == (back ? 1 : 0));
		}
	// Cut in the middle, and the next one is refused before it has touched the file: that is part old, part new still, and that stays said.
	Writer p;
	CHECK(p.joins());
	const auto mine = p.edits(plan, '#');
	CHECK(p.files.write(plan) && p.asksToWrite());
	p.address.goesWrong(Wrong::LosesLater);
	CHECK(p.answer(Files::Write) && p.idle() && await([&] { return !p.session.connected(); }) && p.joins());
	p.presses();
	CHECK(p.asksToWrite("partial"));
	p.address.goesWrong(Wrong::RefusesFirst);
	CHECK(p.answer(Files::Write) && p.idle());
	std::printf("  %s\n", qPrintable(p.troubles().join(QStringLiteral("\n  "))));
	CHECK(p.troubles().size() == 2 && p.troubles().filter(QStringLiteral("part old, part new")).size() == 1 && p.troubles().filter(QStringLiteral("Not written")).size() == 1);
	CHECK(p.files.troubleOf(p.copy(plan)).value(QStringLiteral("words")).toString().contains(QStringLiteral("part old, part new")));
	CHECK(p.files.write(plan) && p.asksToWrite() && p.answer(Files::Write) && p.idle() && p.address.held(Who::Store, plan) == mine && p.troubles().isEmpty());
}

// Cut on the one, and another one is there: nothing of the first goes to it, by no link and no row. Of two that do not say which one
// they are the question has the doubt.
void writeOther()
{
	{
		Writer p;
		CHECK(p.joins());
		const auto mine = p.edits(plan, '#');
		CHECK(p.files.write(plan) && p.asksToWrite());
		p.address.goesWrong(Wrong::LosesLater);
		CHECK(p.answer(Files::Write) && p.idle() && await([&] { return !p.session.connected(); }) && p.troubles().size() == 1);
		const auto said = p.troubles().value(0);
		const auto sent = p.address.written();
		p.whom = Who::OtherStore;
		p.address.turn(Who::OtherStore);
		CHECK(p.joins());
		p.presses();
		CHECK(p.quiet() && p.files.question().isEmpty() && p.address.written() == sent && p.address.held(Who::OtherStore, plan) == bytesOf(Who::OtherStore, plan));
		std::printf("  %s\n", qPrintable(p.files.problem()));
		CHECK(p.files.problem().startsWith(QStringLiteral("plan.csv was not written: it was ordered for Store, ID S-0001, and this is Store, ID S-0002.")));
		// Two of one name now: the trouble says whose it is so that they can be told apart.
		auto byId = said;
		byId.replace(QStringLiteral("Store ("), QStringLiteral("Store, ID S-0001 ("));
		CHECK(await([&] { return p.troubles().value(0) == byId; }, 2000));
		CHECK(!p.files.writeAgain(p.files.transfers()->idAt(p.files.transfers()->rowCount() - 1)) && !p.files.write(plan));
		CHECK(p.files.problem().contains(QStringLiteral("there is no copy of it on this computer yet")));
		// Its own is its own; and the first one's trouble is not settled by it.
		(void)p.edits(plan, '=');
		CHECK(p.files.write(plan) && p.asksToWrite() && p.answer(Files::Write) && p.idle() && p.address.written() == sent + everything && p.troubles() == QStringList{byId});
		// The first one again: by the same file, written whole.
		p.whom = Who::Store;
		p.address.turn(Who::Store);
		CHECK(p.closes() && p.joins() && p.files.write(plan) && p.asksToWrite() && p.answer(Files::Write) && p.idle());
		CHECK(p.address.held(Who::Store, plan) == mine && p.troubles().isEmpty());
	}
	Writer p(Who::NamelessStore);
	CHECK(p.joins());
	const auto mine = p.edits(plan, '#');
	CHECK(p.files.write(plan) && p.asksToWrite() && p.fact("device").toString().isEmpty() && p.fact("place") == QStringLiteral("127.0.0.1:%1").arg(p.address.port()));
	std::printf("  %s\n", qPrintable(p.fact("unsure").toString()));
	CHECK(p.fact("unsure").toString().startsWith(QStringLiteral("This device does not say which one it is: your copy was read at ")));
	p.address.goesWrong(Wrong::LosesLater);
	CHECK(p.answer(Files::Write) && p.idle() && await([&] { return !p.session.connected(); }) && p.troubles().size() == 1 && p.joins());
	p.presses();
	CHECK(p.asksToWrite("partial") && !p.fact("unsure").toString().isEmpty() && p.answer(Files::Write) && p.idle() && p.address.held(Who::NamelessStore, plan) == mine && p.troubles().isEmpty());
}
// Whoever hears of a write may take the whole session away in that very moment, at each of its steps: when it is asked, begun, stopped, asked about again,
// ended; and nothing here is touched after that.
void writeGoodbye()
{
	using Hears = std::function<void(ux::TelemetrySession&, const std::function<void()>&)>;
	const auto of = [](auto signal) -> Hears { return [signal](ux::TelemetrySession& session, const std::function<void()>& go) { QObject::connect(session.files(), signal, session.files(), [go] { go(); }); }; };
	const std::vector<Hears> heard{of(&Files::questionChanged), of(&Files::asked), of(&Files::finished), of(&Files::copiesChanged), of(&Files::writingChanged), of(&Files::stateChanged), of(&Files::troubleChanged),
	                               [](ux::TelemetrySession& session, const std::function<void()>& go) { QObject::connect(session.files()->transfers(), &Transfers::finished, session.files(), [go] { go(); }); },
	                               [](ux::TelemetrySession& session, const std::function<void()>& go) { QObject::connect(session.files()->transfers(), &Transfers::summaryChanged, session.files(), [go] { go(); }); }};
	int acted = 0;
	for (const auto& hears : heard)
		for (int skip = 0; skip < 12; ++skip) {
			Address address(Who::Store);
			QTemporaryDir dir;
			auto session = std::make_unique<ux::TelemetrySession>();
			session->setPort(address.port());
			session->setAllowChanges(true);
			auto* files = session->files();
			files->setFolder(dir.filePath(QStringLiteral("devices")));
			QObject::connect(files, &Files::asked, files, [] {});
			const auto copy = dir.filePath(QStringLiteral("devices/")) + files::folderOf(Who::Store) + plan;
			CHECK(files::connects(*session) && files->open(plan) && await([&] { return !files->list()->loading(); }) && files::idle(*files));
			auto bytes = files::read(copy);
			bytes[2500] = '#';
			CHECK(files::write(copy, bytes));
			int left = skip;
			hears(*session, [&] {
				if (left-- != 0)
					return;
				++acted;
				files::poison(true);
				session.reset();
			});
			const auto answers = [&](Files::Answer how) {
				(void)await([&] { return !session || files->question().value(QStringLiteral("what")) == QStringLiteral("write"); }, 300);
				if (session)
					QTest::qWait(1);
				if (session)
					(void)files->answer(files->question().value(QStringLiteral("number")).toInt(), how);
			};
			const auto rests = [&] { (void)await([&] { return !session || files->transfers()->activeCount() == 0; }); };
			const auto comes = [&] { return await([&] { return !session || session->connected() || session->connecting() || (session->open(), false); }) && await([&] { return !session || files::connected(*session); }); };
			const std::vector<std::function<void()>> steps{
			    [&] { address.change(Who::Store, plan, '!'); }, [&] { (void)files->write(plan); }, [&] { answers(Files::Write); }, rests, [&] { address.goesWrong(Wrong::RefusesLater); }, [&] { answers(Files::Write); }, rests,
			    [&] { address.goesWrong(Wrong::LosesLater); }, [&] { answers(Files::PutBack); }, rests, [&] { QTest::qWait(20); }, comes,
			    [&] { const auto keys = session->log()->problems()->keys(); if (!keys.isEmpty()) session->log()->problems()->fix(keys.last()); }, [&] { answers(Files::Write); }, rests, [&] { QTest::qWait(5); }};
			for (const auto& step : steps)
				if (session)
					step();
			QTest::qWait(5);
			files::poison(false);
		}
	std::printf("  %d handlers acted\n", acted);
	CHECK(acted >= 50);
}
// What is kept of a file can be the copy again: an edit in its tab, which Undo takes back, and nothing goes to a device by it.
void backAgain()
{
	Writer p;
	CHECK(p.joins());
	const auto copy = p.copy(note), root = p.files.folder() + QLatin1Char('/') + p.folder();
	const auto first = bytesOf(Who::Store, note);
	CHECK(p.files.versionsOf(copy).isEmpty());
	// Written, forgotten by the device at its restart, and read again.
	const auto mine = p.edits(note, '#');
	CHECK(p.files.write(note) && p.asksToWrite() && p.answer(Files::Write) && p.idle() && p.address.held(Who::Store, note) == mine);
	p.address.restart(Who::Store);
	CHECK(p.closes() && p.joins() && p.files.open(note) && p.idle() && files::read(copy) == first);
	const auto versions = p.files.versionsOf(copy);
	QString yours, theirs;
	for (const auto& each : versions) {
		const auto it = each.toMap();
		(it.value(QStringLiteral("yours")).toBool() ? yours : theirs) = it.value(QStringLiteral("file")).toString();
		const auto at = it.value(QStringLiteral("at")).toDateTime();
		CHECK(at.isValid() && std::abs(at.secsTo(QDateTime::currentDateTime())) < 60 && it.value(QStringLiteral("size")).toLongLong() == first.size());
	}
	CHECK(versions.size() == 2 && files::read(yours) == mine && files::read(theirs) == first && p.files.versionsOf(yours) == versions);
	const auto written = p.address.written();
	auto* content = p.files.opened()->contentFor(copy);
	CHECK(content && p.files.takeBack(yours) && content->modified() && content->bytes() == mine && files::read(copy) == first && p.files.problem().isEmpty());
	CHECK(content->history()->undoText() == QStringLiteral("Take back what you wrote, in note.txt") && content->history()->undo() && !content->modified() && content->bytes() == first);
	// Over edits that are not saved: they are the step before.
	content->setEditing(true);
	CHECK(content->overwrite(0, "EDIT") && p.files.takeBack(yours) && content->bytes() == mine && content->history()->undo() && content->bytes().startsWith("EDIT") && content->history()->redo());
	CHECK(content->save().isEmpty() && files::read(copy) == mine && files::read(yours) == mine && p.address.written() == written);
	// Over edits once more, and the disk has that very one: nothing is there to be saved, and Undo leads back to the edits, also after its tab was opened again for it.
	content->setEditing(true);
	CHECK(content->overwrite(0, "MORE") && p.files.takeBack(yours) && !content->modified() && content->bytes() == mine);
	CHECK(p.files.opened()->open(copy, note) >= 0 && await([&] { return !content->loading(); }) && content->history()->undo() && content->bytes().startsWith("MORE") && content->history()->redo() && content->bytes() == mine && !content->modified());
	// Another program wrote into the copy, and the window did not see it yet: Undo leads to that.
	auto theirs2 = mine;
	theirs2[1] = '~';
	const auto savedAt = content->savedAt();
	CHECK(files::write(copy, theirs2));
	// In the same step of the disk's clock.
	if (QFile same(copy); same.open(QIODevice::ReadWrite))
		CHECK(same.setFileTime(savedAt, QFileDevice::FileModificationTime));
	CHECK(QFileInfo(copy).lastModified() == savedAt && p.files.takeBack(theirs) && content->bytes() == first && content->history()->undo() && content->bytes() == theirs2 && !content->modified());
	// And back to the device as ever: asked.
	CHECK(p.files.takeBack(yours) && p.files.write(note) && p.asksToWrite() && p.address.written() == written && p.answer(Files::Write) && p.idle() && p.address.held(Who::Store, note) == mine);
	// Not open: it is opened for it. Of a device that is not the one there: its own copy, and nobody else's.
	p.files.opened()->close(p.files.opened()->rowOf(copy));
	CHECK(p.turns(Who::OtherStore) && p.files.open(note) && p.idle());
	const auto other = files::read(p.copy(note));
	const auto sent = p.address.written();
	CHECK(p.files.takeBack(theirs) && p.files.opened()->contentFor(copy)->bytes() == first && files::read(p.copy(note)) == other && !p.files.opened()->contentFor(p.copy(note))->modified());
	QTest::qWait(100);
	CHECK(p.address.written() == sent && p.files.question().isEmpty());
	// What cannot be, and why.
	const auto no = [&](const QString& file, const char* why) {
		const bool so = !p.files.takeBack(file) && p.files.problem().contains(QLatin1String(why));
		if (!so)
			std::printf("  %s: %s\n", why, qPrintable(p.files.problem()));
		return so;
	};
	CHECK(no(theirs, "the same already") && no(copy, "none of the earlier files") && no(p.dir.filePath(QStringLiteral("x.txt")), "none of the earlier files"));
	CHECK(files::write(theirs, first + "longer") && no(theirs, "cannot change the size of a file"));
	const auto made = root + QStringLiteral("/device versions/2026-01-01 00-00-00/telemetry/descriptor.bin"), descriptor = root + QStringLiteral("/telemetry/descriptor.bin");
	CHECK(QDir().mkpath(QFileInfo(made).absolutePath()) && QDir().mkpath(QFileInfo(descriptor).absolutePath()) && files::write(made, "one") && files::write(descriptor, "two") && no(made, "nobody changes that file here") && files::read(descriptor) == "two");
	p.files.opened()->close(p.files.opened()->rowOf(copy));
	const auto count = p.files.versionsOf(copy).size();
	CHECK(QFile::remove(copy) && no(yours, "no copy of it on this computer") && QFile::remove(yours) && p.files.versionsOf(copy).size() == count - 1);
}

// Another one is made the copy: what a person had in it and never sent is kept, once, and can be the copy again in its turn. One is taken as its tab shows it.
void copyKept()
{
	Writer p;
	CHECK(p.joins());
	const auto copy = p.copy(note);
	const auto first = bytesOf(Who::Store, note), sent = p.edits(note, '#');
	CHECK(p.files.write(note) && p.asksToWrite() && p.answer(Files::Write) && p.idle());
	const auto theirs = p.kept().value(0);
	const auto was = [&] {
		// It is written in another thread.
		ux::DeviceBytes::finish();
		QStringList out;
		for (const auto& each : p.files.versionsOf(copy))
			if (each.toMap().value(QStringLiteral("wasCopy")).toBool())
				out << each.toMap().value(QStringLiteral("file")).toString();
		return out;
	};
	// It is what the device has: nothing is lost by it.
	CHECK(files::read(theirs) == first && p.files.takeBack(theirs) && was().isEmpty());
	auto* content = p.files.opened()->contentFor(copy);
	// Saved and never sent; then the same with an edit that is not saved.
	content->setEditing(true);
	CHECK(content->history()->undo() && content->bytes() == sent && content->overwrite(0, "MINE") && content->save().isEmpty());
	const auto mine = files::read(copy);
	CHECK(p.files.takeBack(theirs) && was().size() == 1 && files::read(was()[0]) == mine && was()[0].contains(QStringLiteral("/your versions/")) && p.files.factsOf(was()[0]).value(QStringLiteral("wasCopy")).toBool());
	CHECK(content->history()->undo() && content->bytes() == mine && p.files.takeBack(theirs) && was().size() == 1);
	CHECK(content->history()->undo() && content->overwrite(4, "+") && content->modified());
	const auto edited = content->bytes();
	CHECK(p.files.takeBack(theirs) && was().size() == 2 && files::read(was()[0]) == edited && content->save().isEmpty() && files::read(copy) == first);
	p.files.opened()->close(p.files.opened()->rowOf(copy));
	// Back to it, from its own tab; what is there now was the device's, and is kept already.
	const auto place = was()[1];
	CHECK(files::read(place) == mine && p.files.opened()->open(place) >= 0);
	auto* shown = p.files.opened()->contentFor(place);
	CHECK(shown && !shown->readOnlyReason().isEmpty() && shown->bytes() == mine);
	std::printf("  %s | %s\n", qPrintable(QDir(p.files.folder()).relativeFilePath(place)), qPrintable(shown->readOnlyReason()));
	auto other = mine;
	other[1] = '~';
	CHECK(files::write(place, other) && p.files.takeBack(place) && was().size() == 2);
	content = p.files.opened()->contentFor(copy);
	CHECK(content && content->bytes() == shown->bytes() && content->history()->undoText() == QStringLiteral("Take back what your copy was, in note.txt"));
	// Saved in the same moment: what the copy was is on the disk before another one takes its place.
	content->setEditing(true);
	const auto there = [&](const QByteArray& bytes) {
		for (QDirIterator each(p.files.folder() + QLatin1Char('/') + p.folder() + QStringLiteral("/your versions"), QDir::Files, QDirIterator::Subdirectories); each.hasNext();)
			if (files::read(each.next()) == bytes)
				return true;
		return false;
	};
	for (int at = 0; at < 20; ++at) {
		const auto work = QByteArray("WORK %1").replace("%1", QByteArray::number(10 + at));
		CHECK(content->overwrite(0, work) && content->save().isEmpty());
		const auto before = files::read(copy);
		CHECK(before.startsWith(work) && p.files.takeBack(theirs) && content->save().isEmpty() && there(before) && files::read(copy) == first);
	}
	// It cannot be kept: then it is as it was, and that is said.
	CHECK(content->history()->undo() && content->overwrite(7, "!"));
	const auto now = content->bytes();
	const auto folder = p.files.folder() + QLatin1Char('/') + p.folder() + QStringLiteral("/your versions");
	CHECK(QDir().rename(folder, folder + QStringLiteral(".away")) && files::write(folder, "a file") && p.files.takeBack(theirs) && content->bytes() == first);
	CHECK(await([&] { return p.files.problem().startsWith(QStringLiteral("note.txt was not made your copy: what your copy is now could not be kept on this computer first: ")); }) && content->bytes() == now);
	// Nor is it saved over in that moment.
	CHECK(p.files.takeBack(theirs) && content->save().contains(QStringLiteral("could not be kept on this computer first")) && files::read(copy) == first && await([&] { return content->bytes() == now; }));
	std::printf("  %s\n", qPrintable(p.files.problem()));
}

// A person has made a copy of the whole folder beside it, and the device gets another name: its folder is still the program's own, whichever comes first by the alphabet.
void folderBeside()
{
	for (const auto* name : {"A copy of Store [S-0001]", "Store before the winter [S-0001]"}) {
		Writer p;
		CHECK(p.joins());
		const auto mine = p.edits(plan, '#').replace("20.5", "20.4");
		CHECK(files::write(p.copy(plan), mine));
		ux::DeviceBytes::changed();
		CHECK(p.files.write(plan) && p.asksToWrite());
		p.address.goesWrong(Wrong::LosesLater);
		CHECK(p.answer(Files::Write) && p.idle() && await([&] { return !p.session.connected(); }));
		while (p.files.opened()->rowCount() > 0)
			p.files.opened()->close(0);
		const QDir root(p.files.folder());
		const auto backup = root.filePath(QLatin1String(name));
		const auto copy = p.copy(plan);
		CHECK(QDir().mkpath(backup + QStringLiteral("/cfg")) && QFile::copy(copy, backup + plan));
		p.address.named(Who::Store, "The yard behind the house");
		CHECK(p.joins());
		const auto folder = root.filePath(QStringLiteral("The yard behind the house [S-0001]"));
		p.presses();
		CHECK(p.asksToWrite("partial") && p.fact("file") == folder + plan && p.fact("before").toString().startsWith(folder) && p.files.deviceFolder() == folder && QFileInfo::exists(backup + plan));
		// The other one is a copy of a folder of this device, and not the one that is written from.
		const auto why = p.files.whyNotWrite(plan, false, backup + plan);
		std::printf("  %s\n", qPrintable(why));
		CHECK(why == QStringLiteral("your copy is in the folder %1, and the files of this device are in The yard behind the house [S-0001] now").arg(QLatin1String(name)));
		CHECK(p.answer(Files::Write) && p.idle() && p.address.held(Who::Store, plan) == mine && p.troubles().isEmpty());
	}
}

// What the review of this found, each as it was found (1 to 6).

// The folder of the copies is another one while the device's file is being looked at, for the program has opened another project: what the device had is kept where the copy
// is, or nothing goes.
void writeMoved()
{
	const auto old = bytesOf(Who::Store, plan);
	for (const char* const to : {"other", ""}) {
		Writer p;
		CHECK(p.joins());
		const auto mine = p.edits(plan, '#');
		const auto copy = p.copy(plan), versions = p.files.folder() + QLatin1Char('/') + p.folder() + QStringLiteral("/device versions");
		CHECK(p.files.write(plan) && p.asksToWrite());
		p.address.slow(40);
		CHECK(p.answer(Files::Write) && p.files.transfers()->activeCount() == 1 && p.address.written() == 0);
		p.files.setFolder(*to ? p.dir.filePath(QLatin1String(to)) : QString{});
		p.address.slow(0);
		CHECK(p.idle());
		QStringList kept;
		for (QDirIterator each(p.dir.path(), QDir::Files, QDirIterator::Subdirectories); each.hasNext();)
			if (const auto file = each.next(); files::read(file) == old && file.startsWith(versions))
				kept << file;
		CHECK(p.address.held(Who::Store, plan) == old || (p.address.held(Who::Store, plan) == mine && kept.size() == 1));
		CHECK(files::read(copy) == mine);
	}
}

// It ends at any moment, by a line that is cut, by a program that closes it, and by a person's Cancel: wherever the device's file is part old, part new, that is said, and
// it stays among the problems; and nobody is told that he has cancelled what he has not.
void writeEnds()
{
	const auto old = bytesOf(Who::Store, plan);
	int mixed = 0, whole = 0, none = 0;
	QStringList words;
	for (int round = 0; round < 75; ++round) {
		Writer p;
		CHECK(p.joins());
		const auto mine = p.edits(plan, '#').replace("20.5", "20.4");
		CHECK(files::write(p.copy(plan), mine) && p.files.write(plan) && p.asksToWrite());
		p.address.slow(2);
		CHECK(p.answer(Files::Write));
		const int row = p.files.transfers()->rowCount() - 1, how = round % 3;
		if (round < 60)
			(void)await([&] { return p.address.written() >= (round / 12 + 1) * 1000; }, 2000);
		QTest::qWait(round % 4);
		if (how == 0)
			p.address.cut();
		else if (how == 1)
			p.session.close();
		else
			p.files.transfers()->cancel(row);
		CHECK(p.idle());
		QTest::qWait(5);
		p.address.slow(0);
		const auto held = p.address.held(Who::Store, plan);
		const auto result = p.files.transfers()->index(row).data(Transfers::ResultRole).toString();
		if (!p.files.question().isEmpty())
			CHECK(p.answer(Files::Cancel));
		QTest::qWait(1);
		const bool part = held != old && held != mine;
		++(part ? mixed : held == mine ? whole : none);
		auto plain = (how == 0 ? QStringLiteral("cut: ") : how == 1 ? QStringLiteral("closed: ") : QStringLiteral("cancelled: ")) + result;
		if (plain.replace(QRegularExpression(QStringLiteral("at [0-9.]+ of")), QStringLiteral("at n of")); !words.contains(plain))
			words << plain;
		const auto said = p.troubles().filter(QStringLiteral("part old, part new"));
		if ((part && said.size() != 1) || (how != 2 && result.contains(QStringLiteral("ancelled"))))
			std::printf("  round %d, %s: %s | %s\n", round, how == 0 ? "cut" : how == 1 ? "closed" : "cancelled", qPrintable(result), qPrintable(p.troubles().join(QStringLiteral(" | "))));
		CHECK(!part || said.size() == 1);
		CHECK((how == 2 || !result.contains(QStringLiteral("ancelled"))) && !result.contains(QStringLiteral("does not allow")));
	}
	words.sort();
	std::printf("  %s\n  %d part old, part new, %d whole, %d untouched\n", qPrintable(words.join(QStringLiteral("\n  "))), mixed, whole, none);
	CHECK(mixed > 10);
}

// A device that says it has taken the file, and has not: that is no good end, and settles no trouble there was before.
void writeIgnored()
{
	Writer p;
	CHECK(p.joins());
	const auto mine = p.edits(plan, '#').replace("20.5", "20.4");
	CHECK(files::write(p.copy(plan), mine) && p.files.write(plan) && p.asksToWrite());
	p.address.goesWrong(Wrong::RefusesLater);
	CHECK(p.answer(Files::Write) && p.idle() && p.asksToWrite("partial") && p.troubles().size() == 1);
	p.address.goesWrong(Wrong::Ignores);
	p.ended.clear();
	CHECK(p.answer(Files::Write) && p.idle());
	QTest::qWait(20);
	const auto held = p.address.held(Who::Store, plan);
	std::printf("  %s\n  %s\n", qPrintable(p.troubles().join(QStringLiteral(" | "))), qPrintable(p.ended.join(QStringLiteral(" | "))));
	CHECK(held != mine && held != bytesOf(Who::Store, plan));
	CHECK(p.troubles().size() == 1 && p.troubles().value(0).contains(QStringLiteral("read back different")) && p.troubles().value(0).contains(QStringLiteral("part old, part new")) && p.problems()->errorCount() == 1);
	CHECK(p.ended.size() == 1 && p.ended.value(0).contains(QStringLiteral("read back different")) && lines(p.session.log()).filter(QStringLiteral("written to Store")).isEmpty());
	// On from there: what it had before is still what it had before the first.
	p.presses();
	CHECK(p.asksToWrite("differs") && files::read(p.fact("before").toString()) == bytesOf(Who::Store, plan));
	CHECK(p.answer(Files::Write) && p.idle() && p.address.held(Who::Store, plan) == mine && p.troubles().isEmpty());
	// One that had nothing wrong before: a warning, for the device may make its own of what it is given.
	Writer q;
	CHECK(q.joins());
	(void)q.edits(plan, '#');
	CHECK(q.files.write(plan) && q.asksToWrite());
	q.address.goesWrong(Wrong::Ignores);
	CHECK(q.answer(Files::Write) && q.idle() && q.troubles().size() == 1 && q.problems()->errorCount() == 0 && !q.troubles().value(0).contains(QStringLiteral("part old")));
}

// Put back, and that did not end well either: what goes on is the putting back, and the copy goes only where somebody asks for it by its name.
void writeBack()
{
	const auto old = bytesOf(Who::Store, plan);
	for (const auto how : {Wrong::LosesReadBack, Wrong::LosesSave, Wrong::RefusesLater, Wrong::Full, Wrong::Ignores, Wrong::RefusesFirst})
		for (const bool copy : {false, true}) {
			Writer p;
			CHECK(p.joins());
			const auto mine = p.edits(plan, '#').replace("20.5", "20.4");
			CHECK(files::write(p.copy(plan), mine) && p.files.write(plan) && p.asksToWrite() && !p.fact("back").toBool());
			p.address.goesWrong(Wrong::RefusesLater);
			CHECK(p.answer(Files::Write) && p.idle() && p.asksToWrite("partial") && !p.fact("back").toBool());
			p.address.goesWrong(how);
			CHECK(p.answer(Files::PutBack) && p.idle());
			QTest::qWait(20);
			if (!p.session.connected())
				CHECK(p.joins());
			CHECK(p.troubles().size() >= 1);
			const auto sent = p.address.written();
			if (p.files.question().isEmpty())
				p.presses();
			CHECK(await([&] { return p.fact("what") == QStringLiteral("write"); }));
			if (!copy)
				std::printf("  %-22s after %s, back %d: %s\n", how == Wrong::Ignores ? "takes it and has it not" : wrongNames[int(how)], qPrintable(p.fact("after").toString()), p.fact("back").toBool(), qPrintable(p.troubles().value(0)));
			CHECK(p.fact("back").toBool() && files::read(p.fact("before").toString()) == old && p.address.written() == sent);
			QTest::qWait(5);
			CHECK(p.answer(copy ? Files::Write : Files::PutBack) && p.idle() && p.address.held(Who::Store, plan) == (copy ? mine : old));
			QTest::qWait(5);
			CHECK(p.troubles().isEmpty() && files::read(p.copy(plan)) == mine && p.files.question().isEmpty());
			const auto state = Transfers::copyState(p.copy(plan), plan);
			CHECK(state.value(QStringLiteral("known")).toBool() && (state.value(QStringLiteral("differs")).toLongLong() == 0) == copy);
		}
}

// A new order, by the button and not by Write again, after one that stopped part way: what had been there before both is what goes back. And the row of one that is
// settled since has nothing to say of it.
void writeAnew()
{
	const auto old = bytesOf(Who::Store, plan);
	Writer p;
	CHECK(p.joins());
	const auto mine = p.edits(plan, '#');
	CHECK(p.files.write(plan) && p.asksToWrite());
	p.address.goesWrong(Wrong::RefusesLater);
	CHECK(p.answer(Files::Write) && p.idle() && p.asksToWrite("partial") && p.answer(Files::Cancel));
	const auto first = p.files.transfers()->idAt(p.files.transfers()->rowCount() - 1);
	auto later = mine;
	later[7] = '~';
	CHECK(files::write(p.copy(plan), later) && p.files.write(plan) && p.asksToWrite());
	p.address.goesWrong(Wrong::RefusesLater);
	CHECK(p.answer(Files::Write) && p.idle() && p.asksToWrite("partial") && files::read(p.fact("before").toString()) == old && !p.fact("other").toBool());
	CHECK(files::write(p.copy(plan), mine) && p.answer(Files::Cancel) && p.files.writeAgain(first) && p.asksToWrite("partial") && p.fact("other").toBool());
	CHECK(p.answer(Files::PutBack) && p.idle() && p.address.held(Who::Store, plan) == old && p.troubles().isEmpty());
	CHECK(p.files.writeAgain(first) && p.asksToWrite() && p.fact("before").toString().isEmpty() && !p.fact("back").toBool() && p.answer(Files::Cancel));
	// One that came there whole, and nobody heard of it: the next one that stops part way has replaced that, and not what stood there before both.
	CHECK(files::write(p.copy(plan), mine) && p.files.write(plan) && p.asksToWrite());
	p.address.goesWrong(Wrong::LosesSave);
	CHECK(p.answer(Files::Write) && p.idle() && await([&] { return !p.session.connected(); }) && p.address.held(Who::Store, plan) == mine && p.joins());
	CHECK(files::write(p.copy(plan), later) && p.files.write(plan) && p.asksToWrite());
	p.address.goesWrong(Wrong::RefusesLater);
	CHECK(p.answer(Files::Write) && p.idle() && p.asksToWrite("partial") && files::read(p.fact("before").toString()) == mine);
	CHECK(p.answer(Files::PutBack) && p.idle() && p.address.held(Who::Store, plan) == mine && p.troubles().isEmpty());
}

// What goes back is what the last write had replaced: not what stood there before a colleague was at it.
void writeColleague()
{
	const auto old = bytesOf(Who::Store, plan);
	{
		// Refused before it has touched the file; then he changed it.
		Writer p;
		CHECK(p.joins());
		(void)p.edits(plan, '#');
		CHECK(p.files.write(plan) && p.asksToWrite());
		p.address.goesWrong(Wrong::RefusesFirst);
		CHECK(p.answer(Files::Write) && p.idle() && p.address.held(Who::Store, plan) == old);
		p.address.change(Who::Store, plan, '!');
		const auto his = p.address.held(Who::Store, plan);
		p.presses();
		CHECK(p.asksToWrite("failed") && p.answer(Files::Write) && p.idle() && p.asksToWrite("changed"));
		p.address.goesWrong(Wrong::RefusesLater);
		CHECK(p.answer(Files::Write) && p.idle() && p.asksToWrite("partial") && files::read(p.fact("before").toString()) == his);
		CHECK(p.answer(Files::PutBack) && p.idle() && p.address.held(Who::Store, plan) == his && p.troubles().isEmpty());
	}
	for (const bool back : {false, true}) {
		// Stopped part way; then he was at it. That is no part of ours: it is asked about first, as ever.
		Writer p;
		CHECK(p.joins());
		const auto mine = p.edits(plan, '#');
		CHECK(p.files.write(plan) && p.asksToWrite());
		p.address.goesWrong(Wrong::RefusesLater);
		CHECK(p.answer(Files::Write) && p.idle() && p.asksToWrite("partial"));
		p.address.change(Who::Store, plan, '!');
		const auto his = p.address.held(Who::Store, plan);
		const auto sent = p.address.written();
		CHECK(p.answer(back ? Files::PutBack : Files::Write) && p.idle() && p.asksToWrite("changed") && p.address.written() == sent && p.address.held(Who::Store, plan) == his && p.fact("back").toBool() == back);
		CHECK(p.answer(back ? Files::PutBack : Files::Write) && p.idle() && p.address.held(Who::Store, plan) == (back ? old : mine) && p.troubles().isEmpty());
		// His is here as well.
		int kept = 0;
		for (const auto& each : p.kept())
			kept += files::read(each) == his;
		CHECK(kept == 1);
	}
}

// The program's own reason holds until the first byte has left; and a row of Transfers in a panel of the program's own asks like any other way.
void writeHeld()
{
	Writer p;
	CHECK(p.joins());
	const auto mine = p.edits(plan, '#');
	CHECK(p.files.write(plan) && p.asksToWrite());
	p.address.slow(40);
	CHECK(p.answer(Files::Write) && p.address.written() == 0);
	p.files.setWriteBlocked(QStringLiteral("the pump is running"));
	p.address.slow(0);
	CHECK(p.idle() && p.address.written() == 0 && p.troubles().size() == 1 && p.troubles().value(0).contains(QStringLiteral("Not written: the pump is running")));
	const int row = p.files.transfers()->rowCount() - 1;
	// One press there.
	CHECK(!p.files.transfers()->retry(row, true) && p.idle() && p.address.written() == 0 && p.files.question().isEmpty());
	p.files.setWriteBlocked({});
	CHECK(p.files.transfers()->retry(row, true) && p.asksToWrite("failed") && p.quiet() && p.address.written() == 0);
	CHECK(p.answer(Files::Write) && p.idle() && p.address.held(Who::Store, plan) == mine && p.troubles().isEmpty());
	// The line of a write that runs is not its end for a second call.
	auto later = mine;
	later[7] = '~';
	CHECK(files::write(p.copy(plan), later) && p.files.write(plan) && p.files.write(plan) && p.asksToWrite());
	p.ended.clear();
	p.address.slow(5);
	CHECK(p.answer(Files::Write));
	QTest::qWait(10);
	CHECK(p.ended.isEmpty() && p.files.transfers()->activeCount() == 1 && p.idle() && p.ended == QStringList{plan + QStringLiteral(": ")});
	p.address.slow(0);
}

// The bytes that the answer was given for go, or none: another program writes into the copy in that very moment. And what was kept goes back as it was kept.
void writeSame()
{
	int asked = 0, went = 0;
	for (int round = 0; round < 60; ++round) {
		Writer p;
		CHECK(p.joins());
		const auto mine = p.edits(plan, '#');
		auto other = mine;
		other[9] = '*';
		const auto copy = p.copy(plan);
		CHECK(p.files.write(plan) && p.asksToWrite());
		std::atomic<bool> go = false;
		std::unique_ptr<QThread> tool(QThread::create([&] {
			while (!go)
				;
			QThread::usleep(static_cast<unsigned long>(round) * 25);
			if (QFile file(copy); file.open(QIODevice::ReadWrite))
				(void)file.write(other);
		}));
		tool->start(QThread::HighestPriority);
		go = true;
		CHECK(p.answer(Files::Write) && p.idle() && tool->wait());
		QTest::qWait(1);
		const auto held = p.address.held(Who::Store, plan);
		CHECK(held == mine || held == bytesOf(Who::Store, plan));
		++(held == mine ? went : asked);
	}
	std::printf("  %d went, %d asked again or not written\n", went, asked);
	Writer p;
	CHECK(p.joins());
	(void)p.edits(plan, '#');
	CHECK(p.files.write(plan) && p.asksToWrite());
	p.address.goesWrong(Wrong::RefusesLater);
	CHECK(p.answer(Files::Write) && p.idle() && p.asksToWrite("partial"));
	const auto sent = p.address.written();
	CHECK(files::write(p.fact("before").toString(), QByteArray(everything, 'x')) && p.answer(Files::PutBack) && p.idle() && p.quiet() && p.address.written() == sent);
	std::printf("  %s\n", qPrintable(p.files.problem()));
	CHECK(p.files.problem().contains(QStringLiteral("was changed on this computer")) && p.troubles().size() == 1);
}

// What the second look at it found.

// Every figure of it is one of ours, and the number is not: a colleague has made it of what stood there. That is his, and is asked about.
void writeFigures()
{
	Writer p;
	CHECK(p.joins());
	const auto old = bytesOf(Who::Store, note);
	auto mine = p.edits(note, '#');
	mine[2] = '#';
	CHECK(files::write(p.copy(note), mine) && p.files.write(note) && p.asksToWrite());
	p.address.goesWrong(Wrong::LosesReadBack);
	CHECK(p.answer(Files::Write) && p.idle() && await([&] { return !p.session.connected(); }) && p.address.held(Who::Store, note) == mine && p.joins());
	auto his = mine;
	his[2] = old[2];
	p.address.puts(Who::Store, note, his);
	const auto sent = p.address.written();
	p.presses();
	CHECK(p.asksToWrite("unchecked") && p.answer(Files::Write) && p.idle() && p.asksToWrite("changed") && p.address.written() == sent && p.address.held(Who::Store, note) == his);
	// Told to, it goes; and what goes back after it is his.
	CHECK(p.answer(Files::Write) && p.idle() && p.address.held(Who::Store, note) == mine && p.troubles().isEmpty());
	// Of a longer one a piece is whole or not at all: a colleague's in the middle of one is seen.
	const auto plans = p.edits(plan, '#').replace("20.5", "20.4");
	CHECK(files::write(p.copy(plan), plans) && p.files.write(plan) && p.asksToWrite());
	p.address.goesWrong(Wrong::RefusesLater);
	CHECK(p.answer(Files::Write) && p.idle() && p.asksToWrite("partial"));
	auto part = p.address.held(Who::Store, plan);
	const auto was = bytesOf(Who::Store, plan);
	int at = 0;
	while (plans[at] == was[at])
		++at;
	CHECK(at < 1024 && part[at] == plans[at]);
	part[at] = was[at];
	p.address.puts(Who::Store, plan, part);
	CHECK(p.answer(Files::PutBack) && p.idle() && p.asksToWrite("changed") && p.fact("back").toBool() && p.address.held(Who::Store, plan) == part);
}

// The copy cannot go: it is the same as the device's file by now, or gone, or of another length. What the device had can go back all the same.
void writeWayBack()
{
	const auto old = bytesOf(Who::Store, plan);
	for (int way = 0; way < 3; ++way) {
		Writer p;
		CHECK(p.joins());
		(void)p.edits(plan, '#').replace("20.5", "20.4");
		auto mine = files::read(p.copy(plan));
		mine.replace("20.5", "20.4");
		CHECK(files::write(p.copy(plan), mine) && p.files.write(plan) && p.asksToWrite());
		p.address.goesWrong(Wrong::RefusesLater);
		CHECK(p.answer(Files::Write) && p.idle() && p.asksToWrite("partial") && p.answer(Files::Cancel));
		const auto mixed = p.address.held(Who::Store, plan);
		if (way == 0) {
			CHECK(p.files.replaceCopy(plan) && await([&] { return p.fact("what") == QStringLiteral("copy"); }) && p.answer(Files::Replace) && p.idle() && files::read(p.copy(plan)) == mixed);
		} else if (way == 1) {
			CHECK(QFile::remove(p.copy(plan)));
		} else {
			CHECK(files::write(p.copy(plan), "short"));
		}
		ux::DeviceBytes::changed();
		p.presses();
		const bool asked = p.asksToWrite("partial");
		if (!asked)
			std::printf("  way %d: %s\n", way, qPrintable(p.files.problem()));
		CHECK(asked && files::read(p.fact("before").toString()) == old);
		// The copy is no answer then, and says why; the other one is.
		const auto sent = p.address.written();
		CHECK(!p.files.whyNotWrite(plan).isEmpty() && p.files.whyNotWrite(plan, true).isEmpty() && p.answer(Files::Write) && p.quiet() && p.address.written() == sent);
		p.presses();
		CHECK(p.asksToWrite("partial") && p.answer(Files::PutBack) && p.idle() && p.address.held(Who::Store, plan) == old && p.troubles().isEmpty());
	}
}

// The list of transfers is tidied up: what the device's file is, and what it had, is known all the same.
void writeTidied()
{
	const auto old = bytesOf(Who::Store, plan);
	Writer p;
	CHECK(p.joins());
	const auto mine = p.edits(plan, '#');
	CHECK(p.files.write(plan) && p.asksToWrite());
	p.address.goesWrong(Wrong::RefusesLater);
	CHECK(p.answer(Files::Write) && p.idle() && p.asksToWrite("partial") && p.answer(Files::Cancel) && p.troubles().size() == 1);
	const auto said = p.troubles();
	p.files.transfers()->clearFinished();
	QTest::qWait(5);
	CHECK(p.files.transfers()->rowCount() == 0 && p.troubles() == said && lines(p.session.log()).filter(QStringLiteral("Resolved")).isEmpty());
	// The button, and not the link of the problem: stopped once more, what it had is what stood there before both.
	CHECK(p.files.write(plan) && p.asksToWrite());
	p.address.goesWrong(Wrong::RefusesLater);
	CHECK(p.answer(Files::Write) && p.idle() && p.asksToWrite("partial") && files::read(p.fact("before").toString()) == old && p.answer(Files::Cancel));
	p.files.transfers()->clearFinished();
	p.presses();
	CHECK(p.asksToWrite("partial") && p.answer(Files::PutBack) && p.idle() && p.address.held(Who::Store, plan) == old && p.troubles().isEmpty() && files::read(p.copy(plan)) == mine);
	// Settled, it goes with the next tidying.
	p.files.transfers()->clearFinished();
	CHECK(p.troubles().isEmpty() && p.files.transfers()->rowCount() == 0);
}

// The results of the writes in Transfers, as they stand there.
QStringList uploads(Writer& p)
{
	QStringList out;
	const auto* rows = p.files.transfers();
	for (int row = 0; row < rows->rowCount(); ++row)
		if (const auto at = rows->index(row); at.data(Transfers::UploadRole).toBool())
			out << at.data(Transfers::ResultRole).toString();
	return out;
}

// A row of Transfers does not go on saying what is past: the next try of that file takes its place. And what was tidied away stands nowhere else either.
void writeSettled()
{
	Writer p;
	CHECK(p.joins());
	const auto mine = p.edits(plan, '#');
	p.address.change(Who::Store, plan, '!');
	CHECK(p.files.write(plan) && p.asksToWrite() && p.answer(Files::Write) && p.idle() && p.asksToWrite("changed") && uploads(p).size() == 1);
	CHECK(p.answer(Files::Write) && p.idle() && p.address.held(Who::Store, plan) == mine && p.troubles().isEmpty());
	const bool one = await([&] { return uploads(p).size() == 1; }, 2000);
	std::printf("  %s\n", qPrintable(uploads(p).join(QStringLiteral(" | "))));
	CHECK(one && uploads(p)[0].startsWith(QStringLiteral("Written")));
	// Stopped part way, and put back: nothing says "part old, part new" any more, and the one that ended well stays.
	(void)p.edits(plan, '=');
	p.address.goesWrong(Wrong::RefusesLater);
	CHECK(p.files.write(plan) && p.asksToWrite() && p.answer(Files::Write) && p.idle() && p.asksToWrite("partial") && uploads(p).size() == 2 && p.answer(Files::PutBack) && p.idle() && p.address.held(Who::Store, plan) == mine);
	CHECK(await([&] { return uploads(p).filter(QStringLiteral("part old")).isEmpty(); }, 2000) && uploads(p).size() == 2 && uploads(p).filter(QStringLiteral("Written")).size() == 2);
	// Tidied: the line over the file goes with its row.
	p.address.change(Who::Store, plan, '?');
	CHECK(p.files.write(plan) && p.asksToWrite() && p.answer(Files::Write) && p.idle() && p.asksToWrite("changed") && p.answer(Files::Cancel) && !p.files.troubleOf(p.copy(plan)).isEmpty());
	int told = 0;
	QObject::connect(&p.files, &Files::troubleChanged, &p.files, [&] { ++told; });
	p.files.transfers()->clearFinished();
	CHECK(p.files.troubleOf(p.copy(plan)).isEmpty() && p.troubles().isEmpty() && told > 0);
}

// Several ends to be asked about: one at a time, each once, whatever happens meanwhile.
void writeWaiting()
{
	// So many times was it asked about this file.
	const auto times = [](const Writer& p, const QString& path) { return std::count_if(p.asked.cbegin(), p.asked.cend(), [&](const QVariantMap& each) { return each.value(QStringLiteral("path")) == path; }); };
	const auto about = [](Writer& p, const QString& path, const char* after) { return p.asksToWrite(after) && p.fact("path") == path; };
	// Both are another one on the device by now: the plan is asked about, and the note waits.
	const auto both = [&](Writer& p) {
		(void)p.edits(plan, '#');
		(void)p.edits(note, '#');
		p.address.change(Who::Store, plan, '!');
		p.address.change(Who::Store, note, '!');
		CHECK(p.files.write(plan) && p.files.write(note) && about(p, plan, "") && p.answer(Files::Write) && about(p, note, "") && p.idle() && p.answer(Files::Write) && p.idle());
		CHECK(about(p, plan, "changed") && await([&] { return p.troubles().size() == 2; }));
	};
	{
		// The row of the one that waits is pressed, and its problem, and the one that is on the screen: each is asked about once.
		Writer p;
		CHECK(p.joins());
		both(p);
		const auto* rows = p.files.transfers();
		for (int row = 0; row < rows->rowCount(); ++row)
			if (rows->index(row).data(Transfers::UploadRole).toBool())
				CHECK(p.files.writeAgain(rows->idAt(row)));
		CHECK(p.files.write(note) && p.files.write(plan) && p.quiet());
		CHECK(about(p, plan, "changed") && p.answer(Files::Cancel) && about(p, note, "changed") && p.answer(Files::Cancel) && p.quiet());
		CHECK(p.files.question().isEmpty() && times(p, plan) == 2 && times(p, note) == 2 && p.address.written() == 0);
	}
	{
		// The connection goes: what was not asked yet is not asked on another one, and both stay among the problems.
		Writer p;
		CHECK(p.joins());
		both(p);
		p.address.cut();
		CHECK(await([&] { return !p.session.connected(); }) && p.files.question().isEmpty() && p.troubles().size() == 2);
		CHECK(p.joins() && p.quiet(500) && p.files.question().isEmpty() && times(p, plan) == 2 && times(p, note) == 1 && p.troubles().size() == 2 && p.address.written() == 0);
	}
	{
		// A third one of another kind, stopped part way: in turn, and each with its own way on.
		Writer p;
		CHECK(p.joins());
		(void)p.edits(table, '#');
		const auto old = bytesOf(Who::Store, table);
		both(p);
		p.address.goesWrong(Wrong::RefusesLater);
		CHECK(p.files.write(table) && p.answer(Files::Cancel));
		CHECK(about(p, note, "changed") && p.answer(Files::Cancel) && about(p, table, "") && p.answer(Files::Write) && p.idle() && about(p, table, "partial") && p.troubles().size() == 3);
		CHECK(p.answer(Files::PutBack) && p.idle() && p.address.held(Who::Store, table) == old && p.troubles().size() == 2 && p.files.question().isEmpty());
	}
	// What happens to the window under a question: its tab is closed, the list is tidied, changes are locked for a while. The answer holds after each of them.
	for (const int what : {0, 1, 2}) {
		Writer p;
		CHECK(p.joins());
		const auto mine = p.edits(plan, '#');
		p.address.change(Who::Store, plan, '!');
		CHECK(p.files.write(plan) && p.asksToWrite() && p.answer(Files::Write) && p.idle() && about(p, plan, "changed"));
		if (what == 0)
			p.files.opened()->close(p.files.opened()->rowOf(p.copy(plan)));
		if (what == 1)
			p.files.transfers()->clearFinished();
		if (what == 2) {
			p.files.transfers()->setAllowChanges(false);
			QTest::qWait(50);
			CHECK(about(p, plan, "changed"));
			p.files.transfers()->setAllowChanges(true);
		}
		QTest::qWait(50);
		std::printf("  %s\n", what == 0 ? "its tab is closed" : what == 1 ? "the list is tidied" : "locked for a while");
		CHECK(about(p, plan, "changed") && p.answer(Files::Write) && p.idle() && p.address.held(Who::Store, plan) == mine && p.troubles().isEmpty() && times(p, plan) == 2);
	}
}

// A way on pressed in a list, where nobody hears what a call answers, ends in a question, in something that begins, or in a sentence: refused().
void writeRefused()
{
	QStringList said;
	Writer p;
	CHECK(p.joins());
	const auto its = p.copy(plan);
	QObject::connect(&p.files, &Files::refused, &p.files, [&](const QString& why, const QString& copy) {
		said << why;
		CHECK(copy == its);
	});
	// From its first line to its last, so that it is part old, part new.
	const auto mine = p.edits(plan, '#').replace("20.5", "20.4");
	CHECK(files::write(p.copy(plan), mine));
	p.address.goesWrong(Wrong::LosesLater);
	CHECK(p.files.write(plan) && p.asksToWrite() && p.answer(Files::Write) && p.idle() && await([&] { return !p.session.connected(); }) && p.troubles().size() == 1);
	// Both ways of its problem, and the link of its row.
	const auto presses = [&](const char* state, const QString& reason, int ways) {
		const auto key = p.keys().value(0);
		for (int way = 0; way < ways; ++way) {
			said.clear();
			if (way == 0)
				p.problems()->fix(key);
			else if (way == 1)
				CHECK(!p.files.transfers()->retry(p.files.transfers()->rowOfId(key.section(QLatin1Char(':'), -1)), true));
			else
				p.problems()->also(key);
			QTest::qWait(20);
			std::printf("  %-14s %d: %s\n", state, way, qPrintable(said.join(QStringLiteral(" | "))));
			CHECK(said.size() == 1 && said[0].contains(reason) && p.files.question().isEmpty() && p.files.transfers()->lookProgress() < 0);
		}
	};
	presses("no connection", QStringLiteral("plan.csv was not written: the connection ended."), 2);
	p.whom = Who::OtherStore;
	p.address.turn(Who::OtherStore);
	CHECK(p.joins());
	presses("another one", QStringLiteral("this is Store, ID S-0002"), 2);
	p.whom = Who::Store;
	p.address.turn(Who::Store);
	CHECK(p.closes() && p.joins() && files::sees(p.files, p.copy(plan), [&] { return p.troubles().value(0).contains(QStringLiteral("is part old, part new")); }));
	p.files.transfers()->setAllowChanges(false);
	presses("locked", QStringLiteral("changes to the device are locked"), 3);
	// Pressed again and again it is one line of the log that counts.
	const auto before = lines(p.session.log()).size();
	for (int press = 0; press < 10; ++press)
		p.presses();
	QTest::qWait(20);
	std::printf("  %s\n", qPrintable(lines(p.session.log()).value(0)));
	CHECK(lines(p.session.log()).size() <= before + 1 && lines(p.session.log()).value(0).contains(QStringLiteral("changes to the device are locked. 1")) && lines(p.session.log()).value(0).contains(QStringLiteral(" times, last at ")));
	p.files.transfers()->setAllowChanges(true);
	said.clear();
	p.presses();
	CHECK(p.asksToWrite("partial") && said.isEmpty());
}

// Opened while what the device had is on its way back: the copy was the device's when that was decided, and is the only one of a person's when it is read.
void writeRaced()
{
	for (int wait = 0; wait < 12; ++wait) {
		Writer p;
		CHECK(p.joins());
		const auto mine = p.edits(plan, '#');
		CHECK(p.files.write(plan) && p.asksToWrite());
		p.address.goesWrong(Wrong::Full);
		CHECK(p.answer(Files::Write) && p.idle() && p.troubles().size() == 1);
		p.presses();
		CHECK(p.asksToWrite("unkept"));
		p.address.slow(1);
		(void)p.answer(Files::PutBack);
		QTest::qWait(wait);
		(void)p.files.open(plan);
		p.address.slow(0);
		CHECK(p.idle());
		bool here = false;
		for (QDirIterator each(p.dir.path(), QDir::Files, QDirIterator::Subdirectories); !here && each.hasNext();)
			here = files::read(each.next()) == mine;
		if (!here)
			std::printf("  opened %d ms after it: what the person wrote is nowhere\n", wait);
		CHECK(here);
	}
}

// Any order of all that a person, a colleague, another program, the line and the device can do, over two devices of one kind at one address. Whatever that is: no byte comes to a device
// without an answer before it; what was replaced there is on this computer; a file that is part old, part new by us is among the problems; what ended well is what was asked about; and what
// is put back is, byte for byte, what the last write had replaced.
void writeOrders()
{
	const int seeds = qEnvironmentVariableIntValue("TELEMETRY_SEEDS") > 0 ? qEnvironmentVariableIntValue("TELEMETRY_SEEDS") : 40, first = qEnvironmentVariableIntValue("TELEMETRY_SEED");
	const int often = qEnvironmentVariableIntValue("TELEMETRY_LOOKS") > 0 ? qEnvironmentVariableIntValue("TELEMETRY_LOOKS") : 40;
	int answers = 0, touched = 0, mixtures = 0, good = 0, backs = 0, looked = 0;
	for (int seed = first; seed < first + seeds; ++seed) {
		QRandomGenerator chance(static_cast<quint32>(seed + 1));
		const auto one = [&](int of) { return int(chance.bounded(of)); };
		QStringList told;
		Writer p;
		CHECK(p.joins() && p.files.open(plan) && p.idle());
		// What each device has had there as a whole.
		QHash<int, QList<QByteArray>> wholes{{int(Who::Store), {bytesOf(Who::Store, plan)}}, {int(Who::OtherStore), {bytesOf(Who::OtherStore, plan)}}};
		// What the last write that touched it had replaced; what it has left there, while that is not settled.
		QHash<int, QByteArray> replaced, left;
		const auto held = [&] { return p.address.held(p.whom, plan); };
		const auto onDisk = [&](const QByteArray& bytes) {
			for (QDirIterator each(p.dir.path(), QDir::Files, QDirIterator::Subdirectories); each.hasNext();)
				if (files::read(each.next()) == bytes)
					return true;
			return false;
		};
		const auto fails = [&](const char* what) {
			std::printf("  seed %d: %s, after %s\n  %s\n", seed, what, qPrintable(told.join(QStringLiteral(", "))), qPrintable(p.troubles().join(QStringLiteral("\n  "))));
			CHECK(false);
		};
		for (int step = 0; step < 30; ++step) {
			const auto before = held();
			const auto sent = p.address.written();
			QByteArray asked;
			switch (one(12)) {
				case 0:
				case 1: {
					auto bytes = files::read(p.copy(plan));
					if (bytes.size() != everything)
						break;
					for (int at = one(400); at < bytes.size(); at += 300 + one(900))
						bytes[at] = char('a' + one(26));
					CHECK(files::write(p.copy(plan), bytes));
					ux::DeviceBytes::changed();
					told << QStringLiteral("edits");
					if (one(4) == 0)
						break;
					[[fallthrough]];
				}
				case 2:
				case 3:
					(void)p.files.write(plan);
					told << QStringLiteral("write");
					break;
				case 4:
					if (p.troubles().size() > 0)
						p.problems()->fix(p.keys().value(one(int(p.keys().size()))));
					told << QStringLiteral("again");
					break;
				case 5:
					p.address.goesWrong(Wrong(one(int(Wrong::Ignores) + 1)));
					told << QStringLiteral("goes wrong");
					break;
				case 6:
					p.address.change(p.whom, plan, char('A' + one(26)));
					if (wholes[int(p.whom)].contains(before))
						wholes[int(p.whom)] << held();
					told << QStringLiteral("colleague");
					continue;
				case 7:
					(void)p.files.open(plan);
					told << QStringLiteral("open");
					break;
				case 8:
					if (one(3) == 0) {
						p.whom = p.whom == Who::Store ? Who::OtherStore : Who::Store;
						p.address.turn(p.whom);
						(void)p.closes();
						p.address.goesWrong(Wrong::Nothing);
						told << QStringLiteral("other device");
						CHECK(p.joins() && p.files.open(plan) && p.idle());
						continue;
					}
					break;
				case 9:
					p.address.restart(p.whom);
					told << QStringLiteral("restart");
					(void)await([&] { return !p.session.connected(); }, 500);
					if (p.address.held(p.whom, plan) != before && !wholes[int(p.whom)].contains(held()))
						// What it had kept was part of each already.
						told << QStringLiteral("(mixed)");
					break;
				case 10:
				case 11:
					// Its folder is another one: the device has another name, or the program keeps its files elsewhere; with its tabs open, or not.
					if (one(3) != 0)
						break;
					while (one(2) == 0 && p.files.opened()->rowCount() > 0 && p.files.opened()->modifiedNames().isEmpty())
						p.files.opened()->close(0);
					if (one(2) == 0) {
						p.address.named(p.whom, std::array{"Store", "Yard", "Shed"}[std::size_t(one(3))]);
						(void)p.closes();
						p.address.goesWrong(Wrong::Nothing);
						told << QStringLiteral("other name");
						CHECK(p.joins());
					} else {
						p.files.setFolder(p.dir.filePath(one(2) == 0 ? QStringLiteral("devices") : QStringLiteral("project")));
						told << QStringLiteral("other folder");
					}
					if (one(2) == 0)
						(void)p.files.open(plan);
					break;
				default:
					break;
			}
			// What was opened is there; and a question is answered, somehow.
			CHECK(p.idle());
			QTest::qWait(1);
			(void)await([&] { return p.files.question().isEmpty() || (!p.asked.isEmpty() && p.asked.last().value(QStringLiteral("number")) == p.fact("number")); }, 500);
			const auto had = held();
			bool ordered = false, back = false;
			if (!p.files.question().isEmpty()) {
				const bool write = p.fact("what") == QStringLiteral("write");
				auto how = std::array{Files::Write, Files::Write, Files::Write, Files::PutBack, Files::PutBack, Files::Cancel, Files::Replace}[std::size_t(one(7))];
				const auto wasBefore = p.fact("before").toString();
				// As often as not where that is to be had.
				if (write && !wasBefore.isEmpty() && one(2) == 0)
					how = Files::PutBack;
				ordered = write && (how == Files::Write || (how == Files::PutBack && !wasBefore.isEmpty()));
				back = ordered && how == Files::PutBack;
				asked = ordered ? files::read(how == Files::PutBack ? wasBefore : p.copy(plan)) : QByteArray{};
				const auto* content = p.files.opened()->contentFor(p.copy(plan));
				CHECK(!ordered || !content || !content->modified());
				told << QStringLiteral("answer %1").arg(int(how));
				p.ended.clear();
				const int cuts = ordered ? one(6) : -1;
				if (cuts >= 3)
					p.address.slow(1);
				if (cuts == 5) {
					const auto wrong = one(int(Wrong::Ignores) + 1);
					p.address.goesWrong(Wrong(wrong));
					told << QStringLiteral("wrong %1").arg(wrong);
				}
				(void)p.answer(how);
				++answers;
				if (cuts == 3 || cuts == 4) {
					const int pieces = one(6);
					(void)await([&] { return p.address.written() - sent >= pieces * 1000 || p.files.transfers()->activeCount() == 0; }, 500);
					if (cuts == 3)
						p.address.cut();
					else if (p.files.transfers()->activeCount() > 0)
						p.files.transfers()->cancel(p.files.transfers()->rowCount() - 1);
					told << (cuts == 3 ? QStringLiteral("cut") : QStringLiteral("cancel"));
				}
			}
			CHECK(p.idle());
			p.address.slow(0);
			QTest::qWait(2);
			const auto now = held();
			if (qEnvironmentVariableIsSet("TELEMETRY_TELLS")) {
				const auto sum = [](const QByteArray& bytes) { return QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex().left(5); };
				std::printf("  %2d %-28s device %s -> %s, copy %s, asked %s, replaced %s, left %s | %s | %s\n", step, qPrintable(told.value(told.size() - 1)), sum(before).constData(), sum(now).constData(), sum(files::read(p.copy(plan))).constData(),
				            asked.isEmpty() ? "-" : sum(asked).constData(), sum(replaced.value(int(p.whom))).constData(), sum(left.value(int(p.whom))).constData(), qPrintable(p.files.transfers()->rowCount() > 0 ? p.files.transfers()->index(p.files.transfers()->rowCount() - 1).data(Transfers::ResultRole).toString() : QString{}), qPrintable(p.ended.join(QLatin1Char(' ')).left(90)));
			}
			if (!ordered && p.address.written() != sent)
				fails("written without an order");
			if (ordered) {
				if (now != had) {
					++touched;
					if (!onDisk(had))
						fails("what it had is not here");
				}
				if (!wholes[int(p.whom)].contains(asked))
					wholes[int(p.whom)] << asked;
				const bool well = p.ended.contains(plan + QStringLiteral(": "));
				const int who = int(p.whom);
				if (well) {
					++good;
					if (now != asked)
						fails("well, and it is something else");
				}
				if (back && well) {
					++backs;
					if (replaced.contains(who) && now != replaced[who]) {
						// Whose is it, and how far from it?
						int from = 0;
						while (now[from] == replaced[who][from])
							++from;
						std::printf("  what goes back differs at %d; it was left so: %d, had %d\n", from, left.value(who) == had, wholes[who].contains(had));
						fails("another one goes back than the last write had replaced");
					}
				}
				// Also one that the device has taken and does not have: its bytes came.
				const bool came = p.address.written() != sent;
				// A mixture that ours have left is nobody's file: what was there before it goes back.
				if (came && !back && (left.value(who) != had || wholes[who].contains(had)))
					replaced[who] = had;
				if (well)
					left.remove(who);
				else if (came)
					left[who] = now;
			}
			if (!wholes[int(p.whom)].contains(now)) {
				++mixtures;
				if (p.troubles().isEmpty())
					fails("part of each, and nobody says so");
			}
			if (!p.session.connected())
				CHECK(p.joins());
			// Nobody does anything for a while, and the device's file is read by itself: nothing is written by that, and a file that is part of each stays a trouble.
			if (!p.troubles().isEmpty() && one(often) == 0) {
				const auto said = p.troubles();
				const auto was = p.address.written();
				(void)await([&] { return p.troubles() != said; }, 4000);
				QTest::qWait(20);
				if (p.address.written() != was || held() != now)
					fails("written by looking");
				if (!wholes[int(p.whom)].contains(now) && p.troubles().isEmpty())
					fails("looked at: part of each, and nobody says so");
				looked += p.troubles() != said;
				told << QStringLiteral("looks");
			}
		}
	}
	std::printf("  %d times looked at what a cut had left\n", looked);
	std::printf("  %d answers, %d writes that touched a file, %d ended well, %d of them put back, %d times part of each\n", answers, touched, good, backs, mixtures);
	CHECK(first != 0 || (touched > 40 && mixtures > 20 && good > 20));
}
// What the third look found.

// Stopped part way, and then the device's folder is another one: it was given another name, the program keeps its files elsewhere, or it is on another port and has no ID. What it had
// lies where it was kept, and goes back from there; and where that cannot be, it is said why.
void writeElsewhere()
{
	const auto old = bytesOf(Who::Store, plan);
	const auto stopped = [](Writer& p) {
		const auto mine = p.edits(plan, '#').replace("20.5", "20.4");
		CHECK(files::write(p.copy(plan), mine) && p.files.write(plan) && p.asksToWrite());
		p.address.goesWrong(Wrong::LosesLater);
		CHECK(p.answer(Files::Write) && p.idle() && await([&] { return !p.session.connected(); }) && p.troubles().size() == 1 && p.kept().size() == 1);
		while (p.files.opened()->rowCount() > 0)
			p.files.opened()->close(0);
		return mine;
	};
	const auto backs = [&](Writer& p, Who who = Who::Store) {
		const auto sent = p.address.written();
		p.ended.clear();
		const bool went = p.answer(Files::PutBack) && p.idle() && p.address.held(who, plan) == old && p.address.written() == sent + everything && p.troubles().isEmpty();
		if (!went)
			std::printf("  did not go back: %s | %s | %s\n", qPrintable(p.files.problem()), qPrintable(p.ended.join(QLatin1Char(' '))), qPrintable(p.troubles().join(QStringLiteral(" | "))));
		return went;
	};
	const auto root = [](Writer& p) { return p.files.folder(); };
	// Another name: its folder has it before the link is pressed, or as it is asked; and the copy went along, so it can be written as well.
	for (const bool back : {true, false}) {
		Writer p;
		CHECK(p.joins());
		const auto mine = stopped(p);
		p.address.named(Who::Store, "Yard");
		CHECK(p.joins());
		p.presses();
		CHECK(p.asksToWrite("partial"));
		std::printf("  %s\n  %s\n", qPrintable(p.fact("before").toString()), qPrintable(p.fact("file").toString()));
		CHECK(QFileInfo::exists(root(p) + QStringLiteral("/Yard [S-0001]")) && !QFileInfo::exists(root(p) + QStringLiteral("/Store [S-0001]")) && files::read(p.fact("before").toString()) == old);
		CHECK(p.files.whyNotWrite(plan, false, p.fact("file").toString()).isEmpty() && !p.fact("other").toBool() && files::read(p.fact("file").toString()) == mine);
		if (back)
			CHECK(backs(p) && Transfers::copyState(root(p) + QStringLiteral("/Yard [S-0001]") + plan, plan).value(QStringLiteral("differs")).toLongLong() > 0);
		else
			CHECK(p.answer(Files::Write) && p.idle() && p.address.held(Who::Store, plan) == mine && p.troubles().isEmpty());
	}
	// Renamed while it is asked.
	{
		Writer p;
		CHECK(p.joins());
		(void)stopped(p);
		CHECK(p.joins());
		p.presses();
		CHECK(p.asksToWrite("partial") && QDir(root(p)).rename(QStringLiteral("Store [S-0001]"), QStringLiteral("Shed [S-0001]")) && backs(p));
	}
	// The program keeps its files elsewhere now: with nothing there, and with a copy of its own there.
	for (const bool has : {false, true}) {
		Writer p;
		CHECK(p.joins());
		(void)stopped(p);
		const auto before = p.kept().value(0), copy = p.copy(plan);
		p.files.setFolder(p.dir.filePath(QStringLiteral("project")));
		CHECK(p.joins());
		if (has)
			CHECK(p.files.open(plan) && p.idle() && QFileInfo::exists(p.copy(plan)) && p.copy(plan) != copy);
		p.presses();
		CHECK(p.asksToWrite("partial") && p.fact("before") == before && p.fact("file") == copy && p.fact("other").toBool() == false);
		const auto why = p.files.whyNotWrite(plan, false, copy);
		std::printf("  %s\n", qPrintable(why));
		CHECK(why.startsWith(QStringLiteral("your copy is in ")) && p.files.whyNotWrite(plan, true, copy).isEmpty());
		// Not the copy: that is said, and nothing goes.
		const auto sent = p.address.written();
		p.ended.clear();
		CHECK(p.answer(Files::Write) && p.idle() && p.address.written() == sent && p.ended.size() == 1 && p.ended[0].contains(why) && p.files.problem().contains(why));
		p.presses();
		CHECK(p.asksToWrite("partial") && backs(p));
		CHECK(!has || Transfers::copyState(p.copy(plan), plan).value(QStringLiteral("differs")).toLongLong() > 0);
		CHECK(files::read(before) == old);
	}
	// Without an ID, on another port: the doubt stands, and it goes when a person says so.
	{
		Writer p(Who::NamelessStore);
		CHECK(p.joins());
		(void)stopped(p);
		Address other(Who::NamelessStore);
		other.puts(Who::NamelessStore, plan, p.address.held(Who::NamelessStore, plan));
		p.session.setPort(other.port());
		CHECK(p.joins());
		p.presses();
		CHECK(p.asksToWrite("partial") && p.fact("unsure").toString().contains(QStringLiteral("was on its way to what was on 127.0.0.1:%1 then").arg(p.address.port())) && files::read(p.fact("before").toString()) == old);
		std::printf("  %s\n  %s\n", qPrintable(p.fact("unsure").toString()), qPrintable(p.files.whyNotWrite(plan, false, p.fact("file").toString())));
		CHECK(p.answer(Files::PutBack) && p.idle() && other.held(Who::NamelessStore, plan) == old && p.troubles().isEmpty());
	}
	// It was taken away on this computer while it was asked: said so, and no Cancel.
	{
		Writer p;
		CHECK(p.joins());
		(void)stopped(p);
		CHECK(p.joins());
		p.presses();
		CHECK(p.asksToWrite("partial") && QFile::remove(p.fact("before").toString()));
		p.ended.clear();
		const auto sent = p.address.written();
		CHECK(p.answer(Files::PutBack) && p.idle() && p.quiet() && p.address.written() == sent && p.ended.size() == 1);
		std::printf("  %s\n", qPrintable(p.ended.value(0)));
		CHECK(p.ended.value(0).contains(QStringLiteral("what the device had before is no longer on this computer")) && p.files.problem().contains(QStringLiteral("no longer on this computer")) && p.troubles().size() == 1);
	}
	// It came there whole and nobody heard of it: once the second one is written the log says where the old one is all the same.
	for (const auto how : {Wrong::LosesLast, Wrong::LosesSave, Wrong::LosesReadBack}) {
		Writer p;
		CHECK(p.joins());
		const auto mine = p.edits(plan, '#');
		CHECK(p.files.write(plan) && p.asksToWrite());
		p.address.goesWrong(how);
		CHECK(p.answer(Files::Write) && p.idle() && await([&] { return !p.session.connected(); }) && p.address.held(Who::Store, plan) == mine && p.joins());
		p.presses();
		CHECK(await([&] { return p.fact("what") == QStringLiteral("write"); }) && p.answer(Files::Write) && p.idle() && p.troubles().isEmpty() && p.kept().size() == 1);
		CHECK(says(p.session.log(), QStringLiteral("Files  /cfg/plan.csv written to Store (127.0.0.1:%1): Written \u00b7 checked. What it had is kept as %2").arg(p.address.port()).arg(native(p.kept().value(0)))));
	}
	// A tab that is told another device path, and is closed by whoever hears of it: no other file's row comes back.
	Writer p;
	const auto one = p.dir.filePath(QStringLiteral("one.csv")), two = p.dir.filePath(QStringLiteral("two.csv"));
	auto* opened = p.files.opened();
	CHECK(files::write(one, "1\n") && files::write(two, "2\n") && opened->open(one) == 0 && opened->open(two) == 1);
	QObject::connect(opened->contentFor(one), &ux::FileContent::changed, opened, [=] {
		if (const int row = opened->rowOf(one); row >= 0)
			opened->close(row);
	});
	CHECK(opened->open(one, QStringLiteral("/logs/one.csv")) == -1 && opened->rowCount() == 1);
}
} // namespace

const std::vector<std::pair<const char*, void (*)()>>& files::writeScenarios()
{
	static const std::vector<std::pair<const char*, void (*)()>> all{{"write", writeAsked}, {"write-over", writeOver}, {"write-cut", writeCut}, {"write-other", writeOther}, {"write-goodbye", writeGoodbye},
	    {"write-settled", writeSettled}, {"write-waiting", writeWaiting}, {"write-refused", writeRefused}, {"write-moved", writeMoved}, {"copy-kept", copyKept}, {"folder-beside", folderBeside}, {"write-ends", writeEnds}, {"write-ignored", writeIgnored}, {"write-back", writeBack}, {"write-anew", writeAnew}, {"write-colleague", writeColleague}, {"write-held", writeHeld}, {"write-same", writeSame}, {"write-figures", writeFigures}, {"write-way-back", writeWayBack}, {"write-tidied", writeTidied}, {"write-raced", writeRaced}, {"write-back-again", backAgain}, {"write-elsewhere", writeElsewhere}, {"write-orders", writeOrders}};
	return all;
}
