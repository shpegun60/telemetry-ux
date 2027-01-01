// One add-by-path for the Watchlist, the Batch and the Plot, and a group that
// brings everything (WL-10b, DD-2), through the real provider of a real TCP
// connection to the demo peer serving a group tree in place of its own
// descriptor and admitting a Batch (the checks read nothing from the
// device). PathCompletion in each target: browsing a level groups first,
// then Fields, Commands, Services; finding as the Device tree finds, with the
// same rows and order for harm/h3; Tab one segment for a group, a subgroup,
// an endpoint, a member and an element; the check line's counts by kind and
// its way. Then the three "+" rows as a user drives them: control/ + Enter
// adds all of control, the suggestion row's glyph, path label (whole
// segments dropping), type, rw and note, refusals in words, no-match, a
// pasted line or lines adding at once, a click away adding nothing,
// Ctrl+Backspace and Esc; the Batch's inline arguments and path = value, its
// rows' glyph and verb, Ctrl+C copying rows that paste back, changes off; the
// Plot's "+ Value" with the next curve's colour and its new Plot offered,
// off with its reason. DD-2: a group dropped on the Batch counts by kind
// before the release, brings every Field, Command and Service, one Undo,
// "Keep only the reads", the badge, the status line and Execute's tooltip
// naming what acts; a refused drop says why after the release in all three
// targets. Screenshots of each add row at 280 and 1,200 px, the mixed drop
// and the Execute guard. MIT.
#include "../support/ColumnSizingChecks.hpp"
#include <Telemetry/UX/DynamicConfiguratorProvider.hpp>
#include <Telemetry/UX/DynamicModels.hpp>
#include <Telemetry/UX/FileContent.hpp>
#include <Telemetry/UX/PathCompletion.hpp>
#include <Telemetry/UX/PathFind.hpp>
#include <Telemetry/UX/QmlTypes.hpp>
#include <Telemetry/UX/QtConnectionBinding.hpp>
#include <Telemetry/UX/TelemetryCodecs.hpp>
#include <Telemetry/UX/TreeFilter.hpp>
#include <Telemetry/UX/UndoHistory.hpp>
#include <Telemetry/UX/WatchTraces.hpp>
#include <Telemetry/UX/WatchlistModel.hpp>
#include <integration/qt/ConnectionSession.hpp>
#include <telemetry/Telemetry.hpp>
#include <telemetry/descriptor/Descriptor.hpp>
#include "TcpDemoServer.hpp"
#include <integration/modbus/Server.hpp>
#include <Telemetry/UX/ModbusExport.hpp>
#include <Telemetry/UX/ModbusMapContent.hpp>
#include <Telemetry/UX/ModbusMapFile.hpp>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QElapsedTimer>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QLocale>
#include <QtCore/QJsonObject>
#include <QtCore/QMimeData>
#include <QtCore/QTimer>
#include <QtGui/QClipboard>
#include <QtGui/QDrag>
#include <QtGui/QGuiApplication>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlContext>
#include <QtQml/QQmlEngine>
#include <QtQml/QQmlExpression>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtQuickControls2/QQuickStyle>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>
#include <algorithm>
#include <array>
#include <cstdio>
#include <functional>
#include <tuple>
#include <memory>
#include <stdexcept>
#include <string>

namespace completion {
struct Config {
	float Gain = 1.0f;
	bool Enabled = false;
	std::array<std::uint16_t, 4> Taps{};
};
struct Point {
	float x = 0;
	float y = 0;
};
struct ScaleRequest {
	float value = 0;
	float factor = 0;
};
struct ScaleResult {
	float result = 0;
};
} // namespace completion

// VL-3b: the ranges every path that sends a value is held to.
template<>
struct telemetry::reflection::TypeReflection<completion::ScaleRequest> {
	static constexpr auto limits =
	    telemetry::memberLimits(telemetry::range("factor", 0, 10), telemetry::unit("factor", "V/V"));
};
template<>
struct telemetry::reflection::TypeReflection<completion::ScaleResult> {
	static constexpr auto limits = telemetry::memberLimits(telemetry::range("result", -50, 50), telemetry::unit("result", "V"));
};
template<>
struct telemetry::reflection::TypeReflection<completion::Config> {
	static constexpr auto limits = telemetry::memberLimits(telemetry::range("Gain", 0, 10), telemetry::unit("Gain", "V/V"));
};

namespace completion_fixture {
namespace ts = telemetry;
namespace c = completion;
template<int N>
float value() noexcept
{
	return float(N);
}
inline c::Config config() noexcept { return {}; }
inline ts::WriteResult setConfig(const c::Config&) noexcept { return ts::WriteResult::Applied; }
inline std::array<float, 8> samples() noexcept { return {}; }
inline std::array<c::Point, 3> points() noexcept { return {}; }
inline ts::CommandResult reset() noexcept { return ts::CommandResult::Executed; }
inline c::ScaleResult scale(const c::ScaleRequest& request) noexcept { return {request.value * request.factor}; }

// The client's emulator in small, and a mixed group: control holds a
// subgroup, a Field, a Command and a Service; actions only Commands; power
// a deep tree for harm/h3 and a converter for "con".
inline constexpr auto measureBranch =
    ts::group("measure", ts::field<&value<1>>("Voltage"), ts::field<&value<2>>("Current"), ts::field<&value<3>>("Power"));
inline constexpr auto deviceBranch =
    ts::group("device", ts::field<&config, &setConfig>("Config"), ts::field<&value<4>>("Setpoint"));
inline constexpr auto signalsBranch = ts::group("signals", ts::field<&samples>("Samples"), ts::field<&points>("Points"));
inline constexpr auto demoBranch =
    ts::group("demo", ts::group("adc", ts::group("channel1", ts::field<&value<5>>("Gain")), ts::field<&value<6>>("Offset")));
inline constexpr auto controlBranch =
    ts::group("control", ts::group("limits", ts::field<&value<7>>("Low"), ts::field<&value<8>>("High")),
              ts::field<&value<9>>("Enabled"), ts::command<&reset>("Reset"), ts::service<&scale>("Scale"));
inline constexpr auto actionsBranch = ts::group("actions", ts::command<&reset>("Start"), ts::command<&reset>("Stop"));
inline constexpr auto powerBranch = ts::group(
    "power",
    ts::group("metrology", ts::group("harmonics", ts::group("phaseA", ts::field<&value<10>>("H3"), ts::field<&value<11>>("H5")),
                                     ts::group("phaseB", ts::field<&value<12>>("H3"), ts::field<&value<13>>("H5")))),
    ts::group("converter", ts::field<&value<14>>("Duty")));
inline constexpr ts::Model model{measureBranch, deviceBranch, signalsBranch, demoBranch, controlBranch, actionsBranch, powerBranch};
inline constexpr telemetry::descriptor::Descriptor descriptor{model};
inline constexpr auto descriptorBytes = telemetry::descriptor::packDescriptor<descriptor>();
// The device's Modbus map, laid out automatically: Details and a value's
// properties say where a master reads each value (MB-1c).
inline constexpr auto modbusMap = telemetry::modbus::map<model>();
// A device that serves one value: its summary says "1 value".
inline constexpr ts::Model oneModel{ts::group("measure", ts::field<&value<1>>("Voltage"))};
inline constexpr telemetry::descriptor::Descriptor oneDescriptor{oneModel};
inline constexpr auto oneDescriptorBytes = telemetry::descriptor::packDescriptor<oneDescriptor>();
inline constexpr auto oneMap = telemetry::modbus::map<oneModel>();
} // namespace completion_fixture

namespace {
namespace ux = telemetry::ux;
namespace host = telemetry::integration::qt;
using Target = ux::PathCompletion::Target;
int checks = 0, warnings = 0;
void check(bool condition, const char* expression, int line)
{
	++checks;
	if (!condition)
		throw std::runtime_error(std::string(expression) + " (line " + std::to_string(line) + ")");
}
#define CHECK(x) check(bool(x), #x, __LINE__)
// A comparison of texts or lists of texts that says both sides when it fails.
QString shownAs(const QString& value) { return value; }
QString shownAs(const QStringList& value) { return value.join(QStringLiteral(" | ")); }
#define SAME(a, b)                                                                                            \
	do {                                                                                                      \
		const auto left_ = (a);                                                                               \
		const auto right_ = (b);                                                                              \
		if (!(left_ == right_))                                                                               \
			std::fprintf(stderr, "line %d:\n  got  [%s]\n  want [%s]\n", __LINE__, qPrintable(shownAs(left_)), \
			             qPrintable(shownAs(right_)));                                                       \
		check(left_ == right_, #a " == " #b, __LINE__);                                                       \
	} while (false)

bool waitFor(const std::function<bool()>& ready, int ms = 5000)
{
	QElapsedTimer clock;
	clock.start();
	while (!ready() && clock.elapsed() < ms)
		QTest::qWait(5);
	return ready();
}
void settle(int rounds = 6)
{
	for (int i = 0; i < rounds; ++i) {
		QCoreApplication::processEvents();
		QTest::qWait(25);
	}
}
void collect(QQuickItem* root, const QString& name, QList<QQuickItem*>& out, bool visibleOnly = true)
{
	if (!root || (visibleOnly && !root->isVisible()))
		return;
	if (root->objectName() == name)
		out.append(root);
	for (auto* child : root->childItems())
		collect(child, name, out, visibleOnly);
}
QQuickItem* need(QQuickItem* root, const QString& name)
{
	QList<QQuickItem*> found;
	collect(root, name, found);
	if (found.isEmpty())
		throw std::runtime_error("no visible " + name.toStdString());
	return found.first();
}
QQuickItem* any(QQuickItem* root, const QString& name)
{
	QList<QQuickItem*> found;
	collect(root, name, found, false);
	return found.isEmpty() ? nullptr : found.first();
}
bool shown(QQuickItem* root, const QString& name)
{
	QList<QQuickItem*> found;
	collect(root, name, found);
	return !found.isEmpty();
}
QPoint centre(QQuickItem* item)
{
	return item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint();
}
// A QML expression in an item's own scope: its attached properties, the
// module's singletons ("Motion.reduced = true").
QVariant eval(QObject* scope, const QString& expression)
{
	QQmlExpression e(qmlContext(scope), scope, expression);
	const auto value = e.evaluate();
	if (e.hasError())
		throw std::runtime_error(e.error().toString().toStdString());
	return value;
}
QString text(QQuickItem* item)
{
	return item ? item->property("text").toString() : QString{};
}
QVariantMap item(const char* kind, const char* path)
{
	return {{QStringLiteral("kind"), QString::fromLatin1(kind)}, {QStringLiteral("path"), QString::fromLatin1(path)}};
}
// A drag from the Device tree as a platform delivers it to a window.
QMimeData* payload(const QVariantList& items)
{
	auto* data = new QMimeData;
	QJsonArray list;
	QStringList written;
	for (const auto& entry : items) {
		list.append(QJsonObject::fromVariantMap(entry.toMap()));
		written << entry.toMap().value(QStringLiteral("path")).toString();
	}
	const QJsonObject object{{QStringLiteral("from"), QStringLiteral("device")}, {QStringLiteral("items"), list},
	                         {QStringLiteral("paths"), QJsonArray::fromStringList(written)}};
	data->setData(QStringLiteral("application/x-telemetry-paths"), QJsonDocument(object).toJson(QJsonDocument::Compact));
	data->setText(written.join(QLatin1Char('\n')));
	return data;
}
void enter(QQuickWindow* window, QPoint at, QMimeData* data)
{
	QDragEnterEvent entered(QPointF(at), Qt::CopyAction, data, Qt::LeftButton, Qt::NoModifier);
	QCoreApplication::sendEvent(window, &entered);
	QDragMoveEvent moved(QPointF(at), Qt::CopyAction, data, Qt::LeftButton, Qt::NoModifier);
	QCoreApplication::sendEvent(window, &moved);
	QTest::qWait(60);
}
bool drop(QQuickWindow* window, QPoint at, QMimeData* data)
{
	QDropEvent dropped(QPointF(at), Qt::CopyAction, data, Qt::LeftButton, Qt::NoModifier);
	QCoreApplication::sendEvent(window, &dropped);
	QTest::qWait(60);
	QDragLeaveEvent left;
	QCoreApplication::sendEvent(window, &left);
	QTest::qWait(30);
	return dropped.isAccepted();
}

// What a row of the Watchlist carries, pressed on its name and drawn away in steps past the
// threshold: nothing when its drag has not begun. The test's window alone gets the events; a
// system drag that did begin would wait for the drop for ever, so it is given up.
std::unique_ptr<QMimeData> drawnAway(QQuickWindow* window, QQuickItem* row)
{
	QObject* handler = nullptr;
	for (auto* child : row->children())
		if (child->inherits("QQuickDragHandler"))
			handler = child;
	CHECK(handler);
	QTimer giveUp;
	QObject::connect(&giveUp, &QTimer::timeout, window, [] { QDrag::cancel(); });
	giveUp.start(300);
	const auto at = centre(need(row, QStringLiteral("watchRowLeaf")));
	QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, at);
	std::unique_ptr<QMimeData> carried;
	for (int step = 1; step <= 6; ++step) {
		QTest::mouseMove(window, at + QPoint(5 * step, 4 * step), 10);
		if (!carried && handler->property("active").toBool()) {
			carried = std::make_unique<QMimeData>();
			const auto data = eval(row, QStringLiteral("Drag.mimeData")).toMap();
			for (auto kind = data.cbegin(); kind != data.cend(); ++kind)
				carried->setData(kind.key(), kind.value().toString().toUtf8());
		}
	}
	QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, at + QPoint(30, 24), 10);
	settle();
	return carried;
}

// One "+" row in the window, by its prefix ("watchAdd", "batchAdd", "plotAdd").
struct AddRow {
	QQuickWindow* window = nullptr;
	QQuickItem* row = nullptr;
	QString prefix;
	QQuickItem* field() const { return any(row, prefix + QStringLiteral("Field")); }
	QString text() const { return field()->property("text").toString(); }
	ux::PathCompletion* model() const { return qobject_cast<ux::PathCompletion*>(row->property("completion").value<QObject*>()); }
	QStringList paths() const { return model()->paths(); }
	int highlighted() const { return row->property("highlighted").toInt(); }
	// The line under the field as shown: empty while hidden.
	QString line() const
	{
		QList<QQuickItem*> found;
		collect(row, prefix + QStringLiteral("Check"), found);
		return found.isEmpty() ? QString{} : found.first()->property("text").toString();
	}
	bool refusedLine() const { return shown(row, prefix + QStringLiteral("CheckGlyph")); }
	bool popupOpen() const
	{
		auto* popup = row->findChild<QObject*>(prefix + QStringLiteral("Popup"));
		return popup && popup->property("visible").toBool();
	}
	void begin() const
	{
		QMetaObject::invokeMethod(row, "begin");
		settle();
		CHECK(field()->hasActiveFocus());
	}
	void clickRest() const
	{
		auto* rest = need(row, prefix + QStringLiteral("Rest"));
		QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, rest->mapToScene(QPointF(4, rest->height() / 2)).toPoint());
		settle();
		CHECK(field()->hasActiveFocus());
	}
	// The field emptied, then the keys typed into it, the list made.
	void type(const QString& keys) const
	{
		QMetaObject::invokeMethod(row, "clear");
		settle(2);
		more(keys);
	}
	void more(const QString& keys) const
	{
		for (const auto ch : keys.toLatin1())
			QTest::keyClick(window, ch);
		settle(8);
	}
	// The suggestion of this path, as drawn.
	QQuickItem* candidate(const QString& path) const
	{
		QList<QQuickItem*> rows;
		collect(window->contentItem(), prefix + QStringLiteral("Candidate"), rows);
		for (auto* item : rows)
			if (item->property("path").toString() == path)
				return item;
		return nullptr;
	}
	void pick(const QString& path) const
	{
		CHECK(popupOpen());
		auto* hit = candidate(path);
		if (!hit)
			throw std::runtime_error("no suggestion " + path.toStdString() + " among " +
			                         paths().join(QLatin1Char(' ')).toStdString());
		QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, hit->mapToScene(QPointF(hit->width() / 3, hit->height() / 2)).toPoint());
		settle(8);
	}
	void key(Qt::Key which, Qt::KeyboardModifiers modifiers = Qt::NoModifier) const
	{
		QTest::keyClick(window, which, modifiers);
		settle(8);
	}
	void paste(const QString& clip) const
	{
		QGuiApplication::clipboard()->setText(clip);
		key(Qt::Key_V, Qt::ControlModifier);
	}
};
} // namespace

// The second try of a find (FD-2): letters in their order, those that begin a segment or a word first, side by side before
// apart, the shorter of two alike; and ten thousand paths within one press of a key.
void nearestNames()
{
	const QStringList paths{"motor/Speed", "motor/MaxSpeed", "motor/Torque", "motor/Temperature", "motor/motorState", "metrology/harmonics/phaseA/H3", "metrology/harmonics/phaseB/H3",
	                        "metrology/harmonics/phaseA/H13", "metrology/timeDomain/voltageRms", "metrology/timeDomain/currentRms", "control/Setpoint", "control/Start", "device/Config.Gain", "device/Config.Mode",
	                        "signals/Samples", "net/mac_address", "net/ip_address", "power/meter/V01", "power/meter/I01"};
	const auto near = [&](const char* typed, int most = 8) {
		QStringList out;
		const auto found = ux::PathFind::nearestOf(paths, QString::fromUtf8(typed), most);
		for (const auto& each : found)
			out << paths[each.at];
		std::printf("  similar to \"%s\": %s\n", typed, qPrintable(out.join(QStringLiteral(" | "))));
		return out;
	};
	CHECK(near("mtrspd").value(0) == QStringLiteral("motor/Speed"));
	CHECK(near("mtrspd").value(1) == QStringLiteral("motor/MaxSpeed"));
	// The name's own beginning before the middle of another.
	CHECK(near("spd").value(0) == QStringLiteral("motor/Speed"));
	// Words inside a name: a capital, an underscore, a number.
	CHECK(near("volrms").value(0) == QStringLiteral("metrology/timeDomain/voltageRms"));
	CHECK(near("macadr").value(0) == QStringLiteral("net/mac_address"));
	CHECK(near("crms").value(0) == QStringLiteral("metrology/timeDomain/currentRms"));
	CHECK(near("cfgmd").value(0) == QStringLiteral("device/Config.Mode"));
	// A separator parts as it does in a find, either of the two; and the one letter that tells twins apart decides.
	CHECK(near("m/spd").value(0) == QStringLiteral("motor/Speed") && near("m.spd") == near("m/spd"));
	CHECK(near("phsA/h3").value(0) == QStringLiteral("metrology/harmonics/phaseA/H3") && !near("phsA/h3").contains(QStringLiteral("metrology/harmonics/phaseB/H3")));
	CHECK(near("ctl / strt").value(0) == QStringLiteral("control/Start"));
	// Not in their order, or one alone: nothing is near.
	CHECK(near("dpsrtm").isEmpty() && near("x").isEmpty() && near("m").isEmpty() && near("/").isEmpty() && near("").isEmpty());
	CHECK(near("mtr", 2).size() == 2);
	// Where the letters stand, for their mark.
	const auto runs = ux::PathFind::nearestOf(paths, QStringLiteral("mtrspd"), 1).value(0).runs;
	QString marked;
	for (const auto& run : runs)
		marked += QStringLiteral("motor/Speed").mid(run.toMap().value(QStringLiteral("start")).toInt(), run.toMap().value(QStringLiteral("length")).toInt()) + QLatin1Char('|');
	std::printf("  marked: %s\n", qPrintable(marked));
	CHECK(marked.toLower().remove(QLatin1Char('|')) == QStringLiteral("mtrspd") && marked.contains(QStringLiteral("Sp")));
	// Ten thousand, as a large device has them.
	QStringList many;
	for (int i = 0; i < 10000; ++i)
		many << QStringLiteral("metrology/harmonics/phase%1/order%2/%3").arg(QChar(u'A' + i % 3)).arg(i / 9).arg(i % 3 == 0 ? QStringLiteral("magnitudeRms") : i % 3 == 1 ? QStringLiteral("phaseAngle") : QStringLiteral("powerFactor"));
	qint64 longest = 0;
	for (const auto* typed : {"mhpom", "phsang", "ord77pf", "metrharmphasordmag", "zzz"}) {
		QElapsedTimer clock;
		clock.start();
		const auto found = ux::PathFind::nearestOf(many, QLatin1String(typed), 8);
		const auto took = clock.nsecsElapsed();
		longest = std::max(longest, took);
		std::printf("  10,000 paths, \"%s\": %.1f ms, %lld near, %s\n", typed, double(took) / 1e6, static_cast<long long>(found.size()), found.isEmpty() ? "-" : qPrintable(many[found[0].at]));
	}
	CHECK(longest < (qEnvironmentVariableIsSet("CI") ? 400 : 100) * qint64(1'000'000));
}

int main(int argc, char** argv)
{
	QGuiApplication app(argc, argv);
	// The words below are English with its digit groups ("1,024 items"); Linux
	// CI runs in the C locale, which writes "1024".
	QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
	QQuickStyle::setStyle(QStringLiteral("Basic"));
	telemetry::ux::registerQmlTypes();
	qInstallMessageHandler([](QtMsgType type, const QMessageLogContext&, const QString& text) {
		// Qt's own words about its animation timer off screen, on a busy machine
		// (tests/qml_session/PanelChecks.hpp has the same case).
		const bool driver = text == QStringLiteral("QUnifiedTimer::stopAnimationDriver: driver is not running");
		if (!driver && (type == QtWarningMsg || type == QtCriticalMsg || type == QtFatalMsg))
			++warnings;
		std::fprintf(stderr, "%s\n", qPrintable(text));
	});
	const QString output = argc > 1 ? QString::fromLocal8Bit(argv[1]) : QDir::currentPath();
	try {
		nearestNames();
		inspector_qml::TcpDemoServer peer;
		peer.setDescriptorOverride(QByteArray(reinterpret_cast<const char*>(completion_fixture::descriptorBytes.data()),
		                                      qsizetype(completion_fixture::descriptorBytes.size())));
		// A Batch admitted for this descriptor: the provider has one to add to
		// (nothing is executed here).
		peer.setBatchFingerprint(completion_fixture::descriptor.fingerprint());
		// MB-1c: modbus.bin as a device built with the map serves it.
		static telemetry::modbus::Server<completion_fixture::modbusMap> modbus;
		QByteArray modbusBytes;
		modbus.setTcpPort(502);
		{
			QByteArray bytes;
			std::array<std::byte, 64> piece{};
			resource::Cursor cursor = 0;
			for (bool more = true; more;) {
				const auto read = modbus.file().read(cursor, piece);
				CHECK(read.status == resource::Status::Ok);
				bytes.append(reinterpret_cast<const char*>(piece.data()), qsizetype(read.written));
				cursor = read.next;
				more = !read.eof && read.status == resource::Status::Ok;
			}
			CHECK(bytes.size() > 32);
			peer.setModbusMap(bytes);
			modbusBytes = bytes;
		}
		CHECK(peer.listen());
		host::ConnectionSession connection;
		ux::QtConnectionBinding presentation{&connection};
		auto* provider = presentation.createProvider();
		ux::UndoHistory history;
		provider->setHistory(&history);
		CHECK(connection.connectTcpReference(QStringLiteral("127.0.0.1"), peer.port()));
		if (!waitFor([&] { return connection.ready(); }))
			std::fprintf(stderr, "Path completion admission: %s\n", qPrintable(connection.lastError()));
		CHECK(connection.ready());
		CHECK(waitFor([&] { return provider->connected() && provider->endpoints()->rowCount() == 7; }));
		CHECK(waitFor([&] { return provider->batchSupported(); }));
		presentation.setMutationsAllowed(true);
		provider->setAllowMutations(true);
		CHECK(provider->allowMutations());
		const auto W = Target::Watchlist, B = Target::Batch, P = Target::Plot;
		const QString H3a = QStringLiteral("power/metrology/harmonics/phaseA/H3");
		const QString H3b = QStringLiteral("power/metrology/harmonics/phaseB/H3");

		// ---- PathCompletion, one model for every target ----
		ux::PathCompletion model;
		model.setSource(provider);
		const auto rows = [&](Target target, const QString& text) {
			model.setTarget(target);
			model.setText(text);
			return model.paths();
		};
		const auto role = [&](int row, const char* name) { return model.get(row).value(QString::fromLatin1(name)); };
		// The top, groups first; the Watchlist and the Plot list what holds a
		// value, the Batch every kind (actions holds only Commands).
		const QStringList top{QStringLiteral("measure"), QStringLiteral("device"), QStringLiteral("signals"),
		                      QStringLiteral("demo"), QStringLiteral("control"), QStringLiteral("power")};
		SAME(rows(W, QString{}), top);
		SAME(rows(P, QString{}), top);
		SAME(rows(B, QString{}), (QStringList{QStringLiteral("measure"), QStringLiteral("device"), QStringLiteral("signals"),
		                                       QStringLiteral("demo"), QStringLiteral("control"), QStringLiteral("actions"),
		                                       QStringLiteral("power")}));
		CHECK(role(0, "kind") == QStringLiteral("group") && role(0, "completion") == QStringLiteral("measure/"));
		// A level: its subgroups, then Fields, Commands, Services, tree order;
		// it names its group whole, so nothing is highlighted.
		SAME(rows(B, QStringLiteral("control/")), (QStringList{QStringLiteral("control/limits"), QStringLiteral("control/Enabled"),
		                                                       QStringLiteral("control/Reset"), QStringLiteral("control/Scale")}));
		CHECK(model.exact() == QStringLiteral("control") && model.exactKind() == QStringLiteral("group") && model.best() == -1 &&
		      model.browsing());
		// The kinds as blocks: a rule on the first row of each kind after the first.
		CHECK(!role(0, "kindRunStart").toBool() && role(1, "kindRunStart").toBool() && role(2, "kindRunStart").toBool() &&
		      role(3, "kindRunStart").toBool());
		CHECK(role(2, "kind") == QStringLiteral("command") && role(3, "kind") == QStringLiteral("service"));
		SAME(role(0, "typeText").toString(), QStringLiteral("2 Fields"));
		CHECK(role(3, "access").toString().isEmpty());
		CHECK(role(3, "spoken").toString().startsWith(QStringLiteral("Scale, Service, takes ")) &&
		      role(3, "spoken").toString().endsWith(QStringLiteral(", in control")));
		SAME(rows(W, QStringLiteral("control/")), (QStringList{QStringLiteral("control/limits"), QStringLiteral("control/Enabled")}));
		SAME(role(1, "access").toString(), QStringLiteral("r-"));
		// Finding as the tree finds: groups first, then the Fields; the best
		// match highlighted while the text names nothing whole.
		SAME(rows(B, QStringLiteral("con")), (QStringList{QStringLiteral("control"), QStringLiteral("power/converter"),
		                                                  QStringLiteral("device/Config")}));
		CHECK(model.best() == 0 && model.exact().isEmpty());
		// A kind word narrows the Batch to that kind; a name that starts with
		// the term before one that only holds it.
		SAME(rows(B, QStringLiteral("command s")), (QStringList{QStringLiteral("actions/Start"), QStringLiteral("actions/Stop"),
		                                                        QStringLiteral("control/Reset")}));
		// harm/h3: the same rows and order in every target (and the tree, below).
		for (const auto target : {W, B, P})
			SAME(rows(target, QStringLiteral("harm/h3")), (QStringList{H3a, H3b}));
		CHECK(!model.similar());
		// Where nothing is found the nearest ones, and they say so: none is taken by Enter or Tab.
		SAME(rows(W, QStringLiteral("dvstp")), QStringList{QStringLiteral("device/Setpoint")});
		CHECK(model.similar() && model.best() == -1 && role(0, "spoken").toString().endsWith(QStringLiteral("similar to what was typed")));
		SAME(model.complete(QStringLiteral("dvstp")), QStringLiteral("dvstp"));
		SAME(model.check(QStringLiteral("dvstp")).value(QStringLiteral("way")).toString(), QStringLiteral("Down picks a similar one"));
		SAME(rows(W, QStringLiteral("device/Config.gn")), QStringList{QStringLiteral("device/Config.Gain")});
		CHECK(model.similar() && role(0, "runs").toList().first().toMap().value(QStringLiteral("start")).toInt() == 14);
		// Each target lists its own kinds here, too, and a kind word narrows them.
		CHECK(!rows(W, QStringLiteral("ctlrst")).contains(QStringLiteral("control/Reset")));
		SAME(rows(B, QStringLiteral("ctlrst")).value(0), QStringLiteral("control/Reset"));
		CHECK(model.similar() && !rows(B, QStringLiteral("service ctlrst")).contains(QStringLiteral("control/Reset")));
		// Never beside what is found, nor in a level that is listed, nor for what is nowhere.
		CHECK(!rows(B, QStringLiteral("con")).isEmpty() && !model.similar() && !rows(B, QStringLiteral("control/")).isEmpty() && !model.similar());
		CHECK(rows(B, QStringLiteral("qqq")).isEmpty() && !model.similar());
		// Tab one segment: a group, a subgroup, an endpoint, a member, an element.
		model.setTarget(W);
		SAME(model.complete(QStringLiteral("meas")), QStringLiteral("measure/"));
		SAME(model.complete(QStringLiteral("demo/")), QStringLiteral("demo/adc/"));
		SAME(model.complete(QStringLiteral("device/Set")), QStringLiteral("device/Setpoint"));
		SAME(model.complete(QStringLiteral("device/Config")), QStringLiteral("device/Config."));
		SAME(model.complete(QStringLiteral("device/Config.Ga")), QStringLiteral("device/Config.Gain"));
		SAME(model.complete(QStringLiteral("signals/Samples")), QStringLiteral("signals/Samples["));
		SAME(rows(W, QStringLiteral("signals/Samples[")), QStringList{QStringLiteral("signals/Samples[0 … 7]")});
		SAME(role(0, "completion").toString(), QStringLiteral("signals/Samples["));
		SAME(rows(W, QStringLiteral("device/Config.")), (QStringList{QStringLiteral("device/Config.Gain"), QStringLiteral("device/Config.Enabled"),
		                                                              QStringLiteral("device/Config.Taps")}));
		CHECK(role(2, "next") == QStringLiteral("[") && role(2, "kind") == QStringLiteral("array"));
		SAME(model.exact(), QStringLiteral("device/Config"));
		// Ctrl+Backspace, up one segment.
		SAME(model.up(QStringLiteral("power/metrology/")), QStringLiteral("power/"));
		SAME(model.up(QStringLiteral("device/Config.Gain")), QStringLiteral("device/Config."));
		SAME(model.up(QStringLiteral("measure")), QString{});
		// At most `limit` rows; total counts them all.
		model.setLimit(2);
		CHECK(rows(B, QString{}).size() == 2 && model.total() == 7);
		model.setLimit(50);
		// What Enter would do, counted by kind, before Enter, and the way on.
		model.setTarget(B);
		auto said = model.check(QStringLiteral("control/"));
		SAME(said.value(QStringLiteral("words")).toString(), QStringLiteral("Enter adds 5 items from control: 3 reads · 1 Command · 1 Service"));
		SAME(said.value(QStringLiteral("way")).toString(), QStringLiteral("Down picks one"));
		SAME(model.check(QStringLiteral("control")).value(QStringLiteral("way")).toString(), QStringLiteral("Tab opens it"));
		SAME(model.check(QStringLiteral("harm/H99")).value(QStringLiteral("words")).toString(),
		     QStringLiteral("Nothing on this device matches \"harm/H99\"."));
		model.setTarget(W);
		SAME(model.check(QStringLiteral("measure")).value(QStringLiteral("words")).toString(), QStringLiteral("Enter adds 3 values from measure"));
		said = model.check(QStringLiteral("device/Config"));
		SAME(said.value(QStringLiteral("words")).toString(), QStringLiteral("Enter adds 6 values of device/Config"));
		SAME(said.value(QStringLiteral("way")).toString(), QStringLiteral("Tab lists its members"));
		said = model.check(QStringLiteral("control/Reset"));
		SAME(said.value(QStringLiteral("words")).toString(),
		     QStringLiteral("control/Reset is a Command: the Watchlist takes Fields. Add it to the Batch."));
		CHECK(!said.value(QStringLiteral("quiet")).toBool() && said.value(QStringLiteral("enter")) == QStringLiteral("none"));
		said = model.check(QStringLiteral("nope/Thing"));
		SAME(said.value(QStringLiteral("words")).toString(), QStringLiteral("Not on this device · Enter keeps it as a row"));
		CHECK(said.value(QStringLiteral("quiet")).toBool() && said.value(QStringLiteral("enter")) == QStringLiteral("add"));
		SAME(model.check(QStringLiteral("control")).value(QStringLiteral("words")).toString(),
		     QStringLiteral("Enter adds 3 values from control · 1 Command and 1 Service are not values"));
		// A path that cannot be, in the writing of today.
		SAME(model.check(QStringLiteral("signals/Samples[")).value(QStringLiteral("words")).toString(),
		     QStringLiteral("Write a path such as device/Config.Gain or data/Samples[3]."));
		SAME(model.check(QStringLiteral("signals/Samples[0 … 7]")).value(QStringLiteral("words")).toString(),
		     QStringLiteral("Write a path such as device/Config.Gain or data/Samples[3]."));
		model.setTarget(P);
		said = model.check(QStringLiteral("measure"));
		SAME(said.value(QStringLiteral("words")).toString(), QStringLiteral("Enter plots 3 values from measure · 16 free curves of 16"));
		CHECK(said.value(QStringLiteral("colorIndex")).toInt() == 0);
		SAME(model.check(QStringLiteral("control/Reset")).value(QStringLiteral("words")).toString(),
		     QStringLiteral("control/Reset is a Command: the Plot draws values."));
		model.setSource(nullptr);

		// ---- The window: the Device tree beside one panel at a time ----
		QQmlEngine engine;
		engine.rootContext()->setContextProperty(QStringLiteral("completionProvider"), provider);
		QQmlComponent component(&engine);
		component.setData(R"qml(
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Telemetry.UX
ApplicationWindow {
    width: 1560; height: 720; visible: true
    color: Theme.surfaceWindow
    font.pointSize: Type.body
    property real panelWidth: 1200
    property int shown: 0
    RowLayout {
        anchors.fill: parent
        spacing: 0
        EndpointTreePanel { objectName: "addTree"; provider: completionProvider; Layout.fillHeight: true; Layout.preferredWidth: 300 }
        StackLayout {
            objectName: "addStack"
            currentIndex: shown
            Layout.preferredWidth: panelWidth
            Layout.maximumWidth: panelWidth
            Layout.fillHeight: true
            WatchlistPanel { objectName: "addWatch"; provider: completionProvider; collapsible: false }
            BatchPanel { objectName: "addBatch"; provider: completionProvider }
            TracePlot { objectName: "addPlot"; provider: completionProvider }
            EndpointPanel { objectName: "addDetails"; provider: completionProvider }
        }
        Item { Layout.fillWidth: true }
    }
}
)qml", QUrl(QStringLiteral("add-by-path.qml")));
		if (!component.isReady())
			std::fprintf(stderr, "%s\n", qPrintable(component.errorString()));
		CHECK(component.isReady());
		std::unique_ptr<QObject> object(component.create());
		auto* window = qobject_cast<QQuickWindow*>(object.get());
		CHECK(window && QTest::qWaitForWindowExposed(window));
		settle();
		auto* root = window->contentItem();
		auto* treePanel = need(root, QStringLiteral("addTree"));
		auto* watchPanel = any(root, QStringLiteral("addWatch"));
		auto* batchPanel = any(root, QStringLiteral("addBatch"));
		auto* plotPanel = any(root, QStringLiteral("addPlot"));
		CHECK(watchPanel && batchPanel && plotPanel);
		const auto show = [&](int which, qreal width) {
			window->setProperty("shown", which);
			window->setProperty("panelWidth", width);
			settle(10);
		};
		// The panel's add row with its list, as a picture: the panel and the
		// room under it where the list opens.
		const auto shot = [&](QQuickItem* panel, const QString& name) {
			const qreal ratio = window->devicePixelRatio();
			const auto image = window->grabWindow();
			const QRectF at = panel->mapRectToScene(QRectF(0, 0, panel->width(), panel->height()));
			const QRect crop(int(at.x() * ratio), 0, int(at.width() * ratio), image.height());
			CHECK(image.copy(crop).save(QDir(output).filePath(name + QStringLiteral(".png"))));
		};

		// The Device tree's find gives the same rows, in the same order.
		{
			auto* search = need(treePanel, QStringLiteral("endpointSearch"));
			search->setProperty("text", QStringLiteral("harm/h3"));
			QMetaObject::invokeMethod(treePanel, "applyFind");
			settle(10);
			auto* filter = treePanel->findChild<ux::TreeFilter*>(QStringLiteral("endpointTreeFilter"));
			CHECK(filter);
			QStringList found;
			for (const auto& at : filter->found())
				found << filter->value(at, QStringLiteral("path")).toString();
			SAME(found, (QStringList{H3a, H3b}));
			search->setProperty("text", QString{});
			QMetaObject::invokeMethod(treePanel, "applyFind");
			settle();
		}

		// ---- The Watchlist's "+ Add a path" ----
		show(0, 1200);
		AddRow watch{window, need(watchPanel, QStringLiteral("watchAddRow")), QStringLiteral("watchAdd")};
		watch.clickRest();
		// An empty field lists nothing until Down, which lists the top.
		CHECK(!watch.popupOpen());
		watch.key(Qt::Key_Down);
		CHECK(watch.popupOpen() && watch.paths() == top && watch.highlighted() == 0);
		watch.key(Qt::Key_Escape);
		CHECK(!watch.popupOpen() && watch.field()->hasActiveFocus());
		// Half typed: the best match is highlighted and the line speaks for it.
		watch.type(QStringLiteral("meas"));
		CHECK(watch.popupOpen() && watch.highlighted() == 0 && watch.paths().first() == QStringLiteral("measure"));
		SAME(watch.line(), QStringLiteral("Enter adds 3 values from measure · Tab opens it"));
		// The ghost shows what Tab writes; Tab writes it and lists the level.
		SAME(text(need(watch.row, QStringLiteral("watchAddGhost"))), QStringLiteral("ure/"));
		watch.key(Qt::Key_Tab);
		CHECK(watch.text() == QStringLiteral("measure/") && watch.highlighted() == -1);
		SAME(watch.paths(), (QStringList{QStringLiteral("measure/Voltage"), QStringLiteral("measure/Current"), QStringLiteral("measure/Power")}));
		SAME(watch.line(), QStringLiteral("Enter adds 3 values from measure · Down picks one"));
		shot(watchPanel, QStringLiteral("add-row-watchlist-1200"));
		// Enter on a group named whole adds every value under it.
		watch.key(Qt::Key_Return);
		CHECK(provider->watchCount() == 3 && watch.text().isEmpty());
		SAME(need(watchPanel, QStringLiteral("watchNotice"))->property("message").toString(), QStringLiteral("Added 3 values from measure"));
		// A subgroup one level a click; a member: "." and its values listed.
		watch.type(QStringLiteral("demo/"));
		SAME(watch.paths(), QStringList{QStringLiteral("demo/adc")});
		watch.pick(QStringLiteral("demo/adc"));
		SAME(watch.text(), QStringLiteral("demo/adc/"));
		SAME(watch.paths(), (QStringList{QStringLiteral("demo/adc/channel1"), QStringLiteral("demo/adc/Offset")}));
		watch.type(QStringLiteral("device/"));
		watch.pick(QStringLiteral("device/Config"));
		SAME(watch.text(), QStringLiteral("device/Config."));
		SAME(watch.paths(), (QStringList{QStringLiteral("device/Config.Gain"), QStringLiteral("device/Config.Enabled"),
		                                 QStringLiteral("device/Config.Taps")}));
		watch.pick(QStringLiteral("device/Config.Gain"));
		CHECK(watch.text() == QStringLiteral("device/Config.Gain") && !watch.popupOpen());
		SAME(watch.line(), QStringLiteral("Enter adds device/Config.Gain"));
		// Ctrl+Backspace: up one segment.
		watch.key(Qt::Key_Backspace, Qt::ControlModifier);
		SAME(watch.text(), QStringLiteral("device/Config."));
		watch.more(QStringLiteral("Gain"));
		watch.key(Qt::Key_Return);
		CHECK(provider->watchCount() == 4);
		// The suggestion row: glyph, path label, type in two tones, rw, note.
		watch.type(QStringLiteral("device/"));
		auto* config = watch.candidate(QStringLiteral("device/Config"));
		CHECK(config);
		CHECK(any(config, QStringLiteral("kindIcon"))->property("kind") == QStringLiteral("struct"));
		CHECK(any(config, QStringLiteral("watchAddCandidatePath"))->property("path") == QStringLiteral("device/Config"));
		CHECK(any(config, QStringLiteral("watchAddCandidateType"))->property("typeText").toString().endsWith(QStringLiteral("Config")));
		SAME(text(any(config, QStringLiteral("watchAddCandidateAccess"))), QStringLiteral("rw"));
		SAME(text(any(config, QStringLiteral("watchAddCandidateNote"))), QStringLiteral("1 of 6 watched"));
		// Refusals in words, with the glyph; Enter adds nothing.
		watch.type(QStringLiteral("control/Reset"));
		SAME(watch.line(), QStringLiteral("control/Reset is a Command: the Watchlist takes Fields. Add it to the Batch."));
		CHECK(watch.refusedLine());
		watch.key(Qt::Key_Return);
		CHECK(provider->watchCount() == 4 && watch.text() == QStringLiteral("control/Reset"));
		// No match: the list closes; Enter keeps it as a row.
		watch.type(QStringLiteral("nope/Thing"));
		CHECK(!watch.popupOpen() && !watch.refusedLine());
		SAME(watch.line(), QStringLiteral("Not on this device · Enter keeps it as a row"));
		// Typed in haste: the nearest one under its own word, and neither Enter nor Tab takes it.
		watch.type(QStringLiteral("dvstp"));
		CHECK(watch.popupOpen() && watch.highlighted() == -1 && shown(window->contentItem(), QStringLiteral("watchAddSimilar")));
		SAME(watch.line(), QStringLiteral("Write a path such as device/Config.Gain or data/Samples[3]. · Down picks a similar one"));
		shot(watchPanel, QStringLiteral("add-row-similar"));
		watch.key(Qt::Key_Return);
		CHECK(provider->watchCount() == 4 && watch.text() == QStringLiteral("dvstp"));
		watch.key(Qt::Key_Tab);
		CHECK(provider->watchCount() == 4 && watch.text() == QStringLiteral("dvstp"));
		watch.begin();
		watch.type(QStringLiteral("dvstp"));
		watch.key(Qt::Key_Down);
		CHECK(watch.highlighted() == 0 && watch.line().contains(QStringLiteral("device/Setpoint")));
		watch.type(QStringLiteral("harm/h3"));
		CHECK(watch.popupOpen() && !shown(window->contentItem(), QStringLiteral("watchAddSimilar")));
		// A click away keeps the text and adds nothing.
		watch.type(QStringLiteral("device/Setpoint"));
		QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(need(treePanel, QStringLiteral("endpointTree"))));
		settle();
		CHECK(provider->watchCount() == 4 && watch.text() == QStringLiteral("device/Setpoint"));
		// Esc closes the list, then empties the field.
		watch.begin();
		watch.type(QStringLiteral("dev"));
		CHECK(watch.popupOpen());
		watch.key(Qt::Key_Escape);
		CHECK(!watch.popupOpen() && watch.text() == QStringLiteral("dev"));
		watch.key(Qt::Key_Escape);
		CHECK(watch.text().isEmpty());
		// A pasted line naming one thing adds at once; several lines too.
		watch.begin();
		watch.paste(QStringLiteral("device/Setpoint"));
		CHECK(provider->watchCount() == 5 && watch.text().isEmpty());
		watch.paste(QStringLiteral("demo/adc/Offset\nsignals/Samples[2]"));
		CHECK(provider->watchCount() == 7 && watch.text().isEmpty());
		// A line naming nothing whole is inserted only.
		watch.paste(QStringLiteral("dem"));
		CHECK(watch.text() == QStringLiteral("dem") && provider->watchCount() == 7);
		// The same with a line break after it, as copied from an editor or a
		// terminal: inserted without the break, nothing lost.
		watch.key(Qt::Key_Escape);
		watch.key(Qt::Key_Escape);
		CHECK(watch.text().isEmpty());
		watch.begin();
		watch.paste(QStringLiteral("dem\n"));
		CHECK(watch.text() == QStringLiteral("dem") && provider->watchCount() == 7);
		// The restored text is completed again: its candidates are listed.
		QTest::qWait(400);
		CHECK(watch.popupOpen() && !watch.paths().isEmpty());
		// Narrow, a long path drops whole segments, its leaf whole - never
		// cut by characters.
		show(0, 280);
		const auto widest = watch.row->property("popupMaxWidth");
		watch.row->setProperty("popupMaxWidth", 170);
		watch.begin();
		watch.type(QStringLiteral("harm/h3"));
		CHECK(watch.popupOpen());
		auto* deep = watch.candidate(H3a);
		CHECK(deep);
		auto* deepLabel = any(deep, QStringLiteral("watchAddCandidatePath"));
		CHECK(deepLabel->property("elided").toBool() && deepLabel->property("leafFits").toBool());
		SAME(text(any(deepLabel, QStringLiteral("pathLabelLeaf"))), QStringLiteral("H3"));
		CHECK(text(any(deepLabel, QStringLiteral("pathLabelPrefix"))).contains(QStringLiteral("…")));
		watch.row->setProperty("popupMaxWidth", widest);
		watch.type(QStringLiteral("dev"));
		shot(watchPanel, QStringLiteral("add-row-watchlist-280"));
		watch.key(Qt::Key_Escape);
		watch.key(Qt::Key_Escape);

		// ---- The Batch's "+ Add a Field, Command or Service" ----
		show(1, 1200);
		need(batchPanel, QStringLiteral("batchToggle"))->setProperty("checked", true);
		settle(6);
		AddRow batch{window, need(batchPanel, QStringLiteral("batchAddRow")), QStringLiteral("batchAdd")};
		batch.clickRest();
		batch.type(QStringLiteral("control/"));
		batch.type(QStringLiteral("ctlrst"));
		CHECK(batch.popupOpen() && batch.highlighted() == -1 && shown(window->contentItem(), QStringLiteral("batchAddSimilar")));
		SAME(batch.line(), QStringLiteral("Nothing on this device matches \"ctlrst\". · Down picks a similar one"));
		batch.key(Qt::Key_Return);
		CHECK(provider->batchCount() == 0 && batch.text() == QStringLiteral("ctlrst"));
		shot(batchPanel, QStringLiteral("add-row-batch-similar"));
		// The Device tree's find keeps to what is found, and offers the nearest one as a link.
		{
			auto* search = need(treePanel, QStringLiteral("endpointSearch"));
			search->setProperty("text", QStringLiteral("ctlrst"));
			QMetaObject::invokeMethod(treePanel, "applyFind");
			settle(6);
			auto* link = need(treePanel, QStringLiteral("endpointSearchSimilar"));
			SAME(link->property("text").toString(), QStringLiteral("Similar: control/Reset"));
			CHECK(treePanel->property("findCount").toInt() == 0);
			shot(treePanel, QStringLiteral("tree-similar"));
			QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(link));
			settle(6);
			CHECK(search->property("text").toString() == QStringLiteral("control/Reset") && treePanel->property("findCount").toInt() == 1 && !shown(treePanel, QStringLiteral("endpointSearchSimilar")));
			search->setProperty("text", QString());
			QMetaObject::invokeMethod(treePanel, "applyFind");
			settle(4);
		}
		batch.begin();
		batch.type(QStringLiteral("control/"));
		// It names control whole: nothing highlighted, Enter adds all of it.
		CHECK(batch.popupOpen() && batch.highlighted() == -1);
		SAME(batch.line(), QStringLiteral("Enter adds 5 items from control: 3 reads · 1 Command · 1 Service · Down picks one"));
		CHECK(shown(window->contentItem(), QStringLiteral("batchAddKindRule")));
		shot(batchPanel, QStringLiteral("add-row-batch-1200"));
		batch.key(Qt::Key_Return);
		CHECK(provider->batchCount() == 5 && batch.text().isEmpty());
		auto* notice = need(batchPanel, QStringLiteral("batchAddNotice"));
		SAME(notice->property("message").toString(), QStringLiteral("Added 5 items from control: 3 reads · 1 Command · 1 Service"));
		CHECK(shown(batchPanel, QStringLiteral("undoNoticeLink")));
		CHECK(shown(batchPanel, QStringLiteral("batchKeepReads")));
		// The rows say what each does, by glyph and verb.
		QList<QQuickItem*> batchRows;
		collect(batchPanel, QStringLiteral("batchRow"), batchRows);
		std::sort(batchRows.begin(), batchRows.end(), [](QQuickItem* a, QQuickItem* b) { return a->y() < b->y(); });
		QStringList verbs, glyphs;
		for (auto* row : batchRows) {
			verbs << text(any(row, QStringLiteral("batchRowVerb")));
			glyphs << any(row, QStringLiteral("batchRowGlyph"))->property("kind").toString();
		}
		SAME(verbs, (QStringList{QStringLiteral("Read"), QStringLiteral("Read"), QStringLiteral("Read"), QStringLiteral("Execute"),
		                         QStringLiteral("Call")}));
		SAME(glyphs, (QStringList{QStringLiteral("value"), QStringLiteral("value"), QStringLiteral("value"), QStringLiteral("command"),
		                          QStringLiteral("service")}));
		// Until a run the status line and Execute's tooltip name what acts.
		SAME(text(need(batchPanel, QStringLiteral("batchOutcomeLabel"))),
		     QStringLiteral("Not executed yet · runs 1 Command · calls 1 Service"));
		SAME(batchPanel->property("executeTip").toString(),
		     QStringLiteral("Sends 5 items in order: runs 1 Command and calls 1 Service. This cannot be undone."));
		// "Keep only the reads": the addition's Command and Service out, one step.
		QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(need(batchPanel, QStringLiteral("batchKeepReads"))));
		settle();
		CHECK(provider->batchCount() == 3);
		SAME(text(need(batchPanel, QStringLiteral("batchOutcomeLabel"))), QStringLiteral("Not executed yet"));
		CHECK(history.undo() && provider->batchCount() == 5);
		// One Undo takes the whole addition back.
		CHECK(history.undo() && provider->batchCount() == 0);
		// Inline arguments in the row's own form; a wrong name refused in words.
		batch.begin();
		batch.type(QStringLiteral("control/Scale value=2 factor=3"));
		CHECK(batch.line().startsWith(QStringLiteral("Enter adds a call of Service control/Scale as item 1, with value 2 and factor 3")));
		batch.key(Qt::Key_Return);
		CHECK(provider->batchCount() == 1);
		batch.type(QStringLiteral("control/Scale gain=2"));
		SAME(batch.line(), QStringLiteral("control/Scale takes value and factor, not gain."));
		CHECK(batch.refusedLine());
		batch.key(Qt::Key_Return);
		CHECK(provider->batchCount() == 1);
		// VL-3b (B1): a value past its device's range is refused in the "+"
		// row in the range's words, and nothing is added.
		batch.type(QStringLiteral("control/Scale value=2 factor=20"));
		SAME(batch.line(), QStringLiteral("factor takes 0 to 10 V/V, not 20."));
		CHECK(batch.refusedLine());
		batch.key(Qt::Key_Return);
		CHECK(provider->batchCount() == 1);
		CHECK(provider->addBatchPaths({QStringLiteral("control/Scale factor=12")}).value(QStringLiteral("added")).toInt() == 0 &&
		      provider->batchCount() == 1);
		// Q2: a value typed with its unit, apart or not, is the number; past
		// the range it is refused by the number alone.
		batch.type(QStringLiteral("control/Scale value=2 factor=3 V/V"));
		CHECK(batch.line().startsWith(QStringLiteral("Enter adds a call of Service control/Scale as item 2, with value 2 and factor 3")));
		batch.type(QStringLiteral("control/Scale factor=4V/V"));
		CHECK(!batch.refusedLine() && batch.line().contains(QStringLiteral("factor 4")));
		batch.type(QStringLiteral("control/Scale factor=20V/V"));
		SAME(batch.line(), QStringLiteral("factor takes 0 to 10 V/V, not 20."));
		batch.type(QStringLiteral("control/Scale factor=4 v/v"));
		CHECK(batch.refusedLine());
		CHECK(provider->batchCount() == 1);
		// VL-3b (X1): an item holding a value past its range - as a loaded
		// project or a narrowed descriptor can leave one - stops Execute before
		// anything is sent, all or nothing, the item made current.
		{
			auto* item = provider->batchItem();
			CHECK(item && provider->selectBatch(0));
			settle();
			auto* itemValues = qvariant_cast<QAbstractItemModel*>(item->property("values"));
			CHECK(itemValues);
			QModelIndex factor;
			QMetaObject::invokeMethod(itemValues, "indexOfPath", Q_RETURN_ARG(QModelIndex, factor),
			                          Q_ARG(QString, QStringLiteral("factor")));
			bool set = false;
			QMetaObject::invokeMethod(item, "setScalarText", Q_RETURN_ARG(bool, set), Q_ARG(QModelIndex, factor),
			                          Q_ARG(QString, QStringLiteral("20")));
			QMetaObject::invokeMethod(item, "closeValue");
			settle();
			CHECK(set && provider->batchLines().value(0).contains(QStringLiteral("factor=20")));
			CHECK(provider->selectBatch(-1) || true);
			CHECK(!provider->executeBatch());
			SAME(provider->batchStatus(), QStringLiteral("Nothing was sent: item 1, control/Scale.factor = 20. Enter a number from 0 to 10 V/V."));
			CHECK(provider->batchSelection() == 0);
			QMetaObject::invokeMethod(itemValues, "indexOfPath", Q_RETURN_ARG(QModelIndex, factor),
			                          Q_ARG(QString, QStringLiteral("factor")));
			QMetaObject::invokeMethod(item, "setScalarText", Q_RETURN_ARG(bool, set), Q_ARG(QModelIndex, factor),
			                          Q_ARG(QString, QStringLiteral("3")));
			QMetaObject::invokeMethod(item, "closeValue");
			settle();
			CHECK(set && provider->batchLines().value(0).contains(QStringLiteral("factor=3")));
		}
		// VL-3b (W1): the Watchlist's write is held to the range whatever
		// brought the text - typed, saved or a default - before the first
		// reading too; nothing is sent.
		{
			const int before = provider->watchCount();
			provider->addWatchPaths({QStringLiteral("device/Config.Gain")});
			settle();
			auto* watched = provider->watchlist();
			CHECK(watched);
			const int nameRole = watched->roleNames().key("name", -1);
			int row = -1;
			for (int at = 0; at < watched->rowCount(); ++at)
				if (watched->index(at, 0).data(nameRole).toString() == QStringLiteral("device/Config.Gain"))
					row = at;
			CHECK(row >= 0);
			CHECK(!provider->writeWatch(row, QStringLiteral("20")));
			CHECK(provider->watchWriteOutcome().contains(
			    QStringLiteral("Not written: device/Config.Gain = 20. Enter a number from 0 to 10 V/V.")));
			SAME(provider->watchRangeRefusal(row, QStringLiteral("7.5")), QString());
			if (provider->watchCount() > before)
				provider->removeWatch(row);
			settle();
		}
		// VL-3g: a value's properties, what its device declares; Alt+Enter on a
		// value row of the Device tree opens them, Esc gives the tree back.
		{
			const auto facts = provider->valueProperties(QStringLiteral("device/Config.Gain"));
			CHECK(facts.value(QStringLiteral("declared")).toBool() &&
			      facts.value(QStringLiteral("unit")).toString() == QStringLiteral("V/V") &&
			      facts.value(QStringLiteral("range")).toString() == QStringLiteral("0 to 10 V/V"));
			CHECK(!provider->valueProperties(QStringLiteral("measure/Voltage")).value(QStringLiteral("declared")).toBool());
			auto* tree = need(treePanel, QStringLiteral("endpointTree"));
			tree->forceActiveFocus();
			bool opened = false;
			for (int row = 0; row < 40 && !opened; ++row) {
				QVariant result;
				QMetaObject::invokeMethod(treePanel, "showProperties", Q_RETURN_ARG(QVariant, result), Q_ARG(QVariant, row));
				opened = result.toBool();
			}
			settle();
			auto* popup = treePanel->findChild<QObject*>(QStringLiteral("valueProperties"));
			CHECK(opened && popup && popup->property("opened").toBool());
			auto* path = treePanel->findChild<QQuickItem*>(QStringLiteral("valuePropertiesPath"));
			CHECK(path && !path->property("text").toString().isEmpty());
			QTest::keyClick(window, Qt::Key_Escape);
			settle();
			CHECK(!popup->property("opened").toBool() && tree->hasActiveFocus());
			batch.begin();
		}
		// MB-1c: the Modbus map the device publishes, joined to its descriptor:
		// a value's line, a struct's by its first and last address, the
		// header in words, a count under a scope; a value's properties and
		// Details say it too.
		{
			CHECK(waitFor([&] { return provider->modbusMapState() == QStringLiteral("known"); }));
			SAME(provider->modbusMapProblem(), QString());
			SAME(provider->modbusMapSummary(),
			     QStringLiteral("unit any · port 502 · high word first · %1 values").arg(provider->modbusValues(QString())));
			SAME(provider->modbusLine(QStringLiteral("device/Config.Gain")),
			     QStringLiteral("Holding 0x0000 · 40001 · FC 03/16 · f32 · range 0 to 10 V/V"));
			SAME(provider->modbusLine(QStringLiteral("device/Config")),
			     QStringLiteral("Holding 0x0000–0x0006 · 40001–40007 · 7 registers · FC 03/06/16"));
			SAME(provider->modbusLine(QStringLiteral("measure/Voltage")),
			     QStringLiteral("Input 0x0000 · 30001 · FC 04 · f32"));
			SAME(provider->modbusLine(QStringLiteral("device/Config.Taps[2]")),
			     QStringLiteral("Holding 0x0005 · 40006 · FC 03/06/16 · u16"));
			CHECK(provider->modbusValues(QStringLiteral("measure")) == 3 &&
			      provider->modbusValues(QStringLiteral("device/Config")) == 6);
			// MB-1d: a Command and a Service where a master calls them - the
			// holding registers it writes first, with the call number, then the
			// input registers it reads, with the status.
			SAME(provider->modbusLine(QStringLiteral("control/Reset")),
			     QStringLiteral("Holding 0x0007 · 40008 · FC 03/06/16 · call number; "
			                    "Input 0x0038–0x0039 · 30057–30058 · 2 registers · FC 04 · status"));
			SAME(provider->modbusLine(QStringLiteral("control/Scale")),
			     QStringLiteral("Holding 0x000a–0x000e · 40011–40015 · 5 registers · FC 03/16 · call number 0x000e; "
			                    "Input 0x003e–0x0041 · 30063–30066 · 4 registers · FC 04 · status 0x0040"));
			SAME(provider->modbusLine(QStringLiteral("control/Scale#request.value")),
			     QStringLiteral("Holding 0x000a · 40011 · FC 03/16 · f32"));
			SAME(provider->modbusLine(QStringLiteral("control/Scale#status.code")),
			     QStringLiteral("Input 0x0041 · 30066 · FC 04 · u16"));
			CHECK(provider->modbusValues(QStringLiteral("control")) == 12 &&
			      provider->modbusValues(QStringLiteral("control/Scale")) == 6 &&
			      provider->modbusValues(QStringLiteral("actions")) == 6);
			SAME(provider->valueProperties(QStringLiteral("device/Config.Gain")).value(QStringLiteral("modbus")).toString(),
			     provider->modbusLine(QStringLiteral("device/Config.Gain")));
			SAME(provider->valueProperties(QStringLiteral("measure/Voltage")).value(QStringLiteral("modbus")).toString(),
			     QStringLiteral("Input 0x0000 · 30001 · FC 04 · f32"));
			auto* endpoints = qobject_cast<ux::EndpointModel*>(provider->endpoints());
			CHECK(endpoints && provider->selectEndpoint(endpoints->indexOfPath(QStringLiteral("device/Config"))));
			show(3, 1200);
			auto* line = need(root, QStringLiteral("endpointModbusLine"));
			SAME(line->property("text").toString(),
			     QStringLiteral("Modbus Holding 0x0000–0x0006 · 40001–40007 · 7 registers · FC 03/06/16"));
			CHECK(line->isVisible());
			// The same as facts, one a line (DE-3), beside the table of Reset, which
			// has no array; above Config's, which has one.
			const auto facts = [&] {
				const auto parts = provider->modbusFacts(provider->selection());
				return parts.join(QStringLiteral(" | "));
			};
			SAME(facts(), QStringLiteral("Holding 0x0000–0x0006 | 40001–40007, 7 registers | FC 03, 06, 16"));
			CHECK(provider->selectEndpoint(endpoints->indexOfPath(QStringLiteral("control/Reset"))));
			settle();
			CHECK(need(root, QStringLiteral("endpointFacts"))->isVisible() && !line->isVisible());
			SAME(facts(), QStringLiteral("Holding 0x0007 | 40008 | FC 03, 06, 16 | call number | "
			                             "Input 0x0038–0x0039 | 30057–30058, 2 registers | FC 04 | status"));
			SAME(line->property("text").toString(),
			     QStringLiteral("Modbus Holding 0x0007 · 40008 · FC 03/06/16 · call number; "
			                    "Input 0x0038–0x0039 · 30057–30058 · 2 registers · FC 04 · status"));
			// The Service's line as Details draws it, for review.
			CHECK(provider->selectEndpoint(endpoints->indexOfPath(QStringLiteral("control/Scale"))));
			settle();
			CHECK(line->property("text").toString().contains(QStringLiteral("call number 0x000e")));
			CHECK(window->grabWindow().save(QDir(output).filePath(QStringLiteral("modbus-details-scale.png"))));
			show(1, 1200);
			// The export: a node's values as CSV, the device's as a workbook of
			// a Map sheet and a sheet per table, read back part by part.
			SAME(provider->modbusExportName(QStringLiteral("csv")),
			     QStringLiteral("device-modbus-%1.csv").arg(QDate::currentDate().toString(Qt::ISODate)));
			const QString csvPath = QDir(output).filePath(QStringLiteral("modbus-config.csv"));
			const auto csv = provider->exportModbusMap(QStringLiteral("device/Config"), QUrl::fromLocalFile(csvPath),
			                                           QStringLiteral("csv"));
			CHECK(csv.value(QStringLiteral("saved")).toBool() && csv.value(QStringLiteral("values")).toInt() == 6);
			QFile csvFile(csvPath);
			CHECK(csvFile.open(QIODevice::ReadOnly));
			const auto csvBytes = csvFile.readAll();
			CHECK(csvBytes.startsWith("\xEF\xBB\xBF"));
			const auto csvLines = QString::fromUtf8(csvBytes.mid(3)).split(QStringLiteral("\r\n"), Qt::SkipEmptyParts);
			CHECK(csvLines.size() == 7);
			SAME(csvLines.value(0), QStringLiteral("Address,Modicon,Table,Function codes,Path,Name,Type,Served,Scale,Registers,"
			                                       "Access,Unit,Range,Default,Origin,Note,Unit id,Word order"));
			SAME(csvLines.value(1), QStringLiteral("0x0000,40001,Holding register,03/16,device/Config.Gain,Gain,f32,f32,1,2,"
			                                       "read and write,V/V,0 to 10 V/V,,automatic,,any,high word first"));
			SAME(csvLines.value(4), QStringLiteral("0x0004,40005,Holding register,03/06/16,device/Config.Taps[1],[1],u16,u16,1,1,"
			                                       "read and write,,,,automatic,,any,high word first"));
			// A Service's parts, each a row, the part after its path (MB-1d).
			const QString scalePath = QDir(output).filePath(QStringLiteral("modbus-scale.csv"));
			const auto scaleCsv = provider->exportModbusMap(QStringLiteral("control/Scale"), QUrl::fromLocalFile(scalePath),
			                                                QStringLiteral("csv"));
			CHECK(scaleCsv.value(QStringLiteral("saved")).toBool() && scaleCsv.value(QStringLiteral("values")).toInt() == 6);
			QFile scaleFile(scalePath);
			CHECK(scaleFile.open(QIODevice::ReadOnly));
			const auto scaleLines =
			    QString::fromUtf8(scaleFile.readAll().mid(3)).split(QStringLiteral("\r\n"), Qt::SkipEmptyParts);
			CHECK(scaleLines.size() == 7);
			SAME(scaleLines.value(1), QStringLiteral("0x003e,30063,Input register,04,control/Scale#response.result,result,f32,f32,1,2,"
			                                         "read only,V,-50 to 50 V,,automatic,the answer to the last call,any,high word first"));
			SAME(scaleLines.value(3), QStringLiteral("0x0041,30066,Input register,04,control/Scale#status.code,result code,u16,u16,1,1,"
			                                         "read only,,,,automatic,\"how the last call ended: 0 none, 1 done, 2 accepted, 3 busy, 4 failed, 5 invalid argument\","
			                                         "any,high word first"));
			SAME(scaleLines.value(4), QStringLiteral("0x000a,40011,Holding register,03/16,control/Scale#request.value,value,f32,f32,1,2,"
			                                         "read and write,,,,automatic,\"written with a new call number in one FC 16, neither alone\","
			                                         "any,high word first"));
			SAME(scaleLines.value(6), QStringLiteral("0x000e,40015,Holding register,03/16,control/Scale#call,call number,u16,u16,1,1,"
			                                         "read and write,,,,automatic,\"a new number calls it, written with its request in one FC 16, neither alone\","
			                                         "any,high word first"));
			const QString xlsxPath = QDir(output).filePath(QStringLiteral("modbus-device.xlsx"));
			const auto xlsx = provider->exportModbusMap(QString(), QUrl::fromLocalFile(xlsxPath), QStringLiteral("xlsx"));
			CHECK(xlsx.value(QStringLiteral("saved")).toBool() &&
			      xlsx.value(QStringLiteral("values")).toInt() == provider->modbusValues(QString()));
			QFile xlsxFile(xlsxPath);
			CHECK(xlsxFile.open(QIODevice::ReadOnly));
			const auto parts = ux::modbus_export::unzip(xlsxFile.readAll());
			QStringList partNames;
			for (const auto& part : parts)
				partNames << part.name;
			SAME(partNames, (QStringList{QStringLiteral("[Content_Types].xml"), QStringLiteral("_rels/.rels"),
			                             QStringLiteral("xl/workbook.xml"), QStringLiteral("xl/_rels/workbook.xml.rels"),
			                             QStringLiteral("xl/styles.xml"), QStringLiteral("xl/worksheets/sheet1.xml"),
			                             QStringLiteral("xl/worksheets/sheet2.xml"), QStringLiteral("xl/worksheets/sheet3.xml")}));
			if (parts.size() == 8) {
				const auto workbook = QString::fromUtf8(parts[2].bytes);
				CHECK(workbook.contains(QStringLiteral("<sheet name=\"Map\" sheetId=\"1\"")) &&
				      workbook.contains(QStringLiteral("<sheet name=\"Input registers\" sheetId=\"2\"")) &&
				      workbook.contains(QStringLiteral("<sheet name=\"Holding registers\" sheetId=\"3\"")));
				const auto facts = QString::fromUtf8(parts[5].bytes);
				CHECK(facts.contains(QStringLiteral("TCP port")) && facts.contains(QStringLiteral(">502<")) &&
				      facts.contains(QStringLiteral("high word first")) && facts.contains(QStringLiteral("the whole device")));
				const auto holding = QString::fromUtf8(parts[7].bytes);
				CHECK(holding.contains(QStringLiteral("state=\"frozen\"")) &&
				      holding.contains(QStringLiteral("<autoFilter ref=\"A1:P13\"/>")) &&
				      holding.contains(QStringLiteral("control/Scale#call")) &&
				      holding.contains(QStringLiteral("device/Config.Taps[2]")) &&
				      holding.contains(QStringLiteral("<c r=\"B2\"><v>40001</v></c>")));
			}
			// The Device tree's menu offers it for the row, and its dialog
			// saves what is under the row.
			auto* menu = treePanel->findChild<QObject*>(QStringLiteral("endpointContextMenu"));
			QVariant opened;
			CHECK(menu && QMetaObject::invokeMethod(treePanel, "openEndpointMenu", Q_RETURN_ARG(QVariant, opened),
			                                        Q_ARG(QVariant, QVariant::fromValue(endpoints->indexOfPath(QStringLiteral("device/Config")))),
			                                        Q_ARG(QVariant, true), Q_ARG(QVariant, QVariant::fromValue(treePanel)),
			                                        Q_ARG(QVariant, QVariant()), Q_ARG(QVariant, QVariant())));
			settle();
			auto* exportItem = treePanel->findChild<QObject*>(QStringLiteral("endpointMenuExportModbus"));
			CHECK(opened.toBool() && exportItem && exportItem->property("visible").toBool() &&
			      exportItem->property("enabled").toBool());
			if (exportItem)
				SAME(exportItem->property("text").toString(), QStringLiteral("Export Modbus Map of \"device/Config\"…"));
			QTest::keyClick(window, Qt::Key_Escape);
			settle();
			// The dialog is made the first time it is wanted, not with the tree.
			CHECK(!treePanel->findChild<QObject*>(QStringLiteral("modbusExportDialog")));
			QVariant made;
			CHECK(QMetaObject::invokeMethod(treePanel, "exportModbus", Q_RETURN_ARG(QVariant, made),
			                                Q_ARG(QVariant, QStringLiteral("measure"))) &&
			      made.toBool());
			settle();
			auto* dialog = treePanel->findChild<QObject*>(QStringLiteral("modbusExportDialog"));
			CHECK(dialog != nullptr);
			CHECK(dialog->property("opened").toBool() && dialog->property("values").toInt() == 3);
			dialog->setProperty("format", QStringLiteral("csv"));
			QVariant saved;
			const QString measurePath = QDir(output).filePath(QStringLiteral("modbus-measure.csv"));
			CHECK(QMetaObject::invokeMethod(dialog, "save", Q_RETURN_ARG(QVariant, saved),
			                                Q_ARG(QVariant, QUrl::fromLocalFile(measurePath))));
			CHECK(saved.toMap().value(QStringLiteral("saved")).toBool() && QFileInfo::exists(measurePath));
			CHECK(dialog->property("outcome").toString().startsWith(QStringLiteral("Saved 3 values to ")));
			QMetaObject::invokeMethod(dialog, "close");
			settle();
			// The Viewer's codec: the same bytes joined to their descriptor,
			// shown by their endpoint's ID and part without one, and a map of another
			// firmware said so; its view loads without a warning.
			const QByteArray descriptorBytes(reinterpret_cast<const char*>(completion_fixture::descriptorBytes.data()),
			                                 qsizetype(completion_fixture::descriptorBytes.size()));
			const auto fingerprint = completion_fixture::descriptor.fingerprint();
			CHECK(ux::ModbusMapContent::names(QStringLiteral("/telemetry/modbus.bin")) &&
			      ux::ModbusMapContent::signature(modbusBytes));
			ux::ModbusMapContent joined(modbusBytes, descriptorBytes, true, fingerprint);
			CHECK(joined.valid() && joined.joined() && joined.binding() == QStringLiteral("connected") &&
			      joined.rows().size() == provider->modbusValues(QString()) &&
			      joined.regions().size() == joined.rows().size() + 1);
			SAME(joined.summary(), QStringLiteral("%1 values · unit any · port 502 · high word first").arg(joined.rows().size()));
			SAME(joined.columns(), ux::modbus_export::columns());
			bool foundGain = false;
			for (const auto& row : joined.rows())
				foundGain = foundGain || row.toStringList().value(4) == QStringLiteral("device/Config.Gain");
			CHECK(foundGain && joined.text().count(QLatin1Char('\n')) == joined.rows().size());
			ux::ModbusMapContent bare(modbusBytes, QByteArray(), true, fingerprint ^ 1u);
			CHECK(bare.valid() && !bare.joined() && bare.binding() == QStringLiteral("other") &&
			      bare.joinProblem().contains(QStringLiteral("by their endpoint's ID")) &&
			      bare.rows().size() == joined.rows().size() && bare.columns().contains(QStringLiteral("Endpoint ID")) &&
			      bare.columns().contains(QStringLiteral("Part")));
			bool calledByPart = false;
			for (const auto& row : bare.rows())
				calledByPart = calledByPart || (row.toStringList().value(5) == QStringLiteral("Service call number") &&
				                                row.toStringList().value(3) == QStringLiteral("03/16"));
			CHECK(calledByPart);
			// MV-1c: Go to address and what reading a selection costs, on a map
			// with a gap, the same addresses in three tables, values up to and
			// over 125 registers and more than 2000 bits.
			{
				namespace wire = telemetry::protocol::modbus_map;
				QByteArray entries;
				std::uint32_t count = 0;
				const auto put = [](QByteArray& out, quint64 value, int size) {
					for (int i = 0; i < size; ++i)
						out.append(char(value >> (8 * i)));
				};
				const auto entry = [&](int table, int registers, int address) {
					put(entries, quint64(table), 1);
					put(entries, quint64(registers), 1);
					put(entries, quint64(address), 2);
					put(entries, count + 1, 4); // packed id
					put(entries, 0, 4);
					put(entries, 1, 1);
					put(entries, 1, 1);
					put(entries, 1, 1); // read only
					put(entries, 0, 1);
					put(entries, std::bit_cast<quint64>(1.0), 8);
					put(entries, 1, 1); // a Field's value
					put(entries, 0, 7);
					++count;
				};
				for (int i = 0; i <= 2000; ++i)
					entry(1, 1, i); // rows 0..2000, coils
				entry(3, 2, 0x10);  // 2001
				entry(3, 2, 0x12);  // 2002
				entry(3, 1, 0x16);  // 2003, after a gap
				for (int i = 0; i < 31; ++i)
					entry(4, 4, i * 4); // 2004..2034: registers 0..123
				entry(4, 1, 124);       // 2035: 125 registers in all
				entry(4, 1, 125);       // 2036: the 126th
				entry(4, 4, 126);       // 2037
				entry(4, 1, 0x9c4d);    // 2038: 40013 counted from 0
				QByteArray map("TMB1");
				put(map, 2, 1);
				put(map, 0, 3); // word order, unit, flags
				put(map, 0, 4); // port, reserved
				put(map, count, 4);
				put(map, 1, 8);
				quint64 hash = wire::fnvBasis;
				for (int i = 0; i < entries.size(); ++i)
					if (i % 32 != 15)
						hash = (hash ^ quint8(entries.at(i))) * wire::fnvPrime;
				put(map, hash, 8);
				map += entries;
				ux::ModbusMapContent plan(map, QByteArray(), false, 0);
				CHECK(plan.valid() && plan.rows().size() == int(count));
				auto* table = plan.table();
				const auto cost = [&](std::initializer_list<std::pair<int, int>> ranges) {
					table->clearPicked();
					for (const auto& [from, to] : ranges) {
						table->holdPicked();
						table->pickRange(from, to, true);
					}
					return plan.selectionWords();
				};
				SAME(cost({{2001, 2002}}), QStringLiteral("4 registers · 1 read request"));
				SAME(cost({{2001, 2003}}), QStringLiteral("5 registers · 2 read requests"));
				SAME(cost({{2001, 2001}, {2004, 2004}}), QStringLiteral("6 registers · 2 read requests"));
				SAME(cost({{2004, 2035}}), QStringLiteral("125 registers · 1 read request"));
				SAME(cost({{2004, 2036}}), QStringLiteral("126 registers · 2 read requests"));
				// A value of 4 that would cross the limit is not cut in two.
				SAME(cost({{2005, 2037}}), QStringLiteral("126 registers · 2 read requests"));
				SAME(cost({{0, 1999}}), QStringLiteral("2,000 bits · 1 read request"));
				SAME(cost({{0, 2000}}), QStringLiteral("2,001 bits · 2 read requests"));
				SAME(cost({{2000, 2001}}), QStringLiteral("2 registers · 1 bit · 2 read requests"));
				table->clearPicked();
				SAME(plan.selectionWords(), QString());

				const auto said = [&](const char* text, int current = -1) {
					return plan.lookup(QString::fromLatin1(text), current);
				};
				const auto rowsOf = [](const QVariantMap& found) {
					QList<int> rows;
					for (const auto& answer : found.value(QStringLiteral("answers")).toList())
						rows << answer.toMap().value(QStringLiteral("row")).toInt();
					return rows;
				};
				// A number that can mean two served places says both, Modicon first.
				SAME(said("40013").value(QStringLiteral("understood")).toString(),
				     QStringLiteral("Modicon 40013: holding 0x000c · from 0: holding 0x9c4d"));
				CHECK(rowsOf(said("40013")) == (QList<int>{2007, 2038}));
				SAME(said("h12").value(QStringLiteral("understood")).toString(), QStringLiteral("Holding register 0x000c"));
				SAME(said("400013").value(QStringLiteral("understood")).toString(),
				     QStringLiteral("Holding register 0x000c, Modicon 400013"));
				SAME(said("30017").value(QStringLiteral("understood")).toString(),
				     QStringLiteral("Input register 0x0010, Modicon 30017"));
				// From 0, every table that has the address, the current row's first.
				CHECK(rowsOf(said("0x10")) == (QList<int>{16, 2001, 2008}));
				CHECK(rowsOf(said("16", 2003)) == (QList<int>{2001, 16, 2008}));
				SAME(said("16", 2003).value(QStringLiteral("understood")).toString(),
				     QStringLiteral("input 0x0010 · coil 0x0010 · holding 0x0010"));
				CHECK(rowsOf(said("i0x13")) == (QList<int>{2002})); // inside a value
				CHECK(rowsOf(said("c12")) == (QList<int>{12}) && rowsOf(said("d12")).isEmpty());
				SAME(said("i20").value(QStringLiteral("none")).toString(),
				     QStringLiteral("Nothing is served at 0x0014. The next value is at 0x0016."));
				CHECK(said("i20").value(QStringLiteral("next")).toInt() == 2003);
				SAME(said("x12").value(QStringLiteral("problem")).toString(),
				     QStringLiteral("\"x12\" is no address. Try 12, 0x0c, 40013 or h12."));
				SAME(plan.addressWords(2001),
				     QStringLiteral("0x0010 to 0x0011 · 16 to 17 in decimal · 30017 to 30018 Modicon"));
				SAME(plan.addressWords(2003), QStringLiteral("0x0016 · 22 in decimal · 30023 Modicon"));
			}
			ux::ModbusMapContent broken(modbusBytes.left(40), descriptorBytes, false, 0);
			CHECK(!broken.valid() && broken.problem() == QStringLiteral("modbus.bin has a size no map has"));
			// AC-1i UX-C: an empty modbus.bin is no map, not a broken one (the SDK's
			// DeviceFileConventions.md and ModbusMap.md: "an empty file is no map"). The
			// Viewer opens it as the state "This device publishes no Modbus map" - no
			// codec problem, so no "Not a valid ... file" warning - while a malformed
			// map still warns exactly as before.
			{
				const auto writeBin = [&](const char* name, const QByteArray& bytes) {
					const QString path = QDir(output).filePath(QString::fromLatin1(name));
					QFile file(path);
					CHECK(file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(bytes) == bytes.size());
					return path;
				};
				ux::OpenFiles viewerFiles;
				ux::installTelemetryCodecs(viewerFiles);
				const auto emptyFile = writeBin("modbus-empty.bin", QByteArray());
				viewerFiles.open(emptyFile, QStringLiteral("/telemetry/modbus.bin"));
				auto* emptyOpen = viewerFiles.contentFor(emptyFile);
				CHECK(emptyOpen != nullptr);
				CHECK(emptyOpen && emptyOpen->codecProblem().isEmpty());
				auto* absent = emptyOpen ? emptyOpen->decoded() : nullptr;
				CHECK(absent != nullptr && absent->property("absent").toBool() && absent->property("problem").toString().isEmpty() &&
				      !absent->property("valid").toBool() && absent->property("rows").toList().isEmpty());
				CHECK(emptyOpen && emptyOpen->codecName() == QStringLiteral("Modbus map") &&
				      emptyOpen->codecView().toString().endsWith(QStringLiteral("ModbusMapView.qml")));
				const auto brokenFile = writeBin("modbus-broken.bin", modbusBytes.left(40));
				viewerFiles.open(brokenFile, QStringLiteral("/telemetry/modbus.bin"));
				auto* brokenOpen = viewerFiles.contentFor(brokenFile);
				CHECK(brokenOpen && brokenOpen->decoded() == nullptr &&
				      brokenOpen->codecProblem() ==
				          QStringLiteral("Not a valid Modbus map file: modbus.bin has a size no map has"));
				// MV-1c: the Viewer's Go to (Edit > Go to, Ctrl+G) reaches the map's
				// bar; a file with no map has nowhere to go.
				{
					const auto mapFile = writeBin("modbus-goto.bin", modbusBytes);
					viewerFiles.open(mapFile, QStringLiteral("/telemetry/modbus.bin"));
					auto* mapOpen = viewerFiles.contentFor(mapFile);
					CHECK(mapOpen && mapOpen->decoded() != nullptr);
					for (auto* content : {mapOpen, emptyOpen}) {
						engine.rootContext()->setContextProperty(QStringLiteral("viewedContent"), content);
						QQmlComponent viewerView(&engine);
						viewerView.setData("import QtQuick\nimport Telemetry.UX\nFileViewer { width: 900; height: 400; "
						                   "content: viewedContent }",
						                   QUrl(QStringLiteral("qrc:/test_viewer.qml")));
						std::unique_ptr<QObject> shownViewer(viewerView.create());
						CHECK(shownViewer != nullptr);
						if (auto* item = qobject_cast<QQuickItem*>(shownViewer.get())) {
							item->setParentItem(window->contentItem());
							settle();
							const bool map = content == mapOpen;
							CHECK(item->property("goable").toBool() == map);
							CHECK(QMetaObject::invokeMethod(item, "openGoTo"));
							settle();
							auto* bar = any(item, QStringLiteral("modbusMapGotoBar"));
							CHECK(bar && bar->isVisible() == map);
							auto* shown = any(item, QStringLiteral("modbusMapView"));
							CHECK(shown && !shown->property("endpointsShown").toBool());
							item->setProperty("endpointsShown", true);
							settle();
							// The bare map is of no connected device; this Viewer has none either.
							CHECK(shown->property("endpointsShown").toBool() &&
							      shown->property("endpointsAway").toString() == QStringLiteral("not connected"));
							item->setProperty("deviceConnected", true);
							settle();
							CHECK(shown->property("endpointsAway").toString().isEmpty());
							QSignalSpy asked(item, SIGNAL(endpointRequested(QString, QString)));
							CHECK(QMetaObject::invokeMethod(shown, "endpointRequested", Q_ARG(QString, QStringLiteral("a/B")),
							                                Q_ARG(QString, QStringLiteral("tree"))));
							CHECK(asked.count() == 1 && asked.at(0).at(0).toString() == QStringLiteral("a/B") &&
							      asked.at(0).at(1).toString() == QStringLiteral("tree"));
							item->setParentItem(nullptr);
						}
						shownViewer.reset();
						settle();
					}
				}
				// MV-1d: a decoded view without the endpoint names is left alone.
				{
					const auto descriptorFile = writeBin("viewed-descriptor.bin", descriptorBytes);
					viewerFiles.open(descriptorFile, QStringLiteral("/telemetry/descriptor.bin"));
					auto* opened = viewerFiles.contentFor(descriptorFile);
					CHECK(opened && opened->decoded() != nullptr);
					engine.rootContext()->setContextProperty(QStringLiteral("viewedContent"), opened);
					QQmlComponent viewerView(&engine);
					viewerView.setData("import QtQuick\nimport Telemetry.UX\nFileViewer { width: 900; height: 400; "
					                   "content: viewedContent; endpointsShown: true }",
					                   QUrl(QStringLiteral("qrc:/test_viewer_descriptor.qml")));
					std::unique_ptr<QObject> shownViewer(viewerView.create());
					CHECK(shownViewer != nullptr);
					if (auto* item = qobject_cast<QQuickItem*>(shownViewer.get())) {
						item->setParentItem(window->contentItem());
						settle();
						CHECK(!item->property("goable").toBool());
						item->setParentItem(nullptr);
					}
					shownViewer.reset();
					settle();
				}
				// The view says the state in the ordinary secondary text colour, without
				// the table or a warning.
				engine.rootContext()->setContextProperty(QStringLiteral("absentContent"), absent);
				QQmlComponent absentView(&engine);
				absentView.setData("import QtQuick\nimport Telemetry.UX\nModbusMapView { width: 900; height: 400; decoded: absentContent }",
				                   QUrl(QStringLiteral("modbus-absent-view.qml")));
				std::unique_ptr<QObject> shownAbsent(absentView.create());
				if (!shownAbsent)
					std::fprintf(stderr, "%s\n", qPrintable(absentView.errorString()));
				CHECK(shownAbsent != nullptr);
				if (auto* item = qobject_cast<QQuickItem*>(shownAbsent.get())) {
					item->setParentItem(window->contentItem());
					settle();
					auto* said = item->findChild<QQuickItem*>(QStringLiteral("modbusMapAbsent"));
					CHECK(said && said->isVisible() &&
					      said->property("text").toString() == QStringLiteral("This device publishes no Modbus map"));
					QQmlComponent roles(&engine);
					roles.setData("import QtQuick\nimport Telemetry.UX\nQtObject { property color secondary: Theme.textSecondary; property color warning: Theme.warning }",
					              QUrl(QStringLiteral("modbus-absent-roles.qml")));
					std::unique_ptr<QObject> themeRoles(roles.create());
					CHECK(themeRoles != nullptr);
					if (said && themeRoles) {
						CHECK(said->property("color").value<QColor>() == themeRoles->property("secondary").value<QColor>() &&
						      said->property("color").value<QColor>() != themeRoles->property("warning").value<QColor>());
					}
					for (const char* hidden : {"modbusMapRows", "modbusMapOtherDescriptor", "modbusMapJoinProblem", "modbusMapCopy"}) {
						auto* part = item->findChild<QQuickItem*>(QString::fromLatin1(hidden));
						CHECK(part == nullptr || !part->isVisible());
					}
					item->setParentItem(nullptr);
				}
				shownAbsent.reset();
				settle();
			}
			// UX-4a: the provider's `modbusMap` facet answers as the members it
			// forwards to; the project's kept copy (ModbusMapFile) below is the same
			// facet, and one ModbusExportDialog exports from either through its
			// typed `modbusMap` property.
			{
				ux::ModbusMap* facet = provider->modbusMap();
				CHECK(facet != nullptr && provider->property("modbusMap").value<QObject*>() == facet);
				SAME(facet->state(), provider->modbusMapState());
				SAME(facet->summary(), provider->modbusMapSummary());
				SAME(facet->problem(), provider->modbusMapProblem());
				SAME(facet->line(QStringLiteral("device/Config.Gain")), provider->modbusLine(QStringLiteral("device/Config.Gain")));
				CHECK(facet->values(QStringLiteral("control")) == 12 && facet->values(QString()) == provider->modbusValues(QString()));
				SAME(facet->exportName(QStringLiteral("csv")), provider->modbusExportName(QStringLiteral("csv")));
				CHECK(facet->connected() == provider->connected() && facet->busy() == provider->busy() &&
				      facet->history() == provider->history());
				// The facet is a facet of the provider, never QML-creatable.
				CHECK(!facet->property("exportModbusMap").isValid() && !provider->property("modbusMapState").isValid() &&
				      !provider->property("modbusMapSummary").isValid());
				QSignalSpy facetChanges(facet, &ux::PanelFacet::changed);
				Q_EMIT provider->modbusMapChanged();
				CHECK(facetChanges.count() == 1);
			}
			engine.rootContext()->setContextProperty(QStringLiteral("modbusContent"), &joined);
			QQmlComponent mapView(&engine);
			mapView.setData("import QtQuick\nimport Telemetry.UX\nModbusMapView { width: 900; height: 400; decoded: modbusContent }",
			                QUrl(QStringLiteral("modbus-map-view.qml")));
			std::unique_ptr<QObject> shownMap(mapView.create());
			if (!shownMap)
				std::fprintf(stderr, "%s\n", qPrintable(mapView.errorString()));
			CHECK(shownMap != nullptr);
			if (auto* item = qobject_cast<QQuickItem*>(shownMap.get())) {
				item->setParentItem(window->contentItem());
				settle();
				auto* rowsView = need(item, QStringLiteral("modbusMapRows"));
				auto* stayView = need(item, QStringLiteral("modbusMapRowsStay"));
				auto* pane = need(item, QStringLiteral("modbusMapTable"));
				CHECK(rowsView && stayView && pane && rowsView->property("rows").toInt() == joined.rows().size());
				// CO-1c: the map's columns the user arranges - Path moved first,
				// Modicon hidden, Path narrowed - the titles and the rows' cells
				// together, the header's gestures over the titles; Reset.
				auto* layout = item->findChild<QObject*>(QStringLiteral("modbusMapColumnLayout"));
				auto* gestures = need(item, QStringLiteral("modbusMapColumnHeader"));
				CHECK(layout && layout->property("key").toString() == QStringLiteral("viewer.modbus"));
				CHECK(column_sizing::passes(window, gestures, QStringLiteral("modbusmap"), true));
				const auto titleX = [&](const char* title) {
					auto* label = any(item, QStringLiteral("modbusMapTitle_") + QString::fromLatin1(title));
					return label && label->isVisible() ? label->mapToItem(gestures, QPointF{}).x() : -1.0;
				};
				const auto cellX = [&](const char* id) {
					for (const auto& cell : gestures->property("cells").toList())
						if (cell.toMap().value(QStringLiteral("id")).toString() == QLatin1String(id))
							return cell.toMap().value(QStringLiteral("x")).toReal();
					return -1.0;
				};
				CHECK(titleX("Address") == 0 && titleX("Path") > 0 && std::abs(cellX("Path") - titleX("Path")) < 0.5);
				bool done = false;
				CHECK(QMetaObject::invokeMethod(layout, "move", Q_RETURN_ARG(bool, done), Q_ARG(QString, QStringLiteral("Path")),
				                                Q_ARG(int, 0)));
				settle();
				CHECK(done && titleX("Path") == 0 && titleX("Address") > 0 && std::abs(cellX("Address") - titleX("Address")) < 0.5);
				// The first row's cells moved with the titles: its path first.
				const auto cellAt = [&](const char* id) -> QQuickItem* {
					const QString name = QStringLiteral("modbusMapCell_") + QString::fromLatin1(id);
					// Delegates are children of the views' items, not of the views as objects.
					std::function<QQuickItem*(QQuickItem*)> walk = [&](QQuickItem* from) -> QQuickItem* {
						if (from->objectName() == name && from->property("row").toInt() == 0 && from->isVisible())
							return from;
						for (auto* next : from->childItems())
							if (auto* found = walk(next))
								return found;
						return nullptr;
					};
					if (auto* found = walk(stayView))
						return found;
					return walk(rowsView);
				};
				auto* firstPath = cellAt("Path");
				auto* firstAddress = cellAt("Address");
				CHECK(firstPath && firstAddress && firstPath->mapToItem(gestures, QPointF{}).x() == 0 &&
				      std::abs(firstAddress->mapToItem(gestures, QPointF{}).x() - titleX("Address")) < 0.5 &&
				      firstPath->property("display").toString().contains(QLatin1Char('/')));
				CHECK(QMetaObject::invokeMethod(layout, "setShown", Q_RETURN_ARG(bool, done),
				                                Q_ARG(QString, QStringLiteral("Modicon")), Q_ARG(bool, false)));
				settle();
				CHECK(done && titleX("Modicon") < 0 && cellX("Modicon") < 0);
				const auto addressX = titleX("Address");
				CHECK(QMetaObject::invokeMethod(layout, "setWidthEms", Q_RETURN_ARG(bool, done),
				                                Q_ARG(QString, QStringLiteral("Path")), Q_ARG(double, 8.0)));
				settle();
				CHECK(done && titleX("Address") < addressX && std::abs(cellX("Address") - titleX("Address")) < 0.5);
				bool reset = false;
				CHECK(QMetaObject::invokeMethod(layout, "reset", Q_RETURN_ARG(bool, reset)));
				settle();
				CHECK(reset && titleX("Address") == 0 && titleX("Modicon") > 0);
				// MV-1b: the address pair and the path first, four columns hidden
				// until asked for, the first two staying.
				const auto ids = [&] {
					QStringList out;
					for (const auto& cell : gestures->property("cells").toList())
						out << cell.toMap().value(QStringLiteral("id")).toString();
					return out;
				};
				CHECK(pane->findChild<QObject*>(QStringLiteral("tableState"))->property("stayShown").toInt() == 2);
				CHECK(ids().value(0) == QStringLiteral("Address") && ids().value(1) == QStringLiteral("Modicon") &&
				      ids().value(2) == QStringLiteral("Path"));
				CHECK(joined.hiddenColumns() == QStringList({QStringLiteral("Name"), QStringLiteral("Default"),
				                                             QStringLiteral("Origin"), QStringLiteral("Decimal")}));
				QStringList shownIds;
				for (const auto& column : pane->property("arranged").toList())
					if (column.toMap().value(QStringLiteral("shown")).toBool())
						shownIds << column.toMap().value(QStringLiteral("id")).toString();
				CHECK(shownIds ==
				      QStringList({QStringLiteral("Address"), QStringLiteral("Modicon"), QStringLiteral("Path"),
				                   QStringLiteral("Table"), QStringLiteral("Function codes"), QStringLiteral("Access"),
				                   QStringLiteral("Type"), QStringLiteral("Served"), QStringLiteral("Registers"),
				                   QStringLiteral("Scale"), QStringLiteral("Unit"), QStringLiteral("Range"),
				                   QStringLiteral("Note")}));
				// Decimal shown: the address from 0 beside its hex, sorted as a number.
				CHECK(QMetaObject::invokeMethod(layout, "setShown", Q_RETURN_ARG(bool, done),
				                                Q_ARG(QString, QStringLiteral("Decimal")), Q_ARG(bool, true)));
				settle();
				{
					auto* shown = joined.table();
					const int decimal = shown->columnCount() - 1;
					CHECK(done && shown->heading(decimal) == QStringLiteral("Decimal") && shown->numeric(decimal));
					for (int row = 0; row < shown->rowCount(); ++row)
						CHECK(shown->cellText(row, decimal).toUInt() == shown->cellText(row, 0).toUInt(nullptr, 16));
				}
				CHECK(QMetaObject::invokeMethod(layout, "reset", Q_RETURN_ARG(bool, done)));
				settle();
				CHECK(!joined.columns().contains(QStringLiteral("Decimal")));
				// Copy whole map: every row and column in the map's own order.
				QString whole = joined.columns().join(QLatin1Char('\t'));
				for (const auto& row : joined.rows())
					whole += QLatin1Char('\n') + row.toStringList().join(QLatin1Char('\t'));
				auto* copyLink = need(item, QStringLiteral("modbusMapCopy"));
				CHECK(copyLink && QMetaObject::invokeMethod(copyLink, "clicked"));
				CHECK(QGuiApplication::clipboard()->text() == whole);
				// Sorted by address as numbers, the funnel by table and access,
				// Find over the columns shown.
				auto* table = joined.table();
				CHECK(table);
				table->sortColumn(0, true);
				for (int row = 1; row < table->rowCount(); ++row)
					CHECK(table->cellText(row - 1, 0).toUInt(nullptr, 16) >= table->cellText(row, 0).toUInt(nullptr, 16));
				table->clearSort();
				int holding = 0, written = 0;
				for (const auto& row : joined.rows()) {
					const auto cells = row.toStringList();
					holding += cells.value(2) == QStringLiteral("Holding register");
					written += cells.value(2) == QStringLiteral("Holding register") &&
					           cells.value(10) == QStringLiteral("read and write");
				}
				CHECK(table->choices().size() >= 4);
				table->toggleChoice(0, 3);
				CHECK(table->shownRows() == holding);
				table->toggleChoice(1, 1);
				CHECK(table->shownRows() == written);
				CHECK(pane->findChild<QObject*>(QStringLiteral("tableState"))->property("chosenWords").toString() == QStringLiteral("Holding registers, read and write"));
				table->clearChoices();
				CHECK(table->shownRows() == int(joined.rows().size()));
				CHECK(QMetaObject::invokeMethod(item, "openFind"));
				settle();
				CHECK(need(item, QStringLiteral("modbusMapFind"))->isVisible());
				const auto found = table->find(QStringLiteral("device/"), true, 0, 0);
				CHECK(found.value(QStringLiteral("row")).toInt() >= 0);
				CHECK(table->find(QStringLiteral("automatic"), true, 0, 0).value(QStringLiteral("row")).toInt() < 0);
				// MV-1c: the selection says its cost, the keys copy and go, the
				// menu has the map's items.
				const auto copied = [] { return QGuiApplication::clipboard()->text(); };
				table->clearFind();
				table->clearPicked();
				settle();
				rowsView->forceActiveFocus();
				CHECK(QMetaObject::invokeMethod(pane, "showCell", Q_ARG(QVariant, 0), Q_ARG(QVariant, 0)));
				table->pickRange(0, 1, false);
				settle();
				auto* count = need(item, QStringLiteral("modbusMapShown"));
				CHECK(count->property("text").toString().startsWith(QStringLiteral("2 rows selected · ")) &&
				      count->property("text").toString().contains(QStringLiteral("read request")));
				QTest::keyClick(window, Qt::Key_C, Qt::AltModifier | Qt::ShiftModifier);
				settle();
				SAME(copied(), table->columnText(QVariantList{0, 1}, joined.pathColumn()));
				CHECK(copied().count(QLatin1Char('\n')) == 1 && copied().contains(QLatin1Char('/')));
				table->clearPicked();
				const auto key = [&](Qt::Key which, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
					QTest::keyClick(window, which, modifiers);
					settle();
				};
				const auto typed = [&](const QString& text) {
					auto* field = need(item, QStringLiteral("modbusMapGotoField"));
					field->setProperty("text", text);
					settle();
					return need(item, QStringLiteral("modbusMapGotoWords"))->property("text").toString();
				};
				CHECK(item->property("goable").toBool());
				key(Qt::Key_G, Qt::ControlModifier);
				auto* bar = need(item, QStringLiteral("modbusMapGotoBar"));
				CHECK(bar->isVisible() && need(item, QStringLiteral("modbusMapGotoField"))->hasActiveFocus());
				// Understood while typed; nothing moves before Enter.
				const auto address = table->columnText(QVariantList{2}, joined.columns().at(0));
				CHECK(typed(address).contains(address));
				CHECK(typed(QStringLiteral("x12")).isEmpty());
				key(Qt::Key_Return);
				CHECK(need(item, QStringLiteral("modbusMapGotoWords"))->property("text").toString().contains(
				    QStringLiteral("is no address")));
				// Row 2 is an input register.
				const QString place = QLatin1Char('i') + address;
				CHECK(typed(place).contains(address));
				key(Qt::Key_Return);
				CHECK(!bar->isVisible() && pane->property("view").value<QQuickItem*>()->hasActiveFocus());
				const auto currentRow = [&] {
					QVariant at;
					QMetaObject::invokeMethod(pane, "current", Q_RETURN_ARG(QVariant, at));
					return at.value<QModelIndex>().row();
				};
				CHECK(currentRow() == 2);
				// Hidden by the funnel: said, and shown again from there.
				table->toggleChoice(1, 1);
				settle();
				key(Qt::Key_G, Qt::ControlModifier);
				CHECK(typed(place).contains(address));
				key(Qt::Key_Return);
				CHECK(need(item, QStringLiteral("modbusMapGotoWords"))->property("text").toString().contains(
				    QStringLiteral("hidden by the filter")));
				auto* clear = need(item, QStringLiteral("modbusMapGotoClear"));
				CHECK(clear->isVisible() && QMetaObject::invokeMethod(clear, "click"));
				settle();
				CHECK(!bar->isVisible() && table->shownRows() == int(joined.rows().size()) && currentRow() == 2);
				key(Qt::Key_Menu);
				auto* menu = item->findChild<QObject*>(QStringLiteral("modbusMapMenu"));
				CHECK(menu && menu->property("visible").toBool());
				const auto menuHas = [&](QObject* of, const char* name) {
					for (int i = 0; i < of->property("count").toInt(); ++i) {
						QQuickItem* item = nullptr;
						QMetaObject::invokeMethod(of, "itemAt", Q_RETURN_ARG(QQuickItem*, item), Q_ARG(int, i));
						QObject* sub = item ? item->property("subMenu").value<QObject*>() : nullptr;
						if ((item && item->objectName() == QLatin1String(name)) ||
						    (sub && sub->objectName() == QLatin1String(name)))
							return true;
					}
					return false;
				};
				CHECK(menuHas(menu, "modbusMapCopyPath") && menuHas(menu, "modbusMapGoToItem") &&
				      menuHas(menu, "modbusMapCopyAddress") && menuHas(menu, "tableCopyTitles"));
				CHECK(QMetaObject::invokeMethod(menu, "close"));
				settle();
				// MV-2: the Path cell of a call's part says on hover whose part
				// it is and, in Note's own words, what is written or read there.
				const auto cellTip = [&](int row, const QString& title) {
					QQmlExpression tip(qmlContext(item), item,
					                   QStringLiteral("(function(pane, row, title) { for (let at = 0; at < pane.rows.columnCount(); ++at) "
					                                  "if (pane.rows.heading(at) === title) return pane.cellTip(row, at) })"));
					auto call = tip.evaluate().value<QJSValue>();
					const auto said = call.call({engine.newQObject(pane), row, title});
					if (said.isError())
						std::fprintf(stderr, "%s\n", qPrintable(said.toString()));
					return said.toString();
				};
				QHash<QString, QString> tips;
				for (int row = 0; row < joined.rows().size(); ++row)
					tips.insert(table->columnText({row}, joined.pathColumn()), cellTip(row, joined.pathColumn()));
				const auto tipOf = [&](const char* path) { return tips.value(QString::fromLatin1(path), QStringLiteral("no such row")); };
				SAME(tipOf("control/Scale#request.value"),
				     QStringLiteral("Request of control/Scale: value\nwritten with a new call number in one FC 16, neither alone"));
				SAME(tipOf("control/Scale#call"),
				     QStringLiteral("Call number of control/Scale\na new number calls it, written with its request in one FC 16, neither alone"));
				SAME(tipOf("control/Reset#call"), QStringLiteral("Call number of control/Reset\na new number calls it"));
				SAME(tipOf("control/Scale#response.result"),
				     QStringLiteral("Response of control/Scale: result\nthe answer to the last call"));
				SAME(tipOf("control/Scale#status.number"),
				     QStringLiteral("Status of control/Scale: last call number\nthe last call served, the one the status belongs to"));
				SAME(tipOf("control/Reset#status.code"),
				     QStringLiteral("Status of control/Reset: result code\nhow the last call ended: 0 none, 1 done, 2 accepted, 3 busy, 4 failed, "
				                    "5 invalid argument"));
				// A row without a part says nothing new; the address says what it did.
				int parts = 0;
				for (auto at = tips.cbegin(); at != tips.cend(); ++at) {
					CHECK(at.key().contains(QLatin1Char('#')) == !at.value().isEmpty());
					parts += at.key().contains(QLatin1Char('#'));
				}
				CHECK(parts > 8 && parts < tips.size());
				CHECK(cellTip(0, joined.columns().at(0)).contains(QStringLiteral("in decimal")) && cellTip(0, QStringLiteral("Type")).isEmpty());
				// The pointer over the cell brings it up.
				{
					int row = 0;
					while (row < joined.rows().size() && table->columnText({row}, joined.pathColumn()) != QStringLiteral("control/Reset#status.code"))
						++row;
					CHECK(QMetaObject::invokeMethod(pane, "showCell", Q_ARG(QVariant, row), Q_ARG(QVariant, 2)));
					settle();
					std::function<QQuickItem*(QQuickItem*)> walk = [&](QQuickItem* from) -> QQuickItem* {
						if (from->objectName() == QStringLiteral("modbusMapCell_Path") && from->property("row").toInt() == row && from->isVisible())
							return from;
						for (auto* next : from->childItems())
							if (auto* found = walk(next))
								return found;
						return nullptr;
					};
					auto* cell = walk(rowsView);
					CHECK(cell);
					QTest::mouseMove(window, centre(cell) + QPoint(3, 0));
					QTest::mouseMove(window, centre(cell));
					QQmlExpression seen(qmlContext(cell), cell, QStringLiteral("ToolTip.toolTip.visible ? ToolTip.toolTip.text : \"\""));
					CHECK(waitFor([&] { return seen.evaluate().toString() == tipOf("control/Reset#status.code"); }));
					settle();
					CHECK(window->grabWindow().save(QDir(output).filePath(QStringLiteral("modbus-part-tip.png"))));
					QTest::mouseMove(window, QPoint(1, 1));
					settle();
				}
				// MV-1d: a row asks the host for its endpoint. Without a host that
				// answers there is nothing to ask.
				CHECK(!menuHas(menu, "modbusMapShowDetails"));
				CHECK(item->setProperty("endpointsShown", true));
				QSignalSpy asked(item, SIGNAL(endpointRequested(QString, QString)));
				// A member's row, and a call's part.
				int member = -1, part = -1;
				for (int row = 0; row < joined.rows().size(); ++row) {
					const auto names = joined.endpointOf(row);
					const QString value = names.value(QStringLiteral("value")).toString();
					if (member < 0 && value.startsWith(names.value(QStringLiteral("endpoint")).toString() + QLatin1Char('.')))
						member = row;
					if (part < 0 && value.isEmpty())
						part = row;
				}
				CHECK(member >= 0 && part >= 0);
				const auto menuOf = [&](int row) {
					CHECK(QMetaObject::invokeMethod(pane, "showCell", Q_ARG(QVariant, row), Q_ARG(QVariant, 2)));
					table->clearPicked();
					settle();
					rowsView->forceActiveFocus();
					key(Qt::Key_Menu);
					CHECK(menu->property("visible").toBool());
				};
				const auto choose = [&](const char* name) {
					for (int i = 0; i < menu->property("count").toInt(); ++i) {
						QQuickItem* entry = nullptr;
						QMetaObject::invokeMethod(menu, "itemAt", Q_RETURN_ARG(QQuickItem*, entry), Q_ARG(int, i));
						if (entry && entry->objectName() == QLatin1String(name)) {
							const bool able = entry->isEnabled();
							if (able)
								QMetaObject::invokeMethod(entry, "click");
							QMetaObject::invokeMethod(menu, "close");
							settle();
							return able ? entry->property("text").toString() : QString();
						}
					}
					return QString();
				};
				const auto names = joined.endpointOf(member);
				const QString endpoint = names.value(QStringLiteral("endpoint")).toString();
				const QString value = names.value(QStringLiteral("value")).toString();
				for (const auto& [name, place, path] :
				     {std::tuple{"modbusMapShowDetails", "details", endpoint}, std::tuple{"modbusMapShowInTree", "tree", endpoint},
				      std::tuple{"modbusMapWatch", "watchlist", value}, std::tuple{"modbusMapPlot", "plot", value}}) {
					asked.clear();
					menuOf(member);
					CHECK(!choose(name).isEmpty());
					CHECK(asked.count() == 1);
					SAME(asked.at(0).at(0).toString(), path);
					SAME(asked.at(0).at(1).toString(), QString::fromLatin1(place));
				}
				// MV-3: the menu is as tall as its shown items at every opening,
				// and the items of "Copy address" stand in their own menu, all
				// three shown when it opens.
				for (int opening = 1; opening <= 3; ++opening) {
					menuOf(member);
					auto* list = menu->property("contentItem").value<QQuickItem*>();
					const auto itemOf = [](QObject* of, int at) {
						QQuickItem* entry = nullptr;
						QMetaObject::invokeMethod(of, "itemAt", Q_RETURN_ARG(QQuickItem*, entry), Q_ARG(int, at));
						return entry;
					};
					const auto within = [](const QQuickItem* entry, const QQuickItem* parent) {
						while (entry && entry != parent)
							entry = entry->parentItem();
						return entry != nullptr;
					};
					qreal tall = 0;
					QObject* sub = nullptr;
					QQuickItem* opener = nullptr;
					for (int at = 0; at < menu->property("count").toInt(); ++at) {
						auto* entry = itemOf(menu, at);
						CHECK(entry);
						tall += entry->isVisible() ? entry->height() : 0;
						auto* below = entry->property("subMenu").value<QObject*>();
						if (below && below->objectName() == QStringLiteral("modbusMapCopyAddress")) {
							sub = below;
							opener = entry;
						}
					}
					CHECK(list && sub && sub->property("count").toInt() == 3);
					const auto strays = [&] {
						int out = 0;
						for (int at = 0; at < 3; ++at)
							out += within(itemOf(sub, at), list);
						return out;
					};
					CHECK(strays() == 0);
					const auto padding = menu->property("topPadding").toReal() + menu->property("bottomPadding").toReal();
					if (std::abs(menu->property("height").toReal() - tall - padding) > 0.5)
						std::fprintf(stderr, "Opening %d: the menu is %g tall, its shown items %g\n", opening,
						             menu->property("height").toReal() - padding, tall);
					CHECK(std::abs(menu->property("height").toReal() - tall - padding) <= 0.5);
					CHECK(std::abs(list->property("contentHeight").toReal() - tall) <= 0.5);
					if (opening == 1 || opening == 3)
						CHECK(opener->window()->grabWindow().save(QDir(output).filePath(QStringLiteral("modbus-menu-%1.png").arg(opening))));
					CHECK(QMetaObject::invokeMethod(sub, "open"));
					settle();
					CHECK(sub->property("visible").toBool() && strays() == 0);
					qreal below = 0;
					for (int at = 0; at < 3; ++at) {
						auto* entry = itemOf(sub, at);
						CHECK(entry->isVisible() && entry->height() > 0 && !entry->property("text").toString().isEmpty());
						CHECK(std::abs(entry->y() - below) <= 0.5);
						below += entry->height();
					}
					CHECK(sub->property("height").toReal() + 0.5 >= below);
					CHECK(QMetaObject::invokeMethod(sub, "close") && QMetaObject::invokeMethod(menu, "close"));
					settle();
				}
				// A call's part is neither watched nor plotted.
				menuOf(part);
				CHECK(menuHas(menu, "modbusMapShowDetails") && !menuHas(menu, "modbusMapWatch") &&
				      !menuHas(menu, "modbusMapPlot"));
				CHECK(QMetaObject::invokeMethod(menu, "close"));
				settle();
				// Enter is Show details.
				asked.clear();
				CHECK(QMetaObject::invokeMethod(pane, "showCell", Q_ARG(QVariant, member), Q_ARG(QVariant, 2)));
				rowsView->forceActiveFocus();
				key(Qt::Key_Return);
				CHECK(asked.count() == 1 && asked.at(0).at(1).toString() == QStringLiteral("details"));
				// Where it cannot be asked: off, with the reason, and Enter does nothing.
				CHECK(item->setProperty("endpointsAway", QStringLiteral("not connected")));
				asked.clear();
				menuOf(member);
				CHECK(menuHas(menu, "modbusMapShowDetails"));
				// The reason is not cut: the menu is as wide as its longest item.
				for (int i = 0; i < menu->property("count").toInt(); ++i) {
					QQuickItem* entry = nullptr;
					QMetaObject::invokeMethod(menu, "itemAt", Q_RETURN_ARG(QQuickItem*, entry), Q_ARG(int, i));
					CHECK(!entry || entry->implicitWidth() <= menu->property("width").toReal());
				}
				CHECK(choose("modbusMapShowDetails").isEmpty());
				key(Qt::Key_Return);
				CHECK(asked.isEmpty());
				item->setParentItem(nullptr);
			}
			shownMap.reset();
			settle();
			// Offline (MB-1c): the copy a project keeps - the connection's
			// descriptor and map in the device's folder - read back, answering
			// as the provider does, exported through the same dialog.
			const QString kept = QDir(output).filePath(QStringLiteral("devices/bench"));
			QString keepError;
			CHECK(ux::ModbusMapFile::keep(kept, descriptorBytes, modbusBytes, keepError) && keepError.isEmpty());
			CHECK(QFileInfo::exists(QDir(kept).filePath(QStringLiteral("telemetry/descriptor.bin"))) &&
			      QFileInfo::exists(QDir(kept).filePath(QStringLiteral("telemetry/modbus.bin"))));
			ux::ModbusMapFile offline;
			QSignalSpy offlineChanged(&offline, &ux::ModbusMapFile::changed);
			offline.setDeviceName(QStringLiteral("Bench A"));
			offline.setFolder(kept);
			CHECK(offline.state() == QStringLiteral("known") && offlineChanged.count() == 2 &&
			      offline.values(QString()) == provider->modbusValues(QString()) &&
			      offline.values(QStringLiteral("device/Config")) == 6);
			SAME(offline.summary(), provider->modbusMapSummary());
			SAME(offline.line(QStringLiteral("device/Config.Gain")), provider->modbusLine(QStringLiteral("device/Config.Gain")));
			CHECK(offline.line(QString()).isEmpty() && offline.line(QStringLiteral("device/Nothing")).isEmpty());
			// A map of one value reads "1 value" from a connected device and from a
			// project's copy alike: the provider said "1 values".
			{
				static telemetry::modbus::Server<completion_fixture::oneMap> oneServer;
				oneServer.setTcpPort(502);
				QByteArray oneBytes;
				std::array<std::byte, 64> piece{};
				resource::Cursor at = 0;
				for (bool more = true; more;) {
					const auto read = oneServer.file().read(at, piece);
					CHECK(read.status == resource::Status::Ok);
					oneBytes.append(reinterpret_cast<const char*>(piece.data()), qsizetype(read.written));
					at = read.next;
					more = !read.eof && read.status == resource::Status::Ok;
				}
				const QByteArray oneDescriptor(reinterpret_cast<const char*>(completion_fixture::oneDescriptorBytes.data()),
				                               qsizetype(completion_fixture::oneDescriptorBytes.size()));
				inspector_qml::TcpDemoServer onePeer;
				onePeer.setDescriptorOverride(oneDescriptor);
				onePeer.setModbusMap(oneBytes);
				CHECK(onePeer.listen());
				host::ConnectionSession oneConnection;
				ux::QtConnectionBinding oneBinding{&oneConnection};
				auto* oneProvider = oneBinding.createProvider();
				CHECK(oneConnection.connectTcpReference(QStringLiteral("127.0.0.1"), onePeer.port()));
				CHECK(waitFor([&] { return oneProvider->modbusMapState() == QStringLiteral("known"); }));
				const QString oneWords = QStringLiteral("unit any · port 502 · high word first · 1 value");
				SAME(oneProvider->modbusMapSummary(), oneWords);
				CHECK(oneProvider->modbusValues(QString()) == 1);
				const QString oneKept = QDir(output).filePath(QStringLiteral("devices/one"));
				QString oneError;
				CHECK(ux::ModbusMapFile::keep(oneKept, oneDescriptor, oneBytes, oneError));
				ux::ModbusMapFile oneOffline;
				oneOffline.setFolder(oneKept);
				SAME(oneOffline.summary(), oneWords);
				oneConnection.disconnect();
				// A project's copy whose modbus.bin is empty - the device said it has no
				// map - is "absent" with no problem, descriptor kept beside it or not.
				{
					const QString emptyKept = QDir(output).filePath(QStringLiteral("devices/empty-map"));
					CHECK(QDir().mkpath(QDir(emptyKept).filePath(QStringLiteral("telemetry"))));
					QFile emptyMap(QDir(emptyKept).filePath(QStringLiteral("telemetry/modbus.bin")));
					CHECK(emptyMap.open(QIODevice::WriteOnly | QIODevice::Truncate));
					emptyMap.close();
					ux::ModbusMapFile noMap;
					noMap.setFolder(emptyKept);
					CHECK(noMap.state() == QStringLiteral("absent") && noMap.problem().isEmpty());
				}
			}
			SAME(offline.exportName(QStringLiteral("xlsx")),
			     QStringLiteral("bench-a-modbus-%1.xlsx").arg(QDate::currentDate().toString(Qt::ISODate)));
			dialog->setProperty("modbusMap", QVariant::fromValue<QObject*>(&offline));
			QMetaObject::invokeMethod(dialog, "exportTo", Q_ARG(QVariant, QString()));
			settle();
			CHECK(dialog->property("values").toInt() == provider->modbusValues(QString()));
			dialog->setProperty("format", QStringLiteral("xlsx"));
			const QString offlinePath = QDir(output).filePath(QStringLiteral("modbus-offline.xlsx"));
			QVariant offlineSaved;
			CHECK(QMetaObject::invokeMethod(dialog, "save", Q_RETURN_ARG(QVariant, offlineSaved),
			                                Q_ARG(QVariant, QUrl::fromLocalFile(offlinePath))));
			CHECK(offlineSaved.toMap().value(QStringLiteral("saved")).toBool());
			QFile offlineFile(offlinePath);
			CHECK(offlineFile.open(QIODevice::ReadOnly) && ux::modbus_export::unzip(offlineFile.readAll()).size() == 8);
			QMetaObject::invokeMethod(dialog, "close");
			dialog->setProperty("modbusMap", QVariant::fromValue<QObject*>(provider->modbusMap()));
			settle();
			// A device that publishes no map keeps none; a copy whose
			// descriptor went missing is unreadable, and says so.
			CHECK(ux::ModbusMapFile::keep(kept, descriptorBytes, QByteArray(), keepError) &&
			      !QFileInfo::exists(QDir(kept).filePath(QStringLiteral("telemetry/modbus.bin"))));
			offline.reload();
			CHECK(offline.state() == QStringLiteral("absent") && offline.values(QString()) == 0 &&
			      !offline.exportTo(QString(), QUrl::fromLocalFile(offlinePath), QStringLiteral("csv"))
			           .value(QStringLiteral("saved")).toBool());
			CHECK(ux::ModbusMapFile::keep(kept, descriptorBytes, modbusBytes, keepError) &&
			      QFile::remove(QDir(kept).filePath(QStringLiteral("telemetry/descriptor.bin"))));
			offline.reload();
			SAME(offline.problem(), QStringLiteral("no descriptor is kept beside its modbus.bin"));
			CHECK(offline.state() == QStringLiteral("unreadable"));
			batch.begin();
		}
		// path = value for one value of a struct Field: the Field is written
		// whole, and a Batch cannot keep what was not given as the device has
		// it, so the line is refused in words that name the Field - never
		// added as a write that sends zero for the rest.
		batch.type(QStringLiteral("device/Config.Gain = 2"));
		CHECK(batch.refusedLine() && batch.line().contains(QStringLiteral("device/Config is written whole")) &&
		      batch.line().contains(QStringLiteral("cannot keep what you did not give")));
		batch.key(Qt::Key_Return);
		CHECK(provider->batchCount() == 1);
		{
			const auto pasted = provider->addBatchPaths({QStringLiteral("device/Config.Gain = 2"), QStringLiteral("device/Config.Enabled = true")});
			CHECK(pasted.value(QStringLiteral("added")).toInt() == 0 && provider->batchCount() == 1 &&
			      pasted.value(QStringLiteral("message")).toString().contains(QStringLiteral("device/Config is written whole")));
		}
		batch.type(QStringLiteral("measure/Voltage"));
		batch.key(Qt::Key_Return);
		CHECK(provider->batchCount() == 2);
		// Ctrl+C copies every item in that form; a Batch pastes into a Batch.
		auto* list = need(batchPanel, QStringLiteral("batchList"));
		list->forceActiveFocus();
		QTest::keyClick(window, Qt::Key_C, Qt::ControlModifier | Qt::ShiftModifier);
		settle();
		const auto copied = QGuiApplication::clipboard()->text();
		CHECK(copied == QStringLiteral("control/Scale value=2 factor=3\nmeasure/Voltage"));
		CHECK(provider->clearBatch() && provider->batchCount() == 0);
		batch.begin();
		batch.paste(copied);
		CHECK(provider->batchCount() == 2);
		SAME(provider->batchLines().join(QLatin1Char('\n')), copied);
		// A click away never adds: a stray click must not schedule a Command.
		batch.type(QStringLiteral("control/Reset"));
		QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(need(treePanel, QStringLiteral("endpointTree"))));
		settle();
		CHECK(provider->batchCount() == 2 && batch.text() == QStringLiteral("control/Reset"));
		// Changes off: a group's reads join, what acts is left out, in words
		// with "Allow changes".
		CHECK(provider->clearBatch());
		provider->setAllowMutations(false);
		batch.begin();
		batch.type(QStringLiteral("control/"));
		SAME(batch.line(), QStringLiteral("Changes are off: Enter adds the 3 reads; 1 Command and 1 Service left out. · Down picks one"));
		CHECK(shown(batch.row, QStringLiteral("batchAddAllowChanges")));
		batch.key(Qt::Key_Return);
		CHECK(provider->batchCount() == 3);
		SAME(notice->property("message").toString(),
		     QStringLiteral("Added 3 items from control: 3 reads · 1 Command and 1 Service left out: changes are off"));
		CHECK(shown(batchPanel, QStringLiteral("batchAllowChanges")) && !shown(batchPanel, QStringLiteral("batchKeepReads")));
		// At 280 px.
		show(1, 280);
		batch.begin();
		batch.type(QStringLiteral("con"));
		CHECK(batch.popupOpen() && batch.highlighted() == 0);
		shot(batchPanel, QStringLiteral("add-row-batch-280"));
		batch.key(Qt::Key_Escape);
		batch.key(Qt::Key_Escape);
		CHECK(provider->clearBatch());
		provider->setAllowMutations(true);

		// ---- DD-2: a group dropped on the Batch brings everything ----
		show(1, 1200);
		auto* tree = qobject_cast<ux::EndpointModel*>(provider->endpoints());
		CHECK(tree);
		// The badge counts by kind; what acts in the primary text with its glyph.
		{
			QVariant counts;
			CHECK(QMetaObject::invokeMethod(treePanel, "badgeCounts", Q_RETURN_ARG(QVariant, counts),
			                                Q_ARG(QVariant, QVariant::fromValue(tree->indexOfGroupPath(QStringLiteral("control")))),
			                                Q_ARG(QVariant, QVariant::fromValue(QVariantList{}))));
			const auto map = counts.toMap();
			CHECK(map.value(QStringLiteral("fields")).toInt() == 3 && map.value(QStringLiteral("commands")).toInt() == 1 &&
			      map.value(QStringLiteral("services")).toInt() == 1);
			auto* badge = treePanel->findChild<QQuickItem*>(QStringLiteral("dragBadge"));
			CHECK(badge);
			QMetaObject::invokeMethod(badge, "makeCounted", Q_ARG(QVariant, QStringLiteral("group")), Q_ARG(QVariant, QStringLiteral("control")),
			                          Q_ARG(QVariant, QString{}), Q_ARG(QVariant, counts));
			settle();
			SAME(text(any(badge, QStringLiteral("dragBadgeFields"))), QStringLiteral("3 Fields"));
			SAME(text(any(badge, QStringLiteral("dragBadgeCommands"))), QStringLiteral("1 Command"));
			SAME(text(any(badge, QStringLiteral("dragBadgeServices"))), QStringLiteral("1 Service"));
		}
		// The menu and Ctrl+B words name the Commands and Services too.
		{
			QVariant words;
			const auto plan = provider->dropPlan({item("group", "control")}, QStringLiteral("batch"));
			CHECK(QMetaObject::invokeMethod(treePanel, "actionText", Q_RETURN_ARG(QVariant, words), Q_ARG(QVariant, plan),
			                                Q_ARG(QVariant, QStringLiteral("batch"))));
			SAME(words.toString(), QStringLiteral("Add 5 items to the Batch · 1 Command · 1 Service"));
		}
		auto* listColumn = need(batchPanel, QStringLiteral("batchListColumn"));
		const auto batchAt = centre(listColumn);
		std::unique_ptr<QMimeData> mixed(payload({item("group", "control")}));
		enter(window, batchAt, mixed.get());
		// DD-1: the "+" row is the landing slot - where and how many by kind,
		// the parts that act with their glyphs; the whole sentence its detail.
		{
			auto* landing = need(batchPanel, QStringLiteral("batchAddLanding"));
			SAME(text(need(landing, QStringLiteral("batchAddLandingText"))), QStringLiteral("items 1-5: 3 reads"));
			QList<QQuickItem*> acts;
			collect(landing, QStringLiteral("batchAddLandingActs"), acts);
			CHECK(acts.size() == 2 && text(acts[0]) == QStringLiteral("1 Command") && text(acts[1]) == QStringLiteral("1 Service"));
			SAME(need(batchPanel, QStringLiteral("batchAddRow"))->property("landingDetail").toString(),
			     QStringLiteral("Drop to add 5 items as items 1-5: 3 reads · 1 Command · 1 Service"));
			CHECK(!shown(batchPanel, QStringLiteral("batchDropText")) && shown(batchPanel, QStringLiteral("batchDropFrame")));
			shot(batchPanel, QStringLiteral("batch-landing-slot"));
		}
		drop(window, batchAt, mixed.get());
		CHECK(!shown(batchPanel, QStringLiteral("batchDropFrame")));
		CHECK(provider->batchCount() == 5);
		SAME(notice->property("message").toString(), QStringLiteral("Added 5 items from control: 3 reads · 1 Command · 1 Service"));
		CHECK(shown(batchPanel, QStringLiteral("batchKeepReads")) && shown(batchPanel, QStringLiteral("undoNoticeLink")));
		shot(batchPanel, QStringLiteral("batch-mixed-drop"));
		// The guard where it matters: Execute's tooltip, the status line.
		QTest::mouseMove(window, centre(need(batchPanel, QStringLiteral("executeBatchButton"))));
		QTest::qWait(1000);
		settle();
		shot(batchPanel, QStringLiteral("batch-execute-guard"));
		QTest::mouseMove(window, centre(listColumn));
		// One Undo takes the whole drop.
		CHECK(history.undo() && provider->batchCount() == 0);
		// A refused drop says why after the release: changes off, Commands only.
		provider->setAllowMutations(false);
		std::unique_ptr<QMimeData> calls(payload({item("group", "actions")}));
		enter(window, batchAt, calls.get());
		CHECK(!drop(window, batchAt, calls.get()));
		CHECK(provider->batchCount() == 0);
		SAME(notice->property("message").toString(), QStringLiteral("Changes are off. Allow changes to add a Command or a Service."));
		CHECK(shown(batchPanel, QStringLiteral("batchAddNoticeGlyph")) && shown(batchPanel, QStringLiteral("batchAllowChanges")));
		provider->setAllowMutations(true);

		// ---- BA-5: a Batch longer than one transfer ----
		// The demo admits 32 items, 4,096 request bytes and a 64 KiB reply in
		// one transfer; nothing is executed here (the client's check runs one).
		{
			// One paste reads a Field once; a recipe may read it again, item by item.
			const auto addPairs = [&](int pairs) {
				int added = 0;
				for (int at = 0; at < pairs; ++at)
					added += provider->addBatchPaths({QStringLiteral("device/Setpoint"), QStringLiteral("measure/Voltage")})
					             .value(QStringLiteral("added")).toInt();
				return added;
			};
			CHECK(addPairs(35) == 70 && provider->batchCount() == 70);
			auto* toggle = need(batchPanel, QStringLiteral("batchToggle"));
			toggle->setProperty("checked", true);
			settle(10);
			SAME(toggle->property("countText").toString(), QStringLiteral("70 items · 3 transfers"));
			const auto transfers = provider->batchTransfers();
			CHECK(transfers.size() == 3);
			const auto second = transfers.value(1).toMap();
			CHECK(second.value(QStringLiteral("first")).toInt() == 33 && second.value(QStringLiteral("last")).toInt() == 64 &&
			      second.value(QStringLiteral("state")).toString() == QStringLiteral("draft"));
			SAME(second.value(QStringLiteral("why")).toString(),
			     QStringLiteral("Transfer 2 ends at item 64: the device takes 32 items in one transfer."));
			SAME(provider->batchStatus(),
			     QStringLiteral("Not executed yet · values from different transfers are read at different moments"));
			SAME(batchPanel->property("executeTip").toString(),
			     QStringLiteral("Sends 70 items in 3 transfers, in order. This cannot be undone."));
			SAME(batchPanel->property("limitsWords").toString(),
			     QStringLiteral("This device takes up to 32 items, 4,096 request bytes and 65,535 reply bytes in one "
			                    "transfer. The Batch holds 1,024 items at most."));
			// Each transfer opens with its header, the first too: its items and its state.
			// The list makes its section items in no set order: found by their section.
			// It makes them only in view, and 70 added items may leave it
			// anywhere (the first header was missing on one Windows run): at
			// its top first.
			auto* list = need(batchPanel, QStringLiteral("batchList"));
			QMetaObject::invokeMethod(list, "positionViewAtBeginning");
			settle(6);
			QList<QQuickItem*> headers;
			collect(batchPanel, QStringLiteral("batchTransferHeader"), headers);
			QQuickItem* first = nullptr;
			for (auto* header : headers)
				if (header->property("section").toString() == QStringLiteral("1"))
					first = header;
			CHECK(first);
			SAME(text(need(first, QStringLiteral("batchTransferTitle"))), QStringLiteral("Transfer 1 of 3 · items 1-32"));
			SAME(text(need(first, QStringLiteral("batchTransferState"))), QString(QChar(0x2013)));
			CHECK(eval(first, QStringLiteral("Accessible.role === Accessible.Heading")).toBool());
			// An item says its transfer.
			QList<QQuickItem*> rows;
			collect(batchPanel, QStringLiteral("batchRow"), rows);
			QQuickItem* itemOne = nullptr;
			for (auto* row : rows)
				if (row->property("index").toInt() == 0)
					itemOne = row;
			CHECK(itemOne);
			SAME(eval(itemOne, QStringLiteral("Accessible.name")).toString(),
			     QStringLiteral("Item 1, transfer 1 of 3, Read Field device/Setpoint, not run yet"));
			shot(batchPanel, QStringLiteral("batch-70-transfers"));
			// The second transfer's header in view.
			list->setProperty("contentY", 28.0 * 22); // rows 29-32, then transfer 2s header
			settle(6);
			shot(batchPanel, QStringLiteral("batch-70-transfers-boundary"));
			list->setProperty("contentY", 0);
			// The Batch holds 1,024 items at most, refused in words beyond.
			toggle->setProperty("checked", false);
			CHECK(addPairs(477) == 954);
			toggle->setProperty("checked", true);
			CHECK(provider->batchCount() == 1024);
			const auto past = provider->checkBatchPath(QStringLiteral("measure/Current"));
			CHECK(past.value(QStringLiteral("status")).toString() == QStringLiteral("full"));
			SAME(past.value(QStringLiteral("message")).toString(), QStringLiteral("The Batch holds 1,024 items at most. Remove one first."));
			SAME(toggle->property("countText").toString(), QStringLiteral("1,024 items · 32 transfers"));
			CHECK(provider->clearBatch() && provider->batchCount() == 0);
			settle();
			SAME(toggle->property("countText").toString(), QStringLiteral("0 items"));
		}

		// ---- Part A's leftover: Ctrl+B from the tree offers "Keep only the reads" ----
		{
			QVariant done;
			CHECK(QMetaObject::invokeMethod(treePanel, "dropOnTarget", Q_RETURN_ARG(QVariant, done),
			                                Q_ARG(QVariant, QVariantList{item("group", "control")}), Q_ARG(QVariant, QStringLiteral("batch"))));
			settle();
			CHECK(provider->batchCount() == 5 && shown(treePanel, QStringLiteral("treeKeepReads")));
			CHECK(QMetaObject::invokeMethod(treePanel, "keepOnlyReads", Q_RETURN_ARG(QVariant, done)) && done.toBool());
			settle();
			CHECK(provider->batchCount() == 3 && !shown(treePanel, QStringLiteral("treeKeepReads")));
			SAME(need(treePanel, QStringLiteral("endpointWatchSelectionStatus"))->property("message").toString(),
			     QStringLiteral("Removed 2 Commands and Services from the Batch; the reads stay"));
			CHECK(history.undo() && provider->batchCount() == 5);
			CHECK(provider->clearBatch());
		}

		// ---- BA-7: Duplicate, from the row's menu and with Ctrl+D ----
		{
			CHECK(provider->addBatchPaths({QStringLiteral("device/Setpoint")}).value(QStringLiteral("added")).toInt() == 1);
			settle();
			auto* duplicateItem = batchPanel->findChild<QObject*>(QStringLiteral("batchMenuDuplicate"));
			CHECK(duplicateItem && duplicateItem->property("text").toString() == QStringLiteral("Duplicate\tCtrl+D"));
			QVariant done;
			CHECK(QMetaObject::invokeMethod(batchPanel, "duplicateItem", Q_RETURN_ARG(QVariant, done), Q_ARG(QVariant, 0)) &&
			      done.toBool());
			settle();
			CHECK(provider->batchCount() == 2 &&
			      provider->batchLines() == QStringList({QStringLiteral("device/Setpoint"), QStringLiteral("device/Setpoint")}));
			SAME(notice->property("message").toString(), QStringLiteral("Duplicated device/Setpoint as item 2"));
			list->forceActiveFocus();
			QTest::keyClick(window, Qt::Key_D, Qt::ControlModifier);
			settle();
			CHECK(provider->batchCount() == 3 && list->property("currentIndex").toInt() == 2);
			CHECK(history.undo() && provider->batchCount() == 2);
			CHECK(provider->clearBatch());
		}

		// ---- DD-1: motion that explains, and none with reduced motion ----
		{
			auto* batchRow = need(batchPanel, QStringLiteral("batchAddRow"));
			auto* enterAnimation = batchRow->findChild<QObject*>(QStringLiteral("batchAddLandingEnter"));
			CHECK(enterAnimation);
			// The badge's picture, for the ghost a refusal draws.
			auto* badge = treePanel->findChild<QQuickItem*>(QStringLiteral("dragBadge"));
			CHECK(badge);
			QMetaObject::invokeMethod(badge, "make", Q_ARG(QVariant, QStringLiteral("group")), Q_ARG(QVariant, QStringLiteral("actions")),
			                          Q_ARG(QVariant, QStringLiteral("2 Commands")));
			CHECK(waitFor([&] { return !badge->property("image").toUrl().isEmpty(); }));
			const auto badged = [&](const QVariantList& items) {
				auto* data = payload(items);
				auto object = QJsonDocument::fromJson(data->data(QStringLiteral("application/x-telemetry-paths"))).object();
				object.insert(QStringLiteral("badge"), QJsonObject{{QStringLiteral("url"), badge->property("image").toUrl().toString()},
				                                                   {QStringLiteral("width"), badge->width()},
				                                                   {QStringLiteral("height"), badge->height()}});
				data->setData(QStringLiteral("application/x-telemetry-paths"), QJsonDocument(object).toJson(QJsonDocument::Compact));
				return data;
			};
			// The source row of a drag: the tree's "actions" row.
			const auto sourceRow = [&]() -> QQuickItem* {
				QList<QQuickItem*> rows;
				collect(treePanel, QStringLiteral("endpointRow"), rows);
				for (auto* row : rows)
					if (row->property("pathText").toString() == QStringLiteral("actions"))
						return row;
				return nullptr;
			};
			const auto ghosts = [&] { return eval(batchPanel, QStringLiteral("DropGhost.made")).toInt(); };
			for (const bool reduced : {false, true}) {
				eval(batchPanel, reduced ? QStringLiteral("Motion.reduced = true") : QStringLiteral("Motion.reduced = false"));
				settle();
				CHECK(batchPanel->property("reducedMotion").toBool() == reduced &&
				      batchRow->property("reducedMotion").toBool() == reduced);
				// Hover enters: the slot rises in, or appears at once.
				QSignalSpy entering(enterAnimation, SIGNAL(runningChanged(bool)));
				std::unique_ptr<QMimeData> reads(payload({item("group", "measure")}));
				enter(window, batchAt, reads.get());
				CHECK(shown(batchPanel, QStringLiteral("batchAddLanding")));
				CHECK(reduced ? entering.isEmpty() : !entering.isEmpty());
				SAME(text(need(batchPanel, QStringLiteral("batchAddLandingText"))), QStringLiteral("items 1-3: 3 reads"));
				if (!reduced)
					shot(batchPanel, QStringLiteral("batch-landing-reads"));
				// Accepted: the new rows settle in as one block.
				const int settledBefore = batchPanel->property("settleStarts").toInt();
				CHECK(drop(window, batchAt, reads.get()));
				settle();
				CHECK(provider->batchCount() == 3);
				const int settled = batchPanel->property("settleStarts").toInt() - settledBefore;
				CHECK(reduced ? settled == 0 : settled == 3);
				CHECK(!batchRow->property("landing").toBool());
				// The source rows carried: their fill lifts in, at once with reduced motion.
				QVariant done;
				CHECK(QMetaObject::invokeMethod(treePanel, "liftCarried", Q_RETURN_ARG(QVariant, done),
				                                Q_ARG(QVariant, QVariantList{QStringLiteral("actions")})));
				auto* source = sourceRow();
				CHECK(source && source->property("carried").toBool());
				CHECK(source->property("carryMoving").toBool() == !reduced);
				if (reduced)
					CHECK(need(source, QStringLiteral("endpointRowCarried"))->opacity() == 1.0);
				// Refused in this window: the source draws the ghost back to the row,
				// then the fill fades; with reduced motion no ghost, the words say it.
				provider->setAllowMutations(false);
				std::unique_ptr<QMimeData> calls(badged({item("group", "actions")}));
				const int before = ghosts();
				enter(window, batchAt, calls.get());
				CHECK(shown(batchPanel, QStringLiteral("batchAddLandingGlyph")));
				SAME(text(need(batchPanel, QStringLiteral("batchAddLandingText"))),
				     QStringLiteral("Changes are off. Allow changes to add a Command or a Service."));
				if (!reduced)
					shot(batchPanel, QStringLiteral("batch-landing-refused"));
				CHECK(!drop(window, batchAt, calls.get()));
				CHECK(ghosts() == before); // the target leaves the return to the source
				SAME(notice->property("message").toString(), QStringLiteral("Changes are off. Allow changes to add a Command or a Service."));
				CHECK(QMetaObject::invokeMethod(treePanel, "dragEnded", Q_RETURN_ARG(QVariant, done),
				                                Q_ARG(QVariant, QVariant::fromValue(static_cast<QObject*>(source))),
				                                Q_ARG(QVariant, 0)));
				CHECK(ghosts() == before + (reduced ? 0 : 1));
				CHECK(waitFor([&] { return !source->property("carried").toBool(); }, 1500));
				// Refused from another window: the ghost shrinks where it was released.
				eval(batchPanel, QStringLiteral("Motion.dragWindow = null"));
				std::unique_ptr<QMimeData> elsewhere(badged({item("group", "actions")}));
				enter(window, batchAt, elsewhere.get());
				CHECK(!drop(window, batchAt, elsewhere.get()));
				CHECK(ghosts() == before + (reduced ? 0 : 2));
				provider->setAllowMutations(true);
				CHECK(provider->clearBatch());
				settle(12);
			}
			// Back to the system's setting.
			eval(batchPanel, QStringLiteral("Motion.reduced = undefined"));
			CHECK(!eval(batchPanel, QStringLiteral("Motion.overridden")).toBool());
		}
		// The Watchlist: a Command refused, said after the release.
		show(0, 1200);
		const auto watchAt = centre(need(watchPanel, QStringLiteral("watchlistView")));
		std::unique_ptr<QMimeData> command(payload({item("command", "control/Reset")}));
		enter(window, watchAt, command.get());
		CHECK(!drop(window, watchAt, command.get()));
		SAME(need(watchPanel, QStringLiteral("watchNotice"))->property("message").toString(),
		     QStringLiteral("Commands and Services are not values; the Watchlist takes Fields."));

		// ---- The Plot's "+ Value" ----
		show(2, 1200);
		const auto watchedBefore = provider->watchCount();
		const auto plotAt = centre(plotPanel);
		enter(window, plotAt, command.get());
		CHECK(!drop(window, plotAt, command.get()));
		SAME(text(need(plotPanel, QStringLiteral("plotNoticeText"))), QStringLiteral("Commands and Services are not values; the Plot draws Fields."));
		// ---- Values dragged from the Watchlist onto the Plot ----
		// One row, and a selection of two by a row of it, in the List and in the Tree.
		{
			auto* traces = qobject_cast<ux::WatchTraces*>(provider->watchTraces());
			CHECK(traces && traces->plotted().isEmpty());
			const QStringList both{QStringLiteral("measure/Current"), QStringLiteral("measure/Voltage")};
			const auto row = [&](const QString& path) {
				QList<QQuickItem*> rows;
				collect(watchPanel, QStringLiteral("watchlistRow"), rows);
				for (auto* each : rows)
					if (each->property("name").toString() == path)
						return each;
				throw std::runtime_error("no row " + path.toStdString());
			};
			const auto pick = [&](const QString& path, Qt::KeyboardModifiers with) {
				QTest::mouseClick(window, Qt::LeftButton, with, centre(need(row(path), QStringLiteral("watchRowLeaf"))));
				settle();
			};
			for (const char* view : {"watchViewList", "watchViewTree"})
				for (const bool several : {false, true}) {
					show(0, 1200);
					eval(watchPanel, QStringLiteral("rows.tree = %1").arg(QLatin1String(view) == QLatin1String("watchViewTree") ? "true" : "false"));
					settle();
					pick(QStringLiteral("measure/Power"), Qt::NoModifier); // another row is the selection until then
					if (several) {
						pick(both[0], Qt::NoModifier);
						pick(both[1], Qt::ControlModifier);
					}
					const auto carried = drawnAway(window, row(both[1]));
					if (!carried)
						std::fprintf(stderr, "%s, %s: the row was not drawn away\n", view, several ? "two values" : "one value");
					CHECK(carried);
					const auto said = QJsonDocument::fromJson(carried->data(QStringLiteral("application/x-telemetry-paths"))).object();
					SAME(said.value(QStringLiteral("from")).toString(), QStringLiteral("watchlist"));
					auto paths = said.value(QStringLiteral("paths")).toVariant().toStringList();
					SAME(carried->text(), paths.join(QLatin1Char('\n')));
					paths.sort();
					const auto want = several ? both : QStringList{both[1]};
					SAME(paths, want);
					show(2, 1200);
					enter(window, plotAt, carried.get());
					CHECK(shown(plotPanel, QStringLiteral("plotDropFrame")));
					CHECK(drop(window, plotAt, carried.get()));
					auto drawn = traces->plotted();
					drawn.sort();
					SAME(drawn, want);
					for (const auto& path : drawn)
						traces->unplot(path);
					settle();
				}
			show(0, 1200);
			CHECK(provider->watchCount() == watchedBefore);
			eval(watchPanel, QStringLiteral("rows.tree = false"));
			show(2, 1200);
		}
		auto* chip = need(plotPanel, QStringLiteral("plotAddChip"));
		CHECK(chip->isEnabled());
		// Empty, it says where its values come from: it takes them from both (MS-1).
		SAME(plotPanel->property("emptyText").toString(), QStringLiteral("Add a value from the Device tree or the Watchlist to plot it."));
		// Insert with the Plot focused opens it.
		plotPanel->forceActiveFocus();
		QTest::keyClick(window, Qt::Key_Insert);
		settle();
		AddRow plot{window, need(plotPanel, QStringLiteral("plotAddRow")), QStringLiteral("plotAdd")};
		CHECK(plot.field()->hasActiveFocus());
		plot.type(QStringLiteral("measure/"));
		SAME(plot.line(), QStringLiteral("Enter plots 3 values from measure · 16 free curves of 16 · Down picks one"));
		CHECK(shown(plot.row, QStringLiteral("plotAddCheckColor")));
		shot(plotPanel, QStringLiteral("add-row-plot-1200"));
		plot.key(Qt::Key_Return);
		auto* traces = qobject_cast<ux::WatchTraces*>(provider->watchTraces());
		CHECK(traces && traces->plotted().size() == 3 && provider->watchCount() == watchedBefore);
		// What it plots shows in the list: "on Plot" after the curve's colour.
		plot.begin();
		plot.type(QStringLiteral("measure/"));
		auto* voltage = plot.candidate(QStringLiteral("measure/Voltage"));
		CHECK(voltage);
		SAME(text(any(voltage, QStringLiteral("plotAddCandidateNote"))), QStringLiteral("on Plot"));
		plot.type(QStringLiteral("control/Reset"));
		SAME(plot.line(), QStringLiteral("control/Reset is a Command: the Plot draws values."));
		CHECK(plot.refusedLine());
		// Past 8 curves: the warning; and a new Plot, where the host has several.
		plot.type(QStringLiteral("power"));
		plot.key(Qt::Key_Return);
		CHECK(traces->plotted().size() == 8);
		plot.begin();
		plot.type(QStringLiteral("device/Config"));
		CHECK(plot.line().contains(QStringLiteral("past 8 curves colours are hard to tell apart")));
		CHECK(!shown(plotPanel, QStringLiteral("plotAddNewPlot")) && !shown(plotPanel, QStringLiteral("plotAddNewPlotWhy")));
		// The one Plot of its window says nothing of others, and Ctrl+Enter is Enter.
		const auto eight = traces->plotted();
		plot.type(QStringLiteral("device/Setpoint"));
		plot.key(Qt::Key_Return, Qt::ControlModifier);
		CHECK(traces->plotted().size() == 9);
		SAME(text(need(plotPanel, QStringLiteral("plotNoticeText"))), QStringLiteral("Plotted device/Setpoint"));
		traces->unplot(QStringLiteral("device/Setpoint"));
		// Several: the panel asks its host for one, with what the row names.
		CHECK(plotPanel->setProperty("newPlotAvailable", true));
		QSignalSpy wanted(plotPanel, SIGNAL(newPlot(QVariant)));
		plot.begin();
		plot.type(QStringLiteral("device/Config"));
		CHECK(need(plotPanel, QStringLiteral("plotAddNewPlot"))->isEnabled());
		plot.key(Qt::Key_Return, Qt::ControlModifier);
		CHECK(wanted.size() == 1 && traces->plotted() == eight);
		SAME(wanted.last().first().toStringList(), QStringList{QStringLiteral("device/Config")});
		SAME(text(plot.field()), QString{});
		// The list of what a part of a name fits stays clear of the link.
		plot.type(QStringLiteral("setpo"));
		CHECK(plot.popupOpen() && plot.highlighted() == 0);
		shot(plotPanel, QStringLiteral("add-row-new-plot"));
		QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(need(plotPanel, QStringLiteral("plotAddNewPlot"))));
		settle();
		CHECK(wanted.size() == 2 && traces->plotted() == eight);
		SAME(wanted.last().first().toStringList(), QStringList{QStringLiteral("device/Setpoint")});
		// MS-1. An element is drawn already: said so, as of any value. The list has the array's elements as one row,
		// which is no path, and that row was asked about in its place.
		CHECK(provider->plotPaths({QStringLiteral("signals/Samples[3]")}).value(QStringLiteral("added")).toInt() == 1);
		settle();
		plot.begin();
		plot.type(QStringLiteral("signals/Samples[3]"));
		SAME(plot.line(), QStringLiteral("signals/Samples[3] is on the Plot already."));
		CHECK(plot.refusedLine() && !shown(plotPanel, QStringLiteral("plotAddNewPlot")));
		// More values than this Plot has free curves, and another one holds them: offered, as past 8. Enter alone adds nothing.
		// Where a person sees it, too: the legend scrolls past three rows of chips, and more of them came while the
		// row was open.
		const auto inView = [&](QQuickItem* item) {
			auto* scroll = need(plotPanel, QStringLiteral("plotLegendScroll"));
			const auto at = item->mapRectToItem(scroll, QRectF(0, 0, item->width(), item->height()));
			return at.top() >= -1 && at.bottom() <= scroll->height() + 1;
		};
		const auto offered = [&](const char* typed, const char* words) {
			const auto before = wanted.size();
			const auto drawn = traces->plotted();
			plot.type(QString::fromLatin1(typed));
			SAME(plot.line(), QString::fromUtf8(words));
			CHECK(plot.refusedLine());
			CHECK(shown(plotPanel, QStringLiteral("plotAddNewPlot")));
			CHECK(inView(plot.field()) && inView(need(plotPanel, QStringLiteral("plotAddNewPlot"))));
			if (traces->plotted().size() == 16)
				shot(plotPanel, QStringLiteral("add-row-plot-full"));
			plot.key(Qt::Key_Return);
			CHECK(wanted.size() == before && traces->plotted() == drawn);
			plot.key(Qt::Key_Return, Qt::ControlModifier);
			CHECK(wanted.size() == before + 1 && traces->plotted() == drawn);
			SAME(wanted.last().first().toStringList(), QStringList{QString::fromLatin1(typed)});
			SAME(text(plot.field()), QString{});
		};
		offered("signals", "Can't plot 13 values: this Plot has 7 free curves of its 16.");
		// No free curve at all.
		CHECK(provider->plotPaths({QStringLiteral("signals/Samples")}).value(QStringLiteral("added")).toInt() == 7);
		settle();
		CHECK(traces->plotted().size() == 16);
		plot.begin();
		offered("device/Setpoint", "This Plot is full: take a curve off with ×.");
		offered("signals/Points[1].x", "This Plot is full: take a curve off with ×.");
		// Nothing another Plot could draw: a path that names nothing, a Command, a value that is here.
		for (const auto* none : {"nope/Thing", "control/Reset", "measure/Voltage"}) {
			plot.type(QString::fromLatin1(none));
			CHECK(plot.refusedLine() && !shown(plotPanel, QStringLiteral("plotAddNewPlot")));
			plot.key(Qt::Key_Return, Qt::ControlModifier);
			CHECK(wanted.size() == 5);
		}
		plot.type(QString{});
		for (const auto& path : traces->plotted())
			if (path.startsWith(QStringLiteral("signals/")))
				traces->unplot(path);
		settle();
		CHECK(traces->plotted() == eight && plotPanel->setProperty("newPlotAvailable", false));
		plot.begin();
		plot.key(Qt::Key_Escape);
		plot.key(Qt::Key_Escape);
		CHECK(!chip->property("open").toBool());
		show(2, 280);
		plot.begin();
		plot.type(QStringLiteral("dev"));
		// Narrow, the legend scrolls its chips but keeps the open row in view.
		{
			auto* scroll = need(plotPanel, QStringLiteral("plotLegendScroll"));
			const auto at = plot.field()->mapRectToItem(scroll, QRectF(0, 0, plot.field()->width(), plot.field()->height()));
			CHECK(at.top() >= -1 && at.bottom() <= scroll->height() + 1);
		}
		shot(plotPanel, QStringLiteral("add-row-plot-280"));
		plot.key(Qt::Key_Escape);
		plot.key(Qt::Key_Escape);

		object.reset();
		connection.disconnect();
		settle();
		CHECK(warnings == 0);
		std::printf("Path completion checks=%d warnings=%d\n", checks, warnings);
		return 0;
	} catch (const std::exception& error) {
		std::fprintf(stderr, "Path completion check failed after %d checks: %s\n", checks, error.what());
		return 1;
	}
}
