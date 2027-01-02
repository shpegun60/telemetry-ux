// How many digits after the point a device wants shown (decimals() in its firmware) is drawn by every panel, for the eye
// alone: the whole number is in the tooltip, in the editor and in what is copied. MIT.
#include <Telemetry/TelemetryField.hpp>
#include <Telemetry/TelemetrySession.hpp>
#include <Telemetry/UX/DynamicConfiguratorProvider.hpp>
#include <Telemetry/UX/DynamicModels.hpp>
#include <Telemetry/UX/TraceView.hpp>
#include <Telemetry/UX/WatchRows.hpp>
#include <Telemetry/UX/WatchTraces.hpp>
#include <integration/qt/DeviceListener.hpp>
#include <integration/tcp/DeviceServer.hpp>
#include <integration/telemetry/v3/IdentityFile.hpp>
#include <telemetry/Telemetry.hpp>
#include "PanelChecks.hpp"
#include <QtGui/QGuiApplication>
#include <QtQml/QQmlApplicationEngine>
#include <QtQuickControls2/QQuickStyle>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>

namespace ux = telemetry::ux;
namespace qt = telemetry::integration::qt;
namespace tcp = telemetry::integration::tcp;
using namespace checks;

namespace {
struct Gains {
	float gain = 1.23456F, offset = 0.98765F;
	std::uint8_t taps = 3;
};
struct Ask {
	float factor = 0;
};
struct Answer {
	float rms = 0, raw = 0;
};
} // namespace
template<>
struct telemetry::reflection::TypeReflection<Ask> {
	static constexpr auto limits = telemetry::memberLimits(telemetry::decimals("factor", 1));
};
template<>
struct telemetry::reflection::TypeReflection<Answer> {
	static constexpr auto limits = telemetry::memberLimits(telemetry::decimals("rms", 1), telemetry::unit("rms", "V"));
};
template<>
struct telemetry::reflection::TypeReflection<Gains> {
	static constexpr auto limits = telemetry::memberLimits(telemetry::decimals("gain", 2), telemetry::unit("gain", "V/V"));
};
namespace {
float voltage = 0, current = 0, plain = 1.23456F, near = 0, nearer = 0;
double energy = 0;
std::array<float, 3> phases{229.9876F, 230.1234F, 231};
Gains gains;
telemetry::WriteResult setCurrent(const float& value) noexcept
{
	// As its converter has it: a little less.
	current = value == 12.25F ? 12.2501F : value;
	return telemetry::WriteResult::Applied;
}
float getCurrent() noexcept { return current; }
Gains getGains() noexcept { return gains; }
telemetry::WriteResult setGains(const Gains& value) noexcept
{
	gains = value;
	return telemetry::WriteResult::Applied;
}
Answer measure(const Ask& request) noexcept { return {230.1234F * request.factor, 230.1234F}; }

constexpr telemetry::Model model{telemetry::group(
    "grid", telemetry::field("Voltage", std::cref(voltage)).unit("V").range(0, 250).decimals(1), telemetry::field<&getCurrent, &setCurrent>("Current").unit("A").decimals(1),
    telemetry::field("Energy", std::cref(energy)).unit("kWh").decimals(0), telemetry::field("Phases", std::cref(phases)).unit("V").decimals(2), telemetry::field("Plain", std::cref(plain)),
    telemetry::field<&getGains, &setGains>("Gains"), telemetry::service<&measure>("Measure")),
    // Limits that are no round number of those digits.
    telemetry::group("tight", telemetry::field("Near", std::cref(near)).range(-0.02F, 249.98F).decimals(1), telemetry::field("Nearer", std::cref(nearer)).range(0.51F, 4.99F).decimals(0))};

struct Device {
	resource::telemetry::v3::IdentityFile identity;
	tcp::DeviceServer<model, {.rxBytes = 4096, .txBytes = 32768, .files = 1, .pushFields = 32}> server{resource::file(telemetry::protocol::identity::path, identity)};
	qt::DeviceListener listener{server};
	Device() { CHECK(identity.set("DEC-0001", "Meter", "Test device", "1.0") && server.fault() == tcp::DeviceServerFault::None && listener.listen(0)); }
};

struct Bench {
	Device device;
	QQmlApplicationEngine engine;
	QQuickWindow* window = nullptr;
	ux::TelemetrySession* session = nullptr;
	ux::DynamicConfiguratorProvider* provider = nullptr;
	QQuickItem *watchlist = nullptr, *tree = nullptr, *details = nullptr, *batch = nullptr;

	Bench()
	{
		voltage = 230.1234F;
		current = 12.34567F;
		energy = 1234.5;
		gains = {};
		engine.loadFromModule("Decimals", "Decimals");
		CHECK(!engine.rootObjects().isEmpty());
		window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
		session = window->property("session").value<ux::TelemetrySession*>();
		CHECK(window && session && QTest::qWaitForWindowExposed(window));
		session->setReconnectInterval(0);
		provider = session->provider();
		watchlist = window->findChild<QQuickItem*>(QStringLiteral("watchlist"));
		tree = window->findChild<QQuickItem*>(QStringLiteral("tree"));
		details = window->findChild<QQuickItem*>(QStringLiteral("details"));
		batch = window->findChild<QQuickItem*>(QStringLiteral("batch"));
		CHECK(watchlist && tree && details && batch);
		if (auto* folded = visual(batch, "batchToggle"))
			folded->setProperty("checked", true);
		open();
	}
	void open()
	{
		session->setPort(int(device.listener.port()));
		CHECK(session->open() && await([&] { return session->connected() && provider->connected() && endpoint(provider->endpoints(), QStringLiteral("grid/Voltage")).isValid(); }));
		provider->setAllowMutations(true);
		calm(window);
	}
	void watch(const QStringList& paths)
	{
		CHECK(provider->addWatchPaths(paths).value(QStringLiteral("status")) == QStringLiteral("ok"));
		provider->refreshWatch();
		auto* list = provider->watchlist();
		CHECK(await([&] { return list->index(list->rowCount() - 1, 0).data(ux::WatchlistModel::StatusRole) == QStringLiteral("Ok"); }));
		calm(window);
	}
	QModelIndex row(const QString& path) const
	{
		auto* list = qobject_cast<ux::WatchlistModel*>(provider->watchlist());
		CHECK(list);
		return list->index(list->rowOfName(path), 0);
	}
	QString rounded(const char* path) const { return row(QLatin1String(path)).data(ux::WatchlistModel::RoundedTextRole).toString(); }
	QString whole(const char* path) const { return row(QLatin1String(path)).data(ux::WatchlistModel::ShownTextRole).toString(); }
	// What stands in the row of a path, and what its tooltip has.
	QQuickItem* delegate(const char* path) const
	{
		QQuickItem* found = nullptr;
		const std::function<void(QQuickItem*)> look = [&](QQuickItem* item) {
			if (item->property("shownText").isValid() && item->property("name").toString() == QLatin1String(path) && item->property("drawnText").isValid())
				found = item;
			for (auto* child : item->childItems())
				look(child);
		};
		look(watchlist);
		CHECK(found);
		return found;
	}
	QString drawn(const char* path) const { return visual(delegate(path), "watchValueText")->property("text").toString(); }
	QString tip(const char* path) const
	{
		auto* box = visual(delegate(path), "watchValueBox");
		CHECK(box);
		auto* tip = box->findChild<QObject*>(QStringLiteral("watchValueToolTip"));
		CHECK(tip);
		return tip->property("text").toString();
	}
	// Read again, as Refresh does.
	void read()
	{
		provider->refreshWatch();
		CHECK(await([&] { return !provider->watchPending(); }));
		calm(window);
	}
};
// Picked as a click in the Device tree picks it, and read.
void pick(Bench& bench, const char* path)
{
	CHECK(bench.provider->selectEndpoint(endpoint(bench.provider->endpoints(), QLatin1String(path))));
	CHECK(await([&] { return !bench.provider->busy(); }));
	calm(bench.window);
	CHECK(await([&] { return !bench.provider->busy(); }));
}
// A row of Details, or of an answer, by its path: what the model says, and the cell that is drawn.
QModelIndex valueAt(QAbstractItemModel* values, const char* path)
{
	QModelIndex index;
	QMetaObject::invokeMethod(values, "indexOfPath", Q_RETURN_ARG(QModelIndex, index), Q_ARG(QString, QLatin1String(path)));
	return index;
}
QQuickItem* cellOf(QQuickItem* panel, const char* kind, const char* name)
{
	QQuickItem* found = nullptr;
	const std::function<void(QQuickItem*)> look = [&](QQuickItem* item) {
		if (!item->isVisible())
			return;
		if (item->objectName() == QLatin1String(kind) && item->property("name").toString() == QLatin1String(name))
			found = item;
		for (auto* child : item->childItems())
			look(child);
	};
	look(panel);
	return found;
}
QString textIn(QQuickItem* item, const char* name)
{
	auto* text = visual(item, name);
	return text ? text->property("text").toString() : QStringLiteral("(none)");
}
QString tipIn(QQuickItem* item, const char* name)
{
	auto* tip = item ? item->findChild<QObject*>(QLatin1String(name)) : nullptr;
	return tip ? (tip->property("words").isValid() ? tip->property("words") : tip->property("text")).toString() : QStringLiteral("(none)");
}
void shot(Bench& bench, const char* name)
{
	if (const auto shots = qEnvironmentVariable("TELEMETRY_SHOTS"); !shots.isEmpty())
		CHECK(bench.window->grabWindow().save(QStringLiteral("%1/%2-%3.png").arg(shots, QLatin1String(name)).arg(qRound(bench.window->devicePixelRatio() * 100))));
}

// The one rule, over the wire, as a program's own label has it; the value stays whole.
void rule()
{
	Bench bench;
	auto* field = bench.window->findChild<ux::TelemetryField*>(QStringLiteral("field"));
	CHECK(field);
	const auto said = [&](float value) {
		voltage = value;
		CHECK(await([&] {
			// What is no number of QML's is its text alone.
			return field->available() && (std::isfinite(value) ? field->value().toDouble() == double(value) : field->value().isNull());
		}));
		return field->text();
	};
	const struct {
		float value;
		const char* text;
	} all[]{{230.1234F, "230.1"}, {230.15F, "230.2"}, {12, "12.0"}, {99.95F, "100.0"}, {9.96F, "10.0"}, {0.04F, "0.0"}, {1e-7F, "0.0"}, {0.05F, "0.1"},
	        // Outside of 0 to 250: what would read as inside is whole, the rest is not.
	        {250.04F, "250.04"}, {250.06F, "250.1"}, {251.26F, "251.3"}, {-0.04F, "-0.04"}, {-0.06F, "-0.1"}, {-3.25F, "-3.3"},
	        {std::numeric_limits<float>::quiet_NaN(), "NaN"}, {1.5e12F, "1.5e+12"}, {std::numeric_limits<float>::infinity(), "inf"}, {249.96F, "250.0"}};
	for (const auto& [value, text] : all) {
		const auto now = said(value);
		if (now != QLatin1String(text))
			std::printf("  %g is \"%s\", not \"%s\"\n", double(value), qPrintable(now), text);
		CHECK(now == QLatin1String(text));
	}
	// None after the point, of a double; and of one that the device says nothing of.
	field->setPath(QStringLiteral("grid/Energy"));
	for (const auto& [value, text] : std::initializer_list<std::pair<double, const char*>>{{1234.5, "1235"}, {0.4, "0"}, {-0.4, "0"}, {-0.5, "-1"}, {9.5, "10"}, {1e-300, "0"}, {1e300, "1e+300"}}) {
		energy = value;
		CHECK(await([&] { return field->available() && field->value().toDouble() == value; }));
		if (field->text() != QLatin1String(text))
			std::printf("  %g is \"%s\", not \"%s\"\n", value, qPrintable(field->text()), text);
		CHECK(field->text() == QLatin1String(text));
	}
	// Within a limit it does not read as outside of it either, for no mark says so.
	for (const auto& [path, reading, value, text] : std::initializer_list<std::tuple<const char*, float*, float, const char*>>{
	         {"tight/Near", &near, 249.97F, "249.97"}, {"tight/Near", &near, 249.94F, "249.9"}, {"tight/Near", &near, 249.99F, "250.0"}, {"tight/Near", &near, -0.01F, "0.0"},
	         {"tight/Near", &near, -0.03F, "-0.03"}, {"tight/Near", &near, -0.06F, "-0.1"}, {"tight/Nearer", &nearer, 4.96F, "4.96"}, {"tight/Nearer", &nearer, 4.4F, "4"},
	         {"tight/Nearer", &nearer, 5.2F, "5"}, {"tight/Nearer", &nearer, 0.52F, "1"}, {"tight/Nearer", &nearer, 0.5F, "0.5"}}) {
		*reading = value;
		field->setPath(QLatin1String(path));
		CHECK(await([&] { return field->available() && field->value().toDouble() == double(value); }));
		if (field->text() != QLatin1String(text))
			std::printf("  %s, %g, is \"%s\", not \"%s\"\n", path, double(value), qPrintable(field->text()), text);
		CHECK(field->text() == QLatin1String(text));
	}
	field->setPath(QStringLiteral("grid/Plain"));
	CHECK(await([&] { return field->available(); }) && field->text() == QStringLiteral("1.23456"));
	field->setPath(QStringLiteral("grid/Phases[1]"));
	CHECK(await([&] { return field->available(); }) && field->text() == QStringLiteral("230.12"));
	field->setPath(QStringLiteral("grid/Gains.gain"));
	CHECK(await([&] { return field->available(); }) && field->text() == QStringLiteral("1.23"));
}

// A row: drawn with so many digits, and whole in its tooltip, its editor and in what is copied.
void rows()
{
	Bench bench;
	bench.watch({QStringLiteral("grid/Voltage"), QStringLiteral("grid/Current"), QStringLiteral("grid/Energy"), QStringLiteral("grid/Plain"), QStringLiteral("grid/Gains"), QStringLiteral("grid/Phases")});
	CHECK(bench.drawn("grid/Voltage") == QStringLiteral("230.1") && bench.whole("grid/Voltage") == QStringLiteral("230.1234"));
	CHECK(bench.tip("grid/Voltage").split(QLatin1Char('\n')).contains(QStringLiteral("230.1234")));
	CHECK(bench.row(QStringLiteral("grid/Voltage")).data(ux::WatchlistModel::EditorTextRole) == QStringLiteral("230.1234"));
	CHECK(bench.drawn("grid/Energy") == QStringLiteral("1235") && bench.drawn("grid/Gains.gain") == QStringLiteral("1.23") && bench.drawn("grid/Phases[0]") == QStringLiteral("229.99") &&
	      bench.drawn("grid/Phases[2]") == QStringLiteral("231.00"));
	// The device says nothing of these.
	CHECK(bench.drawn("grid/Plain") == QStringLiteral("1.23456") && bench.rounded("grid/Plain").isEmpty() && !bench.tip("grid/Plain").contains(QStringLiteral("1.23456")));
	CHECK(bench.drawn("grid/Gains.offset") == QStringLiteral("0.98765") && bench.drawn("grid/Gains.taps") == QStringLiteral("3"));
	shot(bench, "decimals-rows");
	// Copied whole: a value, a line, a table.
	auto* shown = bench.delegate("grid/Voltage");
	QVariant done;
	CHECK(QMetaObject::invokeMethod(bench.watchlist, "copyRows", Q_RETURN_ARG(QVariant, done), Q_ARG(QVariant, shown->property("index")), Q_ARG(QVariant, QStringLiteral("value"))));
	QString copied;
	QMetaObject::invokeMethod(bench.watchlist, "tableText", Q_RETURN_ARG(QVariant, done), Q_ARG(QVariant, QVariantList{bench.row(QStringLiteral("grid/Voltage")).row()}));
	copied = done.toString();
	CHECK(copied.contains(QStringLiteral("230.1234")));
	// Outside its range it is whole where the rounding would hide it.
	voltage = 250.04F;
	bench.read();
	CHECK(bench.drawn("grid/Voltage") == QStringLiteral("250.04") && bench.delegate("grid/Voltage")->property("rangeBeyond").toInt() == 1);
	voltage = 251.26F;
	bench.read();
	CHECK(bench.drawn("grid/Voltage") == QStringLiteral("251.3") && bench.tip("grid/Voltage").contains(QStringLiteral("251.26")));
	// And past a limit of the person's own.
	voltage = 230.04F;
	const auto list = QVariantList{bench.row(QStringLiteral("grid/Voltage")).row()};
	CHECK(bench.provider->setWatchLimits(list, {}, 230.0).value(QStringLiteral("status")) == QStringLiteral("ok"));
	bench.read();
	CHECK(bench.delegate("grid/Voltage")->property("beyond").toInt() == 1 && bench.drawn("grid/Voltage") == QStringLiteral("230.04"));
	voltage = 230.06F;
	bench.read();
	CHECK(bench.delegate("grid/Voltage")->property("beyond").toInt() == 1 && bench.drawn("grid/Voltage") == QStringLiteral("230.1"));
}

// Min and Max stand beside the value as it is drawn, Mean with one digit more; each with the rest in its tooltip.
void besideThem()
{
	Bench bench;
	bench.watch({QStringLiteral("grid/Voltage"), QStringLiteral("grid/Plain")});
	auto* rows = qobject_cast<ux::WatchRows*>(bench.watchlist->property("rows").value<QObject*>());
	CHECK(rows);
	rows->setColumns({QStringLiteral("minimum"), QStringLiteral("maximum"), QStringLiteral("mean")});
	for (const float value : {229.1234F, 230.9876F}) {
		voltage = value;
		bench.read();
	}
	const auto cell = [&](const char* path, const char* name) { return visual(bench.delegate(path), name); };
	const auto said = [&](const char* path, const char* name, const char* text) {
		const bool there = await([&] { auto* item = cell(path, name); return item && item->property("text") == QLatin1String(text); });
		if (!there)
			std::printf("  %s %s is \"%s\", not \"%s\"\n", path, name, cell(path, name) ? qPrintable(cell(path, name)->property("text").toString()) : "(none)", text);
		return there;
	};
	CHECK(said("grid/Voltage", "watchRow_minimum", "229.1") && said("grid/Voltage", "watchRow_maximum", "231.0") && said("grid/Voltage", "watchRow_mean", "230.08"));
	CHECK(tipIn(cell("grid/Voltage", "watchRow_minimum"), "watchStatToolTip") == QStringLiteral("229.1234") && tipIn(cell("grid/Voltage", "watchRow_maximum"), "watchStatToolTip") == QStringLiteral("230.9876") &&
	      tipIn(cell("grid/Voltage", "watchRow_mean"), "watchStatToolTip") == QStringLiteral("230.078"));
	// Each ends where its title does.
	for (const char* name : {"minimum", "maximum", "mean"}) {
		auto *title = visual(bench.watchlist, qPrintable(QStringLiteral("watchColumn_") + QLatin1String(name))), *number = cell("grid/Voltage", qPrintable(QStringLiteral("watchRow_") + QLatin1String(name)));
		CHECK(title && number && qAbs(title->mapToScene(QPointF(title->width(), 0)).x() - number->mapToScene(QPointF(number->width(), 0)).x()) < 1);
	}
	// As before: where the device says nothing, and where a person chose how the numbers are shown.
	CHECK(said("grid/Plain", "watchRow_minimum", "1.23456") && said("grid/Plain", "watchRow_mean", "1.23456") && tipIn(cell("grid/Plain", "watchRow_mean"), "watchStatToolTip").isEmpty());
	shot(bench, "decimals-min-max");
	CHECK(bench.provider->setWatchRowFormat({bench.row(QStringLiteral("grid/Voltage")).row()}, QStringLiteral("original")));
	CHECK(said("grid/Voltage", "watchRow_minimum", "229.123") && said("grid/Voltage", "watchRow_mean", "230.078"));
}

// A format that a person chose for the row comes first, the one of the whole list too; and the last value of a device
// that has gone is as it was.
void chosen()
{
	Bench bench;
	bench.watch({QStringLiteral("grid/Voltage"), QStringLiteral("grid/Current")});
	const auto at = [&](const char* path) { return QVariantList{bench.row(QLatin1String(path)).row()}; };
	CHECK(bench.provider->setWatchRowFormat(at("grid/Voltage"), QStringLiteral("original")));
	calm(bench.window);
	std::printf("  %s %s\n", qPrintable(bench.drawn("grid/Voltage")), qPrintable(bench.drawn("grid/Current")));
	CHECK(bench.drawn("grid/Voltage") == QStringLiteral("230.1234") && bench.drawn("grid/Current") == QStringLiteral("12.3"));
	CHECK(bench.provider->setWatchRowFormat(at("grid/Voltage"), QStringLiteral("hex")));
	calm(bench.window);
	CHECK(bench.drawn("grid/Voltage").startsWith(QStringLiteral("0x")));
	CHECK(bench.provider->setWatchRowFormat(at("grid/Voltage"), QString{}));
	calm(bench.window);
	CHECK(bench.drawn("grid/Voltage") == QStringLiteral("230.1"));
	bench.device.listener.disconnectClient();
	CHECK(await([&] { return !bench.session->connected() && !bench.provider->connected(); }));
	calm(bench.window);
	CHECK(bench.drawn("grid/Voltage") == QStringLiteral("230.1") && bench.whole("grid/Voltage") == QStringLiteral("230.1234") && bench.tip("grid/Voltage").contains(QStringLiteral("230.1234")));
	bench.open();
	bench.read();
	CHECK(bench.drawn("grid/Voltage") == QStringLiteral("230.1"));
	// Written, and read back otherwise: both as they are.
	const int row = bench.row(QStringLiteral("grid/Current")).row();
	CHECK(bench.provider->writeWatch(row, QStringLiteral("12.25")));
	CHECK(await([&] { return bench.row(QStringLiteral("grid/Current")).data(ux::WatchlistModel::WriteOutcomeRole).toInt() == int(ux::Outcome::Differs); }));
	calm(bench.window);
	CHECK(bench.drawn("grid/Current") == QStringLiteral("12.2501") && bench.tip("grid/Current").contains(QStringLiteral("You wrote 12.25; the device reads back 12.2501.")));
}

// Details: a value, a struct's members, an array's cells and what is folded; the editor opens with the whole number, and
// what somebody typed stands as it was typed.
void details()
{
	Bench bench;
	pick(bench, "grid/Voltage");
	auto* cell = cellOf(bench.details, "valueCell", "Voltage");
	CHECK(cell && textIn(cell, "valueText") == QStringLiteral("230.1") && tipIn(cell, "valueToolTip").split(QLatin1Char('\n')).first() == QStringLiteral("230.1234 V"));
	// Outside of its range the whole is there where the rounding would hide it.
	voltage = 250.04F;
	pick(bench, "grid/Plain");
	pick(bench, "grid/Voltage");
	cell = cellOf(bench.details, "valueCell", "Voltage");
	CHECK(cell && textIn(cell, "valueText") == QStringLiteral("250.04") && cell->property("outOfRange").toBool());

	pick(bench, "grid/Gains");
	auto* values = bench.provider->values();
	CHECK(valueAt(values, "gain").data(ux::ValueModel::RoundedRole) == QStringLiteral("1.23") && valueAt(values, "gain").data(ux::ValueModel::ValueRole) == QStringLiteral("1.23456") &&
	      valueAt(values, "offset").data(ux::ValueModel::RoundedRole).toString().isEmpty());
	CHECK(valueAt(values, "").data(ux::ValueModel::SummaryRoundedRole).toStringList() == QStringList({QStringLiteral("gain 1.23 V/V"), QStringLiteral("offset 0.98765"), QStringLiteral("taps 3")}) &&
	      valueAt(values, "").data(ux::ValueModel::SummaryPartsRole).toStringList().first() == QStringLiteral("gain 1.23456 V/V"));
	cell = cellOf(bench.details, "valueCell", "gain");
	CHECK(cell && textIn(cell, "valueText") == QStringLiteral("1.23"));
	shot(bench, "decimals-details");
	// The editor has all of it: Enter without a change is no change.
	CHECK(QMetaObject::invokeMethod(cell, "begin"));
	calm(bench.window);
	CHECK(cell->property("open").toBool());
	auto* input = visual(cell, "scalarEditor");
	CHECK(input && input->property("text") == QStringLiteral("1.23456"));
	QTest::keyClick(bench.window, Qt::Key_Return);
	calm(bench.window);
	CHECK(!cell->property("open").toBool() && valueAt(values, "gain").data(ux::ValueModel::EditorTextRole) == QStringLiteral("1.23456") && !valueAt(values, "gain").data(ux::ValueModel::UnsentRole).toBool());
	// Typed and not sent: as it was typed, and its struct on one line with it.
	CHECK(bench.provider->setScalarText(valueAt(values, "gain"), QStringLiteral("2.56789")));
	calm(bench.window);
	cell = cellOf(bench.details, "valueCell", "gain");
	CHECK(cell && textIn(cell, "valueText") == QStringLiteral("2.56789") && valueAt(values, "").data(ux::ValueModel::SummaryRoundedRole).toStringList().isEmpty());
	CHECK(bench.provider->apply());
	CHECK(await([&] { return !bench.provider->busy() && gains.gain == 2.56789F; }));
	calm(bench.window);
	cell = cellOf(bench.details, "valueCell", "gain");
	CHECK(cell && textIn(cell, "valueText") == QStringLiteral("2.57"));

	// An array, its elements side by side.
	pick(bench, "grid/Phases");
	QStringList drawn, tips;
	const std::function<void(QQuickItem*)> look = [&](QQuickItem* item) {
		if (item->isVisible() && item->objectName() == QStringLiteral("gridCellValue"))
			drawn << item->property("text").toString();
		for (auto* child : item->childItems())
			look(child);
	};
	look(bench.details);
	CHECK(drawn == QStringList({QStringLiteral("229.99"), QStringLiteral("230.12"), QStringLiteral("231.00")}));
	CHECK(valueAt(bench.provider->values(), "").data(ux::ValueModel::SummaryRoundedRole).toStringList() == drawn);
	shot(bench, "decimals-array");
}

// A Service: its request as it was typed, its answer rounded.
void answers()
{
	Bench bench;
	pick(bench, "grid/Measure");
	auto* request = bench.provider->values();
	CHECK(bench.provider->setScalarText(valueAt(request, "factor"), QStringLiteral("0.9876")));
	calm(bench.window);
	auto* cell = cellOf(bench.details, "valueCell", "factor");
	CHECK(cell && textIn(cell, "valueText") == QStringLiteral("0.9876"));
	CHECK(bench.provider->callService() && await([&] { return !bench.provider->busy(); }));
	calm(bench.window);
	cell = cellOf(bench.details, "valueCell", "factor");
	CHECK(cell && textIn(cell, "valueText") == QStringLiteral("0.9876"));
	cell = cellOf(bench.details, "responseCell", "rms");
	std::printf("  %s, %s\n", qPrintable(textIn(cell, "valueText")), qPrintable(tipIn(cell, "valueToolTip")));
	CHECK(cell && textIn(cell, "valueText") == QStringLiteral("227.3") && tipIn(cell, "valueToolTip").startsWith(QStringLiteral("227.2")) && tipIn(cell, "valueToolTip").endsWith(QStringLiteral(" V")));
	cell = cellOf(bench.details, "responseCell", "raw");
	CHECK(cell && textIn(cell, "valueText") == QStringLiteral("230.1234"));
}

// The Batch: what its reads brought, in the rows and beside them; what it writes as it was typed.
void inTheBatch()
{
	Bench bench;
	CHECK(await([&] { return bench.provider->batchSupported(); }));
	CHECK(bench.provider->addBatchPaths({QStringLiteral("grid/Voltage"), QStringLiteral("grid/Gains"), QStringLiteral("grid/Current = 2.56789")}).value(QStringLiteral("refused")).toList().isEmpty());
	CHECK(bench.provider->batchCount() == 3);
	CHECK(bench.provider->selectBatch(2));
	calm(bench.window);
	const auto item = [&] { return bench.provider->batchItem()->property("values").value<QAbstractItemModel*>(); };
	CHECK(valueAt(item(), "").data(ux::ValueModel::ValueRole) == QStringLiteral("2.56789") && valueAt(item(), "").data(ux::ValueModel::RoundedRole).toString().isEmpty());
	CHECK(bench.provider->executeBatch() && await([&] { return !bench.provider->batchPending(); }));
	calm(bench.window);
	CHECK(valueAt(item(), "").data(ux::ValueModel::RoundedRole).toString().isEmpty());
	QStringList drawn;
	const std::function<void(QQuickItem*)> look = [&](QQuickItem* each) {
		if (each->isVisible() && each->objectName() == QStringLiteral("batchRowOutcome"))
			drawn << each->property("text").toString();
		for (auto* child : each->childItems())
			look(child);
	};
	look(bench.batch);
	std::printf("  %s\n", qPrintable(drawn.join(QStringLiteral(" | "))));
	CHECK(drawn.value(0) == QStringLiteral("230.1") && drawn.value(1) == QStringLiteral("{gain 1.23, offset 0.98765, taps 3}"));
	CHECK(bench.provider->selectBatch(0));
	calm(bench.window);
	CHECK(valueAt(item(), "").data(ux::ValueModel::RoundedRole) == QStringLiteral("230.1") && valueAt(item(), "").data(ux::ValueModel::ValueRole) == QStringLiteral("230.1234"));
	shot(bench, "decimals-batch");
}

// The Plot: its chips and Measure, with the whole number in their tooltips; and a difference that is smaller than what is
// drawn is there all the same.
void onThePlot()
{
	Bench bench;
	auto* plot = bench.window->findChild<QQuickItem*>(QStringLiteral("plot"));
	auto* traces = qobject_cast<ux::WatchTraces*>(bench.provider->watchTraces());
	CHECK(plot && traces);
	bench.watch({QStringLiteral("grid/Voltage"), QStringLiteral("grid/Plain")});
	traces->plot(QStringLiteral("grid/Voltage"));
	traces->plot(QStringLiteral("grid/Plain"));
	CHECK(traces->decimals(QStringLiteral("grid/Voltage")) == 1 && traces->decimals(QStringLiteral("grid/Plain")) == -1);
	const auto newest = [&](float value) {
		voltage = value;
		bench.read();
		CHECK(await([&] { return traces->latest(QStringLiteral("grid/Voltage")).toFloat() == value; }));
		calm(bench.window);
	};
	newest(229.1234F);
	newest(230.1234F);
	const auto chip = [&](const char* path) {
		auto* found = static_cast<QQuickItem*>(nullptr);
		const std::function<void(QQuickItem*)> look = [&](QQuickItem* item) {
			if (item->isVisible() && item->objectName() == QStringLiteral("plotChip") && item->property("path").toString() == QLatin1String(path))
				found = item;
			for (auto* child : item->childItems())
				look(child);
		};
		look(plot);
		CHECK(found);
		return found;
	};
	// A chip follows a few times a second, and not with each reading.
	const auto soon = [&](const char* path, const char* part, const QString& text) {
		const bool there = await([&] { return textIn(chip(path), part) == text; });
		if (!there)
			std::printf("  \"%s\", not \"%s\"\n", qPrintable(textIn(chip(path), part)), qPrintable(text));
		return there;
	};
	CHECK(soon("grid/Voltage", "plotChipValue", QStringLiteral("230.1")));
	CHECK(tipIn(chip("grid/Voltage"), "plotChipValueTip") == QStringLiteral("230.1234 V") && textIn(chip("grid/Plain"), "plotChipValue") == QStringLiteral("1.23456"));
	shot(bench, "decimals-plot");
	// From a pinned reading: 0.04 apart is not nothing, nor is 0.004.
	auto* view = plot->findChild<ux::TraceView*>();
	CHECK(view);
	// Just after the newest: its time is whole milliseconds, and the reading before it is as near.
	view->putCursorAt(traces->lastReadUtcMs(QStringLiteral("grid/Voltage")) + 5);
	view->pinReference();
	calm(bench.window);
	CHECK(view->referenceValue(QStringLiteral("grid/Voltage")).toFloat() == 230.1234F);
	const auto delta = [&](float value, const char* text) {
		newest(value);
		view->hideCursor();
		calm(bench.window);
		CHECK(soon("grid/Voltage", "plotChipDelta", QString::fromUtf8(text)));
	};
	delta(230.1634F, "Δ +0.04 V");
	delta(230.6234F, "Δ +0.50 V");
	// Outside of its range, as in the rows.
	newest(250.04F);
	CHECK(soon("grid/Voltage", "plotChipValue", QStringLiteral("250.04")) && tipIn(chip("grid/Voltage"), "plotChipValueTip").startsWith(QStringLiteral("Above the device's range")));
	// Measure: what was read is rounded, a mean and a difference have one digit more.
	plot->setProperty("measuring", true);
	calm(bench.window);
	auto* row = static_cast<QQuickItem*>(nullptr);
	const std::function<void(QQuickItem*)> find = [&](QQuickItem* item) {
		if (item->isVisible() && item->objectName() == QStringLiteral("plotMeasureRow") && item->property("path").toString() == QStringLiteral("grid/Voltage"))
			row = item;
		for (auto* child : item->childItems())
			find(child);
	};
	find(plot);
	CHECK(row);
	CHECK(await([&] { return row->property("cells").value<QJSValue>().toVariant().toMap().value(QStringLiteral("max")) == QStringLiteral("250.04"); }));
	const auto cells = row->property("cells").value<QJSValue>().toVariant().toMap();
	std::printf("  now %s, min %s, max %s, mean %s, pk-pk %s; %s\n", qPrintable(cells.value(QStringLiteral("now")).toString()), qPrintable(cells.value(QStringLiteral("min")).toString()),
	            qPrintable(cells.value(QStringLiteral("max")).toString()), qPrintable(cells.value(QStringLiteral("mean")).toString()), qPrintable(cells.value(QStringLiteral("pkpk")).toString()),
	            qPrintable(row->property("whole").toString()));
	CHECK(cells.value(QStringLiteral("min")) == QStringLiteral("229.1") && cells.value(QStringLiteral("max")) == QStringLiteral("250.04") && cells.value(QStringLiteral("pkpk")) == QStringLiteral("20.92"));
	CHECK(row->property("whole").toString() == QStringLiteral("Min 229.1234"));
	shot(bench, "decimals-measure");
}

// A struct on one line: in the Watchlist's tree and in the Device tree, whose rows are so too.
void onOneLine()
{
	Bench bench;
	bench.watch({QStringLiteral("grid/Gains"), QStringLiteral("grid/Phases")});
	auto* rows = bench.provider->watchlist() ? qobject_cast<ux::WatchRows*>(bench.watchlist->property("rows").value<QObject*>()) : nullptr;
	CHECK(rows);
	rows->setTree(true);
	rows->setFolded({QStringLiteral("grid/Gains")});
	calm(bench.window);
	auto* folded = bench.delegate("grid/Gains");
	auto* line = visual(folded, "watchRowSummary");
	CHECK(line);
	std::printf("  %s\n  %s\n", qPrintable(line->property("text").toString()), qPrintable(folded->property("text").toString()));
	CHECK(line->property("text") == QStringLiteral("{gain 1.23 V/V, offset 0.98765, taps 3}") && folded->property("text") == QStringLiteral("{gain 1.23456 V/V, offset 0.98765, taps 3}"));

	auto* model = bench.provider->endpoints();
	const auto at = [&](const char* path) { return endpoint(model, QLatin1String(path)); };
	const auto drawn = [&](const char* path) { return at(path).data(ux::EndpointModel::PreviewRoundedRole).toString(); };
	const auto whole = [&](const char* path) { return at(path).data(ux::EndpointModel::PreviewValueRole).toString(); };
	CHECK(await([&] { return !whole("grid/Voltage").isEmpty() && !whole("grid/Gains").isEmpty() && !whole("grid/Phases").isEmpty(); }));
	CHECK(whole("grid/Voltage") == QStringLiteral("230.1234") && drawn("grid/Voltage") == QStringLiteral("230.1") && drawn("grid/Plain").isEmpty());
	CHECK(drawn("grid/Gains") == QStringLiteral("{gain 1.23 V/V, offset 0.98765, taps 3}") && drawn("grid/Phases") == QStringLiteral("[229.99, 230.12, 231.00] V") &&
	      whole("grid/Phases") == QStringLiteral("[229.9876, 230.1234, 231] V"));
	calm(bench.window);
	// In the tree itself, and whole in its tooltip.
	QQuickItem* row = nullptr;
	const std::function<void(QQuickItem*)> look = [&](QQuickItem* item) {
		if (item->property("previewRounded").toString() == QStringLiteral("230.1") && item->property("pathText").toString().endsWith(QStringLiteral("Voltage")))
			row = item;
		for (auto* child : item->childItems())
			look(child);
	};
	look(bench.tree);
	CHECK(row && visual(row, "endpointRowValue")->property("text") == QStringLiteral("230.1") && row->property("fullDescription").toString().contains(QStringLiteral("230.1234 V")));
	shot(bench, "decimals-tree");
}
} // namespace

int main(int argc, char** argv)
{
	qInstallMessageHandler(messages);
	QGuiApplication application(argc, argv);
	QQuickStyle::setStyle(QStringLiteral("TelemetryDark"));
	QQuickStyle::setFallbackStyle(QStringLiteral("Basic"));
	return run("Decimals", application.arguments().value(1), {{"rule", rule}, {"rows", rows}, {"beside-them", besideThem}, {"chosen", chosen}, {"on-one-line", onOneLine},
	                                                                         {"details", details}, {"answers", answers}, {"in-the-batch", inTheBatch}, {"on-the-plot", onThePlot}});
}
