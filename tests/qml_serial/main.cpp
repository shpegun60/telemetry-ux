// A TelemetrySession over a serial port, declared in QML: a SerialLink's words
// before anything is opened, then, where there are PTYs, a device on the other end
// read through a TelemetryField, the connection ended and made again. With
// TELEMETRY_SERIAL_PORT set, the same over that port: a board. MIT.
#include <Telemetry/Serial/SerialLink.hpp>
#include <Telemetry/TelemetryField.hpp>
#include <QtCore/QCoreApplication>
#include <QtCore/QFile>
#include <QtCore/QTemporaryDir>
#include <QtCore/QTimer>
#include <QtCore/QElapsedTimer>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlEngine>
#include <QtQml/QQmlListReference>
#include <QtTest/QTest>
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <memory>
#ifdef TELEMETRY_SERIAL_BENCH
#include <integration/qt/SerialPort.hpp>
#include <QtCore/QMutex>
#include <QtCore/QThread>
#include <QtCore/QWaitCondition>
#endif
#ifdef TELEMETRY_SERIAL_PEER
#include <examples/nucleo_h7s3l8/Protocol.hpp>
#include <integration/qt/SerialTransport.hpp>
#include <integration/serial/Profile.hpp>
#include <cobs/Cobs.h>
#include <fcntl.h>
#include <pty.h>
#include <termios.h>
#include <unistd.h>
#endif

namespace ux = telemetry::ux;
namespace {
unsigned checks = 0, warnings = 0;

void check(bool ok, int line, const char* what)
{
	++checks;
	if (!ok) {
		std::fprintf(stderr, "Qml serial check %u failed at line %d: %s\n", checks, line, what);
		std::exit(1);
	}
}
#define CHECK(...) check(bool(__VA_ARGS__), __LINE__, #__VA_ARGS__)

bool await(const std::function<bool()>& done, int milliseconds = 20000)
{
	QElapsedTimer deadline;
	deadline.start();
	while (!done() && deadline.elapsed() < milliseconds)
		QTest::qWait(5);
	return done();
}

#ifdef TELEMETRY_SERIAL_PEER
using Link = cobs::Endpoint<wire::Pool<4, 1>, telemetry::integration::serial::FrameFormat>;

// The board's protocol on the far end of a PTY, fed byte by byte as a UART would.
class Peer {
public:
	// Reached by another name too, that stays the same when the cable is pulled and put in again.
	explicit Peer(const QString& port = {}) : port_(port)
	{
		int slave = -1;
		std::array<char, 128> name{};
		CHECK(openpty(&master_, &slave, name.data(), nullptr, nullptr) == 0);
		termios options{};
		CHECK(tcgetattr(slave, &options) == 0);
		cfmakeraw(&options);
		CHECK(tcsetattr(slave, TCSANOW, &options) == 0);
		CHECK(fcntl(master_, F_SETFL, O_NONBLOCK) == 0);
		name_ = QString::fromLocal8Bit(name.data());
		CHECK(port_.isEmpty() || QFile::link(name_, port_));
		::close(slave);
		CHECK(link_.bind(
		    [this](std::span<const std::uint8_t> bytes) noexcept {
			    if (!tx_.isEmpty())
				    return false;
			    tx_ = {reinterpret_cast<const char*>(bytes.data()), qsizetype(bytes.size())};
			    return true;
		    },
		    [this]() noexcept { return !tx_.isEmpty(); }));
		elapsed_.start();
		QObject::connect(&timer_, &QTimer::timeout, &timer_, [this] { step(); });
		timer_.start(1);
	}
	~Peer()
	{
		timer_.stop();
		if (!port_.isEmpty())
			QFile::remove(port_);
		::close(master_);
	}
	QString name() const
	{
		return name_;
	}

private:
	void step()
	{
		std::array<std::uint8_t, 1024> bytes{};
		for (;;) {
			const auto count = ::read(master_, bytes.data(), bytes.size());
			if (count <= 0)
				break;
			link_.consume(std::span{bytes}.first(std::size_t(count)));
		}
		link_.poll(std::uint32_t(elapsed_.elapsed()));
		if (!tx_.isEmpty()) {
			const auto count = ::write(master_, tx_.constData(), std::size_t(tx_.size()));
			if (count > 0)
				tx_.remove(0, count);
			return;
		}
		if (link_.tx_active() || !link_.has_packet())
			return;
		auto packet = link_.pop_packet();
		const auto raw = packet.data();
		const auto size = protocol_.dispatch({reinterpret_cast<const std::byte*>(raw.data()), raw.size()}, reply_,
		                                     std::uint32_t(elapsed_.elapsed()));
		if (size == 0)
			return;
		auto message = link_.make_message(size);
		CHECK(message && message.append_bytes({reinterpret_cast<const std::uint8_t*>(reply_.data()), size}));
		CHECK(link_.send(message) == wire::SendResult::Sent);
	}

	int master_ = -1;
	const QString port_;
	QString name_;
	Link link_;
	nucleo_demo::Protocol protocol_;
	QByteArray tx_;
	QElapsedTimer elapsed_;
	QTimer timer_;
	std::array<std::byte, 2048> reply_{};
};
#endif

// A page with a session over a serial port and a field of the device's.
void overPort(const QString& port)
{
	QQmlEngine engine;
	QQmlComponent component(&engine);
	component.setData(R"(
import QtQml
import Telemetry
import Telemetry.Serial
QtObject {
    id: page
    property string port
    property string path
    property TelemetrySession dev: TelemetrySession { id: dev; link: SerialLink { portName: page.port } }
    property TelemetryField value: TelemetryField { session: dev; path: page.path }
}
)", QUrl(QStringLiteral("qrc:/serial.qml")));
	std::unique_ptr<QObject> page(component.createWithInitialProperties({{QStringLiteral("port"), port}}));
	if (!page)
		std::fprintf(stderr, "%s\n", qPrintable(component.errorString()));
	CHECK(page);
	auto& session = *page->property("dev").value<ux::TelemetrySession*>();
	auto& value = *page->property("value").value<ux::TelemetryField*>();
	CHECK(session.link() && session.link()->problem().isEmpty() && session.link()->label().startsWith(port));
	CHECK(session.open() && session.status() == ux::Status::Waiting);
	const bool connected = await([&] { return session.connected(); });
	if (!connected)
		std::fprintf(stderr, "Qml serial: %s not connected: %s\n", qPrintable(port), qPrintable(session.problem()));
	CHECK(connected);
	// The device's first Field of one number, by the path every panel shows.
	const auto storage = session.connection()->storage();
	const auto fields = storage->schema.endpoints(telemetry::descriptor::Category::Field);
	const auto one = std::find_if(fields.begin(), fields.end(), [&](const auto& field) {
		const auto* type = storage->schema.type(field.typeId);
		return type && (type->kind == telemetry::TypeKind::Scalar || type->kind == telemetry::TypeKind::Enum);
	});
	CHECK(one != fields.end());
	std::array<char, 256> path{};
	const auto size = storage->schema.endpointPath(*one, path);
	CHECK(size > 0);
	page->setProperty("path", QString::fromUtf8(path.data(), qsizetype(size)));
	const bool read = await([&] { return value.available() && value.status() == ux::Status::Ok; });
	if (!read)
		std::fprintf(stderr, "Qml serial: %s not read: status %d, %s; session %s\n", qPrintable(value.path()),
		             int(value.status()), qPrintable(value.problem()), qPrintable(session.problem()));
	CHECK(read);
	std::printf("Qml serial: %s read over %s: %s\n", qPrintable(value.path()), qPrintable(port), qPrintable(value.text()));
	session.close();
	CHECK(await([&] { return !value.available() && value.status() == ux::Status::NoDevice; }));
	CHECK(session.open() && await([&] { return value.available(); }));
	session.close();
	CHECK(await([&] { return !session.connected() && !session.connecting(); }));
}

#ifdef TELEMETRY_SERIAL_PEER
// The lines that bring a device into a program somebody has (examples/into_your_program), over a cable that is
// pulled and put in again: nobody touches the program, it says that the device is gone, and the number is back.
void pulled(const char* what, const QString& port, const std::function<bool()>& reads, const std::function<QString()>& says)
{
	auto cable = std::make_unique<Peer>(port);
	if (!await(reads))
		std::fprintf(stderr, "Qml serial: %s does not read over %s: \"%s\"\n", what, qPrintable(port), qPrintable(says()));
	CHECK(reads());
	const auto before = says();
	cable.reset();
	CHECK(await([&] { return !reads(); }));
	QTest::qWait(2500); // long enough for more than one try in vain
	CHECK(!reads() && !says().isEmpty());
	std::printf("Qml serial: %s: \"%s\", pulled: \"%s\"\n", what, qPrintable(before), qPrintable(says()));
	cable = std::make_unique<Peer>(port);
	CHECK(await(reads));
}

void quickProgram(const QString& port)
{
	const auto lines = [](const char* name) {
		QFile file(QStringLiteral(JOINED "/quick/") + QLatin1String(name));
		CHECK(file.open(QIODevice::ReadOnly | QIODevice::Text));
		return QString::fromUtf8(file.readAll());
	};
	// As a reader puts them together for a serial port.
	QString inside;
	unsigned replaced = 0;
	const auto given = lines("device.qml").split(QLatin1Char('\n'));
	for (const auto& line : given) {
		const bool host = line.contains(QStringLiteral(" host: "));
		replaced += host;
		inside += (host ? lines("serial.qml") : line) + QLatin1Char('\n');
	}
	CHECK(replaced == 1);
	inside.replace(QStringLiteral("COM6"), port).replace(QStringLiteral("room/Temperature"), QStringLiteral("batch32/U32_0"));
	QQmlEngine engine;
	QQmlComponent component(&engine);
	component.setData((QStringLiteral("import QtQml\nimport Telemetry.Serial\n") + lines("import.qml") + QStringLiteral("QtObject {\n    component Window: QtObject { default property list<QtObject> all }\n    property Window window: Window {\n") + inside + QStringLiteral("    }\n}\n")).toUtf8(),
	                  QUrl(QStringLiteral("qrc:/quick.qml")));
	std::unique_ptr<QObject> window(component.create());
	if (!window)
		std::fprintf(stderr, "%s\n", qPrintable(component.errorString()));
	CHECK(window);
	const QQmlListReference all(window->property("window").value<QObject*>(), "all");
	CHECK(all.count() == 2);
	auto* session = qobject_cast<ux::TelemetrySession*>(all.at(0));
	auto* value = qobject_cast<ux::TelemetryField*>(all.at(1));
	CHECK(session && value);
	pulled("Qt Quick", port, [&] { return session->connected() && value->available(); }, [&] { return session->connected() ? value->text() : session->problem(); });
}

// What Qt Widgets is in those lines: a label, and a window whose status bar takes it.
class QLabel : public QObject {
public:
	explicit QLabel(QObject* parent) : QObject(parent) {}
	void setText(const QString& said) { text = said; }
	QString text;
};

class WidgetsWindow : public QObject {
public:
	explicit WidgetsWindow(const QString& port) : port_(port)
	{
#include <widgets_serial.inc>
		label = temperature;
	}
	WidgetsWindow* statusBar() { return this; }
	void addPermanentWidget(QLabel*) {}
	QLabel* label = nullptr;

private:
	const QString port_;
#include <member.hpp>
};

void widgetsProgram(const QString& port)
{
	WidgetsWindow window(port);
	pulled("Qt Widgets", port, [&] { bool number = false; (void)window.label->text.toDouble(&number); return number; }, [&] { return window.label->text; });
}
#endif
#ifdef TELEMETRY_SERIAL_BENCH
// The computer's ports as a program sees them, from a computer whose driver can be slow or stuck.
void theList()
{
	namespace qt = telemetry::integration::qt;
	struct Driver {
		QMutex mutex;
		QWaitCondition go;
		QList<qt::SerialPorts::Port> there;
		bool stuck = false;
		int slowMs = 0;
	};
	// Its threads may outlive this.
	static auto& driver = *new Driver;
	const auto onSystem = [](const char* windows, const char* elsewhere) {
#ifdef Q_OS_WIN
		Q_UNUSED(elsewhere);
		return QString::fromLatin1(windows);
#else
		Q_UNUSED(windows);
		return QString::fromLatin1(elsewhere);
#endif
	};
	const auto set = [](bool stuck, int slowMs, const QList<qt::SerialPorts::Port>& there) {
		const QMutexLocker locker(&driver.mutex);
		driver.stuck = stuck;
		driver.slowMs = slowMs;
		driver.there = there;
		driver.go.wakeAll();
	};
	qt::SerialComputer::replace({[] {
		                             QMutexLocker locker(&driver.mutex);
		                             while (driver.stuck)
			                             driver.go.wait(&driver.mutex);
		                             const auto wait = driver.slowMs;
		                             const auto found = driver.there;
		                             locker.unlock();
		                             QThread::msleep(static_cast<unsigned long>(wait));
		                             return found;
	                             },
	                             {}});
	const qt::SerialPorts::Port plain{onSystem("COM3", "/dev/ttyS0"), QStringLiteral("Communications Port"), false},
	    tenth{onSystem("COM10", "/dev/ttyS10"), {}, false},
	    board{onSystem("COM12", "/dev/ttyACM0"), QStringLiteral("STMicroelectronics STLink Virtual COM Port"), true},
	    second{onSystem("COM14", "/dev/ttyACM1"), {}, true};
	const auto three = onSystem("COM3", "ttyS0"), ten = onSystem("COM10", "ttyS10"), twelve = onSystem("COM12", "ttyACM0"), fourteen = onSystem("COM14", "ttyACM1");
	// Known as it is made, and in the line after refreshPorts(): what is on USB first, 3 before 10.
	set(false, 20, {tenth, plain});
	ux::SerialLink link;
	unsigned told = 0;
	QObject::connect(&link, &ux::SerialLink::portsChanged, &link, [&] { ++told; });
	CHECK(link.portsKnown() && link.ports() == QStringList({three, ten}) && link.likelyPort().isEmpty());
	set(false, 20, {tenth, plain, board});
	link.refreshPorts();
	CHECK(link.ports() == QStringList({twelve, three, ten}) && told == 1 && link.likelyPort() == twelve);
	CHECK(link.portDescriptions() == QStringList({board.description, plain.description, QString{}}));
	link.refreshPorts();
	QTest::qWait(50);
	CHECK(told == 1);
	set(false, 0, {tenth, second, board});
	link.refreshPorts();
	CHECK(link.ports() == QStringList({twelve, fourteen, ten}) && link.likelyPort().isEmpty() && told == 2);
	// Without waiting: told of when it is there.
	set(false, 30, {plain});
	QElapsedTimer clock;
	clock.start();
	link.lookForPorts();
	const auto asked = clock.elapsed();
	CHECK(asked < 25 && told == 2);
	CHECK(await([&] { return told == 3; }) && link.ports() == QStringList{three});
	// A driver that does not answer holds nobody longer than a tenth of a second.
	set(true, 0, {plain});
	clock.restart();
	link.refreshPorts();
	const auto held = clock.restart();
	ux::SerialLink another;
	const auto made = clock.restart();
	another.lookForPorts();
	const auto looked = clock.elapsed();
	std::printf("Qml serial: a stuck driver holds refreshPorts() %lld ms, a new SerialLink %lld ms, lookForPorts() %lld ms\n",
	            static_cast<long long>(held), static_cast<long long>(made), static_cast<long long>(looked));
	CHECK(held < 300 && made < 300 && looked < 50 && !another.portsKnown() && another.ports().isEmpty() && link.ports() == QStringList{three});
	set(false, 0, {board});
	CHECK(await([&] { return another.portsKnown() && another.likelyPort() == twelve; }));
	QTest::qWait(50);
	qt::SerialComputer::replace({});
}
#endif
} // namespace

int main(int argc, char** argv)
{
	qInstallMessageHandler([](QtMsgType type, const QMessageLogContext&, const QString& text) {
		if (type != QtDebugMsg && type != QtInfoMsg)
			++warnings;
		std::fprintf(stderr, "Qt: %s\n", qPrintable(text));
	});
	QCoreApplication application(argc, argv);
	// What it says before anything is opened.
	ux::SerialLink link;
	CHECK(link.baudRate() == 115200 && link.problem() == QStringLiteral("No serial port is named.") && !link.transport());
	link.setBaudRate(10);
	link.setPortName(QStringLiteral(" COM9 "));
	CHECK(link.portName() == QStringLiteral("COM9") && link.problem().contains(QStringLiteral("10 baud")) && !link.transport());
	link.setBaudRate(115200);
	CHECK(link.problem().isEmpty() && link.transport() && link.transport()->target() == QStringLiteral("serial:COM9"));
	CHECK(link.label() == QStringLiteral("COM9 at 115,200 baud") || link.label() == QStringLiteral("COM9 at 115200 baud"));
	link.refreshPorts();
#ifdef TELEMETRY_SERIAL_BENCH
	theList();
#endif
	// The session says why it opens nothing, and keeps to TCP without a link.
	ux::TelemetrySession session;
	ux::SerialLink none;
	session.setLink(&none);
	CHECK(!session.open() && session.problem() == none.problem() && session.status() == ux::Status::Failed);
	// A port this computer does not have: begun, then a connection that could not
	// be made, said as one.
	ux::SerialLink absent;
#ifdef Q_OS_WIN
	absent.setPortName(QStringLiteral("COM250"));
#else
	absent.setPortName(QStringLiteral("/dev/telemetry-no-such-port"));
#endif
	session.setLink(&absent);
	CHECK(session.open());
	CHECK(await([&] { return !session.connecting(); }, 5000));
	CHECK(!session.connected() && !session.problem().isEmpty() && session.status() != ux::Status::Ok);
	std::printf("Qml serial: %s: %s\n", qPrintable(absent.portName()), qPrintable(session.problem()));
	session.setLink(nullptr);
	CHECK(session.link() == nullptr);
	unsigned ports = 0;
#ifdef TELEMETRY_SERIAL_PEER
	{
		Peer peer;
		overPort(peer.name());
		++ports;
	}
	{
		QTemporaryDir folder;
		CHECK(folder.isValid());
		quickProgram(folder.filePath(QStringLiteral("cable")));
		widgetsProgram(folder.filePath(QStringLiteral("cable")));
	}
#endif
	if (const auto board = qEnvironmentVariable("TELEMETRY_SERIAL_PORT"); !board.isEmpty()) {
		overPort(board);
		++ports;
	}
	std::printf("Qml serial checks=%u ports=%u warnings=%u\n", checks, ports, warnings);
	return warnings == 0 ? 0 : 1;
}
