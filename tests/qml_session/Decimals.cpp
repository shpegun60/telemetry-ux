// How many digits after the point a device wants shown (decimals() in its firmware) is drawn by every panel, for the eye
// alone: the whole number is in the tooltip, in the editor and in what is copied. MIT.
#include <Telemetry/TelemetryField.hpp>
#include <Telemetry/TelemetrySession.hpp>
#include <Telemetry/UX/DynamicConfiguratorProvider.hpp>
#include <Telemetry/UX/DynamicModels.hpp>
#include <Telemetry/UX/WatchRows.hpp>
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
} // namespace
template<>
struct telemetry::reflection::TypeReflection<Gains> {
	static constexpr auto limits = telemetry::memberLimits(telemetry::decimals("gain", 2), telemetry::unit("gain", "V/V"));
};
namespace {
float voltage = 0, current = 0, plain = 1.23456F;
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

constexpr telemetry::Model model{telemetry::group(
    "grid", telemetry::field("Voltage", std::cref(voltage)).unit("V").range(0, 250).decimals(1), telemetry::field<&getCurrent, &setCurrent>("Current").unit("A").decimals(1),
    telemetry::field("Energy", std::cref(energy)).unit("kWh").decimals(0), telemetry::field("Phases", std::cref(phases)).unit("V").decimals(2), telemetry::field("Plain", std::cref(plain)),
    telemetry::field("Gains", std::cref(gains)))};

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
	QQuickItem *watchlist = nullptr, *tree = nullptr;

	Bench()
	{
		voltage = 230.1234F;
		current = 12.34567F;
		energy = 1234.5;
		engine.loadFromModule("Decimals", "Decimals");
		CHECK(!engine.rootObjects().isEmpty());
		window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
		session = window->property("session").value<ux::TelemetrySession*>();
		CHECK(window && session && QTest::qWaitForWindowExposed(window));
		session->setReconnectInterval(0);
		provider = session->provider();
		watchlist = window->findChild<QQuickItem*>(QStringLiteral("watchlist"));
		tree = window->findChild<QQuickItem*>(QStringLiteral("tree"));
		CHECK(watchlist && tree);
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
	return run("Decimals", application.arguments().value(1), {{"rule", rule}, {"rows", rows}, {"chosen", chosen}, {"on-one-line", onOneLine}});
}
