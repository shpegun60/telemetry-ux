// The log of a TelemetrySession over a device: what is in it by itself, how writes and calls end in it, what is said of a
// connection that is lost and made again, what a program adds, its own problems, and what it is told
// when it writes one wrongly. Each scenario by its name in a process of its own. MIT.
#include "Checks.hpp"
#include <Telemetry/Program.hpp>
#include <Telemetry/TelemetryCall.hpp>
#include <Telemetry/TelemetryField.hpp>
#include <Telemetry/TelemetryProblem.hpp>
#include <Telemetry/UX/DynamicConfiguratorProvider.hpp>
#include <Telemetry/UX/QtConnectionBinding.hpp>
#include <Telemetry/UX/StatusWords.hpp>
#include <integration/qt/DeviceListener.hpp>
#include <integration/tcp/DeviceServer.hpp>
#include <integration/telemetry/v3/IdentityFile.hpp>
#include <telemetry/Telemetry.hpp>
#include <QtCore/QFile>
#include <QtCore/QMetaMethod>
#include <QtCore/QTemporaryDir>
#include <QtCore/QThread>
#include <QtGui/QGuiApplication>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlEngine>
#include <QtQuickControls2/QQuickStyle>
#include <atomic>
#include <functional>
#include <thread>
#include <type_traits>
#include <utility>

namespace ux = telemetry::ux;
namespace qt = telemetry::integration::qt;
namespace tcp = telemetry::integration::tcp;
using checks::await;
using logs::has;
using logs::lines;

namespace {
std::atomic<bool> atNight = false;
std::atomic<int> restartTakes = 0;
float temperature = 21.4F, limit = 22, fan = 1;

telemetry::WriteResult accept(const float& asked) noexcept
{
	return asked >= 5 && asked <= (atNight ? 24 : 30) ? telemetry::WriteResult::Applied : telemetry::WriteResult::InvalidValue;
}

telemetry::CommandResult restart() noexcept
{
	std::this_thread::sleep_for(std::chrono::milliseconds(restartTakes.load()));
	return telemetry::CommandResult::Executed;
}

telemetry::CommandResult beep() noexcept
{
	return telemetry::CommandResult::Accepted;
}

// These have run: how often, whatever they answer.
std::atomic<int> ran = 0;
telemetry::CommandResult breaks() noexcept
{
	++ran;
	return telemetry::CommandResult::Failed;
}
// An answer that is none: the router says "internal error" of what has run.
telemetry::CommandResult stray() noexcept
{
	++ran;
	return static_cast<telemetry::CommandResult>(99);
}
telemetry::WriteResult strayWrite(const float&) noexcept
{
	++ran;
	return static_cast<telemetry::WriteResult>(99);
}
float odd = 1;

struct Two {
	float a = 0, b = 0;
};
struct One {
	float mean = 0;
};
One average(const Two& of) noexcept
{
	return {(of.a + of.b) / 2};
}

constexpr telemetry::Model model{
    telemetry::group("room", telemetry::field("Temperature", std::cref(temperature)).unit("\u00b0C"),
                     telemetry::field("Limit", limit, &accept).unit("\u00b0C").range(5, 30), telemetry::field("Fan", std::cref(fan)),
                     telemetry::field("Odd", odd, &strayWrite)),
    telemetry::group("system", telemetry::command<&restart>("Restart"), telemetry::service<&average>("Average"), telemetry::command<&beep>("Beep"),
                     telemetry::command<&breaks>("Breaks"), telemetry::command<&stray>("Stray"))};

struct Served {
	resource::telemetry::v3::IdentityFile identity;
	tcp::DeviceServer<model, {.rxBytes = 4096, .txBytes = 8192, .files = 1, .pushFields = 8, .partOfModel = true}> server{
	    resource::file(telemetry::protocol::identity::path, identity)};
	qt::DeviceListener listener{server};
};
} // namespace

struct logs::Device::Impl {
	QThread thread;
	QObject there;
	std::unique_ptr<Served> served;
	quint16 port = 0;
};

logs::Device::Device(const char* name, quint16 port) : impl_(std::make_unique<Impl>())
{
	atNight = false;
	restartTakes = 0;
	limit = 22;
	temperature = 21.4F;
	impl_->there.moveToThread(&impl_->thread);
	impl_->thread.start();
	bool good = false;
	QMetaObject::invokeMethod(&impl_->there, [&] {
		impl_->served = std::make_unique<Served>();
		good = (!*name || impl_->served->identity.set("L-0001", name, "Test device", "1.0")) && impl_->served->listener.listen(port);
		impl_->port = quint16(impl_->served->listener.port());
	}, Qt::BlockingQueuedConnection);
	CHECK(good);
}

void logs::Device::gone()
{
	if (impl_->served)
		QMetaObject::invokeMethod(&impl_->there, [this] { impl_->served.reset(); }, Qt::BlockingQueuedConnection);
}

logs::Device::~Device()
{
	gone();
	impl_->thread.quit();
	impl_->thread.wait();
}

quint16 logs::Device::port() const
{
	return impl_->port;
}

void logs::Device::night(bool on)
{
	atNight = on;
}

void logs::Device::heat(float degrees)
{
	temperature = degrees;
}

void logs::Device::takes(int milliseconds)
{
	restartTakes = milliseconds;
}

QStringList logs::lines(ux::TelemetryLog* log)
{
	QStringList out;
	for (int row = 0; row < log->lines()->count(); ++row) {
		const auto at = log->lines()->index(row);
		out << at.data(ux::LogModel::SourceRole).toString() + QStringLiteral("  ") + at.data(ux::LogModel::LineRole).toString();
	}
	return out;
}

bool logs::has(ux::TelemetryLog* log, const QString& part)
{
	const auto all = lines(log);
	return std::any_of(all.cbegin(), all.cend(), [&part](const QString& each) { return each.contains(part); });
}

namespace {
void tell(ux::TelemetryLog* log)
{
	const auto all = lines(log);
	for (auto each = all.crbegin(); each != all.crend(); ++each)
		std::printf("    %s\n", qPrintable(*each));
}

const QString key = QStringLiteral("session.connection");

// One line for a connection, with the name once it is known, and one for its end.
void life()
{
	logs::Device device;
	ux::TelemetrySession session;
	session.setPort(device.port());
	auto* log = session.log();
	CHECK(log && log->lines()->count() == 0 && log->problems()->count() == 0);
	CHECK(session.open() && await([&] { return !session.deviceName().isEmpty(); }));
	CHECK(await([&] { return has(log, QStringLiteral("Connected to Thermostat")); }));
	const auto where = QStringLiteral("Connection  Connecting to 127.0.0.1:%1…").arg(device.port());
	CHECK(lines(log) == QStringList({QStringLiteral("Connection  Connected to Thermostat"), where}) && log->lines()->device() == QStringLiteral("Thermostat"));
	session.close();
	CHECK(await([&] { return !session.connected() && log->lines()->count() == 3; }));
	CHECK(lines(log).front() == QStringLiteral("Connection  Disconnected") && log->problems()->count() == 0);
	// An address that names nothing is said as well as shown.
	session.setHost(QStringLiteral(" "));
	CHECK(!session.open() && await([&] { return log->lines()->count() == 4; }));
	CHECK(lines(log).front() == QStringLiteral("Connection  No device address is given.") && log->lines()->errorCount() == 1);
	// One that has no name is connected all the same.
	logs::Device silent("");
	ux::TelemetrySession other;
	other.setPort(silent.port());
	CHECK(other.open() && await([&] { return other.connected(); }));
	CHECK(await([&] { return has(other.log(), QStringLiteral("Connection  Connected")); }) && !has(other.log(), QStringLiteral("Connected to")));
	other.close();
	CHECK(await([&] { return !other.connected(); }));
}

// Lost and looked for: a problem with its reason and how often it is tried, one line for the loss and one for the
// return, whatever the number of attempts. The reason stays while an attempt runs (F11).
void lost()
{
	auto device = std::make_unique<logs::Device>();
	const auto port = device->port();
	ux::TelemetrySession session;
	session.setPort(port);
	session.setReconnectInterval(100);
	auto* log = session.log();
	auto* problems = log->problems();
	CHECK(session.open() && await([&] { return has(log, QStringLiteral("Connected to Thermostat")); }));
	const int before = log->lines()->count();
	unsigned attempts = 0;
	QStringList said;
	QObject::connect(&session, &ux::TelemetrySession::stateChanged, &session, [&] { attempts += session.connecting(); });
	QObject::connect(problems, &ux::ProblemsModel::changed, &session, [&] {
		const auto text = problems->first().value(QStringLiteral("text")).toString();
		if (said.isEmpty() || said.back() != text)
			said << text;
	});
	device->gone();
	CHECK(await([&] { return attempts >= 3; }, 30000));
	std::printf("  %u attempts, said: %s\n", attempts, qPrintable(said.join(QStringLiteral(" | "))));
	CHECK(problems->has(key) && problems->errorCount() == 1);
	for (const auto& each : std::as_const(said))
		CHECK(each.endsWith(QStringLiteral("Trying again every 0.1 s.")) && !each.contains(QStringLiteral("Connection dropped")));
	CHECK(said.size() <= 2 && log->lines()->count() == before + 1 && !problems->first().value(QStringLiteral("fix")).toBool());
	// Nobody tries any more: it says so, and the problem goes with it.
	session.close();
	CHECK(await([&] { return problems->count() == 0; }) && await([&] { return has(log, QStringLiteral("Connection  Connecting was cancelled")); }));
	tell(log);
	CHECK(!has(log, QStringLiteral("Resolved")));
	// Not by itself: the problem has the link, and that connects.
	session.setReconnectInterval(0);
	CHECK(session.open() && await([&] { return problems->has(key); }, 30000));
	CHECK(problems->first().value(QStringLiteral("fix")) == QStringLiteral("Connect again") && !problems->first().value(QStringLiteral("text")).toString().contains(QStringLiteral("Trying")));
	const auto first = problems->lineOf(key);
	CHECK(first && log->lines()->rowOf(first) >= 0);
	// Pressed in vain: the log says that too.
	const int errors = log->lines()->errorCount();
	problems->fix(key);
	CHECK(session.connecting() && problems->has(key));
	CHECK(await([&] { return log->lines()->errorCount() == errors + 1; }, 30000) && problems->count() == 1 && !session.connecting());
	device = std::make_unique<logs::Device>("Thermostat", port);
	problems->fix(key);
	CHECK(await([&] { return session.connected() && !session.deviceName().isEmpty(); }));
	CHECK(await([&] { return lines(log).front() == QStringLiteral("Connection  Connected to Thermostat"); }) && problems->count() == 0);
	tell(log);
	CHECK(!has(log, QStringLiteral("Resolved")));
	session.close();
	CHECK(await([&] { return !session.connected(); }));
}

void writes()
{
	logs::Device device;
	ux::TelemetrySession session;
	session.setPort(device.port());
	session.setAllowChanges(true);
	auto* log = session.log();
	ux::TelemetryField field, fan;
	field.setPath(QStringLiteral("room/Limit"));
	fan.setPath(QStringLiteral("room/Fan"));
	field.setSession(&session);
	fan.setSession(&session);
	QTest::qWait(20);
	// No device: the caller is told, and the log knows of the connection already.
	CHECK(!field.write(20));
	CHECK(session.open() && await([&] { return field.available() && has(log, QStringLiteral("Connected to")); }));
	const int before = log->lines()->count();
	std::vector<QVariantMap> told;
	QObject::connect(log, &ux::TelemetryLog::added, log, [&](const QVariantMap& each) { told.push_back(each); });
	const auto line = [&] { return lines(log).front(); };
	const auto written = [&](double value) {
		CHECK(field.write(value) && await([&] { return !field.writing(); }));
		QTest::qWait(1);
	};
	written(23.5);
	CHECK(line() == QStringLiteral("Field  room/Limit = 23.5  written") && log->lines()->count() == before + 1);
	// A slider that moves: one line, the last value.
	for (int each = 0; each < 8; ++each)
		written(20 + each);
	CHECK(log->lines()->count() == before + 1 && line().startsWith(QStringLiteral("Field  room/Limit = 27  written 9 times, last at ")));
	// The device refuses: a line each, with what it holds.
	logs::Device::night(true);
	written(28);
	CHECK(await([&] { return line().endsWith(QStringLiteral("it holds 27")); }));
	CHECK(line() == QStringLiteral("Field  room/Limit = 28  refused · the device does not take this value · it holds 27"));
	written(28);
	CHECK(await([&] { return line().endsWith(QStringLiteral("it holds 27")); }) && log->lines()->count() == before + 3 && log->lines()->errorCount() == 2);
	// Refused here, before anything is sent: it is the program's own slip, and said.
	CHECK(!field.write(QStringLiteral("warm")) && await([&] { return log->lines()->count() == before + 4; }));
	CHECK(line().startsWith(QStringLiteral("Field  room/Limit = warm  not sent · ")));
	CHECK(!fan.write(2) && await([&] { return log->lines()->count() == before + 5; }));
	CHECK(line() == QStringLiteral("Field  room/Fan = 2  not sent · room/Fan is read-only"));
	session.setAllowChanges(false);
	CHECK(!field.write(20) && await([&] { return log->lines()->count() == before + 6; }));
	CHECK(line() == QStringLiteral("Field  room/Limit = 20  not sent · this program does not change the device"));
	tell(log);
	// Each event once, a later word on it not again.
	CHECK(told.size() == 9 + 2 + 3 && told.front().value(QStringLiteral("path")) == QStringLiteral("room/Limit") &&
	      told.front().value(QStringLiteral("values")) == QStringLiteral("= 23.5") && told.front().value(QStringLiteral("kind")) == QStringLiteral("value"));
	session.close();
	CHECK(await([&] { return !session.connected(); }));
}

void calls()
{
	logs::Device device;
	ux::TelemetrySession session;
	session.setPort(device.port());
	session.setAllowChanges(true);
	auto* log = session.log();
	ux::TelemetryCommand restart, beep;
	ux::TelemetryService average;
	restart.setPath(QStringLiteral("system/Restart"));
	beep.setPath(QStringLiteral("system/Beep"));
	average.setPath(QStringLiteral("system/Average"));
	for (ux::SessionElement* each : std::initializer_list<ux::SessionElement*>{&restart, &beep, &average})
		each->setSession(&session);
	CHECK(session.open() && await([&] { return restart.available() && has(log, QStringLiteral("Connected to")); }));
	const int before = log->lines()->count();
	const auto line = [&] { return lines(log).front(); };
	const auto lineOf = [&](int more) { return await([&] { return log->lines()->count() == before + more; }); };
	CHECK(restart.execute() && lineOf(1) && line() == QStringLiteral("Command  system/Restart  executed"));
	CHECK(average.call(QVariantMap{{QStringLiteral("a"), 2}, {QStringLiteral("b"), 3.5}}) && lineOf(2));
	std::printf("  %s\n", qPrintable(line()));
	CHECK(line().startsWith(QStringLiteral("Service  system/Average (2, 3.5) → 2.75  called · ")) && line().endsWith(QStringLiteral(" ms")));
	CHECK(beep.execute() && lineOf(3) && line() == QStringLiteral("Command  system/Beep  accepted · not confirmed finished"));
	CHECK(!average.call(QVariantMap{{QStringLiteral("a"), 2}}) && lineOf(4) && line().startsWith(QStringLiteral("Service  system/Average  not sent · ")));
	// One that takes its time: there from the first second on, its end in the same line.
	logs::Device::takes(1600);
	CHECK(await([&] { return !average.busy(); }) && restart.execute());
	CHECK(!restart.execute() && lineOf(5) && line() == QStringLiteral("Command  system/Restart  not sent · the previous call is still on its way"));
	CHECK(lineOf(6) && line() == QStringLiteral("Command  system/Restart  executing…"));
	CHECK(await([&] { return !restart.busy(); }) && await([&] { return !line().endsWith(QStringLiteral("…")); }));
	std::printf("  %s\n", qPrintable(line()));
	CHECK(line().startsWith(QStringLiteral("Command  system/Restart  executed · 1.")) && line().endsWith(QStringLiteral(" s")) && log->lines()->count() == before + 6);
	// Given another path while it is on its way: nobody will hear its end, and no line waits for it.
	CHECK(restart.execute() && lineOf(7) && line().endsWith(QStringLiteral("executing…")));
	restart.setPath(QStringLiteral("system/Beep"));
	CHECK(await([&] { return line() == QStringLiteral("Command  system/Restart  not known · nobody waited for the answer · 1.0 s") ||
	                         line().startsWith(QStringLiteral("Command  system/Restart  not known · nobody waited for the answer · 1.")); }));
	// The connection ends under one: it may have run.
	restart.setPath(QStringLiteral("system/Restart"));
	QTest::qWait(1800); // the device is still at the one before, and does one at a time
	CHECK(restart.available() && restart.execute());
	QTest::qWait(50);
	session.connection()->disconnect();
	CHECK(await([&] { return has(log, QStringLiteral("system/Restart  not confirmed · the reply was lost, and it may have run")); }));
	tell(log);
}

// "refused" is what a person asks again: it is said only of what the device did not do. What ran and failed is said so, and
// what may have run is a doubt, in the elements' lines, in those of the panels and in a Batch's.
void ranThere()
{
	logs::Device device;
	ux::TelemetrySession session;
	session.setPort(device.port());
	session.setAllowChanges(true);
	auto* log = session.log();
	auto* provider = session.provider();
	ux::TelemetryCommand breaks, stray;
	ux::TelemetryField odd;
	breaks.setPath(QStringLiteral("system/Breaks"));
	stray.setPath(QStringLiteral("system/Stray"));
	odd.setPath(QStringLiteral("room/Odd"));
	for (ux::SessionElement* each : std::initializer_list<ux::SessionElement*>{&breaks, &stray, &odd})
		each->setSession(&session);
	CHECK(session.open() && await([&] { return breaks.available() && odd.available() && has(log, QStringLiteral("Connected to")); }));
	const auto severity = [&] { return log->lines()->index(0).data(ux::LogModel::SeverityRole).toInt(); };
	const auto newest = [&](const char* words) {
		const bool good = await([&] { return lines(log).front().startsWith(QString::fromUtf8(words)); }, 3000);
		if (!good)
			std::printf("  %s\n", qPrintable(lines(log).front()));
		return good;
	};
	ran = 0;
	CHECK(breaks.execute() && newest("Command  system/Breaks  failed on the device") && ran == 1 && severity() == int(ux::Severity::Error));
	CHECK(breaks.outcome() == ux::Outcome::Refused && breaks.outcomeText() == QStringLiteral("it failed on the device"));
	CHECK(stray.execute() && newest("Command  system/Stray  not confirmed · the device reported an internal error, and it may have run") && ran == 2 &&
	      severity() == int(ux::Severity::Warning));
	CHECK(stray.outcome() == ux::Outcome::Unknown && stray.outcomeText() == QStringLiteral("the device reported an internal error, and it may have run"));
	CHECK(odd.write(5) && newest("Field  room/Odd = 5  not confirmed · the device reported an internal error; it may have been written") && ran == 3 && severity() == int(ux::Severity::Warning));
	CHECK(await([&] { return odd.writeOutcome() == ux::Outcome::Unknown; }) && odd.writeOutcomeText().endsWith(QStringLiteral("; it may have been written")));
	// The panels: Details and a Watchlist row.
	provider->setAllowMutations(true);
	const auto execute = [&](const char* path) {
		return provider->selectEndpoint(checks::endpoint(provider->endpoints(), QString::fromLatin1(path))) && await([&] { return provider->canExecute(); }) && provider->executeCommand();
	};
	int count = log->lines()->count();
	CHECK(execute("system/Breaks") && await([&] { return log->lines()->count() == count + 1; }) && newest("Command  system/Breaks  failed on the device"));
	CHECK(execute("system/Stray") && await([&] { return log->lines()->count() == count + 2; }) && newest("Command  system/Stray  not confirmed · the device reported an internal error, and it may have run"));
	CHECK(provider->detailsStatus().value(QStringLiteral("text")).toString().startsWith(QStringLiteral("Execute not confirmed ")) && provider->detailsStatus().value(QStringLiteral("warning")).toBool());
	CHECK(provider->addWatchPaths({QStringLiteral("room/Odd")}).value(QStringLiteral("status")) == QStringLiteral("ok"));
	CHECK(await([&] { return provider->canWriteWatch(); }) && provider->writeWatch(0, QStringLiteral("7")) && newest("Field  room/Odd = 7  not confirmed · the device reported an internal error; it may have been written"));
	CHECK(provider->watchWriteOutcome().startsWith(QStringLiteral("Write not confirmed ")));
	// A Batch.
	CHECK(provider->addBatchPaths({QStringLiteral("system/Breaks"), QStringLiteral("system/Stray"), QStringLiteral("room/Fan")}).value(QStringLiteral("status")) == QStringLiteral("ok"));
	CHECK(await([&] { return provider->canExecuteBatch(); }) && provider->executeBatch() && newest("Batch  1 of 3 done · 1 failed · 1 not confirmed"));
	const auto each = log->lines()->index(0).data(ux::LogModel::DetailRole).toString().split(QLatin1Char('\n'));
	CHECK(each.value(0) == QStringLiteral("system/Breaks  failed on the device") && each.value(1).startsWith(QStringLiteral("system/Stray  not confirmed · ")));
	tell(log);
	CHECK(!has(log, QStringLiteral("refused")) && ran == 8);
	// The device has answered each of them: nothing of it is without a reply, and nothing stands in Problems for that.
	CHECK(!has(log, QStringLiteral("had no reply")) && log->problems()->keys(QStringLiteral("lost:")).isEmpty());
	session.close();
	CHECK(await([&] { return !session.connected(); }));
}

// How each way of not being done is said, one table for the elements and the panels.
void notDone()
{
	namespace words = ux::status_words;
	using Op = telemetry::client::Operation;
	using S = telemetry::client::Status;
	const auto said = [](S status, Op operation, int dispatch = 0, int endpoint = 0) {
		return words::notDone(status, operation, std::uint8_t(dispatch), std::uint8_t(endpoint)).words;
	};
	// Waited its whole time in the queue: it never left, and the device was not asked.
	CHECK(said(S::Timeout, Op::Command) == QStringLiteral("not sent · it waited too long for the connection"));
	CHECK(said(S::Timeout, Op::FieldWrite) == QStringLiteral("not sent · it waited too long for the connection"));
	CHECK(said(S::Closed, Op::Service) == QStringLiteral("not sent · the connection was closed"));
	CHECK(said(S::OutcomeUnknown, Op::FieldWrite) == QStringLiteral("not confirmed · the reply was lost; it may have been written"));
	CHECK(said(S::Ok, Op::FieldWrite, 0, 3) == QStringLiteral("refused · the device does not take this value"));
	CHECK(said(S::Ok, Op::Service, 0, 4) == QStringLiteral("failed on the device"));
	CHECK(said(S::Ok, Op::Command, 7) == QStringLiteral("not confirmed · the device had too little memory for it, and it may have run"));
	CHECK(said(S::Ok, Op::Command, 5) == QStringLiteral("refused · the device could not read the request"));
	// A number of a device made later than this program: what it means nobody here knows, and so not either whether it was done.
	CHECK(said(S::Ok, Op::FieldWrite, 12) == QStringLiteral("not confirmed · the device reported an error this program does not know (number 12); it may have been written"));
	CHECK(said(S::Ok, Op::Command, 0, 9) == QStringLiteral("not confirmed · the device reported an error this program does not know (number 9), and it may have run"));
	for (const auto operation : {Op::FieldWrite, Op::Command, Op::Service})
		for (int dispatch = 1; dispatch < 13; ++dispatch)
			CHECK((words::notDone(S::Ok, operation, std::uint8_t(dispatch), 0).outcome == ux::Outcome::Unknown) == (dispatch != 4 && dispatch != 5 && dispatch != 9));
}

// Watched values past the device's range go with the device, and nobody says that they were put right; back in their
// range they are, two seconds later.
void ranges()
{
	logs::Device device;
	ux::TelemetrySession session;
	session.setPort(device.port());
	session.setReconnectInterval(300);
	auto* log = session.log();
	auto* provider = session.provider();
	const auto outside = [&] { return log->problems()->has(QStringLiteral("watch.range")); };
	const auto resolved = [&] { return lines(log).filter(QStringLiteral("Resolved: ")).size(); };
	limit = 35;
	session.setWatchPaths({QStringLiteral("room/Limit")});
	CHECK(session.open() && await([&] { return provider->connected() && provider->watchlist()->rowCount() == 1; }));
	provider->setWatchIntervalMs(50);
	provider->startWatch();
	CHECK(await(outside) && has(log, QStringLiteral("Watch  1 watched value is outside its device's range")));
	session.close();
	CHECK(await([&] { return !session.connected(); }) && await([&] { return !outside(); }, 500));
	QTest::qWait(2200);
	CHECK(resolved() == 0);
	// Lost, and tried again: the same.
	CHECK(session.open() && await([&] { return provider->connected(); }));
	provider->startWatch();
	CHECK(await(outside));
	session.connection()->disconnect();
	CHECK(await([&] { return !provider->connected(); }));
	QTest::qWait(1);
	CHECK(await([&] { return !outside() || provider->connected(); }, 500));
	CHECK(await([&] { return provider->connected(); }));
	provider->startWatch();
	CHECK(await(outside));
	QTest::qWait(2200);
	tell(log);
	CHECK(resolved() == 0 && outside());
	// Put right.
	limit = 25;
	CHECK(await([&] { return !outside(); }) && resolved() == 1);
	session.close();
	CHECK(await([&] { return !session.connected(); }));
}

void missing()
{
	logs::Device device;
	ux::TelemetrySession session;
	session.setPort(device.port());
	auto* log = session.log();
	auto* problems = log->problems();
	const auto key = QStringLiteral("session.missing");
	std::vector<std::unique_ptr<ux::TelemetryField>> fields;
	for (const auto* path : {"room/Humidity", "room/Dew", "zone/Pressure"}) {
		fields.push_back(std::make_unique<ux::TelemetryField>());
		fields.back()->setSession(&session);
		fields.back()->setPath(QString::fromLatin1(path));
	}
	CHECK(session.open() && await([&] { return problems->has(key); }));
	const auto first = problems->first();
	CHECK(first.value(QStringLiteral("text")) == QStringLiteral("3 values of this window are not on this device") &&
	      first.value(QStringLiteral("detail")) == QStringLiteral("room/Dew\nroom/Humidity\nzone/Pressure") &&
	      first.value(QStringLiteral("severity")).toInt() == ux::Severity::Warning);
	fields.resize(1);
	CHECK(await([&] { return problems->first().value(QStringLiteral("text")) == QStringLiteral("This device has no room/Humidity"); }) &&
	      problems->first().value(QStringLiteral("detail")).toString().isEmpty());
	fields.front()->setPath(QStringLiteral("room/Fan"));
	CHECK(await([&] { return problems->count() == 0; }) && has(log, QStringLiteral("Device  Resolved: This device has no room/Humidity")));
	// The device goes: nothing was put right, so nothing is said of it.
	fields.front()->setPath(QStringLiteral("room/Humidity"));
	CHECK(await([&] { return problems->has(key); }));
	const int resolved = int(lines(log).filter(QStringLiteral("Resolved")).size());
	session.close();
	CHECK(await([&] { return problems->count() == 0; }) && await([&] { return has(log, QStringLiteral("Disconnected")); }));
	QTest::qWait(50);
	CHECK(lines(log).filter(QStringLiteral("Resolved")).size() == resolved);
}

// What a program says itself, from C++ and from another thread.
void own()
{
	ux::TelemetryLog log;
	std::vector<QVariantMap> told;
	QObject::connect(&log, &ux::TelemetryLog::added, &log, [&](const QVariantMap& each) { told.push_back(each); });
	log.add(QStringLiteral("Pump started"));
	std::thread([&log] { log.warning(QStringLiteral("Slow answer"), QStringLiteral("Worker")); }).join();
	log.error(QStringLiteral("It failed:\nno power\n\nno fuse"));
	log.add(QString(10000, QLatin1Char('x')));
	CHECK(await([&] { return log.lines()->count() == 4; }) && told.size() == 4);
	CHECK(lines(&log).mid(1) == QStringList({QStringLiteral("Program  It failed:"), QStringLiteral("Worker  Slow answer"), QStringLiteral("Program  Pump started")}));
	CHECK(log.lines()->index(1).data(ux::LogModel::DetailRole) == QStringLiteral("no power\nno fuse") && log.lines()->errorCount() == 1);
	CHECK(log.lines()->index(0).data(ux::LogModel::TextRole).toString().size() == 4097);
	CHECK(told[1].value(QStringLiteral("severity")).toInt() == int(ux::Level::Warning) && told[1].value(QStringLiteral("source")) == QStringLiteral("Worker") &&
	      told[1].value(QStringLiteral("timeText")).toString().size() == 8);
}

// Two providers of one session, whose operations have the same numbers of their own (F8).
void providers()
{
	logs::Device device;
	ux::TelemetrySession session;
	session.setPort(device.port());
	session.setAllowChanges(true);
	auto* log = session.log();
	std::vector<ux::DynamicConfiguratorProvider*> both{session.provider(), session.newProvider()};
	CHECK(session.open() && await([&] { return has(log, QStringLiteral("Connected to")); }));
	const int before = log->lines()->count();
	for (auto* provider : both) {
		provider->setAllowMutations(true);
		CHECK(provider->selectEndpoint(checks::endpoint(provider->endpoints(), QStringLiteral("system/Restart"))));
		CHECK(await([&] { return provider->canExecute(); }));
		CHECK(provider->executeCommand());
		CHECK(await([&] { return provider->canExecute(); }));
	}
	CHECK(await([&] { return log->lines()->count() == before + 2; }));
	tell(log);
	CHECK(lines(log).filter(QStringLiteral("Command  system/Restart  executed")).size() == 2);
	session.close();
	CHECK(await([&] { return !session.connected(); }));
}

// A run of the Batch is one line, as bad as its worst item, with every item in its list (F1); one that only reads is
// none. Under way it stands there from the first second on, and a connection that ends under it ends the line.
void batch()
{
	logs::Device device;
	ux::TelemetrySession session;
	session.setPort(device.port());
	session.setAllowChanges(true);
	auto* log = session.log();
	auto* provider = session.provider();
	CHECK(session.open() && await([&] { return has(log, QStringLiteral("Connected to")); }));
	provider->setAllowMutations(true);
	const int before = log->lines()->count();
	QList<QVariantMap> told;
	QObject::connect(provider, &ux::DynamicConfiguratorProvider::batchOutcome, provider, [&told](const QVariantMap& each) { told << each; });
	int single = 0;
	QObject::connect(provider, &ux::DynamicConfiguratorProvider::operationOutcome, provider, [&single] { ++single; });
	const auto run = [&](const QStringList& items, int from = 0) {
		if (!items.isEmpty()) {
			(void)provider->clearBatch();
			CHECK(provider->addBatchPaths(items).value(QStringLiteral("status")) == QStringLiteral("ok"));
		}
		CHECK(await([&] { return provider->canExecuteBatchFrom(from); }) && provider->executeBatchFrom(from));
	};
	const auto newest = [&] { return log->lines()->index(0); };
	const auto ended = [&](int more) {
		const bool good = await([&] { return !provider->batchPending() && log->lines()->count() == before + more; });
		std::printf("  %s\n%s\n", qPrintable(lines(log).front()), qPrintable(newest().data(ux::LogModel::DetailRole).toString()));
		return good;
	};
	run({QStringLiteral("room/Temperature"), QStringLiteral("room/Fan")});
	CHECK(await([&] { return !provider->batchPending(); }));
	QTest::qWait(50);
	CHECK(told.isEmpty() && log->lines()->count() == before);

	run({QStringLiteral("room/Limit = 24"), QStringLiteral("system/Restart"), QStringLiteral("system/Average a=2 b=3.5"), QStringLiteral("room/Temperature")});
	CHECK(ended(1) && lines(log).front() == QStringLiteral("Batch  4 of 4 done") && newest().data(ux::LogModel::SeverityRole) == int(ux::Severity::Info));
	CHECK(newest().data(ux::LogModel::DetailRole).toString() ==
	      QStringLiteral("room/Limit = 24  written\nsystem/Restart  executed\nsystem/Average a=2 b=3.5 → mean=2.75  called\nroom/Temperature  read 21.4"));
	CHECK(told.size() == 2 && told.front().value(QStringLiteral("result")) == int(ux::Outcome::None) && told.front().value(QStringLiteral("text")) == QStringLiteral("sending 4 items…") &&
	      told.back().value(QStringLiteral("key")) == told.front().value(QStringLiteral("key")));

	// The device's own answer: within the range, and at night it takes no more than 24.
	logs::Device::night(true);
	run({QStringLiteral("room/Limit = 28"), QStringLiteral("system/Restart"), QStringLiteral("system/Beep")});
	CHECK(ended(2) && lines(log).front() == QStringLiteral("Batch  2 of 3 done · 1 accepted, not confirmed finished · 1 refused") &&
	      newest().data(ux::LogModel::SeverityRole) == int(ux::Severity::Error));
	CHECK(newest().data(ux::LogModel::DetailRole).toString().startsWith(QStringLiteral("room/Limit = 28  refused · the device does not take this value")));
	// From an item further down: only what that run sent. A doubt is a warning.
	run({}, 1);
	CHECK(ended(3) && lines(log).front() == QStringLiteral("Batch  2 of 2 done · 1 accepted, not confirmed finished") &&
	      newest().data(ux::LogModel::SeverityRole) == int(ux::Severity::Warning));

	// One that takes its time.
	logs::Device::takes(1500);
	run({QStringLiteral("system/Restart"), QStringLiteral("room/Limit = 20")});
	CHECK(await([&] { return log->lines()->count() == before + 4; }) && lines(log).front() == QStringLiteral("Batch  sending 2 items…"));
	CHECK(await([&] { return !lines(log).front().endsWith(QStringLiteral("…")); }));
	CHECK(ended(4) && lines(log).front().startsWith(QStringLiteral("Batch  2 of 2 done · 1.")) && lines(log).front().endsWith(QStringLiteral(" s")));

	// The connection ends under it.
	run({});
	QTest::qWait(50);
	session.connection()->disconnect();
	CHECK(await([&] { return has(log, QStringLiteral("Batch  0 of 2 done · 2 not confirmed")); }));
	for (int row = 0; row < log->lines()->count(); ++row)
		if (log->lines()->index(row).data(ux::LogModel::LineRole).toString().startsWith(QStringLiteral("0 of 2")))
			CHECK(log->lines()->index(row).data(ux::LogModel::DetailRole).toString().contains(QStringLiteral("room/Limit = 20  not confirmed · ")));
	tell(log);
	CHECK(single == 0 && !provider->batchPending());
}

// Who hears that a Batch begins may delete the provider it is of: nothing is told of it then.
void batchGone()
{
	logs::Device device;
	ux::TelemetrySession session;
	session.setPort(device.port());
	session.setAllowChanges(true);
	CHECK(session.open() && await([&] { return session.connected(); }));
	QPointer<ux::DynamicConfiguratorProvider> provider = session.newProvider();
	provider->setAllowMutations(true);
	CHECK(await([&] { return provider->connected(); }));
	CHECK(provider->addBatchPaths({QStringLiteral("system/Restart")}).value(QStringLiteral("status")) == QStringLiteral("ok") && await([&] { return provider->canExecuteBatch(); }));
	QObject::connect(provider, &ux::DynamicConfiguratorProvider::stateChanged, &session, [&provider] {
		if (provider && provider->batchPending())
			delete provider.data();
	});
	CHECK(provider->executeBatch() && !provider);
	QTest::qWait(100);
	CHECK(!has(session.log(), QStringLiteral("Batch")) && session.connected());
	session.close();
	CHECK(await([&] { return !session.connected(); }));
}

// A program with its connection, its provider and its log: a session over them writes what its elements do into that log,
// and neither the connection a second time nor what they lack.
void shared()
{
	static_assert(!std::is_constructible_v<ux::TelemetrySession, qt::ConnectionSession&, ux::QtConnectionBinding&, ux::DynamicConfiguratorProvider&, ux::TelemetryLog*>);
	static_assert(std::is_constructible_v<ux::TelemetrySession, qt::ConnectionSession&, ux::QtConnectionBinding&, ux::DynamicConfiguratorProvider&, std::nullptr_t>);
	logs::Device device;
	qt::ConnectionSession connection;
	ux::QtConnectionBinding binding{&connection};
	auto* provider = binding.createProvider();
	binding.setMutationsAllowed(true);
	ux::TelemetryLog log;
	log.follow(&connection);
	log.follow(provider);
	auto session = std::make_unique<ux::TelemetrySession>(connection, binding, *provider, log);
	auto second = std::make_unique<ux::TelemetrySession>(connection, binding, *provider, log);
	CHECK(session->log() == &log && second->log() == &log);
	ux::TelemetryField limits[2];
	ux::TelemetryCommand restarts[2];
	ux::TelemetryField absent;
	for (int each : {0, 1}) {
		limits[each].setSession(each ? second.get() : session.get());
		limits[each].setPath(QStringLiteral("room/Limit"));
		restarts[each].setSession(each ? second.get() : session.get());
		restarts[each].setPath(QStringLiteral("system/Restart"));
	}
	absent.setSession(session.get());
	absent.setPath(QStringLiteral("room/Gone"));
	CHECK(connection.connectTcpReference(QStringLiteral("127.0.0.1"), device.port()));
	CHECK(await([&] { return limits[0].available() && limits[1].available() && restarts[1].available(); }) &&
	      await([&] { return session->missing() == QStringList{QStringLiteral("room/Gone")}; }));
	QTest::qWait(50);
	// "Connected to" is the program's word here, and so is what is missing.
	CHECK(log.lines()->count() == 0 && log.problems()->count() == 0);
	// The first of each has the same number in both sessions.
	CHECK(limits[0].write(23) && await([&] { return log.lines()->count() == 1; }));
	CHECK(restarts[0].execute() && await([&] { return log.lines()->count() == 2; }));
	CHECK(restarts[1].execute() && await([&] { return log.lines()->count() == 3; }));
	CHECK(limits[1].write(24) && await([&] { return log.lines()->count() == 4; }));
	tell(&log);
	CHECK(lines(&log) == QStringList({QStringLiteral("Field  room/Limit = 24  written"), QStringLiteral("Command  system/Restart  executed"),
	                                  QStringLiteral("Command  system/Restart  executed"), QStringLiteral("Field  room/Limit = 23  written")}));
	device.gone();
	CHECK(await([&] { return log.problems()->count() == 1; }));
	QTest::qWait(50);
	tell(&log);
	CHECK(log.lines()->count() == 5 && lines(&log).front().startsWith(QStringLiteral("Connection  ")));
	// The log is the program's, and stays.
	for (auto* each : std::initializer_list<ux::SessionElement*>{&limits[0], &limits[1], &restarts[0], &restarts[1], &absent})
		each->setSession(nullptr);
	session.reset();
	second.reset();
	log.add(QStringLiteral("Still here"));
	CHECK(await([&] { return log.lines()->count() == 6; }));
}

// Whoever hears the log or the problems may end the session there, at whatever moment of its life.
void worst()
{
	int acted = 0;
	for (int kind = 0; kind < 4; ++kind)
		for (int coming = 1; coming <= 9; ++coming) {
			logs::Device device;
			auto session = std::make_unique<ux::TelemetrySession>();
			const QPointer<ux::TelemetrySession> alive(session.get());
			session->setPort(device.port());
			session->setAllowChanges(true);
			session->setReconnectInterval(20);
			ux::TelemetryField field, lacking;
			ux::TelemetryCommand restart;
			field.setPath(QStringLiteral("room/Limit"));
			lacking.setPath(QStringLiteral("room/Humidity"));
			restart.setPath(QStringLiteral("system/Restart"));
			for (ux::SessionElement* each : std::initializer_list<ux::SessionElement*>{&field, &lacking, &restart})
				each->setSession(session.get());
			int left = coming;
			const auto hear = [&] {
				if (left > 0 && --left == 0)
					session.reset();
			};
			if (kind == 0)
				QObject::connect(session->log(), &ux::TelemetryLog::added, session->log(), hear);
			else if (kind == 1)
				QObject::connect(session->log()->problems(), &ux::ProblemsModel::changed, session->log(), hear);
			else if (kind == 2)
				QObject::connect(session->log()->lines(), &ux::LogModel::lastChanged, session->log(), hear);
			else
				QObject::connect(session->log()->lines(), &ux::LogModel::deviceChanged, session->log(), hear);
			(void)session->open();
			(void)await([&] { return !alive || field.available(); });
			for (int round = 0; alive && round < 3; ++round) {
				logs::Device::night(round == 1);
				(void)field.write(round == 1 ? 29 : 20 + round);
				if (alive)
					(void)restart.execute();
				(void)await([&] { return !alive || (!field.writing() && !restart.busy()); });
			}
			device.gone();
			(void)await([&] { return !alive || session->log()->problems()->has(key); });
			if (alive)
				session->close();
			(void)await([&] { return !alive; }, 60);
			acted += !alive;
		}
	std::printf("  the session was ended from %d of 36 handlers\n", acted);
	CHECK(acted >= 15);
}

struct Script {
	QQmlEngine engine;
	QStringList warned;
	std::unique_ptr<QObject> root;

	explicit Script(const QString& body)
	{
		QObject::connect(&engine, &QQmlEngine::warnings, &engine, [this](const QList<QQmlError>& all) {
			for (const auto& each : all)
				warned << each.toString();
		});
		engine.setOutputWarningsToStandardError(false);
		QQmlComponent component(&engine);
		component.setData((QStringLiteral("import QtQuick\nimport Telemetry\nItem {\n    id: root\n    property TelemetryLog log: TelemetryLog {}\n") + body +
		                   QStringLiteral("\n}\n"))
		                      .toUtf8(),
		                  QUrl(QStringLiteral("file:///Own.qml")));
		if (component.isReady())
			root.reset(component.create());
		if (!root)
			warned << component.errorString();
		QTest::qWait(1);
	}
	ux::TelemetryLog* log() const { return root ? root->property("log").value<ux::TelemetryLog*>() : nullptr; }
	void set(const char* name, const QVariant& value) const { root->setProperty(name, value); }
};

// A problem of the program's own: there while its condition holds, with words that follow, its link, and its end
// after a while.
void problem()
{
	Script own(QStringLiteral(R"(
    property real heat: 20
    property int pressed: 0
    property int went: 0
    TelemetryProblem {
        log: root.log; key: "hot"; severity: Telemetry.Error; source: "Room"; hold: 150
        when: root.heat > 28
        text: "Too hot: " + root.heat
        fixText: "Lower the limit"
        onFix: ++root.pressed
        onGoTo: ++root.went
    }
    TelemetryProblem { log: root.log; when: root.heat > 100; text: "Fire"; fixText: "" })"));
	CHECK(own.root && own.warned.isEmpty());
	auto* log = own.log();
	auto* problems = log->problems();
	CHECK(problems->count() == 0 && own.root->property("pressed").toInt() == 0);
	own.set("heat", 31.5);
	CHECK(await([&] { return problems->count() == 1; }));
	// `when` and `text` follow one value: the first words are those of now.
	CHECK(lines(log) == QStringList{QStringLiteral("Room  Too hot: 31.5")});
	auto first = problems->first();
	CHECK(first.value(QStringLiteral("fix")) == QStringLiteral("Lower the limit") && first.value(QStringLiteral("place")).toBool() &&
	      first.value(QStringLiteral("severity")).toInt() == ux::Severity::Error && first.value(QStringLiteral("key")) == QStringLiteral("hot"));
	CHECK(own.root->property("pressed").toInt() == 0);
	problems->fix(QStringLiteral("hot"));
	problems->goTo(QStringLiteral("hot"));
	CHECK(own.root->property("pressed").toInt() == 1 && own.root->property("went").toInt() == 1);
	const auto since = first.value(QStringLiteral("since"));
	own.set("heat", 32);
	CHECK(await([&] { return problems->first().value(QStringLiteral("text")) == QStringLiteral("Too hot: 32"); }));
	// A value at its limit: one problem, one beginning.
	for (int each = 0; each < 6; ++each) {
		own.set("heat", each % 2 ? 29 : 27);
		QTest::qWait(20);
	}
	CHECK(problems->count() == 1 && log->lines()->count() == 1 && problems->first().value(QStringLiteral("since")) == since);
	own.set("heat", 20);
	QTest::qWait(60);
	CHECK(problems->count() == 1);
	CHECK(await([&] { return problems->count() == 0; }) && lines(log).front() == QStringLiteral("Room  Resolved: Too hot: 29"));
	// The page it is on goes, and it with it.
	own.set("heat", 40);
	CHECK(await([&] { return problems->count() == 1; }));
	ux::TelemetryProblem gone;
	gone.setLog(log);
	gone.setText(QStringLiteral("In C++"));
	gone.setWhen(true);
	CHECK(await([&] { return problems->count() == 2; }) && problems->index(1).data(ux::ProblemsModel::SourceRole) == QStringLiteral("Program") &&
	      problems->index(1).data(ux::ProblemsModel::FixRole).toString().isEmpty() && !problems->index(1).data(ux::ProblemsModel::PlaceRole).toBool());
	gone.setLog(nullptr);
	CHECK(problems->count() == 1);
	CHECK(own.warned.isEmpty());
}

// The examples of doc/QmlElements.md that no window of the panels has: every event heard, and the whole log written
// as the program ends, what was said in its last moment too.
void goodbye()
{
	QTemporaryDir folder;
	const auto file = folder.filePath(QStringLiteral("today.txt"));
	{
		Script own(QStringLiteral(R"(
    TelemetrySession { id: dev }
    property string heard: "none"
    Connections { target: dev.log; function onAdded(line) { if (line.severity === Telemetry.Error) root.heard = line.timeText + "  " + line.line } }
    ListView { model: dev.log.lines; height: 100; delegate: Text { required property string timeText; required property string line; text: timeText + line } }
    ListView { model: LogFilterModel { log: dev.log.lines; text: "dry pump"; minimumSeverity: Telemetry.Warning } height: 100; delegate: Text { objectName: "found"; required property string line; text: line } }
    Component.onCompleted: { dev.log.add("Started"); dev.log.error("The pump runs dry", "Pump") }
    Component.onDestruction: { dev.log.add("Ended"); if (dev.log.lines.saveTo("%1") !== "") console.warn("not saved") })")
		               .arg(file));
		CHECK(await([&] { return own.root->property("heard").toString().endsWith(QStringLiteral("  The pump runs dry")); }));
		CHECK(own.warned.isEmpty());
	}
	// A program from before 1.7.0 whose own connection has a `log` already keeps that.
	{
		Script own(QStringLiteral("    property alias name: dev.log\n    TelemetrySession { id: dev; property string log: \"its own\" }"));
		CHECK(own.root && own.warned.isEmpty() && own.root->property("name") == QStringLiteral("its own"));
	}
	QFile saved(file);
	CHECK(saved.open(QIODevice::ReadOnly | QIODevice::Text));
	const auto text = QString::fromUtf8(saved.readAll());
	CHECK(text.count(QLatin1Char('\n')) == 3 && text.contains(QStringLiteral("  Info  Program  Started\n")) && text.endsWith(QStringLiteral("  Info  Program  Ended\n")));
}

// Hears one signal of a problem, and acts.
class Hearer : public QObject {
	Q_OBJECT
public:
	std::function<void()> act;
	Q_SLOT void hear()
	{
		if (act)
			std::exchange(act, nullptr)();
	}
};

// Whoever hears a problem of the program may destroy it, its log, or take the log away, at each of its signals.
void ended()
{
	int acted = 0, signals_ = 0;
	const auto& type = ux::TelemetryProblem::staticMetaObject;
	for (int each = QObject::staticMetaObject.methodCount(); each < type.methodCount(); ++each) {
		if (type.method(each).methodType() != QMetaMethod::Signal)
			continue;
		++signals_;
		for (int act = 0; act < 3; ++act) {
			auto log = std::make_unique<ux::TelemetryLog>();
			auto problem = std::make_unique<ux::TelemetryProblem>();
			const QPointer<ux::TelemetryProblem> alive(problem.get());
			Hearer hearer;
			hearer.act = [&] {
				++acted;
				if (act == 0)
					problem.reset();
				else if (act == 1)
					log.reset();
				else
					problem->setLog(nullptr);
			};
			CHECK(QObject::connect(problem.get(), type.method(each), &hearer, hearer.metaObject()->method(hearer.metaObject()->indexOfSlot("hear()"))));
			QObject::connect(problem.get(), &ux::TelemetryProblem::fix, &hearer, [] {});
			const std::vector<std::function<void()>> steps{
			    [&] { problem->setLog(log.get()); }, [&] { problem->setText(QStringLiteral("Hot")); }, [&] { problem->setSource(QStringLiteral("Room")); },
			    [&] { problem->setSeverity(ux::Level::Error); }, [&] { problem->setFixText(QStringLiteral("Mend")); }, [&] { problem->setHold(0); },
			    [&] { problem->setWhen(true); }, [&] { QTest::qWait(1); }, [&] { if (log) log->problems()->fix(problem->key()); },
			    [&] { if (log) log->problems()->goTo(problem->key()); }, [&] { problem->setKey(QStringLiteral("own")); }, [&] { QTest::qWait(1); },
			    [&] { problem->setWhen(false); }, [&] { QTest::qWait(5); }};
			for (const auto& step : steps)
				if (alive)
					step();
			// Gone with whatever it was.
			CHECK(!log || (log->problems()->count() == 0 && log->lines()->count() <= 6));
		}
	}
	std::printf("  %d signals, %d handlers acted\n", signals_, acted);
	CHECK(signals_ == 10 && acted == 30);
}

// What is written wrongly is said, with the file and the line, and does nothing by itself.
void slips()
{
	const auto said = [](const char* body, const char* words, int line, int millisecondsOf = 0) {
		Script own(QString::fromUtf8(body));
		QTest::qWait(millisecondsOf);
		const auto all = own.warned.join(QLatin1Char('\n'));
		const bool good = all.contains(QString::fromUtf8(words)) && all.contains(QStringLiteral("Own.qml:%1").arg(line));
		std::printf("  %s%s\n", good ? "" : "NOT AS WANTED: ", qPrintable(all));
		return good;
	};
	CHECK(said("    TelemetryProblem { when: true; text: \"Hot\" }", "this problem has no log, so nobody sees it. Write log: Device.log", 6));
	CHECK(said("    TelemetryProblem { log: root.log; onFix: root.x = 1 }", "onFix has no fixText", 6));
	CHECK(said("    TelemetryProblem { log: root.log; fixText: \"Mend\" }", "fixText has no onFix", 6));
	CHECK(said("    TelemetryProblem { log: root.log; severity: Telemetry.Info }", "a problem is Telemetry.Warning or Telemetry.Error", 6));
	CHECK(said("    TelemetryProblem { log: root.log; severity: Telemetry.Bad }", "Unable to assign [undefined]", 6));
	CHECK(said("    TelemetryProblem { log: root.log; key: \"a\"; when: true; text: \"1\" }\n    TelemetryProblem { log: root.log; key: \"a\"; when: true; text: \"2\" }",
	           "another problem is there under the key", 6, 20));
	// What user A wrote does not load, and wrote nothing.
	CHECK(said("    TelemetryProblem { log: root.log; fix: root.x = 1 }", "Cannot assign to non-existent property \"fix\"", 6));
	CHECK(said("    Component.onCompleted: log.bad(\"Hot\")", "Property 'bad' of object", 6));
	CHECK(said("    Component.onCompleted: log.add(\"Hot\", Telemetry.Error)", "How bad it is, is the name of the call", 6));
}
} // namespace

int main(int argc, char** argv)
{
	qInstallMessageHandler(checks::messages);
	QGuiApplication application(argc, argv);
	QGuiApplication::setQuitOnLastWindowClosed(false);
	// "1,195" and "Friday, December 25, 2026", whatever this computer speaks.
	QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
	QCoreApplication::setOrganizationName(QStringLiteral("Own"));
	QCoreApplication::setApplicationName(QStringLiteral("LogCheck"));
	if (application.arguments().value(1) == QStringLiteral("foreign"))
		QQuickStyle::setStyle(QStringLiteral("Fusion"));
	else
		ux::useTelemetryStyle();
	std::vector<std::pair<const char*, void (*)()>> all{{"life", life},   {"lost", lost},       {"writes", writes},       {"calls", calls}, {"ran-there", ranThere}, {"not-done", notDone}, {"ranges", ranges},  {"missing", missing},
	                                                    {"own", own},     {"providers", providers}, {"batch", batch}, {"batch-gone", batchGone}, {"shared", shared}, {"worst", worst}, {"problem", problem}, {"ended", ended}, {"goodbye", goodbye}, {"slips", slips}};
	for (const auto& each : logs::panelScenarios())
		all.push_back(each);
	return checks::run("Qml log", application.arguments().value(1), all);
}

#include "main.moc"
