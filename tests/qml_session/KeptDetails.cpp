// What Details and the Batch keep when the link ends, and say about it (DE-5):
// real devices in this process, a real session made in QML, both panels. The
// link is cut under a value read, an edit, an open editor, a write, a Command,
// a Service and a Batch; then the same device comes back, or another one does.
// Every scenario runs by itself and says its name, so one run tells all that
// fail; a name as the argument runs that one alone. MIT.
#include <Telemetry/TelemetrySession.hpp>
#include <Telemetry/UX/DynamicModels.hpp>
#include <integration/qt/DeviceListener.hpp>
#include <integration/tcp/DeviceServer.hpp>
#include <integration/telemetry/v3/IdentityFile.hpp>
#include <telemetry/Telemetry.hpp>
#include <Telemetry/UX/DynamicConfiguratorBinding.hpp>
#include "PanelChecks.hpp"
#include <QtCore/QRegularExpression>
#include <QtGui/QGuiApplication>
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
telemetry::CommandResult start(const Start& how) noexcept
{
	++starts;
	startedAt = how.rate;
	told(onCall);
	return telemetry::CommandResult::Executed;
}
telemetry::CommandResult load(const Load&) noexcept { return telemetry::CommandResult::Executed; }
Answer scale(const Sum& request) noexcept
{
	++calls;
	told(onCall);
	return {request.value * request.factor};
}

constexpr telemetry::Model model{
    telemetry::group("control", telemetry::field<&getSetpoint, &setSetpoint>("Setpoint").unit("Hz").range(1, 50000),
                     telemetry::command<&start>("Start"), telemetry::service<&scale>("Scale")),
    telemetry::group("device", telemetry::field<&getConfig, &setConfig>("Config"), telemetry::command<&load>("Load"))};
// Another device with a Field of the same path and place.
constexpr telemetry::Model strange{
    telemetry::group("control", telemetry::field<&getSetpoint, &setSetpoint>("Setpoint").unit("Hz").range(1, 60000))};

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
bool says(const QString& text, const char* pattern)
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
		reads = writes = starts = calls = 0;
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

const auto Note = int(ux::ValueModel::NoteRole);
const auto Unsent = int(ux::ValueModel::UnsentRole);
const auto Stale = int(ux::ValueModel::StaleRole);
const auto PutsBack = QStringLiteral("Put back the values read; nothing is written");
const auto ClearsTyped = QStringLiteral("Clears the typed value. The write was already sent and cannot be undone");

// Values, title and facts outlive the link, as last read; on the same device
// again the Field is picked and read once.
void valuesStay()
{
	Bench bench;
	auto& provider = *bench.provider;
	bench.pick("control/Setpoint");
	CHECK(bench.text("") == QStringLiteral("1000") && !bench.at("", Stale).toBool());
	bench.cut();
	CHECK(provider.selection() == QStringLiteral("control/Setpoint"));
	CHECK(bench.text("") == QStringLiteral("1000") && bench.at("", Stale).toBool());
	CHECK(says(provider.values()->property("staleNote").toString(), "From the read at #."));
	CHECK(says(bench.status(), "Connection dropped #") && provider.detailsStatus().value(QStringLiteral("warning")).toBool());
	CHECK(provider.selectionInfo().value(QStringLiteral("typeText")).toString() == QStringLiteral("u32"));
	CHECK(bench.shows(QStringLiteral("4 bytes")) && !bench.shows(QStringLiteral("Select a Field")));
	for (const char* button : {"refreshButton", "applyButton", "executeButton", "callServiceButton"})
		CHECK(!bench.pressable(button));
	CHECK(bench.plain());
	// The same device: read once, live again.
	setpoint = 1200;
	const auto before = reads;
	bench.open(bench.device.listener.port());
	CHECK(provider.selection() == QStringLiteral("control/Setpoint") && reads == before + 1);
	CHECK(bench.text("") == QStringLiteral("1200") && !bench.at("", Stale).toBool() && says(bench.status(), "Read #*"));
}

// (a) A write sent and never answered.
void writeUnanswered()
{
	Bench bench;
	auto& provider = *bench.provider;
	bench.pick("control/Setpoint");
	bench.type("", "2000");
	onWrite = bench.cutter();
	CHECK(provider.apply());
	bench.gone();
	onWrite = {};
	CHECK(writes == 1);
	// Read is grey, so nobody is sent to it; and Cancel promises no more than it does.
	CHECK(says(bench.status(), "Unknown: sent #, no answer. Connection dropped") && !bench.pressable("refreshButton"));
	CHECK(bench.pressable("cancelEditButton") && bench.tip("cancelEditButton") == ClearsTyped);
	CHECK(provider.detailsStatus().value(QStringLiteral("warning")).toBool() && bench.plain());
	// The number typed is in sight, marked, and is not said to be the device's.
	CHECK(bench.text("") == QStringLiteral("2000") && bench.at("", Unsent).toBool());
	CHECK(says(bench.text("", Note), "Sent #, no answer \u00b7 last read 1000 Hz"));
	// The same device: only reads go out, and the read says what it holds.
	const auto before = reads;
	bench.open(bench.device.listener.port());
	QTest::qWait(200);
	CHECK(writes == 1 && reads == before + 1 && !provider.allowMutations());
	CHECK(bench.text("") == QStringLiteral("2000") && !bench.at("", Unsent).toBool());
	CHECK(says(bench.status(), "No answer to the write sent #. Read again #: the device holds it"));
}

// ... and Cancel while the link is gone: the typed value goes, what became of
// the write is still not known and still said.
void unansweredCleared()
{
	Bench bench;
	auto& provider = *bench.provider;
	bench.pick("control/Setpoint");
	bench.type("", "2000");
	CHECK(bench.tip("cancelEditButton") == PutsBack);
	onWrite = bench.cutter();
	CHECK(provider.apply());
	bench.gone();
	onWrite = {};
	provider.cancelEdit();
	QTest::qWait(30);
	CHECK(bench.text("") == QStringLiteral("1000") && bench.at("", Stale).toBool() && !bench.at("", Unsent).toBool());
	CHECK(says(bench.status(), "Unknown: sent #, no answer. Connection dropped") && !bench.pressable("cancelEditButton"));
	// The device took it: the read after the link is back shows that.
	bench.open(bench.device.listener.port());
	CHECK(writes == 1 && bench.text("") == QStringLiteral("2000") && !provider.editing() && says(bench.status(), "Read #*"));
	// The next edit is one never sent.
	provider.setAllowMutations(true);
	bench.type("", "3000");
	QTest::qWait(30);
	CHECK(bench.tip("cancelEditButton") == PutsBack);
}

// (b) An edit not applied waits: it is not lost, and is not sent by itself.
void editWaits()
{
	Bench bench;
	auto& provider = *bench.provider;
	bench.pick("device/Config");
	bench.type("gain", "4.25");
	CHECK(provider.editing());
	bench.cut();
	CHECK(bench.text("gain") == QStringLiteral("4.25") && bench.at("gain", Unsent).toBool() && provider.editing());
	CHECK(bench.text("gain", Note) == QStringLiteral("Not applied \u00b7 last read 1.5"));
	CHECK(bench.text("enabled") == QStringLiteral("true") && bench.at("enabled", Stale).toBool());
	CHECK(says(bench.status(), "Connection dropped #") && !provider.canApply());
	const auto before = reads;
	bench.open(bench.device.listener.port());
	QTest::qWait(200);
	CHECK(!provider.allowMutations() && writes == 0 && reads == before + 1);
	CHECK(provider.editing() && bench.text("gain", ux::ValueModel::EditorTextRole) == QStringLiteral("4.25") && bench.at("gain", Unsent).toBool());
	CHECK(bench.status() == QStringLiteral("Edited, not applied \u00b7 1 change \u00b7 changes are off"));
	CHECK(!bench.pressable("applyButton"));
	provider.setAllowMutations(true);
	QTest::qWait(30);
	CHECK(bench.status() == QStringLiteral("Edited, not applied \u00b7 1 change") && bench.pressable("applyButton") && writes == 0);
	CHECK(provider.apply());
	bench.settle();
	CHECK(writes == 1 && config.gain == 4.25F && !provider.editing() && bench.text("gain") == QStringLiteral("4.25"));
}

// ... or the operator cancels it, away from the device or with it back.
void editCancelled()
{
	for (const bool away : {true, false}) {
		Bench bench;
		auto& provider = *bench.provider;
		bench.pick("device/Config");
		bench.type("gain", "4.25");
		bench.cut();
		CHECK(provider.editing());
		if (!away)
			bench.open(bench.device.listener.port());
		CHECK(bench.pressable("cancelEditButton") && bench.tip("cancelEditButton") == PutsBack);
		provider.cancelEdit();
		QTest::qWait(30);
		CHECK(!provider.editing() && bench.text("gain") == QStringLiteral("1.5") && bench.text("gain", Note).isEmpty() &&
		      !bench.at("gain", Unsent).toBool());
		if (away)
			bench.open(bench.device.listener.port());
		CHECK(!provider.editing() && bench.text("gain") == QStringLiteral("1.5") && writes == 0 && says(bench.status(), "Read #*"));
	}
}

// (c) "device holds N" is said of a read that followed; else "last read N".
void lastReadNotHeld()
{
	Bench bench;
	auto& provider = *bench.provider;
	bench.pick("control/Setpoint");
	bench.type("", "7777");
	CHECK(provider.apply());
	bench.settle();
	CHECK(bench.text("", Note) == QStringLiteral("Not applied \u00b7 device holds 1000 Hz"));
	// The read after the refusal never comes back.
	setpoint = 1500;
	provider.cancelEdit();
	bench.type("", "7777");
	onRead = bench.cutter();
	CHECK(provider.apply());
	bench.gone();
	onRead = {};
	CHECK(bench.text("") == QStringLiteral("7777") && bench.text("", Note) == QStringLiteral("Not applied \u00b7 last read 1000 Hz"));
	bench.open(bench.device.listener.port());
	CHECK(bench.text("", Note) == QStringLiteral("Not applied \u00b7 device holds 1500 Hz") && provider.editing());
}

// (d) A Batch's items say whether they were sent.
void batchItems()
{
	Bench bench;
	auto& provider = *bench.provider;
	const auto add = [&](const char* line) {
		CHECK(provider.addBatchPaths({QLatin1String(line)}).value(QStringLiteral("refused")).toList().isEmpty());
	};
	const auto text = [&](int row) { return bench.itemStatus(row).value(QStringLiteral("text")).toString(); };
	CHECK(await([&] { return provider.batchSupported(); }));
	add("control/Setpoint");
	add("control/Scale value=2 factor=3");
	add("device/Config");
	CHECK(provider.executeBatch());
	bench.settle();
	add("control/Setpoint = 2500");
	const auto mode = bench.itemText(2, "mode");
	CHECK(mode.endsWith(QStringLiteral(" (0)")));
	bench.cut();
	// As the table showed it: an enum by its name.
	CHECK(bench.itemText(2, "mode") == mode && bench.itemText(2, "enabled") == QStringLiteral("true"));
	CHECK(says(text(0), "Read #, before the connection dropped"));
	CHECK(says(bench.status(bench.batch), "Read #, before the connection dropped"));
	CHECK(bench.itemText(0, "") == QStringLiteral("1000") && bench.shows(QStringLiteral("4 bytes"), bench.batch));
	CHECK(says(text(1), "Called #, before the connection dropped"));
	auto* responses = provider.batchItem()->property("responses").value<QAbstractItemModel*>();
	QModelIndex result;
	QMetaObject::invokeMethod(responses, "indexOfPath", Q_RETURN_ARG(QModelIndex, result), Q_ARG(QString, QStringLiteral("result")));
	CHECK(result.data(ux::ValueModel::ValueRole).toString().startsWith(QLatin1Char('6')));
	CHECK(says(text(3), "Not sent before the connection dropped") && bench.itemText(3, "") == QStringLiteral("2500"));
	// Read and Write stay in their place, with nothing to press.
	auto* write = visual(bench.batch, "batchWriteButton");
	CHECK(write && !write->isEnabled() && write->property("checked").toBool());
	CHECK(bench.plain());
	bench.open(bench.device.listener.port());
	QTest::qWait(200);
	CHECK(writes == 0 && !provider.canExecuteBatch() && says(text(3), "Not sent before the connection dropped"));
}

// ... and a Batch cut in the middle: sent, and not answered.
void batchUnanswered()
{
	Bench bench;
	auto& provider = *bench.provider;
	CHECK(await([&] { return provider.batchSupported(); }));
	for (const char* line : {"control/Setpoint = 2500", "device/Config", "control/Start rate=2 times=3"})
		CHECK(provider.addBatchPaths({QLatin1String(line)}).value(QStringLiteral("refused")).toList().isEmpty());
	onWrite = bench.cutter();
	CHECK(provider.executeBatch());
	bench.gone();
	onWrite = {};
	CHECK(await([&] { return !provider.batchPending(); }) && writes == 1);
	const auto said = [&](int row, const char* pattern) {
		const auto status = bench.itemStatus(row);
		return says(status.value(QStringLiteral("text")).toString(), pattern) && status.value(QStringLiteral("warning")).toBool();
	};
	CHECK(said(0, "Unknown: sent #, no answer. The device may have done it"));
	CHECK(bench.itemText(0, "") == QStringLiteral("2500"));
	CHECK(said(1, "Sent #, no answer"));
	CHECK(said(2, "Unknown: sent #, no answer. The device may have done it"));
	CHECK(bench.itemText(2, "times") == QStringLiteral("3") && bench.plain());
	const auto ran = starts;
	bench.open(bench.device.listener.port());
	QTest::qWait(200);
	CHECK(writes == 1 && starts == ran && said(0, "Unknown: sent #, no answer. The device may have done it"));
}

// (e) Nothing is sent while an open editor holds what the device does not take.
void applyGreys()
{
	Bench bench;
	bench.pick("control/Setpoint");
	auto* cell = bench.openCell("");
	bench.keys("70000");
	// The draft holds "7000", the last text that was a value.
	CHECK(cell->property("open").toBool() && cell->property("invalid").toBool());
	auto* apply = visual(bench.details, "applyButton");
	CHECK(apply && !apply->isEnabled());
	QTest::keyClick(bench.window, Qt::Key_Return, Qt::ControlModifier);
	bench.settle();
	CHECK(writes == 0);
	QTest::keyClick(bench.window, Qt::Key_Backspace);
	QTest::qWait(10);
	CHECK(!cell->property("invalid").toBool() && apply->isEnabled());
	// A Command's arguments the same.
	bench.provider->cancelEdit();
	bench.pick("control/Start");
	cell = bench.openCell("times");
	bench.keys("300");
	auto* execute = visual(bench.details, "executeButton");
	CHECK(cell->property("invalid").toBool() && execute && !execute->isEnabled() && starts == 0);
}

// The link ends under an open editor: a value typed waits as an edit does, and
// text that is no value is said under the cell, never kept as a value.
void editorOpen()
{
	{
		Bench bench;
		bench.pick("control/Setpoint");
		bench.openCell("");
		bench.keys("1234");
		bench.cut();
		CHECK(bench.text("") == QStringLiteral("1234") && bench.at("", Unsent).toBool() && bench.provider->editing());
		CHECK(bench.text("", Note) == QStringLiteral("Not applied \u00b7 last read 1000 Hz"));
		bench.open(bench.device.listener.port());
		CHECK(bench.text("", ux::ValueModel::EditorTextRole) == QStringLiteral("1234") && bench.provider->editing() && writes == 0);
	}
	Bench bench;
	bench.pick("control/Setpoint");
	bench.openCell("");
	bench.keys("70000");
	bench.cut();
	CHECK(bench.text("") == QStringLiteral("1000") && !bench.at("", Unsent).toBool());
	CHECK(bench.shows(QStringLiteral("Not changed: \u201c70000\u201d")));
	bench.open(bench.device.listener.port());
	CHECK(bench.text("") == QStringLiteral("1000") && writes == 0 && !bench.provider->editing());
}

// A Command, then a Service, sent and never answered; what was typed stays.
void callsUnanswered()
{
	for (const bool service : {false, true}) {
		Bench bench;
		auto& provider = *bench.provider;
		bench.pick(service ? "control/Scale" : "control/Start");
		bench.type(service ? "value" : "rate", "2.5");
		onCall = bench.cutter();
		CHECK(service ? provider.callService() : provider.executeCommand());
		bench.gone();
		onCall = {};
		const auto ran = [&] { return service ? calls : starts; };
		CHECK(ran() == 1 && provider.selection() == (service ? QStringLiteral("control/Scale") : QStringLiteral("control/Start")));
		CHECK(says(bench.status(), service ? "Unknown: sent #, no answer. The device may have run it"
		                                   : "Unknown: sent #, no answer. The device may have executed it"));
		CHECK(bench.text(service ? "value" : "rate") == QStringLiteral("2.5") && bench.plain());
		CHECK(!bench.pressable(service ? "callServiceButton" : "executeButton"));
		bench.open(bench.device.listener.port());
		QTest::qWait(200);
		CHECK(ran() == 1 && bench.text(service ? "value" : "rate", ux::ValueModel::EditorTextRole) == QStringLiteral("2.5"));
		provider.setAllowMutations(true);
		QTest::qWait(30);
		CHECK(bench.pressable(service ? "callServiceButton" : "executeButton") && ran() == 1);
	}
}

// A Service's answer stays with the request that brought it.
void answerStays()
{
	Bench bench;
	auto& provider = *bench.provider;
	bench.pick("control/Scale");
	bench.type("value", "2");
	bench.type("factor", "3");
	CHECK(provider.callService());
	bench.settle();
	const auto result = [&] {
		QModelIndex index;
		QMetaObject::invokeMethod(provider.responses(), "indexOfPath", Q_RETURN_ARG(QModelIndex, index), Q_ARG(QString, QStringLiteral("result")));
		return index;
	};
	CHECK(result().data(ux::ValueModel::ValueRole).toString().startsWith(QLatin1Char('6')));
	bench.cut();
	CHECK(bench.text("factor") == QStringLiteral("3") && result().data(ux::ValueModel::ValueRole).toString().startsWith(QLatin1Char('6')) &&
	      result().data(Stale).toBool());
	bench.open(bench.device.listener.port());
	CHECK(calls == 1 && result().data(ux::ValueModel::ValueRole).toString().startsWith(QLatin1Char('6')) && result().data(Stale).toBool());
}

// Another device: nothing of the one before stands there as its.
void anotherDevice()
{
	Device<strange> other;
	Bench bench;
	auto& provider = *bench.provider;
	bench.pick("control/Setpoint");
	bench.type("", "2222");
	bench.cut();
	CHECK(bench.text("") == QStringLiteral("2222"));
	setpoint = 3000;
	const auto before = reads;
	bench.open(other.listener.port());
	CHECK(provider.selection().isEmpty() && provider.values()->rowCount() == 0 && !provider.editing() && reads == before && writes == 0);
	CHECK(!bench.shows(QStringLiteral("2222")) && !bench.shows(QStringLiteral("1000")) && !bench.shows(QStringLiteral("Connection dropped")));
	bench.pick("control/Setpoint");
	CHECK(bench.text("") == QStringLiteral("3000") && bench.text("", Note).isEmpty() && !provider.editing());
}

// Closed by the operator, it is kept the same.
void closedByHand()
{
	Bench bench;
	bench.pick("control/Setpoint");
	bench.type("", "2222");
	bench.session->close();
	bench.gone();
	CHECK(bench.text("") == QStringLiteral("2222") && says(bench.status(), "Connection dropped #") && writes == 0);
	bench.open(bench.device.listener.port());
	CHECK(bench.provider->editing() && bench.text("", ux::ValueModel::EditorTextRole) == QStringLiteral("2222") && writes == 0);
}
// Two devices of one kind with one firmware: what they are differs by their IDs alone.
const auto Setpoint = QStringLiteral("control/Setpoint");
struct Left {
	const char* what;
	// Left at the first device, before the link goes or as it goes.
	std::function<void(Bench&)> at;
	// Its line in the Log once another device is there; "" for one that has a line already.
	const char* line;
};
const Left left[]{
    {"an edit not applied", [](Bench& bench) { bench.pick("control/Setpoint"); bench.type("", "2000"); bench.cut(); }, "= 2000"},
    {"a write unanswered", [](Bench& bench) {
	     bench.pick("control/Setpoint");
	     bench.type("", "2000");
	     onWrite = bench.cutter();
	     CHECK(bench.provider->apply());
	     bench.gone();
	     onWrite = {};
	     setpoint = 1000;
     }, ""},
    {"polling", [](Bench& bench) {
	     bench.provider->startWatch();
	     CHECK(await([&] { return bench.provider->watchActive() && reads > 3; }));
	     bench.cut();
     }, ""},
    {"a text held in a row", [](Bench& bench) {
	     CHECK(bench.provider->holdWatchText(0, QStringLiteral("2000"), QStringLiteral("no number")));
	     bench.cut();
     }, "= 2000"},
    // Its line in the Log says already what became of it; in the row it is the first one's.
    {"a row's write unanswered", [](Bench& bench) {
	     bench.provider->setAllowMutations(true);
	     onWrite = bench.cutter();
	     CHECK(bench.provider->writeWatch(0, QStringLiteral("2000")));
	     CHECK(await([&] { return writes == 1; }));
	     bench.gone();
	     onWrite = {};
	     setpoint = 1000;
     }, ""},
    {"a Command's arguments", [](Bench& bench) { bench.pick("control/Start"); bench.type("rate", "2000"); bench.cut(); }, "2000"},
};

void onTheList(Bench& bench)
{
	CHECK(bench.provider->addWatchPaths({Setpoint}).value(QStringLiteral("status")) == QStringLiteral("ok"));
	bench.settle();
}
// What its row has of the device before: a text, or a write that is not known.
QString heldIn(Bench& bench)
{
	const auto row = bench.provider->watchlist()->index(0, 0);
	const auto held = row.data(ux::WatchlistModel::HeldTextRole).toString();
	return held.isEmpty() && row.data(ux::WatchlistModel::WriteOutcomeRole).toInt() != 0 ? QStringLiteral("a write") : held;
}
// The one press there is at what Details shows, Apply or Execute, and whether the device
// has what was typed for the first one by it. (A Command runs with its own start values.)
bool press(Bench& bench)
{
	const auto before = writes;
	startedAt = 0;
	bench.provider->setAllowMutations(true);
	calm(bench.window);
	for (const char* name : {"applyButton", "executeButton"})
		if (auto* button = visual(bench.details, name); button && button->isVisible() && button->isEnabled())
			QTest::mouseClick(bench.window, Qt::LeftButton, Qt::NoModifier,
			                  button->mapToScene(QPointF(button->width() / 2, button->height() / 2)).toPoint());
	bench.settle();
	return writes != before || startedAt == 2000;
}
QStringList logged(Bench& bench)
{
	QStringList out;
	auto* lines = bench.session->log()->lines();
	for (int row = 0; row < lines->rowCount(); ++row)
		out << lines->index(row, 0).data(ux::LogModel::LineRole).toString();
	return out;
}

// What was meant for the first is nothing for the second, at another address or at the
// same, and what was typed for it is in the Log, with whose it was.
void twoOfOneKind()
{
	unsigned wrong = 0;
	for (const bool sameAddress : {false, true})
		for (const auto& [what, at, line] : left) {
			Bench bench;
			onTheList(bench);
			at(bench);
			if (sameAddress)
				bench.device.listener.close();
			Device<model> second("KEPT-0002", "Second", sameAddress ? bench.address : quint16(0));
			bench.session->setPort(int(second.listener.port()));
			std::printf("%s, the second at %s\n", what, sameAddress ? "the same address" : "another address");
			if (!bench.session->open()) {
				// The SDK waits for the first one after a request without an answer.
				std::printf("  not connected: %s\n", qPrintable(bench.session->problem()));
				wrong += !QLatin1String(what).contains(QLatin1String("write unanswered"));
				continue;
			}
			bench.connected();
			QTest::qWait(300);
			const auto field = bench.provider->selection();
			const bool polls = bench.provider->watchActive(), holds = !heldIn(bench).isEmpty(), told = !bench.shows(QStringLiteral("2000"));
			const bool sent = press(bench);
			const auto log = logged(bench).filter(QStringLiteral("typed for Bench and not sent; this is Second"));
			std::printf("  Details \"%s\", polling %d, held %d, one press writes %d; Log: %s\n", qPrintable(field), polls, holds, sent,
			            qPrintable(log.join(QStringLiteral(" | "))));
			wrong += !field.isEmpty() || polls || holds || !told || sent ||
			         (*line ? log.size() != 1 || !log[0].contains(QLatin1String(line)) : !log.isEmpty());
		}
	CHECK(wrong == 0);
}

// The same one is back: polling begins again beside a Field in Details, too.
void theSameOne()
{
	for (const bool picked : {false, true}) {
		Bench bench;
		onTheList(bench);
		if (picked)
			bench.pick("control/Setpoint");
		bench.provider->startWatch();
		CHECK(await([&] { return bench.provider->watchActive() && reads > 3; }));
		bench.cut();
		CHECK(bench.provider->watchStatus().contains(QStringLiteral("polling resumes when this device is back")));
		bench.open(bench.address);
		CHECK(await([&] { return bench.provider->watchActive(); }, 2000));
		CHECK(bench.provider->selection() == (picked ? Setpoint : QString{}));
	}
}

// Devices that do not say which one they are, as many on a bench: it may be the same one
// and may not. What was typed stands beside what this one holds, and takes one step more.
void doesNotSay()
{
	unsigned wrong = 0;
	int pictures = 0;
	for (const auto& [what, at, line] : left) {
		Bench bench(nullptr);
		onTheList(bench);
		at(bench);
		bench.open(bench.address);
		QTest::qWait(200);
		const auto status = bench.status();
		const bool polls = bench.provider->watchActive(), sent = press(bench);
		std::printf("%s\n  \"%s\", polling %d, one press writes %d\n", what, qPrintable(status), polls, sent);
		wrong += polls || sent || !logged(bench).filter(QStringLiteral("not sent")).isEmpty();
		if (qstrcmp(what, "a row's write unanswered") == 0) {
			wrong += !heldIn(bench).isEmpty();
			continue;
		}
		if (qstrcmp(what, "polling") == 0) {
			wrong += !bench.provider->watchStatus().contains(QStringLiteral("Start polls it"));
			bench.provider->startWatch();
			wrong += !bench.provider->watchActive();
			continue;
		}
		if (*line && heldIn(bench) == QStringLiteral("2000")) {
			wrong += !bench.provider->watchlist()->index(0, 0).data(ux::WatchlistModel::HeldReasonRole).toString().contains(QStringLiteral("does not say which one"));
			continue;
		}
		wrong += !status.contains(QStringLiteral("2000")) || !status.contains(QStringLiteral("does not say which one it is"));
		// Another break before anybody has taken it: it is still there.
		bench.cut();
		bench.open(bench.address);
		wrong += !bench.status().contains(QStringLiteral("2000"));
		auto* put = visual(bench.details, "useTypedButton");
		CHECK(put);
		if (const auto shots = qEnvironmentVariable("TELEMETRY_SHOTS"); !shots.isEmpty())
			CHECK(bench.window->grabWindow().save(shots + QStringLiteral("/typed-before-%1.png").arg(++pictures)));
		QTest::mouseClick(bench.window, Qt::LeftButton, Qt::NoModifier, put->mapToScene(QPointF(put->width() / 2, put->height() / 2)).toPoint());
		calm(bench.window);
		std::printf("  put in: \"%s\"\n", qPrintable(bench.status()));
		wrong += !press(bench);
	}
	CHECK(wrong == 0);
}

// A loose plug: the link goes again and again. What was typed is offered each time, with the
// newer text of a value, or it is in the Log.
void breaksAgain()
{
	unsigned wrong = 0;
	const auto check = [&](const char* what, bool right, Bench& bench) {
		std::printf("%s: \"%s\"; Log: %s\n", right ? "ok " : "BAD", qPrintable(bench.status()),
		            qPrintable(logged(bench).filter(QStringLiteral("not sent")).join(QStringLiteral(" | "))));
		if (!right)
			std::printf("    %s\n", what);
		wrong += !right;
	};
	const auto put = [](Bench& bench) {
		CHECK(bench.provider->useTyped());
		calm(bench.window);
	};
	// Changes are off after a break until a person allows them again.
	const auto back = [](Bench& bench) {
		bench.open(bench.address);
		bench.provider->setAllowMutations(true);
	};
	const auto editor = [](Bench& bench, const char* path) { return bench.text(path, ux::ValueModel::EditorTextRole); };
	// In the read that follows the return, with an ID and without one.
	for (const char* id : {"KEPT-0001", static_cast<const char*>(nullptr)}) {
		Bench bench(id);
		bench.pick("control/Setpoint");
		bench.type("", "2000");
		bench.cut();
		onRead = bench.cutter();
		bench.session->setPort(int(bench.address));
		const auto before = reads;
		CHECK(bench.session->open() && await([&] { return reads > before; }));
		onRead = {};
		bench.gone();
		check("shown while there is no device", bench.text("") == QStringLiteral("2000") && bench.provider->editing(), bench);
		bench.open(bench.address);
		QTest::qWait(100);
		if (!id)
			put(bench);
		check("back after a break in the read", editor(bench, "") == QStringLiteral("2000") && bench.provider->editing(), bench);
	}
	// Another value is typed beside it, and the same one anew.
	{
		Bench bench(nullptr);
		bench.pick("device/Config");
		bench.type("gain", "4.25");
		bench.cut();
		back(bench);
		bench.type("enabled", "false");
		bench.cut();
		back(bench);
		check("two values", bench.status().contains(QStringLiteral("2 values")), bench);
		bench.type("gain", "8.5");
		bench.cut();
		back(bench);
		put(bench);
		check("the newer text", editor(bench, "gain") == QStringLiteral("8.5") && editor(bench, "enabled") == QStringLiteral("false"), bench);
	}
	// A Command's arguments the same.
	{
		Bench bench(nullptr);
		bench.pick("control/Start");
		bench.type("rate", "2000");
		bench.cut();
		back(bench);
		bench.type("times", "7");
		bench.cut();
		back(bench);
		check("two arguments", bench.status().contains(QStringLiteral("2000")) && bench.status().contains(QLatin1Char('7')), bench);
		bench.type("rate", "3000");
		bench.cut();
		back(bench);
		put(bench);
		check("the newer argument", editor(bench, "rate") == QStringLiteral("3000") && editor(bench, "times") == QStringLiteral("7"), bench);
	}
	// Something else is sent, or Cancel is pressed: the line is of that, and what was typed
	// before is in the Log, once.
	{
		Bench bench(nullptr);
		bench.pick("device/Config");
		bench.type("gain", "4.25");
		bench.cut();
		back(bench);
		bench.type("enabled", "false");
		CHECK(bench.provider->apply());
		bench.settle();
		check("applied beside it", bench.status().startsWith(QStringLiteral("Applied")) && !bench.provider->useTyped() &&
		                               logged(bench).filter(QStringLiteral("4.25")).size() == 1, bench);
	}
	{
		Bench bench(nullptr);
		bench.pick("control/Setpoint");
		bench.type("", "2000");
		bench.cut();
		back(bench);
		bench.type("", "3000");
		bench.provider->cancelEdit();
		calm(bench.window);
		check("cancelled", !bench.status().contains(QStringLiteral("before the break")) && editor(bench, "") == QStringLiteral("1000") &&
		                       logged(bench).filter(QStringLiteral("= 2000")).size() == 1, bench);
	}
	{
		Bench bench(nullptr);
		bench.pick("control/Start");
		bench.type("rate", "2000");
		bench.cut();
		back(bench);
		// Not with its start values, by one press.
		const auto before = starts;
		check("at its start values", !press(bench) && starts == before && !bench.provider->executeCommand() &&
		                                 bench.status().contains(QStringLiteral("2000")), bench);
		bench.type("times", "7");
		CHECK(bench.provider->executeCommand());
		bench.settle();
		check("executed with another", bench.status().startsWith(QStringLiteral("Executed")) && starts == before + 1 &&
		                                   logged(bench).filter(QStringLiteral("not sent")).size() == 1, bench);
	}
	CHECK(wrong == 0);
}

// What has no place any more is in the Log with its value, whichever way it went.
void leftInTheLog()
{
	const auto said = [](Bench& bench, const char* path, const char* text) {
		const auto lines = logged(bench).filter(QLatin1String(path)).filter(QLatin1String(text));
		std::printf("%s\n", qPrintable(lines.join(QStringLiteral(" | "))));
		return lines.size() == 1;
	};
	const auto editor = [](Bench& bench, const char* path) { return bench.text(path, ux::ValueModel::EditorTextRole); };
	// Another endpoint is picked while it is offered.
	{
		Bench bench(nullptr);
		bench.pick("control/Setpoint");
		bench.type("", "2000");
		bench.cut();
		bench.open(bench.address);
		CHECK(bench.status().contains(QStringLiteral("2000")) && bench.provider->selectionRequiresDiscard());
		bench.pick("device/Config");
		CHECK(!bench.status().contains(QStringLiteral("before the break")) && said(bench, "control/Setpoint", "= 2000"));
	}
	// A Batch outdates the request it stands beside: nothing to put it into until the Command
	// is picked again, and it is there then.
	{
		Bench bench(nullptr);
		auto& provider = *bench.provider;
		bench.pick("control/Start");
		bench.type("rate", "2000");
		bench.cut();
		bench.open(bench.address);
		CHECK(await([&] { return provider.batchSupported(); }));
		provider.setAllowMutations(true);
		CHECK(provider.addBatchPaths({QStringLiteral("control/Setpoint = 2500")}).value(QStringLiteral("refused")).toList().isEmpty());
		CHECK(provider.executeBatch());
		bench.settle();
		CHECK(await([&] { return !provider.batchPending(); }) && writes == 1);
		calm(bench.window);
		if (!provider.useTyped()) {
			CHECK(bench.status().contains(QStringLiteral("2000")));
			bench.pick("control/Start");
			CHECK(!provider.canExecute() && provider.useTyped());
		}
		CHECK(editor(bench, "rate") == QStringLiteral("2000") && provider.canExecute() && logged(bench).filter(QStringLiteral("not sent")).isEmpty());
	}
	// Arguments in a struct and in an array, for another device and for one that does not say.
	for (const char* id : {"KEPT-0001", static_cast<const char*>(nullptr)}) {
		Bench bench(id);
		bench.pick("device/Load");
		bench.type("inner.gain", "4.25");
		bench.type("samples[15]", "77");
		bench.cut();
		if (id) {
			Device<model> second("KEPT-0002", "Second");
			bench.open(second.listener.port());
			CHECK(said(bench, "device/Load.inner.gain", "= 4.25") && said(bench, "device/Load.samples[15]", "= 77"));
			continue;
		}
		bench.open(bench.address);
		CHECK(bench.status().contains(QStringLiteral("2 values")) && bench.provider->useTyped());
		CHECK(editor(bench, "inner.gain") == QStringLiteral("4.25") && editor(bench, "samples[15]") == QStringLiteral("77"));
	}
	// One that was executed is not told as not sent, though more of its rows are on show by now.
	{
		Bench bench;
		bench.provider->setAllowMutations(true);
		bench.pick("device/Load");
		bench.type("inner.gain", "4.25");
		CHECK(bench.provider->executeCommand());
		bench.settle();
		CHECK(!editor(bench, "samples[15]").isEmpty());
		bench.cut();
		Device<model> second("KEPT-0002", "Second");
		bench.open(second.listener.port());
		CHECK(logged(bench).filter(QStringLiteral("not sent")).isEmpty());
	}
	// Two sent without an answer, one of them typed anew: the other is not lost at the next break.
	{
		Bench bench(nullptr);
		bench.pick("device/Config");
		bench.type("gain", "4.25");
		bench.type("enabled", "false");
		onWrite = bench.cutter();
		CHECK(bench.provider->apply());
		bench.gone();
		onWrite = {};
		config = {};
		bench.open(bench.address);
		bench.provider->setAllowMutations(true);
		CHECK(says(bench.status(), "Sent # before the break, no answer: 2 values*"));
		bench.type("gain", "8.5");
		bench.cut();
		CHECK(said(bench, "device/Config.enabled", "no answer"));
		bench.open(bench.address);
		CHECK(bench.status().contains(QStringLiteral("8.5")));
	}
}

// The same one, in a program that picks its Field as soon as it is connected.
void pickedOnConnect()
{
	Bench bench;
	bench.pick("control/Setpoint");
	bench.type("", "2000");
	QObject::connect(bench.provider, &ux::DynamicConfiguratorProvider::stateChanged, bench.window, [&] {
		if (bench.provider->connected() && bench.provider->selection().isEmpty())
			bench.provider->selectEndpoint(endpoint(bench.provider->endpoints(), Setpoint));
	});
	bench.cut();
	bench.open(bench.address);
	QTest::qWait(200);
	CHECK(bench.provider->editing() && bench.text("", ux::ValueModel::EditorTextRole) == QStringLiteral("2000"));
	CHECK(logged(bench).filter(QStringLiteral("not sent")).isEmpty() && writes == 0);
}

// Two boards with the name their firmware gives them: their IDs are in the Log.
void sameName()
{
	Bench bench;
	bench.pick("control/Setpoint");
	bench.type("", "2000");
	bench.cut();
	Device<model> second("KEPT-0002", "Bench");
	bench.open(second.listener.port());
	CHECK(logged(bench).filter(QStringLiteral("typed for Bench (KEPT-0001) and not sent; this is Bench (KEPT-0002)")).size() == 1);
}

// The calls of 1.9 with the fingerprint alone: they compile, and do as they did.
void oldCalls()
{
	Bench bench(nullptr);
	onTheList(bench);
	auto* list = qobject_cast<ux::WatchlistModel*>(bench.provider->watchlist());
	const auto one = QStringLiteral("one"), another = QStringLiteral("another");
	CHECK(list && list->setHeld(0, QStringLiteral("2000"), QStringLiteral("why"), QStringLiteral("invalid"), one));
	list->dropHeldExcept(one);
	CHECK(heldIn(bench) == QStringLiteral("2000"));
	list->dropHeldExcept(another);
	CHECK(heldIn(bench).isEmpty());
}

// A host with bindings of its own: an identity is of one binding, in whatever order the two
// are told. In no order one press writes what was typed for the first into the second.
void hostSwaps()
{
	static const char* const names[]{"identity, binding", "binding, identity", "none, identity, binding", "none, binding, identity"};
	for (int order = 0; order < 4; ++order) {
		Bench bench;
		Device<model> second("KEPT-0002", "Second");
		ux::TelemetrySession other;
		other.setReconnectInterval(0);
		other.setPort(int(second.listener.port()));
		CHECK(other.open());
		CHECK(await([&] { return other.connected() && !other.connection()->deviceId().isEmpty(); }));
		const auto a = bench.session->connection()->storage(), b = other.connection()->storage();
		const auto print = [](const auto& s) { return QStringLiteral("0x%1").arg(s->schema.fingerprint(), 16, 16, QLatin1Char('0')); };
		ux::DynamicConfiguratorBinding first(a->inspector, a, nullptr, print(a)), next(b->inspector, b, nullptr, print(b));
		first.setSchemaSource([a] { return a->schema; });
		next.setSchemaSource([b] { return b->schema; });
		QObject::connect(bench.session->connection(), &qt::ConnectionSession::progressed, &first, [&] { first.poll(); });
		QObject::connect(other.connection(), &qt::ConnectionSession::progressed, &next, [&] { next.poll(); });
		QObject::connect(&first, &ux::DynamicConfiguratorBinding::submitted, bench.session->connection(), [&] { bench.session->connection()->wake(); });
		QObject::connect(&next, &ux::DynamicConfiguratorBinding::submitted, other.connection(), [&] { other.connection()->wake(); });
		ux::DynamicConfiguratorProvider panel;
		const auto tell = [&](const char* id, const char* name) { panel.setDeviceIdentity(QLatin1String(id), QLatin1String(name), false); };
		tell("KEPT-0001", "Bench");
		panel.setBinding(&first);
		first.setMutationsAllowed(true);
		next.setMutationsAllowed(true);
		CHECK(panel.connected() && panel.selectEndpoint(endpoint(panel.endpoints(), Setpoint)));
		CHECK(panel.refresh() && await([&] { return !panel.busy(); }));
		panel.setAllowMutations(true);
		auto* values = qobject_cast<ux::ValueModel*>(panel.values());
		CHECK(panel.setScalarText(values->index(0, 0), QStringLiteral("2000")));
		if (order >= 2)
			panel.setBinding(nullptr);
		if (order % 2 == 0)
			tell("KEPT-0002", "Second");
		panel.setBinding(&next);
		if (order % 2)
			tell("KEPT-0002", "Second");
		CHECK(await([&] { return !panel.busy(); }));
		QTest::qWait(50);
		panel.setAllowMutations(true);
		const auto before = writes;
		const bool applied = panel.apply();
		CHECK(await([&] { return !panel.busy(); }));
		std::printf("%s: selection \"%s\", one press %d\n", names[order], qPrintable(panel.selection()), applied);
		CHECK(!applied && writes == before && panel.selection().isEmpty());
		panel.setBinding(nullptr);
		first.retire();
		next.retire();
	}
}

// A Batch needs no more: nothing in it is sent on another connection than the one it was
// put together on, of whichever device.
void batchStays()
{
	Bench bench;
	const auto line = QStringLiteral("control/Setpoint = 2000");
	CHECK(await([&] { return bench.provider->batchSupported(); }));
	CHECK(bench.provider->addBatchPaths({line}).value(QStringLiteral("refused")).toList().isEmpty());
	bench.provider->setAllowMutations(true);
	CHECK(bench.provider->canExecuteBatch());
	bench.cut();
	Device<model> second("KEPT-0002", "Second");
	bench.open(second.listener.port());
	CHECK(await([&] { return bench.provider->batchSupported(); }));
	bench.provider->setAllowMutations(true);
	CHECK(bench.provider->batchCount() == 1 && !bench.provider->canExecuteBatch() && !bench.provider->executeBatch());
	bench.settle();
	CHECK(writes == 0);
}
} // namespace

int main(int argc, char** argv)
{
	qInstallMessageHandler(messages);
	QGuiApplication application(argc, argv);
	QQuickStyle::setStyle(QStringLiteral("TelemetryDark"));
	QQuickStyle::setFallbackStyle(QStringLiteral("Basic"));
	return run("Kept details", application.arguments().value(1), {
	    {"values-stay", valuesStay},         {"a-write-unanswered", writeUnanswered},
	    {"b-edit-waits", editWaits},         {"b-edit-cancelled", editCancelled},
	    {"c-last-read", lastReadNotHeld},    {"d-batch-items", batchItems},
	    {"d-batch-unanswered", batchUnanswered}, {"e-apply-greys", applyGreys},
	    {"editor-open", editorOpen},         {"calls-unanswered", callsUnanswered},
	    {"answer-stays", answerStays},       {"another-device", anotherDevice},
	    {"two-of-one-kind", twoOfOneKind},   {"the-same-one", theSameOne},
	    {"does-not-say", doesNotSay},        {"batch-stays", batchStays},
	    {"breaks-again", breaksAgain},       {"picked-on-connect", pickedOnConnect},
	    {"same-name", sameName},             {"host-swaps", hostSwaps},
	    {"left-in-the-log", leftInTheLog},
	    {"old-calls", oldCalls},
	    {"closed-by-hand", closedByHand},    {"a-unanswered-cleared", unansweredCleared}});
}
