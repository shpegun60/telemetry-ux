// A copy that goes back to the device: only after a person has said so, each time; what the device had is kept first; and whatever
// goes wrong on the way, a refusal, a line that is cut at any place, a device that starts anew or cannot keep it, is said, with whose it
// was, and there is a way on. After each the bytes on the device, of the copy and of what was kept are compared, and no byte has come to a file of
// the device that nobody had ordered. MIT.
#include "Program.hpp"
#include <Telemetry/UX/DeviceBytes.hpp>
#include <QtCore/QDirIterator>
#include <cstring>

namespace ux = telemetry::ux;
using namespace files;

namespace {
constexpr auto everything = 5000;
const char* const wrongNames[] = {"nothing", "first piece, no answer", "third piece, no answer", "last piece, no answer", "kept, no answer", "read back, no answer", "refuses the first", "refuses the third", "cannot keep it", "starts anew"};

struct Writer : Program {
	explicit Writer(Who who = Who::Store, bool asks = true) : Program(who, asks), whom(who) { session.setAllowChanges(true); }

	Who whom;
	// What went there by an order, as this program counts it.
	qint64 ordered = 0;

	QString copy(const QString& path) const { return files.folder() + QLatin1Char('/') + folder() + path; }
	QString folder() const
	{
		const auto named = files::folderOf(whom);
		return named.isEmpty() ? QStringLiteral("127.0.0.1_%1").arg(address.port()) : named;
	}
	bool joins()
	{
		return connects() && await([&] { return files.list()->fileCount() > 0 && !files.list()->loading(); });
	}
	bool turns(Who who)
	{
		whom = who;
		address.turn(who);
		return closes() && joins();
	}
	// Read, and one byte in the middle of it another one, by another program.
	QByteArray edits(const QString& path, char to)
	{
		CHECK(files.open(path) && idle());
		auto bytes = files::read(copy(path));
		bytes[bytes.size() / 2] = to;
		CHECK(files::write(copy(path), bytes));
		ux::DeviceBytes::changed();
		return bytes;
	}
	QVariant fact(const char* name) const { return files.question().value(QLatin1String(name)); }
	bool asksToWrite(const char* after = nullptr)
	{
		return await([&] { return fact("what") == QStringLiteral("write") && !asked.isEmpty() && asked.last().value(QStringLiteral("number")) == fact("number"); }) &&
		       fact("after").toString() == QLatin1String(after ? after : "");
	}
	QStringList kept() const
	{
		QStringList out;
		for (QDirIterator each(files.folder() + QLatin1Char('/') + folder() + QStringLiteral("/device versions"), QDir::Files, QDirIterator::Subdirectories); each.hasNext();)
			out << each.next();
		out.sort();
		return out;
	}
	ux::ProblemsModel* problems() { return session.log()->problems(); }
	QStringList troubles()
	{
		QStringList out;
		for (const auto& key : keys())
			out << problems()->index(rowOf(key), 0).data(ux::ProblemsModel::TextRole).toString();
		return out;
	}
	// Of the files: a line that is cut is a problem of the connection as well.
	QStringList keys()
	{
		QStringList out;
		for (int row = 0; row < problems()->rowCount(); ++row)
			if (problems()->index(row, 0).data(ux::ProblemsModel::SourceRole).toString() == QStringLiteral("Files"))
				out << problems()->index(row, 0).data(ux::ProblemsModel::KeyRole).toString();
		return out;
	}
	int rowOf(const QString& key)
	{
		int row = 0;
		while (row < problems()->rowCount() && problems()->index(row, 0).data(ux::ProblemsModel::KeyRole).toString() != key)
			++row;
		return row;
	}
	// The link of the one, as a press on it.
	void presses() { problems()->fix(keys().value(0)); }
	// For as long as something could still come of it.
	bool quiet(int milliseconds = 150)
	{
		const auto now = address.written();
		QTest::qWait(milliseconds);
		return address.written() == now;
	}
};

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
	      p.fact("known").toBool() && !p.fact("edited").toBool() && !p.fact("since").toBool() && p.fact("device") == QStringLiteral("Store") && p.fact("place") == QStringLiteral("127.0.0.1:%1").arg(p.address.port()) &&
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
				CHECK(p.troubles().size() == 1 && said.startsWith(QStringLiteral("Store (127.0.0.1:%1), ").arg(p.address.port())) && said.contains(QStringLiteral(": plan.csv: ")));
				CHECK(how == Wrong::LosesSave || how == Wrong::LosesReadBack ? said.contains(QStringLiteral("not checked")) : refusedAtOnce ? said.contains(QStringLiteral("Not written")) : how == Wrong::Full ? said.contains(QStringLiteral("may be lost when the device restarts")) : said.contains(QStringLiteral("part old, part new")));
			}
			// Whoever waits for the end of it hears that it was none.
			CHECK(p.ended.size() > 0 && p.ended.last().startsWith(plan + QStringLiteral(": ")) && p.ended.last().size() > plan.size() + 10);
			// Nothing goes again by itself: not while it is asked, not after a break, not when it is there again.
			const auto sent = p.address.written();
			if (cut) {
				CHECK(p.files.question().isEmpty() && p.joins() && p.quiet(300) && p.address.written() == sent && p.troubles().value(0) == said);
				p.presses();
			}
			if (!cut && !std::strcmp(after, "partial"))
				CHECK(p.asksToWrite(after));
			else if (!cut)
				p.presses();
			CHECK(p.asksToWrite(after));
			const auto before = p.fact("before").toString();
			CHECK(p.quiet() && p.address.written() == sent && before == p.kept().value(0));
			// On from here: the copy once more, or what had been there.
			CHECK(p.answer(back ? Files::PutBack : Files::Write) && p.idle());
			QTest::qWait(30);
			if (const auto now = p.address.held(Who::Store, plan); now != (back ? old : mine) || p.address.written() != sent + everything)
				std::printf("  %s, %s: the device has %s, %lld bytes came, %s; %s\n", wrongNames[each], back ? "put back" : "again", now == mine ? "mine" : now == old ? "its own" : "neither", p.address.written() - sent,
				            qPrintable(p.troubles().join(QStringLiteral(" | "))), qPrintable(p.files.problem()));
			CHECK(p.address.held(Who::Store, plan) == (back ? old : mine) && p.address.written() == sent + everything);
			CHECK(p.troubles().isEmpty() && files::read(p.copy(plan)) == mine && files::read(before) == old && p.files.question().isEmpty());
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
		CHECK(p.files.problem().startsWith(QStringLiteral("plan.csv was not written: it was ordered for Store, ID S-0001, and this is Store, ID S-0002.")) && p.troubles().value(0) == said);
		CHECK(!p.files.writeAgain(p.files.transfers()->idAt(p.files.transfers()->rowCount() - 1)) && !p.files.write(plan));
		CHECK(p.files.problem().contains(QStringLiteral("there is no copy of it on this computer yet")));
		// Its own is its own; and the first one's trouble is not settled by it.
		(void)p.edits(plan, '=');
		CHECK(p.files.write(plan) && p.asksToWrite() && p.answer(Files::Write) && p.idle() && p.address.written() == sent + everything && p.troubles() == QStringList{said});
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
	const std::vector<Hears> heard{of(&Files::questionChanged), of(&Files::asked), of(&Files::finished), of(&Files::copiesChanged), of(&Files::writingChanged), of(&Files::stateChanged),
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
} // namespace

const std::vector<std::pair<const char*, void (*)()>>& files::writeScenarios()
{
	static const std::vector<std::pair<const char*, void (*)()>> all{{"write", writeAsked}, {"write-over", writeOver}, {"write-cut", writeCut}, {"write-other", writeOther}, {"write-goodbye", writeGoodbye}};
	return all;
}
