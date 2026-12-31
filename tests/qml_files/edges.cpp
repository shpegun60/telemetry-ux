// What the review of these files found, each as it was found: an answer that is a while ago, a question behind a question, a
// folder that is another in the middle of a read, a copy changed by a tool that keeps its time, edits that were given up for a
// file which never came, a device that got another name, a junction, and nobody left to ask; a file asked for twice, and a
// folder of the device's that is a link to another place. MIT.
#include "Program.hpp"
#include <Telemetry/UX/DeviceBytes.hpp>
#include <QtCore/QDirIterator>
#include <QtCore/QProcess>
#include <QtCore/QThread>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlEngine>
#include <QtQuick/QQuickWindow>
#include <atomic>

namespace ux = telemetry::ux;
using namespace files;

namespace {
qulonglong received(Files& files, int row)
{
	return files.transfers()->data(files.transfers()->index(row), Transfers::ReceivedRole).toULongLong();
}

// The answer holds for the files it was given about, as they were then: minutes later, and when it is tried again.
void answerHolds()
{
	const auto fresh = [](const std::function<void(Program&, const QString&)>& run) {
		Program program(Who::Pump, true);
		CHECK(program.connects());
		run(program, program.dir.filePath(QStringLiteral("bench")));
	};
	// Changed, and come, after Replace was answered and while the first is still read.
	fresh([](Program& p, const QString& into) {
		p.address.slow(3);
		CHECK(files::write(into + settings, "old one"));
		CHECK(p.files.downloadInto({capture, settings, events}, into) && p.asks(1) && p.answer(Files::Replace));
		CHECK(await([&] { return received(p.files, 0) > 0; }));
		CHECK(files::write(into + settings, "changed after the answer") && files::write(into + events, "came after the answer") && p.idle());
		CHECK(files::read(into + settings) == "changed after the answer" && files::read(into + events) == "came after the answer");
		CHECK(files::read(into + capture) == bytesOf(Who::Pump, capture) && p.session.log()->problems()->errorCount() == 2);
	});
	// Come after Skip.
	fresh([](Program& p, const QString& into) {
		p.address.slow(3);
		CHECK(files::write(into + settings, "old one"));
		CHECK(p.files.downloadInto({capture, settings, events}, into) && p.asks(1) && p.answer(Files::Skip));
		CHECK(files::write(into + events, "came after the answer") && p.idle());
		CHECK(files::read(into + events) == "came after the answer" && files::read(into + settings) == "old one" && files::read(into + capture) == bytesOf(Who::Pump, capture));
	});
	// What came while the question stood there is asked about, and that alone.
	fresh([](Program& p, const QString& into) {
		CHECK(files::write(into + settings, "old one"));
		CHECK(p.files.downloadInto({capture, settings, events}, into) && p.asks(1) && !p.asked[0].value(QStringLiteral("since")).toBool());
		CHECK(files::write(into + events, "came under the question") && p.answer(Files::Replace) && p.asks(2));
		const auto named = p.asked[1].value(QStringLiteral("files")).toList();
		CHECK(p.asked[1].value(QStringLiteral("since")).toBool() && named.size() == 1 && named[0].toMap().value(QStringLiteral("path")) == events && p.files.transfers()->rowCount() == 0);
		CHECK(p.answer(Files::Skip) && p.idle() && files::read(into + events) == "came under the question");
		CHECK(files::read(into + settings) == bytesOf(Who::Pump, settings) && files::read(into + capture) == bytesOf(Who::Pump, capture));
	});
	// Another by the very moment the downloads begin: whoever hears of the first writes over the second.
	fresh([](Program& p, const QString& into) {
		CHECK(files::write(into + settings, "old one") && files::write(into + events, "old too"));
		bool written = false;
		QObject::connect(p.files.transfers(), &Transfers::rowsInserted, &p.files, [&] {
			if (!std::exchange(written, true))
				CHECK(files::write(into + settings, "since the answer"));
		});
		CHECK(p.files.downloadInto({events, settings}, into) && p.asks(1) && p.answer(Files::Replace) && p.idle() && written);
		CHECK(files::read(into + settings) == "since the answer" && files::read(into + events) == bytesOf(Who::Pump, events));
	});
	// A folder in the place of a file is nothing that could be lost: it is not asked about, and it stays.
	fresh([](Program& p, const QString& into) {
		CHECK(QDir().mkpath(into + settings) && p.files.downloadInto({settings, events}, into) && p.idle() && p.asked.isEmpty());
		CHECK(QFileInfo(into + settings).isDir() && files::read(into + events) == bytesOf(Who::Pump, events) && p.session.log()->problems()->errorCount() == 1);
	});
	// One that failed, and by the next try a person has put a file there.
	fresh([](Program& p, const QString& into) {
		CHECK(files::write(into, "not a folder") && p.files.downloadInto({events}, into) && p.idle());
		auto* problems = p.session.log()->problems();
		CHECK(problems->count() == 1 && QFile::remove(into) && files::write(into + events, "written by a person since\n"));
		problems->fix(problems->first().value(QStringLiteral("key")).toString());
		CHECK(p.idle() && files::read(into + events) == "written by a person since\n");
		CHECK(problems->index(0).data(ux::ProblemsModel::TextRole).toString().contains(QStringLiteral("a file came there meanwhile and was kept. Try again replaces it.")));
		// And that is what it does now.
		problems->fix(problems->first().value(QStringLiteral("key")).toString());
		CHECK(p.idle() && files::read(into + events) == bytesOf(Who::Pump, events) && problems->errorCount() == 0);
	});
}

// The page's own dialog, as it stands there: a second question is seen after the answer to the first, whichever it was, and so
// is the same one asked anew.
void nextQuestion()
{
	QFile text(QStringLiteral(TELEMETRY_PAGE));
	CHECK(text.open(QIODevice::ReadOnly | QIODevice::Text));
	const auto all = QString::fromUtf8(text.readAll());
	const auto begins = all.indexOf(QStringLiteral("Connections {\n    target: dev.files\n"));
	CHECK(begins > 0);
	const auto lines = all.mid(begins, all.indexOf(QStringLiteral("```"), begins) - begins);
	for (const auto& [answer, anew] : std::initializer_list<std::pair<const char*, bool>>{{"accept", false}, {"reject", false}, {"accept", true}}) {
		Program p;
		QQmlEngine engine;
		QQmlComponent own(&engine);
		own.setData((QStringLiteral("import QtQuick\nimport QtQuick.Controls\nimport Telemetry\nTelemetryWindow {\nwidth: 600; height: 400; visible: true\n"
		                            "property alias dialog: ask\nproperty QtObject dev\nItem {\n") + lines + QStringLiteral("}\n}\n")).toUtf8(), QUrl(QStringLiteral("Page.qml")));
		std::unique_ptr<QObject> root(own.createWithInitialProperties({{QStringLiteral("dev"), QVariant::fromValue(&p.session)}}));
		CHECK(root);
		auto* dialog = root->property("dialog").value<QObject*>();
		CHECK(p.connects());
		for (const auto& path : {settings, events}) {
			CHECK(p.files.open(path) && p.idle());
			CHECK(files::write(p.copyOf(path), "mine"));
		}
		CHECK(p.files.replaceCopy(settings) && (anew || p.files.replaceCopy(events)));
		CHECK(await([&] { return dialog->property("opened").toBool(); }));
		if (anew)
			CHECK(files::write(p.copyOf(settings), "mine, changed again"));
		const auto first = p.files.question().value(QStringLiteral("number")).toInt();
		CHECK(QMetaObject::invokeMethod(dialog, answer));
		CHECK(await([&] { return p.files.question().value(QStringLiteral("number")).toInt() > first; }));
		CHECK(await([&] { return dialog->property("opened").toBool() && dialog->property("number") == p.files.question().value(QStringLiteral("number")); }, 3000));
		CHECK(p.files.question().value(QStringLiteral("path")) == (anew ? settings : events));
		CHECK(QMetaObject::invokeMethod(dialog, "accept") && p.idle() && await([&] { return !dialog->property("visible").toBool(); }));
		CHECK(files::read(p.copyOf(anew ? settings : events)) == bytesOf(Who::Pump, anew ? settings : events) && p.files.question().isEmpty());
		CHECK(p.files.open(events) && p.idle() && p.files.opened()->contentFor(p.copyOf(events)));
	}
}

// `folder` is another, or none, while a file is on its way and by the time it is tried again: nothing comes into the old one.
void folderMoves()
{
	for (const bool none : {true, false}) {
		const auto to = [&](const Program& p) { return none ? QString() : p.dir.filePath(QStringLiteral("others")); };
		{
			Program p;
			CHECK(p.connects());
			p.address.slow(3);
			CHECK(p.files.open(capture) && await([&] { return received(p.files, 0) > 0; }));
			p.files.setFolder(to(p));
			CHECK(p.idle());
			QTest::qWait(50);
			const auto left = files::listed(p.dir.filePath(QStringLiteral("devices"))).filter(QStringLiteral("capture"));
			if (!left.isEmpty())
				std::printf("  %s\n", qPrintable(left.join(QLatin1Char(' '))));
			CHECK(left.isEmpty());
		}
		for (const bool problem : {false, true}) {
			Program p;
			CHECK(p.connects());
			p.address.slow(3);
			CHECK(p.files.open(capture));
			if (problem)
				p.address.cut();
			else
				p.files.transfers()->cancelAll();
			CHECK(p.idle());
			p.files.setFolder(to(p));
			CHECK(QDir(p.dir.filePath(QStringLiteral("devices"))).removeRecursively());
			if (problem)
				CHECK(await([&] { return !p.session.connected(); }) && p.connects());
			p.address.slow(0);
			if (problem) {
				auto* problems = p.session.log()->problems();
				QString key;
				for (int at = 0; at < problems->rowCount(); ++at)
					if (const auto each = problems->index(at).data(ux::ProblemsModel::KeyRole).toString(); each.startsWith(QStringLiteral("transfer:")))
						key = each;
				if (key.isEmpty()) {
					for (int at = 0; at < problems->rowCount(); ++at)
						std::printf("  %s: %s\n", qPrintable(problems->index(at).data(ux::ProblemsModel::KeyRole).toString()), qPrintable(problems->index(at).data(ux::ProblemsModel::TextRole).toString()));
					std::printf("  state %d %s\n", p.files.transfers()->stateAt(0), qPrintable(p.ended.join(QLatin1Char('|'))));
				}
				CHECK(!key.isEmpty());
				problems->fix(key);
			} else {
				CHECK(p.files.transfers()->retry(0));
			}
			CHECK(p.idle() && !QFileInfo::exists(p.dir.filePath(QStringLiteral("devices"))));
			// The file is opened where copies are kept now, by who opened it.
			if (problem)
				CHECK(none ? p.files.problem().contains(QStringLiteral("this program keeps no files")) : QFileInfo::exists(to(p) + QLatin1Char('/') + folderOf(Who::Pump) + capture));
		}
	}
}

// A tool that keeps the time of what it changes, in place: before the file is opened, under the question, and while it is read.
void sameTime()
{
	const auto change = [](const QString& file, char to) {
		const auto time = QFileInfo(file).lastModified();
		auto bytes = files::read(file);
		bytes[5] = to;
		QFile out(file);
		CHECK(out.open(QIODevice::ReadWrite) && out.write(bytes) == bytes.size() && out.flush() && out.setFileTime(time, QFileDevice::FileModificationTime));
		out.close();
		CHECK(QFileInfo(file).lastModified() == time && files::read(file) == bytes);
		return bytes;
	};
	{
		Program p;
		CHECK(p.connects() && p.files.open(settings) && p.idle());
		// As the list asks for the mark of each file it shows.
		CHECK(Transfers::copyState(p.copyOf(settings), settings).value(QStringLiteral("differs")).toInt() == 0);
		const auto mine = change(p.copyOf(settings), '9');
		CHECK(p.files.open(settings) && p.idle() && files::read(p.copyOf(settings)) == mine && files::read(p.latestOf(settings)) == bytesOf(Who::Pump, settings));
	}
	{
		Program p(Who::Pump, true);
		CHECK(p.connects());
		(void)p.change(settings);
		CHECK(p.files.replaceCopy(settings) && p.asks(1));
		const auto mine = change(p.copyOf(settings), '8');
		CHECK(p.answer(Files::Replace) && p.asks(2) && p.idle() && files::read(p.copyOf(settings)) == mine);
	}
	{
		Program p;
		CHECK(p.connects() && p.files.open(capture) && p.idle());
		p.address.slow(3);
		CHECK(p.files.open(capture) && await([&] { return p.files.transfers()->activeCount() == 1 && received(p.files, p.files.transfers()->rowCount() - 1) > 0; }));
		const auto mine = change(p.copyOf(capture), '7');
		CHECK(p.idle() && files::read(p.copyOf(capture)) == mine);
	}
}

// Edits that were given up for the device's file, which then cannot be had: they are still in the tab. And gone once it is there.
void editsStay()
{
	for (const int how : {0, 1, 2}) {
		Program p(Who::Pump, true);
		CHECK(p.connects() && p.files.open(capture) && p.idle());
		auto* content = p.files.opened()->contentFor(p.copyOf(capture));
		CHECK(content);
		content->setEditing(true);
		CHECK(content->overwrite(2, "EDITED-BY-HAND") && content->modified());
		p.address.slow(3);
		CHECK(p.files.replaceCopy(capture) && p.asks(1) && p.answer(Files::Replace));
		if (how == 0)
			p.address.cut();
		else if (how == 1)
			p.files.transfers()->cancelAll();
		CHECK(p.idle());
		QTest::qWait(30);
		CHECK(content->loaded() && files::read(p.copyOf(capture)) == bytesOf(Who::Pump, capture));
		if (how < 2)
			CHECK(content->modified() && content->bytes().mid(2, 14) == "EDITED-BY-HAND" && content->history()->canUndo());
		else
			CHECK(!content->modified() && content->bytes() == bytesOf(Who::Pump, capture));
	}
	// Typed on after the answer: what nobody gave up stays.
	Program p(Who::Pump, true);
	CHECK(p.connects() && p.files.open(capture) && p.idle());
	auto* content = p.files.opened()->contentFor(p.copyOf(capture));
	content->setEditing(true);
	CHECK(content->overwrite(2, "first"));
	p.address.slow(3);
	CHECK(p.files.replaceCopy(capture) && p.asks(1) && p.answer(Files::Replace) && content->overwrite(40, "second") && p.idle());
	QTest::qWait(30);
	CHECK(content->modified() && content->bytes().mid(40, 6) == "second");
}

// The device gets another name, its folder with it, and a file from before is tried again: there is one folder of it.
void newName()
{
	Program p(Who::Pump, true);
	CHECK(p.connects());
	const auto mine = p.change(settings);
	const auto closes = [&] {
		while (p.files.opened()->count() > 0)
			p.files.opened()->close(0);
	};
	closes();
	p.address.slow(3);
	CHECK(p.files.open(capture));
	p.files.transfers()->cancelAll();
	CHECK(p.idle());
	closes();
	p.address.slow(0);
	auto* connection = p.session.connection();
	CHECK(connection->rename(QStringLiteral("Zeta")) && await([&] { return connection->deviceName() == QStringLiteral("Zeta"); }));
	const auto folder = p.files.deviceFolder();
	CHECK(folder.endsWith(QStringLiteral("/Zeta [L-0001]")) && files::read(folder + settings) == mine);
	CHECK(p.files.transfers()->retry(p.files.transfers()->rowCount() - 1) && p.idle());
	closes();
	CHECK(p.files.deviceFolder() == folder && p.files.list()->copyFolder() == folder);
	p.asked.clear();
	CHECK(p.files.open(settings) && p.idle() && files::read(folder + settings) == mine && files::read(folder + QStringLiteral("/device versions/latest") + settings) == bytesOf(Who::Pump, settings));
}

// The session ends in the middle of what its list tells.
void endsThere()
{
	Address address;
	QTemporaryDir dir;
	auto session = std::make_unique<ux::TelemetrySession>();
	session->setPort(address.port());
	session->files()->setFolder(dir.filePath(QStringLiteral("devices")));
	CHECK(files::connects(*session) && session->files()->open(QStringLiteral("/telemetry/descriptor.bin")) && files::idle(*session->files()));
	session->close();
	CHECK(await([&] { return !session->connected(); }));
	address.turn(Who::Newer);
	bool ended = false;
	QObject::connect(session->files()->list(), &ux::DeviceFilesModel::dataChanged, session->files()->list(), [&](const QModelIndex&, const QModelIndex&, const QList<int>& roles) {
		// The old descriptor is kept, and nothing is said of it yet.
		if (!roles.contains(ux::DeviceFilesModel::CopyDiffersRole) || ended || !QFileInfo::exists(dir.filePath(QStringLiteral("devices/")) + folderOf(Who::Pump) + QStringLiteral("/device versions")))
			return;
		ended = true;
		files::poison(true);
		session.reset();
	});
	session->open();
	CHECK(await([&] { return ended; }) && !session);
	QTest::qWait(50);
}

bool linked(const QString& from, const QString& to)
{
#ifdef Q_OS_WIN
	QProcess make;
	make.start(QStringLiteral("cmd"), {QStringLiteral("/c"), QStringLiteral("mklink"), QStringLiteral("/J"), QDir::toNativeSeparators(from), QDir::toNativeSeparators(to)});
	return make.waitForFinished() && make.exitCode() == 0;
#else
	return QFile::link(to, from);
#endif
}

// By way of a junction, or of a link, a place among the copies is among the copies.
void junction()
{
	Program p(Who::Pump, true);
	CHECK(p.connects());
	(void)p.change(settings);
	const auto mine = files::read(p.copyOf(settings));
	const auto way = p.dir.filePath(QStringLiteral("way")), to = p.dir.filePath(QStringLiteral("devices"));
	CHECK(linked(way, to));
	// What the device had is not known: the record would say it too.
	ux::DeviceBytes::forget(p.copyOf(settings));
	const auto through = way + QLatin1Char('/') + folderOf(Who::Pump) + settings;
	CHECK(p.files.amongCopies(through) && !p.files.download(settings, through) && p.idle() && files::read(p.copyOf(settings)) == mine);
	CHECK(p.files.amongCopies(way + QStringLiteral("/not/there/yet.csv")) && !p.files.amongCopies(p.dir.filePath(QStringLiteral("elsewhere/yet.csv"))));
	// And the other way round: the copies' own folder is a junction, and all is as ever.
	p.files.setFolder(way);
	CHECK(p.files.open(events) && p.idle() && files::read(p.copyOf(events)) == bytesOf(Who::Pump, events));
}

// One folder of the device's is a link to another place, where there is more room: its files open there as any, and what a person
// changed there stays, by whichever way it is reached.
void linkedOut()
{
	Program p(Who::Pump, true);
	const auto copy = p.copyOf(events), room = p.dir.filePath(QStringLiteral("room")), archive = room + QStringLiteral("/logs");
	CHECK(QDir().mkpath(QFileInfo(QFileInfo(copy).path()).path()) && QDir().mkpath(archive) && linked(QFileInfo(copy).path(), archive));
	CHECK(p.connects() && p.files.open(events) && p.idle());
	std::printf("  %s\n", qPrintable(p.ended.join(QStringLiteral(", "))));
	CHECK(files::read(archive + QStringLiteral("/events.csv")) == bytesOf(Who::Pump, events) && p.files.problem().isEmpty() && p.files.factsOf(copy).value(QStringLiteral("here")).toBool());
	CHECK(p.files.open(events) && p.idle() && p.session.log()->problems()->count() == 0);
	CHECK(files::write(copy, "mine"));
	for (const bool known : {true, false}) {
		if (!known)
			ux::DeviceBytes::forget(copy);
		for (const auto& way : {copy, archive + QStringLiteral("/events.csv")})
			CHECK(p.files.amongCopies(way) && !p.files.download(events, way) && p.idle() && files::read(copy) == "mine");
		CHECK(!p.files.downloadInto({events}, room) && p.idle() && files::read(copy) == "mine" && p.asked.isEmpty());
	}
	CHECK(!p.files.amongCopies(room + QStringLiteral("/other.csv")) && p.files.download(events, room + QStringLiteral("/other.csv")) && p.idle());
	// Opened, it is a changed copy as any: the device's file comes beside it.
	CHECK(p.files.open(events) && p.idle() && files::read(copy) == "mine" && files::read(p.latestOf(events)) == bytesOf(Who::Pump, events));
}

// Opened once more before it is there: that is no change of the copy, and nothing went wrong. What a person changes between the
// two is one.
void twice()
{
	for (const int gap : {-1, 0, 30}) {
		Program p(Who::Pump, true);
		CHECK(p.connects());
		p.address.slow(gap < 0 ? 0 : 3);
		CHECK(p.files.open(capture));
		QTest::qWait(std::max(0, gap));
		CHECK(p.files.open(capture) && p.files.open(capture) && p.idle());
		CHECK(p.ended == QStringList(3, capture + QStringLiteral(": ")) && p.session.log()->problems()->count() == 0 && files::read(p.copyOf(capture)) == bytesOf(Who::Pump, capture));
	}
	Program p(Who::Pump, true);
	CHECK(p.connects());
	p.address.slow(3);
	const auto copy = p.copyOf(capture);
	auto* problems = p.session.log()->problems();
	const auto again = [&] {
		problems->fix(problems->first().value(QStringLiteral("key")).toString());
		return p.idle();
	};
	// The first one is there, and before the second is a person writes into it.
	const auto once = QObject::connect(&p.files, &Files::finished, &p.files, [&] { if (p.ended.size() == 1) CHECK(files::write(copy, "mine")); });
	CHECK(p.files.open(capture) && p.files.open(capture) && p.idle());
	QObject::disconnect(once);
	CHECK(files::read(copy) == "mine" && problems->count() == 1);
	// Tried again: beside it.
	p.address.slow(0);
	CHECK(again() && problems->count() == 0 && files::read(copy) == "mine" && files::read(p.latestOf(capture)) == bytesOf(Who::Pump, capture));
	// By the row in Transfers as well: that one was asked for when nothing was there.
	const auto rowOf = [&](const QString& file) {
		for (int row = p.files.transfers()->rowCount() - 1; row >= 0; --row)
			if (p.files.transfers()->localFileAt(row) == file && p.files.transfers()->stateAt(row) == int(Transfers::State::Failed))
				return row;
		return -1;
	};
	CHECK(rowOf(copy) >= 0 && p.files.transfers()->retry(rowOf(copy)) && p.idle() && files::read(copy) == "mine");
	p.files.transfers()->clearFinished();
	// Changed meanwhile, and put back as the device had it: nothing is in the way of the next try, by the row or by the problem.
	CHECK(p.files.open(settings) && p.idle());
	p.address.slow(3);
	CHECK(p.files.open(events) && p.files.open(settings) && files::write(p.copyOf(settings), "mine for a moment") && p.idle() && problems->count() == 1);
	CHECK(files::write(p.copyOf(settings), bytesOf(Who::Pump, settings)) && p.files.transfers()->retry(rowOf(p.copyOf(settings))) && p.idle());
	CHECK(problems->count() == 0 && files::read(p.copyOf(settings)) == bytesOf(Who::Pump, settings) && rowOf(p.copyOf(settings)) < 0);
}

// Somebody writes into the file the moment it is there, before it is known here that it is: that is his change and not the
// device's bytes, for the marks in the list and for the reading that waits behind this one.
void justThen()
{
	int asDevices = 0, lost = 0;
	for (int round = 0; round < 60; ++round) {
		Program p(Who::Pump, true);
		CHECK(p.connects());
		const auto copy = p.copyOf(settings);
		std::atomic<bool> wrote = false;
		std::unique_ptr<QThread> person(QThread::create([&] {
			while (!QFileInfo::exists(copy))
				;
			// At once, or a little later: when the second one is there and was looked at.
			QThread::usleep(static_cast<unsigned long>(round) * 500);
			for (int again = 0; again < 1000 && !wrote; ++again)
				if (QFile file(copy); file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write("mine") == 4)
					wrote = true;
		}));
		person->start(QThread::HighestPriority);
		CHECK(p.files.open(settings) && (round % 2 == 0 || p.files.open(settings)) && p.idle() && person->wait() && wrote);
		// It may have come after the second one as well: then it is there, and known as changed.
		ux::DeviceBytes::changed();
		const auto state = Transfers::copyState(copy, settings);
		asDevices += state.value(QStringLiteral("known")).toBool() && state.value(QStringLiteral("differs")).toLongLong() == 0;
		CHECK(p.files.open(settings) && p.idle());
		lost += files::read(copy) != "mine";
	}
	std::printf("  60 rounds: taken for the device's own %d, lost %d\n", asDevices, lost);
	CHECK(asDevices == 0 && lost == 0);
	// He has it open while it is read once more, and the device has the same: his change goes into the file that is there.
	{
		Program p(Who::Pump, true);
		CHECK(p.connects() && p.files.open(settings) && p.idle());
		QFile his(p.copyOf(settings));
		CHECK(his.open(QIODevice::ReadWrite) && p.files.open(settings) && p.idle() && p.session.log()->problems()->count() == 0);
		CHECK(his.write("mine") == 4);
		his.close();
		CHECK(files::read(p.copyOf(settings)).startsWith("mine"));
	}
	// The device has another one, and he writes in the last moment, when his copy was looked at already: it stays, and that is said.
	{
		Program p(Who::Pump, true);
		CHECK(p.connects() && p.files.open(settings) && p.idle());
		const auto copy = p.copyOf(settings);
		const auto before = QDir(QFileInfo(copy).absolutePath()).entryList(QDir::Files);
		p.address.change(Who::Pump, settings, 'X');
		int looked = 0;
		p.files.transfers()->setBeforeReplace([&](const QString&, const QString& file) {
			++looked;
			CHECK(files::write(file, "mine"));
			return QString{};
		});
		CHECK(p.files.open(settings) && p.idle() && looked == 1 && files::read(copy) == "mine");
		CHECK(p.session.log()->problems()->count() == 1 && QDir(QFileInfo(copy).absolutePath()).entryList(QDir::Files) == before);
	}
}

// A file of the one could not be read, and its copy was changed since. Another one of its kind is there when it is tried again: that one's file is not opened for it.
void triedThere()
{
	Program p(Who::Pump, true);
	CHECK(p.connects() && p.files.open(settings) && p.idle());
	const auto copy = p.copyOf(settings);
	p.address.slow(200);
	CHECK(p.files.open(settings));
	p.address.cut();
	CHECK(p.idle() && await([&] { return !p.session.connected(); }));
	p.address.slow(0);
	QStringList ours;
	for (const auto& key : p.session.log()->problems()->keys())
		if (key.startsWith(QStringLiteral("transfer:")))
			ours << key;
	CHECK(ours.size() == 1 && files::write(copy, "mine"));
	p.address.turn(Who::Other);
	CHECK(p.connects());
	const auto tabs = p.files.opened()->rowCount();
	p.session.log()->problems()->fix(ours.value(0));
	CHECK(p.idle());
	QTest::qWait(20);
	CHECK(p.files.opened()->rowCount() == tabs && p.session.log()->problems()->has(ours.value(0)) && files::read(copy) == "mine");
	// The first one again: it is for that one.
	p.address.turn(Who::Pump);
	CHECK(p.closes() && p.connects());
	p.session.log()->problems()->fix(ours.value(0));
	CHECK(p.idle() && files::read(copy) == "mine" && files::read(p.latestOf(settings)) == bytesOf(Who::Pump, settings) && !p.session.log()->problems()->has(ours.value(0)));
}

// A change that a person wrote to the device, and that the device has forgotten at its restart: here is the only one left, and
// it is kept before the device's file takes its place.
void deviceForgets()
{
	Program p(Who::Pump, true);
	p.session.setAllowChanges(true);
	QStringList kept;
	QObject::connect(&p.files, &Files::versionKept, &p.files, [&](const QString& path, const QString& file) { kept << path << file; });
	CHECK(p.connects() && await([&] { return p.files.list()->fileCount() > 0 && !p.files.list()->loading(); }));
	const auto mine = p.change(settings);
	const auto copy = p.copyOf(settings);
	const auto writes = [&] {
		const auto file = p.files.list()->fileAt(p.files.list()->indexOfPath(settings));
		const int row = p.files.transfers()->upload(settings, file.value(QStringLiteral("fileIndex")).toInt(), copy, p.files.deviceFolder(), false, p.files.opened());
		CHECK(row >= 0 && p.idle());
		return Transfers::copyState(copy, settings).value(QStringLiteral("written")).toBool();
	};
	CHECK(writes() && files::read(copy) == mine);
	const auto versions = [&] {
		QStringList out;
		for (QDirIterator each(QFileInfo(QFileInfo(copy).path()).path() + QStringLiteral("/your versions"), QDir::Files, QDirIterator::Subdirectories); each.hasNext();)
			out << each.next();
		return out;
	};
	// The device has it still: nothing is another, and nothing is kept.
	CHECK(p.files.open(settings) && p.idle() && files::read(copy) == mine && versions().isEmpty() && kept.isEmpty());
	// Written once more, and then forgotten.
	auto again = mine;
	again[7] = 'Z';
	CHECK(files::write(copy, again) && writes() && files::read(copy) == again);
	// Read in between, more than once: the device has it, and it is still what a person wrote there, and when.
	const auto at = Transfers::copyState(copy, settings).value(QStringLiteral("readAt"));
	QTest::qWait(20);
	CHECK(p.files.open(settings) && p.idle() && p.files.open(settings) && p.idle() && files::read(copy) == again && kept.isEmpty());
	CHECK(Transfers::copyState(copy, settings).value(QStringLiteral("written")).toBool() && Transfers::copyState(copy, settings).value(QStringLiteral("readAt")) == at);
	p.address.change(Who::Pump, settings, '!');
	CHECK(p.files.open(settings) && p.idle() && files::read(copy).startsWith('!'));
	CHECK(versions().size() == 1 && files::read(versions().value(0)) == again && kept == QStringList({settings, versions().value(0)}));
	std::printf("  %s\n", qPrintable(lines(p.session.log()).value(0)));
	CHECK(says(p.session.log(), QStringLiteral("Files  settings.csv: the device has another one than was written to it. That one is kept as ") + QDir::toNativeSeparators(versions().value(0))));
	CHECK(p.asked.isEmpty() && p.session.log()->problems()->count() == 0);
	// What was read is the device's: it goes as ever, and the kept one stays the only one.
	CHECK(p.files.open(settings) && p.idle() && versions().size() == 1);
}

// What a colleague has written to the device since the copy was read is there still after a write that was not told to go over it,
// though his file was opened beside the copy in between; and a copy of one device is written to no other one.
void notWritten()
{
	Program p(Who::Pump, true);
	p.session.setAllowChanges(true);
	const auto listed = [&] { return await([&] { return p.files.list()->fileCount() > 0 && !p.files.list()->loading(); }); };
	const auto writes = [&](bool overwrite) {
		const auto file = p.files.list()->fileAt(p.files.list()->indexOfPath(settings));
		return p.files.transfers()->upload(settings, file.value(QStringLiteral("fileIndex")).toInt(), p.copyOf(settings), p.files.deviceFolder(), overwrite, p.files.opened());
	};
	const auto onDevice = [&] { return p.files.open(settings) && p.idle() ? files::read(p.latestOf(settings)) : QByteArray(); };
	CHECK(p.connects() && listed());
	const auto mine = p.change(settings);
	p.address.change(Who::Pump, settings, '!');
	const auto theirs = onDevice();
	CHECK(theirs.startsWith('!') && theirs != mine && files::read(p.copyOf(settings)) == mine);
	const int refused = writes(false);
	CHECK(refused >= 0 && p.idle());
	const auto why = p.files.transfers()->data(p.files.transfers()->index(refused), Transfers::ResultRole).toString();
	std::printf("  %s\n", qPrintable(why));
	CHECK(why.startsWith(QStringLiteral("Not written: the device's file changed after it was read at ")));
	CHECK(onDevice() == theirs && files::read(p.copyOf(settings)) == mine);
	// Another pump, with the same files: neither as it is nor told to go over what is there.
	p.address.turn(Who::Other);
	CHECK(p.closes() && p.connects() && listed() && p.files.deviceFolder().endsWith(files::folderOf(Who::Other)));
	CHECK(writes(false) == -1 && writes(true) == -1 && p.idle());
	CHECK(p.files.open(settings) && p.idle() && files::read(p.dir.filePath(QStringLiteral("devices/") + files::folderOf(Who::Other) + settings)) == bytesOf(Who::Other, settings));
	// The first one again, and told to: then it is written.
	p.address.turn(Who::Pump);
	CHECK(p.closes() && p.connects() && listed() && writes(true) >= 0 && p.idle() && Transfers::copyState(p.copyOf(settings), settings).value(QStringLiteral("written")).toBool());
}

// Two boards that do not say which one they are, one after the other at the same address: one folder, and no word that takes the
// one for the other. What was read there is not said to be this one's, and a write that is stopped says both that it may be.
void unsaid()
{
	Program p(Who::Nameless, true);
	p.session.setAllowChanges(true);
	const auto listed = [&] { return await([&] { return p.files.list()->fileCount() > 0 && !p.files.list()->loading(); }); };
	CHECK(p.connects() && listed() && p.files.open(settings) && p.idle());
	const auto place = QStringLiteral("127.0.0.1:%1").arg(p.address.port());
	const auto copy = p.files.deviceFolder() + settings, latest = p.files.deviceFolder() + QStringLiteral("/device versions/latest") + settings;
	const auto unsure = [&](const QString& file) { return p.files.factsOf(file).value(QStringLiteral("unsure")).toString(); };
	std::printf("  %s\n", qPrintable(unsure(copy)));
	CHECK(unsure(copy).startsWith(QStringLiteral("This device does not say which one it is: your copy was read at ")) && unsure(copy).endsWith(QStringLiteral(" from what was on %1 then.").arg(place)));
	auto mine = files::read(copy);
	mine[5] = '9';
	CHECK(files::write(copy, mine));
	const auto writes = [&](bool overwrite) {
		const auto file = p.files.list()->fileAt(p.files.list()->indexOfPath(settings));
		const int row = p.files.transfers()->upload(settings, file.value(QStringLiteral("fileIndex")).toInt(), copy, p.files.deviceFolder(), overwrite, p.files.opened());
		CHECK(row >= 0 && p.idle());
		return p.files.transfers()->data(p.files.transfers()->index(row), Transfers::ResultRole).toString();
	};
	p.address.turn(Who::OtherNameless);
	CHECK(p.closes() && p.connects() && listed() && p.files.open(settings) && p.idle());
	CHECK(files::read(copy) == mine && files::read(latest) == bytesOf(Who::OtherNameless, settings) && unsure(latest) == unsure(copy) && !unsure(copy).isEmpty());
	const auto why = writes(false);
	std::printf("  %s\n", qPrintable(why));
	CHECK(why.startsWith(QStringLiteral("Not written: the device's file is not the one that was read at ")) && why.endsWith(QStringLiteral(": changed there, or another device")));
	CHECK(p.files.open(settings) && p.idle() && files::read(latest) == bytesOf(Who::OtherNameless, settings));
	// Written after all, by who was told: it is the copy that was written there. And with nothing recorded nobody knows.
	CHECK(writes(true).startsWith(QStringLiteral("Written")) && unsure(copy).contains(QStringLiteral(": your copy was written at ")) && unsure(copy).endsWith(QStringLiteral(" to what was on %1 then.").arg(place)));
	ux::DeviceBytes::forget(copy);
	CHECK(unsure(copy) == QStringLiteral("This device does not say which one it is, and what your copy was read from is not known."));
	// Nobody is connected: nothing is said of a device. And one that says which one it is has a folder of its own, and no doubt.
	CHECK(p.closes() && unsure(copy).isEmpty());
	p.address.turn(Who::Pump);
	CHECK(p.connects() && listed() && p.files.open(settings) && p.idle() && unsure(copy).isEmpty() && unsure(p.copyOf(settings)).isEmpty());
	CHECK(p.files.factsOf(p.copyOf(settings)).value(QStringLiteral("here")).toBool());
}

// Where nobody can keep what the device had, a file opened twice is no failure either; what a person writes in between is his.
void nothingRecorded()
{
	for (const bool person : {false, true}) {
		Program p(Who::Pump, true);
		CHECK(p.connects());
		const auto copy = p.copyOf(capture), device = QFileInfo(QFileInfo(copy).path()).path();
		CHECK(files::write(device + QStringLiteral("/.device-bytes"), "a file where the folder would be"));
		p.address.slow(3);
		const auto once = QObject::connect(&p.files, &Files::finished, &p.files, [&] { if (person && p.ended.size() == 1) CHECK(files::write(copy, "mine")); });
		CHECK(p.files.open(capture) && p.files.open(capture) && p.idle());
		QObject::disconnect(once);
		std::printf("  %s\n", qPrintable(p.ended.join(QStringLiteral(", "))));
		CHECK(p.session.log()->problems()->count() == int(person) && files::read(copy) == (person ? QByteArray("mine") : bytesOf(Who::Pump, capture)));
	}
}

#ifdef Q_OS_WIN
// A shortcut of Windows among the copies is a file, and no way to anywhere.
void shortcut()
{
	Program p(Who::Pump, true);
	CHECK(p.connects() && p.files.open(settings) && p.idle());
	const auto bench = p.dir.filePath(QStringLiteral("bench"));
	CHECK(QDir().mkpath(bench) && QFile::link(bench, QFileInfo(p.copyOf(settings)).path() + QStringLiteral("/my bench.lnk")));
	CHECK(!p.files.amongCopies(bench + QStringLiteral("/today.csv")) && p.files.download(events, bench + QStringLiteral("/today.csv")) && p.idle());
	CHECK(files::read(bench + QStringLiteral("/today.csv")) == bytesOf(Who::Pump, events));
}
#endif

// Whoever asked is gone, by C++ and by QML: it is said, and what waited behind the question is not left there.
void leftAlone()
{
	for (const bool qml : {false, true}) {
		Program p;
		CHECK(p.connects());
		(void)p.change(settings);
		(void)p.change(capture);
		QQmlEngine engine;
		QQmlComponent own(&engine);
		own.setData("import QtQml\nimport Telemetry\nQtObject { property QtObject dev; property Connections heard: Connections { target: dev.files; function onAsked() {} } }", {});
		auto asker = qml ? std::unique_ptr<QObject>(own.createWithInitialProperties({{QStringLiteral("dev"), QVariant::fromValue(&p.session)}})) : std::make_unique<QObject>();
		CHECK(asker);
		if (!qml)
			QObject::connect(&p.files, &Files::asked, asker.get(), [] {});
		p.ended.clear();
		CHECK(p.files.replaceCopy(settings) && p.files.replaceCopy(capture) && !p.files.question().isEmpty());
		asker.reset();
		CHECK(await([&] { return p.files.question().isEmpty(); }, 2000));
		std::printf("  %s\n", qPrintable(p.files.problem()));
		CHECK(p.files.problem().contains(QStringLiteral("nobody is there any more to answer")) && p.ended.size() == 2);
		CHECK(p.files.open(events) && p.idle() && p.files.problem().isEmpty());
	}
}

// A version that somebody changed makes room for the device's file: the log says where it is.
void versionSaid()
{
	Program p;
	CHECK(p.connects());
	(void)p.change(settings);
	CHECK(p.files.open(settings) && p.idle() && files::write(p.latestOf(settings), "mine in the version"));
	CHECK(p.files.open(settings) && p.idle() && files::read(p.latestOf(settings)) == bytesOf(Who::Pump, settings));
	(void)await([&] { return lines(p.session.log()).value(0).startsWith(QStringLiteral("Files  ")); }, 2000);
	const auto line = lines(p.session.log()).value(0);
	std::printf("  %s\n", qPrintable(line));
	CHECK(line.startsWith(QStringLiteral("Files  settings.csv: what was read of the device before is kept as ")));
	const auto kept = line.section(QStringLiteral("is kept as "), 1);
	CHECK(files::read(kept) == "mine in the version");
	// The same bytes once more: nothing is kept, and nothing said.
	const auto count = lines(p.session.log()).size();
	CHECK(p.files.open(settings) && p.idle());
	QTest::qWait(100);
	CHECK(lines(p.session.log()).size() == count);
}
} // namespace

const std::vector<std::pair<const char*, void (*)()>>& files::edgeScenarios()
{
	static const std::vector<std::pair<const char*, void (*)()>> all{
	    {"answer-holds", answerHolds}, {"next-question", nextQuestion}, {"folder-moves", folderMoves}, {"same-time", sameTime}, {"edits-stay", editsStay},
	    {"new-name", newName}, {"ends-there", endsThere}, {"junction", junction}, {"linked-out", linkedOut}, {"twice", twice}, {"just-then", justThen}, {"tried-there", triedThere}, {"device-forgets", deviceForgets}, {"not-written", notWritten}, {"unsaid", unsaid}, {"nothing-recorded", nothingRecorded},
#ifdef Q_OS_WIN
	    {"shortcut", shortcut},
#endif
	    {"left-alone", leftAlone}, {"version-said", versionSaid}};
	return all;
}
