// The devices of these checks, and the line to them that can be turned to another one. MIT.
#include "Checks.hpp"
#include <integration/qt/DeviceListener.hpp>
#include <integration/tcp/DeviceServer.hpp>
#include <integration/telemetry/v3/IdentityFile.hpp>
#include <resource/BytesFile.hpp>
#include <telemetry/Telemetry.hpp>
#include <QtCore/QDir>
#include <QtCore/QDirIterator>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QThread>
#include <QtNetwork/QTcpServer>
#include <QtNetwork/QTcpSocket>
#include <array>
#include <atomic>
#include <map>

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

struct Served {
	explicit Served(Who who) : content(contentOf(who))
	{}
	virtual ~Served() = default;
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
	resource::BytesFile settings, events, capture;
	resource::telemetry::v3::IdentityFile identity;
	tcp::DeviceServer<Model, {.rxBytes = 4096, .txBytes = 8192, .files = 4, .partOfModel = true}> server{
	    resource::file(telemetry::protocol::identity::path, identity), resource::file("/cfg/settings.csv", settings),
	    resource::file("/logs/events.csv", events), resource::file("/data/capture.bin", capture)};
	qt::DeviceListener listener{server};
};
} // namespace

struct files::Address::Impl {
	QThread thread;
	QObject there;
	std::map<Who, std::unique_ptr<Served>> served;
	std::unique_ptr<QTcpServer> line;
	quint16 port = 0;
	std::atomic<qint64> received = 0;
	std::atomic<int> delay = 0;

	Served& of(Who who)
	{
		auto& device = served[who];
		if (!device)
			device = who == Who::Newer ? std::unique_ptr<Served>(std::make_unique<ServedOf<newer>>(who)) : std::make_unique<ServedOf<model>>(who);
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
				device->write(bytes);
			};
			QObject::connect(device, &QTcpSocket::connected, host, [device, pass] {
				device->setSocketOption(QAbstractSocket::LowDelayOption, 1);
				pass();
			});
			QObject::connect(host, &QTcpSocket::readyRead, device, pass);
			QObject::connect(device, &QTcpSocket::readyRead, host, [device, host, this] {
				const auto bytes = device->readAll();
				if (const int late = delay)
					QTimer::singleShot(late, Qt::PreciseTimer, host, [host, bytes] { host->write(bytes); });
				else
					host->write(bytes);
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
	impl_->there.moveToThread(&impl_->thread);
	impl_->thread.start();
	bool good = false;
	QMetaObject::invokeMethod(&impl_->there, [&] {
		impl_->line = std::make_unique<QTcpServer>();
		QObject::connect(impl_->line.get(), &QTcpServer::newConnection, impl_->line.get(), [this] { impl_->connected(); });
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
		auto& content = impl_->of(who).content;
		(path == settings ? content.settings[0] : path == events ? content.events[0] : content.capture[0]) = std::byte(to);
	}, Qt::BlockingQueuedConnection);
}

void files::Address::cut()
{
	QMetaObject::invokeMethod(&impl_->there, [this] {
		for (auto* host : impl_->line->findChildren<QTcpSocket*>(Qt::FindDirectChildrenOnly))
			host->abort();
	}, Qt::BlockingQueuedConnection);
}

void files::Address::slow(int milliseconds)
{
	impl_->delay = milliseconds;
}

qint64 files::Address::received() const
{
	return impl_->received;
}

QByteArray files::bytesOf(Who who, const QString& path)
{
	const auto& content = contentOf(who);
	const auto of = [](const auto& bytes) { return QByteArray(reinterpret_cast<const char*>(bytes.data()), qsizetype(bytes.size())); };
	return path == settings ? of(content.settings) : path == events ? of(content.events) : of(content.capture);
}

QString files::folderOf(Who who)
{
	return who == Who::Pump || who == Who::Newer ? QStringLiteral("Pump [L-0001]") : who == Who::Other ? QStringLiteral("Pump [L-0002]") : QString();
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
