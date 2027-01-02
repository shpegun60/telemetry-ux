// A window with Details and the Batch over a real device in this process, whose link a check cuts, before it or in the
// middle of its work: for what is kept then (KeptDetails.cpp) and what is said of what was not answered
// (Unanswered.cpp). MIT.
#ifndef TELEMETRY_TESTS_KEPT_BENCH_HPP
#define TELEMETRY_TESTS_KEPT_BENCH_HPP
#pragma once
#include <Telemetry/TelemetrySession.hpp>
#include <Telemetry/UX/DynamicModels.hpp>
#include <integration/qt/DeviceListener.hpp>
#include <integration/tcp/DeviceServer.hpp>
#include <integration/telemetry/v3/IdentityFile.hpp>
#include <telemetry/Telemetry.hpp>
#include "PanelChecks.hpp"
#include <QtCore/QPointer>
#include <QtCore/QRegularExpression>
#include <QtGui/QGuiApplication>
#include <QtGui/QStyleHints>
#include <QtQml/QQmlApplicationEngine>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtQuickControls2/QQuickStyle>
#include <QtTest/QTest>
#include <array>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <vector>

namespace ux = telemetry::ux;
namespace qt = telemetry::integration::qt;
namespace tcp = telemetry::integration::tcp;

using namespace checks;

namespace {
// ---- The device ----
enum class Mode : std::uint8_t { Idle, Run };
struct Config {
	float gain = 1.5F;
	bool enabled = true;
	Mode mode = Mode::Idle;
};
struct Start {
	float rate = 0;
	std::uint8_t times = 0;
};
struct Sum {
	float value = 0, factor = 0;
};
struct Inner {
	float gain = 0;
};
struct Load {
	Inner inner;
	std::array<float, 20> samples{};
	std::uint32_t last = 0;
};
struct Answer {
	float result = 0;
};
std::uint32_t setpoint = 1000;
Config config{};
unsigned reads = 0, writes = 0, starts = 0, calls = 0;
float startedAt = 0;
// Told in the middle of the device's work, before its answer: one that ends
// the connection leaves an operation done and never answered.
std::function<void()> onRead, onWrite, onCall;

void told(const std::function<void()>& what)
{
	if (const auto one = what)
		one();
}
std::uint32_t getSetpoint() noexcept
{
	++reads;
	told(onRead);
	return setpoint;
}
telemetry::WriteResult setSetpoint(const std::uint32_t& value) noexcept
{
	++writes;
	const bool taken = value != 7777; // for a reason it does not declare
	if (taken)
		setpoint = value;
	told(onWrite);
	return taken ? telemetry::WriteResult::Applied : telemetry::WriteResult::InvalidValue;
}
Config getConfig() noexcept
{
	++reads;
	told(onRead);
	return config;
}
telemetry::WriteResult setConfig(const Config& value) noexcept
{
	++writes;
	config = value;
	told(onWrite);
	return telemetry::WriteResult::Applied;
}
std::array<std::uint16_t, 10> steps{};
std::array<std::uint16_t, 10> getSteps() noexcept { return steps; }
telemetry::WriteResult setSteps(const std::array<std::uint16_t, 10>& value) noexcept
{
	steps = value;
	return telemetry::WriteResult::Applied;
}
telemetry::CommandResult start(const Start& how) noexcept
{
	++starts;
	startedAt = how.rate;
	told(onCall);
	return telemetry::CommandResult::Executed;
}
telemetry::CommandResult load(const Load&) noexcept { return telemetry::CommandResult::Executed; }
// More Commands than a question names one by one.
unsigned others = 0;
template<int>
telemetry::CommandResult other() noexcept
{
	++others;
	told(onCall);
	return telemetry::CommandResult::Executed;
}
// Its answer is none: the router says "internal error" of what has run.
unsigned strays = 0;
telemetry::CommandResult stray() noexcept
{
	++strays;
	return static_cast<telemetry::CommandResult>(99);
}
// Those that a person is to be asked about.
unsigned resets = 0, trips = 0, tests = 0;
telemetry::CommandResult reset() noexcept
{
	++resets;
	told(onCall);
	return telemetry::CommandResult::Executed;
}
template<int>
telemetry::CommandResult trip() noexcept
{
	++trips;
	return telemetry::CommandResult::Executed;
}
Answer test() noexcept
{
	++tests;
	return {1};
}
Answer scale(const Sum& request) noexcept
{
	++calls;
	told(onCall);
	return {request.value * request.factor};
}

constexpr telemetry::Model model{
    telemetry::group("control", telemetry::field<&getSetpoint, &setSetpoint>("Setpoint").unit("Hz").range(1, 50000),
                     telemetry::command<&start>("Start"), telemetry::service<&scale>("Scale")),
    telemetry::group("device", telemetry::field<&getConfig, &setConfig>("Config"), telemetry::field<&getSteps, &setSteps>("Steps"), telemetry::command<&load>("Load")),
    telemetry::group("other", telemetry::command<&other<1>>("One"), telemetry::command<&other<2>>("Two"), telemetry::command<&other<3>>("Three"),
                     telemetry::command<&other<4>>("Four"), telemetry::command<&other<5>>("Five"), telemetry::command<&stray>("Stray")),
    telemetry::group("pump", telemetry::command<&reset>("Reset").ask("All settings go back to the factory's."), telemetry::command<&trip<1>>("Trip").ask(),
                     telemetry::service<&test>("SelfTest").ask("Ten seconds without readings.")),
    telemetry::group("fan", telemetry::command<&trip<2>>("Trip").ask("\u202eThe fan stops.")),
    telemetry::group("valve", telemetry::command<&trip<3>>("North").ask("It closes."), telemetry::command<&trip<4>>("East").ask(), telemetry::command<&trip<5>>("South").ask("It closes."),
                     telemetry::command<&trip<6>>("West").ask(), telemetry::command<&trip<7>>("Main").ask("The water is off."))};
// Another device with a Field of the same path and place.
[[maybe_unused]] constexpr telemetry::Model strange{
    telemetry::group("control", telemetry::field<&getSetpoint, &setSetpoint>("Setpoint").unit("Hz").range(1, 60000))};

// The same device with another firmware: what was harmless at that path is not any more.
[[maybe_unused]] constexpr telemetry::Model reflashed{
    telemetry::group("control", telemetry::field<&getSetpoint, &setSetpoint>("Setpoint").unit("Hz").range(1, 50000)),
    telemetry::group("pump", telemetry::command<&reset>("Reset").ask("It empties the tank."))};

template<const auto& of>
struct Device {
	resource::telemetry::v3::IdentityFile identity;
	tcp::DeviceServer<of, {.rxBytes = 4096, .txBytes = 32768, .files = 1, .pushFields = 32}> server{
	    resource::file(telemetry::protocol::identity::path, identity)};
	qt::DeviceListener listener{server};
	// Without an ID it does not say which one it is.
	explicit Device(const char* id = "KEPT-0001", const char* name = "Bench", quint16 port = 0)
	{
		CHECK(!id || identity.set(id, name, "Test device", "1.0"));
		CHECK(server.fault() == tcp::DeviceServerFault::None && listener.listen(port));
	}
};

// "Connection dropped 21:07:12" fits "Connection dropped #"; * is any words.
[[maybe_unused]] bool says(const QString& text, const char* pattern)
{
	auto expression = QRegularExpression::escape(QString::fromUtf8(pattern));
	expression.replace(QStringLiteral("\\#"), QStringLiteral("\\d\\d:\\d\\d:\\d\\d"));
	expression.replace(QStringLiteral("\\*"), QStringLiteral(".*"));
	const bool fits = QRegularExpression(QStringLiteral("\\A") + expression + QStringLiteral("\\z")).match(text).hasMatch();
	if (!fits)
		std::printf("  said \"%s\"\n  want \"%s\"\n", qPrintable(text), pattern);
	return fits;
}

// The window, its session and the device it is connected to.
struct Bench {
	Device<model> device;
	const quint16 address = device.listener.port();
	QQmlApplicationEngine engine;
	QQuickWindow* window = nullptr;
	ux::TelemetrySession* session = nullptr;
	ux::DynamicConfiguratorProvider* provider = nullptr;
	QQuickItem* details = nullptr;
	QQuickItem* batch = nullptr;

	explicit Bench(const char* id = "KEPT-0001") : device(id)
	{
		setpoint = 1000;
		config = {};
		reads = writes = starts = calls = others = strays = resets = trips = tests = 0;
		onRead = onWrite = onCall = {};
		engine.loadFromModule("KeptDetails", "Kept");
		CHECK(!engine.rootObjects().isEmpty());
		window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
		session = window->property("session").value<ux::TelemetrySession*>();
		CHECK(window && session && QTest::qWaitForWindowExposed(window));
		session->setReconnectInterval(0);
		provider = session->provider();
		details = window->findChild<QQuickItem*>(QStringLiteral("details"));
		batch = window->findChild<QQuickItem*>(QStringLiteral("batch"));
		CHECK(details && batch);
		auto* folded = visual(batch, "batchToggle");
		CHECK(folded && folded->setProperty("checked", true));
		open(device.listener.port());
		provider->setAllowMutations(true);
	}
	~Bench() { onRead = onWrite = onCall = {}; }

	void open(quint16 port)
	{
		session->setPort(int(port));
		CHECK(session->open());
		connected();
	}
	// From one device to another, as a person goes.
	void go(quint16 port)
	{
		session->close();
		gone();
		open(port);
	}
	// ... and it has said which one it is.
	void connected()
	{
		using Identity = qt::ConnectionSession::IdentityState;
		CHECK(await([&] { return session->connected() && session->connection()->identityState() != Identity::Reading; }));
		CHECK(await([&] { return provider->connected() && endpoint(provider->endpoints(), QStringLiteral("control/Setpoint")).isValid(); }));
		settle();
	}
	void settle()
	{
		CHECK(await([&] { return !provider->busy() && !provider->batchPending(); }));
		calm(window); // what the panels make of it, in frames and not in milliseconds
		CHECK(await([&] { return !provider->busy() && !provider->batchPending(); }));
	}
	// The link goes from under the program, as a cable does.
	void cut()
	{
		device.listener.disconnectClient();
		gone();
	}
	void gone()
	{
		CHECK(await([&] { return !session->connected() && !provider->connected() && !provider->busy(); }));
		calm(window);
	}
	std::function<void()> cutter()
	{
		return [this] { device.listener.disconnectClient(); };
	}
	// Picked as a click in the Device tree picks it: a Field is read by the panel.
	void pick(const char* path)
	{
		CHECK(provider->selectEndpoint(endpoint(provider->endpoints(), QLatin1String(path))));
		settle();
	}
	// The value row of a path under the picked endpoint; "" the root row.
	QModelIndex row(const char* path)
	{
		auto* values = qobject_cast<ux::ValueModel*>(provider->values());
		CHECK(values);
		QModelIndex index;
		QMetaObject::invokeMethod(values, "indexOfPath", Q_RETURN_ARG(QModelIndex, index), Q_ARG(QString, QLatin1String(path)));
		return index;
	}
	QVariant at(const char* path, int role) { return row(path).data(role); }
	QString text(const char* path, int role = ux::ValueModel::ValueRole) { return at(path, role).toString(); }
	void type(const char* path, const char* value) { CHECK(provider->setScalarText(row(path), QLatin1String(value))); }

	QString status(QQuickItem* panel = nullptr)
	{
		auto* line = visual(panel ? panel : details, "endpointStatusLine");
		return line ? line->property("text").toString() : QStringLiteral("(no status line)");
	}
	bool pressable(const char* name)
	{
		auto* button = visual(details, name);
		return button && button->isEnabled();
	}
	// What a button says under the pointer.
	QString tip(const char* name)
	{
		auto* button = visual(details, name);
		return button ? button->property("tip").toString() : QStringLiteral("(no such button)");
	}
	QStringList words(QQuickItem* panel)
	{
		QStringList out;
		collect(panel, out);
		return out;
	}
	bool shows(const QString& text, QQuickItem* panel = nullptr)
	{
		const auto all = words(panel ? panel : details);
		const bool found = std::any_of(all.begin(), all.end(), [&](const QString& one) { return one.contains(text); });
		return found;
	}
	// Not a word of the protocol, nor the old ones.
	bool plain()
	{
		for (auto* panel : {details, batch})
			for (const auto& one : words(panel))
				for (const char* never : {"OutcomeUnknown", "previous session", "never sent again", "automatic retry"})
					if (one.contains(QLatin1String(never))) {
						std::printf("  shown: \"%s\"\n", qPrintable(one));
						return false;
					}
		return true;
	}
	// The cell of a path under the pointer: a click opens its editor.
	QQuickItem* openCell(const char* path)
	{
		QQuickItem* cell = nullptr;
		const std::function<void(QQuickItem*)> look = [&](QQuickItem* item) {
			if (!item->isVisible())
				return;
			if (item->objectName() == QStringLiteral("valueRow") && item->property("rowPath").toString() == QLatin1String(path))
				cell = item->property("valueItem").value<QQuickItem*>();
			for (auto* child : item->childItems())
				look(child);
		};
		// Its row is in the table once the value is read; the cell is made with the frame after that.
		CHECK(await([&] { look(details); return cell != nullptr; }));
		const auto where = cell->mapToScene(QPointF(cell->width() / 2, 8)).toPoint();
		QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, where);
		CHECK(await([&] { return cell->property("open").toBool(); }, 1000));
		return cell;
	}
	void keys(const char* text)
	{
		for (const char* one = text; *one; ++one)
			QTest::keyClick(window, *one);
		QTest::qWait(10);
	}
	QVariantMap itemStatus(int row)
	{
		CHECK(provider->selectBatch(row));
		QTest::qWait(30);
		return provider->batchItem()->property("status").toMap();
	}
	QString itemText(int row, const char* path)
	{
		CHECK(provider->selectBatch(row));
		QTest::qWait(30);
		auto* values = provider->batchItem()->property("values").value<QAbstractItemModel*>();
		QModelIndex index;
		QMetaObject::invokeMethod(values, "indexOfPath", Q_RETURN_ARG(QModelIndex, index), Q_ARG(QString, QLatin1String(path)));
		return index.data(ux::ValueModel::ValueRole).toString();
	}
};
[[maybe_unused]] void click(Bench& bench, QQuickItem* item)
{
	CHECK(item && item->isVisible() && item->isEnabled());
	QTest::mouseClick(bench.window, Qt::LeftButton, Qt::NoModifier, item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint());
	calm(bench.window);
}
// A question takes no press for as long as a double click takes: a person has read it by then.
[[maybe_unused]] void read()
{
	QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 20);
}
// Execute, Call or Execute Batch is pressed, and what is asked then; "" for nothing.
struct Question {
	Bench& bench;
	// Made for each question it goes with it.
	QPointer<QObject> dialog;
	Question(Bench& where, QQuickItem* panel, const char* button, const char* name) : bench(where)
	{
		click(bench, visual(panel, button));
		dialog = panel->findChild<QObject*>(QLatin1String(name));
		CHECK(dialog);
	}
	Question(Bench& where, QObject* box) : bench(where), dialog(box) {}
	bool open() const { return dialog && dialog->property("visible").toBool(); }
	QString title() const { return open() ? dialog->property("title").toString() : QString{}; }
	QString sentence() const { return open() ? dialog->property("sentence").toString() : QString{}; }
	// Why it may have run already, with "HH:MM" for any time.
	QString words() const
	{
		static const QRegularExpression time(QStringLiteral("\\b\\d\\d:\\d\\d\\b(?!\\d)"));
		return open() ? dialog->property("reason").toString().replace(time, QStringLiteral("HH:MM")) : QString{};
	}
	// The button that Enter and Space press.
	QString keys() const
	{
		auto* item = bench.window->activeFocusItem();
		return item && item->inherits("QQuickButton") ? item->property("text").toString() : QString{};
	}
	// Run or Cancel, the button.
	QQuickItem* button(const char* text) const
	{
		QQuickItem* pressed = nullptr;
		auto* box = dialog->property("footer").value<QQuickItem*>();
		const std::function<void(QQuickItem*)> look = [&](QQuickItem* item) {
			if (item->property("text").toString() == QLatin1String(text) && item->inherits("QQuickButton"))
				pressed = item;
			for (auto* child : item->childItems())
				look(child);
		};
		CHECK(box);
		look(box);
		CHECK(pressed);
		return pressed;
	}
	void answer(const char* text)
	{
		read();
		click(bench, button(text));
		CHECK(await([&] { return !open(); }));
		bench.settle();
	}
};
} // namespace
#endif
