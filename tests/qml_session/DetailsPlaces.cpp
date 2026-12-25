// Where everything stands in Details and in the Batch's item (DE-3), over a
// real session: every button, the first row and the endpoint's facts at one
// place in every state; the facts beside the table, or above it where a value
// its type can hold would be cut; the columns from the left; the focus never
// on the button beside the one that went. An array's table stands as in 1.1.
// Every scenario runs by itself (PanelChecks.hpp). TELEMETRY_SHOTS=<folder>
// keeps a picture of every state. MIT.
#include <Telemetry/TelemetrySession.hpp>
#include <Telemetry/UX/ColumnArrangement.hpp>
#include <Telemetry/UX/DynamicConfiguratorProvider.hpp>
#include <Telemetry/UX/DynamicModels.hpp>
#include <integration/modbus/Server.hpp>
#include <integration/qt/DeviceListener.hpp>
#include <integration/tcp/DeviceServer.hpp>
#include <integration/telemetry/v3/IdentityFile.hpp>
#include <telemetry/Telemetry.hpp>
#include "PanelChecks.hpp"
#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtGui/QFontMetricsF>
#include <QtGui/QGuiApplication>
#include <QtGui/QImage>
#include <QtQml/QJSValue>
#include <QtQml/QQmlApplicationEngine>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtQuickControls2/QQuickStyle>
#include <QtTest/QTest>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <utility>

namespace ux = telemetry::ux;
namespace qt = telemetry::integration::qt;
namespace tcp = telemetry::integration::tcp;
using namespace checks;

// ---- The device: a structure, one value, calls, long names, an array ----
namespace adc {
enum class Mode : std::uint8_t { Idle, Sampling, Hold };
struct Config {
	std::uint16_t RateHz = 1000;
	Mode mode = Mode::Idle;
	bool Averaging = false;
};
struct ScaleRequest {
	float value = 0, factor = 1;
};
struct ScaleReply {
	float result = 0;
};
struct MeasureRequest {
	std::uint8_t Channel = 0;
	std::uint16_t Samples = 16;
};
} // namespace adc
namespace drive {
enum class OverloadAction : std::uint8_t { Warn, RampDown, DecelerateThenStop };
struct ThermalOverload {
	float RatedMotorCurrent = 42.5F;
	std::uint32_t ThermalTimeConstantHeating = 900;
	OverloadAction ActionOnOverload = OverloadAction::DecelerateThenStop;
};
struct EarthFaultDetection {
	float ResidualCurrentThreshold = 0.3F;
	bool DetectionEnabled = true;
};
struct ProtectionSettings {
	ThermalOverload MotorThermalOverload;
	EarthFaultDetection EarthFault;
};
} // namespace drive
namespace dac {
struct Tuning {
	std::uint8_t Order = 3;
	std::array<std::uint16_t, 8> Levels{};
	std::uint8_t Shift = 1;
};
// A value over more rows than a pane shows.
struct Profile {
	std::uint16_t Limit = 1000;
	std::array<std::uint8_t, 200> Points{};
};
// The same array sent and answered.
struct EchoRequest {
	std::array<std::uint8_t, 8> Parts{};
};
struct EchoReply {
	std::array<std::uint8_t, 8> Parts{};
};
} // namespace dac
template<>
struct telemetry::reflection::TypeReflection<dac::Tuning> {
	static constexpr auto limits = telemetry::memberLimits(telemetry::range("Levels", 1, 1000), telemetry::unit("Levels", "mV"));
};
template<>
struct telemetry::reflection::TypeReflection<dac::Profile> {
	static constexpr auto limits = telemetry::memberLimits(telemetry::range("Limit", 1, 50000));
};
template<>
struct telemetry::reflection::TypeReflection<adc::Config> {
	static constexpr auto limits = telemetry::memberLimits(telemetry::range("RateHz", 1, 50000), telemetry::unit("RateHz", "Hz"));
};
template<>
struct telemetry::reflection::TypeReflection<adc::ScaleRequest> {
	static constexpr auto limits = telemetry::memberLimits(telemetry::unit("value", "V"));
};
template<>
struct telemetry::reflection::TypeReflection<adc::ScaleReply> {
	static constexpr auto limits = telemetry::memberLimits(telemetry::unit("result", "V"), telemetry::range("result", 0, 300));
};
template<>
struct telemetry::reflection::TypeReflection<drive::ThermalOverload> {
	static constexpr auto limits =
	    telemetry::memberLimits(telemetry::range("RatedMotorCurrent", 0.1, 1000), telemetry::unit("RatedMotorCurrent", "A"),
	                            telemetry::range("ThermalTimeConstantHeating", 1, 10000), telemetry::unit("ThermalTimeConstantHeating", "s"));
};

namespace {
adc::Config config{};
float gain = 1;
drive::ProtectionSettings settings{};
std::array<float, 32> wave{};
std::array<std::uint8_t, 12> taps{};
std::array<std::uint8_t, 200> table{};
dac::Tuning tuning{};
dac::Profile profile{};
unsigned writes = 0, executed = 0;
// The number under check in everything the device was sent, with its name.
std::vector<std::pair<std::string_view, int>> sent;
// Told in the middle of a write, before the device answers it.
std::function<void()> onWrite;
// ... and in the middle of a read, a Command and a Service.
std::function<void()> onWork;
void work()
{
	if (const auto told = std::exchange(onWork, {}))
		told();
}
adc::Config getConfig() noexcept { return config; }
telemetry::WriteResult setConfig(const adc::Config& value) noexcept
{
	++writes;
	if (const auto told = std::exchange(onWrite, {}))
		told();
	sent.emplace_back("RateHz", value.RateHz);
	if (value.RateHz == 7777) // for a reason it does not declare
		return telemetry::WriteResult::InvalidValue;
	config = value;
	return telemetry::WriteResult::Applied;
}
float getGain() noexcept
{
	work();
	return gain;
}
telemetry::WriteResult setGain(const float& value) noexcept
{
	++writes;
	if (const auto told = std::exchange(onWrite, {}))
		told();
	sent.emplace_back("", int(std::lround(value))); // a Field that is one value: no name
	gain = value;
	return telemetry::WriteResult::Applied;
}
drive::ProtectionSettings getSettings() noexcept { return settings; }
telemetry::WriteResult setSettings(const drive::ProtectionSettings& value) noexcept
{
	settings = value;
	return telemetry::WriteResult::Applied;
}
std::array<float, 32> getWave() noexcept { return wave; }
std::array<std::uint8_t, 12> getTaps() noexcept { return taps; }
telemetry::WriteResult setTaps(const std::array<std::uint8_t, 12>& value) noexcept
{
	++writes;
	sent.emplace_back("[3]", value[3]);
	taps = value;
	return telemetry::WriteResult::Applied;
}
std::array<std::uint8_t, 200> getTable() noexcept { return table; }
telemetry::WriteResult setTable(const std::array<std::uint8_t, 200>& value) noexcept
{
	++writes;
	table = value;
	return telemetry::WriteResult::Applied;
}
dac::EchoReply echo(const dac::EchoRequest& request) noexcept
{
	sent.emplace_back("Parts[3]", request.Parts[3]);
	return {request.Parts};
}
dac::Tuning getTuning() noexcept { return tuning; }
telemetry::WriteResult setTuning(const dac::Tuning& value) noexcept
{
	++writes;
	tuning = value;
	return telemetry::WriteResult::Applied;
}
dac::Profile getProfile() noexcept { return profile; }
telemetry::WriteResult setProfile(const dac::Profile& value) noexcept
{
	++writes;
	sent.emplace_back("Limit", value.Limit);
	sent.emplace_back("Points[3]", value.Points[3]);
	profile = value;
	return telemetry::WriteResult::Applied;
}
telemetry::CommandResult measure(const adc::MeasureRequest& request) noexcept
{
	++executed;
	sent.emplace_back("Channel", request.Channel);
	work();
	return request.Channel < 9 ? telemetry::CommandResult::Executed : telemetry::CommandResult::InvalidValue;
}
telemetry::CommandResult stop() noexcept
{
	++executed;
	return telemetry::CommandResult::Executed;
}
adc::ScaleReply scale(const adc::ScaleRequest& request) noexcept
{
	sent.emplace_back("value", int(std::lround(request.value)));
	work();
	return {request.value * request.factor};
}

constexpr telemetry::Model model{
    telemetry::group("demo",
                     telemetry::group("adc", telemetry::group("channel1", telemetry::field<&getGain, &setGain>("Gain").range(0, 10)),
                                      telemetry::field<&getConfig, &setConfig>("Config"), telemetry::field<&getWave>("Wave")),
                     telemetry::service<&scale>("Scale"), telemetry::command<&measure>("Measure"), telemetry::command<&stop>("Stop")),
    telemetry::group("drive", telemetry::field<&getSettings, &setSettings>("Settings")),
    telemetry::group("dac", telemetry::field<&getTaps, &setTaps>("Taps"), telemetry::field<&getTuning, &setTuning>("Tuning"),
                     telemetry::field<&getTable, &setTable>("Table"), telemetry::field<&getProfile, &setProfile>("Profile"),
                     telemetry::service<&echo>("Echo"))};
constexpr auto map = telemetry::modbus::map<model>();

struct Place {
	double x = 0, y = 0, width = 0, height = 0;
	bool operator==(const Place& other) const
	{
		const auto near = [](double a, double b) { return std::abs(a - b) < 0.51; };
		return near(x, other.x) && near(y, other.y) && near(width, other.width) && near(height, other.height);
	}
};

// The design's widths are drawn in Segoe UI. DejaVu Sans, what a Linux build
// has, writes the same words wider, and there the same places need more room:
// a width is this much more of what the design says.
double stretch()
{
	static const double value = [] {
		auto font = QGuiApplication::font();
		font.setPixelSize(100);
		const double here = QFontMetricsF(font).horizontalAdvance(QStringLiteral("Changes are off. Allow changes to write this Field."));
		constexpr double segoe = 2210;
		std::printf("  the font writes %.2f times as wide as Segoe UI\n", here / segoe);
		return std::max(1.0, here / segoe);
	}();
	return value;
}
double drawn(double width) { return std::ceil(width * stretch()); }
const std::array<double, 2>& widths()
{
	static const std::array both{drawn(700), drawn(1100)};
	return both;
}
// The design's two, 700 and 1,100 px, as this font needs them.
double px700() { return widths()[0]; }
double px1100() { return widths()[1]; }

struct Bench {
	resource::telemetry::v3::IdentityFile identity;
	telemetry::modbus::Server<map> modbus;
	tcp::DeviceServer<model, {.rxBytes = 4096, .txBytes = 32768, .files = 1, .modbus = true}> server{
	    modbus, resource::file(telemetry::protocol::identity::path, identity)};
	qt::DeviceListener listener{server};
	QQmlApplicationEngine engine;
	QQuickWindow* window = nullptr;
	ux::TelemetrySession* session = nullptr;
	ux::DynamicConfiguratorProvider* provider = nullptr;
	QQuickItem* details = nullptr;
	QQuickItem* batch = nullptr;

	// The device as it leaves the works.
	static void anew()
	{
		config = {};
		gain = 1;
		settings = {};
		writes = executed = 0;
		sent.clear();
		onWrite = onWork = {};
		for (std::size_t at = 0; at < wave.size(); ++at)
			wave[at] = float(at) * 0.25F;
		for (std::size_t at = 0; at < taps.size(); ++at)
			taps[at] = std::uint8_t(10 + at);
		for (std::size_t at = 0; at < table.size(); ++at)
			table[at] = std::uint8_t(at);
		profile = {};
		tuning = {};
		for (std::size_t at = 0; at < tuning.Levels.size(); ++at)
			tuning.Levels[at] = std::uint16_t(100 + at);
	}
	explicit Bench(double width = px700())
	{
		anew();
		ux::ColumnStore::instance()->setLayouts({}); // the widths a scenario before gave
		CHECK(identity.set("PLACE-0001", "Bench", "Test device", "1.0"));
		CHECK(server.fault() == tcp::DeviceServerFault::None && listener.listen());
		engine.loadFromModule("DetailsPlaces", "Places");
		CHECK(!engine.rootObjects().isEmpty());
		window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
		session = window->property("session").value<ux::TelemetrySession*>();
		CHECK(window && session && QTest::qWaitForWindowExposed(window));
		session->setReconnectInterval(0);
		provider = session->provider();
		details = window->findChild<QQuickItem*>(QStringLiteral("details"));
		batch = window->findChild<QQuickItem*>(QStringLiteral("batch"));
		CHECK(details && batch);
		wide(width);
		open();
		provider->setAllowMutations(true);
	}
	void open()
	{
		session->setPort(int(listener.port()));
		CHECK(session->open() && await([&] { return session->connected(); }));
		CHECK(await([&] { return provider->connected() && endpoint(provider->endpoints(), QStringLiteral("demo/adc/Config")).isValid(); }));
		CHECK(await([&] { return provider->modbusMap()->state() == QStringLiteral("known"); }));
		settle();
	}
	void settle()
	{
		CHECK(await([&] { return !provider->busy() && !provider->batchPending(); }));
		calm(window);
		CHECK(await([&] { return !provider->busy() && !provider->batchPending(); }));
	}
	void wide(double width)
	{
		window->setProperty("paneWidth", width);
		calm(window);
	}
	void cut()
	{
		listener.disconnectClient();
		CHECK(await([&] { return !session->connected() && !provider->connected() && !provider->busy(); }));
		calm(window);
	}
	void allow(bool on)
	{
		provider->setAllowMutations(on);
		calm(window);
	}
	void pick(const char* path)
	{
		CHECK(provider->selectEndpoint(endpoint(provider->endpoints(), QLatin1String(path))));
		settle();
	}
	QModelIndex row(const char* path)
	{
		QModelIndex index;
		QMetaObject::invokeMethod(provider->values(), "indexOfPath", Q_RETURN_ARG(QModelIndex, index), Q_ARG(QString, QLatin1String(path)));
		return index;
	}
	// Picked again, with nothing edited, from the device as it left the works.
	void again(const char* path)
	{
		anew();
		provider->cancelEdit();
		window->setProperty("paneHeight", 500);
		pick("demo/Stop");
		pick(path);
	}
	void type(const char* path, const char* value)
	{
		CHECK(provider->setScalarText(row(path), QLatin1String(value)));
		calm(window);
	}
	QQuickItem* item(const char* name, QQuickItem* in = nullptr) { return visual(in ? in : details, name); }
	QQuickItem* need(const char* name, QQuickItem* in = nullptr)
	{
		auto* found = item(name, in);
		// A table made again draws its rows a turn or two later.
		if (!found)
			await([&] { return (found = item(name, in)) != nullptr; }, 2000);
		if (!found)
			std::printf("  not there: %s\n", name);
		CHECK(found != nullptr);
		return found;
	}
	// Where an item stands in the panel.
	Place place(const char* name, QQuickItem* in = nullptr)
	{
		auto* scope = in ? in : details;
		auto* found = need(name, scope);
		const auto rect = found->mapRectToItem(scope, QRectF(0, 0, found->width(), found->height()));
		return {rect.x(), rect.y(), rect.width(), rect.height()};
	}
	// The row of a value on show.
	QQuickItem* shownRow(const char* path, QQuickItem* in = nullptr)
	{
		QQuickItem* found = nullptr;
		const std::function<void(QQuickItem*)> look = [&](QQuickItem* one) {
			if (!one->isVisible() || found)
				return;
			if (one->objectName() == QStringLiteral("valueRow") && one->property("rowPath").toString() == QLatin1String(path))
				found = one;
			for (auto* child : one->childItems())
				look(child);
		};
		await([&] { return look(in ? in : details), found != nullptr; }, 2000);
		CHECK(found != nullptr);
		return found;
	}
	// A cell of a row, in the panel: its name, value, range or type.
	Place cell(const char* path, const char* name)
	{
		auto* label = need(name, shownRow(path));
		const auto rect = label->mapRectToItem(details, QRectF(0, 0, label->width(), label->height()));
		return {rect.x(), rect.y(), rect.width(), rect.height()};
	}
	QQuickItem* openCell(const char* path)
	{
		auto* value = shownRow(path)->property("valueItem").value<QQuickItem*>();
		CHECK(value);
		const auto where = value->mapToScene(QPointF(value->width() / 2, 8)).toPoint();
		QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, where);
		if (!await([&] { return value->property("open").toBool(); }, 1000))
			std::printf("  %s does not open: canOpen %d locked %d editable %d stale %d; %s\n", path, value->property("canOpen").toBool(), value->property("locked").toBool(),
			            value->property("editable").toBool(), value->property("stale").toBool(), qPrintable(status()));
		CHECK(value->property("open").toBool());
		return value;
	}
	void keys(const char* text)
	{
		for (const char* one = text; *one; ++one)
			QTest::keyClick(window, *one);
		calm(window);
	}
	void key(Qt::Key code, Qt::KeyboardModifiers with = Qt::NoModifier)
	{
		QTest::keyClick(window, code, with);
		calm(window);
	}
	QString status(QQuickItem* in = nullptr) { return need("endpointStatusLine", in)->property("text").toString(); }
	// The quiet line under a row's value; empty where there is none.
	QString caption(const char* path, QQuickItem* in = nullptr)
	{
		auto* line = item("valueCaption", shownRow(path, in));
		return line ? line->property("text").toString() : QString{};
	}
	double em() { return engine.singletonInstance<QObject*>("Telemetry", "Type")->property("bodyPixels").toDouble(); }

	// The Batch, open beside its list, with one item picked.
	QQuickItem* batchPane(const char* path)
	{
		auto* folded = visual(batch, "batchToggle");
		CHECK(folded && folded->setProperty("checked", true));
		CHECK(await([&] { return provider->batchSupported(); }));
		CHECK(provider->addBatchPaths({QLatin1String(path)}).value(QStringLiteral("refused")).toList().isEmpty());
		CHECK(provider->selectBatch(0));
		settle();
		auto* pane = need("batchItemPane", batch);
		// The pane opens from no height, and has a scroll bar until it has its
		// own: on a busy machine that takes longer than a turn or two.
		QElapsedTimer still, whole;
		still.start();
		whole.start();
		const char* const edge = provider->batchItem()->property("commandSelected").toBool() || provider->batchItem()->property("serviceSelected").toBool()
		                             ? "endpointSelectionTitle"
		                             : "batchReadButton";
		auto seen = place(edge, pane);
		while (still.elapsed() < 250 && whole.elapsed() < 10000) {
			QTest::qWait(20);
			if (const auto now = place(edge, pane); !(now == seen)) {
				seen = now;
				still.restart();
			}
		}
		CHECK(still.elapsed() >= 250);
		return pane;
	}

	void shot(const QString& name)
	{
		static const auto folder = qEnvironmentVariable("TELEMETRY_SHOTS");
		if (folder.isEmpty())
			return;
		QTest::mouseMove(window, QPoint(window->width() - 2, window->height() - 2));
		QTest::qWait(120);
		const auto image = window->grabWindow();
		const double ratio = image.devicePixelRatio();
		const auto crop = [&](QQuickItem* of, const QString& as) {
			const auto rect = of->mapRectToScene(of->boundingRect());
			CHECK(image.copy(QRectF(rect.topLeft() * ratio, rect.size() * ratio).toAlignedRect()).save(folder + QLatin1Char('/') + as + QStringLiteral(".png")));
		};
		CHECK(QDir().mkpath(folder));
		crop(details, name);
	}
	void shotOf(QQuickItem* pane, const QString& name)
	{
		static const auto folder = qEnvironmentVariable("TELEMETRY_SHOTS");
		if (folder.isEmpty())
			return;
		calm(window);
		const auto image = window->grabWindow();
		const auto rect = pane->mapRectToScene(pane->boundingRect());
		CHECK(QDir().mkpath(folder) && image.copy(rect.toAlignedRect()).save(folder + QLatin1Char('/') + name + QStringLiteral(".png")));
	}
};

QString at(const char* name, double width) { return QStringLiteral("%1-%2").arg(QLatin1String(name)).arg(width); }

// ---- What the checks look at ----
constexpr std::array plainEndpoints{"demo/adc/Config", "demo/adc/channel1/Gain", "demo/Scale", "demo/Measure", "demo/Stop", "drive/Settings"};

void say(const char* what, const Place& place) { std::printf("  %s at %g, %g, %g x %g\n", what, place.x, place.y, place.width, place.height); }
void same(const char* what, const Place& now, const Place& before, int line)
{
	if (!(now == before)) {
		say(what, now);
		say("  before", before);
	}
	checks::check(now == before, line, what);
}
#define SAME(what, now, before) same(what, now, before, __LINE__)

// "Size: 4 bytes", "Modbus: Holding 0x0000 | 40001": the facts as they read.
QStringList factsOf(Bench& bench, QQuickItem* in = nullptr)
{
	QStringList out, words;
	collect(bench.need("endpointFacts", in), words);
	static const QStringList labels{"Item", "Kind", "Type", "Size", "Request", "Response", "ID", "Modbus"};
	for (const auto& word : words)
		if (labels.contains(word))
			out << word + QStringLiteral(": ");
		else
			out.last() += (out.last().endsWith(QStringLiteral(": ")) ? QString() : QStringLiteral(" | ")) + word;
	return out;
}
// Every text of the tables that is cut with "…".
QStringList cutTexts(Bench& bench, QQuickItem* in = nullptr)
{
	QStringList out;
	const std::function<void(QQuickItem*)> look = [&](QQuickItem* one) {
		if (!one->isVisible() || one->width() <= 0 || one->height() <= 0)
			return;
		if (one->property("truncated").toBool())
			out << QStringLiteral("%1 (%2 wide, needs %3)").arg(one->property("text").toString()).arg(one->width()).arg(one->implicitWidth());
		for (auto* child : one->childItems())
			look(child);
	};
	for (const char* table : {"valueSection", "responseSection"})
		if (auto* section = bench.item(table, in))
			look(section);
	return out;
}
double right(const Place& place) { return place.x + place.width; }
// Where a table's words and digits really end: the painted text's right edge.
double inkEnd(Bench& bench, const char* path)
{
	auto* text = bench.need("valueText", bench.shownRow(path));
	const double painted = text->property("contentWidth").toDouble();
	const auto rect = text->mapRectToItem(bench.details, QRectF(0, 0, text->width(), text->height()));
	return text->property("effectiveHorizontalAlignment").toInt() == int(Qt::AlignRight) ? rect.right() : rect.left() + painted;
}
QString focusOn(Bench& bench)
{
	// The row a table's editor closed in holds the focus for its table.
	auto* item = bench.window->activeFocusItem();
	while (item && (item->objectName().isEmpty() || item->objectName() == QStringLiteral("valueRow")))
		item = item->parentItem();
	return item ? item->objectName() : QStringLiteral("nothing");
}
QString currentPath(Bench& bench)
{
	QString path = QStringLiteral("none");
	const std::function<void(QQuickItem*)> look = [&](QQuickItem* one) {
		if (!one->isVisible())
			return;
		if (one->objectName() == QStringLiteral("valueRow") && one->property("current").toBool())
			path = one->property("rowPath").toString();
		for (auto* child : one->childItems())
			look(child);
	};
	look(bench.details);
	return path;
}
void take(Bench& bench, const char* name)
{
	bench.need(name)->forceActiveFocus(Qt::TabFocusReason);
	QTest::qWait(20);
	if (focusOn(bench) != QLatin1String(name))
		std::printf("  the focus is on '%s'\n", qPrintable(focusOn(bench)));
	CHECK(focusOn(bench) == QLatin1String(name));
}

// THE STATES: the buttons, the first row and the facts stay where they are.
void states()
{
	for (const double width : widths()) {
		Bench bench{width};
		int without = 0;
		struct Seen {
			std::map<std::string, Place> button;
			Place row, facts;
		} first;
		const auto look = [&](const char* state, std::initializer_list<const char*> buttons, const char* row) {
			std::printf("  %g %s\n", width, state);
			for (const char* name : buttons) {
				const auto now = bench.place(name);
				if (const auto [known, fresh] = first.button.try_emplace(name, now); !fresh)
					SAME(name, now, known->second);
			}
			const auto stands = [&](const char* what, Place now, Place& before) {
				if (before.width <= 0)
					before = now;
				SAME(what, now, before);
			};
			if (row)
				stands("the first row", bench.place("valueRow"), first.row);
			if (bench.item("endpointFacts"))
				stands("the facts", bench.place("endpointFacts"), first.facts);
			else
				++without;
		};
		bench.allow(false);
		bench.pick("demo/adc/Config");
		look("changes off", {"refreshButton"}, "Config");
		bench.allow(true);
		look("changes on", {"refreshButton"}, "Config");
		bench.type("RateHz", "2000");
		look("editing", {"cancelEditButton", "applyButton", "refreshButton"}, "Config");
		CHECK(!bench.need("refreshButton")->isEnabled() && bench.need("applyButton")->isEnabled());
		bench.allow(false);
		look("a change waits", {"cancelEditButton", "applyButton", "refreshButton"}, "Config");
		CHECK(!bench.need("applyButton")->isEnabled() && !bench.need("refreshButton")->isEnabled());
		CHECK(bench.status().endsWith(QStringLiteral("changes are off")));
		bench.allow(true);
		bench.openCell("RateHz");
		bench.keys("60000");
		look("past the range", {"cancelEditButton", "applyButton", "refreshButton"}, "Config");
		CHECK(!bench.need("applyButton")->isEnabled());
		bench.key(Qt::Key_Escape);
		bench.type("RateHz", "7777");
		CHECK(bench.provider->apply());
		bench.settle();
		look("refused", {"cancelEditButton", "applyButton", "refreshButton"}, "Config");
		bench.provider->cancelEdit();
		calm(bench.window);
		look("cancelled", {"refreshButton"}, "Config");
		bench.cut();
		look("the link broke", {"refreshButton"}, "Config");
		CHECK(!bench.need("refreshButton")->isEnabled());

		bench.open();
		for (const auto& [path, button] : {std::pair{"demo/Measure", "executeButton"}, std::pair{"demo/Scale", "callServiceButton"}}) {
			first = {};
			bench.allow(false);
			bench.pick(path);
			look("changes off", {button}, path);
			bench.allow(true);
			look("changes on", {button}, path);
			if (std::string_view(path) == "demo/Measure") {
				bench.type("Channel", "9");
				look("an argument", {button}, path);
				CHECK(bench.provider->executeCommand());
			} else {
				bench.type("value", "12.5");
				look("a request", {button}, path);
				CHECK(bench.provider->callService());
			}
			bench.settle();
			look("answered", {button}, path);
		}
		bench.cut();
		look("the link broke", {"callServiceButton"}, "demo/Scale");
		CHECK(without == 0);
	}
}

// WRITING: while the device has the write nothing comes or goes, and it is
// Apply that says so, not Read.
void writing()
{
	for (const double width : widths()) {
		Bench bench{width};
		bench.pick("demo/adc/Config");
		for (const char* value : {"7777", "2000"}) { // refused, then taken
			bench.type("RateHz", value);
			std::array<Place, 3> before;
			const std::array names{"cancelEditButton", "applyButton", "refreshButton"};
			std::transform(names.begin(), names.end(), before.begin(), [&](const char* name) { return bench.place(name); });
			bool looked = false;
			onWrite = [&] {
				try {
					calm(bench.window);
					for (std::size_t at = 0; at < names.size(); ++at) {
						SAME(names[at], bench.place(names[at]), before[at]);
						CHECK(!bench.need(names[at])->isEnabled());
					}
					CHECK(bench.need("applyButton")->property("text").toString() == QStringLiteral("Applying\u2026"));
					CHECK(bench.need("refreshButton")->property("text").toString() == QStringLiteral("Read"));
					looked = true;
				} catch (const Failed&) {
				}
			};
			CHECK(bench.provider->apply());
			bench.settle();
			CHECK(looked);
		}
		CHECK(writes == 2 && !bench.item("applyButton") && !bench.item("cancelEditButton"));
		// A draft left behind is not what another Field's Read is about.
		bench.type("RateHz", "3000");
		CHECK(bench.provider->selectEndpoint(endpoint(bench.provider->endpoints(), QStringLiteral("demo/adc/channel1/Gain"))));
		bool strange = false;
		CHECK(await([&] {
			strange = strange || bench.item("applyButton") || bench.item("cancelEditButton");
			return !bench.provider->busy();
		}));
		CHECK(!strange);
	}
}

// UNDER A VALUE: why it is refused stands beside it, however wide the last
// column is.
void underValue()
{
	for (const double width : widths()) {
		Bench bench{width};
		bench.pick("demo/adc/Config");
		bench.openCell("RateHz");
		bench.keys("60000");
		auto* line = bench.need("valueCaption", bench.shownRow("RateHz"));
		const auto rect = line->mapRectToItem(bench.details, QRectF(0, 0, line->width(), line->height()));
		std::printf("  %g \"%s\" from %g to %g\n", width, qPrintable(line->property("text").toString()), rect.left(), rect.right());
		CHECK(line->property("text").toString().startsWith(QStringLiteral("Enter a whole number")) && !line->property("truncated").toBool());
		CHECK(rect.left() >= bench.cell("RateHz", "detailCellName").x - 1.01);
		CHECK(rect.right() <= right(bench.place("tableHeadingRange")) + 0.51);
	}
}

// THE FACTS: one place and one width for every kind, each said once.
void facts()
{
	for (const double width : widths()) {
		Bench bench{width};
		Place all{};
		for (const char* path : plainEndpoints) {
			bench.pick(path);
			std::printf("  %g %s\n", width, path);
			// Its names and types are longer than 700 px have room for.
			if (width < 1000 && std::string_view(path) == "drive/Settings") {
				CHECK(!bench.item("endpointFacts") && bench.item("endpointIdentity"));
				continue;
			}
			CHECK(!bench.item("endpointIdentity"));
			const auto now = bench.place("endpointFacts");
			CHECK(std::abs(now.width - std::round(bench.em() * 16.5)) < 1.01);
			CHECK(std::abs(now.y - bench.place("valueSection").y) < 0.51);
			if (all.width <= 0)
				all = now;
			SAME("the facts' column", (Place{now.x, now.y, now.width, 0}), (Place{all.x, all.y, all.width, 0}));
		}
	}
	Bench bench{px700()};
	const auto expect = [&](const char* path, const QStringList& wanted) {
		bench.pick(path);
		const auto now = factsOf(bench);
		if (now != wanted)
			std::printf("  %s\n", qPrintable(now.join(QStringLiteral("\n  "))));
		CHECK(now == wanted);
	};
	expect("demo/adc/Config", {"Kind: Field, read and write", "Size: 4 bytes", "ID: 1:0 (0x00010000)",
	                           "Modbus: Holding 0x0000–0x0002 | 40001–40003, 3 registers | FC 03, 06, 16"});
	expect("demo/adc/channel1/Gain", {"Kind: Field, read and write", "Size: 4 bytes", "ID: 2:0 (0x00020000)",
	                                  "Modbus: Holding 0x0003 | 40004, 2 registers | FC 03, 16"});
	// Where a Service is called, then where its answer is.
	bench.pick("demo/Scale");
	auto said = factsOf(bench);
	std::printf("  %s\n", qPrintable(said.join(QStringLiteral("\n  "))));
	CHECK(said.size() == 5 && said[0] == QStringLiteral("Kind: Service") && said[1] == QStringLiteral("Request: adc::ScaleRequest | 8 bytes")
	      && said[2] == QStringLiteral("Response: adc::ScaleReply | 4 bytes") && said[3].startsWith(QStringLiteral("ID: ")));
	CHECK(said[4].contains(QStringLiteral("call number")) && said[4].contains(QStringLiteral("status")));
	bench.pick("demo/Stop");
	said = factsOf(bench);
	CHECK(said.size() == 3 && said[0] == QStringLiteral("Kind: Command") && said[1].startsWith(QStringLiteral("ID: ")));
	// The type hidden by the user is a fact.
	bench.pick("demo/adc/channel1/Gain");
	CHECK(QMetaObject::invokeMethod(bench.details->findChild<QObject*>(QStringLiteral("detailColumnLayout")), "setShown",
	                                Q_ARG(QString, QStringLiteral("type")), Q_ARG(bool, false)));
	calm(bench.window);
	CHECK(factsOf(bench).contains(QStringLiteral("Type: f32")));
}

// NOTHING CUT: beside its facts a table shows every text whole, at the widest
// value its types hold and at every width; where that takes more, they go above.
void nothingCut()
{
	Bench bench{px700()};
	const auto look = [&](const char* path, double from) {
		int beside = 0;
		for (double width = 480; width <= 1160; width += 17) {
			bench.wide(width);
			if (!bench.item("endpointFacts"))
				continue;
			++beside;
			const auto cut = cutTexts(bench);
			if (!cut.isEmpty())
				std::printf("  %s at %g: %s\n", path, width, qPrintable(cut.join(QStringLiteral(", "))));
			CHECK(cut.isEmpty());
			CHECK(width >= from);
		}
		std::printf("  %s: beside at %d widths\n", path, beside);
		CHECK(beside > 0);
	};
	config = {65535, adc::Mode(255), true};
	gain = -1.17549435e-38F;
	settings.MotorThermalOverload.RatedMotorCurrent = -3.40282347e+38F;
	settings.MotorThermalOverload.ThermalTimeConstantHeating = 4294967295U;
	settings.EarthFault.ResidualCurrentThreshold = -1.17549435e-38F;
	const double least = bench.em() * 52;
	bench.pick("demo/adc/Config");
	look("demo/adc/Config", least);
	bench.pick("demo/adc/channel1/Gain");
	look("demo/adc/channel1/Gain", least);
	bench.pick("demo/Scale");
	bench.type("value", "-1.17549435e-38");
	bench.type("factor", "1");
	CHECK(bench.provider->callService());
	bench.settle();
	look("demo/Scale", least);
	bench.wide(px1100());
	bench.pick("drive/Settings");
	take(bench, "valueTree");
	bench.key(Qt::Key_Home);
	bench.key(Qt::Key_Asterisk);
	CHECK(bench.shownRow("MotorThermalOverload.ThermalTimeConstantHeating"));
	look("drive/Settings", least);
}

// THE FACTS STAY: a read, a call, an edit, a branch opened and a dragged
// column move them nowhere.
void factsStay()
{
	for (const double width : widths()) {
		Bench bench{width};
		config = {60000, adc::Mode::Sampling, true};
		bench.pick("demo/adc/Config");
		const auto before = bench.place("endpointFacts");
		CHECK(bench.provider->refresh());
		bench.settle();
		SAME("after a read", bench.place("endpointFacts"), before);
		bench.type("RateHz", "2000");
		SAME("after an edit", bench.place("endpointFacts"), before);
		bench.provider->cancelEdit();
		take(bench, "valueTree");
		bench.key(Qt::Key_Home);
		bench.key(Qt::Key_Left);
		CHECK(!bench.shownRow("")->property("expanded").toBool());
		SAME("folded", bench.place("endpointFacts"), before);
		bench.key(Qt::Key_Right);
		SAME("unfolded", bench.place("endpointFacts"), before);
		// The line between Name and Value, drawn far to the right and back.
		const auto header = bench.place("tableHeadingValue");
		const auto line = bench.details->mapToScene(QPointF(header.x - bench.need("detailColumnHeader")->property("gap").toDouble() / 2, header.y + header.height / 2)).toPoint();
		for (const int by : {200, -120}) {
			const auto name = bench.place("tableHeadingValue").x;
			const auto grip = bench.details->mapToScene(QPointF(name - bench.need("detailColumnHeader")->property("gap").toDouble() / 2, header.y + header.height / 2)).toPoint();
			QTest::mousePress(bench.window, Qt::LeftButton, Qt::NoModifier, grip);
			for (int step = 1; step <= 8; ++step)
				QTest::mouseMove(bench.window, grip + QPoint(by * step / 8, 0), 5);
			SAME("while a line is drawn", bench.place("endpointFacts"), before);
			QTest::mouseRelease(bench.window, Qt::LeftButton, Qt::NoModifier, grip + QPoint(by, 0));
			calm(bench.window);
			SAME("after a line is drawn", bench.place("endpointFacts"), before);
			CHECK(cutTexts(bench).isEmpty());
		}
		(void)line;
		bench.pick("demo/Scale");
		const auto service = bench.place("endpointFacts");
		bench.type("value", "123456.789");
		CHECK(bench.provider->callService());
		bench.settle();
		SAME("after a call", bench.place("endpointFacts"), service);
	}
	// A width drawn in a wide panel gives way in a narrower one, before the facts do.
	Bench bench{px1100()};
	bench.pick("demo/adc/Config");
	CHECK(QMetaObject::invokeMethod(bench.details->findChild<QObject*>(QStringLiteral("detailColumnLayout")), "setWidthEms",
	                                Q_ARG(QString, QStringLiteral("value")), Q_ARG(double, 30)));
	calm(bench.window);
	CHECK(bench.place("tableHeadingValue").width > bench.em() * 25);
	bench.wide(px700());
	CHECK(bench.item("endpointFacts") && cutTexts(bench).isEmpty());
	bench.wide(px1100());
	CHECK(bench.place("tableHeadingValue").width > bench.em() * 25);
}

// THE COLUMNS: from the left, Name to the same x at every width; the last text
// column to the table's edge; a word ends where the digits end; a read, or a
// longer name picked for an enum, moves none; nothing kept from the endpoint
// before.
void columns()
{
	struct Heads {
		double name, value, range, type;
	};
	const auto heads = [](Bench& bench) {
		return Heads{right(bench.place("tableHeadingName")), right(bench.place("tableHeadingValue")),
		             bench.item("tableHeadingRange") ? bench.place("tableHeadingRange").x : 0,
		             bench.place("tableHeadingType").x};
	};
	Heads first{};
	for (const double width : {480.0, px700(), px1100()}) {
		Bench bench{width};
		// The table of the type, held from reading by itself.
		bench.pick("demo/Stop");
		CHECK(bench.provider->selectEndpoint(endpoint(bench.provider->endpoints(), QStringLiteral("demo/adc/Config"))));
		CHECK(bench.details->property("readArmed").toBool() && bench.details->setProperty("readArmed", false));
		QTest::qWait(100);
		CHECK(bench.shownRow("mode")->property("cellValue").toString() == QStringLiteral("\u2013"));
		const auto shape = heads(bench);
		const auto stay = [&](const char* when) {
			const auto now = heads(bench);
			if (now.value != shape.value || now.range != shape.range || now.type != shape.type)
				std::printf("  %g %s: Value to %g, Range from %g, Type from %g; before %g, %g, %g\n", width, when, now.value, now.range, now.type,
				            shape.value, shape.range, shape.type);
			CHECK(std::abs(now.value - shape.value) < 0.51 && std::abs(now.range - shape.range) < 0.51 && std::abs(now.type - shape.type) < 0.51);
		};
		CHECK(bench.provider->refresh());
		bench.settle();
		stay("read");
		bench.type("mode", "1");
		CHECK(bench.shownRow("mode")->property("cellValue").toString() == QStringLiteral("Sampling (1)"));
		stay("the longest name picked");
		CHECK(cutTexts(bench).isEmpty());
	}
	for (const double width : {px1100(), px700(), drawn(1600)}) {
		Bench bench{width};
		bench.pick("demo/adc/Config");
		const auto now = heads(bench);
		std::printf("  %g: Name to %g, Value to %g, Range from %g, Type from %g\n", width, now.name, now.value, now.range, now.type);
		CHECK(std::abs(now.name - std::round(bench.em() * 14)) < 1.01);
		if (first.name <= 0)
			first = now;
		CHECK(std::abs(now.name - first.name) < 0.51);
		// At 700 px the room Value keeps for a longer name gives way first.
		if (width == px700())
			CHECK(now.value <= first.value && now.range <= first.range && now.type <= first.type);
		else
			CHECK(std::abs(now.value - first.value) < 0.51 && std::abs(now.range - first.range) < 0.51 && std::abs(now.type - first.type) < 0.51);
		// The type, the rule and the rows go on to the facts' line.
		const double edge = bench.place("endpointFactsLine").x;
		CHECK(std::abs(right(bench.place("tableHeadingType")) + 6 - edge) < 1.01);
		CHECK(std::abs(right(bench.place("tableHeadingRule")) - edge) < 0.51);
		CHECK(std::abs(right(bench.place("valueRow")) - edge) < 0.51);
		// "1000", "Idle (0)" and "false" end on one line.
		CHECK(std::abs(inkEnd(bench, "mode") - inkEnd(bench, "RateHz")) < 1.01);
		CHECK(std::abs(inkEnd(bench, "Averaging") - inkEnd(bench, "RateHz")) < 1.01);
	}
	Bench fresh{px700()};
	fresh.pick("demo/Measure");
	const auto alone = heads(fresh);
	Bench bench{px700()};
	bench.pick("demo/Scale");
	bench.pick("demo/Measure");
	const auto after = heads(bench);
	std::printf("  Measure: Value to %g, Type from %g; after Scale %g, %g\n", alone.value, alone.type, after.value, after.type);
	CHECK(std::abs(alone.value - after.value) < 0.51 && std::abs(alone.type - after.type) < 0.51);
	// A name longer than 14 em has its room.
	bench.wide(px1100());
	bench.pick("drive/Settings");
	take(bench, "valueTree");
	bench.key(Qt::Key_Home);
	bench.key(Qt::Key_Asterisk);
	CHECK(cutTexts(bench).isEmpty() && right(bench.place("tableHeadingName")) > bench.em() * 14 + 4);
}

// NARROW: the facts above the table and nothing on top of anything, down to
// 240 px; Read gives way to Cancel and Apply only where the three do not fit.
void narrow()
{
	Bench bench{px700()};
	double readGone = 0, noticeBelow = 0;
	const auto disjoint = [&](double width, const char* state) {
		std::vector<std::pair<std::string, QRectF>> parts;
		for (const char* name : {"endpointSelectionTitle", "endpointRefusal", "endpointAllowChanges", "cancelEditButton", "applyButton", "refreshButton",
		                         "executeButton", "callServiceButton", "endpointStatusLine", "endpointIdentity", "valueTableHeader", "valueTableSlot"}) {
			if (!bench.item(name))
				continue;
			const auto at = bench.place(name);
			if (std::string_view(name) == "endpointAllowChanges" && bench.item("endpointRefusalText"))
				continue; // inside its notice
			if (std::string_view(name) == "endpointRefusal" && !bench.item("endpointRefusalText"))
				continue; // the button alone
			parts.emplace_back(name, QRectF(at.x, at.y, at.width, at.height));
		}
		for (std::size_t one = 0; one < parts.size(); ++one) {
			const auto& [name, rect] = parts[one];
			if (rect.left() < -0.51 || rect.right() > width + 0.51)
				std::printf("  %g %s: %s runs from %g to %g\n", width, state, name.c_str(), rect.left(), rect.right());
			CHECK(rect.left() >= -0.51 && rect.right() <= width + 0.51);
			for (std::size_t two = one + 1; two < parts.size(); ++two) {
				const auto shared = rect.intersected(parts[two].second);
				if (shared.width() > 1 && shared.height() > 1)
					std::printf("  %g %s: %s on %s\n", width, state, name.c_str(), parts[two].first.c_str());
				CHECK(!(shared.width() > 1 && shared.height() > 1));
			}
		}
	};
	const auto sweep = [&](const char* state) {
		for (double width = 1100; width >= 240; width -= width > 700 ? 80 : 14) {
			bench.wide(width);
			disjoint(width, state);
			// Beside from 52 em, or a little later where the font writes wider.
			const bool beside = bench.item("endpointFacts") != nullptr;
			CHECK(width >= bench.em() * 52 || !beside);
			CHECK(width < drawn(bench.em() * 52) || beside);
			if (bench.item("cancelEditButton") && !bench.item("refreshButton"))
				readGone = std::max(readGone, width);
			if (bench.item("endpointRefusalText") && bench.place("endpointRefusalText").y > bench.place("endpointStatusLine").y)
				noticeBelow = std::max(noticeBelow, width);
		}
	};
	bench.allow(false);
	bench.pick("demo/adc/Config");
	sweep("changes off");
	bench.allow(true);
	sweep("changes on");
	bench.type("RateHz", "2000");
	sweep("editing");
	bench.allow(false);
	sweep("a change waits");
	bench.provider->cancelEdit();
	for (const char* path : {"demo/Measure", "demo/Scale", "demo/adc/Wave"}) {
		if (std::string_view(path) == "demo/adc/Wave")
			break; // an array's facts are above at every width: scenario array
		bench.wide(px700());
		bench.pick(path);
		sweep(path);
	}
	std::printf("  Read goes at %g px (%g em), the notice below at %g px (%g em)\n", readGone, readGone / bench.em(), noticeBelow, noticeBelow / bench.em());
	CHECK(readGone > 0 && readGone < drawn(bench.em() * 27) && noticeBelow > 0 && noticeBelow < drawn(bench.em() * 52));
	// The name keeps its room at 320, and the facts above say the type the table does not.
	bench.wide(320);
	bench.pick("demo/adc/Config");
	CHECK(!bench.item("tableHeadingType") && bench.need("endpointSelectionInfo")->property("text").toString().contains(QStringLiteral("adc::Config")));
	bench.wide(480);
	CHECK(bench.item("tableHeadingType") && !bench.need("endpointSelectionInfo")->property("text").toString().contains(QStringLiteral("adc::Config")));
}

// THE FOCUS: a button that comes never takes it, one that goes or turns grey
// gives it to the row, so pressing the same key again does nothing more.
void focus()
{
	Bench bench{px700()};
	bench.window->requestActivate();
	CHECK(QTest::qWaitForWindowActive(bench.window));
	bench.pick("demo/adc/Config");
	const auto rests = [&](const char* where, const char* row, int line) {
		await([&] { return focusOn(bench) == QLatin1String(where) && (!row || currentPath(bench) == QLatin1String(row)); }, 1000);
		const auto item = focusOn(bench), path = currentPath(bench);
		if (item != QLatin1String(where) || (row && path != QLatin1String(row)))
			std::printf("  the focus is on '%s', the row is '%s'\n", qPrintable(item), qPrintable(path));
		checks::check(item == QLatin1String(where) && (!row || path == QLatin1String(row)), line, where);
	};
#define RESTS(where, row) rests(where, row, __LINE__)
	const auto edit = [&](const char* value) {
		bench.openCell("RateHz");
		bench.keys(value);
		CHECK(bench.item("applyButton") && focusOn(bench) == QStringLiteral("scalarEditor")); // Cancel and Apply came
		bench.key(Qt::Key_Return);
		RESTS("valueTree", "RateHz");
	};
	// A click on Read shows no focus: the table has the keys, and no row the
	// user did not choose is current; the first arrow makes one.
	{
		auto* read = bench.need("refreshButton");
		QTest::mouseClick(bench.window, Qt::LeftButton, Qt::NoModifier,
		                  read->mapToScene(QPointF(read->width() / 2, read->height() / 2)).toPoint());
		bench.settle();
		RESTS("valueTree", "none");
		bench.key(Qt::Key_Down);
		RESTS("valueTree", "");
	}
	edit("2000");
	take(bench, "applyButton");
	bench.key(Qt::Key_Space);
	bench.settle();
	CHECK(writes == 1 && config.RateHz == 2000);
	RESTS("valueTree", "RateHz");
	bench.key(Qt::Key_Space);
	bench.settle();
	CHECK(writes == 1);
	// Refused.
	edit("7777");
	take(bench, "applyButton");
	bench.key(Qt::Key_Space);
	bench.settle();
	CHECK(writes == 2 && config.RateHz == 2000);
	RESTS("valueTree", "RateHz");
	// Cancelled.
	take(bench, "cancelEditButton");
	bench.key(Qt::Key_Space);
	RESTS("valueTree", "RateHz");
	CHECK(!bench.item("cancelEditButton") && writes == 2);
	// Read turns grey for its own while and keeps the focus's place in the table.
	take(bench, "refreshButton");
	bench.key(Qt::Key_Space);
	bench.settle();
	RESTS("valueTree", "RateHz");
	// Allowed.
	bench.allow(false);
	take(bench, "endpointAllowChanges");
	bench.key(Qt::Key_Space);
	CHECK(bench.provider->allowMutations());
	RESTS("valueTree", "RateHz");
	// The order of Tab, with every button there.
	edit("3000");
	bench.allow(false);
	take(bench, "endpointSelectionTitle");
	QStringList order;
	for (int step = 0; step < 6; ++step) {
		order << focusOn(bench);
		bench.key(Qt::Key_Tab);
	}
	std::printf("  Tab: %s\n", qPrintable(order.join(QStringLiteral(", "))));
	CHECK(order.mid(0, 3) == QStringList({"endpointSelectionTitle", "endpointAllowChanges", "cancelEditButton"}));
	bench.allow(true);
	take(bench, "endpointSelectionTitle");
	order.clear();
	for (int step = 0; step < 4; ++step) {
		order << focusOn(bench);
		bench.key(Qt::Key_Tab);
	}
	std::printf("  Tab: %s\n", qPrintable(order.join(QStringLiteral(", "))));
	CHECK(order.mid(0, 3) == QStringList({"endpointSelectionTitle", "cancelEditButton", "applyButton"}));
	// The link breaks with a button in hand, and under an open editor.
	take(bench, "applyButton");
	bench.cut();
	RESTS("valueTree", "RateHz");
	bench.open();
	bench.provider->cancelEdit();
	bench.allow(true); // a new connection starts with changes off
	CHECK(bench.provider->refresh());
	bench.settle();
	bench.openCell("RateHz");
	bench.keys("41");
	bench.cut();
	RESTS("valueTree", "RateHz");
	bench.open();
	bench.provider->cancelEdit();
	// A Command without arguments has no table: the panel holds it.
	bench.allow(false);
	bench.pick("demo/Stop");
	take(bench, "endpointAllowChanges");
	bench.key(Qt::Key_Space);
	RESTS("details", nullptr);
	bench.key(Qt::Key_Space);
	bench.key(Qt::Key_Return);
	bench.settle();
	CHECK(executed == 0);
}

// THE FLASH: the time in the accent lies on the time under it, pixel on pixel.
void flash()
{
	Bench bench{px700()};
	int most = 0, texts = 0;
	const auto look = [&](const char* what) {
		// Once on the screen at rest, for a program that reads its words.
		int said = 0;
		const std::function<void(QQuickItem*)> count = [&](QQuickItem* one) {
			if (!one->isVisible())
				return;
			said += one->inherits("QQuickText") && !one->property("text").toString().isEmpty();
			for (auto* child : one->childItems())
				count(child);
		};
		count(bench.need("endpointStatus"));
		QTest::mouseMove(bench.window, QPoint(bench.window->width() - 2, bench.window->height() - 2));
		auto* time = bench.need("endpointStatusTime");
		QTest::qWait(120);
		const auto line = bench.place("endpointStatusLine");
		const auto rest = bench.window->grabWindow().copy(QRectF(line.x, line.y, line.width, line.height).toAlignedRect());
		time->setOpacity(1);
		for (auto* child : time->childItems())
			child->setProperty("visible", true);
		calm(bench.window);
		const auto lit = bench.window->grabWindow().copy(QRectF(line.x, line.y, line.width, line.height).toAlignedRect());
		time->setOpacity(0);
		for (auto* child : time->childItems())
			child->setProperty("visible", false);
		const auto ground = rest.pixelColor(rest.width() - 1, 0);
		const auto ink = [&](const QImage& image, int x, int y) {
			const auto one = image.pixelColor(x, y);
			return std::max({std::abs(one.red() - ground.red()), std::abs(one.green() - ground.green()), std::abs(one.blue() - ground.blue())});
		};
		int changed = 0, beside = 0;
		for (int y = 0; y < rest.height(); ++y)
			for (int x = 0; x < rest.width(); ++x) {
				changed += rest.pixelColor(x, y) != lit.pixelColor(x, y);
				beside += ink(rest, x, y) == 0 && ink(lit, x, y) > 8;
			}
		std::printf("  %s: %d pixels in the accent, %d beside the line's own\n", what, changed, beside);
		CHECK(changed > 60);
		most = std::max(most, beside);
		texts = std::max(texts, said);
	};
	bench.pick("demo/adc/Config");
	look(qPrintable(bench.status()));
	bench.type("RateHz", "2000");
	CHECK(bench.provider->apply());
	bench.settle();
	look(qPrintable(bench.status()));
	bench.pick("demo/Measure");
	CHECK(bench.provider->executeCommand());
	bench.settle();
	look(qPrintable(bench.status()));
	bench.pick("demo/Scale");
	CHECK(bench.provider->callService());
	bench.settle();
	look(qPrintable(bench.status()));
	CHECK(most == 0);
	CHECK(texts == 1);
}

// AN ARRAY: its table as in 1.1, hung from the right edge; its facts above it
// on one line where they fit.
void array()
{
	for (const double width : {480.0, 700.0, 1100.0}) {
		Bench bench{width};
		bench.pick("demo/adc/Wave");
		CHECK(!bench.item("endpointFacts") && bench.item("endpointIdentity"));
		const auto header = bench.place("valueTableHeader");
		const auto value = bench.place("tableHeadingValue");
		std::printf("  %g: header %g, Name to %g, Value %g to %g, Type %g to %g\n", width, header.y, right(bench.place("tableHeadingName")), value.x, right(value),
		            bench.item("tableHeadingType") ? bench.place("tableHeadingType").x : 0,
		            bench.item("tableHeadingType") ? right(bench.place("tableHeadingType")) : 0);
		CHECK(std::abs(right(bench.item("tableHeadingType") ? bench.place("tableHeadingType") : value) - (width - 6)) < 0.51);
		CHECK(std::abs(right(bench.place("valueRow")) - width) < 0.51);
		bench.shot(at("array", width));
		const auto calm = bench.place("valueRow");
		const auto read = bench.place("refreshButton");
		CHECK(bench.provider->refresh());
		bench.settle();
		SAME("the first row", bench.place("valueRow"), calm);
		SAME("Read", bench.place("refreshButton"), read);
	}
	for (const double width : {480.0, px700(), px1100()}) {
		Bench bench{width};
		bench.pick("demo/adc/Wave");
		const auto info = bench.place("endpointSelectionInfo"), served = bench.place("endpointModbusLine");
		CHECK((width > 480) == (std::abs(info.y - served.y) < 0.51));
		// The type is said once: in its column, or above where that has no room.
		CHECK(bench.need("endpointSelectionInfo")->property("text").toString().contains(QStringLiteral("f32")) == !bench.item("tableHeadingType"));
	}
}

// THE BATCH'S ITEM: the same columns, facts and places in its pane, with Read
// and Write where Details has its own.
void batchItem()
{
	Bench bench{px700()};
	bench.window->setWidth(1700);
	auto* pane = bench.batchPane("demo/adc/Config");
	auto* handle = bench.need("batchSplitHandle", bench.batch);
	(void)handle;
	const auto wideEnough = pane->width() >= bench.em() * 52;
	std::printf("  the pane is %g wide\n", pane->width());
	CHECK(wideEnough);
	const auto facts = bench.place("endpointFacts", pane);
	const auto row = bench.place("valueRow", pane);
	const auto button = bench.place("batchReadButton", pane);
	auto said = factsOf(bench, pane);
	std::printf("  %s\n", qPrintable(said.join(QStringLiteral("\n  "))));
	CHECK(said.value(0) == QStringLiteral("Item: 1") && said.value(1) == QStringLiteral("Kind: Field, read and write"));
	CHECK(bench.provider->executeBatch());
	bench.settle();
	SAME("the facts after a run", bench.place("endpointFacts", pane), facts);
	SAME("the first row", bench.place("valueRow", pane), row);
	SAME("Read", bench.place("batchReadButton", pane), button);
	bench.cut();
	SAME("the facts after the link broke", bench.place("endpointFacts", pane), facts);
	SAME("the first row", bench.place("valueRow", pane), row);
	SAME("Read", bench.place("batchReadButton", pane), button);
	CHECK(factsOf(bench, pane) == said);
	CHECK(cutTexts(bench, pane).isEmpty());
}

// A WRITE IN THE BATCH: a value the operator set has the mark an edited
// Field's has, before the first run too; there is no Cancel and no Apply.
struct BatchWrite {
	Bench bench{px700()};
	QQuickItem* pane = nullptr;
	ux::BatchItemDetails* item = nullptr;
	BatchWrite()
	{
		bench.window->setWidth(1700);
		pane = bench.batchPane("demo/adc/Config");
		item = qobject_cast<ux::BatchItemDetails*>(bench.provider->batchItem());
		CHECK(item);
	}
	void operation(const char* one)
	{
		CHECK(item->setOperation(QLatin1String(one)));
		calm(bench.window);
	}
	void set(const char* path, const char* value)
	{
		QModelIndex index;
		QMetaObject::invokeMethod(item->property("values").value<QAbstractItemModel*>(), "indexOfPath", Q_RETURN_ARG(QModelIndex, index),
		                          Q_ARG(QString, QLatin1String(path)));
		CHECK(item->setScalarText(index, QLatin1String(value)));
		calm(bench.window);
	}
	void marked(bool rate, bool mode)
	{
		const auto mark = [&](const char* path) { return bench.item("unsentMark", bench.shownRow(path, pane)) != nullptr; };
		CHECK(mark("RateHz") == rate && mark("mode") == mode && !mark("Averaging"));
		CHECK(!bench.item("cancelEditButton", pane) && !bench.item("applyButton", pane));
	}
};
void batchMarks()
{
	BatchWrite batch;
	auto& bench = batch.bench;
	CHECK(bench.provider->executeBatch());
	bench.settle();
	const auto facts = bench.place("endpointFacts", batch.pane), button = bench.place("batchReadButton", batch.pane);
	batch.operation("write"); // from the value read
	batch.marked(false, false);
	batch.set("RateHz", "2000");
	batch.set("mode", "1");
	batch.marked(true, true);
	SAME("the facts", bench.place("endpointFacts", batch.pane), facts);
	SAME("Read", bench.place("batchReadButton", batch.pane), button);
	// And when it is picked again.
	CHECK(bench.provider->addBatchPaths({QStringLiteral("demo/adc/channel1/Gain")}).value(QStringLiteral("refused")).toList().isEmpty());
	CHECK(bench.provider->selectBatch(1));
	calm(bench.window);
	CHECK(bench.provider->selectBatch(0));
	calm(bench.window);
	batch.marked(true, true);
	batch.set("mode", "0");
	batch.marked(true, false);
	CHECK(bench.provider->executeBatch());
	bench.settle();
	batch.marked(false, false);
	CHECK(writes == 1 && config.RateHz == 2000);
}
// What is said under a value is of the value on show.
void batchRange()
{
	BatchWrite batch;
	batch.operation("write"); // from zero, below its range
	CHECK(batch.bench.caption("RateHz", batch.pane).startsWith(QStringLiteral("Below the device's range")));
	batch.set("RateHz", "3000");
	CHECK(batch.bench.caption("RateHz", batch.pane).isEmpty());
	batch.set("RateHz", "0");
	CHECK(batch.bench.caption("RateHz", batch.pane).startsWith(QStringLiteral("Below the device's range")));
}

// ---- An array's cells (DT-1) ----
// The arrays of Details or of the Batch's pane: where a cell is, what the draft
// holds for it, and the line under its grid.
struct Cells {
	struct One {
		QQuickItem *row = nullptr, *grid = nullptr;
		int index = -1;
	};
	Bench& bench;
	QQuickItem* in;
	explicit Cells(Bench& at, QQuickItem* scope = nullptr) : bench(at), in(scope ? scope : at.details) {}

	One look(const char* path)
	{
		One found;
		const std::function<void(QQuickItem*, QQuickItem*)> go = [&](QQuickItem* one, QQuickItem* row) {
			// A row put aside is still a child of its table.
			if (found.grid || !one->isVisible() || one->property("aside").toBool())
				return;
			if (one->objectName() == QStringLiteral("valueRow"))
				row = one;
			if (one->objectName() == QStringLiteral("gridCells")) {
				auto cells = one->property("cells");
				if (cells.canConvert<QJSValue>())
					cells = cells.value<QJSValue>().toVariant();
				const auto all = cells.toList();
				for (qsizetype at = 0; at < all.size(); ++at)
					if (all[at].toMap().value(QStringLiteral("path")).toString() == QLatin1String(path))
						found = {row, one, int(at)};
			}
			for (auto* child : one->childItems())
				go(child, row);
		};
		go(in, nullptr);
		return found;
	}
	One find(const char* path)
	{
		One found;
		if (!await([&] { return (found = look(path)).grid != nullptr; }, 2000))
			std::printf("  no cell %s on show\n", path);
		CHECK(found.grid && found.row);
		return found;
	}
	void click(const char* path)
	{
		const auto one = find(path);
		for (auto* child : one.grid->childItems())
			if (child->objectName() == QStringLiteral("gridCell") && child->property("index").toInt() == one.index) {
				QTest::mouseClick(bench.window, Qt::LeftButton, Qt::NoModifier,
				                  child->mapToScene(QPointF(child->width() / 2, child->height() / 2)).toPoint());
				calm(bench.window);
				return;
			}
		CHECK(!"the cell is there");
	}
	bool open(const char* path)
	{
		const auto one = look(path);
		return one.grid && one.grid->property("editorOpen").toBool() && one.grid->property("editing").toInt() == one.index;
	}
	QQuickItem* editor(const char* path) { return find(path).grid->property("openCell").value<QQuickItem*>(); }
	// The cell opened by a click, and a text typed over its value.
	void type(const char* path, const char* text)
	{
		click(path);
		CHECK(open(path));
		bench.keys(text);
	}
	QString typed(const char* path)
	{
		auto* cell = editor(path);
		return cell ? bench.need("scalarEditor", cell)->property("text").toString() : QString{};
	}
	bool refused(const char* path)
	{
		auto* cell = editor(path);
		return cell && cell->property("invalid").toBool();
	}
	// What would be written.
	QString draft(const char* path, int role = ux::ValueModel::EditorTextRole)
	{
		auto* values = in == bench.details ? bench.provider->values() : bench.provider->batchItem()->property("values").value<QAbstractItemModel*>();
		QModelIndex index;
		QMetaObject::invokeMethod(values, "indexOfPath", Q_RETURN_ARG(QModelIndex, index), Q_ARG(QString, QLatin1String(path)));
		return index.data(role).toString();
	}
	// The array of a cell folded, by its chevron.
	void fold(const char* path)
	{
		foldOver(find(path).row);
		CHECK(!look(path).grid);
	}
	// What holds a row folded, an array or a structure.
	void foldOver(QQuickItem* row)
	{
		const auto depth = row->property("depth").toInt();
		QQuickItem* holder = nullptr;
		for (auto* one : row->parentItem()->childItems())
			if (one->objectName() == QStringLiteral("valueRow") && one->isVisible() && !one->property("aside").toBool() &&
			    one->property("depth").toInt() < depth && one->y() < row->y() && (!holder || one->y() > holder->y()))
				holder = one;
		CHECK(holder);
		auto* chevron = holder->property("indicator").value<QQuickItem*>();
		CHECK(chevron);
		QTest::mouseClick(bench.window, Qt::LeftButton, Qt::NoModifier,
		                  chevron->mapToScene(QPointF(chevron->width() / 2, chevron->height() / 2)).toPoint());
		calm(bench.window);
	}
	QQuickItem* lineItem(const char* path) { return visual(find(path).grid, "gridCaption"); }
	QString line(const char* path)
	{
		auto* item = lineItem(path);
		return item ? item->property("text").toString() : QString{};
	}
	Place place(QQuickItem* item)
	{
		const auto rect = item->mapRectToItem(in, QRectF(0, 0, item->width(), item->height()));
		return {rect.x(), rect.y(), rect.width(), rect.height()};
	}
	// Every branch open, by the keys.
	void unfold()
	{
		bench.need("valueTree", in)->forceActiveFocus(Qt::TabFocusReason);
		bench.key(Qt::Key_Home);
		bench.key(Qt::Key_Asterisk);
	}
	// Where the table's rows are, for what must not move.
	std::vector<Place> rows()
	{
		std::vector<Place> out;
		const std::function<void(QQuickItem*)> go = [&](QQuickItem* one) {
			if (!one->isVisible() || one->property("aside").toBool())
				return;
			if (one->objectName() == QStringLiteral("valueRow"))
				out.push_back(place(one));
			for (auto* child : one->childItems())
				go(child);
		};
		go(bench.need("valueSection", in));
		std::sort(out.begin(), out.end(), [](const Place& a, const Place& b) { return a.y < b.y; });
		return out;
	}
	// Every two texts of the table that lie on one another, by the room their words take.
	QStringList overlaps()
	{
		std::vector<std::pair<QString, QRectF>> all;
		const std::function<void(QQuickItem*)> go = [&](QQuickItem* one) {
			if (!one->isVisible() || one->opacity() <= 0 || one->property("aside").toBool())
				return;
			const auto words = one->property("text").toString();
			const bool edited = one->inherits("QQuickTextInput");
			if (!words.isEmpty() && (edited || one->inherits("QQuickText"))) {
				QRectF rect(0, 0, one->width(), one->height());
				if (!edited) {
					const double wide = std::min(one->property("contentWidth").toDouble(), one->width()), tall = one->property("contentHeight").toDouble();
					const double left = one->property("leftPadding").toDouble(), end = one->width() - one->property("rightPadding").toDouble();
					const int across = one->property("effectiveHorizontalAlignment").toInt(), down = one->property("verticalAlignment").toInt();
					rect = {across == int(Qt::AlignRight) ? end - wide : across == int(Qt::AlignHCenter) ? (left + end - wide) / 2 : left,
					        down == int(Qt::AlignVCenter) ? (one->height() - tall) / 2 : 0, wide, tall};
				}
				all.emplace_back(words, one->mapRectToItem(in, rect));
			}
			if (!edited)
				for (auto* child : one->childItems())
					go(child);
		};
		go(bench.need("valueSection", in));
		QStringList out;
		for (std::size_t one = 0; one < all.size(); ++one)
			for (std::size_t two = one + 1; two < all.size(); ++two)
				if (const auto both = all[one].second.intersected(all[two].second); both.width() > 1 && both.height() > 1)
					out << QStringLiteral("\"%1\" on \"%2\"").arg(all[two].first, all[one].first);
		return out;
	}
	// The line under the grid of a cell: whole, inside the table, under every
	// line of the grid's cells and over the next row, with nothing on anything.
	void lineStands(const char* path, int from)
	{
		const auto one = find(path);
		auto* line = lineItem(path);
		checks::check(line != nullptr, from, "a line under the grid");
		const auto at = place(line), row = place(one.row);
		const auto grid = place(one.grid);
		const double cells = one.grid->property("lines").toInt() * bench.engine.singletonInstance<QObject*>("Telemetry", "Type")->property("rowHeight").toDouble();
		const bool fits = !line->property("truncated").toBool() && line->property("contentWidth").toDouble() <= at.width + 0.51;
		const bool inside = at.x >= -0.51 && right(at) <= in->width() + 0.51 && at.width > in->width() * 0.5;
		const bool under = at.y >= grid.y + cells - 0.51 && at.y + at.height <= row.y + row.height + 0.51;
		bool clear = true;
		for (const auto& other : rows())
			clear = clear && (other.y <= row.y + 0.51 || other.y >= row.y + row.height - 0.51);
		const auto on = overlaps();
		if (!(fits && inside && under && clear && on.isEmpty())) {
			say("the line", at);
			say("the grid", grid);
			say("its row", row);
			std::printf("  \"%s\"%s%s\n", qPrintable(line->property("text").toString()), fits ? "" : " is cut; ", qPrintable(on.join(QStringLiteral("; "))));
		}
		checks::check(fits, from, "the line is whole");
		checks::check(inside, from, "the line is as wide as the table");
		checks::check(under, from, "the line is under the grid, in its row");
		checks::check(clear, from, "the next row is under the line");
		checks::check(on.isEmpty(), from, "nothing lies on anything");
	}
};
#define LINE_STANDS(cells, path) (cells).lineStands(path, __LINE__)
QString notChanged(const char* element, const char* typed, const QString& why)
{
	return QStringLiteral("%1 not changed: \u201c%2\u201d \u00b7 %3").arg(QLatin1String(element), QLatin1String(typed), why);
}

struct CellCase {
	const char *path, *cell, *element, *typed, *before, *next, *previous, *neighbour, *far;
};
// Past its type, and past the device's range though not its type.
constexpr std::array cellCases{
    CellCase{"dac/Taps", "[3]", "[3]", "300", "13", "[4]", "[2]", "[6]", "[9]"},
    CellCase{"dac/Tuning", "Levels[3]", "[3]", "5000", "103", "Levels[4]", "Levels[2]", "Levels[6]", "Shift"}};

// A CELL LEFT with what is no value, whichever way: the draft has the value from
// before the edit, never the last keystroke that was one, and the line under the
// grid says which element and what was typed.
void cellsRefused()
{
	for (const auto& one : cellCases) {
		Bench bench{700};
		Cells cells{bench};
		const auto click = [&](const char* path) {
			if (std::string_view(path).find('[') != std::string_view::npos)
				cells.click(path);
			else {
				// On the number: beside it is the unit's place.
				auto* value = bench.shownRow(path)->property("valueItem").value<QQuickItem*>();
				auto* text = bench.need("valueText", value);
				QTest::mouseClick(bench.window, Qt::LeftButton, Qt::NoModifier, text->mapToScene(QPointF(text->width() - 6, text->height() / 2)).toPoint());
				CHECK(await([&] { return value->property("open").toBool(); }, 1000));
			}
		};
		const std::vector<std::pair<const char*, std::function<void()>>> ways{
		    {"another cell of the grid", [&] { click(one.neighbour); CHECK(cells.open(one.neighbour)); }},
		    {"Tab", [&] { bench.key(Qt::Key_Tab); CHECK(cells.open(one.next)); }},
		    {"Shift+Tab", [&] { bench.key(Qt::Key_Backtab); CHECK(cells.open(one.previous)); }},
		    {"a cell of another row", [&] { click(one.far); }},
		    {"the focus elsewhere", [&] { take(bench, "endpointSelectionTitle"); }},
		    {"the array folded", [&] { cells.fold(one.cell); }},
		    {"the link", [&] { bench.cut(); }},
		};
		QStringList wrong;
		for (const auto& [name, leave] : ways) {
			bench.provider->cancelEdit();
			bench.pick("demo/Stop");
			bench.pick(one.path);
			cells.unfold();
			CHECK(cells.line(one.cell).isEmpty() && cells.draft(one.cell) == QLatin1String(one.before));
			cells.type(one.cell, one.typed);
			CHECK(cells.refused(one.cell) && cells.typed(one.cell) == QLatin1String(one.typed));
			const auto why = cells.line(one.cell);
			leave();
			calm(bench.window);
			// Without a device a value is only shown.
			const auto draft = cells.draft(one.cell, bench.provider->connected() ? int(ux::ValueModel::EditorTextRole) : int(ux::ValueModel::ValueRole));
			if (!cells.look(one.cell).grid)
				cells.unfold();
			std::printf("  %s, %s: the draft has %s, \"%s\"\n", one.path, name, qPrintable(draft), qPrintable(cells.line(one.cell)));
			if (draft != QLatin1String(one.before) || why.isEmpty() || cells.line(one.cell) != notChanged(one.element, one.typed, why))
				wrong << QLatin1String(name);
		}
		if (!wrong.isEmpty())
			std::printf("  %s left wrong by: %s\n", one.path, qPrintable(wrong.join(QStringLiteral(", "))));
		CHECK(wrong.isEmpty() && writes == 0);

		// The words stay while the next cell is edited and closed, and go when
		// another one of the grid is opened, or another endpoint is.
		bench.open();
		bench.allow(true);
		bench.provider->cancelEdit();
		bench.pick("demo/Stop");
		bench.pick(one.path);
		cells.unfold();
		cells.type(one.cell, one.typed);
		cells.click(one.neighbour);
		const auto words = cells.line(one.cell);
		CHECK(words.startsWith(QStringLiteral("[3] not changed")));
		bench.keys("4");
		CHECK(cells.line(one.cell) == words);
		bench.key(Qt::Key_Return);
		CHECK(!cells.open(one.neighbour) && cells.line(one.cell) == words && cells.draft(one.neighbour) == QStringLiteral("4"));
		cells.click(one.next);
		CHECK(cells.open(one.next) && !cells.line(one.cell).contains(QStringLiteral("not changed")));
		bench.key(Qt::Key_Escape);
		cells.type(one.cell, one.typed);
		bench.key(Qt::Key_Tab);
		CHECK(cells.line(one.cell) == words);
		bench.key(Qt::Key_Tab); // on from a cell that holds a value
		CHECK(!cells.line(one.cell).contains(QStringLiteral("not changed")));

		// Enter leaves the editor open with its text, as a single value's.
		bench.key(Qt::Key_Escape);
		cells.type(one.cell, one.typed);
		const auto why = cells.line(one.cell);
		bench.key(Qt::Key_Return);
		CHECK(cells.open(one.cell) && cells.typed(one.cell) == QLatin1String(one.typed) && cells.line(one.cell) == why);
		// Another endpoint picked under it: nothing of it is left, there or here.
		CHECK(bench.provider->selectEndpoint(endpoint(bench.provider->endpoints(), QStringLiteral("demo/adc/Config"))));
		bench.settle();
		CHECK(!bench.provider->editing() && !bench.item("gridCaption"));
		bench.pick(one.path);
		cells.unfold();
		CHECK(!bench.provider->editing() && cells.draft(one.cell) == QLatin1String(one.before) && cells.line(one.cell).isEmpty());

		// A value is kept, whichever cell is next, and only it is written.
		cells.type(one.cell, "44");
		cells.type(one.neighbour, one.typed);
		cells.click(one.next);
		CHECK(cells.draft(one.cell) == QStringLiteral("44") && cells.draft(one.neighbour) != QStringLiteral("44"));
		bench.key(Qt::Key_Escape);
		CHECK(bench.provider->apply());
		bench.settle();
		CHECK(writes == 1);
		if (std::string_view(one.path) == "dac/Taps")
			CHECK(taps[3] == 44 && taps[6] == 16 && taps[4] == 14);
		else
			CHECK(tuning.Levels[3] == 44 && tuning.Levels[6] == 106 && tuning.Levels[4] == 104);
	}
	// A Service's response holds an array of the same path: the words are under
	// the request's.
	Bench bench{700};
	Cells cells{bench};
	bench.pick("dac/Echo");
	CHECK(bench.provider->callService());
	bench.settle();
	cells.unfold();
	cells.type("Parts[3]", "300");
	bench.key(Qt::Key_Tab);
	bench.key(Qt::Key_Escape);
	auto* response = bench.need("responseSection");
	CHECK(visual(response, "gridCells") && !visual(response, "gridCaption"));
	CHECK(cells.line("Parts[3]") == notChanged("[3]", "300", QStringLiteral("u8 takes 0 to 255.")) && cells.draft("Parts[3]") == QStringLiteral("0"));

	// The row goes out of the window with the editor open in it.
	CHECK(bench.window->setProperty("paneHeight", 240));
	bench.pick("dac/Table");
	cells.type("[3]", "300");
	const auto why = cells.line("[3]");
	auto* scroll = bench.need("endpointBodyScroll");
	CHECK(scroll->setProperty("contentY", 300));
	calm(bench.window);
	CHECK(!cells.look("[3]").grid);
	std::printf("  scrolled away: the draft has %s\n", qPrintable(cells.draft("[3]")));
	CHECK(cells.draft("[3]") == QStringLiteral("3"));
	bench.keys("7"); // no key goes to a row out of sight
	CHECK(!bench.provider->editing());
	CHECK(scroll->setProperty("contentY", 0));
	calm(bench.window);
	CHECK(cells.draft("[3]") == QStringLiteral("3") && cells.line("[3]") == notChanged("[3]", "300", why));
}

// ... and in the Batch: another item is picked, by the pointer or by the program.
void cellsLeftByBatch()
{
	const auto second = [](Bench& bench, bool byPointer) {
		if (byPointer) {
			QQuickItem* row = nullptr;
			CHECK(QMetaObject::invokeMethod(bench.need("batchList", bench.batch), "itemAtIndex", Q_RETURN_ARG(QQuickItem*, row), Q_ARG(int, 1)) && row);
			QTest::mouseClick(bench.window, Qt::LeftButton, Qt::NoModifier, row->mapToScene(QPointF(row->width() / 2, row->height() / 2)).toPoint());
		} else {
			CHECK(bench.provider->selectBatch(1));
		}
		calm(bench.window);
	};
	for (const bool byPointer : {true, false}) {
		Bench bench{px700()};
		bench.window->setWidth(1700);
		auto* pane = bench.batchPane("dac/Taps");
		CHECK(bench.provider->executeBatch());
		bench.settle();
		auto* item = qobject_cast<ux::BatchItemDetails*>(bench.provider->batchItem());
		CHECK(item && item->setOperation(QStringLiteral("write")));
		CHECK(bench.provider->addBatchPaths({QStringLiteral("dac/Taps")}).value(QStringLiteral("refused")).toList().isEmpty());
		CHECK(bench.provider->selectBatch(0));
		calm(bench.window);
		Cells cells{bench, pane};
		CHECK(cells.draft("[3]") == QStringLiteral("13"));
		cells.type("[3]", "300");
		CHECK(cells.refused("[3]"));
		second(bench, byPointer);
		CHECK(item->property("item").toInt() == 2 && !bench.item("gridCaption", pane));
		CHECK(bench.provider->selectBatch(0));
		calm(bench.window);
		std::printf("  another item picked %s: the item has %s\n", byPointer ? "by the pointer" : "by the program", qPrintable(cells.draft("[3]")));
		CHECK(cells.draft("[3]") == QStringLiteral("13") && !bench.item("gridCaption", pane));
	}
	// A single value the same: 60000 of at most 50000.
	for (const bool byPointer : {true, false}) {
		BatchWrite batch;
		auto& bench = batch.bench;
		CHECK(bench.provider->executeBatch());
		bench.settle();
		batch.operation("write");
		CHECK(bench.provider->addBatchPaths({QStringLiteral("demo/adc/channel1/Gain")}).value(QStringLiteral("refused")).toList().isEmpty());
		CHECK(bench.provider->selectBatch(0));
		calm(bench.window);
		const auto shown = [&] { return bench.shownRow("RateHz", batch.pane)->property("cellValue").toString(); };
		const auto before = shown();
		auto* value = bench.shownRow("RateHz", batch.pane)->property("valueItem").value<QQuickItem*>();
		QTest::mouseClick(bench.window, Qt::LeftButton, Qt::NoModifier, value->mapToScene(QPointF(value->width() / 2, 8)).toPoint());
		calm(bench.window);
		bench.keys("60000");
		CHECK(value->property("invalid").toBool());
		second(bench, byPointer);
		CHECK(bench.provider->selectBatch(0));
		calm(bench.window);
		std::printf("  a single value, %s: \"%s\"\n", byPointer ? "by the pointer" : "by the program", qPrintable(shown()));
		CHECK(shown() == before);
	}
}

// A NUMBER REFUSED AFTER DIGITS THAT WERE ONE: 60000 of at most 50000 is 6, 60,
// 600 and 6000 first, and 300 in a u8 is 3 and 30.
struct Refused {
	const char *path, *cell, *typed;
	int before;
	// The endpoint's own button; another value of it, edited before.
	const char *button, *other, *otherText;
	bool array() const { return std::string_view(cell).find('[') != std::string_view::npos; }
	bool field() const { return std::string_view(button) == "applyButton"; }
	// Its table is higher than its pane.
	bool tall() const { return std::string_view(path) == "dac/Profile"; }
};
constexpr std::array refusals{Refused{"demo/adc/Config", "RateHz", "60000", 1000, "applyButton", "mode", "2"},
                              Refused{"dac/Taps", "[3]", "300", 13, "applyButton", "[9]", "77"},
                              Refused{"dac/Profile", "Limit", "60000", 1000, "applyButton", "Points[9]", "7"},
                              Refused{"dac/Profile", "Points[3]", "300", 0, "applyButton", "Limit", "2000"},
                              Refused{"demo/Measure", "Channel", "300", 0, "executeButton", "Samples", "20"},
                              Refused{"demo/Scale", "value", "12x", 0, "callServiceButton", "factor", "3"},
                              Refused{"dac/Echo", "Parts[3]", "300", 0, "callServiceButton", "Parts[6]", "7"}};
constexpr Refused oneValue{"demo/adc/channel1/Gain", "", "25", 1, "applyButton", "", ""};
struct Typing {
	Bench& bench;
	const Refused& one;
	Cells cells;
	explicit Typing(Bench& at, const Refused& what, QQuickItem* in = nullptr) : bench(at), one(what), cells(at, in)
	{
		if (one.array() || one.tall())
			cells.unfold();
	}
	QQuickItem* cell() { return one.array() ? cells.editor(one.cell) : bench.shownRow(one.cell, cells.in)->property("valueItem").value<QQuickItem*>(); }
	void open()
	{
		if (one.array()) {
			cells.click(one.cell);
		} else {
			auto* text = bench.need("valueText", cell());
			QTest::mouseClick(bench.window, Qt::LeftButton, Qt::NoModifier, text->mapToScene(QPointF(text->width() - 6, text->height() / 2)).toPoint());
		}
		CHECK(await([&] { auto* now = cell(); return now && now->property("open").toBool(); }, 1000));
	}
	void type()
	{
		open();
		bench.keys(one.typed);
		CHECK(stands(one.typed));
	}
	// The refused text is in the open editor, and the keys are.
	bool stands(const char* text)
	{
		auto* now = cell();
		if (!now || !now->property("open").toBool() || !now->property("invalid").toBool())
			return false;
		auto* editor = bench.need("scalarEditor", now);
		return editor->hasActiveFocus() && editor->property("text").toString() == QLatin1String(text);
	}
	int draft() { return int(std::lround(cells.draft(one.cell).toDouble())); }
	QQuickItem* scroll() { return bench.need("endpointBodyScroll", cells.in); }
	QRectF inScroll(QQuickItem* now) { return now->mapRectToItem(scroll(), QRectF(0, 0, now->width(), now->height())); }
	// Under the edge of a pane made too low for it.
	void under()
	{
		auto* now = cell();
		CHECK(bench.window->setProperty("paneHeight", 70));
		calm(bench.window);
		CHECK(scroll()->setProperty("contentY", 0));
		calm(bench.window);
		CHECK(scroll()->height() > 0 && inScroll(now).top() >= scroll()->height());
	}
	// Back at the table's top.
	void back()
	{
		CHECK(scroll()->setProperty("contentY", 0));
		calm(bench.window);
	}
	// Scrolled past, to the table's end; a row far out of sight is taken away.
	void past()
	{
		const QPointer<QQuickItem> now = cell();
		CHECK(scroll()->setProperty("contentY", scroll()->property("contentHeight").toDouble() - scroll()->height()));
		calm(bench.window);
		if (now && now->isVisible() && inScroll(now).bottom() > 0)
			std::printf("  %s is still in sight: at %g to %g, %g of %g scrolled by %g\n", one.cell, inScroll(now).top(), inScroll(now).bottom(), scroll()->height(),
			            scroll()->property("contentHeight").toDouble(), scroll()->property("contentY").toDouble());
		CHECK(!now || !now->isVisible() || inScroll(now).bottom() <= 0);
	}
	void press(QQuickItem* on)
	{
		QTest::mouseClick(bench.window, Qt::LeftButton, Qt::NoModifier, on->mapToScene(QPointF(on->width() / 2, on->height() / 2)).toPoint());
		calm(bench.window);
	}
	// What the device had for it.
	std::vector<int> had()
	{
		std::vector<int> out;
		for (const auto& [name, number] : sent)
			if (name == one.cell)
				out.push_back(number);
		return out;
	}
};
QString told(const std::vector<int>& numbers)
{
	QStringList out;
	for (const int number : numbers)
		out << QString::number(number);
	return out.isEmpty() ? QStringLiteral("nothing") : out.join(QStringLiteral(", "));
}

// NOTHING OF IT IS SENT, whichever way sending is started and wherever the cell
// is by then: the device has the value from before the edit, or nothing.
struct Sent {
	QStringList wrong;
	void judge(Typing& typing, const char* where, const char* way, int draft)
	{
		const auto& one = typing.one;
		const auto had = typing.had();
		std::printf("  %s, %s = %s, %s, %s: the device had %s, the draft has %d\n", one.path, one.cell, one.typed, where, way, qPrintable(told(had)), draft);
		if (draft != one.before || std::any_of(had.begin(), had.end(), [&](int number) { return number != one.before; }))
			wrong << QStringLiteral("%1, %2 = %3, %4, %5: sent %6, left %7").arg(QLatin1String(one.path), QLatin1String(one.cell), QLatin1String(one.typed), QLatin1String(where), QLatin1String(way), told(had)).arg(draft);
	}
	void none()
	{
		if (!wrong.isEmpty())
			std::printf("  WRONG\n  %s\n", qPrintable(wrong.join(QStringLiteral("\n  "))));
		CHECK(wrong.isEmpty());
	}
};
void refusedSent()
{
	Sent all;
	for (const auto& one : refusals) {
		Bench bench{700};
		for (const std::string_view where : {"in sight", "under the pane's edge", "scrolled past"})
			for (const std::string_view way : {"its button", "Ctrl+Enter", "the program"}) {
				if (where == "scrolled past" && (!one.tall() || way == "its button"))
					continue;
				bench.again(one.path);
				bench.type(one.other, one.otherText);
				Typing typing{bench, one};
				typing.type();
				if (where == "under the pane's edge")
					typing.under();
				else if (where == "scrolled past")
					typing.past();
				const int draft = typing.draft();
				if (way == "its button")
					typing.press(bench.need(one.button));
				else if (way == "Ctrl+Enter")
					bench.key(Qt::Key_Return, Qt::ControlModifier);
				else if (one.field())
					bench.provider->apply();
				else if (std::string_view(one.button) == "executeButton")
					bench.provider->executeCommand();
				else
					bench.provider->callService();
				// The panel's own ways are shut, and the text stays to be put right.
				if (way != "the program" && where != "scrolled past" && !(typing.had().empty() && typing.stands(one.typed)))
					all.wrong << QStringLiteral("%1, %2: the text did not stay").arg(QLatin1String(one.path), QLatin1String(way.data()));
				bench.settle();
				all.judge(typing, where.data(), way.data(), draft);
			}
	}
	all.none();
}
void refusedSentBatch()
{
	Sent all;
	for (const auto& one : refusals) {
		ux::UndoHistory history;
		Bench bench{px700()};
		bench.provider->setHistory(&history);
		bench.window->setWidth(1700);
		auto* pane = bench.batchPane(one.path);
		if (one.field()) {
			// From the value read, as the operator has it.
			CHECK(bench.provider->executeBatch());
			bench.settle();
			CHECK(qobject_cast<ux::BatchItemDetails*>(bench.provider->batchItem())->setOperation(QStringLiteral("write")));
			calm(bench.window);
		}
		Typing typing{bench, one, pane};
		for (const bool past : {false, true})
			for (const std::string_view way : {"Execute Batch", "the program", "the program, from this item"}) {
				if (past && !one.tall())
					continue;
				typing.back();
				sent.clear();
				CHECK(typing.draft() == one.before);
				const int steps = history.count();
				typing.type();
				if (history.count() != steps)
					all.wrong << QStringLiteral("%1, %2: a step to undo").arg(QLatin1String(one.path), QLatin1String(one.cell));
				if (past)
					typing.past();
				const int draft = typing.draft();
				if (way == "Execute Batch")
					typing.press(bench.need("executeBatchButton", bench.batch));
				else if (way == "the program")
					bench.provider->executeBatch();
				else
					bench.provider->executeBatchFrom(0);
				bench.settle();
				all.judge(typing, past ? "in the Batch, scrolled past" : "in the Batch", way.data(), draft);
				CHECK(typing.had().size() == 1);
			}
	}
	all.none();
}

// WHILE IT STANDS in the editor the draft has the value from before; Cancel, Apply
// and Read neither move nor come and go under the typing, and Apply is grey.
void refusedDraft()
{
	QStringList wrong;
	for (const auto& one : {refusals[0], refusals[1], refusals[2]}) {
		const auto expect = [&](bool good, const char* what) {
			if (good)
				return;
			wrong << QStringLiteral("%1, %2").arg(QLatin1String(one.path), QLatin1String(what));
			std::printf("  WRONG  %s, %s: %s\n", one.path, one.cell, what);
		};
		Bench bench{px700()};
		bench.pick(one.path);
		Typing typing{bench, one};
		auto& values = typing.cells;
		constexpr std::array names{"cancelEditButton", "applyButton", "refreshButton"};
		const auto places = [&] {
			std::array<Place, 3> out;
			for (std::size_t at = 0; at < names.size(); ++at)
				if (bench.item(names[at]))
					out[at] = bench.place(names[at]);
			return out;
		};
		const auto usable = [&](const char* name) {
			auto* button = bench.item(name);
			return button && button->isEnabled();
		};
		// Nothing is edited: Read alone, and no mark in the table.
		const auto untouched = [&] {
			return !bench.provider->editing() && !bench.item(names[0]) && !bench.item(names[1]) && usable(names[2]) && !bench.item("unsentMark");
		};
		// An edit is open: the three where they were; Apply when there is something to send.
		std::array<Place, 3> stood{};
		const auto offered = [&](bool apply) { return places() == stood && usable(names[0]) && usable(names[1]) == apply && !usable(names[2]); };

		const std::string typed = one.typed;
		const auto last = typed.substr(typed.size() - 1), rest = typed.substr(0, typed.size() - 1);
		const auto readAlone = bench.place(names[2]);
		typing.open();
		expect(untouched(), "opened: something is edited");
		bench.keys(rest.c_str());
		stood = places();
		CHECK(bench.item(names[0]) && bench.item(names[1]) && offered(true));
		SAME("Read under an edit", stood[2], readAlone);
		for (int again = 0; again < 2; ++again) {
			bench.keys(last.c_str());
			CHECK(typing.stands(one.typed));
			expect(typing.draft() == one.before, "refused: the draft has part of it");
			expect(!bench.provider->editing() && !bench.item("unsentMark"), "refused: it counts as an edit");
			expect(offered(false), "refused: the buttons changed");
			bench.key(Qt::Key_Backspace);
			expect(QString::number(typing.draft()) == QLatin1String(rest.c_str()) && bench.provider->editing(), "put right: it is not in the draft");
			expect(offered(true), "put right: the buttons changed");
		}
		// Esc: as it was, and nothing said.
		bench.keys(last.c_str());
		bench.key(Qt::Key_Escape);
		expect(untouched() && typing.draft() == one.before, "Esc: something is edited");
		// Left: as it was, and said.
		typing.type();
		bench.key(Qt::Key_Tab);
		bench.key(Qt::Key_Escape);
		expect(untouched() && typing.draft() == one.before, "Tab: something is edited");
		const auto words = one.array() ? values.look(one.cell).grid->property("refusal").toString() : bench.caption(one.cell);
		expect(words.contains(QLatin1String(one.typed)), "Tab: not said");

		// No value from its first key on: the same buttons, and gone with it.
		typing.open();
		bench.keys("x");
		CHECK(typing.stands("x"));
		expect(offered(false) && !bench.item("unsentMark"), "x: the buttons are not there, or not grey");
		bench.keys("y");
		expect(offered(false), "xy: the buttons changed");
		bench.key(Qt::Key_Escape);
		expect(untouched(), "x, Esc: something is edited");
		typing.open();
		bench.keys("x");
		bench.key(Qt::Key_Tab);
		bench.key(Qt::Key_Escape);
		expect(untouched(), "x, Tab: something is edited");

		// Cancel by the pointer, with nothing else edited and with something.
		for (const bool other : {false, true}) {
			if (other)
				bench.type(one.other, one.otherText);
			typing.type();
			typing.press(bench.need(names[0]));
			expect(untouched() && typing.draft() == one.before, other ? "Cancel over an edit: something is edited" : "Cancel: something is edited");
		}

		// Another value edited before it is the one edit there is, and what is sent.
		bench.type(one.other, one.otherText);
		typing.type();
		expect(bench.status() == QStringLiteral("Edited, not applied \u00b7 1 change"), "another edit: not the one change");
		bench.key(Qt::Key_Tab);
		bench.key(Qt::Key_Escape);
		expect(bench.provider->canApply() && bench.provider->apply(), "another edit: it cannot be applied");
		bench.settle();
		expect(typing.had() == std::vector{one.before} && values.draft(one.other) == QLatin1String(one.otherText), "another edit: sent wrong");

		// Opened on a value edited before: that edit is what stands again.
		typing.open();
		bench.keys("44");
		bench.key(Qt::Key_Return);
		CHECK(typing.draft() == 44);
		for (const auto key : {Qt::Key_Escape, Qt::Key_Tab}) {
			typing.type();
			expect(typing.draft() == 44 && bench.provider->editing() && bench.item("unsentMark"), "over an edit: the edit is lost");
			expect(offered(false), "over an edit: the buttons changed");
			bench.key(key);
			expect(typing.draft() == 44 && bench.provider->editing() && usable(names[1]), "over an edit, left: the edit is lost");
			if (key == Qt::Key_Tab)
				bench.key(Qt::Key_Escape);
		}
		bench.provider->cancelEdit();
		calm(bench.window);

		// The device has another value by now, and it is read with the editor open:
		// that one stands, and is no edit.
		typing.type();
		config.RateHz = 1234;
		taps[3] = 14;
		profile.Limit = 1234;
		const int now = one.array() ? 14 : 1234;
		if (bench.provider->refresh()) {
			bench.settle();
			expect(typing.draft() == now && !bench.provider->editing(), "read meanwhile: not the device's value");
			if (typing.cell() && typing.cell()->property("open").toBool()) {
				bench.key(Qt::Key_Backspace);
				bench.keys(last.c_str());
				expect(typing.draft() == now && !bench.provider->editing(), "read meanwhile, typed on: an old value is edited in");
				bench.key(Qt::Key_Escape);
			}
		} else {
			wrong << QStringLiteral("%1, read meanwhile: refused").arg(QLatin1String(one.path));
			bench.key(Qt::Key_Escape);
		}
		expect(untouched() && typing.draft() == (one.array() ? int(taps[3]) : typing.draft()), "read meanwhile, left: something is edited");

		// Another endpoint picked, and the link lost: nothing of it is kept.
		bench.provider->cancelEdit();
		bench.pick("demo/Stop");
		bench.pick(one.path);
		if (one.array() || one.tall())
			typing.cells.unfold();
		typing.type();
		expect(!bench.provider->selectionRequiresDiscard(), "another endpoint: asks to discard");
		bench.pick("demo/Stop");
		bench.pick(one.path);
		if (one.array() || one.tall())
			typing.cells.unfold();
		expect(untouched() && typing.draft() == now, "another endpoint: something is edited");
		typing.type();
		bench.cut();
		expect(!bench.provider->editing(), "the link lost: it waits to be applied");
		bench.open();
		bench.allow(true);
		expect(!bench.provider->editing() && typing.draft() == now, "the link back: something is edited");
	}

	// The note of a refused Apply: a text that is no value leaves it.
	Bench bench{px700()};
	bench.pick("demo/adc/Config");
	Typing typing{bench, refusals[0]};
	typing.open();
	bench.keys("7777");
	bench.key(Qt::Key_Return);
	CHECK(bench.provider->apply());
	bench.settle();
	const auto note = bench.caption("RateHz");
	CHECK(note.startsWith(QStringLiteral("Not applied")) && typing.draft() == 7777);
	const auto status = bench.status();
	typing.open();
	bench.keys("x");
	bench.key(Qt::Key_Escape);
	std::printf("  after a refused Apply: \"%s\", \"%s\"\n", qPrintable(bench.caption("RateHz")), qPrintable(bench.status()));
	if (bench.caption("RateHz") != note || bench.status() != status || typing.draft() != 7777)
		wrong << QStringLiteral("a refused Apply's note is gone");
	typing.type();
	bench.key(Qt::Key_Escape);
	if (typing.draft() != 7777 || !bench.provider->canApply())
		wrong << QStringLiteral("a refused Apply's draft is gone");
	if (!wrong.isEmpty())
		std::printf("  %s\n", qPrintable(wrong.last()));
	CHECK(wrong.isEmpty());
}

// WHILE THE DEVICE IS AT WORK no value is taken, none back either: digits typed
// on into a run are a number when it is over, or refused whole then, wherever
// the cell is by that time: left, scrolled away, folded, or gone with the link.
void refusedBusy()
{
	QStringList wrong;
	for (const auto* each : {&refusals[0], &refusals[1], &refusals[2], &refusals[3], &refusals[6], &oneValue}) {
		const auto& one = *each;
		std::optional<Bench> window;
		const std::string typed = one.typed;
		struct Text {
			const char* what;
			// Typed before the run and into it; what is a value of it, if any.
			std::string before, into;
			int value;
		};
		const std::string part = typed.substr(0, typed.size() - 1);
		for (const Text& text : {Text{"refused", typed.substr(0, 1), typed.substr(1), one.before}, Text{"a value", "4", "4", 44},
		                         Text{"refused, then put right", part, typed.substr(typed.size() - 1) + "\b", std::stoi(part)}})
			for (const std::string_view left : {"", "Tab", "Esc", "scrolled away", "scrolled away and back", "folded", "the link"}) {
				if ((left.starts_with("scrolled") && !one.tall()) || (left == "the link" && !one.field()))
					continue;
				// Every text for one value and for one of an array; and one that is
				// alone in its table is folded by nothing.
				const bool plain = std::string_view(text.what) == "refused";
				if ((!plain && &one != &refusals[0] && &one != &refusals[1]) || (left == "folded" && &one == &oneValue))
					continue;
				if (!window) {
					window.emplace(px700());
					// A read: a write would take the draft with it.
					CHECK(await([&] { return window->provider->batchSupported(); }));
					CHECK(window->provider->addBatchPaths({QStringLiteral("demo/adc/channel1/Gain"), QStringLiteral("dac/Taps")}).value(QStringLiteral("refused")).toList().isEmpty());
				}
				auto& bench = *window;
				bench.again(one.path);
				Typing typing{bench, one};
				const auto line = [&] { return one.array() ? typing.cells.line(one.cell) : bench.caption(one.cell); };
				typing.open();
				bench.keys(text.before.c_str());
				bool worked = false;
				onWork = [&] {
					try {
						calm(bench.window);
						CHECK(bench.provider->batchPending());
						for (const char key : text.into)
							key == '\b' ? bench.key(Qt::Key_Backspace) : bench.keys(std::string(1, key).c_str());
						// Nothing else can be picked under it.
						CHECK(!bench.provider->selectEndpoint(endpoint(bench.provider->endpoints(), QStringLiteral("demo/Scale"))) && !bench.provider->selectBatch(1));
						if (left == "Tab" || left == "Esc")
							bench.key(left == "Tab" ? Qt::Key_Tab : Qt::Key_Escape);
						else if (left.starts_with("scrolled"))
							typing.past();
						else if (left == "folded")
							typing.cells.foldOver(one.array() ? typing.cells.find(one.cell).row : bench.shownRow(one.cell));
						else if (left == "the link")
							bench.listener.disconnectClient();
						if (left == "scrolled away and back")
							typing.back();
						worked = true;
					} catch (const Failed&) {
					}
				};
				CHECK(bench.provider->executeBatch());
				bench.settle();
				CHECK(worked);
				if (left == "the link") {
					CHECK(await([&] { return !bench.session->connected() && !bench.provider->connected(); }));
					bench.open();
					bench.allow(true);
				}
				// What was a value when the cell went is kept, as with no run; one
				// typed into the run is taken only by an editor still open.
				const bool put = std::string_view(text.what) == "refused, then put right";
				const int right = left == "Esc" || !(put || left.empty()) ? one.before : text.value;
				const int draft = typing.draft();
				const bool edited = one.field() && draft != one.before;
				bool good = draft == right && (!one.field() || bench.provider->editing() == edited);
				if (left == "scrolled away")
					typing.back();
				else if (left == "folded" || left == "the link")
					typing.cells.unfold();
				const auto said = line();
				std::printf("  %s, %s = %s, %s%s%s: the draft has %d, \"%s\"\n", one.path, one.cell, typed.c_str(), text.what, left.empty() ? "" : ", ", left.data(), draft, qPrintable(said));
				if (left.empty()) {
					auto* now = typing.cell();
					good = good && now->property("open").toBool() && now->property("invalid").toBool() == (std::string_view(text.what) == "refused");
				} else {
					// What it says of the value is so.
					const bool denies = said.contains(QStringLiteral("not changed"), Qt::CaseInsensitive);
					good = good && !(denies && draft != one.before) && (left != "Tab" || denies == !put) && (left != "Esc" || !denies);
				}
				// And that is what goes to the device.
				sent.clear();
				if (one.field() ? bench.provider->apply() : bench.provider->callService())
					bench.settle();
				const auto had = typing.had();
				good = good && (had.empty() ? !edited : had == std::vector{right});
				if (!good)
					wrong << QStringLiteral("%1, %2 = %3, %4, %5: left %6, sent %7")
					             .arg(QLatin1String(one.path), QLatin1String(one.cell), QLatin1String(one.typed), QLatin1String(text.what), QLatin1String(left.data()))
					             .arg(draft)
					             .arg(told(had));
				// The Batch's items are of the session before.
				if (left == "the link")
					window.reset();
			}
	}
	if (!wrong.isEmpty())
		std::printf("  WRONG\n  %s\n", qPrintable(wrong.join(QStringLiteral("\n  "))));
	CHECK(wrong.isEmpty());
}

// THE LINE UNDER A GRID: what an open cell says, and why one was not changed, at
// the table's width under all the grid's lines; the rows below make room for it,
// nothing lies on anything, and without it nothing has moved.
void cellsLine()
{
	for (const double width : {300.0, 480.0, 1100.0})
		for (const auto& one : cellCases) {
			Bench bench{width};
			bench.window->setProperty("paneHeight", 640);
			Cells cells{bench};
			bench.pick(one.path);
			cells.unfold();
			const bool ranged = std::string_view(one.path) == "dac/Tuning";
			const auto stood = cells.rows();
			const auto still = [&](const char* when) {
				const auto now = cells.rows();
				if (now != stood)
					std::printf("  %g %s: the rows have moved\n", width, when);
				CHECK(now == stood && cells.line(one.cell).isEmpty());
			};
			CHECK(cells.overlaps().isEmpty());
			cells.type(one.cell, "44");
			// A cell that declares nothing says nothing.
			if (ranged) {
				CHECK(cells.line(one.cell) == QStringLiteral("Range 1 to 1000 mV"));
				LINE_STANDS(cells, one.cell);
			} else {
				still("a value typed");
			}
			bench.key(Qt::Key_Escape);
			still("left");
			cells.type(one.cell, one.typed);
			const auto why = cells.line(one.cell);
			std::printf("  %g %s: \"%s\"\n", width, one.path, qPrintable(why));
			if (ranged)
				CHECK(why.contains(QStringLiteral("1 to 1000")));
			else
				CHECK(why == QStringLiteral("u8 takes 0 to 255."));
			LINE_STANDS(cells, one.cell);
			bench.shot(at(ranged ? "cells-struct-open" : "cells-open", width));
			cells.click(one.neighbour);
			CHECK(cells.line(one.cell) == notChanged(one.element, one.typed, why));
			LINE_STANDS(cells, one.cell);
			bench.shot(at(ranged ? "cells-struct-next" : "cells-next", width));
			bench.key(Qt::Key_Escape);
			CHECK(cells.line(one.cell) == notChanged(one.element, one.typed, why));
			LINE_STANDS(cells, one.cell);
			bench.shot(at(ranged ? "cells-struct-left" : "cells-left", width));
			cells.click(one.cell);
			bench.key(Qt::Key_Escape);
			still("opened again");
		}
	// Low in the pane the line comes into sight with the text it is about.
	Bench bench{480};
	Cells cells{bench};
	bench.pick("dac/Taps");
	const auto last = cells.place(cells.find("[9]").row);
	CHECK(bench.window->setProperty("paneHeight", last.y + last.height + 1));
	calm(bench.window);
	cells.type("[9]", "300");
	calm(bench.window);
	const auto line = cells.place(cells.lineItem("[9]"));
	std::printf("  the line ends at %g of %g\n", line.y + line.height, bench.details->height());
	CHECK(line.y + line.height <= bench.details->height() + 0.51 && cells.open("[9]"));
}
void cellsLineBatch()
{
	for (const double width : {300.0, 480.0, 1100.0})
		for (const auto& one : cellCases) {
			Bench bench{px700()};
			bench.window->setWidth(1100);
			bench.window->setProperty("paneHeight", 300);
			auto* pane = bench.batchPane(one.path);
			// The list beside it takes its part of the window.
			for (int step = 0; step < 12 && std::abs(pane->width() - width) > 1; ++step) {
				bench.window->setWidth(bench.window->width() + int(std::lround((width - pane->width()) * 1.2)));
				calm(bench.window);
			}
			CHECK(std::abs(pane->width() - width) <= 1);
			CHECK(bench.provider->executeBatch());
			bench.settle();
			auto* item = qobject_cast<ux::BatchItemDetails*>(bench.provider->batchItem());
			CHECK(item && item->setOperation(QStringLiteral("write")));
			calm(bench.window);
			Cells cells{bench, pane};
			cells.unfold();
			const auto stood = cells.rows();
			cells.type(one.cell, one.typed);
			const auto why = cells.line(one.cell);
			LINE_STANDS(cells, one.cell);
			const auto name = std::string_view(one.path) == "dac/Taps" ? "cells-batch" : "cells-batch-struct";
			bench.shotOf(pane, at(name, width) + QStringLiteral("-open"));
			bench.key(Qt::Key_Tab);
			CHECK(cells.draft(one.cell) == QLatin1String(one.before));
			CHECK(cells.line(one.cell) == notChanged(one.element, one.typed, why));
			LINE_STANDS(cells, one.cell);
			bench.key(Qt::Key_Escape);
			LINE_STANDS(cells, one.cell);
			bench.shotOf(pane, at(name, width) + QStringLiteral("-left"));
			cells.click(one.cell);
			bench.key(Qt::Key_Escape);
			CHECK(cells.rows() == stood && cells.line(one.cell).isEmpty());
		}
}

// THE CURRENT ROW goes on with Tab: F2, and the number after it, are for the
// value edited last.
void tabRow()
{
	Bench bench{px700()};
	bench.pick("demo/Scale");
	bench.openCell("value");
	bench.keys("2");
	bench.key(Qt::Key_Tab);
	CHECK(focusOn(bench) == QStringLiteral("scalarEditor"));
	std::printf("  after Tab the current row is '%s'\n", qPrintable(currentPath(bench)));
	CHECK(currentPath(bench) == QStringLiteral("factor"));
	bench.keys("3");
	bench.key(Qt::Key_Return);
	bench.key(Qt::Key_F2);
	bench.keys("4");
	bench.key(Qt::Key_Return);
	const auto text = [&](const char* path) { return bench.row(path).data(ux::ValueModel::EditorTextRole).toString(); };
	CHECK(text("value") == QStringLiteral("2") && text("factor") == QStringLiteral("4"));
	bench.key(Qt::Key_F2);
	bench.key(Qt::Key_Backtab);
	CHECK(currentPath(bench) == QStringLiteral("value"));
	bench.key(Qt::Key_Escape);
	bench.key(Qt::Key_Down);
	CHECK(currentPath(bench) == QStringLiteral("factor"));
}

// THE BUTTONS' WORDS are of the endpoint on show: while only a Batch runs they
// are grey and say what they always do; its own action says what is going on.
void busyWords()
{
	Bench bench{px700()};
	CHECK(await([&] { return bench.provider->batchSupported(); }));
	CHECK(bench.provider->addBatchPaths({QStringLiteral("demo/adc/channel1/Gain = 2")}).value(QStringLiteral("refused")).toList().isEmpty());
	const auto text = [&](const char* name) { return bench.need(name)->property("text").toString(); };
	struct Case {
		const char *path, *typed, *value;
		std::vector<const char*> buttons;
	};
	const std::vector<Case> cases{{"demo/adc/Config", nullptr, nullptr, {"refreshButton"}},
	                              {"demo/adc/Config", "RateHz", "2000", {"cancelEditButton", "applyButton", "refreshButton"}},
	                              {"demo/Measure", nullptr, nullptr, {"executeButton"}},
	                              {"demo/Scale", nullptr, nullptr, {"callServiceButton"}}};
	QStringList untrue;
	for (const auto& one : cases) {
		bench.provider->cancelEdit();
		bench.pick("demo/Stop"); // the Batch before changed the device: read again
		bench.pick(one.path);
		if (one.typed)
			bench.type(one.typed, one.value);
		std::vector<std::pair<Place, QString>> before;
		for (const char* name : one.buttons)
			before.emplace_back(bench.place(name), text(name));
		bool looked = false;
		onWrite = [&] {
			try {
				calm(bench.window);
				CHECK(bench.provider->batchPending() && bench.provider->busy());
				for (std::size_t at = 0; at < one.buttons.size(); ++at) {
					SAME(one.buttons[at], bench.place(one.buttons[at]), before[at].first);
					CHECK(!bench.need(one.buttons[at])->isEnabled());
					if (text(one.buttons[at]) != before[at].second)
						untrue << QStringLiteral("%1: %2").arg(QLatin1String(one.path), text(one.buttons[at]));
				}
				looked = true;
			} catch (const Failed&) {
			}
		};
		CHECK(bench.provider->executeBatch());
		bench.settle();
		CHECK(looked);
	}
	if (!untrue.isEmpty())
		std::printf("  while a Batch runs, %s\n", qPrintable(untrue.join(QStringLiteral(", "))));
	CHECK(untrue.isEmpty() && executed == 0);
	bench.provider->cancelEdit();
	const auto own = [&](const char* path, const char* button, const QString& words, const std::function<bool()>& act) {
		bench.pick(path);
		const auto place = bench.place(button);
		bool looked = false;
		onWork = [&] {
			try {
				calm(bench.window);
				CHECK(text(button) == words && !bench.need(button)->isEnabled());
				SAME(button, bench.place(button), place);
				looked = true;
			} catch (const Failed&) {
			}
		};
		CHECK(act());
		bench.settle();
		CHECK(looked);
	};
	own("demo/adc/channel1/Gain", "refreshButton", QStringLiteral("Reading\u2026"), [&] { return bench.provider->refresh(); });
	own("demo/Measure", "executeButton", QStringLiteral("Executing\u2026"), [&] { return bench.provider->executeCommand(); });
	own("demo/Scale", "callServiceButton", QStringLiteral("Calling\u2026"), [&] { return bench.provider->callService(); });
}

// KEPT: the facts, the Modbus lines among them, outlive the link and its device's map.
void keptFacts()
{
	Bench bench{px700()};
	bench.pick("demo/adc/Config");
	const auto said = factsOf(bench);
	bench.cut();
	CHECK(factsOf(bench) == said);
	bench.open();
	CHECK(factsOf(bench) == said);
	bench.session->close();
	calm(bench.window);
	CHECK(factsOf(bench) == said);
	bench.wide(480);
	CHECK(bench.need("endpointModbusLine")->property("text").toString().contains(QStringLiteral("0x0000")));
}

// LOOK: every state once, for its picture.
void look()
{
	for (const double width : {700.0, 1100.0, 480.0, 320.0}) {
		Bench bench{width};
		bench.allow(false);
		bench.pick("demo/adc/Config");
		bench.shot(at("config-calm", width));
		bench.allow(true);
		bench.shot(at("config-allowed", width));
		bench.type("RateHz", "2000");
		bench.shot(at("config-editing", width));
		bench.allow(false);
		bench.shot(at("config-locked", width));
		bench.allow(true);
		bench.openCell("RateHz");
		bench.keys("60000");
		bench.shot(at("config-past", width));
		bench.key(Qt::Key_Escape);
		bench.type("RateHz", "7777");
		CHECK(bench.provider->apply());
		bench.settle();
		bench.shot(at("config-refused", width));
		bench.provider->cancelEdit();
		for (const char* path : {"demo/adc/channel1/Gain", "demo/Scale", "demo/Measure", "demo/Stop", "drive/Settings", "demo/adc/Wave"}) {
			bench.pick(path);
			bench.shot(at(QString::fromLatin1(path).section('/', -1).toLower().toLatin1().constData(), width));
		}
		bench.pick("demo/Measure");
		bench.type("Channel", "9");
		CHECK(bench.provider->executeCommand());
		bench.settle();
		bench.shot(at("measure-refused", width));
		bench.pick("demo/adc/Config");
		bench.cut();
		bench.shot(at("config-cut", width));
	}
	Bench bench{px700()};
	bench.window->setWidth(1100);
	auto* pane = bench.batchPane("demo/adc/Config");
	bench.shotOf(bench.batch, QStringLiteral("batch"));
	std::printf("  the Batch's pane is %g wide\n", pane->width());
}
} // namespace

int main(int argc, char** argv)
{
	qInstallMessageHandler(messages);
	// Nobody looks: a frame follows the one before at once, for calm().
	qputenv("QT_QPA_UPDATE_IDLE_TIME", "0");
	QGuiApplication application(argc, argv);
	// The client's size, and widths that are no whole pixels, as on a real screen.
	auto font = QGuiApplication::font();
	font.setPointSizeF(10);
	font.setHintingPreference(QFont::PreferNoHinting);
	QGuiApplication::setFont(font);
	QQuickStyle::setStyle(QStringLiteral("TelemetryDark"));
	QQuickStyle::setFallbackStyle(QStringLiteral("Basic"));
	return run("Details places", application.arguments().value(1), {
	    {"states", states},
	    {"writing", writing},
	    {"under-value", underValue},
	    {"facts", facts},
	    {"nothing-cut", nothingCut},
	    {"facts-stay", factsStay},
	    {"columns", columns},
	    {"narrow", narrow},
	    {"focus", focus},
	    {"flash", flash},
	    {"array", array},
	    {"batch-item", batchItem},
	    {"batch-marks", batchMarks},
	    {"batch-range", batchRange},
	    {"cells-refused", cellsRefused},
	    {"cells-left-by-batch", cellsLeftByBatch},
	    {"refused-sent", refusedSent},
	    {"refused-sent-batch", refusedSentBatch},
	    {"refused-draft", refusedDraft},
	    {"refused-busy", refusedBusy},
	    {"cells-line", cellsLine},
	    {"cells-line-batch", cellsLineBatch},
	    {"tab-row", tabRow},
	    {"busy-words", busyWords},
	    {"kept-facts", keptFacts},
	    {"look", look}});
}
