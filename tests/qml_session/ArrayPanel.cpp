// The arrays' pictures (TelemetryArrayPanel) over a real session: which arrays a
// device has, a spectrum's peak at its frequency once the step is typed, what is
// refused in words, nothing asked of the device while nobody can see it and one
// request at a time, and "Show as a picture" from the other panels. Every
// scenario runs by itself (PanelChecks.hpp). TELEMETRY_SHOTS=<folder> keeps
// pictures. MIT.
#include <Telemetry/TelemetryArrayStep.hpp>
#include <Telemetry/TelemetryArrayView.hpp>
#include <Telemetry/TelemetrySession.hpp>
#include <Telemetry/UX/DynamicConfiguratorProvider.hpp>
#include <Telemetry/UX/DynamicModels.hpp>
#include <Telemetry/UX/EndpointDetails.hpp>
#include <integration/qt/DeviceListener.hpp>
#include <integration/tcp/DeviceServer.hpp>
#include <telemetry/Telemetry.hpp>
#include "PanelChecks.hpp"
#include <QtCore/QDir>
#include <QtCore/QSettings>
#include <QtCore/QTemporaryDir>
#include <QtGui/QClipboard>
#include <QtGui/QGuiApplication>
#include <QtNetwork/QTcpServer>
#include <QtNetwork/QTcpSocket>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlExpression>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtQuickControls2/QQuickStyle>
#include <QtTest/QTest>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>

namespace ux = telemetry::ux;
namespace qt = telemetry::integration::qt;
namespace tcp = telemetry::integration::tcp;
using namespace checks;

// ---- The device: a wave and its spectrum, and an array of every kind ----
enum class Phase : std::uint8_t { Off, Rising, Falling };
struct Channel {
	float rms = 230;
	std::array<std::int16_t, 24> wave{};
};
struct Frame {
	std::uint32_t number = 0;
	std::array<std::int16_t, 64> samples{};
	std::array<Channel, 3> channels{};
};
struct Taps {
	std::array<float, 8> weights{};
};

namespace {
constexpr double pi = 3.14159265358979323846;
// 256 samples 0.1 ms apart are a spectrum of lines 39.0625 Hz apart: the wave
// makes 20 turns in them, so its line is the twentieth, at 781.25 Hz.
constexpr std::size_t length = 256, turns = 20;
unsigned waves = 0, spectra = 0, frames = 0;

std::array<float, length> readWave() noexcept
{
	std::array<float, length> out;
	for (std::size_t at = 0; at < length; ++at)
		out[at] = float(65 * std::sin(2 * pi * turns * double(at) / length));
	++waves;
	return out;
}

// Its amplitudes, by the definition.
std::array<float, length / 2> readSpectrum() noexcept
{
	static const auto lines = [] {
		const auto wave = readWave();
		--waves;
		std::array<float, length / 2> out;
		for (std::size_t line = 0; line < out.size(); ++line) {
			double real = 0, imaginary = 0;
			for (std::size_t at = 0; at < length; ++at) {
				real += wave[at] * std::cos(2 * pi * double(line * at) / length);
				imaginary -= wave[at] * std::sin(2 * pi * double(line * at) / length);
			}
			out[line] = float(2 * std::hypot(real, imaginary) / length);
		}
		return out;
	}();
	++spectra;
	return lines;
}

Frame readFrame() noexcept
{
	Frame out;
	out.number = ++frames;
	for (std::size_t at = 0; at < out.samples.size(); ++at)
		out.samples[at] = std::int16_t(int(at) * 100 - 3000);
	for (std::size_t channel = 0; channel < out.channels.size(); ++channel)
		out.channels[channel].wave.fill(std::int16_t(channel + 1));
	return out;
}

std::array<bool, 16> readFlags() noexcept
{
	std::array<bool, 16> out{};
	for (std::size_t at = 0; at < out.size(); at += 3)
		out[at] = true;
	return out;
}
std::array<Phase, 6> readPhases() noexcept { return {Phase::Off, Phase::Rising, Phase::Falling, Phase::Off, Phase::Rising, Phase::Falling}; }
std::array<std::array<float, 5>, 2> readMatrix() noexcept { return {{{1, 2, 3, 4, 5}, {-1, -2, -3, -4, -5}}}; }
std::array<std::uint64_t, 3> readSerials() noexcept { return {9007199254740993ULL, 1, 18446744073709551615ULL}; }
// More than this device can put into one answer.
std::array<float, 2000> readLong() noexcept { return {}; }
float readVoltage() noexcept { return 230.5F; }
telemetry::CommandResult load(const Taps&) noexcept { return telemetry::CommandResult::Executed; }
Frame echo(const Taps&) noexcept { return {}; }
std::array<Channel, 40> readBank() noexcept { return {}; }

constexpr telemetry::Model model{
    telemetry::group("scope", telemetry::group("spectrum", telemetry::field<&readSpectrum>("Lines").unit("V")),
                     telemetry::field<&readWave>("Samples").unit("V").decimals(2), telemetry::field<&readFrame>("Frame")),
    telemetry::group("kinds", telemetry::field<&readFlags>("Flags"), telemetry::field<&readPhases>("Phases"),
                     telemetry::field<&readMatrix>("Matrix"), telemetry::field<&readSerials>("Serials"),
                     telemetry::field<&readLong>("Long"), telemetry::field<&readVoltage>("Voltage")),
    telemetry::group("filter", telemetry::command<&load>("Load"), telemetry::service<&echo>("Echo"))};
constexpr telemetry::Model plainModel{telemetry::group("measure", telemetry::field<&readVoltage>("Voltage"))};
constexpr telemetry::Model wideModel{telemetry::group("bank", telemetry::field<&readBank>("Channels"))};

template<const auto& served>
struct DeviceOf {
	tcp::DeviceServer<served, {.rxBytes = 4096, .txBytes = 4096, .partOfModel = true}> server;
	qt::DeviceListener listener{server};
	explicit DeviceOf(quint16 port = 0)
	{
		CHECK(server.fault() == tcp::DeviceServerFault::None && listener.listen(port));
	}
};
using Device = DeviceOf<model>;

QQuickItem* named(QQuickItem* root, const QString& name)
{
	if (!root || root->objectName() == name)
		return root;
	for (auto* child : root->childItems())
		if (auto* found = named(child, name))
			return found;
	return nullptr;
}

struct Bench {
	QQmlApplicationEngine engine;
	QQuickWindow* window = nullptr;
	ux::TelemetrySession* session = nullptr;
	QQuickItem* panel = nullptr;

	explicit Bench(quint16 port = 0)
	{
		engine.loadFromModule("ArrayPanel", "Arrays");
		CHECK(!engine.rootObjects().isEmpty());
		window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
		session = window->property("session").value<ux::TelemetrySession*>();
		panel = window->property("panel").value<QQuickItem*>();
		CHECK(window && session && panel && QTest::qWaitForWindowExposed(window));
		if (port)
			open(port);
	}
	~Bench()
	{
		session->close();
		CHECK_LATER(await([this] { return !session->connected() && !session->connecting(); }));
	}
	static void CHECK_LATER(bool ok)
	{
		if (!ok)
			std::printf("  the session did not close\n");
	}
	void open(quint16 port)
	{
		session->setPort(port);
		CHECK(session->open() && await([this] { return session->connected(); }));
	}
	QQuickItem* item(const char* name) const
	{
		auto* found = named(panel, QString::fromLatin1(name));
		if (!found)
			std::printf("  no %s\n", name);
		CHECK(found);
		return found;
	}
	ux::TelemetryArray& array() const { return *panel->property("array").value<ux::TelemetryArray*>(); }
	ux::TelemetryArrayView& view() const { return *qobject_cast<ux::TelemetryArrayView*>(item("arrayView")); }
	void show(const char* path) const { panel->setProperty("path", QString::fromLatin1(path)); }
	void read(const char* path) const
	{
		show(path);
		CHECK(await([this] { return array().available(); }));
	}
	QString problem() const { return panel->property("problem").toString(); }
	QString text(const char* name) const { return item(name)->property("text").toString(); }
	void type(const QString& words) const
	{
		for (const QChar each : words)
			QTest::keyClick(window, each.toLatin1());
	}
	// The step typed as a person does: into the field, then Enter.
	void step(const QString& words) const
	{
		auto* field = item("arrayStepField");
		field->forceActiveFocus(Qt::TabFocusReason);
		QMetaObject::invokeMethod(field, "selectAll");
		QTest::keyClick(window, Qt::Key_Delete);
		type(words);
		QTest::keyClick(window, Qt::Key_Return);
	}
	QVariant js(const char* expression) const
	{
		QQmlExpression value(qmlContext(window), window, QString::fromLatin1(expression));
		const auto result = value.evaluate();
		if (value.hasError())
			std::printf("  %s\n", qPrintable(value.error().toString()));
		CHECK(!value.hasError());
		return result;
	}
	void shot(const QString& name, QQuickWindow* of = nullptr) const
	{
		const auto folder = qEnvironmentVariable("TELEMETRY_SHOTS");
		if (folder.isEmpty())
			return;
		calm(window);
		CHECK((of ? of : window)->grabWindow().save(QDir(folder).filePath(name + QStringLiteral(".png"))));
	}
};

// ---- Scenarios ----

// Which arrays: as they stand in the tree, inside structs too, each row of a matrix.
void paths()
{
	Device device;
	QStringList heard; // written to as long as the bench lives, which closes the session
	Bench bench;
	CHECK(bench.session->arrayPaths().isEmpty());
	// With the device its arrays are there: whoever hears that it is connected finds them.
	QObject::connect(bench.session, &ux::TelemetrySession::stateChanged, bench.window, [&] {
		if (heard.isEmpty() && bench.session->connected())
			heard = bench.session->arrayPaths();
	});
	bench.open(device.listener.port());
	const QStringList expected{QStringLiteral("scope/spectrum/Lines"),
	                           QStringLiteral("scope/Samples"),
	                           QStringLiteral("scope/Frame.samples"),
	                           QStringLiteral("scope/Frame.channels[0].wave"),
	                           QStringLiteral("scope/Frame.channels[1].wave"),
	                           QStringLiteral("scope/Frame.channels[2].wave"),
	                           QStringLiteral("kinds/Flags"),
	                           QStringLiteral("kinds/Phases"),
	                           QStringLiteral("kinds/Matrix[0]"),
	                           QStringLiteral("kinds/Matrix[1]"),
	                           QStringLiteral("kinds/Serials"),
	                           QStringLiteral("kinds/Long")};
	if (bench.session->arrayPaths() != expected)
		std::printf("  %s\n", qPrintable(bench.session->arrayPaths().join(QStringLiteral(", "))));
	CHECK(bench.session->arrayPaths() == expected && heard == expected);
	// Each can be read by that path, and the panels know it for an array.
	auto* declared = bench.session->provider()->declarations();
	const auto arrayOf = [declared](const QString& path) { return declared->properties(path).value(QStringLiteral("array")).toString(); };
	for (const auto& path : expected) {
		CHECK(arrayOf(path) == path);
		CHECK(arrayOf(path + QStringLiteral("[2]")) == path);
		if (path == QStringLiteral("kinds/Long"))
			continue;
		bench.panel->setProperty("path", path);
		CHECK(await([&] { return bench.array().available(); }) && bench.array().count() > 0);
	}
	for (const char* none : {"kinds/Matrix", "kinds/Voltage", "scope/Frame", "scope/Frame.channels", "scope", "filter/Load.weights", "nothing/At[3]", "]", ""})
		CHECK(!declared->properties(QString::fromLatin1(none)).contains(QStringLiteral("array")));
	bench.session->close();
	CHECK(await([&] { return bench.session->arrayPaths().isEmpty(); }));
	// Another device has others; one of many is listed up to its end.
	DeviceOf<wideModel> wide;
	bench.open(wide.listener.port());
	CHECK(bench.session->arrayPaths().size() == 40 && bench.session->arrayPaths().last() == QStringLiteral("bank/Channels[39].wave"));
}

// What a person may type for a step.
void steps()
{
	ux::TelemetryArrayStep step;
	unsigned told = 0;
	QObject::connect(&step, &ux::TelemetryArrayStep::changed, &step, [&told] { ++told; });
	CHECK(!step.known() && step.problem().isEmpty() && step.step() == 1 && step.unit().isEmpty());
	const auto reads = [&step](const char* text, double value, const QString& unit) {
		step.setText(QString::fromUtf8(text));
		const bool ok = step.known() && step.problem().isEmpty() && std::abs(step.step() - value) <= value * 1e-12 && step.unit() == unit;
		if (!ok)
			std::printf("  %s: %g %s, %s\n", text, step.step(), qPrintable(step.unit()), qPrintable(step.problem()));
		return ok;
	};
	const auto s = QStringLiteral("s"), hz = QStringLiteral("Hz");
	CHECK(reads("0.1 ms", 1e-4, s) && reads("0.1ms", 1e-4, s) && reads("0,1 ms", 1e-4, s) && reads(" 100  us ", 1e-4, s));
	CHECK(reads("100 \u00b5s", 1e-4, s) && reads("100 \u03bcs", 1e-4, s) && reads("1/6400 s", 1.0 / 6400, s) && reads("1 / 31250 s", 1 / 31250.0, s));
	CHECK(reads("1e-4 s", 1e-4, s) && reads(".5 sec", 0.5, s) && reads("+2 s", 2, s));
	CHECK(reads("50 Hz", 50, hz) && reads("50hz", 50, hz) && reads("0.05 kHz", 50, hz) && reads("0.05 KHz", 50, hz) && reads("1 MHz", 1e6, hz) && reads("5 mHz", 5e-3, hz));
	CHECK(reads("39.0625 Hz", 39.0625, hz) && reads("2", 2, {}) && reads("0.5", 0.5, {}) && reads("0,125", 0.125, {}));
	// A metre and a minute are no milli-anything; what is not known stays as it is.
	CHECK(reads("2 m", 2, QStringLiteral("m")) && reads("2 mm", 2e-3, QStringLiteral("m")) && reads("5 min", 5, QStringLiteral("min")));
	CHECK(reads("0.5 %", 0.5, QStringLiteral("%")) && reads("1 \u00b0", 1, QStringLiteral("\u00b0")) && reads("3 \u043c\u0441", 3, QStringLiteral("\u043c\u0441")) && reads("1 mhz", 1, QStringLiteral("mhz")));
	CHECK(told == 28);
	const auto refuses = [&step](const char* text, const char* words) {
		step.setText(QString::fromUtf8(text));
		const bool ok = !step.known() && step.step() == 1 && step.unit().isEmpty() && step.problem() == QString::fromUtf8(words);
		if (!ok)
			std::printf("  %s: %d, %s\n", text, int(step.known()), qPrintable(step.problem()));
		return ok;
	};
	constexpr const char* begin = "Begin with a number: 0.1 ms, 1/6400 s, 50 Hz.";
	constexpr const char* positive = "A step is more than 0: the numbers follow one another.";
	CHECK(refuses("ms", begin) && refuses("Hz 50", begin) && refuses("a", begin) && refuses("/", begin));
	CHECK(refuses("0 ms", positive) && refuses("-1 ms", positive) && refuses("1/0 s", positive) && refuses("-0.1", positive));
	CHECK(refuses("1,000 Hz", "Is 1,000 a thousand or one? Write it without the comma."));
	CHECK(refuses("0.1 ms 5", "\u201cms 5\u201d is no unit: one word after the number, as in 0.1 ms."));
	CHECK(refuses("1.2.3 s", "\u201c.3 s\u201d is no unit: one word after the number, as in 0.1 ms."));
	CHECK(refuses("1e999 s", "1e999 is no number this can take."));
	step.setText(QStringLiteral("  "));
	CHECK(!step.known() && step.problem().isEmpty());
}

// The number at the cursor has as many digits after the point as the device says; what is copied has all of them.
void atTheCursor()
{
	Device device;
	Bench bench(device.listener.port());
	bench.read("scope/Samples");
	auto* plot = bench.item("arrayPlot");
	int looked = 0;
	for (int at = 1; at < 40 && looked < 8; at += 3) {
		const auto whole = bench.array().textAt(at);
		plot->setProperty("cursor", at);
		const auto said = bench.view().cursorText().section(QStringLiteral(" \u00b7 "), 1).remove(QStringLiteral(" V")).replace(QChar(0x2212), QLatin1Char('-'));
		CHECK(said.section(QLatin1Char('.'), 1).size() == 2 && std::abs(said.toDouble() - whole.toDouble()) <= 0.00501);
		looked += whole.section(QLatin1Char('.'), 1).size() > 2;
	}
	CHECK(looked > 3);
}

// The peak of a known sine's spectrum stands at its frequency once the step is typed.
void peak()
{
	Device device;
	Bench bench(device.listener.port());
	bench.read("scope/spectrum/Lines");
	auto* plot = bench.item("arrayPlot");
	const auto values = bench.array().values();
	const int highest = int(std::max_element(values.begin(), values.end()) - values.begin());
	CHECK(highest == int(turns) && bench.array().unit() == QStringLiteral("V"));
	CHECK(bench.text("arrayCount") == QStringLiteral("128 numbers"));
	// Not typed: the number's place, and the panel says that it is that.
	plot->setProperty("cursor", highest);
	CHECK(bench.view().cursorText() == QStringLiteral("20 \u00b7 65 V"));
	CHECK(bench.text("arrayStepWords") == QStringLiteral("Not typed: the axis has each number's place."));
	bench.step(QStringLiteral("39.0625 Hz"));
	CHECK(bench.view().cursorText() == QStringLiteral("781.25 Hz \u00b7 65 V") && !bench.item("arrayStepWords")->isVisible());
	CHECK(bench.window->property("edited").toInt() == 1);
	CHECK(bench.js("panel.looks['scope/spectrum/Lines'].step").toString() == QStringLiteral("39.0625 Hz"));
	// The same line reached by the keyboard, bars and all.
	QTest::mouseClick(bench.window, Qt::LeftButton, {}, bench.item("arrayBars")->mapToScene({5, 5}).toPoint());
	CHECK(bench.view().form() == ux::TelemetryArrayView::Bars && bench.view().axisLow() == 0);
	CHECK(bench.js("panel.looks['scope/spectrum/Lines'].bars === true && panel.looks['scope/spectrum/Lines'].step === '39.0625 Hz'").toBool());
	plot->forceActiveFocus(Qt::TabFocusReason);
	QTest::keyClick(bench.window, Qt::Key_Home);
	CHECK(bench.view().cursorText().startsWith(QStringLiteral("0 kHz")));
	for (int at = 0; at < highest; ++at)
		QTest::keyClick(bench.window, Qt::Key_Right);
	CHECK(bench.view().cursorText() == QStringLiteral("781.25 Hz \u00b7 65 V"));
	bench.shot(QStringLiteral("arrays-spectrum"));

	// Each array has its own: the wave's is not the spectrum's, and both stay.
	bench.read("scope/Samples");
	CHECK(bench.view().form() == ux::TelemetryArrayView::Line && bench.text("arrayStepField").isEmpty());
	bench.step(QStringLiteral("0.1 ms"));
	plot->forceActiveFocus(Qt::TabFocusReason);
	QTest::keyClick(bench.window, Qt::Key_End);
	CHECK(bench.view().cursorText().startsWith(QStringLiteral("25.5 ms")));
	bench.shot(QStringLiteral("arrays-wave"));
	bench.read("scope/spectrum/Lines");
	CHECK(bench.view().form() == ux::TelemetryArrayView::Bars && bench.text("arrayStepField") == QStringLiteral("39.0625 Hz"));

	// What is no step stays in the field and says why; the axis keeps the one before.
	bench.step(QStringLiteral("Hz"));
	CHECK(bench.text("arrayStepWords") == QStringLiteral("Begin with a number: 0.1 ms, 1/6400 s, 50 Hz."));
	CHECK(bench.item("arrayStepWords")->isVisible() && bench.text("arrayStepField") == QStringLiteral("Hz"));
	plot->setProperty("cursor", highest);
	CHECK(bench.view().cursorText() == QStringLiteral("781.25 Hz \u00b7 65 V"));
	bench.shot(QStringLiteral("arrays-refused"));
	const int edited = bench.window->property("edited").toInt();
	bench.item("arrayStepField")->forceActiveFocus(Qt::TabFocusReason);
	QTest::keyClick(bench.window, Qt::Key_Escape);
	CHECK(bench.text("arrayStepField") == QStringLiteral("39.0625 Hz") && !bench.item("arrayStepWords")->isVisible());
	// Emptied: the places again; nothing is kept of an array nobody said anything of.
	QTest::mouseClick(bench.window, Qt::LeftButton, {}, bench.item("arrayLine")->mapToScene({5, 5}).toPoint());
	bench.step(QString());
	plot->setProperty("cursor", highest);
	CHECK(bench.view().cursorText() == QStringLiteral("20 \u00b7 65 V") && bench.window->property("edited").toInt() == edited + 2);
	CHECK(bench.js("Object.keys(panel.looks).join()").toString() == QStringLiteral("scope/Samples"));
}

QVariantMap looksOf(QObject* panel)
{
	const auto looks = panel->property("looks");
	return (looks.metaType() == QMetaType::fromType<QJSValue>() ? looks.value<QJSValue>().toVariant() : looks).toMap();
}

// What was typed is the host's to keep: a program's Settings and an object of C++.
void kept()
{
	QTemporaryDir folder;
	const auto file = folder.filePath(QStringLiteral("arrays.ini"));
	QQmlEngine engine;
	QQmlComponent component(&engine);
	component.setData(QByteArray(R"(
import QtCore
import QtQuick
import Telemetry
TelemetryWindow {
    property alias panel: arrays
    TelemetryArrayPanel { id: arrays; anchors.fill: parent }
    Settings { location: "file:///)") + file.toUtf8() + R"("; property alias looks: arrays.looks; property alias path: arrays.path }
}
)", QUrl(QStringLiteral("qrc:/kept.qml")));
	const auto window = [&] {
		std::unique_ptr<QObject> made(component.create());
		if (!made)
			std::printf("  %s\n", qPrintable(component.errorString()));
		CHECK(made);
		return made;
	};
	{
		const auto first = window();
		auto* panel = first->property("panel").value<QQuickItem*>();
		CHECK(panel->property("path").toString().isEmpty() && looksOf(panel).isEmpty());
		panel->setProperty("path", QStringLiteral("scope/spectrum/Lines"));
		panel->setProperty("looks", QVariantMap{{QStringLiteral("scope/Samples"), QVariantMap{{QStringLiteral("step"), QStringLiteral("0.1 ms")}}},
		                                        {QStringLiteral("scope/spectrum/Lines"), QVariantMap{{QStringLiteral("step"), QStringLiteral("50 Hz")}, {QStringLiteral("bars"), true}}}});
	}
	const auto second = window();
	auto* panel = second->property("panel").value<QQuickItem*>();
	const auto bars = [panel] { return named(panel, QStringLiteral("arrayView"))->property("form").toInt() == ux::TelemetryArrayView::Bars; };
	const auto step = [panel] { return named(panel, QStringLiteral("arrayStepField"))->property("text").toString(); };
	CHECK(panel->property("path").toString() == QStringLiteral("scope/spectrum/Lines") && step() == QStringLiteral("50 Hz") && bars());
	panel->setProperty("path", QStringLiteral("scope/Samples"));
	CHECK(step() == QStringLiteral("0.1 ms") && !bars() && looksOf(panel).size() == 2);
	// As a host in C++ has it, from a file: what makes no sense there does no harm.
	panel->setProperty("looks", QVariantMap{{QStringLiteral("scope/Samples"), QVariantMap{{QStringLiteral("step"), QStringLiteral("1/6400 s")}, {QStringLiteral("bars"), true}}},
	                                        {QStringLiteral("a"), 7}, {QStringLiteral("b"), QVariantMap{{QStringLiteral("step"), 5}}},
	                                        {QStringLiteral("c"), QVariantMap{{QStringLiteral("step"), QStringLiteral("ms")}}}});
	CHECK(step() == QStringLiteral("1/6400 s") && bars());
	panel->setProperty("path", QStringLiteral("a"));
	CHECK(step().isEmpty() && !bars());
	panel->setProperty("path", QStringLiteral("b"));
	CHECK(step().isEmpty());
	panel->setProperty("path", QStringLiteral("c"));
	CHECK(step() == QStringLiteral("ms") && named(panel, QStringLiteral("arrayStepWords"))->property("text").toString().startsWith(QStringLiteral("Begin with a number")));
	// What was said of the others stays when one is changed by hand.
	auto* shown = qobject_cast<QQuickWindow*>(second.get());
	shown->show();
	CHECK(QTest::qWaitForWindowExposed(shown));
	named(panel, QStringLiteral("arrayStepField"))->forceActiveFocus(Qt::TabFocusReason);
	QTest::keyClick(shown, Qt::Key_A, Qt::ControlModifier);
	for (const char each : {'2', ' ', 'V'})
		QTest::keyClick(shown, each);
	QTest::keyClick(shown, Qt::Key_Return);
	CHECK(looksOf(panel).size() == 4 && looksOf(panel).value(QStringLiteral("c")).toMap().value(QStringLiteral("step")).toString() == QStringLiteral("2 V"));
	CHECK(looksOf(panel).value(QStringLiteral("scope/Samples")).toMap().value(QStringLiteral("bars")).toBool());
}

// Nobody can see it: nothing is asked. Seen again it goes on by itself.
void sight()
{
	Device device;
	Bench bench(device.listener.port());
	bench.read("scope/Samples");
	const auto rests = [&] {
		QTest::qWait(150); // one may have been on its way
		const auto before = waves;
		QTest::qWait(700);
		return waves == before;
	};
	const auto runs = [&] {
		const auto before = waves;
		return await([&] { return waves > before + 2; }, 3000);
	};
	CHECK(runs() && bench.array().active());
	bench.window->setProperty("tab", 1);
	CHECK(rests() && !bench.array().active() && bench.array().count() == int(length) && bench.array().available());
	bench.window->setProperty("tab", 0);
	CHECK(runs());
	bench.window->showMinimized();
	CHECK(await([&] { return bench.window->visibility() == QWindow::Minimized; }));
	CHECK(rests());
	bench.window->showNormal();
	CHECK(await([&] { return bench.window->visibility() == QWindow::Windowed; }) && runs());
	bench.window->hide();
	CHECK(rests());
	bench.window->show();
	CHECK(runs());
	// The device goes and comes back while nobody looks: said, and not asked for;
	// with the tab in front it is read again.
	bench.window->setProperty("tab", 1);
	device.listener.disconnectClient();
	CHECK(await([&] { return !bench.array().available(); }) && bench.problem() == QStringLiteral("No device is connected."));
	CHECK(await([&] { return !bench.session->connected() && !bench.session->connecting(); }) && bench.session->open());
	CHECK(await([&] { return bench.session->connected(); }) && rests());
	CHECK(bench.problem().isEmpty() && !bench.array().available() && bench.array().count() == int(length));
	bench.window->setProperty("tab", 0);
	CHECK(runs() && bench.array().available());
}

// Held still: the snapshot stays whoever else reads that array, the device is
// not asked, and another array chosen is read once to have something to hold.
void paused()
{
	Device device;
	Bench bench(device.listener.port());
	bench.read("scope/Frame.samples");
	const auto running = bench.text("arrayTime");
	CHECK(running.startsWith(QStringLiteral("Read at ")) && bench.text("arrayPause") == QStringLiteral("Pause"));
	QTest::mouseClick(bench.window, Qt::LeftButton, {}, bench.item("arrayPause")->mapToScene({5, 5}).toPoint());
	CHECK(bench.panel->property("paused").toBool() && bench.text("arrayPause") == QStringLiteral("Resume"));
	QTest::qWait(150);
	const auto held = bench.array().readAt();
	CHECK(held.isValid() && bench.text("arrayTime") == QStringLiteral("Paused. Read at ") + held.toString(QStringLiteral("HH:mm:ss.zzz")));
	auto before = frames;
	QTest::qWait(500);
	CHECK(frames == before && bench.array().readAt() == held);
	ux::TelemetryArray other;
	other.setInterval(50);
	other.setSession(bench.session);
	other.setPath(QStringLiteral("scope/Frame.samples"));
	CHECK(await([&] { return frames > before + 4; }) && other.available() && bench.array().readAt() == held);
	bench.shot(QStringLiteral("arrays-paused"));
	other.setPath({});
	QTest::qWait(150);
	bench.show("scope/Samples");
	const auto asked = waves;
	CHECK(await([&] { return bench.array().available(); }));
	QTest::qWait(400);
	CHECK(waves == asked + 1 && bench.array().count() == int(length));
	QTest::mouseClick(bench.window, Qt::LeftButton, {}, bench.item("arrayPause")->mapToScene({5, 5}).toPoint());
	CHECK(await([&] { return waves > asked + 3; }));
}

// A relay that keeps the device's answers back while asked to, or carries bytes
// no faster than a serial line does, each way by itself.
class Relay {
public:
	explicit Relay(quint16 device, int bytesPerSecond = 0) : rate_(bytesPerSecond)
	{
		clock_.start();
		turn_.setTimerType(Qt::PreciseTimer);
		QObject::connect(&turn_, &QTimer::timeout, &turn_, [this] {
			there_.pass(device_, clock_.nsecsElapsed(), rate_);
			back_.pass(client_, clock_.nsecsElapsed(), rate_);
		});
		if (rate_)
			turn_.start(1);
		CHECK(server_.listen(QHostAddress::LocalHost));
		QObject::connect(&server_, &QTcpServer::newConnection, &server_, [this, device] {
			client_ = server_.nextPendingConnection();
			device_ = new QTcpSocket(client_);
			device_->connectToHost(QHostAddress::LocalHost, device);
			CHECK(device_->waitForConnected(3000));
			there_ = back_ = {};
			QObject::connect(client_, &QTcpSocket::readyRead, device_, [this] {
				there_.take(client_->readAll(), clock_.nsecsElapsed());
				if (!rate_)
					there_.pass(device_, 0, 0);
			});
			QObject::connect(device_, &QTcpSocket::readyRead, client_, [this] {
				back_.take(device_->readAll(), clock_.nsecsElapsed());
				if (!rate_ && !held_)
					back_.pass(client_, 0, 0);
			});
			QObject::connect(client_, &QTcpSocket::disconnected, device_, &QTcpSocket::disconnectFromHost);
		});
	}
	quint16 port() const { return server_.serverPort(); }
	void hold(bool on)
	{
		held_ = on;
		if (!on)
			back_.pass(client_, 0, 0);
	}

private:
	struct Way {
		QByteArray waiting;
		qint64 freeNs = 0;
		void take(const QByteArray& bytes, qint64 nowNs)
		{
			// Quiet until now: the first byte sets out now.
			if (waiting.isEmpty())
				freeNs = std::max(freeNs, nowNs);
			waiting += bytes;
		}
		void pass(QTcpSocket* to, qint64 nowNs, int rate)
		{
			if (!to || waiting.isEmpty())
				return;
			qsizetype bytes = waiting.size();
			if (rate) {
				const qint64 each = 1'000'000'000 / rate;
				bytes = std::clamp<qsizetype>(qsizetype((nowNs - freeNs) / each), 0, bytes);
				freeNs += bytes * each;
			}
			if (bytes > 0)
				to->write(waiting.left(bytes));
			waiting.remove(0, bytes);
		}
	};
	const int rate_;
	QElapsedTimer clock_;
	QTimer turn_;
	QTcpServer server_;
	QTcpSocket *client_ = nullptr, *device_ = nullptr;
	Way there_, back_;
	bool held_ = false;
};

// One request at a time: arrays chosen while an answer is waited for are not
// asked for one after another, only the one that is shown when it has come.
void oneAtATime()
{
	Device device;
	Relay relay(device.listener.port());
	Bench bench(relay.port());
	bench.read("scope/Samples");
	relay.hold(true);
	QTest::qWait(300); // the next is out, and its answer is kept back
	const auto wavesBefore = waves, spectraBefore = spectra, framesBefore = frames;
	for (const char* path : {"scope/spectrum/Lines", "scope/Frame.samples", "scope/Samples", "scope/Frame.channels[1].wave", "scope/spectrum/Lines"}) {
		bench.show(path);
		QTest::qWait(60);
	}
	QTest::qWait(300);
	CHECK(waves == wavesBefore && spectra == spectraBefore && frames == framesBefore);
	bench.panel->setProperty("paused", true); // one reading of the last, and no more
	relay.hold(false);
	// That answer took most of a second: as long the line is the others', for one never asked for too.
	QTest::qWait(250);
	CHECK(spectra == spectraBefore);
	CHECK(await([&] { return bench.array().available(); }) && bench.array().count() == int(length / 2));
	QTest::qWait(300);
	CHECK(waves == wavesBefore && spectra == spectraBefore + 1 && frames == framesBefore);
}

// Beside a Watchlist over the pace of 115,200 baud: a snapshot of 256 numbers takes
// the line for a tenth of a second. Asked for ten times a second it would have it
// all; the array waits, and the Watchlist goes on.
void beside()
{
	Device device;
	Relay relay(device.listener.port(), 11520);
	Bench bench;
	bench.window->setProperty("tab", 1);
	bench.open(relay.port());
	auto& provider = *bench.session->provider();
	CHECK(await([&] { return provider.connected(); }));
	CHECK(provider.addWatchPaths({QStringLiteral("kinds/Matrix")}).value(QStringLiteral("status")).toString() == QStringLiteral("ok"));
	provider.setWatchIntervalMs(50);
	provider.startWatch();
	const auto cycles = [&provider] {
		unsigned count = 0;
		QObject listener;
		QObject::connect(&provider, &ux::DynamicConfiguratorProvider::watchCompleted, &listener, [&count] { ++count; });
		QTest::qWait(4000);
		return count / 4.0;
	};
	QTest::qWait(500);
	// 7 to 10 a second is what the line carries. A machine at work now and then lets through more at once in the
	// first half, which the second half is not held to.
	const auto alone = std::min(cycles(), 10.0);
	bench.show("scope/Samples");
	bench.window->setProperty("tab", 0);
	QTest::qWait(500);
	const auto before = waves;
	const auto together = cycles();
	const auto snapshots = (waves - before) / 4.0;
	std::printf("  cycles a second: %.1f alone, %.1f beside %.1f snapshots a second; \"%s\"\n", alone, together, snapshots, qPrintable(bench.text("arrayTime")));
	// In numbers a machine at work takes too: the Watchlist keeps its half, and
	// the array has no more than the other.
	// The line carries 7 to 10 cycles; a busy machine that let more through while the Watchlist was
	// alone (18 once) is no measure of what is left beside the array.
	CHECK(alone > 4 && together > std::min(alone, 10.0) * 0.4 && snapshots >= 1 && snapshots <= 6);
	// It says that it comes slower than asked.
	CHECK(bench.text("arrayTime").contains(QStringLiteral("the connection takes no more")));
	provider.stopWatch();
}

// Whatever cannot be shown says why.
void words()
{
	Device device;
	Bench bench;
	CHECK(bench.problem() == QStringLiteral("No device is connected.") && bench.item("arrayPanelProblem")->isVisible());
	CHECK(bench.text("arrayPanelProblem") == bench.problem() && !bench.item("arrayPlot")->isVisible());
	bench.shot(QStringLiteral("arrays-no-device"));
	{
		DeviceOf<plainModel> plain;
		bench.open(plain.listener.port());
		CHECK(bench.problem() == QStringLiteral("This device has no arrays of numbers."));
		bench.session->close();
		CHECK(await([&] { return !bench.session->connected() && !bench.session->connecting(); }));
	}
	bench.open(device.listener.port());
	CHECK(bench.problem() == QStringLiteral("Choose an array above to see it as a picture."));
	bench.shot(QStringLiteral("arrays-none-chosen"));
	const auto why = [&](const char* path) {
		bench.show(path);
		(void)await([&] { return !bench.problem().isEmpty(); }, 3000);
		CHECK(!bench.item("arrayPlot")->isVisible() && bench.item("arrayPanelProblem")->isVisible() && bench.text("arrayPanelProblem") == bench.problem());
		return bench.problem();
	};
	CHECK(why("kinds/Matrix") == QStringLiteral("kinds/Matrix is a matrix of 2 rows. Each row is an array: kinds/Matrix[0]."));
	CHECK(why("kinds/Voltage") == QStringLiteral("kinds/Voltage is no array of numbers."));
	CHECK(why("scope/Frame.channels") == QStringLiteral("scope/Frame.channels is no array of numbers."));
	CHECK(why("scope/None") == QStringLiteral("This device has no scope/None."));
	CHECK(why("filter/Load") == QStringLiteral("filter/Load is called, not read."));
	const auto refused = why("kinds/Long");
	std::printf("  a snapshot refused: %s\n", qPrintable(refused));
	CHECK(refused == QStringLiteral("Couldn't read: the answer was too large for the device.") && bench.array().status() == ux::Status::Failed);
	bench.shot(QStringLiteral("arrays-refused-snapshot"));
	bench.show("scope/Samples");
	CHECK(await([&] { return bench.array().available() && bench.problem().isEmpty(); }) && !bench.item("arrayProblem")->isVisible());
	device.listener.disconnectClient();
	CHECK(await([&] { return bench.problem() == QStringLiteral("No device is connected."); }) && bench.item("arrayPlot")->isVisible());
	CHECK(bench.text("arrayTime").startsWith(QStringLiteral("Last read at ")));
	bench.shot(QStringLiteral("arrays-device-gone"));
}

// Integers, booleans, codes; and as text, with every digit and its place.
void kinds()
{
	Device device;
	Bench bench(device.listener.port());
	bench.read("kinds/Flags");
	CHECK(bench.array().values().at(0) == 1 && bench.array().values().at(1) == 0 && bench.array().textAt(3) == QStringLiteral("true"));
	bench.read("kinds/Phases");
	CHECK(bench.array().values() == QList<double>({0, 1, 2, 0, 1, 2}) && bench.array().textAt(2) == QStringLiteral("2"));
	bench.read("scope/Frame.samples");
	CHECK(bench.array().values().at(0) == -3000 && bench.array().textAt(0) == QStringLiteral("-3000"));
	bench.read("scope/Frame.channels[2].wave");
	CHECK(bench.array().values() == QList<double>(24, 3.0));
	bench.read("kinds/Matrix[1]");
	CHECK(bench.array().values() == QList<double>({-1, -2, -3, -4, -5}));
	bench.read("kinds/Serials");
	CHECK(bench.array().textAt(0) == QStringLiteral("9007199254740993") && bench.array().textAt(2) == QStringLiteral("18446744073709551615"));
	CHECK(bench.array().textAt(3).isEmpty() && bench.array().textAt(-1).isEmpty());

	auto* clipboard = QGuiApplication::clipboard();
	QTest::mouseClick(bench.window, Qt::LeftButton, {}, bench.item("arrayCopy")->mapToScene({8, 8}).toPoint());
	CHECK(clipboard->text() == QStringLiteral("Place\tkinds/Serials\n0\t9007199254740993\n1\t1\n2\t18446744073709551615\n"));
	CHECK(bench.text("arrayTime") == QStringLiteral("Copied 3 numbers"));
	bench.read("scope/Samples");
	bench.step(QStringLiteral("0.1 ms"));
	bench.item("arrayPlot")->forceActiveFocus(Qt::TabFocusReason);
	QTest::keyClick(bench.window, Qt::Key_C, Qt::ControlModifier);
	const auto lines = clipboard->text().split(u'\n');
	CHECK(lines.size() == int(length) + 2 && lines[0] == QStringLiteral("ms\tscope/Samples (V)") && lines[1] == QStringLiteral("0\t0"));
	CHECK(lines[4].startsWith(QStringLiteral("0.3\t")) && lines[4].section(u'\t', 1).toFloat() == float(bench.array().values()[3]) && lines[256].startsWith(QStringLiteral("25.5\t")));
}

// The list: opened by the keyboard, narrowed by what is typed.
void chooser()
{
	DeviceOf<wideModel> device;
	Bench bench(device.listener.port());
	auto* button = bench.item("arrayChooser");
	auto* popup = bench.panel->findChild<QObject*>(QStringLiteral("arrayChooserPopup"));
	CHECK(popup);
	const auto opened = [&] { return popup->property("opened").toBool(); };
	const auto child = [&](const char* name) { return popup->property("contentItem").value<QQuickItem*>()->findChild<QQuickItem*>(QString::fromLatin1(name)); };
	button->forceActiveFocus(Qt::TabFocusReason);
	QTest::keyClick(bench.window, Qt::Key_Down);
	CHECK(await(opened) && child("arrayList")->property("count").toInt() == 40);
	CHECK(child("arrayFindWords")->property("text").toString() == QStringLiteral("40 arrays"));
	calm(bench.window);
	bench.shot(QStringLiteral("arrays-chooser"));
	bench.type(QStringLiteral("CHAN 12"));
	CHECK(await([&] { return child("arrayList")->property("count").toInt() == 1; }) && child("arrayFindWords")->property("text").toString() == QStringLiteral("1 of 40 arrays"));
	QTest::keyClick(bench.window, Qt::Key_Return);
	CHECK(await([&] { return !opened(); }) && bench.panel->property("path").toString() == QStringLiteral("bank/Channels[12].wave"));
	// Opened again at the one shown; the arrows go on from it.
	QTest::keyClick(bench.window, Qt::Key_Space);
	CHECK(await(opened) && child("arrayList")->property("currentIndex").toInt() == 12);
	QTest::keyClick(bench.window, Qt::Key_Down);
	QTest::keyClick(bench.window, Qt::Key_Down);
	QTest::keyClick(bench.window, Qt::Key_Return);
	CHECK(await([&] { return !opened(); }) && bench.panel->property("path").toString() == QStringLiteral("bank/Channels[14].wave"));
	// Nothing has it: said, and Enter takes nothing.
	QTest::keyClick(bench.window, Qt::Key_Space);
	CHECK(await(opened));
	bench.type(QStringLiteral("volts"));
	CHECK(child("arrayFindWords")->property("text").toString() == QString::fromUtf8("No array has \u201cvolts\u201d in its path."));
	QTest::keyClick(bench.window, Qt::Key_Return);
	CHECK(opened());
	QTest::keyClick(bench.window, Qt::Key_Escape);
	CHECK(await([&] { return !opened(); }) && bench.panel->property("path").toString() == QStringLiteral("bank/Channels[14].wave") && button->hasActiveFocus());
	// A whole path is that array, also where others before it have it in theirs.
	button->setProperty("paths", QStringList{QStringLiteral("scope/Samples10"), QStringLiteral("scope/Samples1"), QStringLiteral("scope/Samples")});
	QTest::keyClick(bench.window, Qt::Key_Space);
	CHECK(await(opened));
	bench.type(QStringLiteral("scope/samples1"));
	CHECK(child("arrayList")->property("count").toInt() == 2 && child("arrayList")->property("currentIndex").toInt() == 1);
	QTest::keyClick(bench.window, Qt::Key_Backspace);
	CHECK(child("arrayList")->property("count").toInt() == 3 && child("arrayList")->property("currentIndex").toInt() == 2);
	QTest::keyClick(bench.window, Qt::Key_Return);
	CHECK(await([&] { return !opened(); }) && bench.panel->property("path").toString() == QStringLiteral("scope/Samples"));
}

// "Show as a picture" on an array's row, or on a number of one, in the three
// panels: the host is told which. With no host that listens there is no item.
void menus()
{
	Device device;
	Bench bench(device.listener.port());
	bench.window->resize(1300, 700);
	bench.window->setProperty("tab", 1);
	auto& provider = *bench.session->provider();
	CHECK(await([&] { return provider.connected(); }));
	const auto item = [&](const char* name) { return bench.window->findChild<QQuickItem*>(QString::fromLatin1(name)); };
	auto *tree = item("tree"), *details = item("details"), *watchlist = item("watchlist");
	CHECK(tree && details && watchlist);
	// Whether the menu that was just opened has the item. A menu may have a
	// window of its own, which comes when it comes.
	const auto offered = [&](const char* name) {
		const auto up = [&] {
			for (const char* menu : {"endpointContextMenu", "detailsRowMenu", "watchRowMenu"})
				if (bench.window->findChild<QObject*>(QString::fromLatin1(menu))->property("opened").toBool())
					return true;
			return false;
		};
		CHECK(await(up));
		auto* entry = item(name);
		CHECK(entry);
		return entry->property("offered").toBool() && entry->property("enabled").toBool();
	};
	const auto closed = [&] {
		for (const char* name : {"endpointContextMenu", "detailsRowMenu", "watchRowMenu"})
			QMetaObject::invokeMethod(bench.window->findChild<QObject*>(QString::fromLatin1(name)), "close");
		for (const char* name : {"endpointContextMenu", "detailsRowMenu", "watchRowMenu"})
			CHECK(await([&] { return !bench.window->findChild<QObject*>(QString::fromLatin1(name))->property("visible").toBool(); }));
		calm(bench.window);
	};
	const auto chosen = [&](const char* name, const QString& path) {
		CHECK(offered(name));
		auto* entry = item(name);
		CHECK(await([&] { return entry->window() && entry->isVisible(); }));
		QTest::mouseClick(entry->window(), Qt::LeftButton, {}, entry->mapToScene({8, entry->height() / 2}).toPoint());
		CHECK(await([&] { return bench.array().path() == path && bench.array().available(); }));
		CHECK(bench.window->property("tab").toInt() == 0 && bench.js("asked[asked.length - 1]").toString() == path);
		bench.window->setProperty("tab", 1);
		calm(bench.window);
	};
	const auto treeMenu = [&](const char* path) {
		CHECK(bench.js((QByteArray("tree.openEndpointMenu(tree.tree.indexOfPath('") + path + "'), true, tree, 100, 100)").constData()).toBool());
		calm(bench.window);
	};
	treeMenu("scope/Samples");
	bench.shot(QStringLiteral("arrays-tree-menu"), item("endpointMenuPicture")->window());
	chosen("endpointMenuPicture", QStringLiteral("scope/Samples"));
	treeMenu("kinds/Voltage");
	CHECK(!offered("endpointMenuPicture"));
	closed();
	treeMenu("filter/Load");
	CHECK(!offered("endpointMenuPicture"));
	closed();
	treeMenu("kinds/Matrix");
	CHECK(!offered("endpointMenuPicture"));
	closed();

	// Details of a Field that is one, and of a struct with arrays inside.
	unsigned read = 0;
	QObject::connect(provider.details(), &ux::EndpointDetails::readFinished, details, [&read] { ++read; });
	const auto details_of = [&](const char* path) {
		const auto before = read;
		CHECK(provider.tree()->selectEndpoint(provider.tree()->indexOfPath(QString::fromLatin1(path))));
		// It is read once by itself, begun a moment later, and the answer makes
		// the rows anew: a menu opened before goes with its row.
		CHECK(await([&] { return read > before && !provider.busy(); }));
		calm(bench.window);
		calm(bench.window);
		auto* rows = named(details, QStringLiteral("valueTree"));
		CHECK(rows);
		return rows;
	};
	const auto detailsRow = [&](QQuickItem* rows, int row) {
		QMetaObject::invokeMethod(details, "openMenu", Q_ARG(QVariant, QVariant::fromValue(rows)), Q_ARG(QVariant, row), Q_ARG(QVariant, 4), Q_ARG(QVariant, 4));
		calm(bench.window);
	};
	auto* rows = details_of("scope/spectrum/Lines");
	detailsRow(rows, 0);
	bench.shot(QStringLiteral("arrays-details"));
	bench.shot(QStringLiteral("arrays-details-menu"), item("detailsPicture")->window());
	chosen("detailsPicture", QStringLiteral("scope/spectrum/Lines"));
	rows = details_of("kinds/Voltage");
	detailsRow(rows, 0);
	CHECK(!offered("detailsPicture"));
	closed();

	// The Watchlist: each number of the array is a row there.
	CHECK(provider.addWatchPaths({QStringLiteral("kinds/Voltage"), QStringLiteral("kinds/Matrix[1]")}).value(QStringLiteral("status")).toString() == QStringLiteral("ok"));
	calm(bench.window);
	auto* list = named(watchlist, QStringLiteral("watchlistView"));
	const auto watchRow = [&](int row) {
		const auto at = list->mapToScene({60, (row + 0.5) * list->property("contentHeight").toDouble() / list->property("count").toInt()}).toPoint();
		QTest::mouseClick(bench.window, Qt::RightButton, {}, at);
		calm(bench.window);
	};
	watchRow(0);
	CHECK(!offered("watchRowPicture") && item("watchRowPlot")->property("offered").toBool());
	closed();
	watchRow(2);
	chosen("watchRowPicture", QStringLiteral("kinds/Matrix[1]"));

	bench.window->setProperty("listening", false);
	treeMenu("scope/Samples");
	CHECK(!offered("endpointMenuPicture") && !item("endpointMenuPicture")->isVisible());
	closed();
	detailsRow(details_of("scope/spectrum/Lines"), 0);
	CHECK(!offered("detailsPicture"));
	closed();
	watchRow(2);
	CHECK(!offered("watchRowPicture"));
	closed();
	// A host in C++ is one too.
	QString told;
	QObject::connect(tree, SIGNAL(arrayPictureRequested(QString)), bench.window, SLOT(setTitle(QString)));
	treeMenu("scope/Frame");
	CHECK(!offered("endpointMenuPicture"));
	closed();
	treeMenu("scope/Samples");
	CHECK(offered("endpointMenuPicture") && QMetaObject::invokeMethod(item("endpointMenuPicture"), "triggered"));
	CHECK(bench.window->title() == QStringLiteral("scope/Samples"));
	closed();
}

// A program in C++ that has its connection, binding and provider already, as the
// client does: the panel stands on them, and opens and closes nothing.
void programsOwn()
{
	Device device;
	qt::ConnectionSession connection;
	ux::QtConnectionBinding binding{&connection};
	auto* provider = binding.createProvider();
	binding.setMutationsAllowed(true);
	auto session = std::make_unique<ux::TelemetrySession>(connection, binding, *provider);
	// Whether the device may be changed is one answer, whoever gives it.
	unsigned told = 0;
	QObject::connect(session.get(), &ux::TelemetrySession::allowChangesChanged, [&told] { ++told; });
	CHECK(session->allowChanges() && told == 0);
	QQmlApplicationEngine engine;
	engine.setInitialProperties({{QStringLiteral("dev"), QVariant::fromValue(session.get())}});
	engine.loadData(R"(
import Telemetry
TelemetryWindow {
    id: window
    width: 700; height: 420; visible: true
    property TelemetrySession dev
    property alias panel: arrays
    TelemetryArrayPanel { id: arrays; anchors.fill: parent; session: window.dev; path: "scope/Samples" }
}
)", QUrl(QStringLiteral("qrc:/own.qml")));
	CHECK(engine.rootObjects().size() == 1);
	auto* panel = engine.rootObjects().first()->property("panel").value<QQuickItem*>();
	auto& array = *panel->property("array").value<ux::TelemetryArray*>();
	CHECK(session->provider() == provider && session->connection() == &connection && !session->connected());
	CHECK(!session->open() && session->problem() == QStringLiteral("The program opens this connection itself.") && !connection.connecting());
	CHECK(connection.connectTcpReference(QStringLiteral("127.0.0.1"), device.listener.port()));
	CHECK(await([&] { return array.available(); }) && session->connected() && session->arrayPaths().size() == 12);
	// What was refused before is no word on the connection there is now.
	CHECK(session->problem().isEmpty() && session->status() == ux::Status::Ok);
	session->setAllowChanges(false);
	CHECK(!binding.mutationsAllowed() && !session->allowChanges() && told == 1);
	binding.setMutationsAllowed(true);
	CHECK(session->allowChanges() && told == 2);
	session->close();
	QTest::qWait(100);
	CHECK(connection.ready() && array.available());
	// It goes before what it stands on, and leaves that as it was.
	session.reset();
	QTest::qWait(100);
	CHECK(connection.ready() && provider->connected() && panel->property("problem").toString() == QStringLiteral("No device is connected."));
	auto again = std::make_unique<ux::TelemetrySession>(connection, binding, *provider);
	CHECK(again->connected() && again->arrayPaths().size() == 12);
	panel->setProperty("session", QVariant::fromValue(again.get()));
	CHECK(await([&] { return array.available(); }));
	connection.disconnect();
	CHECK(await([&] { return !connection.ready(); }) && again->arrayPaths().isEmpty());
	again.reset();
}

// 360 to 1600 px: nothing over anything, nothing past the edge.
void look()
{
	Device device;
	Bench bench(device.listener.port());
	bench.read("scope/Frame.channels[1].wave");
	bench.read("scope/Samples");
	bench.step(QStringLiteral("0.1 ms"));
	for (const int width : {360, 520, 700, 1000, 1600}) {
		bench.window->resize(width, width < 600 ? 420 : 560);
		calm(bench.window);
		calm(bench.window);
		QList<QRectF> placed;
		for (const char* name : {"arrayChooser", "arrayLine", "arrayBars", "arrayCount", "arrayPause", "arrayInterval", "arrayCopy", "arrayPlot", "arrayStepField", "arrayTime"}) {
			auto* item = bench.item(name);
			const auto at = item->mapRectToItem(bench.panel, item->boundingRect());
			const bool inside = at.left() >= 0 && at.top() >= 0 && at.right() <= bench.panel->width() + 0.5 && at.bottom() <= bench.panel->height() + 0.5;
			if (!inside || !item->isVisible())
				std::printf("  %d px: %s at %g %g %g %g\n", width, name, at.x(), at.y(), at.width(), at.height());
			CHECK(inside && item->isVisible());
			for (const auto& other : std::as_const(placed)) {
				const auto over = other.intersected(at);
				if (over.width() > 0.5 && over.height() > 0.5)
					std::printf("  %d px: %s lies over another\n", width, name);
				CHECK(!(over.width() > 0.5 && over.height() > 0.5));
			}
			placed.append(at);
		}
		CHECK(bench.item("arrayPlot")->height() > 200);
		bench.shot(QStringLiteral("arrays-%1").arg(width));
	}
}
} // namespace

int main(int argc, char** argv)
{
	qInstallMessageHandler(messages);
	// Nobody looks: a frame follows the one before at once, for calm().
	qputenv("QT_QPA_UPDATE_IDLE_TIME", "0");
	QGuiApplication application(argc, argv);
	auto font = QGuiApplication::font();
	font.setPointSizeF(10);
	QGuiApplication::setFont(font);
	QQuickStyle::setStyle(QStringLiteral("TelemetryDark"));
	QQuickStyle::setFallbackStyle(QStringLiteral("Basic"));
	return run("Array panel", application.arguments().value(1), {
	    {"paths", paths},
	    {"steps", steps},
	    {"peak", peak},
	    {"at-the-cursor", atTheCursor},
	    {"kept", kept},
	    {"sight", sight},
	    {"paused", paused},
	    {"one-at-a-time", oneAtATime},
	    {"beside", beside},
	    {"words", words},
	    {"kinds", kinds},
	    {"chooser", chooser},
	    {"menus", menus},
	    {"programs-own", programsOwn},
	    {"look", look}});
}
