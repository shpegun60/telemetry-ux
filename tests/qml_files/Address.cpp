// The devices of these checks, and the line to them that can be turned to another one. MIT.
#include "Checks.hpp"
#include <integration/modbus/Server.hpp>
#include <integration/qt/DeviceListener.hpp>
#include <integration/tcp/DeviceServer.hpp>
#include <integration/telemetry/v3/IdentityFile.hpp>
#include <integration/telemetry/v3/ValuesFile.hpp>
#include <resource/BytesFile.hpp>
#include <telemetry/Telemetry.hpp>
#include <telemetry/descriptor/Descriptor.hpp>
#include <QtCore/QDir>
#include <QtCore/QDirIterator>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QHash>
#include <QtCore/QMutex>
#include <QtCore/QThread>
#include <QtNetwork/QTcpServer>
#include <QtNetwork/QTcpSocket>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <map>
#include <utility>

namespace ux = telemetry::ux;
namespace qt = telemetry::integration::qt;
namespace tcp = telemetry::integration::tcp;
using files::Who;

namespace {
float pressure = 2.5F;
float flow = 7;
constexpr telemetry::Model model{telemetry::group("pump", telemetry::field("Pressure", std::cref(pressure)).unit("bar"))};
constexpr telemetry::Model newer{telemetry::group("pump", telemetry::field("Pressure", std::cref(pressure)).unit("bar"),
                                                  telemetry::field("Flow", std::cref(flow)))};

struct Content {
	explicit Content(char first)
	{
		const auto fill = [first](auto& bytes) {
			for (std::size_t i = 0; i < bytes.size(); ++i)
				bytes[i] = std::byte(i % 20 == 19 ? '\n' : first + char(i % 7));
		};
		fill(settings);
		fill(events);
		fill(capture);
	}
	std::array<std::byte, 40> settings{};
	std::array<std::byte, 300> events{};
	std::array<std::byte, 60000> capture{};
};

const Content& contentOf(Who who)
{
	static const Content pump('a'), other('k');
	return who == Who::Other || who == Who::OtherNameless ? other : pump;
}

// One that lets itself be named.
struct Named : resource::telemetry::v3::IdentityFile {
	resource::WriteResult write(resource::Cursor cursor, resource::Input bytes, bool final) noexcept
	{
		std::string_view name;
		if (cursor != 0 || !final || check(bytes, name) != resource::Status::Ok || !rename(name))
			return {resource::Status::InvalidData, cursor};
		const auto taken = static_cast<std::uint32_t>(bytes.size());
		return {resource::Status::Ok, taken, taken, true};
	}
	resource::SaveResult save(resource::Cursor cursor) noexcept { return {resource::Status::Ok, cursor, true}; }
};

// The settings of a pump: written, and kept until it restarts.
struct Settings {
	std::array<std::byte, 40>& bytes;
	resource::FileSize size() const noexcept { return resource::FileSize(bytes.size()); }
	resource::ReadResult read(resource::Cursor cursor, resource::Output out) const noexcept
	{
		if (cursor > bytes.size())
			return {resource::Status::InvalidCursor, cursor};
		const auto n = std::min<std::size_t>(out.size(), bytes.size() - std::size_t(cursor));
		std::memcpy(out.data(), bytes.data() + cursor, n);
		return {resource::Status::Ok, cursor + n, std::uint32_t(n), cursor + n == bytes.size()};
	}
	resource::WriteResult write(resource::Cursor cursor, resource::Input in, bool final) noexcept
	{
		if (cursor + in.size() > bytes.size())
			return {resource::Status::InvalidCursor, cursor};
		std::memcpy(bytes.data() + cursor, in.data(), in.size());
		return {resource::Status::Ok, cursor + in.size(), std::uint32_t(in.size()), final};
	}
};

struct Served {
	explicit Served(Who who) : content(contentOf(who))
	{}
	virtual ~Served() = default;
	// Of a file that is not one of the three.
	virtual void change(const QString&, char) {}
	virtual void breaks(const QString&) {}
	Content content;
	quint16 port = 0;
};

template<const auto& Model>
struct ServedOf final : Served {
	explicit ServedOf(Who who)
	    : Served(who), settings{content.settings}, events{content.events}, capture{content.capture}
	{
		if (who == Who::Pump || who == Who::Newer)
			good = identity.set("L-0001", "Pump", "P1", who == Who::Newer ? "1.1" : "1.0");
		else if (who == Who::Other)
			good = identity.set("L-0002", "Pump", "P1", "1.0");
		good = good && listener.listen(0);
		port = quint16(listener.port());
	}
	bool good = true;
	Settings settings;
	resource::BytesFile events, capture;
	Named identity;
	tcp::DeviceServer<Model, {.rxBytes = 4096, .txBytes = 8192, .files = 4, .partOfModel = true}> server{
	    resource::file(telemetry::protocol::identity::path, identity), resource::file("/cfg/settings.csv", settings),
	    resource::file("/logs/events.csv", events), resource::file("/data/capture.bin", capture)};
	qt::DeviceListener listener{server};
};

// A file in memory, of which the second half may be out of order.
struct Ram {
	QByteArray bytes;
	bool broken = false;
	resource::FileSize size() const noexcept { return resource::FileSize(bytes.size()); }
	resource::ReadResult read(resource::Cursor cursor, resource::Output out) const noexcept
	{
		if (cursor > resource::Cursor(bytes.size()))
			return {resource::Status::InvalidCursor, cursor};
		if (broken && cursor >= resource::Cursor(bytes.size()) / 2)
			return {resource::Status::InternalError, cursor};
		const auto n = std::min<std::size_t>(out.size(), std::size_t(bytes.size()) - std::size_t(cursor));
		std::memcpy(out.data(), bytes.constData() + cursor, n);
		return {resource::Status::Ok, cursor + n, std::uint32_t(n), cursor + n == resource::Cursor(bytes.size())};
	}
};
// Written, and never read.
struct Secret {
	resource::FileSize size() const noexcept { return 32; }
	resource::WriteResult write(resource::Cursor cursor, resource::Input in, bool final) noexcept
	{
		return {resource::Status::Ok, cursor + in.size(), std::uint32_t(in.size()), final};
	}
};

float temperature = 20.6F, limit = 22;
constexpr telemetry::Model room{telemetry::group("room", telemetry::field("Temperature", std::cref(temperature)).unit("°C"),
                                                 telemetry::field("Limit", std::ref(limit)).unit("°C").range(5.0F, 30.0F))};
std::array<float, 8> curve{};
constexpr telemetry::Model shop{telemetry::group("room", telemetry::field("Temperature", std::cref(temperature)).unit("°C"),
                                                 telemetry::field("Limit", std::ref(limit)).unit("°C").range(5.0F, 30.0F),
                                                 telemetry::field("Curve", std::cref(curve)))};
constexpr auto roomMap = telemetry::modbus::map<room>();
constexpr telemetry::descriptor::Descriptor roomDescriptor{room};

QByteArray dayOf(int minutes, double from)
{
	QByteArray out = "time,temperature,limit,heating\n";
	double now = from;
	for (int minute = 0; minute < minutes; ++minute) {
		const double wanted = minute > 420 && minute < 1320 ? 21.5 : 18;
		now += now < wanted ? 0.05 : -0.02;
		out += QByteArray::number(minute / 60).rightJustified(2, '0') + ':' + QByteArray::number(minute % 60).rightJustified(2, '0') + ',' +
		       QByteArray::number(now, 'f', 2) + ',' + QByteArray::number(wanted, 'f', 1) + ',' + (now < wanted ? "1" : "0") + '\n';
	}
	return out;
}

const QHash<QString, QByteArray>& kitchenFiles()
{
	static const auto all = [] {
		QHash<QString, QByteArray> out;
		out[files::day] = dayOf(1440, 18.4);
		out[QStringLiteral("/logs/2026-12-26.csv")] = dayOf(860, 18.2);
		out[files::week] = "time,event,value\n2026-12-25 22:00:00,night,18.0\n2026-12-26 07:00:00,day,21.5\n2026-12-26 08:12:33,restart,\n"
		                   "2026-12-26 09:41:07,limit,22.0\n2026-12-26 11:20:18,window open,19.4\n2026-12-26 11:26:51,window closed,18.9\n"
		                   "2026-12-26 13:12:44,limit refused,28.0\n2026-12-26 13:13:20,limit,23.5\n2026-12-26 14:05:12,limit,22.0\n";
		out[QStringLiteral("/config/events.csv")] = "event,sound\nlimit refused,on\nwindow open,off\n";
		out[files::notes] = "Thermostat, kitchen\nInstalled 2026-11-03\nSensor on the inner wall, 1.4 m\n";
		out[files::json] = "{\n  \"limit\": 21.5,\n  \"night\": { \"from\": \"22:00\", \"to\": \"07:00\", \"limit\": 18.0 },\n  \"sensor\": \"inner wall\",\n"
		                   "  \"report\": { \"every\": 60, \"to\": \"/logs\" },\n  \"display\": { \"unit\": \"C\", \"off after\": 30 }\n}\n";
		QByteArray bytes(200 * 1024, '\0');
		for (qsizetype at = 0; at < bytes.size(); ++at)
			bytes[at] = char((at * 7) ^ (at >> 5));
		out[files::big] = bytes;
		return out;
	}();
	return all;
}

struct Kitchen final : Served {
	Kitchen() : Served(Who::Kitchen)
	{
		for (auto each = all.cbegin(); each != all.cend(); ++each)
			each.value()->bytes = kitchenFiles().value(each.key());
		good = identity.set("T-0001", "Thermostat, kitchen", "Training device", "1.0") && listener.listen(0);
		port = quint16(listener.port());
	}
	void change(const QString& path, char to) override
	{
		if (auto* file = all.value(path))
			file->bytes[file->bytes.size() / 2] = to;
	}
	void breaks(const QString& path) override
	{
		for (auto each = all.cbegin(); each != all.cend(); ++each)
			each.value()->broken = each.key() == path;
	}

	bool good = false;
	Ram day25, day26, events, capture, settings, others, notes;
	const QHash<QString, Ram*> all{{files::day, &day25}, {QStringLiteral("/logs/2026-12-26.csv"), &day26}, {files::week, &events}, {files::big, &capture},
	                               {files::json, &settings}, {QStringLiteral("/config/events.csv"), &others}, {files::notes, &notes}};
	Secret key;
	resource::telemetry::v3::IdentityFile identity;
	telemetry::modbus::Server<roomMap> modbus;
	alignas(32) std::array<std::byte, room.maxScratch() + 1> scratch{};
	telemetry::Workspace workspace{scratch};
	decltype(resource::telemetry::v3::ValuesFile{roomDescriptor, std::declval<telemetry::Workspace&>()}) values{roomDescriptor, workspace};
	tcp::DeviceServer<room, {.rxBytes = 1024, .txBytes = 2048, .files = 10, .modbus = true, .partOfModel = true}> server{
	    modbus, resource::file("/logs/2026-12-25.csv", day25), resource::file("/logs/2026-12-26.csv", day26), resource::file("/logs/events.csv", events),
	    resource::file("/logs/capture.bin", capture), resource::file("/config/settings.json", settings), resource::file("/config/events.csv", others),
	    resource::file("/config/service.key", key), resource::file("/notes.txt", notes), resource::file("/telemetry/values.bin", values),
	    resource::file(telemetry::protocol::identity::path, identity)};
	qt::DeviceListener listener{server};
};

struct Bare final : Served {
	explicit Bare(Who who) : Served(who)
	{
		good = (who == Who::Bare ? identity.set("T-0001", "Thermostat, kitchen", "Training device", "1.0") : identity.set("S-0001", "Store", "S1", "2.0")) && listener.listen(0);
		port = quint16(listener.port());
	}
	bool good = false;
	resource::telemetry::v3::IdentityFile identity;
	tcp::DeviceServer<room, {.files = 1, .partOfModel = true}> server{resource::file(telemetry::protocol::identity::path, identity)};
	qt::DeviceListener listener{server};
};
} // namespace

namespace {
using files::Wrong;
// Of all stores: they are at one address, one after the other.
struct Trouble {
	Wrong next = Wrong::Nothing;
	std::atomic<qint64> written = 0;
	std::atomic<int> busy = 0;
	std::function<void()> cut;

	bool is(Wrong how) { return next == how && (next = Wrong::Nothing, true); }
};

// A file that is written where it stands, so one that is cut is part old, part new. Keeps: what it holds after a restart too, once it is told to.
struct Held {
	QByteArray bytes, kept;
	Trouble* trouble = nullptr;
	int piece = 0;
	bool whole = false, deaf = false, broken = false;

	resource::FileSize size() const noexcept { return resource::FileSize(bytes.size()); }
	resource::ReadResult read(resource::Cursor cursor, resource::Output out) const noexcept
	{
		if (cursor > resource::Cursor(bytes.size()))
			return {resource::Status::InvalidCursor, cursor};
		if (trouble && trouble->busy > 0) {
			--trouble->busy;
			return {resource::Status::Busy, cursor};
		}
		if (broken && cursor >= resource::Cursor(bytes.size()) / 3)
			return {resource::Status::InternalError, cursor};
		const auto n = std::min<std::size_t>(out.size(), std::size_t(bytes.size()) - std::size_t(cursor));
		std::memcpy(out.data(), bytes.constData() + cursor, n);
		if (whole && trouble->is(Wrong::LosesReadBack))
			trouble->cut();
		return {resource::Status::Ok, cursor + n, std::uint32_t(n), cursor + n == resource::Cursor(bytes.size())};
	}
	resource::WriteResult write(resource::Cursor cursor, resource::Input in, bool final) noexcept
	{
		if (cursor + in.size() > resource::Cursor(bytes.size()))
			return {resource::Status::InvalidCursor, cursor};
		piece = cursor == 0 ? 1 : piece + 1;
		whole = final;
		if (piece == 1 && trouble->is(Wrong::RefusesFirst))
			return {resource::Status::InvalidData, cursor};
		if (piece == 3 && trouble->is(Wrong::RefusesLater))
			return {resource::Status::NoRoom, cursor};
		deaf = piece == 1 ? trouble->is(Wrong::Ignores) : deaf;
		if (!deaf)
			std::memcpy(bytes.data() + cursor, in.data(), in.size());
		trouble->written += qint64(in.size());
		if (piece == 3 && trouble->is(Wrong::Restarts)) {
			bytes = kept;
			trouble->cut();
		}
		if ((piece == 1 && trouble->is(Wrong::LosesFirst)) || (piece == 3 && trouble->is(Wrong::LosesLater)) || (final && trouble->is(Wrong::LosesLast)))
			trouble->cut();
		return {resource::Status::Ok, cursor + in.size(), std::uint32_t(in.size()), final};
	}
};
struct Kept : Held {
	resource::SaveResult save(resource::Cursor cursor) noexcept
	{
		if (trouble->is(Wrong::Full))
			return {resource::Status::NoRoom, cursor};
		kept = bytes;
		if (trouble->is(Wrong::LosesSave))
			trouble->cut();
		return {resource::Status::Ok, cursor, true};
	}
};

QByteArray planOf()
{
	QByteArray out = "time,temperature,limit\n";
	for (int row = 0; out.size() < 5000; ++row)
		out += QByteArray::number(row / 60).rightJustified(2, '0') + ':' + QByteArray::number(row % 60).rightJustified(2, '0') + ",20.5,22.0\n";
	return out.left(4999) + '\n';
}

struct Store : Served {
	Store(Who who, Trouble& trouble) : Served(who), id(who == Who::Store ? "S-0001" : who == Who::TwoPlans ? "S-0003" : "S-0002")
	{
		second.bytes = second.kept = planOf();
		second.trouble = &trouble;
		plan.bytes = plan.kept = planOf();
		note.bytes = note.kept = "Checked by A. on Monday\n";
		fixed.bytes = "Made by the works\n";
		table.bytes = table.kept = QByteArray(300000, 't');
		plan.trouble = note.trouble = table.trouble = &trouble;
		good = who == Who::NamelessStore || identity.set(id, "Store", "S1", "1.0");
	}
	Held& file(const QString& path) { return path == files::plan ? static_cast<Held&>(plan) : path == files::otherPlan ? static_cast<Held&>(second) : path == files::table ? table : note; }
	void breaks(const QString& path) override
	{
		plan.broken = path == files::plan;
		second.broken = path == files::otherPlan;
	}
	void change(const QString& path, char to) override { file(path).bytes[0] = to; }
	const char* const id;
	bool good = false;
	Kept plan, second;
	Held note, table;
	Ram fixed;
	resource::telemetry::v3::IdentityFile identity;
};
struct OneStore final : Store {
	OneStore(Who who, Trouble& trouble) : Store(who, trouble)
	{
		good = good && listener.listen(0);
		port = quint16(listener.port());
	}
	tcp::DeviceServer<shop, {.rxBytes = 1100, .txBytes = 2048, .files = 5, .pushFields = 4, .partOfModel = true}> server{resource::file(telemetry::protocol::identity::path, identity), resource::file("/cfg/plan.csv", plan),
	                                                                                                      resource::file("/cfg/note.txt", note), resource::file("/cfg/fixed.txt", fixed), resource::file("/cfg/table.bin", table)};
	qt::DeviceListener listener{server};
};
struct TwoPlans final : Store {
	explicit TwoPlans(Trouble& trouble) : Store(Who::TwoPlans, trouble)
	{
		good = good && listener.listen(0);
		port = quint16(listener.port());
	}
	tcp::DeviceServer<shop, {.rxBytes = 1100, .txBytes = 2048, .files = 4, .pushFields = 4, .partOfModel = true}> server{resource::file(telemetry::protocol::identity::path, identity), resource::file("/cfg/plan.csv", plan),
	                                                                                                      resource::file("/old/plan.csv", second), resource::file("/cfg/note.txt", note)};
	qt::DeviceListener listener{server};
};
} // namespace

struct files::Address::Impl {
	Trouble trouble;
	QThread thread;
	QObject there;
	std::map<Who, std::unique_ptr<Served>> served;
	std::unique_ptr<QTcpServer> line;
	quint16 port = 0;
	std::atomic<qint64> received = 0;
	std::atomic<int> delay = 0, bitsPerSecond = 0;
	mutable QMutex mutex;
	// The first bytes of each.
	QList<QByteArray> requests;
	// A serial line: until when each way of it has something to carry.
	QElapsedTimer clock;
	double free[2] = {0, 0};
	int carries(int way, qsizetype bytes)
	{
		const double now = double(clock.nsecsElapsed()) / 1e6;
		free[way] = std::max(free[way], now) + double(bytes) * 10000.0 / bitsPerSecond;
		return int(std::ceil(free[way] - now));
	}

	Served& of(Who who)
	{
		auto& device = served[who];
		if (!device)
			device = who == Who::Newer || who == Who::NewerNameless ? std::unique_ptr<Served>(std::make_unique<ServedOf<newer>>(who))
			         : who == Who::Kitchen ? std::make_unique<Kitchen>()
			         : who == Who::Bare || who == Who::EmptyStore ? std::unique_ptr<Served>(std::make_unique<Bare>(who))
			         : who == Who::TwoPlans ? std::make_unique<TwoPlans>(trouble)
			         : who >= Who::Store   ? std::unique_ptr<Served>(std::make_unique<OneStore>(who, trouble))
			                               : std::make_unique<ServedOf<model>>(who);
		return *device;
	}
	void turn(Who who) { target = of(who).port; }
	void connected()
	{
		while (auto* host = line->nextPendingConnection()) {
			auto* device = new QTcpSocket(host);
			// A small answer waits for nobody.
			host->setSocketOption(QAbstractSocket::LowDelayOption, 1);
			device->connectToHost(QHostAddress::LocalHost, target);
			const auto pass = [device, host, this] {
				if (device->state() != QAbstractSocket::ConnectedState)
					return;
				const auto bytes = host->readAll();
				received += bytes.size();
				{
					const QMutexLocker lock(&mutex);
					requests.append(bytes.first(std::min<qsizetype>(bytes.size(), 16)));
				}
				if (bitsPerSecond > 0)
					QTimer::singleShot(carries(0, bytes.size()), Qt::PreciseTimer, device, [device, bytes] { device->write(bytes); });
				else
					device->write(bytes);
			};
			QObject::connect(device, &QTcpSocket::connected, host, [device, pass] {
				device->setSocketOption(QAbstractSocket::LowDelayOption, 1);
				pass();
			});
			QObject::connect(host, &QTcpSocket::readyRead, device, pass);
			// A line that was cut has an answer on its way still, for as long as it takes to be gone.
			const auto back = [host](const QByteArray& bytes) {
				if (host->state() == QAbstractSocket::ConnectedState)
					host->write(bytes);
			};
			QObject::connect(device, &QTcpSocket::readyRead, host, [device, host, back, this] {
				const auto bytes = device->readAll();
				if (const int late = bitsPerSecond > 0 ? carries(1, bytes.size()) : int(delay))
					QTimer::singleShot(late, Qt::PreciseTimer, host, [back, bytes] { back(bytes); });
				else
					back(bytes);
			});
			QObject::connect(host, &QTcpSocket::disconnected, host, [host, device] {
				device->disconnectFromHost();
				host->deleteLater();
			});
			QObject::connect(device, &QTcpSocket::disconnected, host, [host] { host->disconnectFromHost(); });
		}
	}
	quint16 target = 0;
};

files::Address::Address(Who who) : impl_(std::make_unique<Impl>())
{
	impl_->clock.start();
	impl_->there.moveToThread(&impl_->thread);
	impl_->thread.start();
	bool good = false;
	QMetaObject::invokeMethod(&impl_->there, [&] {
		impl_->line = std::make_unique<QTcpServer>();
		QObject::connect(impl_->line.get(), &QTcpServer::newConnection, impl_->line.get(), [this] { impl_->connected(); });
		impl_->trouble.cut = [this] {
			for (auto* host : impl_->line->findChildren<QTcpSocket*>(Qt::FindDirectChildrenOnly))
				host->abort();
		};
		good = impl_->line->listen(QHostAddress::LocalHost);
		impl_->port = impl_->line->serverPort();
		impl_->turn(who);
	}, Qt::BlockingQueuedConnection);
	CHECK(good);
}

files::Address::~Address()
{
	QMetaObject::invokeMethod(&impl_->there, [this] {
		impl_->line.reset();
		impl_->served.clear();
	}, Qt::BlockingQueuedConnection);
	impl_->thread.quit();
	impl_->thread.wait();
}

quint16 files::Address::port() const
{
	return impl_->port;
}

void files::Address::turn(Who who)
{
	QMetaObject::invokeMethod(&impl_->there, [&] { impl_->turn(who); }, Qt::BlockingQueuedConnection);
}

void files::Address::change(Who who, const QString& path, char to)
{
	QMetaObject::invokeMethod(&impl_->there, [&] {
		if (who == Who::Kitchen || who >= Who::Store)
			return impl_->of(who).change(path, to);
		auto& content = impl_->of(who).content;
		(path == settings ? content.settings[0] : path == events ? content.events[0] : content.capture[0]) = std::byte(to);
	}, Qt::BlockingQueuedConnection);
}

void files::Address::breaks(const QString& path)
{
	QMetaObject::invokeMethod(&impl_->there, [&] { impl_->of(path == otherPlan || impl_->target == impl_->of(Who::TwoPlans).port ? Who::TwoPlans : path == plan || impl_->target == impl_->of(Who::Store).port ? Who::Store : Who::Kitchen).breaks(path); }, Qt::BlockingQueuedConnection);
}

void files::Address::busy(int answers)
{
	impl_->trouble.busy = answers;
}

int files::Address::busy() const
{
	return impl_->trouble.busy;
}

void files::Address::cut()
{
	QMetaObject::invokeMethod(&impl_->there, [this] { impl_->trouble.cut(); }, Qt::BlockingQueuedConnection);
}

void files::Address::goesWrong(Wrong how)
{
	QMetaObject::invokeMethod(&impl_->there, [&] { impl_->trouble.next = how; }, Qt::BlockingQueuedConnection);
}

qint64 files::Address::written() const
{
	return impl_->trouble.written;
}

QByteArray files::Address::held(Who who, const QString& path) const
{
	QByteArray out;
	QMetaObject::invokeMethod(&impl_->there, [&] {
		auto& store = static_cast<Store&>(impl_->of(who));
		out = path == fixed ? store.fixed.bytes : store.file(path).bytes;
	}, Qt::BlockingQueuedConnection);
	return out;
}

void files::Address::restart(Who who)
{
	QMetaObject::invokeMethod(&impl_->there, [&] {
		auto& store = static_cast<Store&>(impl_->of(who));
		store.plan.bytes = store.plan.kept;
		store.second.bytes = store.second.kept;
		store.note.bytes = store.note.kept;
		impl_->trouble.cut();
	}, Qt::BlockingQueuedConnection);
}

void files::Address::puts(Who who, const QString& path, const QByteArray& bytes)
{
	QMetaObject::invokeMethod(&impl_->there, [&] {
		auto& store = static_cast<Store&>(impl_->of(who));
		store.file(path).bytes = bytes;
	}, Qt::BlockingQueuedConnection);
}

void files::Address::named(Who who, const char* name, const char* id)
{
	QMetaObject::invokeMethod(&impl_->there, [&] { auto& store = static_cast<Store&>(impl_->of(who)); CHECK(store.identity.set(id ? id : store.id, name, "S1", "1.0")); }, Qt::BlockingQueuedConnection);
}

void files::Address::slow(int milliseconds)
{
	impl_->delay = milliseconds;
}

void files::Address::baud(int bitsPerSecond)
{
	impl_->bitsPerSecond = bitsPerSecond;
}

qint64 files::Address::received() const
{
	return impl_->received;
}

QList<QByteArray> files::Address::requests() const
{
	const QMutexLocker lock(&impl_->mutex);
	return impl_->requests;
}

QByteArray files::bytesOf(Who who, const QString& path)
{
	if (who == Who::Kitchen)
		return kitchenFiles().value(path);
	if (who >= Who::Store)
		return path == plan || path == otherPlan ? planOf() : path == note ? QByteArray("Checked by A. on Monday\n") : path == table ? QByteArray(300000, 't') : QByteArray("Made by the works\n");
	const auto& content = contentOf(who);
	const auto of = [](const auto& bytes) { return QByteArray(reinterpret_cast<const char*>(bytes.data()), qsizetype(bytes.size())); };
	return path == settings ? of(content.settings) : path == events ? of(content.events) : of(content.capture);
}

QString files::folderOf(Who who)
{
	return who == Who::Pump || who == Who::Newer ? QStringLiteral("Pump [L-0001]") : who == Who::Other ? QStringLiteral("Pump [L-0002]")
	       : who == Who::Kitchen || who == Who::Bare ? QStringLiteral("Thermostat, kitchen [T-0001]")
	       : who == Who::Store || who == Who::EmptyStore ? QStringLiteral("Store [S-0001]") : who == Who::OtherStore ? QStringLiteral("Store [S-0002]") : who == Who::TwoPlans ? QStringLiteral("Store [S-0003]")
	                                                 : QString();
}

bool files::await(const std::function<bool()>& done, int milliseconds)
{
	QElapsedTimer time;
	time.start();
	QTimer wake;
	wake.setTimerType(Qt::PreciseTimer);
	wake.start(5);
	while (!done() && time.elapsed() < milliseconds)
		QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents);
	return done();
}

bool files::connected(ux::TelemetrySession& session)
{
	return session.connected() && session.connection()->identityState() != qt::ConnectionSession::IdentityState::Reading;
}

bool files::connects(ux::TelemetrySession& session)
{
	return await([&] { return session.connected() || session.connecting() || session.open(); }) && await([&] { return connected(session); });
}

bool files::idle(ux::TelemetryFiles& files)
{
	return await([&] { return files.transfers()->activeCount() == 0; }, 30000);
}

QByteArray files::read(const QString& file)
{
	QFile in(file);
	return in.open(QIODevice::ReadOnly) ? in.readAll() : QByteArray("not there");
}

bool files::write(const QString& file, const QByteArray& bytes)
{
	QFile out(file);
	return QDir().mkpath(QFileInfo(file).absolutePath()) && out.open(QIODevice::WriteOnly | QIODevice::Truncate) && out.write(bytes) == bytes.size();
}

QStringList files::listed(const QString& folder)
{
	QStringList all;
	for (QDirIterator each(folder, QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories); each.hasNext();) {
		const auto info = each.nextFileInfo();
		all << info.absoluteFilePath() + (info.isDir() ? QString() : QStringLiteral(" %1 %2").arg(info.size()).arg(info.lastModified().toMSecsSinceEpoch()));
	}
	all.sort();
	return all;
}
