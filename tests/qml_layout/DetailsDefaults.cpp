// The device's defaults under Details' table (DF-1): the button, what stands
// beside it, Undo and the states, in a real QQuickWindow over the real provider
// of an in-process device. Every check says what it is about and goes on after
// a failure, so that one run over an older library names all it lacks. MIT.
#include "../support/DynamicFixture.hpp"
#include <Telemetry/UX/DynamicBatch.hpp>
#include <Telemetry/UX/DynamicWatchlist.hpp>
#include <Telemetry/UX/QmlTypes.hpp>
#include <Telemetry/UX/UndoHistory.hpp>
#include <QtCore/QDebug>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFile>
#include <QtCore/QTemporaryDir>
#include <QtGui/QGuiApplication>
#include <QtQml/QQmlApplicationEngine>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtQuickControls2/QQuickStyle>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>
#include <cmath>
#include <cstdio>
#include <functional>
#include <limits>
#include <optional>

namespace pump {
enum class Mode : std::uint8_t { Off, Manual, Auto };
// Twelve members, four of which declare a default.
struct Regulator {
	float Setpoint = 65;
	float Kp = 2.5f;
	float Ki = 0.4f;
	float Kd = 0;
	std::uint32_t SampleTime = 100;
	Mode mode = Mode::Auto;
	float OutputMin = 0;
	float OutputMax = 100;
	float Deadband = 0.5f;
	std::uint8_t Sensor = 2;
	bool Invert = false;
	bool Enabled = true;
};
struct Channel {
	float Gain = 1;
	float Offset = 0;
	bool Enabled = true;
};
// Numbers that are easily taken for others.
struct Odd {
	float Tenth = 0.1f;
	double Third = 1.0 / 3;
	float Nothing = std::numeric_limits<float>::quiet_NaN();
	float Zero = 0;
	Mode mode = Mode::Auto;
	std::array<std::uint16_t, 12> Points{1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
};
struct Move {
	float Target = 0;
	float Speed = 20;
	std::uint32_t Ramp = 150;
	bool Hold = true;
};
struct Trial {
	float Pressure = 0;
	std::uint32_t Duration = 30;
	std::uint8_t Samples = 16;
};
struct TrialResult {
	float Mean = 0;
	float Spread = 0;
};
} // namespace pump
template<>
struct telemetry::reflection::TypeReflection<pump::Regulator> {
	static constexpr auto limits = telemetry::memberLimits(
	    telemetry::unit("Setpoint", "°C"), telemetry::range("Setpoint", 5, 95), telemetry::range("Kp", 0, 100),
	    telemetry::range("Ki", 0, 100), telemetry::unit("SampleTime", "ms"), telemetry::range("SampleTime", 10, 5000),
	    telemetry::defaults("Kp", "Ki", "SampleTime", "mode"));
};
template<>
struct telemetry::reflection::TypeReflection<pump::Channel> {
	static constexpr auto limits =
	    telemetry::memberLimits(telemetry::range("Gain", 0, 10), telemetry::defaults("Gain", "Enabled"));
};
template<>
struct telemetry::reflection::TypeReflection<pump::Odd> {
	static constexpr auto limits = telemetry::memberLimits(telemetry::defaults());
};
template<>
struct telemetry::reflection::TypeReflection<pump::Move> {
	static constexpr auto limits = telemetry::memberLimits(
	    telemetry::unit("Target", "mm"), telemetry::range("Target", 0, 400), telemetry::unit("Speed", "mm/s"),
	    telemetry::range("Speed", 1, 80), telemetry::unit("Ramp", "ms"), telemetry::defaults("Speed", "Ramp", "Hold"));
};
template<>
struct telemetry::reflection::TypeReflection<pump::Trial> {
	static constexpr auto limits =
	    telemetry::memberLimits(telemetry::unit("Duration", "s"), telemetry::defaults("Duration", "Samples"));
};
namespace pump {
struct Device {
	std::uint32_t period = 200, uptime = 81234;
	float offset = -3;
	Regulator regulator{};
	std::array<Channel, 8> channels{};
	std::array<Channel, 200> table{};
	Odd odd{};
	unsigned writes = 0, commands = 0;
	Move moved{};
	std::uint32_t getPeriod() noexcept { return period; }
	telemetry::WriteResult setPeriod(const std::uint32_t& v) noexcept { ++writes; period = v; return telemetry::WriteResult::Applied; }
	std::uint32_t getUptime() noexcept { return uptime; }
	float getOffset() noexcept { return offset; }
	telemetry::WriteResult setOffset(const float& v) noexcept { ++writes; offset = v; return telemetry::WriteResult::Applied; }
	telemetry::WriteResult setTrim(const float& v) noexcept { ++writes; offset = v; return telemetry::WriteResult::Applied; }
	Regulator getRegulator() noexcept { return regulator; }
	telemetry::WriteResult setRegulator(const Regulator& v) noexcept { ++writes; regulator = v; return telemetry::WriteResult::Applied; }
	std::array<Channel, 8> getChannels() noexcept { return channels; }
	telemetry::WriteResult setChannels(const std::array<Channel, 8>& v) noexcept { ++writes; channels = v; return telemetry::WriteResult::Applied; }
	std::array<Channel, 200> getTable() noexcept { return table; }
	telemetry::WriteResult setTable(const std::array<Channel, 200>& v) noexcept { ++writes; table = v; return telemetry::WriteResult::Applied; }
	Odd getOdd() noexcept { return odd; }
	telemetry::WriteResult setOdd(const Odd& v) noexcept { ++writes; odd = v; return telemetry::WriteResult::Applied; }
	telemetry::CommandResult move(const Move& v) noexcept { ++commands; moved = v; return telemetry::CommandResult::Executed; }
	telemetry::ServiceResult<TrialResult> trial(const Trial& t) noexcept
	{
		return telemetry::ServiceResult<TrialResult>::success({t.Pressure, 0.02f});
	}
};
inline Device device;
inline constexpr telemetry::Model model{
    telemetry::group("settings",
                     telemetry::field<&Device::getPeriod, &Device::setPeriod>("SamplePeriod", device)
                         .range(10, 60000).unit("ms").step(10).defaultValue(500),
                     telemetry::field<&Device::getRegulator, &Device::setRegulator>("Regulator", device),
                     telemetry::field<&Device::getChannels, &Device::setChannels>("Channels", device),
                     telemetry::field<&Device::getOffset, &Device::setOffset>("Offset", device).range(-10, 10).unit("mV"),
                     telemetry::field<&Device::getUptime>("Uptime", device).unit("s").defaultValue(5),
                     telemetry::field<&Device::getTable, &Device::setTable>("Table", device),
                     telemetry::field<&Device::getOdd, &Device::setOdd>("Odd", device)),
    telemetry::group("control", telemetry::command<&Device::move>("Move", device),
                     telemetry::service<&Device::trial>("Trial", device))};
inline constexpr telemetry::descriptor::Descriptor descriptor{model};
inline constexpr auto descriptorBytes = telemetry::descriptor::packDescriptor<descriptor>();
} // namespace pump

// The library's friend that gives a provider its Batch and its Watchlist; this program links no connection.
namespace telemetry::ux {
class ConnectionViews {
public:
	static void give(DynamicConfiguratorProvider& provider, BatchSource source) { provider.setBatchSource(std::move(source)); }
	static void give(DynamicConfiguratorProvider& provider, WatchlistSource source) { provider.setWatchSource(std::move(source)); }
	static void poll(DynamicConfiguratorProvider& provider) { provider.pollWatch(); }
};
} // namespace telemetry::ux

using namespace dynamic_qml_fixture;
namespace ux = telemetry::ux;

namespace {
int asked = 0, failed = 0, complaints = 0;
#define EXPECT(what, ...) expect(bool(__VA_ARGS__), what, __LINE__)
void expect(bool value, const char* what, int line)
{
	++asked;
	if (value)
		return;
	++failed;
	std::fprintf(stderr, "FAILED (line %d): %s\n", line, what);
}
void same(const QString& got, const QString& wanted, const char* what, int line)
{
	expect(got == wanted, what, line);
	if (got != wanted)
		std::fprintf(stderr, "        got \"%s\"\n     wanted \"%s\"\n", qPrintable(got), qPrintable(wanted));
}
#define SAME(what, got, wanted) same(got, QStringLiteral(wanted), what, __LINE__)

QQuickItem* find(QQuickItem* root, const QString& name)
{
	if (!root || !root->isVisible())
		return nullptr;
	if (root->objectName() == name)
		return root;
	for (auto* child : root->childItems())
		if (auto* found = find(child, name))
			return found;
	return nullptr;
}

// One device, its provider and a window over it.
struct Stage {
	struct Peer : Harness {
		Peer() : Harness(pump::model.view(), pump::descriptorBytes)
		{
			binding->setSchemaSource([backing = storage.get()] { return backing->schema; });
		}
	} h;
	ux::UndoHistory history;
	Provider provider{h.binding.get()};
	QQmlApplicationEngine engine;
	QQuickWindow* window = nullptr;
	bool batch = false, watch = false;
	bool running = false;
	ux::BatchSource::Completion completion;

	explicit Stage(const char* view = "details") : batch(qstrcmp(view, "batch") == 0), watch(qstrcmp(view, "watch") == 0)
	{
		provider.setAllowMutations(true);
		provider.setHistory(&history);
		ux::BatchSource source;
		source.storage = h.storage;
		source.current = [] { return true; };
		source.busy = [this] { return running; };
		source.session = [] { return quint32(17); };
		source.schema = [b = h.storage.get()] { return b->schema; };
		source.capability = [] { return std::optional{ux::BatchSource::Limits{32, 4096, 65536}}; };
		source.submit = [this](std::span<const ux::BatchSource::Request>, ux::BatchSource::Completion done) {
			completion = std::move(done);
			running = true;
			return cl::Submission{cl::Status::Ok, {}};
		};
		ux::ConnectionViews::give(provider, std::move(source));
		// The Watchlist holds values and reads none, but where a check lets it.
		ux::WatchlistSource watched;
		watched.storage = h.storage;
		watched.current = [] { return true; };
		watched.busy = [] { return false; };
		watched.capability = [] { return std::optional{ux::WatchlistSource::Limits{32, 4096, 65536}}; };
		watched.schema = [b = h.storage.get()] { return b->schema; };
		watched.fieldBytes = [b = h.storage.get()](quint32 id) -> std::optional<unsigned> {
			const auto* field = b->schema.endpoint(telemetry::descriptor::Category::Field, id);
			const auto* type = field ? b->schema.type(field->typeId) : nullptr;
			return type && type->wireBytes <= 8 ? std::optional<unsigned>(type->wireBytes) : std::nullopt;
		};
		watched.readMany = [](std::span<const std::uint32_t>, ux::WatchlistSource::Completion) {
			return cl::Submission{cl::Status::Busy, {}};
		};
		watched.readField = [this](quint32 field, ux::WatchlistSource::Completion done) { return answer(field, {}, done); };
		watched.readMembers = [this](quint32 field, std::span<const std::uint32_t> leaves, ux::WatchlistSource::Completion done) {
			return answer(field, leaves, done);
		};
		ux::ConnectionViews::give(provider, std::move(watched));
		engine.setInitialProperties({{QStringLiteral("device"), QVariant::fromValue<QObject*>(&provider)},
		                             {QStringLiteral("view"), QString::fromLatin1(view)}});
		engine.load(QUrl(QStringLiteral("qrc:/DetailsDefaults.qml")));
		CHECK(!engine.rootObjects().isEmpty());
		window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
		CHECK(window && QTest::qWaitForWindowExposed(window));
		if (auto* open = find(window->contentItem(), QStringLiteral("batchToggle")))
			open->setProperty("checked", true);
	}
	// Every value read is 1.5; the leaves of a struct, else the whole Field.
	bool answers = false;
	cl::Submission answer(quint32 field, std::span<const std::uint32_t> leaves, const ux::WatchlistSource::Completion& done)
	{
		if (!answers)
			return {cl::Status::Busy, {}};
		ux::WatchlistCompletion result;
		result.native.value = 0;
		result.completed = ux::WatchTimestamp::now();
		const auto row = [&](quint32 leaf) {
			ux::WatchlistCompletion::Row out;
			const float number = 1.5f;
			out.id = field;
			out.leaf = leaf;
			out.itemStatus = out.valueStatus = 0;
			out.value.type = {7, ux::WatchScalar::F32, 4, false};
			CHECK(out.value.assign(reinterpret_cast<const std::byte*>(&number), 4));
			out.status = QStringLiteral("Ok");
			out.text = QStringLiteral("1.5");
			return out;
		};
		for (const auto leaf : leaves)
			result.members.push_back(row(leaf + 1));
		if (leaves.empty())
			result.rows[0] = row(0);
		result.count = leaves.empty() ? 1 : int(leaves.size());
		*done = std::move(result);
		return {cl::Status::Ok, {}};
	}
	void turn(int ms = 60)
	{
		QElapsedTimer t;
		t.start();
		do {
			QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
			QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		} while (t.elapsed() < ms);
	}
	void pump(int ms = 60)
	{
		turn(ms);
		h.pump();
		turn(ms);
	}
	// Picks it and lets its first read come.
	void pick(const char* name)
	{
		select(provider, name);
		pump();
		pump();
	}
	QQuickItem* panel()
	{
		return find(window->contentItem(), batch   ? QStringLiteral("batchItemPane")
		                                   : watch ? QStringLiteral("watch")
		                                           : QStringLiteral("details"));
	}
	QQuickItem* item(const char* name) { return find(panel(), QString::fromLatin1(name)); }
	QQuickItem* tree() { return item("valueTree"); }
	// The backend's answers, by name: an older library lacks one.
	ux::EndpointDetails* details() { return batch ? qobject_cast<ux::EndpointDetails*>(provider.batchItem()) : provider.details(); }
	QVariantMap said(const QString& row = {}) { return details()->defaultsUnder(row); }
	ValueModel* values() { return qobject_cast<ValueModel*>(details()->values()); }
	QString held(const char* path)
	{
		return values()->data(values()->indexOfPath(QString::fromLatin1(path)), ValueModel::EditorTextRole).toString();
	}
	bool type(const char* path, const char* text)
	{
		const bool taken = details()->setScalarText(values()->indexOfPath(QString::fromLatin1(path)), QString::fromLatin1(text));
		turn(20);
		return taken;
	}
	// The line, as a person has it.
	QString button()
	{
		auto* found = item("detailsDefaultsButton");
		return found ? found->property("text").toString() : QString{};
	}
	bool grey()
	{
		auto* found = item("detailsDefaultsButton");
		return found && !found->isEnabled();
	}
	bool ready()
	{
		auto* found = item("detailsDefaultsButton");
		return found && found->isEnabled();
	}
	QString note()
	{
		auto* found = item("defaultsNote");
		return found ? found->property("text").toString() : QString{};
	}
	// The note shows whole: not cut by "…", inside the pane.
	bool noteWhole()
	{
		auto* found = item("defaultsNote");
		return found && !found->property("truncated").toBool() &&
		       found->mapToScene(QPointF(found->width(), 0)).x() <= window->width();
	}
	QString tip()
	{
		auto* found = item("detailsDefaultsButton");
		return found ? found->property("tip").toString() : QString{};
	}
	void click(QQuickItem* on, QPointF at = {-1, -1})
	{
		if (!on)
			return;
		if (at.x() < 0)
			at = {on->width() / 2, on->height() / 2};
		QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, on->mapToScene(at).toPoint());
		turn(40);
	}
	void click(const char* name) { click(item(name)); }
	void key(Qt::Key key, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
	{
		QTest::keyClick(window, key, modifiers);
		turn(30);
	}
	void write(const char* text)
	{
		key(Qt::Key_A, Qt::ControlModifier);
		for (const char letter : QByteArray(text))
			QTest::keyClick(window, letter);
		turn(30);
	}
	void focus(const char* name)
	{
		if (auto* found = item(name))
			found->forceActiveFocus(Qt::TabFocusReason);
		turn(20);
	}
	QString focused() { return window->activeFocusItem() ? window->activeFocusItem()->objectName() : QString{}; }
	// The row of the table with this path.
	int row(const char* path)
	{
		int at = -1;
		QMetaObject::invokeMethod(tree(), "rowAtIndex", Q_RETURN_ARG(int, at),
		                          Q_ARG(QModelIndex, values()->indexOfPath(QString::fromUtf8(path))));
		return at;
	}
	QQuickItem* rowItem(const char* path)
	{
		QQuickItem* found = nullptr;
		QMetaObject::invokeMethod(tree(), "itemAtCell", Q_RETURN_ARG(QQuickItem*, found), Q_ARG(QPoint, QPoint(0, row(path))));
		return found;
	}
	bool call(const char* function, std::initializer_list<QVariant> arguments)
	{
		QVariant done;
		auto at = arguments.begin();
		const auto next = [&] { return *at++; };
		if (arguments.size() == 2) {
			const auto a = next(), b = next();
			QMetaObject::invokeMethod(window, function, Q_RETURN_ARG(QVariant, done), Q_ARG(QVariant, a), Q_ARG(QVariant, b));
		} else {
			const auto a = next(), b = next(), c = next();
			QMetaObject::invokeMethod(window, function, Q_RETURN_ARG(QVariant, done), Q_ARG(QVariant, a), Q_ARG(QVariant, b),
			                          Q_ARG(QVariant, c));
		}
		turn(40);
		return done.toBool();
	}
	bool begin(const char* path)
	{
		return call("begin", {QVariant::fromValue(panel()), QVariant::fromValue(tree()), row(path)});
	}
	// Under a value's cell, whatever it says there.
	QString caption(const char* path)
	{
		auto* found = find(rowItem(path), QStringLiteral("valueCaption"));
		return found ? found->property("text").toString() : QString{};
	}
	qreal sceneX(const char* name)
	{
		auto* found = item(name);
		return found ? found->mapToScene(QPointF{}).x() : -1;
	}
};

// Three of the regulator's four are away from their defaults.
void away()
{
	pump::device = {};
	pump::device.regulator.Setpoint = 58;
	pump::device.regulator.Kp = 4;
	pump::device.regulator.Ki = 0.1f;
	pump::device.regulator.mode = pump::Mode::Manual;
}

void oneValue()
{
	away();
	Stage s;
	select(s.provider, "SamplePeriod");
	EXPECT("the line is there from the first sight of the endpoint, before its read", s.item("detailsDefaultsButton"));
	s.turn(20);
	SAME("one value, not read: the default is on the screen", s.button(), "Reset to default (500 ms)");
	EXPECT("and nothing can be reset", s.grey());
	s.pump();
	s.pump();
	const auto left = s.sceneX("detailsDefaultsButton");
	for (const int width : {280, 360, 520, 900}) {
		s.window->resize(width, 480);
		s.turn(80);
		SAME("one value away, at every width", s.button(), "Reset to default (500 ms)");
		EXPECT("it can be pressed", s.ready());
		EXPECT("it stands at the title's left edge", s.sceneX("detailsDefaultsButton") == left);
		auto* button = s.item("detailsDefaultsButton");
		EXPECT("inside the pane", button && button->mapToScene(QPointF(button->width(), 0)).x() <= width);
	}
	s.window->resize(520, 480);
	s.turn(80);
	const auto read = s.sceneX("refreshButton");
	SAME("the tooltip says both and what sends it", s.tip(),
	     "SamplePeriod 200 ms, default 500 ms\nNothing is written until Apply.");
	s.click("detailsDefaultsButton");
	SAME("the press fills the draft", s.held(""), "500");
	EXPECT("and writes nothing", pump::device.writes == 0 && pump::device.period == 200 && s.h.storage->owner.pending() == 0);
	EXPECT("then the button is grey", s.grey());
	SAME("and says what was done", s.note(), "SamplePeriod reset");
	EXPECT("Undo is offered", s.item("defaultsUndo"));
	EXPECT("Read stands where it stood", s.sceneX("refreshButton") == read);
	s.click("defaultsUndo");
	SAME("Undo puts back the value read", s.held(""), "200");
	EXPECT("and the draft is gone with it", !s.provider.editing() && s.ready() && !s.item("defaultsUndo"));
	s.click("detailsDefaultsButton");
	s.provider.apply();
	s.turn(20);
	EXPECT("no Undo once it is being written", !s.item("defaultsUndo"));
	s.pump();
	EXPECT("Apply writes it, once", pump::device.writes == 1 && pump::device.period == 500);
	SAME("at its default the button is grey and says which", s.button(), "Reset to default (500 ms)");
	EXPECT("grey", s.grey());
	SAME("with the reason beside it", s.note(), "At its default");
	s.window->resize(280, 480);
	s.turn(80);
	EXPECT("which is whole at 280 px too", s.noteWhole() && s.note() == QStringLiteral("At its default"));
	pump::device.period = 5;
	s.provider.refresh();
	s.pump();
	s.window->resize(520, 480);
	s.turn(80);
	EXPECT("a value past its range is away like any other", s.ready());
}

void structure()
{
	away();
	Stage s;
	s.window->resize(560, 480);
	s.pick("Regulator");
	SAME("three of four are away", s.button(), "Reset 3 values to their defaults");
	SAME("and beside it what they become", s.note(), "Kp 2.5, Ki 0.4, mode Auto");
	EXPECT("whole", s.noteWhole());
	SAME("the tooltip has both values of each", s.tip(),
	     "Kp 4, default 2.5\nKi 0.1, default 0.4\nmode Manual (1), default Auto (2)\nNothing is written until Apply.");
	auto* button = s.item("detailsDefaultsButton");
	EXPECT("the button is under the table", button && s.tree() &&
	       std::abs(button->mapToScene(QPointF{}).y() - s.tree()->mapToScene(QPointF(0, s.tree()->height())).y() - 8) < 1.5);
	s.type("SampleTime", "250");
	SAME("a typed value counts", s.button(), "Reset 4 values to their defaults");
	SAME("with its unit, as in the table", s.note(), "Kp 2.5, Ki 0.4, SampleTime 100 ms, mode Auto");
	s.window->resize(430, 480);
	s.turn(80);
	SAME("what does not fit is counted", s.note(), "Kp 2.5, Ki 0.4 and 2 more");
	EXPECT("and never cut in a value", s.noteWhole());
	s.window->resize(280, 480);
	s.turn(80);
	SAME("at 280 px the button is whole", s.button(), "Reset 4 values to their defaults");
	EXPECT("there is no room beside it, and the tooltip has it all",
	       s.note().isEmpty() && s.tip().contains(QStringLiteral("SampleTime 250 ms, default 100 ms")));
	s.window->resize(560, 480);
	s.type("SampleTime", "100");
	s.type("Ki", "0.4");
	s.type("mode", "2");
	SAME("one of several says which and what", s.button(), "Reset Kp to default (2.5)");
	EXPECT("and needs nothing beside it", s.note().isEmpty());
	s.type("mode", "1");
	s.type("Ki", "0.1");

	// Setpoint declares no default, Kp was typed too.
	s.type("Setpoint", "61");
	s.type("Kp", "7");
	s.click("detailsDefaultsButton");
	EXPECT("the press fills the draft", s.held("Kp") == QStringLiteral("2.5") && s.held("Ki") == QStringLiteral("0.4") &&
	       s.held("mode") == QStringLiteral("2"));
	SAME("a value that declares no default keeps what was typed", s.held("Setpoint"), "61");
	EXPECT("nothing is written", pump::device.writes == 0 && s.h.storage->owner.pending() == 0);
	SAME("what was done is said", s.note(), "3 values reset");
	SAME("and what the button says while it has nothing to do", s.button(), "Reset values to their defaults");
	s.click("defaultsUndo");
	EXPECT("Undo puts back what was typed", s.held("Kp") == QStringLiteral("7") && s.held("Ki") == QStringLiteral("0.1") &&
	       s.held("mode") == QStringLiteral("1"));
	SAME("and leaves the other edits", s.held("Setpoint"), "61");
	EXPECT("Undo is gone", !s.item("defaultsUndo") && s.ready());
	s.click("detailsDefaultsButton");
	s.provider.apply();
	s.pump();
	const auto& now = pump::device.regulator;
	EXPECT("Apply writes the defaults and the typed value",
	       pump::device.writes == 1 && now.Kp == 2.5f && now.Ki == 0.4f && now.mode == pump::Mode::Auto && now.Setpoint == 61);
	EXPECT("and the rest as read", now.Kd == 0 && now.SampleTime == 100 && now.OutputMax == 100 && now.Deadband == 0.5f &&
	       now.Sensor == 2 && !now.Invert && now.Enabled);
	SAME("all in place", s.note(), "All 4 defaults are in place");
	EXPECT("the button is grey", s.grey());
	for (const int width : {280, 360, 900}) {
		s.window->resize(width, 480);
		s.turn(80);
		// In a wide face it may not be whole at 280 px even then; the button has given way to it by that time.
		EXPECT("the reason stands at every width, and the button gives way to it",
		       s.note() == QStringLiteral("All 4 defaults are in place") &&
		           (s.noteWhole() || (width == 280 && s.button() == QStringLiteral("Reset to defaults"))));
	}

	s.window->resize(560, 480);
	s.type("Kp", "4");
	EXPECT("Undo waits for a press", !s.item("defaultsUndo"));
	s.click("detailsDefaultsButton");
	SAME("one of several is named", s.note(), "Kp reset");
	s.type("Setpoint", "62");
	EXPECT("Undo goes with the next change", !s.item("defaultsUndo"));
	s.type("Kp", "4");
	s.click("detailsDefaultsButton");
	EXPECT("it is there", s.item("defaultsUndo"));
	s.click("cancelEditButton");
	EXPECT("and goes with Cancel", !s.item("defaultsUndo") && s.held("Kp") == QStringLiteral("2.5"));
	s.type("Kp", "4");
	s.click("detailsDefaultsButton");
	EXPECT("it is there again", s.item("defaultsUndo"));
	s.pick("SamplePeriod");
	s.pick("Regulator");
	EXPECT("and goes with another endpoint", !s.item("defaultsUndo"));
}

void absent()
{
	away();
	Stage s;
	s.pick("Offset");
	EXPECT("no default declared: no line", s.item("valueTree") && !s.item("detailsDefaultsButton"));
	s.pick("Uptime");
	EXPECT("read only: no line", s.item("valueTree") && !s.item("detailsDefaultsButton"));
	s.pick("Regulator");
	EXPECT("and back", s.item("detailsDefaultsButton"));
}

void greyStates()
{
	away();
	Stage s;
	s.window->resize(560, 480);
	select(s.provider, "Regulator");
	s.turn(20);
	const auto before = s.said();
	EXPECT("before the first read nothing is known to differ",
	       before.value(QStringLiteral("differing")).toInt() == 0 && before.value(QStringLiteral("declared")).toInt() == 4);
	EXPECT("and that is said", before.value(QStringLiteral("known"), true).toBool() == false);
	SAME("before the first read", s.button(), "Reset values to their defaults");
	EXPECT("grey, with a reason", s.grey() && !s.note().isEmpty());
	s.pump();
	s.pump();
	const auto y = [&] { auto* at = s.item("detailsDefaultsButton"); return at ? at->mapToScene(QPointF{}).y() : -1; };
	const auto at = y();
	EXPECT("read", s.ready());

	// A read of a moment changes nothing but the colour; a long one is said.
	QElapsedTimer busy;
	busy.start();
	s.provider.refresh();
	s.turn(20);
	EXPECT("busy: grey", s.grey());
	const auto words = s.note(), kept = s.button();
	// A computer that stood still for that long has said the reason already.
	if (busy.elapsed() < 350) {
		SAME("the words stay for a moment", words, "Kp 2.5, Ki 0.4, mode Auto");
		SAME("the button's too", kept, "Reset 3 values to their defaults");
	}
	s.turn(500);
	SAME("then the reason stands there", s.note(), "Reading…");
	s.pump();
	EXPECT("and all is as before", s.ready() && s.note() == QStringLiteral("Kp 2.5, Ki 0.4, mode Auto") && y() == at);

	s.provider.setAllowMutations(false);
	s.turn(40);
	EXPECT("changes off: grey", s.grey());
	SAME("the reason, and what differs", s.note(), "Changes are off · Kp 2.5, Ki 0.4, mode Auto");
	EXPECT("Undo of nothing is not offered", !s.item("defaultsUndo"));
	s.window->resize(280, 480);
	s.turn(80);
	EXPECT("at 280 px the reason still stands", s.noteWhole() && s.note() == QStringLiteral("Changes are off"));
	s.window->resize(560, 480);
	s.provider.setAllowMutations(true);
	s.turn(40);

	s.h.binding->retire();
	s.h.binding->poll();
	s.turn(60);
	EXPECT("the link dropped: grey, in its place", s.grey());
	SAME("with the reason", s.note(), "No connection");
}

void commandAndService()
{
	away();
	Stage s;
	s.pick("Move");
	s.type("Target", "120");
	EXPECT("a Command starts at its defaults", s.grey() && s.note() == QStringLiteral("All 3 defaults are in place"));
	s.type("Speed", "35");
	s.type("Ramp", "400");
	SAME("a Command's arguments", s.note(), "Speed 20 mm/s, Ramp 150 ms");
	EXPECT("what sends it", s.tip().endsWith(QStringLiteral("Nothing is sent until Execute.")));
	s.click("detailsDefaultsButton");
	EXPECT("filled, and not sent", s.held("Speed") == QStringLiteral("20") && s.held("Ramp") == QStringLiteral("150") &&
	       s.held("Target") == QStringLiteral("120") && pump::device.commands == 0);
	s.click("defaultsUndo");
	EXPECT("a Command has no Cancel, and Undo", s.held("Speed") == QStringLiteral("35") && s.held("Ramp") == QStringLiteral("400"));
	s.click("detailsDefaultsButton");
	s.provider.executeCommand();
	s.pump();
	EXPECT("Execute sends them, and Undo is gone", pump::device.commands == 1 && pump::device.moved.Speed == 20 &&
	       pump::device.moved.Target == 120 && !s.item("defaultsUndo"));

	s.pick("Trial");
	s.type("Duration", "90");
	SAME("a Service's request", s.button(), "Reset Duration to default (30 s)");
	EXPECT("what sends it", s.tip().endsWith(QStringLiteral("Nothing is sent until Call.")));
	auto* button = s.item("detailsDefaultsButton");
	auto* response = s.item("responseTableHeader");
	EXPECT("the line belongs to the request", button && response &&
	       button->mapToScene(QPointF(0, button->height())).y() <= response->mapToScene(QPointF{}).y());
	// The order of Tab: the table, the button, Undo, the response.
	s.provider.callService();
	s.pump();
	s.type("Duration", "90");
	s.focus("valueTree");
	s.key(Qt::Key_Tab);
	SAME("Tab: the table, then the button", s.focused(), "detailsDefaultsButton");
	s.key(Qt::Key_Space);
	SAME("a press by key", s.held("Duration"), "30");
	SAME("gives the focus to the table", s.focused(), "valueTree");
	s.key(Qt::Key_Tab);
	SAME("Tab: past the grey button to Undo", s.focused(), "defaultsUndo");
	s.key(Qt::Key_Tab);
	EXPECT("Tab: and to the response's heading", s.focused() == QStringLiteral("detailColumnHeader") &&
	       s.item("responseTableHeader")->isAncestorOf(s.window->activeFocusItem()));
	s.focus("defaultsUndo");
	s.key(Qt::Key_Space);
	EXPECT("Undo by key, and the table has the focus", s.held("Duration") == QStringLiteral("90") &&
	       s.focused() == QStringLiteral("valueTree"));
}

void focusByKey()
{
	away();
	Stage s;
	s.pick("Regulator");
	s.focus("detailsDefaultsButton");
	s.key(Qt::Key_Return);
	SAME("Enter presses it as Space does", s.held("Kp"), "2.5");
	SAME("the focus goes to the table's row", s.focused(), "valueTree");
	s.key(Qt::Key_Return);
	s.key(Qt::Key_Return);
	EXPECT("a second Enter writes nothing", pump::device.writes == 0 && s.h.storage->owner.pending() == 0);
	s.key(Qt::Key_Escape);
	const auto refusal = s.panel()->property("undoRefusal").toString();
	SAME("Ctrl+Z over a draft says that nothing is written", refusal,
	     "Nothing is written yet. Cancel puts back the values read.");
	s.focus("defaultsUndo");
	s.key(Qt::Key_Enter);
	SAME("and Undo", s.held("Kp"), "4");
	s.type("Setpoint", "60");
	s.focus("detailsDefaultsButton");
	s.key(Qt::Key_Return, Qt::ControlModifier);
	s.pump();
	EXPECT("Ctrl+Enter there applies the draft as it is", pump::device.writes == 1 && pump::device.regulator.Setpoint == 60 &&
	       pump::device.regulator.Kp == 4);
}

// An open editor has a line of its own under it, which goes when it closes.
void overAnEditor()
{
	away();
	Stage s;
	s.window->resize(560, 480);
	s.pick("Regulator");
	EXPECT("Kp takes text", s.begin("Kp"));
	EXPECT("and says its range under it", s.caption("Kp").contains(QStringLiteral("Range 0 to 100")));
	s.click("detailsDefaultsButton");
	EXPECT("a click on the button is not lost when the editor above it closes",
	       s.held("Kp") == QStringLiteral("2.5") && s.held("Ki") == QStringLiteral("0.4"));
	EXPECT("the editor is closed", !s.rowItem("Kp")->property("valueItem").value<QObject*>()->property("open").toBool());
	EXPECT("Kd takes text", s.begin("Kd"));
	s.click("defaultsUndo");
	EXPECT("nor on Undo", s.held("Kp") == QStringLiteral("4") && s.held("Ki") == QStringLiteral("0.1"));

	// A text past the range is refused before the draft has it, so Undo stays; and
	// what was refused is about a value that Undo then changes. The draft holds more
	// than the defaults here, or it would end with Undo and its rows be made anew.
	EXPECT("Ki takes text", s.begin("Ki"));
	s.write("0.3");
	s.key(Qt::Key_Tab);
	s.key(Qt::Key_Escape);
	s.click("detailsDefaultsButton");
	EXPECT("Kp after the press", s.begin("Kp"));
	s.write("-5");
	s.key(Qt::Key_Tab);
	s.key(Qt::Key_Escape);
	EXPECT("refused, with Undo still there", s.caption("Kp").startsWith(QStringLiteral("Not changed: “-5”")) && s.item("defaultsUndo"));
	s.click("defaultsUndo");
	EXPECT("Undo has given the values from before", s.held("Kp") == QStringLiteral("4") && s.held("Ki") == QStringLiteral("0.3"));
	SAME("and the words about the other are gone", s.caption("Kp"), "");
	s.click("cancelEditButton");

	// What was refused is about a value that is gone once it has its default.
	EXPECT("Kp again", s.begin("Kp"));
	s.write("999");
	s.key(Qt::Key_Tab);
	s.key(Qt::Key_Escape);
	EXPECT("a refused text is said under its value", s.caption("Kp").startsWith(QStringLiteral("Not changed: “999”")));
	s.click("detailsDefaultsButton");
	EXPECT("the value has its default", s.held("Kp") == QStringLiteral("2.5"));
	SAME("and the refusal is gone", s.caption("Kp"), "");
	s.click("cancelEditButton");
	EXPECT("Kp once more", s.begin("Kp"));
	s.write("999");
	s.click("detailsDefaultsButton");
	EXPECT("refused as the button is pressed", s.held("Kp") == QStringLiteral("2.5") && s.caption("Kp").isEmpty() &&
	       pump::device.writes == 0);
}

// An item of a row's menu, by name; null while the menu does not have it.
QQuickItem* menuItem(QObject* panel, const char* menuName, const char* name)
{
	auto* menu = panel ? panel->findChild<QObject*>(QString::fromLatin1(menuName)) : nullptr;
	for (int i = 0; menu && i < menu->property("count").toInt(); ++i) {
		QQuickItem* item = nullptr;
		QMetaObject::invokeMethod(menu, "itemAt", Q_RETURN_ARG(QQuickItem*, item), Q_ARG(int, i));
		if (item && item->objectName() == QLatin1String(name) && item->property("offered").toBool())
			return item;
	}
	return nullptr;
}

void menu()
{
	away();
	Stage s;
	s.window->resize(560, 480);
	select(s.provider, "Regulator");
	s.turn(40);
	const auto openAt = [&](int at) {
		return s.call("openMenu", {QVariant::fromValue(s.panel()), QVariant::fromValue(s.tree()), at});
	};
	const auto choose = [&](const char* name) {
		auto* found = menuItem(s.panel(), "detailsRowMenu", name);
		const bool able = found && found->isEnabled();
		if (able)
			QMetaObject::invokeMethod(found, "clicked");
		if (auto* menu = s.panel()->findChild<QObject*>(QStringLiteral("detailsRowMenu")))
			QMetaObject::invokeMethod(menu, "close");
		s.turn(120);
		return able;
	};
	EXPECT("before the first read the root's menu", openAt(0));
	EXPECT("offers nothing it cannot do", !choose("detailsResetDefaults"));
	s.pump();
	s.pump();
	EXPECT("the row's menu", openAt(s.row("Kp")));
	choose("detailsResetDefault");
	EXPECT("resets the one value", s.held("Kp") == QStringLiteral("2.5") && s.held("Ki") == QStringLiteral("0.1"));
	SAME("and the line says it, with its Undo", s.note(), "Kp reset");
	EXPECT("Undo", s.item("defaultsUndo"));
	s.click("defaultsUndo");
	SAME("which takes it back", s.held("Kp"), "4");
	EXPECT("the root's menu", openAt(0));
	choose("detailsResetDefaults");
	EXPECT("resets all, as the button does", s.held("Kp") == QStringLiteral("2.5") && s.held("mode") == QStringLiteral("2") &&
	       s.note() == QStringLiteral("3 values reset"));
}

// A table longer than its pane: the line waits at the pane's lower edge.
void waiting()
{
	away();
	pump::device.channels[0].Gain = 1.25f;
	pump::device.channels[3].Gain = 0.98f;
	pump::device.channels[3].Enabled = false;
	Stage s;
	s.window->resize(560, 300);
	s.pick("Channels");
	QMetaObject::invokeMethod(s.panel(), "expandUnder", Q_ARG(QVariant, QVariant::fromValue(s.tree())), Q_ARG(QVariant, 0));
	s.turn(200);
	SAME("an element is named by its index", s.note(), "[0].Gain 1, [3].Gain 1, [3].Enabled true");
	auto* scroll = s.item("endpointBodyScroll");
	EXPECT("the table is longer than its pane", scroll && scroll->property("contentHeight").toReal() > 500);
	if (!scroll)
		return;
	const auto end = scroll->property("contentHeight").toReal() - scroll->height();
	const auto bounds = [&] {
		auto* at = s.item("detailsDefaultsButton");
		return at ? at->mapRectToScene(QRectF(0, 0, at->width(), at->height())) : QRectF{};
	};
	for (const qreal part : {0.0, 0.3, 0.7, 1.0}) {
		scroll->setProperty("contentY", end * part);
		s.turn(60);
		EXPECT("the button is in sight at every scroll place", bounds().height() > 0 && bounds().top() >= 0 && bounds().bottom() <= 300);
	}
	scroll->setProperty("contentY", 0);
	s.turn(60);
	const auto top = bounds().top();
	// The row made current is whole above the line.
	for (const char* path : {"[2].Offset", "[5].Gain", "[7].Enabled"}) {
		QMetaObject::invokeMethod(s.panel(), "setCurrentRow", Q_ARG(QVariant, QVariant::fromValue(s.tree())), Q_ARG(QVariant, s.row(path)));
		s.turn(60);
		auto* row = s.rowItem(path);
		EXPECT("a row made current stands above the line", row && bounds().height() > 0 &&
		       row->mapToScene(QPointF(0, row->height())).y() <= bounds().top());
	}
	scroll->setProperty("contentY", 0);
	QMetaObject::invokeMethod(s.panel(), "setCurrentRow", Q_ARG(QVariant, QVariant::fromValue(s.tree())), Q_ARG(QVariant, 0));
	s.turn(60);
	scroll->setProperty("contentY", 0);
	s.turn(60);
	// The rows under the line do not answer the pointer.
	const auto rows = s.tree()->property("currentRow").toInt();
	QTest::mouseMove(s.window, QPoint(8, int(top) - 60));
	s.turn(30);
	QTest::mouseMove(s.window, QPoint(8, int(top) + 12));
	s.turn(30);
	int hovered = 0;
	std::function<void(QQuickItem*)> count = [&](QQuickItem* at) {
		if (!at->isVisible())
			return;
		if (at->objectName() == QStringLiteral("valueRow") && at->property("hovered").toBool())
			++hovered;
		for (auto* child : at->childItems())
			count(child);
	};
	count(s.tree());
	EXPECT("no row under the line is hovered", bounds().height() > 0 && hovered == 0);
	QTest::mouseClick(s.window, Qt::LeftButton, Qt::NoModifier, QPoint(560 - 40, int(top) + 12));
	s.turn(40);
	EXPECT("nor selected by a click on the line", s.tree()->property("currentRow").toInt() == rows);
	s.window->resize(560, 200);
	s.turn(80);
	scroll->setProperty("contentY", 0);
	s.turn(60);
	EXPECT("in a low pane it stays under the table", bounds().height() > 0 && bounds().top() > 200);
	s.focus("detailsDefaultsButton");
	EXPECT("and comes into sight when the keys reach it", bounds().height() > 0 && bounds().bottom() <= 200);
	s.window->resize(560, 300);
	s.click("detailsDefaultsButton");
	EXPECT("and it works there", s.held("[3].Gain") == QStringLiteral("1") && s.held("[3].Enabled") == QStringLiteral("true"));
}

void numbers()
{
	away();
	Stage s;
	s.pick("Odd");
	const auto differing = [&](const QString& row = {}) { return s.said(row).value(QStringLiteral("differing")).toInt(); };
	std::printf("Odd: %d declared\n", s.said().value(QStringLiteral("declared")).toInt());
	EXPECT("each element of an array of numbers counts", s.said().value(QStringLiteral("declared")).toInt() == 17);
	EXPECT("0.1 of an f32 is the 0.1 it declares, a third is itself and NaN is NaN", differing() == 0);
	pump::device.odd.Tenth = std::nextafter(0.1f, 1.0f);
	pump::device.odd.Zero = -0.0f;
	pump::device.odd.mode = static_cast<pump::Mode>(9);
	pump::device.odd.Points[9] = 77;
	s.provider.refresh();
	s.pump();
	EXPECT("the next number is another", differing(QStringLiteral("Tenth")) == 1);
	EXPECT("-0 is not 0", differing(QStringLiteral("Zero")) == 1);
	EXPECT("a state nobody knows is away", differing(QStringLiteral("mode")) == 1);
	EXPECT("one element", differing(QStringLiteral("Points")) == 1);
	EXPECT("and nothing else", differing() == 4);
	s.window->resize(900, 480);
	s.turn(80);
	SAME("said so", s.note(), "Tenth 0.1, Zero 0, mode Auto, Points[9] 10");
	// A refusal under a grid's row goes with its element.
	QMetaObject::invokeMethod(s.panel(), "expandUnder", Q_ARG(QVariant, QVariant::fromValue(s.tree())), Q_ARG(QVariant, 0));
	s.turn(200);
	const int grid = s.row("Points[8…11]");
	EXPECT("the element's cell", grid >= 0 && s.call("beginCell", {QVariant::fromValue(s.tree()), grid, 1}));
	s.write("99999");
	s.key(Qt::Key_Tab);
	s.key(Qt::Key_Escape);
	const auto refused = [&] {
		QQuickItem* row = nullptr;
		QMetaObject::invokeMethod(s.tree(), "itemAtCell", Q_RETURN_ARG(QQuickItem*, row), Q_ARG(QPoint, QPoint(0, grid)));
		auto* cells = row ? row->property("gridItem").value<QObject*>() : nullptr;
		return cells ? cells->property("refusal").toString() : QString{};
	};
	EXPECT("a refused text is said under the grid", refused().startsWith(QStringLiteral("[9] not changed")));
	s.click("detailsDefaultsButton");
	EXPECT("all have their defaults", differing() == 0 && s.held("Points[9]") == QStringLiteral("10") &&
	       s.held("Zero") == QStringLiteral("0"));
	SAME("and the refusal is gone", refused(), "");
}

void twoHundred()
{
	away();
	for (auto& each : pump::device.table)
		each.Gain = 2;
	Stage s;
	s.window->resize(560, 480);
	s.pick("Table");
	EXPECT("200 values", s.button() == QStringLiteral("Reset 200 values to their defaults"));
	EXPECT("the first of them, and how many more", s.note().startsWith(QStringLiteral("[0].Gain 1, [1].Gain 1")) &&
	       s.note().endsWith(QStringLiteral(" more")) && s.noteWhole());
	EXPECT("the tooltip stays readable", s.tip().count(QLatin1Char('\n')) <= 22 && s.tip().contains(QStringLiteral("and 180 more")));
	QSignalSpy told(&s.provider, &Provider::stateChanged);
	QElapsedTimer t;
	t.start();
	const int set = s.provider.resetDefaultsUnder(QString());
	const auto took = double(t.nsecsElapsed()) / 1e6;
	std::printf("200 values reset in %.1f ms, %d notices\n", took, int(told.size()));
	EXPECT("one press is told once", set == 200 && told.size() == 1);
	// Well under a tenth of a second on a desk computer; a build with checks of memory takes its time.
	EXPECT("and is no wait", took < 2000);
	t.restart();
	(void)s.said();
	std::printf("200 of 400 defaults counted in %.2f ms\n", double(t.nsecsElapsed()) / 1e6);
	int back = 0;
	QMetaObject::invokeMethod(s.details(), "takeBackDefaults", Q_RETURN_ARG(int, back));
	EXPECT("and taken back once", back == 200 && told.size() == 2 && s.held("[199].Gain") == QStringLiteral("2"));
}

// The Watchlist's "Add N defaults to the Batch": a value inside a struct is
// written with the whole Field, so those are refused in words.
void inTheWatchlist()
{
	away();
	Stage s{"watch"};
	s.window->resize(700, 480);
	s.pick("SamplePeriod");
	const auto added = s.provider.addWatchPaths({QStringLiteral("settings/SamplePeriod"), QStringLiteral("settings/Regulator.Kp"),
	                                             QStringLiteral("settings/Regulator.Ki"), QStringLiteral("settings/Offset")});
	EXPECT("four values watched", s.provider.watchCount() == 4);
	if (s.provider.watchCount() != 4)
		std::fprintf(stderr, "        %s\n", qPrintable(QDebug::toString(added)));
	s.turn(200);
	const auto menuOf = [&](int first, int count) {
		QVariant done;
		QMetaObject::invokeMethod(s.window, "openWatchMenu", Q_RETURN_ARG(QVariant, done),
		                          Q_ARG(QVariant, QVariant::fromValue(s.panel())),
		                          Q_ARG(QVariant, QVariant::fromValue(s.item("watchlistView"))), Q_ARG(QVariant, first),
		                          Q_ARG(QVariant, count));
		s.turn(40);
		return menuItem(s.panel(), "watchRowMenu", "watchRowWriteDefault");
	};
	const auto close = [&] {
		QMetaObject::invokeMethod(s.panel()->findChild<QObject*>(QStringLiteral("watchRowMenu")), "close");
		s.turn(120);
	};
	auto* item = menuOf(1, 3);
	EXPECT("members of a struct: the item is there, grey", item && !item->isEnabled());
	SAME("and says why", item ? item->property("text").toString() : QString{},
	     "Add 2 defaults to the Batch\ta struct is written whole");
	QString why;
	QMetaObject::invokeMethod(s.provider.watch()->limits(), "defaultsRefusal", Q_RETURN_ARG(QString, why),
	                          Q_ARG(QVariantList, QVariantList({0, 1, 2, 3})));
	SAME("in a sentence", why,
	     "settings/Regulator is written whole: the Batch would write zero over its other values. Reset it in Details.");
	close();
	// What the Batch itself says of such a line: it never took one.
	const auto refused = s.provider.addBatchPaths({QStringLiteral("settings/Regulator.Kp = 2.5")});
	EXPECT("the Batch refuses a member by itself", refused.value(QStringLiteral("status")) == QStringLiteral("refused") &&
	       s.provider.batchCount() == 0);
	item = menuOf(0, 1);
	close();
	const auto lines = s.provider.watchDefaultLines({0});
	EXPECT("a value that is the whole Field is taken", lines.size() == 1 &&
	       s.provider.addBatchPaths(lines).value(QStringLiteral("status")) == QStringLiteral("ok") && s.provider.batchCount() == 1);
}

// A parameter set's "Add N saved values to the Batch", of a selection and of
// all that differ: the same, for the same reason.
void savedInTheWatchlist()
{
	away();
	Stage s{"watch"};
	s.window->resize(700, 480);
	s.pick("SamplePeriod");
	s.provider.addWatchPaths({QStringLiteral("settings/Offset"), QStringLiteral("settings/Regulator.Kp"),
	                          QStringLiteral("settings/Regulator.Ki"), QStringLiteral("settings/Regulator.Kd")});
	EXPECT("four values watched", s.provider.watchCount() == 4);
	s.answers = true;
	s.provider.setWatchIndividual(true);
	s.provider.refreshWatch();
	for (int i = 0; i < 40 && s.provider.watchSetEntry(0).isEmpty() &&
	                s.provider.watchlist()->index(3, 0).data(ux::WatchlistModel::StatusRole).toString() != QStringLiteral("Ok"); ++i) {
		ux::ConnectionViews::poll(s.provider);
		s.turn(20);
	}
	QTemporaryDir folder;
	const auto file = folder.filePath(QStringLiteral("saved.params"));
	{
		QFile out(file);
		CHECK(out.open(QIODevice::WriteOnly));
		out.write("settings/Offset = 7\nsettings/Regulator.Kp = 2.5\nsettings/Regulator.Ki = 0.4\nsettings/Regulator.Kd = 1.5\n");
	}
	CHECK(s.provider.loadWatchSet(QUrl::fromLocalFile(file)).value(QStringLiteral("status")) == QStringLiteral("ok"));
	s.turn(120);
	const auto differs = [&](int row) { return s.provider.watchSetEntry(row).value(QStringLiteral("differs")).toBool(); };
	EXPECT("three of them are not as saved", differs(0) && differs(1) && differs(2) && !differs(3));
	const auto open = [&](int first, int count) {
		QVariant done;
		QMetaObject::invokeMethod(s.window, "openWatchMenu", Q_RETURN_ARG(QVariant, done),
		                          Q_ARG(QVariant, QVariant::fromValue(s.panel())),
		                          Q_ARG(QVariant, QVariant::fromValue(s.item("watchlistView"))), Q_ARG(QVariant, first),
		                          Q_ARG(QVariant, count));
		s.turn(40);
		return menuItem(s.panel(), "watchRowMenu", "watchRowWriteSaved");
	};
	const auto close = [&](const char* name) {
		QMetaObject::invokeMethod(s.panel()->findChild<QObject*>(QString::fromLatin1(name)), "close");
		s.turn(120);
	};
	auto* item = open(1, 3);
	EXPECT("members of a struct: the item is there, grey", item && !item->isEnabled());
	SAME("and says why", item ? item->property("text").toString() : QString{},
	     "Add 2 saved values to the Batch\ta struct is written whole");
	QString why;
	QMetaObject::invokeMethod(s.provider.watch()->sets(), "savedRefusal", Q_RETURN_ARG(QString, why),
	                          Q_ARG(QVariantList, QVariantList({0, 1, 2, 3})));
	SAME("in a sentence", why,
	     "settings/Regulator is written whole: the Batch would write zero over its other values. Write each saved value from its "
	     "row's menu.");
	why = QStringLiteral("not asked");
	QMetaObject::invokeMethod(s.provider.watch()->sets(), "savedRefusal", Q_RETURN_ARG(QString, why),
	                          Q_ARG(QVariantList, QVariantList({0, 3})));
	SAME("nothing against a whole Field, nor one that is as saved", why, "");
	close("watchRowMenu");
	// "Add the 3 saved values that differ", of the whole list.
	const auto all = [&] {
		auto* menu = s.panel()->findChild<QObject*>(QStringLiteral("watchMoreMenu"));
		QMetaObject::invokeMethod(menu, "open");
		s.turn(60);
		QQuickItem* found = nullptr;
		for (int i = 0; menu && !found && i < menu->property("count").toInt(); ++i) {
			QQuickItem* at = nullptr;
			QMetaObject::invokeMethod(menu, "itemAt", Q_RETURN_ARG(QQuickItem*, at), Q_ARG(int, i));
			if (at && at->objectName() == QLatin1String("watchSetBatch"))
				found = at;
		}
		return found;
	};
	item = all();
	EXPECT("the whole list's item is grey", item && !item->isEnabled());
	SAME("and says why too", item ? item->property("text").toString() : QString{},
	     "Add the 3 saved values that differ to the Batch\ta struct is written whole");
	close("watchMoreMenu");
	const auto add = [&](const QVariantList& rows) {
		QMetaObject::invokeMethod(s.panel(), "batchDifferences", Q_ARG(QVariant, QVariant(rows)));
		s.turn(40);
		return s.provider.batchLines();
	};
	EXPECT("nothing is added", add({0, 1, 2, 3}).isEmpty());
	EXPECT("a whole Field is", add({0, 3}) == QStringList{QStringLiteral("settings/Offset = 7")});
	s.provider.removeWatch(1);
	s.provider.removeWatch(1);
	s.turn(60);
	item = all();
	EXPECT("without the struct the item can be taken", item && item->isEnabled());
	SAME("and says no more", item ? item->property("text").toString() : QString{}, "Add the 1 saved values that differ to the Batch");
	close("watchMoreMenu");
}

void inTheBatch()
{
	away();
	Stage s{"batch"};
	s.window->resize(1600, 480);
	s.pick("SamplePeriod");
	EXPECT("a read and a Command", s.provider.addBatchPaths({QStringLiteral("settings/Regulator")}).value(QStringLiteral("status")) ==
	       QStringLiteral("ok"));
	s.pump();
	EXPECT("a read item has no line", s.panel() && !s.item("detailsDefaultsButton"));
	const auto put = s.provider.addBatchPaths({QStringLiteral("control/Move Target=120 Speed=35 Ramp=400 Hold=true")});
	EXPECT("added", put.value(QStringLiteral("status")) == QStringLiteral("ok"));
	s.pump();
	SAME("a Command's item", s.button(), "Reset 2 values to their defaults");
	EXPECT("what sends it", s.tip().endsWith(QStringLiteral("Sent only when the Batch is executed.")));
	const int steps = s.history.count();
	s.click("detailsDefaultsButton");
	EXPECT("one step of its history", s.history.count() == steps + 1 && s.held("Speed") == QStringLiteral("20"));
	EXPECT("Undo stands beside it", s.item("defaultsUndo"));
	s.click("defaultsUndo");
	EXPECT("and takes that step", s.held("Speed") == QStringLiteral("35") && s.history.canRedo());
	s.click("detailsDefaultsButton");
	EXPECT("Ctrl+Z takes it as well", s.history.undo());
	s.turn(40);
	EXPECT("and the link goes with it", s.held("Speed") == QStringLiteral("35") && !s.item("defaultsUndo") && s.ready());
	s.click("detailsDefaultsButton");
	EXPECT("offered", s.item("defaultsUndo"));
	s.provider.duplicateBatch(0);
	s.turn(60);
	s.provider.selectBatch(2);
	s.turn(60);
	EXPECT("not once another step was made", !s.item("defaultsUndo"));
	s.type("Speed", "35");
	s.type("Ramp", "400");
	s.provider.setAllowMutations(false);
	s.turn(40);
	SAME("changes off", s.note(), "Changes are off · Speed 20 mm/s, Ramp 150 ms");
	s.provider.setAllowMutations(true);
	s.turn(40);
	EXPECT("ready", s.ready());
	EXPECT("the Batch runs", s.provider.executeBatch());
	s.turn(500);
	EXPECT("grey while it runs", s.grey());
	SAME("and why", s.note(), "The Batch is running");
	EXPECT("never that all is in place", s.said().value(QStringLiteral("known"), true).toBool() == false);
}
} // namespace

int main(int argc, char** argv)
{
	QGuiApplication application(argc, argv);
	QQuickStyle::setStyle(QStringLiteral("Basic"));
	ux::registerQmlTypes();
	qInstallMessageHandler([](QtMsgType type, const QMessageLogContext&, const QString& message) {
		if (type == QtWarningMsg || type == QtCriticalMsg || type == QtFatalMsg)
			++complaints;
		std::fprintf(stderr, "%s\n", qPrintable(message));
	});
	const std::pair<const char*, void (*)()> parts[] = {
	    {"one value", oneValue}, {"structure", structure}, {"absent", absent}, {"grey", greyStates},
	    {"command and service", commandAndService}, {"focus", focusByKey}, {"over an editor", overAnEditor}, {"menu", menu},
	    {"waiting", waiting}, {"numbers", numbers}, {"two hundred", twoHundred}, {"watchlist", inTheWatchlist},
	    {"saved values", savedInTheWatchlist}, {"batch", inTheBatch}};
	const auto only = argc > 2 ? QString::fromLocal8Bit(argv[2]) : QString{};
	for (const auto& [name, part] : parts) {
		if (!only.isEmpty() && only != QLatin1String(name))
			continue;
		const int before = failed;
		std::fprintf(stderr, "== %s\n", name);
		part();
		std::printf("%s: %s\n", name, failed == before ? "ok" : "FAILED");
	}
	std::printf("Details defaults checks=%d failures=%d warnings=%d\n", asked, failed, complaints);
	std::fflush(stdout);
	return failed == 0 && complaints == 0 ? 0 : 1;
}
