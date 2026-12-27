// The files of a TelemetrySession: that they ask nothing of a device while nobody uses them, what is kept and where, the
// questions and their answers, the device's file beside a changed copy, downloads, and what the log says of it. Each
// scenario by its name in a process of its own. MIT.
#include "Checks.hpp"
#include <Telemetry/Program.hpp>
#include <Telemetry/UX/DeviceBytes.hpp>
#include <Telemetry/UX/DynamicConfiguratorProvider.hpp>
#include <Telemetry/UX/EventLog.hpp>
#include <Telemetry/UX/QtConnectionBinding.hpp>
#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QMetaMethod>
#include <QtCore/QStandardPaths>
#include <QtCore/QTemporaryDir>
#include <QtCore/QUrl>
#include <QtGui/QGuiApplication>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlEngine>
#include <QtQuickControls2/QQuickStyle>

namespace ux = telemetry::ux;
using files::Address;
using files::await;
using files::Who;
using Files = ux::TelemetryFiles;
using Transfers = ux::DeviceFileTransfers;
using IdentityState = telemetry::integration::qt::ConnectionSession::IdentityState;

namespace {
const QString descriptor = QStringLiteral("/telemetry/descriptor.bin");

QString ownFolder()
{
	return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
}

QString native(const QString& path)
{
	return QDir::toNativeSeparators(path);
}

// Every line of a log, the newest first: "Files  readme.txt was not opened: ...".
QStringList lines(ux::TelemetryLog* log)
{
	QStringList out;
	for (int row = 0; row < log->lines()->count(); ++row) {
		const auto at = log->lines()->index(row);
		out << at.data(ux::LogModel::SourceRole).toString() + QStringLiteral("  ") + at.data(ux::LogModel::LineRole).toString();
	}
	return out;
}

bool says(ux::TelemetryLog* log, const QString& line)
{
	const bool there = await([&] { return lines(log).contains(line); }, 2000);
	if (!there)
		std::printf("  not said: %s\n  but: %s\n", qPrintable(line), qPrintable(lines(log).join(QStringLiteral("\n       "))));
	return there;
}

// A program over a pump, with a folder of its own, and what it was told.
struct Program {
	explicit Program(Who who = Who::Pump, bool asks = false) : address(who)
	{
		session.setPort(address.port());
		files.setFolder(dir.filePath(QStringLiteral("devices")));
		if (asks)
			ask();
		QObject::connect(&files, &Files::finished, &files, [this](const QString& path, const QString& problem) { ended << path + QStringLiteral(": ") + problem; });
		QObject::connect(&files, &Files::opening, &files, [this](const QString& path, const QString& file, const QString& view, bool beside) {
			opened << path + QLatin1Char(' ') + QDir(dir.path()).relativeFilePath(file) + QLatin1Char(' ') + view + (beside ? QStringLiteral(" beside") : QString());
		});
	}
	void ask()
	{
		QObject::connect(&files, &Files::asked, &files, [this](const QVariantMap& question) { asked << question; });
	}
	bool connects() { return files::connects(session); }
	bool closes()
	{
		session.close();
		return await([this] { return !session.connected(); });
	}
	bool idle() { return files::idle(files); }
	QString copyOf(const QString& path) const { return dir.filePath(QStringLiteral("devices/") + files::folderOf(Who::Pump) + path); }
	QString bench(const QString& path) const { return dir.filePath(QStringLiteral("bench") + path); }
	bool answer(Files::Answer how) { return files.answer(files.question().value(QStringLiteral("number")).toInt(), how); }
	// Read, and changed by another program.
	QByteArray change(const QString& path, char to = '9')
	{
		CHECK(files.open(path) && idle());
		auto bytes = files::read(copyOf(path));
		CHECK(bytes == files::bytesOf(Who::Pump, path));
		bytes[5] = to;
		CHECK(files::write(copyOf(path), bytes));
		return bytes;
	}

	QTemporaryDir dir;
	Address address;
	ux::TelemetrySession session;
	Files& files = *session.files();
	QStringList ended, opened;
	QList<QVariantMap> asked;
};

// Nobody uses them: not one byte more than the same connection made by hand from the parts of a session, and no folder.
void asleep()
{
	Address address;
	const auto quiet = [&] {
		const auto before = address.received();
		QTest::qWait(1500);
		return address.received() == before;
	};
	qint64 byHand = 0;
	{
		telemetry::integration::qt::ConnectionSession connection;
		ux::QtConnectionBinding binding(&connection);
		(void)binding.createProvider();
		CHECK(connection.connectTcpReference(QStringLiteral("127.0.0.1"), address.port()));
		CHECK(await([&] { return connection.ready() && connection.identityState() == IdentityState::Known && !connection.busy(); }) && quiet());
		byHand = address.received();
	}
	QDir(ownFolder()).removeRecursively();
	ux::TelemetrySession session;
	session.setPort(address.port());
	CHECK(files::connects(session) && quiet());
	const auto here = address.received() - byHand;
	std::printf("  %lld bytes by hand, %lld with files nobody uses\n", byHand, here);
	CHECK(here == byHand);
	// What a program may look at without using them.
	auto* files = session.files();
	CHECK(files && files->available() && files->problem().isEmpty() && files->question().isEmpty() && !files->askFirst());
	CHECK(files->folder() == QDir(ownFolder()).filePath(QStringLiteral("devices")) && !files->deviceLabel().isEmpty());
	CHECK(!files->amongCopies(QDir::tempPath() + QStringLiteral("/nowhere.txt")));
	(void)files->transfers();
	CHECK(quiet() && address.received() - byHand == here && !QFileInfo::exists(ownFolder()));
	// And the check sees a list that is read, and only then.
	(void)files->list();
	CHECK(await([&] { return files->list()->fileCount() > 0 && !files->list()->loading(); }));
	std::printf("  %lld more for the list\n", address.received() - byHand - here);
	CHECK(address.received() - byHand > here && !QFileInfo::exists(ownFolder()));
}

// folder: "" writes nothing anywhere, whatever is called, but for a download, where it is told to.
void nothingKept()
{
	QDir(ownFolder()).removeRecursively();
	Program program(Who::Pump, true);
	auto& files = program.files;
	files.setFolder({});
	CHECK(program.connects());
	QTemporaryDir here;
	const auto before = QDir::currentPath();
	CHECK(QDir::setCurrent(here.path()));
	for (const auto& path : {files::settings, files::events, descriptor}) {
		CHECK(!files.open(path) && files.problem() == path.section(QLatin1Char('/'), -1) + QStringLiteral(" was not opened: this program keeps no files on this computer."));
		CHECK(!files.openBeside(path) && !files.replaceCopy(path));
		CHECK(!files.download(path, {}) && !files.download(path, QStringLiteral("today.csv")) && !files.download(path, QStringLiteral("./today.csv")));
	}
	CHECK(!files.downloadInto({files::settings, files::events}, {}) && !files.downloadInto({files::settings}, QStringLiteral("bench")));
	CHECK(files.deviceFolder().isEmpty() && !files.answer(1, Files::Replace) && !files.amongCopies(program.bench(files::settings)));
	(void)files.list();
	(void)files.opened();
	const auto listed = [&] { return await([&] { return files.list()->fileCount() > 0 && !files.list()->loading(); }); };
	CHECK(listed() && program.closes() && program.connects() && listed() && files.list()->copyFolder().isEmpty());
	QTest::qWait(300);
	CHECK(files::listed(program.dir.path()).isEmpty() && files::listed(here.path()).isEmpty() && !QFileInfo::exists(ownFolder()));
	CHECK(files.opened()->count() == 0 && program.opened.isEmpty() && program.asked.isEmpty());
	// Where it is told to, and nothing beside it.
	CHECK(files.download(files::events, program.bench(QStringLiteral("/today.csv"))) && program.idle());
	CHECK(files::read(program.bench(QStringLiteral("/today.csv"))) == files::bytesOf(Who::Pump, files::events));
	CHECK(files::listed(program.dir.path()).size() == 2 && files::listed(here.path()).isEmpty() && !QFileInfo::exists(ownFolder()));
	CHECK(QDir::setCurrent(before));
}

// Where the copies go, and whose they are.
void place()
{
	Program program;
	auto& files = program.files;
	const auto in = [&](const char* name) { return program.dir.filePath(QLatin1String(name)); };
	int moved = 0;
	QObject::connect(&files, &Files::folderChanged, &files, [&] { ++moved; });
	files.setFolder(in("devices"));
	CHECK(moved == 0);
	files.setFolder(QUrl::fromLocalFile(in("a folder")).toString());
	CHECK(moved == 1 && files.folder() == in("a folder"));
	files.setFolder(QStringLiteral("mine"));
	CHECK(files.folder() == QDir(ownFolder()).filePath(QStringLiteral("mine")));
	files.setFolder(QStringLiteral("  "));
	CHECK(files.folder().isEmpty() && moved == 3);
	files.setFolder(native(in("devices")));
	CHECK(files.folder() == in("devices") && files.deviceFolder().isEmpty());
	// The device has not said who it is in the turn it is connected: nothing is made under the name of its address.
	bool early = false, begun = false;
	QObject::connect(&program.session, &ux::TelemetrySession::stateChanged, &files, [&] {
		if (!program.session.connected() || std::exchange(early, true))
			return;
		CHECK(program.session.connection()->identityState() == IdentityState::Reading && files.deviceFolder().isEmpty());
		begun = files.open(files::settings, QStringLiteral("text"));
	});
	CHECK(program.connects() && early && begun && program.idle());
	CHECK(program.opened == QStringList{files::settings + QStringLiteral(" devices/Pump [L-0001]/cfg/settings.csv text")});
	CHECK(program.ended == QStringList{files::settings + QStringLiteral(": ")});
	CHECK(QDir(files.folder()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot) == QStringList{files::folderOf(Who::Pump)});
	CHECK(files.deviceFolder() == files.folder() + QLatin1Char('/') + files::folderOf(Who::Pump) && files.list()->copyFolder() == files.deviceFolder());
	auto* content = files.opened()->contentFor(program.copyOf(files::settings));
	CHECK(content && content->loaded() && content->hasReference() && content->referenceDiffers() == 0 && content->readOnlyReason().isEmpty());
	// The connection's own files are nobody's to edit.
	CHECK(files.open(QStringLiteral("/telemetry/identity.bin")) && program.idle());
	content = files.opened()->contentFor(program.copyOf(QStringLiteral("/telemetry/identity.bin")));
	CHECK(content && content->readOnlyReason() == QStringLiteral("Read-only: identity.bin holds the device's name."));
	// One that does not say who it is, by where it is; or by what the program says.
	CHECK(program.closes());
	program.address.turn(Who::Nameless);
	CHECK(program.connects() && files.open(files::settings) && program.idle());
	CHECK(files.deviceFolder().endsWith(QStringLiteral("/127.0.0.1_%1").arg(program.address.port())));
	files.setDeviceLabel(QStringLiteral("Bench 3"));
	CHECK(files.deviceFolder().endsWith(QStringLiteral("/Bench 3")));
}

// open() asks nothing: the device's file opens beside a changed copy, and a version that was another one is kept under
// the time it was read.
void versions()
{
	Program program;
	auto& files = program.files;
	CHECK(program.connects());
	const auto mine = program.change(files::settings);
	const auto latest = program.copyOf(QStringLiteral("/device versions/latest") + files::settings);
	const auto kept = [&] { return files::listed(program.copyOf(QStringLiteral("/device versions"))).filter(QStringLiteral("settings.csv")).size(); };
	program.opened.clear();
	CHECK(files.open(files::settings, QStringLiteral("text")) && program.idle());
	CHECK(program.opened == QStringList{files::settings + QStringLiteral(" devices/Pump [L-0001]/device versions/latest/cfg/settings.csv text beside")});
	CHECK(files::read(program.copyOf(files::settings)) == mine && files::read(latest) == files::bytesOf(Who::Pump, files::settings));
	CHECK(kept() == 1 && files.opened()->count() == 2);
	// Three readings, one change on the device: two are kept, and no empty folder of the one that was the same.
	CHECK(files.open(files::settings) && program.idle() && kept() == 1);
	program.address.change(Who::Pump, files::settings, 'Z');
	CHECK(files.open(files::settings) && program.idle() && kept() == 2 && files::read(latest).startsWith('Z') && files.opened()->count() == 2);
	CHECK(files.open(files::settings) && program.idle() && kept() == 2 && files::read(program.copyOf(files::settings)) == mine);
	CHECK(QDir(program.copyOf(QStringLiteral("/device versions"))).entryList(QDir::Dirs | QDir::NoDotAndDotDot).size() == 2);
	// Interrupted, the version that was there is there still.
	CHECK(files.open(files::settings));
	files.transfers()->cancelAll();
	CHECK(program.idle() && kept() == 2 && files::read(latest).startsWith('Z'));
	// Edited in its tab and not saved: that is of the version there, and the device's opens apart from it.
	CHECK(files.open(files::settings) && program.idle());
	auto* content = files.opened()->contentFor(latest);
	CHECK(content && content->loaded());
	content->setEditing(true);
	CHECK(content->overwrite(2, QByteArray("e")) && files.open(files::settings) && program.idle());
	CHECK(content->modified() && files.opened()->count() == 3 && kept() == 3);
	// The same however the copy stands, where that is asked for.
	CHECK(files.open(files::events) && files.openBeside(files::events) && program.idle() && files.opened()->count() == 5);
	// A copy that was changed while the device's file was on its way stays.
	CHECK(files.open(files::events) && files::write(program.copyOf(files::events), "mine\n") && program.idle());
	CHECK(files::read(program.copyOf(files::events)) == "mine\n");
	CHECK(program.ended.last() == files::events + QStringLiteral(": The copy here was changed meanwhile and was kept."));
}

// What would be lost is asked about, one after the other, and an answer holds for what it was asked about.
void questions()
{
	Program program;
	auto& files = program.files;
	CHECK(program.connects());
	const auto settings = program.change(files::settings), events = program.change(files::events);
	const auto kept = [&] { return int(files::read(program.copyOf(files::settings)) == settings) + int(files::read(program.copyOf(files::events)) == events); };
	const auto fact = [&](const char* name) { return files.question().value(QLatin1String(name)); };
	// Nobody asks.
	CHECK(!files.replaceCopy(files::settings) && files.question().isEmpty());
	CHECK(files.problem() == QStringLiteral("settings.csv was not opened: its copy on this computer was changed, and nothing in this program asks what becomes of it."));
	program.ask();
	program.ended.clear();
	CHECK(files.replaceCopy(files::settings) && files.problem().isEmpty() && program.asked.size() == 1 && program.asked.first() == files.question());
	CHECK(fact("what") == QStringLiteral("copy") && fact("name") == QStringLiteral("settings.csv") && fact("path") == files::settings);
	CHECK(fact("file") == program.copyOf(files::settings) && fact("changed").toInt() == 1 && !fact("beside").toBool() && !fact("edited").toBool());
	const auto number = fact("number").toInt();
	// Another waits behind it, and what needs no answer goes past both.
	CHECK(files.replaceCopy(files::events) && program.asked.size() == 1);
	const int tabs = files.opened()->count();
	CHECK(files.openBeside(files::events) && files.opened()->count() == tabs + 1);
	// An answer to another question; and one that is none of this one's is Cancel.
	CHECK(!files.answer(number + 1, Files::Replace) && fact("number").toInt() == number);
	CHECK(program.answer(Files::Beside) && !files.answer(number, Files::Replace) && program.idle() && kept() == 2);
	CHECK(program.asked.size() == 2 && program.ended.contains(files::settings + QStringLiteral(": Cancelled")));
	// Changed again while the question stood there: asked anew, with what it is now.
	CHECK(files::write(program.copyOf(files::events), "written since\n"));
	CHECK(program.answer(Files::Replace) && program.asked.size() == 3 && program.idle() && files::read(program.copyOf(files::events)) == "written since\n");
	CHECK(program.answer(Files::Replace) && files.question().isEmpty() && program.idle());
	CHECK(files::read(program.copyOf(files::events)) == files::bytesOf(Who::Pump, files::events));
	// Edits not saved are counted in, and go with the copy.
	auto* content = files.opened()->contentFor(program.copyOf(files::settings));
	content->reload();
	content->setEditing(true);
	CHECK(content->overwrite(7, QByteArray("!!")) && files.replaceCopy(files::settings) && fact("edited").toBool() && fact("changed").toInt() == 3);
	CHECK(program.answer(Files::Replace) && program.idle() && !content->modified());
	CHECK(files::read(program.copyOf(files::settings)) == files::bytesOf(Who::Pump, files::settings));
	// Nothing changed, nothing asked.
	const auto before = program.asked.size();
	CHECK(files.replaceCopy(files::settings) && files.question().isEmpty() && program.idle() && program.asked.size() == before);
}

// A program that wants to be asked before the device's file opens: several at once, in their order; and the connection goes.
void askFirst()
{
	Program program(Who::Pump, true);
	auto& files = program.files;
	files.setAskFirst(true);
	CHECK(program.connects());
	const auto settings = program.change(files::settings), capture = program.change(files::capture);
	program.opened.clear();
	CHECK(files.open(files::settings) && files.open(files::events, QStringLiteral("table")) && files.open(files::capture));
	CHECK(program.asked.size() == 1 && files.question().value(QStringLiteral("beside")).toBool() && program.opened.isEmpty());
	CHECK(program.answer(Files::Cancel) && program.asked.size() == 2);
	CHECK(program.opened == QStringList{files::events + QStringLiteral(" devices/Pump [L-0001]/logs/events.csv table")});
	CHECK(program.answer(Files::Beside) && program.idle() && program.opened.last().endsWith(QStringLiteral("device versions/latest/data/capture.bin  beside")));
	CHECK(files::read(program.copyOf(files::settings)) == settings && files::read(program.copyOf(files::capture)) == capture);
	// The device goes while one is asked about and another waits: neither is for the next device.
	program.ended.clear();
	CHECK(files.open(files::settings) && files.open(files::events));
	const auto stale = files.question().value(QStringLiteral("number")).toInt();
	program.address.turn(Who::Other);
	CHECK(program.closes() && files.question().isEmpty());
	CHECK(program.ended == QStringList({files::settings + QStringLiteral(": settings.csv was not opened: the connection ended."),
	                                    files::events + QStringLiteral(": events.csv was not opened: the connection ended.")}));
	CHECK(files.problem() == QStringLiteral("events.csv was not opened: the connection ended."));
	CHECK(says(program.session.log(), QStringLiteral("Files  settings.csv was not opened: the connection ended.")));
	CHECK(program.connects() && files.problem().isEmpty() && !files.answer(stale, Files::Replace) && program.idle());
	CHECK(files::read(program.copyOf(files::settings)) == settings && !QFileInfo::exists(program.dir.filePath(QStringLiteral("devices/")) + files::folderOf(Who::Other)));
	// Whoever asked is gone, and what is asked for after that does not wait for him.
	Program other;
	other.files.setAskFirst(true);
	auto asker = std::make_unique<QObject>();
	int shown = 0;
	QObject::connect(&other.files, &Files::asked, asker.get(), [&] { ++shown; });
	CHECK(other.connects());
	const auto changed = other.change(files::settings);
	CHECK(other.files.open(files::settings) && shown == 1);
	asker.reset();
	CHECK(other.files.open(files::events) && other.files.question().isEmpty() && other.idle() && files::read(other.copyOf(files::settings)) == changed);
	CHECK(!other.files.open(files::settings) && other.files.question().isEmpty());
	// Answered from the handler of the question itself.
	QObject::connect(&other.files, &Files::asked, &other.files, [&](const QVariantMap& question) { (void)other.files.answer(question.value(QStringLiteral("number")).toInt(), Files::Beside); });
	CHECK(other.files.open(files::settings) && other.files.question().isEmpty() && other.idle() && files::read(other.copyOf(files::settings)) == changed);
}

// The device's files saved where the program says.
void downloads()
{
	Program program;
	auto& files = program.files;
	auto* log = program.session.log();
	const auto refused = [&](bool begun, const QString& why) {
		if (begun || files.problem() != why)
			std::printf("  said: %s\n", qPrintable(files.problem()));
		return !begun && files.problem() == why && says(log, QStringLiteral("Files  ") + why);
	};
	const auto to = [&](const char* name) { return program.bench(QLatin1Char('/') + QLatin1String(name)); };
	const auto bench = native(program.bench({}));
	CHECK(files.problem() == QStringLiteral("No device is connected.") && !files.available());
	CHECK(refused(files.download(files::events, to("today.csv")), QStringLiteral("events.csv not downloaded: no device is connected.")));
	CHECK(program.connects() && files.problem().isEmpty() && files.available());
	CHECK(files.download(files::events, to("today.csv")) && program.idle() && files::read(to("today.csv")) == files::bytesOf(Who::Pump, files::events));
	CHECK(says(log, QStringLiteral("Files  /logs/events.csv saved as ") + native(to("today.csv"))) && program.ended == QStringList{files::events + QStringLiteral(": ")});
	CHECK(files.download(files::events, QUrl::fromLocalFile(to("events.csv")).toString()) && program.idle() && files::read(to("events.csv")) == files::bytesOf(Who::Pump, files::events));
	CHECK(says(log, QStringLiteral("Files  /logs/events.csv saved to ") + bench));
	CHECK(refused(files.download(QStringLiteral("/logs/evnts.csv"), to("today.csv")), QStringLiteral("evnts.csv not downloaded: the device does not list it now.")));
	CHECK(refused(files.download(files::events, QStringLiteral("today.csv")), QStringLiteral("events.csv not downloaded: \"today.csv\" is not a whole path of a file on this computer.")));
	CHECK(refused(files.download(files::events, program.bench({})), QStringLiteral("events.csv not downloaded: %1 is a folder, name the file in it.").arg(bench)));
	// Never onto a copy, whatever it is called.
	const auto settings = program.change(files::settings);
	const auto copy = program.copyOf(files::settings);
	CHECK(refused(files.download(files::settings, copy), QStringLiteral("settings.csv not downloaded: %1 is among the copies of opened files, and it would take the place of one.").arg(native(copy))));
	CHECK(!files.download(files::settings, program.dir.filePath(QStringLiteral("bench/../devices/")) + files::folderOf(Who::Pump) + files::settings));
#ifdef Q_OS_WIN
	CHECK(!files.download(files::settings, copy.toUpper()) && !files.download(files::settings, native(copy)));
#endif
	// Of another folder too, by what is known of it.
	files.setFolder(program.dir.filePath(QStringLiteral("elsewhere")));
	CHECK(files.amongCopies(copy) && !files.download(files::settings, copy));
	files.setFolder(program.dir.filePath(QStringLiteral("devices")));
	CHECK(refused(files.downloadInto({files::settings, files::events}, files.deviceFolder()),
	              QStringLiteral("2 device files not downloaded: %1 holds the copies of opened files, and they would take the place of those.").arg(native(files.deviceFolder()))));
	CHECK(program.idle() && files::read(copy) == settings);
	// Several, into a folder that has some of them.
	const auto into = program.dir.filePath(QStringLiteral("into"));
	const QStringList three{files::settings, files::events, files::capture};
	const auto at = [&](const QString& path) { return files::read(into + path); };
	CHECK(files::write(into + files::settings, "one") && files::write(into + files::events, "two"));
	CHECK(refused(files.downloadInto(three, into), QStringLiteral("3 device files not downloaded: 2 of them are in %1 already, and nothing in this program asks what becomes of them.").arg(native(into))));
	program.ask();
	CHECK(files.downloadInto(three, into) && program.idle() && at(files::settings) == "one" && !QFileInfo::exists(into + files::capture));
	const auto question = files.question();
	const auto there = question.value(QStringLiteral("files")).toList();
	CHECK(question.value(QStringLiteral("what")) == QStringLiteral("files") && question.value(QStringLiteral("total")).toInt() == 3 && question.value(QStringLiteral("folder")) == into);
	CHECK(there.size() == 2 && there.first().toMap().value(QStringLiteral("path")) == files::settings && there.first().toMap().value(QStringLiteral("size")).toInt() == 3 &&
	      there.first().toMap().value(QStringLiteral("savedAt")).toDateTime().isValid());
	program.ended.clear();
	CHECK(program.answer(Files::Cancel) && program.idle() && at(files::settings) == "one" && !QFileInfo::exists(into + files::capture) && program.ended.size() == 3);
	CHECK(files.downloadInto(three, into) && program.answer(Files::Skip) && program.idle() && at(files::settings) == "one" && at(files::events) == "two" &&
	      at(files::capture) == files::bytesOf(Who::Pump, files::capture));
	CHECK(says(log, QStringLiteral("Files  /data/capture.bin saved to ") + native(into)));
	// One came while the question stood there: it is another question.
	CHECK(QFile::remove(into + files::capture) && files.downloadInto(three, into) && files::write(into + files::capture, "three"));
	const auto asked = program.asked.size();
	CHECK(program.answer(Files::Replace) && program.asked.size() == asked + 1 && program.idle() && at(files::capture) == "three" && at(files::settings) == "one");
	CHECK(files.question().value(QStringLiteral("files")).toList().size() == 3);
	// The folder became the copies' own meanwhile.
	files.setFolder(into);
	CHECK(program.answer(Files::Replace) && program.idle() && at(files::settings) == "one" && at(files::capture) == "three");
	files.setFolder(program.dir.filePath(QStringLiteral("devices")));
	CHECK(files.downloadInto(three, QUrl::fromLocalFile(into).toString()) && program.answer(Files::Replace) && program.idle());
	for (const auto& path : three)
		CHECK(at(path) == files::bytesOf(Who::Pump, path));
	CHECK(says(log, QStringLiteral("Files  3 files saved to ") + native(into)));
	CHECK(files.downloadInto(three, program.dir.filePath(QStringLiteral("empty"))) && files.question().isEmpty() && program.idle());
	// Over a file that is open: its tab shows what is there now.
	CHECK(files::write(to("note.csv"), "mine\n") && files.opened()->open(to("note.csv")) >= 0);
	auto* note = files.opened()->contentFor(to("note.csv"));
	CHECK(note && note->text() == QStringLiteral("mine\n") && files.download(files::events, to("note.csv")) && program.idle());
	CHECK(note->bytes() == files::bytesOf(Who::Pump, files::events));
}

// A failure is a problem with Try again, until it went well or its row is cleared.
void failures()
{
	Program program;
	auto& files = program.files;
	auto* log = program.session.log();
	auto* problems = log->problems();
	CHECK(program.connects());
	const auto blocked = program.dir.filePath(QStringLiteral("blocked"));
	const auto first = [&](const char* what) { return problems->first().value(QLatin1String(what)).toString(); };
	CHECK(files::write(blocked, "not a folder"));
	CHECK(files.download(files::events, blocked + QStringLiteral("/events.csv")) && program.idle() && problems->count() == 1);
	std::printf("  %s\n", qPrintable(first("text")));
	CHECK(first("source") == QStringLiteral("Files") && first("text").startsWith(QStringLiteral("events.csv: Could not write ")) && first("fix") == QStringLiteral("Try again"));
	CHECK(program.ended.size() == 1 && !program.ended.first().endsWith(QStringLiteral(": ")));
	const auto key = first("key");
	problems->fix(key);
	CHECK(program.idle() && problems->count() == 1 && first("text").endsWith(QStringLiteral(", tried 2 times")));
	CHECK(files.transfers()->data(files.transfers()->index(0), Transfers::TriesRole).toInt() == 2);
	CHECK(QFile::remove(blocked));
	problems->fix(key);
	CHECK(program.idle() && problems->count() == 0 && files::read(blocked + QStringLiteral("/events.csv")) == files::bytesOf(Who::Pump, files::events));
	// Given up as it is tried again; its connection has ended; another one is there. Its row cleared, it goes.
	const auto fails = [&] {
		QDir(blocked).removeRecursively();
		CHECK(files::write(blocked, "not a folder") && files.download(files::capture, blocked + QStringLiteral("/capture.bin")) && program.idle() && problems->count() == 1);
		CHECK(QFile::remove(blocked));
	};
	fails();
	problems->fix(first("key"));
	files.transfers()->cancelAll();
	CHECK(program.idle() && problems->count() == 0 && says(log, QStringLiteral("Files  capture.bin: tried again and cancelled")));
	fails();
	CHECK(program.closes());
	problems->fix(first("key"));
	CHECK(first("text") == QStringLiteral("capture.bin: not tried again, its connection has ended. Connect and choose the file again.") && first("fix").isEmpty());
	files.transfers()->clearFinished();
	CHECK(problems->count() == 0 && program.connects());
	fails();
	CHECK(program.closes() && program.connects());
	problems->fix(first("key"));
	CHECK(first("text") == QStringLiteral("capture.bin: not tried again, the connection is another one now. Choose the file again.") && first("fix").isEmpty());
	files.transfers()->clearFinished();
	// Read to be opened, in the same way.
	const auto inTheWay = program.copyOf(QStringLiteral("/data"));
	CHECK(files::write(inTheWay, "in the way") && files.open(files::capture) && program.idle() && problems->count() == 1 && QFile::remove(inTheWay));
	problems->fix(first("key"));
	CHECK(program.idle() && problems->count() == 0 && files.opened()->contentFor(program.copyOf(files::capture))->loaded());
	// Changed since: trying again replaces nothing, the device's file opens beside it.
	CHECK(QDir(inTheWay).removeRecursively() && files::write(inTheWay, "in the way") && files.open(files::capture) && program.idle() && problems->count() == 1);
	CHECK(QFile::remove(inTheWay) && files::write(program.copyOf(files::capture), "mine"));
	problems->fix(first("key"));
	CHECK(program.idle() && problems->count() == 0 && files::read(program.copyOf(files::capture)) == "mine");
	CHECK(files::read(program.copyOf(QStringLiteral("/device versions/latest")) + files::capture) == files::bytesOf(Who::Pump, files::capture));
}

// The session's word reaches the writes in Transfers.
void lock()
{
	Program program;
	auto& files = program.files;
	auto* problems = program.session.log()->problems();
	CHECK(program.connects());
	(void)program.change(files::settings);
	CHECK(await([&] { return files.list()->fileCount() > 0 && !files.list()->loading(); }) && !files.transfers()->allowChanges());
	const auto writes = [&] {
		const auto listed = files.list()->fileAt(files.list()->indexOfPath(files::settings)).value(QStringLiteral("fileIndex")).toInt();
		const int row = files.transfers()->upload(files::settings, listed, program.copyOf(files::settings), files.deviceFolder());
		CHECK(row >= 0 && program.idle());
		return files.transfers()->data(files.transfers()->index(row), Transfers::ResultRole).toString();
	};
	const auto fix = [&] { return problems->first().value(QStringLiteral("fix")).toString(); };
	CHECK(writes() == QStringLiteral("Not written: changes to the device were locked"));
	program.session.setAllowChanges(true);
	CHECK(files.transfers()->allowChanges() && writes() == QStringLiteral("Not written: the device does not allow writing it") && fix() == QStringLiteral("Try again"));
	program.session.setAllowChanges(false);
	CHECK(!files.transfers()->allowChanges() && fix().isEmpty());
}

// What is opened goes before the downloads that wait, never before the one that runs; and says what it waits for.
void turns()
{
	Program program;
	auto& files = program.files;
	auto* transfers = files.transfers();
	CHECK(program.connects());
	QStringList order, said;
	QObject::connect(transfers, &Transfers::finished, transfers, [&](int row) { order << transfers->data(transfers->index(row), Transfers::NameRole).toString(); });
	const auto copy = program.copyOf(files::settings);
	QObject::connect(transfers, &Transfers::summaryChanged, transfers, [&] {
		if (const auto now = transfers->waitingFor(copy); !now.isEmpty() && (said.isEmpty() || said.last() != now))
			said << now;
	});
	int told = 0;
	QObject::connect(transfers, &Transfers::dataChanged, transfers, [&](const QModelIndex& row, const QModelIndex&, const QList<int>& roles) {
		told += roles.contains(Transfers::WaitingForRole) && transfers->data(row, Transfers::WaitingForRole).toString().startsWith(QStringLiteral("capture.bin"));
	});
	// Longer than it takes for a row to be told of again.
	program.address.slow(200);
	CHECK(files.download(files::capture, program.bench(QStringLiteral("/1.bin"))) && files.download(files::events, program.bench(QStringLiteral("/2.csv"))));
	CHECK(files.open(files::settings) && transfers->waitingFor(copy).startsWith(QStringLiteral("capture.bin")) && transfers->waitingFor(program.bench(QStringLiteral("/1.bin"))).isEmpty());
	CHECK(program.idle());
	std::printf("  %s; waited for: %s; told %d times\n", qPrintable(order.join(QStringLiteral(", "))), qPrintable(said.join(QStringLiteral(" | "))), told);
	CHECK(order == QStringList({QStringLiteral("capture.bin"), QStringLiteral("settings.csv"), QStringLiteral("events.csv")}));
	CHECK(told > 2 && said.size() > 2 && said.last().startsWith(QStringLiteral("capture.bin, ")) && said.last().endsWith(QStringLiteral(" %")));
	CHECK(transfers->waitingFor(copy).isEmpty() && transfers->data(transfers->index(0), Transfers::TriesRole).toInt() == 1);
}

// Another firmware: the copy of the old descriptor is kept, once, and the log says so.
void firmware()
{
	Program program;
	auto& files = program.files;
	QList<QVariantMap> told;
	QObject::connect(&files, &Files::otherFirmware, &files, [&](const QVariantMap& facts) { told << facts; });
	CHECK(program.connects() && files.open(descriptor) && program.idle());
	const auto old = files::read(program.copyOf(descriptor));
	const auto to = [&](Who who) {
		CHECK(program.closes());
		program.address.turn(who);
		CHECK(program.connects() && await([&] { return files.list()->fileCount() > 0 && !files.list()->loading(); }));
		QTest::qWait(50);
	};
	to(Who::Pump);
	CHECK(told.isEmpty());
	to(Who::Newer);
	CHECK(told.size() == 1 && told.first().value(QStringLiteral("kept")).toBool() && files::read(told.first().value(QStringLiteral("version")).toString()) == old);
	CHECK(files::read(program.copyOf(descriptor)) == old);
	const auto line = lines(program.session.log()).filter(QStringLiteral("another firmware"));
	CHECK(line.size() == 1 && line.first().startsWith(QStringLiteral("Files  The device has another firmware than its files on this computer (")));
	to(Who::Newer);
	CHECK(told.size() == 2 && !told.last().value(QStringLiteral("kept")).toBool());
	CHECK(files.open(descriptor) && program.idle() && files::read(program.copyOf(descriptor)) != old);
	to(Who::Newer);
	CHECK(told.size() == 2);
}

// Over a connection, a provider and a log of a program's own: of its log only the problems are ours.
void programs()
{
	Address address;
	QTemporaryDir dir;
	telemetry::integration::qt::ConnectionSession connection;
	ux::QtConnectionBinding binding(&connection);
	auto* provider = binding.createProvider();
	ux::TelemetryLog log;
	{
		ux::TelemetrySession session(connection, binding, *provider, log);
		auto& files = *session.files();
		files.setFolder(dir.filePath(QStringLiteral("devices")));
		CHECK(files.deviceLabel() == QStringLiteral("Unnamed device"));
		CHECK(connection.connectTcpReference(QStringLiteral("127.0.0.1"), address.port()) && await([&] { return files::connected(session); }));
		CHECK(files.open(files::settings) && files.download(files::events, dir.filePath(QStringLiteral("events.csv"))) && files::idle(files));
		CHECK(!files.open(QStringLiteral("/none")) && files.problem() == QStringLiteral("none was not opened: the device does not list it now."));
		QTest::qWait(50);
		CHECK(log.lines()->count() == 0);
		CHECK(files.download(files::events, dir.filePath(QStringLiteral("events.csv/below.csv"))) && files::idle(files));
		const auto problem = log.problems()->first();
		CHECK(log.problems()->count() == 1 && problem.value(QStringLiteral("source")) == QStringLiteral("Transfers") &&
		      problem.value(QStringLiteral("text")).toString().startsWith(QStringLiteral("below.csv: ")));
	}
	// Nobody is left to try it again.
	CHECK(log.problems()->count() == 0);
	connection.disconnect();
}

// As a program in QML writes it.
void written()
{
	Address address;
	QTemporaryDir dir;
	const auto source = QStringLiteral(R"(
import QtQuick
import Telemetry
import Telemetry.UX
Item {
    width: 900; height: 600
    property alias device: dev
    property string words: dev.files.problem
    property int answered: 0
    property var last: null
    TelemetrySession {
        id: dev
        files.folder: "%1/copies"
        files.askFirst: true
    }
    Connections {
        target: dev.files
        function onAsked(question) { ++answered; dev.files.answer(question.number, TelemetryFiles.Beside) }
        function onFinished(path, problem) { last = [path, problem] }
    }
    // The panels there are take its models.
    DeviceFilesPanel { width: 300; height: 300; files: dev.files.list; transfers: dev.files.transfers }
    DeviceTransfersPanel { y: 300; width: 300; height: 300; transfers: dev.files.transfers }
    Repeater {
        id: tabs
        model: dev.files.opened
        FileViewer { x: 300; width: 600; height: 600 }
    }
    property alias shown: tabs.count
    function save() { return dev.files.download("/logs/events.csv", "%1/today.csv") }
    function open() { return dev.files.open("/cfg/settings.csv") }
    function several() { return dev.files.downloadInto(["/cfg/settings.csv", "/logs/events.csv"], "%1/into") }
}
)").arg(dir.path());
	QQmlEngine engine;
	QQmlComponent own(&engine);
	own.setData(source.toUtf8(), QUrl(QStringLiteral("Own.qml")));
	std::unique_ptr<QObject> root(own.create());
	if (!root)
		std::printf("  %s\n", qPrintable(own.errorString()));
	CHECK(root);
	auto* session = root->property("device").value<ux::TelemetrySession*>();
	const auto call = [&](const char* name) {
		QVariant result;
		CHECK(QMetaObject::invokeMethod(root.get(), name, Q_RETURN_ARG(QVariant, result)));
		return result.toBool();
	};
	CHECK(session && session->files()->folder() == dir.filePath(QStringLiteral("copies")) && root->property("words") == QStringLiteral("No device is connected."));
	CHECK(!call("save") && root->property("words") == QStringLiteral("events.csv not downloaded: no device is connected."));
	session->setPort(address.port());
	CHECK(files::connects(*session) && root->property("words").toString().isEmpty());
	CHECK(await([&] { return session->files()->list()->fileCount() > 0 && !session->files()->list()->loading(); }));
	CHECK(call("save") && call("open") && call("several") && files::idle(*session->files()) && root->property("shown").toInt() == 1);
	CHECK(files::read(dir.filePath(QStringLiteral("today.csv"))) == files::bytesOf(Who::Pump, files::events));
	CHECK(files::read(dir.filePath(QStringLiteral("into")) + files::settings) == files::bytesOf(Who::Pump, files::settings));
	const auto copy = dir.filePath(QStringLiteral("copies/")) + files::folderOf(Who::Pump) + files::settings;
	CHECK(files::write(copy, "mine") && call("open") && files::idle(*session->files()) && root->property("answered").toInt() == 1 && files::read(copy) == "mine");
	CHECK(root->property("last").toList() == QVariantList({files::settings, QString()}) && root->property("shown").toInt() == 2);
	// The session goes with its window, the panels in any order.
	root.reset();
	QTest::qWait(50);
}

// The question as doc/QmlElements.md has it, in a window: its own lines, taken from the page.
void page()
{
	QFile text(QStringLiteral(QT_TESTCASE_SOURCEDIR "/../../doc/QmlElements.md"));
	CHECK(text.open(QIODevice::ReadOnly | QIODevice::Text));
	const auto all = QString::fromUtf8(text.readAll());
	const auto begins = all.indexOf(QStringLiteral("Connections {\n    target: dev.files\n"));
	CHECK(begins > 0);
	const auto lines = all.mid(begins, all.indexOf(QStringLiteral("```"), begins) - begins);
	Address address;
	QTemporaryDir dir;
	QQmlEngine engine;
	QQmlComponent own(&engine);
	own.setData((QStringLiteral("import QtQuick\nimport QtQuick.Controls\nimport Telemetry\nTelemetryWindow {\nwidth: 600; height: 400; visible: true\n"
	                            "property alias device: dev\nproperty alias dialog: ask\nTelemetrySession { id: dev }\n") + lines + QStringLiteral("}\n")).toUtf8(),
	            QUrl(QStringLiteral("Page.qml")));
	std::unique_ptr<QObject> root(own.create());
	if (!root)
		std::printf("  %s\n", qPrintable(own.errorString()));
	CHECK(root);
	auto* session = root->property("device").value<ux::TelemetrySession*>();
	auto* dialog = root->property("dialog").value<QObject*>();
	session->setPort(address.port());
	auto& files = *session->files();
	const auto at = dir.path() + files::events;
	const auto asks = [&](const char* answer, const QByteArray& then) {
		CHECK(files::write(at, "mine") && files.downloadInto({files::events}, dir.path()) && await([&] { return dialog->property("opened").toBool(); }));
		CHECK(files::read(at) == "mine" && QMetaObject::invokeMethod(dialog, answer) && files::idle(files));
		return files.question().isEmpty() && files::read(at) == then;
	};
	CHECK(files::connects(*session) && asks("reject", "mine") && asks("accept", files::bytesOf(Who::Pump, files::events)));
}

// Whoever hears of anything may end the program there, whatever it was about.
void goodbye()
{
	using Heard = std::function<void(Files*, const std::function<void()>&)>;
	const auto of = [](auto signal) -> Heard { return [signal](Files* files, const std::function<void()>& go) { QObject::connect(files, signal, files, [go] { go(); }); }; };
	const std::vector<Heard> heard{of(&Files::folderChanged), of(&Files::stateChanged), of(&Files::questionChanged), of(&Files::deviceLabelChanged), of(&Files::askFirstChanged),
	                               of(&Files::asked), of(&Files::opening), of(&Files::finished), of(&Files::otherFirmware),
	                               of(&Files::awaitingChanged), of(&Files::saveFolderChanged), of(&Files::copiesChanged), of(&Files::folderWanted)};
	int signals_ = 0, acted = 0;
	for (int at = Files::staticMetaObject.methodOffset(); at < Files::staticMetaObject.methodCount(); ++at)
		signals_ += Files::staticMetaObject.method(at).methodType() == QMetaMethod::Signal;
	CHECK(signals_ == int(heard.size()));
	for (const auto& hears : heard)
		for (int skip = 0; skip < 4; ++skip) {
			Address address;
			QTemporaryDir dir;
			auto session = std::make_unique<ux::TelemetrySession>();
			session->setPort(address.port());
			auto* files = session->files();
			int left = skip;
			hears(files, [&] {
				if (left-- != 0)
					return;
				++acted;
				session.reset();
			});
			QObject::connect(files, &Files::asked, files, [] {});
			QObject::connect(files, &Files::folderWanted, files, [] {});
			int places = 0;
			const auto copy = dir.filePath(QStringLiteral("devices/")) + files::folderOf(Who::Pump);
			const auto answer = [&](Files::Answer how) { (void)files->answer(files->question().value(QStringLiteral("number")).toInt(), how); };
			const auto leaves = [&] {
				session->close();
				(void)await([&] { return !session || !session->connected(); });
			};
			const auto comes = [&] { return await([&] { return !session || session->connected() || session->connecting() || (session->open(), false); }) && await([&] { return !session || files::connected(*session); }); };
			const auto rests = [&] { (void)await([&] { return !session || files->transfers()->activeCount() == 0; }); };
			// Asked for before the device has said who it is.
			const auto early = [&] {
				leaves();
				(void)await([&] { return !session || session->connected() || session->connecting() || (session->open(), false); });
				(void)await([&] { return !session || session->connected(); });
				if (session)
					(void)files->open(files::settings);
				(void)await([&] { return !session || files::connected(*session); });
			};
			const auto nowhere = [&] {
				files->setFolder({});
				if (session)
					(void)files->open(files::settings);
				if (session)
					files->cancelAwaiting();
				if (session)
					files->setSaveFolder(QUrl::fromLocalFile(dir.filePath(QString::number(++places))));
				if (session)
					files->setFolder(dir.filePath(QStringLiteral("devices")));
			};
			const std::vector<std::function<void()>> steps{
			    [&] { files->setFolder(dir.filePath(QStringLiteral("devices"))); }, [&] { files->setAskFirst(true); }, [&] { files->setDeviceLabel(QStringLiteral("Bench")); },
			    comes, [&] { (void)files->open(descriptor); }, [&] { (void)files->open(files::settings); }, rests,
			    [&] { (void)files::write(copy + files::settings, "mine"); }, [&] { (void)files->open(files::settings); }, [&] { (void)files->open(files::events); },
			    [&] { answer(Files::Beside); }, rests, [&] { (void)files->open(files::settings); }, [&] { answer(Files::Cancel); }, [&] { (void)files->open(QStringLiteral("/none")); },
			    [&] { (void)files->open(files::settings); }, [&] { files->setFolder(dir.filePath(QStringLiteral("others"))); }, rests,
			    [&] { files->setFolder(dir.filePath(QStringLiteral("devices"))); }, [&] { files->setAskFirst(false); }, [&] { files->setAskFirst(true); },
			    [&] { files->setDeviceLabel({}); }, [&] { files->setDeviceLabel(QStringLiteral("Bench 2")); }, [&] { files->setDeviceLabel(QStringLiteral("Bench 3")); },
			    [&] { (void)files->downloadInto({files::settings, files::events}, dir.filePath(QStringLiteral("into"))); }, rests,
			    [&] { (void)files->downloadInto({files::settings, files::events}, dir.filePath(QStringLiteral("into"))); }, [&] { answer(Files::Replace); }, rests,
			    [&] { address.turn(Who::Newer); }, [&] { (void)files->open(files::settings); }, leaves, comes, rests, [&] { QTest::qWait(30); }, leaves, comes, [&] { QTest::qWait(30); },
			    early, rests, early, rests, nowhere, nowhere, nowhere, nowhere};
			for (const auto& step : steps)
				if (session)
					step();
		}
	std::printf("  %d signals, %d handlers acted\n", signals_, acted);
	CHECK(acted >= 4 * int(heard.size()) - 6);
}
} // namespace

int main(int argc, char** argv)
{
	qInstallMessageHandler(checks::messages);
	QGuiApplication application(argc, argv);
	QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
	QCoreApplication::setOrganizationName(QStringLiteral("Own"));
	QCoreApplication::setApplicationName(QStringLiteral("FilesCheck%1").arg(QCoreApplication::applicationPid()));
	QStandardPaths::setTestModeEnabled(true);
	// Two of the scenarios are a program in a style of Qt's.
	if (const auto only = application.arguments().value(1); only.startsWith(QStringLiteral("panel-in-")))
		QQuickStyle::setStyle(only.mid(9, 1).toUpper() + only.mid(10));
	else
		ux::useTelemetryStyle();
	std::vector<std::pair<const char*, void (*)()>> all{{"asleep", asleep}, {"nothing-kept", nothingKept}, {"place", place}, {"versions", versions}, {"questions", questions},
	                                                    {"ask-first", askFirst}, {"downloads", downloads}, {"failures", failures}, {"lock", lock}, {"turns", turns},
	                                                    {"firmware", firmware}, {"programs", programs}, {"written", written}, {"page", page}, {"goodbye", goodbye}};
	for (const auto& each : files::copyScenarios())
		all.push_back(each);
	for (const auto& each : files::panelScenarios())
		all.push_back(each);
	const int result = checks::run("Qml files", application.arguments().value(1), all);
	QDir(ownFolder()).removeRecursively();
	return result;
}
