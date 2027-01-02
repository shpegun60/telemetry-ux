// What a device is called: the list of names that all programs of one person share (DeviceNames), and what comes of it in a
// session. A name belongs to an ID and never stands for the device; of a device that keeps its own nothing is asked there.
// Nothing is written but by a press, one ID at a time, in turn with other programs and never over a file that is not understood.
// The list is its person's own: a check has another one, or none, and the first scenario says so. MIT.
#include <Telemetry/TelemetryLog.hpp>
#include <Telemetry/TelemetrySession.hpp>
#include <Telemetry/UX/DeviceFileTransfers.hpp>
#include <Telemetry/UX/DeviceHere.hpp>
#include <Telemetry/UX/DeviceNames.hpp>
#include <Telemetry/UX/EventLog.hpp>
#include <integration/qt/DeviceListener.hpp>
#include <integration/tcp/DeviceServer.hpp>
#include <integration/telemetry/v3/IdentityFile.hpp>
#include <telemetry/Telemetry.hpp>
#include "PanelChecks.hpp"
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QLockFile>
#include <QtCore/QProcess>
#include <QtCore/QSet>
#include <QtCore/QStandardPaths>
#include <QtCore/QTemporaryDir>
#include <QtCore/QThread>
#include <QtGui/QGuiApplication>
#include <chrono>
#include <cstdio>
#include <thread>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace ux = telemetry::ux;
namespace qt = telemetry::integration::qt;
namespace tcp = telemetry::integration::tcp;
using namespace checks;

namespace {
const auto Nucleo = QStringLiteral("1D003F001251333239353333"), Other = QStringLiteral("2A004B001251333239353333");

ux::DeviceNames& names() { return ux::DeviceNames::instance(); }
QByteArray bytesOf(const QString& path)
{
	QFile file(path);
	return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("(not there)");
}
bool put(const QString& path, const QByteArray& bytes)
{
	QFile file(path);
	return QDir().mkpath(QFileInfo(path).absolutePath()) && file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(bytes) == bytes.size();
}
// A list of its own for a scenario.
struct List {
	QTemporaryDir folder;
	const QString path = folder.filePath(QStringLiteral("Telemetry/device-names.json"));
	List() { names().setFile(path); }
	~List() { names().setFile({}); }
};

// ---- Devices: one that says its name and keeps none, as an example's firmware, and one that keeps what it is called. ----
float gain = 1;
constexpr telemetry::Model model{telemetry::group("room", telemetry::field("Gain", gain))};
struct Keeping : resource::telemetry::v3::IdentityFile {
	resource::WriteResult write(resource::Cursor cursor, resource::Input bytes, bool last) noexcept
	{
		std::string_view name;
		if (cursor != 0 || !last || check(bytes, name) != resource::Status::Ok || !rename(name))
			return {resource::Status::InvalidData, cursor};
		const auto taken = static_cast<std::uint32_t>(bytes.size());
		return {resource::Status::Ok, taken, taken, true};
	}
	resource::SaveResult save(resource::Cursor cursor) noexcept { return {resource::Status::Ok, cursor, true}; }
};
template<class Identity>
struct Device {
	Identity identity;
	tcp::DeviceServer<model, {.files = 1, .pushFields = 4}> server{resource::file(telemetry::protocol::identity::path, identity)};
	qt::DeviceListener listener{server};
	Device(const QString& id, const char* name)
	{
		if (!id.isEmpty())
			CHECK(identity.set(id.toStdString(), name, "Test device", "1.0"));
		CHECK(listener.listen(0));
	}
};
using Plain = Device<resource::telemetry::v3::IdentityFile>;

struct Program {
	ux::TelemetrySession session;
	int told = 0;
	Program()
	{
		session.setReconnectInterval(0);
		QObject::connect(&session, &ux::TelemetrySession::deviceChanged, &session, [this] { ++told; });
	}
	void open(quint16 port)
	{
		using Identity = qt::ConnectionSession::IdentityState;
		session.setPort(port);
		CHECK(session.open());
		CHECK(await([&] { return session.connected() && session.connection()->identityState() != Identity::Reading; }));
		QTest::qWait(20);
	}
	void close()
	{
		session.close();
		CHECK(await([&] { return !session.connected() && !session.connection()->connecting(); }));
	}
	QString sign() const { return session.device().value(QStringLiteral("sign")).toString(); }
	QStringList log()
	{
		QStringList out;
		const auto* lines = session.log()->lines();
		for (int row = 0; row < lines->rowCount(); ++row)
			out << lines->index(row, 0).data(ux::LogModel::LineRole).toString();
		return out;
	}
};

// ---- The scenarios ----
// The owner's own list is read and written by no check.
void notMine()
{
	const auto mine = QDir(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)).filePath(QStringLiteral("Telemetry/device-names.json"));
	const auto here = names().file();
	std::printf("  the list of this check: \"%s\"\n", qPrintable(here));
	CHECK(qEnvironmentVariableIsSet("TELEMETRY_DEVICE_NAMES") && here == qEnvironmentVariable("TELEMETRY_DEVICE_NAMES"));
	CHECK(QFileInfo(here).absoluteFilePath() != QFileInfo(mine).absoluteFilePath() && !QFileInfo::exists(here));
	CHECK(names().name(Nucleo).isEmpty() && names().problem().isEmpty() && !QFileInfo::exists(here));
}

void theSign()
{
	List list;
	using Names = ux::DeviceNames;
	CHECK(Names::shortId(Nucleo) == QStringLiteral("1D003F0012\u20263333"));
	// A MAC address, a 64-bit number, a word: whole.
	for (const auto* whole : {"", "L-0001", "00:80:E1:3A:5B", "0123456789ABCDEF"})
		CHECK(Names::shortId(QLatin1String(whole)) == QLatin1String(whole));
	CHECK(Names::shortId(QStringLiteral("0123456789ABCDEFG")) == QStringLiteral("0123456789\u2026DEFG"));
	// Two that would look alike stand whole, known by the list or by whoever asks; any other changes nothing.
	const auto alike = QStringLiteral("1D003F00121111111111") + QStringLiteral("3333");
	CHECK(names().signOf(Nucleo) == Names::shortId(Nucleo) && names().signOf(Nucleo, {Nucleo, Other}) == Names::shortId(Nucleo));
	CHECK(names().signOf(Nucleo, {Other, alike}) == Nucleo);
	CHECK(names().setName(alike, QStringLiteral("Pump 9")).isEmpty() && names().signOf(Nucleo) == Nucleo);
}

void oneList()
{
	List list;
	QStringList heard;
	QObject here;
	QObject::connect(&names(), &ux::DeviceNames::changed, &here, [&](const QString& id) { heard << id; });
	CHECK(names().name(Nucleo).isEmpty() && !QFileInfo::exists(list.path));
	CHECK(names().setName(Nucleo, QStringLiteral("Pump 3")).isEmpty() && names().name(Nucleo) == QStringLiteral("Pump 3") && heard == QStringList{Nucleo});
	std::printf("%s", bytesOf(list.path).constData());
	CHECK(QJsonDocument::fromJson(bytesOf(list.path)).object() ==
	      QJsonDocument::fromJson("{\"format\":1,\"names\":{\"1D003F001251333239353333\":{\"name\":\"Pump 3\"}}}").object());
	// Another program has written since, and a newer one that knows more: one ID is changed, and the rest stands.
	CHECK(put(list.path, "{\"format\":1,\"later\":[1,2],\"names\":{\"1D003F001251333239353333\":{\"name\":\"Pump 3\",\"colour\":\"red\"},"
	                     "\"2A004B001251333239353333\":{\"name\":\"Pump 4\"},\"L-0001\":{\"colour\":\"blue\"}}}"));
	CHECK(names().name(Other).isEmpty()); // not watched
	heard.clear();
	CHECK(names().setName(Nucleo, QStringLiteral("Pump 5")).isEmpty() && heard.size() == 2 && names().name(Other) == QStringLiteral("Pump 4"));
	auto all = QJsonDocument::fromJson(bytesOf(list.path)).object();
	CHECK(all.value(QStringLiteral("later")).toArray().size() == 2 && all.value(QStringLiteral("names")).toObject().size() == 3);
	CHECK(all.value(QStringLiteral("names")).toObject().value(Nucleo).toObject() ==
	      (QJsonObject{{QStringLiteral("name"), QStringLiteral("Pump 5")}, {QStringLiteral("colour"), QStringLiteral("red")}}));
	// Taken away: what it does not understand of that one stays as well.
	CHECK(names().setName(Nucleo, {}).isEmpty() && names().setName(Other, {}).isEmpty() && names().name(Nucleo).isEmpty());
	all = QJsonDocument::fromJson(bytesOf(list.path)).object();
	CHECK(all.value(QStringLiteral("names")).toObject().keys() == (QStringList{Nucleo, QStringLiteral("L-0001")}));
	// The same once more writes nothing.
	const auto before = QFileInfo(list.path).lastModified();
	QTest::qWait(30);
	CHECK(names().setName(Other, {}).isEmpty() && QFileInfo(list.path).lastModified() == before);
}

void refused()
{
	List list;
	const auto says = [](const QString& why, const char* part) {
		std::printf("  \"%s\"\n", qPrintable(why));
		return why.contains(QLatin1String(part));
	};
	CHECK(says(names().setName({}, QStringLiteral("Pump 3")), "does not say which one it is"));
	CHECK(says(names().setName(Nucleo, QStringLiteral(" Pump")), "starts or ends with a space"));
	CHECK(says(names().setName(Nucleo, QString(65, u'x')), "65 of at most 64 bytes"));
	CHECK(says(names().setName(Nucleo, QStringLiteral("a\tb")), "control character"));
	// A space of no width, a blank sign of Braille, a letter of Korean that draws nothing, marks for the layout and for how an emoji is drawn.
	for (const auto* blank : {u"\u200B", u"\u2800", u"\u3164", u"\u2060\u00AD", u"\uFE0F", u"\u200E\u2800\u200B"})
		CHECK(names().setName(Nucleo, QString::fromUtf16(blank)) == QStringLiteral("nothing of it can be seen"));
	// What turns the text after it round: the ID beside it would stand the other way about.
	for (const auto* turns : {u"Pump \u202E3", u"\u202APump", u"\u2067Pump 3\u2069"})
		CHECK(names().setName(Nucleo, QString::fromUtf16(turns)) == QStringLiteral("it holds a mark that turns the text after it round"));
	for (const auto* seen : {u"3", u"\u041D\u0430\u0441\u043E\u0441 3", u"\U0001F6B0", u"\u2708\uFE0F", u"a\u200Bb", u"\u30DD\u30F3\u30D7", u"%1"})
		CHECK(ux::DeviceNames::problemOf(QString::fromUtf16(seen)).isEmpty());
	CHECK(!QFileInfo::exists(list.path) && names().setName(Nucleo, QString(32, QChar(0x0416))).isEmpty());
	// Files that this program does not understand, or that it may not write: left as they are, and what was known stays known.
	for (const auto& [bytes, why] : {std::pair<const char*, const char*>{"{\"format\":2,\"names\":{\"1D003F001251333239353333\":{\"name\":\"Pump 3\"}}}", "newer version"},
	                                 {"{\"format\":1,\"names\":{", "no list of names"}, {"", "no list of names"}, {"[]", "no list of names"},
	                                 {"{\"names\":{}}", "no list of names"}, {"{\"format\":1,\"names\":[]}", "no list of names"}}) {
		CHECK(put(list.path, bytes));
		names().reload();
		CHECK(says(names().problem(), why) && names().name(Nucleo) == QString(32, QChar(0x0416)));
		CHECK(says(names().setName(Nucleo, QStringLiteral("Pump 4")), why) && bytesOf(list.path) == bytes);
	}
	const QByteArray good("{\"format\":1,\"names\":{}}");
	CHECK(put(list.path, good) && QFile::setPermissions(list.path, QFile::ReadOwner | QFile::ReadUser));
	names().reload();
	CHECK(names().problem().isEmpty() && names().name(Nucleo).isEmpty());
	// Whoever may do anything on Linux may write that too.
	if (!QFileInfo(list.path).isWritable())
		CHECK(says(names().setName(Nucleo, QStringLiteral("Pump 4")), "cannot be written") && bytesOf(list.path) == good && names().name(Nucleo).isEmpty());
	CHECK(QFile::setPermissions(list.path, QFile::ReadOwner | QFile::WriteOwner | QFile::ReadUser | QFile::WriteUser));
	// Another program has its turn and does not end it.
	{
		QLockFile turn(list.path + QStringLiteral(".turn"));
		CHECK(turn.lock());
		QElapsedTimer clock;
		clock.start();
		CHECK(says(names().setName(Nucleo, QStringLiteral("Pump 4")), "another program is writing") && bytesOf(list.path) == good);
		std::printf("  after %lld ms\n", static_cast<long long>(clock.elapsed()));
		CHECK(clock.elapsed() < 3000);
	}
	CHECK(names().setName(Nucleo, QStringLiteral("Pump 4")).isEmpty() && names().name(Nucleo) == QStringLiteral("Pump 4"));
	// Another list that is none has none of the names of the one before.
	const auto broken = list.folder.filePath(QStringLiteral("other.json"));
	CHECK(put(broken, "[]"));
	names().setFile(broken);
	CHECK(says(names().problem(), "no list of names") && names().name(Nucleo).isEmpty());
	// A program without a list.
	names().setFile({});
	CHECK(names().name(Nucleo).isEmpty() && says(names().setName(Nucleo, QStringLiteral("Pump 4")), "keeps no names"));
}

// Somebody else has the file in the moment that it is read: no name goes for that, and it is read again by itself.
void notNow()
{
	List list;
	CHECK(names().setName(Nucleo, QStringLiteral("Pump 3")).isEmpty());
	QStringList heard;
	QObject here;
	QObject::connect(&names(), &ux::DeviceNames::changed, &here, [&](const QString& id) { heard << id; });
#ifdef Q_OS_WIN
	// As the one that puts a new one in its place has it there, for a moment.
	const auto path = QDir::toNativeSeparators(list.path).toStdWString();
	const auto held = CreateFileW(path.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
	CHECK(held != INVALID_HANDLE_VALUE && !QFile(list.path).open(QIODevice::ReadOnly));
	std::thread lets([&] {
		std::this_thread::sleep_for(std::chrono::milliseconds(35));
		CloseHandle(held);
	});
	// Nobody waits for that: the call comes back at once, and the names stay.
	QElapsedTimer clock;
	clock.start();
	names().reload();
	const auto took = clock.elapsed();
	std::printf("  asked for while it is held: %lld ms\n", static_cast<long long>(took));
	CHECK(took < 25 && names().name(Nucleo) == QStringLiteral("Pump 3"));
	lets.join();
	CHECK(await([&] { return names().problem().isEmpty(); }, 1000) && names().name(Nucleo) == QStringLiteral("Pump 3") && heard.isEmpty());
#endif
	// For longer: a folder stands there.
	CHECK(QFile::remove(list.path) && QDir().mkdir(list.path));
	names().reload();
	std::printf("  \"%s\"\n", qPrintable(names().problem()));
	CHECK(names().problem().contains(QStringLiteral("cannot be read")) && names().name(Nucleo) == QStringLiteral("Pump 3") && heard.isEmpty());
	CHECK(QDir().rmdir(list.path) && put(list.path, QStringLiteral("{\"format\":1,\"names\":{\"%1\":{\"name\":\"Pump 7\"}}}").arg(Nucleo).toUtf8()));
	CHECK(await([&] { return names().name(Nucleo) == QStringLiteral("Pump 7"); }, 5000) && names().problem().isEmpty() && heard == QStringList{Nucleo});
	// And one that is taken away is away.
	CHECK(QFile::remove(list.path));
	names().reload();
	CHECK(names().problem().isEmpty() && await([&] { return names().name(Nucleo).isEmpty(); }, 1500) && names().problem().isEmpty());
}

// Two programs write names of different devices at the same time, and one of them is ended in the middle: none is lost. A
// third one reads meanwhile, as fast as it can, and has each name that it had.
constexpr int each = 500;
int writes(const QString& who)
{
	for (int at = 0; at < each; ++at) {
		QString why;
		// Somebody who is refused presses again. One that was ended as it began its turn leaves that for a while (DeviceNames.cpp).
		for (int again = 0; again < 60 && !(why = names().setName(QStringLiteral("%1-%2").arg(who).arg(at), QStringLiteral("Board %1").arg(at))).isEmpty(); ++again) {}
		if (!why.isEmpty()) {
			std::printf("refused %s\n", qPrintable(why));
			return 1;
		}
		std::printf("%d\n", at);
		std::fflush(stdout);
		// A lock knows no order: who takes it again at once leaves the other one waiting.
		QThread::msleep(2);
	}
	return 0;
}
void twoWriters()
{
	List list;
	auto environment = QProcessEnvironment::systemEnvironment();
	environment.insert(QStringLiteral("TELEMETRY_DEVICE_NAMES"), list.path);
	QProcess one, other;
	for (auto* process : {&one, &other})
		process->setProcessEnvironment(environment);
	QElapsedTimer clock;
	clock.start();
	one.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--writes"), QStringLiteral("ONE")});
	other.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--writes"), QStringLiteral("OTHER")});
	CHECK(one.waitForStarted() && other.waitForStarted());
	// What it has said is written is written.
	QByteArray said;
	int reads = 0, gone = 0, unread = 0;
	qsizetype known = 0;
	const auto reader = [&] {
		for (int times = 0; times < 10; ++times, ++reads) {
			names().reload();
			unread += names().problem().isEmpty() ? 0 : 1;
			qsizetype now = 0;
			for (int at = 0; at < each && !names().name(QStringLiteral("ONE-%1").arg(at)).isEmpty(); ++at)
				++now;
			gone += now < known ? 1 : 0;
			known = std::max(known, now);
		}
	};
	CHECK(await([&] { reader(); said += other.readAllStandardOutput(); return said.count('\n') > each / 2 || other.state() == QProcess::NotRunning; }, 120000));
	std::printf("  read %d times, not to be read %d, names gone %d\n", reads, unread, gone);
	CHECK(gone == 0 && known > 0);
	if (other.state() == QProcess::NotRunning)
		std::printf("  ended by itself after %lld ms, %d %d: %s %s\n", static_cast<long long>(clock.elapsed()), int(other.exitStatus()), other.exitCode(), said.right(200).constData(),
		            other.readAllStandardError().right(300).constData());
	CHECK(other.state() != QProcess::NotRunning);
	other.kill();
	const auto over = [](QProcess& process, int milliseconds) { return process.state() == QProcess::NotRunning || process.waitForFinished(milliseconds); };
	const bool ended = over(other, 10000) && over(one, 120000);
	if (!ended || one.exitStatus() != QProcess::NormalExit || one.exitCode() != 0)
		std::printf("  after %lld ms: %s\n", static_cast<long long>(clock.elapsed()), one.readAllStandardOutput().right(300).constData());
	CHECK(ended && one.exitStatus() == QProcess::NormalExit && one.exitCode() == 0);
	said += other.readAllStandardOutput();
	const auto done = said.count('\n');
	names().reload();
	std::printf("  %lld ms; one wrote %d, the other %lld before it was ended; \"%s\"\n", static_cast<long long>(clock.elapsed()), each, static_cast<long long>(done), qPrintable(names().problem()));
	CHECK(names().problem().isEmpty());
	for (int at = 0; at < each; ++at)
		CHECK(names().name(QStringLiteral("ONE-%1").arg(at)) == QStringLiteral("Board %1").arg(at));
	for (int at = 0; at < done; ++at)
		CHECK(names().name(QStringLiteral("OTHER-%1").arg(at)) == QStringLiteral("Board %1").arg(at));
	CHECK(names().setName(Nucleo, QStringLiteral("Pump 3")).isEmpty());
}

// A board whose name is its firmware's.
void calledHere()
{
	List list;
	Plain board(Nucleo, "NUCLEO-H7S3L8");
	Program program;
	auto& session = program.session;
	program.open(board.listener.port());
	CHECK(!session.connection()->keepsName());
	CHECK(session.shownName() == QStringLiteral("NUCLEO-H7S3L8") && program.sign() == QStringLiteral("1D003F0012\u20263333"));
	const auto folder = ux::DeviceFileTransfers(session.connection()).deviceFolderName();
	const auto before = program.told;
	CHECK(names().setName(Nucleo, QStringLiteral("Pump 3")).isEmpty());
	CHECK(program.told == before + 1 && session.shownName() == QStringLiteral("Pump 3") && program.sign().isEmpty());
	// The device says what it said, and its folder is called by that: a person's own name for it is nothing for one's colleagues.
	CHECK(session.deviceName() == QStringLiteral("NUCLEO-H7S3L8") && session.device().value(QStringLiteral("name")) == QStringLiteral("NUCLEO-H7S3L8"));
	CHECK(ux::DeviceFileTransfers(session.connection()).deviceFolderName() == folder && folder == QStringLiteral("NUCLEO-H7S3L8 [%1]").arg(Nucleo));
	CHECK(session.provider()->deviceName() == QStringLiteral("Pump 3"));
	// Another one with the same name has the sign beside it, and so has this one then.
	CHECK(names().setName(Other, QStringLiteral("Pump 3")).isEmpty() && program.sign() == QStringLiteral("1D003F0012\u20263333"));
	CHECK(names().setName(Other, {}).isEmpty() && program.sign().isEmpty());
	// Away, and back: looked for by that name, and another program has given another one meanwhile.
	board.listener.disconnectClient();
	CHECK(await([&] { return !session.connected(); }));
	const auto line = QStringLiteral("Pump 3 on 127.0.0.1:%1").arg(board.listener.port());
	session.setReconnectInterval(60000);
	std::printf("  looking for \"%s\"\n", qPrintable(session.lookingFor()));
	CHECK(session.lookingFor() == line);
	session.close();
	session.setReconnectInterval(0);
	CHECK(put(list.path, QStringLiteral("{\"format\":1,\"names\":{\"%1\":{\"name\":\"Pump 7\"}}}").arg(Nucleo).toUtf8()));
	program.open(board.listener.port());
	std::printf("%s\n", qPrintable(program.log().join(QLatin1Char('\n'))));
	CHECK(session.shownName() == QStringLiteral("Pump 7") && program.log().first().contains(QStringLiteral("Connected to Pump 7")));
	CHECK(names().setName(Nucleo, {}).isEmpty() && session.shownName() == QStringLiteral("NUCLEO-H7S3L8"));
}

// One that keeps what it is called: that one, on every computer. And a board that learns to keep it.
void itsOwn()
{
	List list;
	CHECK(names().setName(Nucleo, QStringLiteral("Pump 3")).isEmpty());
	Device<Keeping> keeps(Nucleo, "Inverter 2");
	Program program;
	program.open(keeps.listener.port());
	CHECK(program.session.connection()->keepsName());
	CHECK(program.session.shownName() == QStringLiteral("Inverter 2") && program.sign().isEmpty());
	// Nobody takes the entry away but who renames the device.
	CHECK(names().name(Nucleo) == QStringLiteral("Pump 3"));
	program.close();
	Plain before(Nucleo, "Inverter");
	program.open(before.listener.port());
	CHECK(program.session.shownName() == QStringLiteral("Pump 3"));
}

// Without an ID there is no name, and a name is never who it is.
void neverTheDevice()
{
	List list;
	Plain nameless({}, "");
	Program program;
	program.open(nameless.listener.port());
	CHECK(program.session.shownName().isEmpty() && program.sign().isEmpty());
	program.close();
	CHECK(names().setName(Nucleo, QStringLiteral("Pump 3")).isEmpty() && names().setName(Other, QStringLiteral("Pump 3")).isEmpty());
	const ux::DeviceSaid one{.id = Nucleo, .name = QStringLiteral("NUCLEO-H7S3L8")}, other{.id = Other, .name = QStringLiteral("NUCLEO-H7S3L8")};
	CHECK(one.shown() == other.shown() && ux::sameDevice(one, other) == ux::SameDevice::No);
	const ux::DeviceSaid renamed{.id = Nucleo, .name = QStringLiteral("Something else")};
	CHECK(ux::sameDevice(one, renamed) == ux::SameDevice::Yes);
	// A name of the device's own may have anything in it: what stands beside it reads the right way.
	// A name whose letters go to the left, or that ends in a mark of theirs, does not take the first digits of the ID to its other side.
	CHECK(names().setName(Other, {}).isEmpty());
	const auto stands = [&](const QString& name) {
		const ux::DeviceSaid one{.id = Other, .name = name};
		return one.told() == names().calledAll({QVariantMap{{QStringLiteral("id"), Other}, {QStringLiteral("name"), name}, {QStringLiteral("keeps"), false}}}).value(0) ? one.told() : QString{};
	};
	const auto itsSign = ux::DeviceNames::shortId(Other);
	CHECK(stands(QStringLiteral("NUCLEO")) == QStringLiteral("NUCLEO ") + itsSign && stands(QStringLiteral("\u041D\u0430\u0441\u043E\u0441")) == QStringLiteral("\u041D\u0430\u0441\u043E\u0441 ") + itsSign);
	for (const auto& name : {QStringLiteral("\u0645\u0636\u062E\u0629"), QStringLiteral("\u05DE\u05E9\u05D0\u05D1\u05D4 3"), QStringLiteral("Pump\u200F")})
		CHECK(stands(name) == name + QStringLiteral("\u200E ") + itsSign);
	const ux::DeviceSaid turned{.id = Other, .name = QStringLiteral("Pump \u202E9"), .keeps = true};
	CHECK(names().setName(Other, {}).isEmpty() && turned.shown() == QStringLiteral("Pump 9"));
	// One that says an ID and no name is called by it, whole.
	const ux::DeviceSaid quiet{.id = QStringLiteral("3B005C001251333239353333")};
	CHECK(quiet.shown().isEmpty() && quiet.words() == quiet.id && quiet.sign().isEmpty());
}
} // namespace

int main(int argc, char** argv)
{
	qInstallMessageHandler(messages);
	QGuiApplication application(argc, argv);
	const auto arguments = application.arguments();
	if (arguments.value(1) == QStringLiteral("--writes"))
		return writes(arguments.value(2));
	return run("Device names", arguments.value(1), {
	    {"not-mine", notMine}, {"sign", theSign}, {"one-list", oneList}, {"refused", refused}, {"not-now", notNow}, {"two-writers", twoWriters},
	    {"called-here", calledHere}, {"its-own", itsOwn}, {"never-the-device", neverTheDevice}});
}
