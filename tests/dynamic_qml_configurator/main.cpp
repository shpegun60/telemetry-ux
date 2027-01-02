// Three independent installed QML panels over one actual native client/FIFO. MIT.
#include "../support/DynamicFixture.hpp"
#include "../support/UnitsFixture.hpp"
#include "../support/UndoKinds.hpp"
#include <Telemetry/UX/ColumnArrangement.hpp>
#include <Telemetry/UX/EventLog.hpp>
#include <Telemetry/UX/StatusWords.hpp>
#include <Telemetry/UX/Wording.hpp>
#include <Telemetry/UX/WatchKey.hpp>
#include <Telemetry/UX/WatchTraces.hpp>
#include <Telemetry/UX/WatchLeaves.hpp>
#include <QtCore/QElapsedTimer>
#include <QtCore/QPointer>
#include <QtCore/QSet>
#include <QtCore/QRegularExpression>
#include <QtCore/QTime>
#include <QtGui/QClipboard>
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
#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <thread>

// Calls a function at each emission of a signal named at run time: the
// TableView's layoutChanged(), whose class is private to Qt Quick.
class SignalHook final : public QObject {
	Q_OBJECT
public:
	SignalHook(QObject* sender, const char* signature, std::function<void()> call) : call_(std::move(call))
	{
		const auto at = sender ? sender->metaObject()->indexOfSignal(QMetaObject::normalizedSignature(signature)) : -1;
		connected_ = at >= 0 && QObject::connect(sender, sender->metaObject()->method(at), this,
		                                         metaObject()->method(metaObject()->indexOfSlot("fire()")));
	}
	bool connected() const { return connected_; }
public Q_SLOTS:
	void fire() { call_(); }

private:
	std::function<void()> call_;
	bool connected_ = false;
};

using namespace dynamic_qml_fixture;

// The device's schema for the tables' structure before anything is read or
// called, as a host gives it to its binding.
static void giveSchema(Harness& h)
{
	h.binding->setSchemaSource([backing = h.storage.get()] { return backing->schema; });
}

static std::vector<std::byte> selectedDraftPayload(bool reselect)
{
	Harness h;
	Provider provider{h.binding.get()};
	provider.setAllowMutations(true);
	CHECK(!provider.selectionRequiresDiscard());
	select(provider, "Config");
	CHECK(provider.refresh());
	h.pump();
	CHECK(provider.beginEdit() && !provider.selectionRequiresDiscard());
	CHECK(edit(provider, "limit", "77") && provider.selectionRequiresDiscard());
	const auto selected = provider.selectedEndpointIndex();
	const auto packets = h.storage->packets;
	QSignalSpy resets(provider.values(), &QAbstractItemModel::modelReset);
	CHECK(resets.isValid());
	if (reselect)
		CHECK(provider.selectEndpoint(selected));
	CHECK(provider.selectedEndpointIndex() == selected && provider.editing() &&
	      provider.canApply() && provider.selectionRequiresDiscard());
	CHECK(provider.values()->data(member(provider.values(), "limit"),
	                              ValueModel::EditorTextRole).toString() == "77");
	CHECK(resets.isEmpty() && h.storage->packets == packets &&
	      h.storage->owner.pending() == 0 && device.writes == 0);
	CHECK(provider.apply());
	const auto packet = h.storage->offered();
	const std::vector<std::byte> payload(packet.bytes.begin(), packet.bytes.end());
	h.storage->execute(packet);
	h.pump();
	CHECK(device.writes == 1 && device.config.limit == 77 && !provider.selectionRequiresDiscard());
	return payload;
}

static void selectionDiscardContract()
{
	// The entire actual encoded Write packet stays identical to the control,
	// including untouched U64/S64/F32/F64 values, after revealing the current Field.
	const auto control = selectedDraftPayload(false);
	CHECK(selectedDraftPayload(true) == control);
	Harness h;
	Provider provider{h.binding.get()};
	provider.setAllowMutations(true);
	select(provider, "Config");
	CHECK(provider.refresh());
	h.pump();
	CHECK(provider.beginEdit() && !provider.selectionRequiresDiscard());
	const auto selected = provider.selectedEndpointIndex();
	const auto packets = h.storage->packets;
	CHECK(!edit(provider, "limit", "not-a-number"));
	CHECK(provider.selectionRequiresDiscard() && provider.editing() && !provider.canApply());
	QSignalSpy resets(provider.values(), &QAbstractItemModel::modelReset);
	CHECK(provider.selectEndpoint(selected));
	CHECK(provider.selectionRequiresDiscard() && provider.editing() && !provider.canApply() &&
	      resets.isEmpty() && provider.selectedEndpointIndex() == selected);
	CHECK(h.storage->packets == packets && h.storage->owner.pending() == 0);
	CHECK(edit(provider, "limit", "1") && !provider.selectionRequiresDiscard());
	provider.cancelEdit();
	CHECK(!provider.selectionRequiresDiscard());
	select(provider, "Reset");
	CHECK(!provider.selectionRequiresDiscard()); // Void Command has no user input.
	select(provider, "Inspect");
	CHECK(!provider.selectionRequiresDiscard()); // Canonical-zero request is untouched.
	CHECK(!edit(provider, "multiplier", "4294967296") && provider.selectionRequiresDiscard());
	const auto request = provider.selectedEndpointIndex();
	CHECK(provider.selectEndpoint(request) && provider.selectionRequiresDiscard() &&
	      !provider.canCallService());
	CHECK(edit(provider, "multiplier", "4") && provider.selectionRequiresDiscard());
	CHECK(provider.selectEndpoint(request));
	CHECK(provider.canCallService() && provider.selectionRequiresDiscard() &&
	      provider.values()->data(member(provider.values(), "multiplier"),
	                              ValueModel::EditorTextRole).toString() == "4");
	CHECK(h.storage->packets == packets && h.storage->owner.pending() == 0 &&
	      device.commands == 0 && device.services == 0);
	for (const bool service : {false, true}) {
		select(provider, service ? "Inspect" : "Reset");
		const auto target = provider.selectedEndpointIndex();
		provider.cancelEdit();
		CHECK(!provider.editing() && !provider.selectionRequiresDiscard());
		CHECK(service ? !provider.canCallService() : !provider.canExecute());
		CHECK(provider.selectEndpoint(target));
		CHECK(service ? provider.canCallService() : provider.canExecute());
		CHECK(!provider.selectionRequiresDiscard());
	}
	CHECK(h.storage->packets == packets && h.storage->owner.pending() == 0 &&
	      device.commands == 0 && device.services == 0);
}

static void independentFieldsAndRefusal()
{
	Harness h;
	Provider a{h.binding.get()}, b{h.binding.get()}, c{h.binding.get()};
	CHECK(a.connected() && b.connected() && c.connected());
	CHECK(h.storage->owner.pending() == 0 && device.reads == 0);
	CHECK(!a.selectedEndpointIndex().isValid());
	const auto fieldIndex = endpoint(a, "Config");
	const auto commandIndex = endpoint(a, "Reset");
	const auto serviceIndex = endpoint(a, "Inspect");
	CHECK(fieldIndex.isValid() && commandIndex.isValid() && serviceIndex.isValid());
	CHECK(a.selectEndpoint(commandIndex) && a.selectedEndpointIndex() == commandIndex);
	CHECK(a.selectEndpoint(serviceIndex) && a.selectedEndpointIndex() == serviceIndex);
	select(a, "Config");
	select(b, "Config");
	select(c, "Serial");
	CHECK(a.selectedEndpointIndex() == fieldIndex);
	CHECK(b.selectedEndpointIndex() == endpoint(b, "Config"));
	CHECK(c.selectedEndpointIndex() == endpoint(c, "Serial"));
	CHECK(!b.selectEndpoint(fieldIndex)); // A foreign model index cannot change selection.
	CHECK(b.selectedEndpointIndex() == endpoint(b, "Config"));
	CHECK(h.storage->owner.pending() == 0);
	CHECK(a.refresh() && b.refresh() && c.refresh());
	CHECK(!a.selectEndpoint(commandIndex) && a.selectedEndpointIndex() == fieldIndex);
	CHECK(h.storage->owner.pending() == 3);
	h.pump();
	CHECK(device.reads == 3 && h.storage->packets == 3);
	CHECK(h.storage->requestIds.size() == 3 &&
	      h.storage->requestIds[0] < h.storage->requestIds[1] &&
	      h.storage->requestIds[1] < h.storage->requestIds[2]);
	CHECK(a.selection() == b.selection() && a.selection() != c.selection());
	CHECK(scalar(a.values(), "serial") == QStringLiteral("18446744073709551615"));
	CHECK(scalar(a.values(), "offset") == QStringLiteral("-9223372036854775808"));
	CHECK(scalar(a.values(), "mode").contains(QStringLiteral("-123")));
	a.setAllowMutations(true);
	b.setAllowMutations(true);
	CHECK(a.beginEdit() && b.beginEdit());
	CHECK(edit(a, "limit", "77") && edit(b, "limit", "22"));
	CHECK(a.values()->data(member(a.values(), "limit"), ValueModel::EditorTextRole).toString() ==
	      QStringLiteral("77"));
	CHECK(b.values()->data(member(b.values(), "limit"), ValueModel::EditorTextRole).toString() ==
	      QStringLiteral("22"));
	const auto selected = a.selectedEndpointIndex();
	const auto serial = endpoint(a, "Serial");
	CHECK(a.watchCandidate(serial) && a.watchCandidate(fieldIndex) && !a.watchCandidate(commandIndex));
	const auto beforeBulk = h.storage->packets;
	const auto rejected = a.addWatchMany({QVariant::fromValue(serial),
	                                      QVariant::fromValue(endpoint(b, "Serial"))});
	CHECK(rejected.value("status") == "invalid" && a.watchCount() == 0);
	CHECK(a.addWatchMany({QVariant::fromValue(serial)}).value("status") == "refused");
	CHECK(a.selectedEndpointIndex() == selected && a.editing());
	CHECK(a.values()->data(member(a.values(), "limit"), ValueModel::EditorTextRole).toString() ==
	      QStringLiteral("77"));
	a.refreshWatch();
	CHECK(h.storage->packets == beforeBulk && h.storage->owner.pending() == 0);
	const auto field = h.storage->owner.bindField(0);
	CHECK(field);
	for (int i = 0; i < 8; ++i)
		CHECK(h.storage->owner.readField(field.endpoint, [](const ins::ReadResult&) noexcept {
		}));
	CHECK(h.storage->owner.pending() == 8);
	const auto packets = h.storage->packets, writes = device.writes;
	CHECK(!a.apply());
	CHECK(a.editing() && a.canApply() && !a.busy() && device.writes == writes);
	CHECK(a.values()->data(member(a.values(), "limit"), ValueModel::EditorTextRole).toString() ==
	      QStringLiteral("77"));
	CHECK(b.editing() && b.canApply() && b.values()->rowCount() != 0);
	CHECK(h.storage->packets == packets);
	h.pump();
	CHECK(a.apply());
	CHECK(!b.canApply() && b.values()->rowCount() == 0 && c.values()->rowCount() == 0);
	h.pump();
	CHECK(device.writes == writes + 1 && device.config.limit == 77);
	CHECK(a.writeOutcome().contains(QStringLiteral("confirmed")));
	CHECK(scalar(a.values(), "limit") == QStringLiteral("77"));
	CHECK(!b.busy() && b.connected() && c.connected());
	CHECK(b.refresh() && c.refresh());
	h.pump();
	// What was typed stands over what this read brought, until it is left out (ID-2).
	CHECK(b.editing() && scalar(b.values(), "limit") == QStringLiteral("22"));
	CHECK(b.values()->data(member(b.values(), "limit"), ValueModel::NoteRole).toString() == QStringLiteral("Not applied \u00b7 device holds 77"));
	b.cancelEdit();
	CHECK(!b.editing() && scalar(b.values(), "limit") == QStringLiteral("77") && device.writes == writes + 1);
}

static void exactAndOwnedValues()
{
	constexpr std::array<std::uint32_t, 6> f32{0x7fc12345U, 0xffc23456U, 0x7f812345U,
	                                           0xff823456U, 0,           0x80000000U};
	constexpr std::array<std::uint64_t, 6> f64{0x7ff8123456789abcULL,
	                                           0xfff823456789abcdULL,
	                                           0x7ff0123456789abcULL,
	                                           0xfff023456789abcdULL,
	                                           0,
	                                           0x8000000000000000ULL};
	for (std::size_t i = 0; i < f32.size(); ++i) {
		Harness h;
		device.config.gain = std::bit_cast<float>(f32[i]);
		device.config.precise = std::bit_cast<double>(f64[i]);
		Provider provider{h.binding.get()};
		provider.setAllowMutations(true);
		select(provider, "Config");
		CHECK(provider.refresh());
		h.pump();
		const auto oldIndex = member(provider.values(), "serial");
		CHECK(oldIndex.isValid());
		CHECK(provider.beginEdit());
		CHECK(!edit(provider, "serial", "18446744073709551616") && !provider.canApply());
		CHECK(edit(provider, "serial", "9007199254740993"));
		CHECK(edit(provider, "offset", "-9223372036854775808"));
		CHECK(edit(provider, "limit", "101"));
		const auto packets = h.storage->packets;
		CHECK(provider.apply());
		h.pump();
		CHECK(h.storage->packets == packets + 2 && device.config.limit == 100);
		CHECK(device.config.serial == UINT64_C(9007199254740993) &&
		      device.config.offset == INT64_MIN);
		CHECK(std::bit_cast<std::uint32_t>(device.config.gain) == f32[i]);
		CHECK(std::bit_cast<std::uint64_t>(device.config.precise) == f64[i]);
		CHECK(!provider.values()->data(oldIndex).isValid());
		CHECK(scalar(provider.values(), "serial") == QStringLiteral("9007199254740993"));
	}
	Harness h;
	device.config.samples[129] = 31337;
	Provider provider{h.binding.get()};
	provider.setAllowMutations(true);
	select(provider, "Inspect");
	CHECK(edit(provider, "multiplier", "4"));
	CHECK(provider.callService());
	h.pump();
	CHECK(provider.responses()->rowCount() == 1 && !provider.serviceResponseEndpoint().isEmpty());
	const auto serial = member(provider.responses(), "serial");
	CHECK(serial.isValid());
	const auto expected = provider.responses()->data(serial, ValueModel::ValueRole);
	h.storage->rx.fill(std::byte{0xa5});
	h.storage->reply.fill(std::byte{0x5a});
	h.storage->scratch.fill(std::byte{0x77});
	device.config = {};
	CHECK(provider.responses()->data(serial, ValueModel::ValueRole) == expected);
	const auto samples = member(provider.responses(), "samples");
	CHECK(samples.isValid());
	// An array of scalars shows its elements eight to a grid row (DT-1),
	// fetched when opened; each grid row comes with its elements' rows.
	CHECK(provider.responses()->canFetchMore(samples));
	provider.responses()->fetchMore(samples);
	CHECK(provider.responses()->rowCount(samples) == 38);
	CHECK(provider.responses()->data(provider.responses()->index(37, 0, samples), ValueModel::NameRole).toString() == QStringLiteral("[296…299]"));
	CHECK(provider.responses()->data(provider.responses()->index(37, 0, samples), ValueModel::ItemCountRole).toInt() == 4);
	const auto first = provider.responses()->index(0, 0, samples);
	const auto second = provider.responses()->index(16, 0, samples);
	CHECK(provider.responses()->data(first, ValueModel::NameRole).toString() == QStringLiteral("[0…7]"));
	CHECK(provider.responses()->data(second, ValueModel::NameRole).toString() == QStringLiteral("[128…135]"));
	CHECK(provider.responses()->data(second, ValueModel::ItemCountRole).toInt() == 8);
	CHECK(provider.responses()->data(samples, ValueModel::ItemCountRole).toInt() == 300);
	CHECK(provider.responses()->data(second, ValueModel::GridRole).toBool());
	CHECK(provider.responses()->data(second, ValueModel::PathRole).toString() == QStringLiteral("samples[128…135]"));
	CHECK(provider.responses()->rowCount(second) == 8 && !provider.responses()->canFetchMore(second));
	CHECK(provider.responses()->data(provider.responses()->index(0, 0, second), ValueModel::NameRole).toString() ==
	      QStringLiteral("[128]"));
	CHECK(provider.responses()->data(provider.responses()->index(7, 0, second), ValueModel::NameRole).toString() ==
	      QStringLiteral("[135]"));
	CHECK(provider.responses()
	          ->data(provider.responses()->index(1, 0, second), ValueModel::ValueRole)
	          .toString() == QStringLiteral("31337"));
	CHECK(provider.responses()->data(second, ValueModel::GridCellsRole).toList().value(1).toMap().value(QStringLiteral("value")).toString() ==
	      QStringLiteral("31337"));
	// A path finds its row, through the grid row when it is an element's.
	auto* responses = qobject_cast<ValueModel*>(provider.responses());
	CHECK(responses);
	CHECK(responses->indexOfPath(QStringLiteral("samples[129]")) == responses->index(1, 0, second));
	CHECK(responses->pathOf(responses->index(1, 0, second)) == QStringLiteral("samples[129]"));
	CHECK(responses->deepest() >= 2);
	select(provider, "Ping");
	CHECK(provider.callService());
	h.pump();
	CHECK(provider.responses()->rowCount() == 0 && provider.serviceResponseEndpoint().isEmpty());
	select(provider, "Empty");
	CHECK(provider.callService());
	h.pump();
	CHECK(provider.responses()->rowCount() == 1 && !provider.serviceResponseEndpoint().isEmpty());
	CHECK(provider.responses()->rowCount(provider.responses()->index(0, 0)) == 0);
}

static void invalidatedRequestKeepsCategory()
{
	for (const bool service : {false, true}) {
		Harness h;
		Provider selected{h.binding.get()}, peer{h.binding.get()};
		selected.setAllowMutations(true);
		peer.setAllowMutations(true);
		select(selected, "Config");
		CHECK(selected.refresh());
		h.pump();
		CHECK(selected.values()->rowCount() == 1);
		select(selected, service ? "Inspect" : "Reset");
		CHECK(service ? selected.serviceSelected() : selected.commandSelected());
		CHECK(!selected.canRefresh());
		select(peer, "Reset");
		CHECK(peer.executeCommand());
		const auto reads = device.reads;
		const auto pending = h.storage->owner.pending();
		CHECK(service ? selected.serviceSelected() : selected.commandSelected());
		CHECK(service ? !selected.commandSelected() : !selected.serviceSelected());
		CHECK(!selected.canRefresh() && !selected.refresh());
		CHECK(!selected.canExecute() && !selected.canCallService());
		CHECK(device.reads == reads && h.storage->owner.pending() == pending);
		h.pump();
		CHECK(!selected.canRefresh() && !selected.refresh());
		CHECK(device.reads == reads && h.storage->owner.pending() == 0);
		// The same index may be stale after another panel changes the device.
		// Explicit selection reparses its initial arguments without device I/O.
		const auto packets = h.storage->packets;
		CHECK(selected.selectEndpoint(endpoint(selected, service ? "Inspect" : "Reset")));
		CHECK(service ? selected.canCallService() : selected.canExecute());
		CHECK(!selected.selectionRequiresDiscard());
		CHECK(h.storage->packets == packets && h.storage->owner.pending() == 0 &&
		      device.commands == 1 && device.services == 0);
	}
}

static void modelNotificationDeletion()
{
	for (const bool deleteProvider : {true, false}) {
		Harness h;
		auto targetStorage = std::make_shared<Backing>(18);
		auto* target = new Binding(targetStorage->owner, targetStorage);
		QPointer<Binding> aliveTarget(target);
		auto* provider = new Provider(h.binding.get());
		QPointer<Provider> alive(provider);
		bool deleted = false;
		QObject context;
		QObject::connect(provider->values(), &QAbstractItemModel::modelReset, &context, [&] {
			if (deleted)
				return;
			deleted = true;
			if (deleteProvider)
				delete provider;
			else
				delete target;
		});
		provider->setBinding(target);
		CHECK(deleted);
		if (deleteProvider)
			CHECK(!alive);
		else {
			CHECK(alive && !alive->connected() && !aliveTarget);
			delete provider;
		}
		if (aliveTarget) {
			aliveTarget->retire();
			CHECK(aliveTarget->drained());
			delete target;
		}
		h.binding->poll();
		CHECK(h.binding->drained());
	}
	Harness h;
	auto* provider = new Provider(h.binding.get());
	QPointer<Provider> alive(provider);
	QObject context;
	QObject::connect(provider, &Provider::readFinished, &context, [&](bool published) {
		CHECK(published);
		delete provider;
	});
	select(*provider, "Config");
	CHECK(provider->refresh());
	h.pump();
	CHECK(!alive);
	Provider peer{h.binding.get()};
	select(peer, "Config");
	CHECK(peer.refresh());
	h.pump();
	CHECK(peer.values()->rowCount() == 1 && peer.connected());
}

static constexpr const char* threePanels = R"qml(
import QtQuick
import QtQuick.Window
import QtQuick.Layouts
import Telemetry.UX
Window {
    width: 1800; height: 900; visible: true
    // The roles a panel's palette holds, as text: read back from a panel that
    // stands in this plain Window, which sets no palette of its own.
    function rolesOf(item) {
        const p = item.palette
        return [p.window, p.windowText, p.base, p.alternateBase, p.text, p.button, p.buttonText, p.highlight,
                p.highlightedText, p.placeholderText, p.mid, p.midlight, p.light, p.dark, p.shadow,
                p.toolTipBase, p.toolTipText].map(c => Qt.color(c).toString())
    }
    RowLayout {
        anchors.fill: parent
        Configurator { objectName: "panelA"; Layout.fillWidth: true; Layout.fillHeight: true; watchlistVisible: false; provider: providerA }
        Loader {
            objectName: "middle"; active: true; Layout.fillWidth: true; Layout.fillHeight: true
            sourceComponent: Component { ServicePanel { objectName: "panelB"; provider: providerB } }
        }
        FieldEditor { objectName: "panelC"; Layout.fillWidth: true; Layout.fillHeight: true; provider: providerC }
    }
}
)qml";

template<class Predicate>
static bool until(Predicate predicate)
{
	QElapsedTimer elapsed;
	elapsed.start();
	while (!predicate() && elapsed.elapsed() < 5000) {
		events();
		QTest::qWait(1);
	}
	return predicate();
}

static QQuickItem* visibleItem(QQuickItem* root, const QString& name,
                               const QString& scalarName = {})
{
	if (root->isVisible() && root->objectName() == name &&
	    (scalarName.isEmpty() || root->property("scalarName").toString() == scalarName))
		return root;
	for (auto* child : root->childItems())
		if (auto* found = visibleItem(child, name, scalarName))
			return found;
	return nullptr;
}

static QQuickItem* control(QQuickItem* scope, const char* name, const char* scalarName = "")
{
	QQuickItem* result = nullptr;
	const bool found = until([&] {
		result = visibleItem(scope, QString::fromLatin1(name), QString::fromLatin1(scalarName));
		return result && result->width() > 0 && result->height() > 0;
	});
	// Name what is missing: a check number alone does not say which control.
	if (!found)
		std::fprintf(stderr, "No visible control %s %s\n", name, scalarName);
	CHECK(found);
	return result;
}

static QQuickItem* endpointRow(QQuickItem* root, const QString& endpointName)
{
	if (root->isVisible() && root->objectName() == QStringLiteral("endpointRow") &&
	    root->property("name").toString() == endpointName &&
	    root->property("isEndpoint").toBool())
		return root;
	for (auto* child : root->childItems())
		if (auto* found = endpointRow(child, endpointName))
			return found;
	return nullptr;
}

static void typedSelectionInQml()
{
	Harness h;
	Provider p{h.binding.get()};
	QQmlEngine engine;
	engine.rootContext()->setContextProperty(QStringLiteral("realProvider"), &p);
	QQmlComponent component{&engine};
	component.setData(R"qml(import QtQuick
import QtQuick.Controls
import Telemetry.UX
ApplicationWindow { width: 500; height: 900; visible: true
    EndpointTreePanel { anchors.fill: parent; provider: realProvider }
})qml", QUrl{QStringLiteral("qrc:/Selection.qml")});
	if (component.isError())
		std::fprintf(stderr, "%s\n", qPrintable(component.errorString()));
	std::unique_ptr<QObject> root{component.create()};
	CHECK(root);
	auto* window = qobject_cast<QQuickWindow*>(root.get());
	CHECK(window);
	QQuickItem* field = nullptr;
	QQuickItem* command = nullptr;
	CHECK(until([&] {
		field = endpointRow(window->contentItem(), QStringLiteral("Config"));
		command = endpointRow(window->contentItem(), QStringLiteral("Serial"));
		return field && command;
	}));
	CHECK(p.selectEndpoint(endpoint(p, "Config")));
	CHECK(until([&] { return field->property("highlighted").toBool(); }));
	CHECK(!command->property("highlighted").toBool());
	CHECK(p.refresh());
	CHECK(!p.selectEndpoint(endpoint(p, "Serial")));
	CHECK(field->property("highlighted").toBool() && !command->property("highlighted").toBool());
	h.pump();
	CHECK(p.selectEndpoint(endpoint(p, "Serial")));
	CHECK(until([&] { return command->property("highlighted").toBool(); }));
	CHECK(!field->property("highlighted").toBool());
	h.binding->retire();
	h.storage->owner.invalidate();
	h.storage->owner.process(h.storage->now);
	h.binding->poll();
	events();
	CHECK(!p.selectedEndpointIndex().isValid());
}

static bool inside(QQuickItem& item, QQuickItem& scope)
{
	const auto bounds = item.mapRectToItem(&scope, QRectF{0, 0, item.width(), item.height()});
	return bounds.left() >= -0.5 && bounds.top() >= -0.5 && bounds.right() <= scope.width() + 0.5 &&
	       bounds.bottom() <= scope.height() + 0.5;
}

static void click(QQuickWindow& window, QQuickItem& item, QQuickItem* scope = nullptr)
{
	CHECK(item.isVisible() && item.isEnabled());
	// A control that has just appeared (Apply, with the draft) is placed by its
	// layouts' next polish; an offscreen window may not have drawn it yet.
	for (auto* ancestor = &item; ancestor; ancestor = ancestor->parentItem())
		ancestor->ensurePolished();
	events();
	CHECK(inside(item, *window.contentItem()));
	auto* owner = scope ? scope : item.parentItem();
	CHECK(owner && inside(item, *owner));
	const auto point = item.mapToScene(QPointF{item.width() / 2, item.height() / 2}).toPoint();
	CHECK(point.x() >= 0 && point.x() < window.width() && point.y() >= 0 &&
	      point.y() < window.height());
	QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, point);
	events();
}

// DT-1 on screen: Config.samples, 300 values, shows eight to a grid row in
// the wide panel, the row's name its first index. A cell tapped opens its
// editor, typed text goes into the draft, Tab moves to the next cell and
// Escape closes it; Right and Left move the current cell. In the 520 px panel
// every number stays whole. Nothing is sent. TELEMETRY_GRID_SHOTS names a
// folder for the window's pictures.
static QList<QQuickItem*> allItems(QQuickItem* root, const QString& name)
{
	QList<QQuickItem*> out;
	if (root->isVisible() && root->objectName() == name)
		out << root;
	for (auto* child : root->childItems())
		out << allItems(child, name);
	return out;
}

static void gridJourney()
{
	Harness h;
	Provider config{h.binding.get()}, value{h.binding.get()};
	select(config, "Config");
	select(value, "Config");
	QQmlEngine engine;
	engine.rootContext()->setContextProperty(QStringLiteral("configProvider"), &config);
	engine.rootContext()->setContextProperty(QStringLiteral("valueProvider"), &value);
	QQmlComponent component{&engine, QUrl::fromLocalFile(QStringLiteral(DYNAMIC_QML_EXAMPLE_MAIN))};
	std::unique_ptr<QObject> root{component.create()};
	auto* window = qobject_cast<QQuickWindow*>(root.get());
	CHECK(window);
	auto* configPanel = control(window->contentItem(), "configPanel");
	auto* valuePanel = control(window->contentItem(), "valuePanel");
	const QString shots = qEnvironmentVariable("TELEMETRY_GRID_SHOTS");
	if (!shots.isEmpty()) {
		auto* definitions = control(configPanel, "metadataTree");
		CHECK(until([&] { return definitions->property("rows").toInt() > 0; }));
		for (int row = 0; row < definitions->property("rows").toInt(); ++row)
			QMetaObject::invokeMethod(definitions, "expand", Q_ARG(int, row));
		QTest::qWait(200);
		window->grabWindow().save(shots + QStringLiteral("/grid-before-read.png"));
	}
	// The reads the picked Fields started by themselves.
	h.pump();
	click(*window, *control(window->contentItem(), "configMutationsCheck"));
	click(*window, *control(configPanel, "refreshButton"), configPanel);
	h.pump();
	click(*window, *control(valuePanel, "refreshButton"), valuePanel);
	h.pump();
	CHECK(config.canEdit());
	// Open samples in both panels: its grid rows come.
	for (auto* panel : {configPanel, valuePanel}) {
		auto* provider = panel == configPanel ? &config : &value;
		auto* values = provider->values();
		const auto samples = member(values, "samples");
		CHECK(samples.isValid());
		if (values->canFetchMore(samples))
			values->fetchMore(samples);
		auto* tree = control(panel, "valueTree");
		CHECK(QMetaObject::invokeMethod(tree, "expandToIndex", Q_ARG(QModelIndex, values->index(0, 0, samples))));
		CHECK(until([&] { return !allItems(panel, QStringLiteral("gridCells")).isEmpty(); }));
	}
	auto* wide = allItems(configPanel, QStringLiteral("gridCells")).value(0);
	CHECK(wide && wide->property("count").toInt() == 8 && wide->property("perLine").toInt() == 8);
	// The open array carries the offsets over its cells, each over its column.
	auto* offsets = allItems(configPanel, QStringLiteral("gridOffsets")).value(0);
	CHECK(offsets);
	const auto marks = allItems(offsets, QStringLiteral("gridOffset"));
	const auto firstCells = allItems(wide, QStringLiteral("gridCell"));
	CHECK(marks.size() == 8 && marks[3]->property("text").toString() == QStringLiteral("+3") && firstCells.size() == 8);
	for (int i = 0; i < 8; ++i)
		CHECK(std::abs(marks[i]->mapToScene(QPointF(marks[i]->width(), 0)).x() -
		               firstCells[i]->mapToScene(QPointF(firstCells[i]->width(), 0)).x()) < 1.0);
	// The row's name is its first index; its type the elements'.
	auto* row = wide;
	while (row && row->objectName() != QStringLiteral("valueRow"))
		row = row->parentItem();
	CHECK(row && row->property("cellName").toString() == QStringLiteral("[0]") &&
	      row->property("cellType").toString().isEmpty());
	CHECK(!row->property("expanded").toBool());
	if (!shots.isEmpty())
		window->grabWindow().save(shots + QStringLiteral("/grid-1400.png"));
	// Every cell of a line at one height, in order left to right, none cut.
	const auto cells = allItems(wide, QStringLiteral("gridCell"));
	CHECK(cells.size() == 8);
	for (int i = 1; i < cells.size(); ++i)
		CHECK(cells[i]->mapToScene(QPointF(0, 0)).y() == cells[0]->mapToScene(QPointF(0, 0)).y() &&
		      cells[i]->mapToScene(QPointF(0, 0)).x() > cells[i - 1]->mapToScene(QPointF(0, 0)).x());
	// A cell tapped opens its editor; the text goes into the draft; Tab moves on.
	click(*window, *cells[1], wide);
	auto* editor = control(wide, "scalarEditor");
	CHECK(until([&] { return editor->hasActiveFocus(); }));
	QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
	QTest::keyClick(window, Qt::Key_5);
	QTest::keyClick(window, Qt::Key_Tab);
	events();
	auto* values = config.values();
	QModelIndex element;
	CHECK(QMetaObject::invokeMethod(values, "indexOfPath", Q_RETURN_ARG(QModelIndex, element),
	                                Q_ARG(QString, QStringLiteral("samples[1]"))));
	CHECK(element.isValid() && values->data(element, ValueModel::EditorTextRole).toString() == QStringLiteral("5") &&
	      config.editing());
	wide = allItems(configPanel, QStringLiteral("gridCells")).value(0);
	CHECK(wide && wide->property("editing").toInt() == 2 && wide->property("editorOpen").toBool());
	if (!shots.isEmpty())
		window->grabWindow().save(shots + QStringLiteral("/grid-editing-1400.png"));
	QTest::keyClick(window, Qt::Key_Escape);
	events();
	CHECK(!wide->property("editorOpen").toBool());
	// Right and Left move the current cell, the table keeping its column.
	auto* tree = control(configPanel, "valueTree");
	tree->forceActiveFocus();
	CHECK(QMetaObject::invokeMethod(tree, "expandToIndex", Q_ARG(QModelIndex, values->index(0, 0, member(values, "samples")))));
	events();
	const int column = tree->property("gridColumn").toInt();
	QTest::keyClick(window, Qt::Key_Right);
	events();
	if (row->property("current").toBool())
		CHECK(tree->property("gridColumn").toInt() == std::min(column + 1, 7));
	CHECK(device.writes == 0 && h.storage->owner.pending() == 0);
	config.cancelEdit();
	// The 520 px panel: every number whole, fewer to a line if they must.
	auto* narrow = allItems(valuePanel, QStringLiteral("gridCells")).value(0);
	CHECK(narrow && narrow->property("perLine").toInt() >= 1 &&
	      narrow->property("cellWidth").toReal() + 0.5 >= narrow->property("widest").toReal());
	if (!shots.isEmpty())
		window->grabWindow().save(shots + QStringLiteral("/grid-520.png"));
	// One wide number read in: every grid row of the table takes its width,
	// fewer to a line where they must, so the cells still line up and the
	// number is never cut.
	device.config.samples[2] = 65535;
	click(*window, *control(configPanel, "refreshButton"), configPanel);
	h.pump();
	click(*window, *control(valuePanel, "refreshButton"), valuePanel);
	h.pump();
	for (auto* panel : {configPanel, valuePanel}) {
		auto* provider = panel == configPanel ? &config : &value;
		auto* shown = provider->values();
		const auto samples = member(shown, "samples");
		if (shown->canFetchMore(samples))
			shown->fetchMore(samples);
		auto* table = control(panel, "valueTree");
		CHECK(QMetaObject::invokeMethod(table, "expandToIndex", Q_ARG(QModelIndex, shown->index(0, 0, samples))));
		CHECK(until([&] {
			const auto rows = allItems(panel, QStringLiteral("gridCells"));
			const auto first = rows.isEmpty() ? QList<QQuickItem*>{} : allItems(rows[0], QStringLiteral("gridCellValue"));
			return rows.size() >= 3 && first.size() == 8 && first[2]->property("text").toString() == QStringLiteral("65535");
		}));
		const auto rows = allItems(panel, QStringLiteral("gridCells"));
		for (auto* one : rows)
			CHECK(one->property("perLine").toInt() == rows[0]->property("perLine").toInt() &&
			      std::abs(one->property("cellWidth").toReal() - rows[0]->property("cellWidth").toReal()) < 0.5 &&
			      one->property("cellWidth").toReal() + 0.5 >= one->property("widest").toReal());
		const auto first = allItems(rows[0], QStringLiteral("gridCellValue"));
		CHECK(!first[2]->property("truncated").toBool() &&
		      first[2]->property("contentWidth").toReal() <= first[2]->width() + 0.5);
	}
	if (!shots.isEmpty()) {
		QTest::qWait(100);
		window->grabWindow().save(shots + QStringLiteral("/grid-wide-value.png"));
		// Narrower: the configuration panel near 280 px wide.
		window->setWidth(820);
		QTest::qWait(300);
		window->grabWindow().save(shots + QStringLiteral("/grid-narrow.png"));
		window->setWidth(1400);
		QTest::qWait(100);
	}
}

static void actualExampleInputJourney()
{
	Harness h;
	Provider config{h.binding.get()}, value{h.binding.get()};
	select(config, "Config");
	select(value, "Config");
	QQmlEngine engine;
	engine.rootContext()->setContextProperty(QStringLiteral("configProvider"), &config);
	engine.rootContext()->setContextProperty(QStringLiteral("valueProvider"), &value);
	QQmlComponent component{&engine, QUrl::fromLocalFile(QStringLiteral(DYNAMIC_QML_EXAMPLE_MAIN))};
	if (component.isError())
		std::fprintf(stderr, "%s\n", qPrintable(component.errorString()));
	std::unique_ptr<QObject> root{component.create()};
	CHECK(root);
	auto* window = qobject_cast<QQuickWindow*>(root.get());
	CHECK(window);
	CHECK(window->width() == 1400 && window->height() == 820);
	auto* configPanel = control(window->contentItem(), "configPanel");
	auto* valuePanel = control(window->contentItem(), "valuePanel");
	CHECK(until([&] {
		return configPanel->width() >= 800 && valuePanel->width() >= 480 &&
		       valuePanel->width() <= 520.5;
	}));
	auto* configPermission = control(window->contentItem(), "configMutationsCheck");
	auto* valuePermission = control(window->contentItem(), "valueMutationsCheck");
	CHECK(!config.allowMutations() && !value.allowMutations());
	CHECK(!configPermission->property("checked").toBool() &&
	      !valuePermission->property("checked").toBool());
	// Each panel's Field is picked, so with changes off it is read by itself,
	// one read for each, and Details shows its table of values.
	CHECK(until([&] { return h.storage->owner.pending() == 2; }));
	h.pump();
	CHECK(h.storage->owner.pending() == 0 && device.reads == 2 && device.writes == 0);
	for (auto* panel : {configPanel, valuePanel}) {
		auto* values = control(panel, "valueTree");
		CHECK(until([&] { return values->property("rows").toInt() > 0; }));
	}
	click(*window, *configPermission);
	CHECK(config.allowMutations() && !value.allowMutations());
	CHECK(configPermission->property("checked").toBool() &&
	      !valuePermission->property("checked").toBool());
	click(*window, *control(valuePanel, "refreshButton"), valuePanel);
	h.pump();
	CHECK(value.values()->rowCount() == 1 && !value.canEdit());
	click(*window, *control(configPanel, "refreshButton"), configPanel);
	h.pump();
	std::fprintf(
	    stderr,
	    "Dynamic QML actual input afterRefresh: allowed=%u canEdit=%u rows=%d peerRows=%d reads=%u status=%s\n",
	    config.allowMutations(), config.canEdit(), config.values()->rowCount(),
	    value.values()->rowCount(), device.reads, qPrintable(config.statusText()));
	CHECK(config.canEdit() && value.values()->rowCount() == 1);
	// No Edit button: the cell is the editor, and the draft opens with the
	// first change (BA-4).
	CHECK(!visibleItem(configPanel, QStringLiteral("editButton")) && !config.editing());
	CHECK(!visibleItem(configPanel, QStringLiteral("applyButton")));
	click(*window, *control(configPanel, "valueText", "limit"), configPanel);
	auto* editor = control(configPanel, "scalarEditor", "limit");
	CHECK(until([&] {
		return editor->hasActiveFocus();
	}));
	CHECK(!config.editing());
	QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
	QTest::keyClick(window, Qt::Key_Backspace);
	for (const char letter : QByteArray{"101"})
		QTest::keyClick(window, letter);
	CHECK(editor->property("text").toString() == QStringLiteral("101"));
	CHECK(config.editing() && !value.editing());
	CHECK(editor->hasActiveFocus() && config.canApply()); // No Enter or signal invocation.
	const auto packets = h.storage->packets, reads = device.reads, writes = device.writes;
	QSignalSpy completion(&config, SIGNAL(applyFinished(bool)));
	CHECK(completion.isValid());
	click(*window, *control(configPanel, "applyButton"), configPanel);
	CHECK(config.busy() && value.values()->rowCount() == 0 && !value.canEdit());
	h.pump();
	CHECK(device.writes == writes + 1 && device.reads == reads + 1);
	CHECK(h.storage->packets == packets + 2 && device.config.limit == 100);
	CHECK(scalar(config.values(), "limit") == QStringLiteral("100"));
	CHECK(config.writeOutcome().contains(QStringLiteral("confirmed")));
	CHECK(completion.size() == 1 && completion.front().front().toBool());
	CHECK(value.values()->rowCount() == 0 && !value.allowMutations());
	click(*window, *configPermission);
	CHECK(!config.allowMutations() && !config.canEdit());
	click(*window, *valuePermission);
	CHECK(value.allowMutations() && !config.allowMutations());
	click(*window, *control(valuePanel, "refreshButton"), valuePanel);
	h.pump();
	CHECK(value.canEdit() && value.values()->rowCount() == 1);
	select(config, "Ping");
	events();
	// A Service that takes nothing says so on one quiet line under its
	// heading, and line 2 no longer does.
	CHECK(control(configPanel, "noArgumentsLabel")->property("text").toString() == QStringLiteral("No request values."));
	CHECK(!control(configPanel, "endpointSelectionInfo")->property("text").toString().contains(QStringLiteral("no arguments")));
	// No sentence tells how to fill the response: its heading stands, and
	// without the schema (this host gives none) nothing under it.
	CHECK(control(configPanel, "responseTableHeader"));
	CHECK(!visibleItem(configPanel, QStringLiteral("emptyResponseLabel")));
	CHECK(!config.canCallService());
	root.reset();
	events();
	CHECK(warnings == 0);
	std::printf(
	    "Dynamic QML actual example optIn=isolated writes=1 readbacks=1 geometry=valid warnings=0\n");
}

// The visible rows of one table of a panel, top down, as "name|type|value" lines.
static void collectRows(QQuickItem* root, const QString& objectName, QList<QQuickItem*>& out)
{
	if (root->isVisible() && root->objectName() == objectName && root->width() > 0)
		out.append(root);
	for (auto* child : root->childItems())
		collectRows(child, objectName, out);
}

static QStringList tableRows(QQuickItem* panel, const QString& objectName)
{
	QList<QQuickItem*> rows;
	collectRows(panel, objectName, rows);
	std::sort(rows.begin(), rows.end(), [&](QQuickItem* a, QQuickItem* b) {
		return a->mapToItem(panel, QPointF{}).y() < b->mapToItem(panel, QPointF{}).y();
	});
	QStringList lines;
	for (auto* row : rows)
		lines << row->property("cellName").toString() + QStringLiteral("|") + row->property("cellType").toString() +
		             QStringLiteral("|") + row->property("cellValue").toString();
	return lines;
}

// Every frame the window draws while watched, read after polish and before
// the scene is synced: a frame is right when it shows the Field's definition
// (as it was before the read) or its values (`values`), and the other table
// nothing. Settled looks alone miss a state a few frames long: the first Read
// of a struct Field drew its root closed for 87 ms before the fold restore
// laid the table out at once.
struct FrameWatch {
	QQuickItem* panel;
	QStringList values, definition;
	int frames = 0, wrong = 0;
	QMetaObject::Connection connection;
	FrameWatch(QQuickWindow& window, QQuickItem* watched, QStringList shownValues, QStringList shownDefinition)
	    : panel(watched), values(std::move(shownValues)), definition(std::move(shownDefinition))
	{
		connection = QObject::connect(&window, &QQuickWindow::afterAnimating, &window, [this] {
			const auto names = [this](const QString& rowName) {
				QStringList out;
				for (const auto& line : tableRows(panel, rowName))
					out << line.section(QLatin1Char('|'), 0, 0);
				return out;
			};
			const auto shownValues = names(QStringLiteral("valueRow"));
			const auto shownDefinition = names(QStringLiteral("endpointRow"));
			++frames;
			if (!(shownValues == values && shownDefinition.isEmpty()) &&
			    !(shownDefinition == definition && shownValues.isEmpty()) && ++wrong == 1)
				std::fprintf(stderr, "frame %d: values [%s] definition [%s]\n", frames,
				             qPrintable(shownValues.join(QStringLiteral(", "))),
				             qPrintable(shownDefinition.join(QStringLiteral(", "))));
		});
	}
	bool rightThroughout()
	{
		QObject::disconnect(connection);
		return frames > 0 && wrong == 0;
	}
	~FrameWatch() { QObject::disconnect(connection); }
};

// The Details panel (EndpointPanel) inside a host: the pane that holds its
// one scroll.
static QQuickItem* detailsOf(QQuickItem* scope)
{
	auto* body = control(scope, "endpointBodyScroll");
	for (auto* item = body; item; item = item->parentItem())
		if (item->property("statusFlashes").isValid())
			return item;
	CHECK(false);
	return nullptr;
}

// A Service's Response, seen through the real panel: its structure before any
// call, the value after one, the value after another, and no row twice; the
// button and the status line while it runs, the time and a changed value
// flashing once.
static void serviceResponseJourney()
{
	// Known by its descriptor, so line 2 can say which one its IDs are for.
	Harness h{QStringLiteral("0x5EEDF1A9C0FFEE11")};
	giveSchema(h);
	Provider config{h.binding.get()}, value{h.binding.get()};
	select(config, "Config");
	select(value, "Config");
	QQmlEngine engine;
	engine.rootContext()->setContextProperty(QStringLiteral("configProvider"), &config);
	engine.rootContext()->setContextProperty(QStringLiteral("valueProvider"), &value);
	QQmlComponent component{&engine, QUrl::fromLocalFile(QStringLiteral(DYNAMIC_QML_EXAMPLE_MAIN))};
	if (component.isError())
		std::fprintf(stderr, "%s\n", qPrintable(component.errorString()));
	std::unique_ptr<QObject> root{component.create()};
	CHECK(root);
	auto* window = qobject_cast<QQuickWindow*>(root.get());
	CHECK(window);
	auto* panel = control(window->contentItem(), "configPanel");
	// The reads the picked Fields started by themselves.
	events();
	h.pump();
	click(*window, *control(window->contentItem(), "configMutationsCheck"));
	CHECK(config.allowMutations());
	select(config, "Scale");
	const auto response = [&] {
		events();
		QTest::qWait(60);
		events();
		return tableRows(panel, QStringLiteral("responseRow"));
	};
	auto* details = detailsOf(panel);
	const auto status = [&] { return control(panel, "endpointStatusLine")->property("text").toString(); };
	// Before any call the Response shows its whole structure, "–" for the
	// value; the status line says the state, once.
	const bool shaped = until([&] { return response() == QStringList{QStringLiteral("result|f32|\u2013")}; });
	if (!shaped)
		std::fprintf(stderr, "Response before a call: %s (rows %d)\n", qPrintable(response().join(QStringLiteral("; "))),
		             config.responses()->rowCount());
	CHECK(shaped);
	CHECK(status() == QStringLiteral("Not called yet"));
	CHECK(!visibleItem(panel, QStringLiteral("emptyResponseLabel")));
	// Its unit and its range come from the reply's type, before a call too;
	// "–" has no unit after it, and a default or a step is not said of a reply.
	const auto answer = [&](const char* name) { return control(panel, "responseCell", "result")->property(name); };
	CHECK(answer("unit").toString() == QStringLiteral("V") && answer("beyond").toInt() == 0);
	CHECK(answer("limitsHint").toString() == QStringLiteral("Range 0 to 6 V"));
	// Line 2 ends with the ID in both forms (NT-1): "group:entry" and the
	// packed word on the wire.
	const auto idWords = [&] {
		const auto info = config.selectionInfo();
		const auto text = info.value(QStringLiteral("idText")).toString();
		const auto wire = info.value(QStringLiteral("idWire")).toString();
		const bool shaped = QRegularExpression(QStringLiteral("^\\d+:\\d+$")).match(text).hasMatch() &&
		                    QRegularExpression(QStringLiteral("^0x[0-9a-f]{8}$")).match(wire).hasMatch();
		return shaped ? QStringLiteral(" \u00b7 ID %1 (%2)").arg(text, wire) : QStringLiteral(" \u00b7 no ID");
	};
	CHECK(control(panel, "endpointSelectionInfo")->property("text").toString() ==
	      QStringLiteral("Service \u00b7 (dynamic_qml_fixture::ScaleRequest) -> dynamic_qml_fixture::ScaleResult "
	                     "\u00b7 8-byte request") + idWords());
	// Its tooltip names the descriptor the ID is for: IDs change with the model.
	{
		const auto print = config.selectionInfo().value(QStringLiteral("fingerprint")).toString();
		auto* tip = control(panel, "endpointSelectionInfo")->findChild<QObject*>(QStringLiteral("endpointSelectionInfoToolTip"));
		CHECK(!print.isEmpty() && tip &&
		      tip->property("text").toString().endsWith(
		          QStringLiteral("\nThe ID is for descriptor %1; it changes when the device's model changes.").arg(print)));
	}
	CHECK(edit(config, "value", "0"));
	CHECK(edit(config, "factor", "0"));
	auto* call = control(panel, "callServiceButton");
	const int flashesBefore = details->property("statusFlashes").toInt();
	click(*window, *call, panel);
	// In flight: the button and the status line say so, the button is off,
	// and the tables stay as they were.
	CHECK(call->property("text").toString() == QStringLiteral("Calling\u2026") && !call->isEnabled());
	CHECK(status() == QStringLiteral("Calling\u2026"));
	CHECK(response() == QStringList{QStringLiteral("result|f32|\u2013")});
	CHECK(tableRows(panel, QStringLiteral("valueRow")).size() == 2);
	h.pump();
	CHECK(until([&] { return response() == QStringList{QStringLiteral("result|f32|0")}; }));
	CHECK(call->property("text").toString() == QStringLiteral("Call"));
	static const QRegularExpression called(QStringLiteral("^Called \\d\\d:\\d\\d:\\d\\d \u00b7 took \\d+ ms$"));
	CHECK(called.match(status()).hasMatch());
	CHECK(details->property("statusFlashes").toInt() == flashesBefore + 1);
	// The first value after "–" is new, not changed: nothing flashes.
	CHECK(control(panel, "responseCell", "result")->property("flashes").toInt() == 0);
	CHECK(edit(config, "value", "2"));
	CHECK(edit(config, "factor", "4"));
	click(*window, *control(panel, "callServiceButton"), panel);
	h.pump();
	CHECK(until([&] { return response() == QStringList{QStringLiteral("result|f32|8")}; }));
	// 0 became 8: the cell flashes once.
	CHECK(until([&] { return control(panel, "responseCell", "result")->property("flashes").toInt() == 1; }));
	// Past the reply's range: said so, as of any reading.
	CHECK(answer("beyond").toInt() == 1 && answer("outOfRange").toBool());
	CHECK(answer("beyondWords").toString() == QStringLiteral("Above the device's range, 0 to 6 V"));
	// Alt+Enter on it: the reply's own value, by a name no path is taken from.
	{
		auto* tree = control(panel, "responseTree");
		tree->forceActiveFocus();
		QTest::keyClick(window, Qt::Key_Home);
		events();
		QTest::keyClick(window, Qt::Key_Return, Qt::AltModifier);
		auto* popup = details->findChild<QObject*>(QStringLiteral("valueProperties"));
		CHECK(popup && until([&] { return popup->property("opened").toBool(); }));
		const auto facts = popup->property("value").toMap();
		CHECK(facts.value(QStringLiteral("path")).toString() == config.selection() + QStringLiteral(" response: result"));
		CHECK(facts.value(QStringLiteral("unit")).toString() == QStringLiteral("V") &&
		      facts.value(QStringLiteral("range")).toString() == QStringLiteral("0 to 6 V") &&
		      facts.value(QStringLiteral("typeText")).toString() == QStringLiteral("f32"));
		CHECK(!facts.contains(QStringLiteral("defaultWords")) && !facts.contains(QStringLiteral("step")));
		CHECK(facts.value(QStringLiteral("beyondWords")).toString() == answer("beyondWords").toString());
		auto* copy = details->findChild<QQuickItem*>(QStringLiteral("valuePropertiesCopy"));
		CHECK(copy && !copy->isVisible());
		if (const auto shots = qEnvironmentVariable("TELEMETRY_GRID_SHOTS"); !shots.isEmpty())
			window->grabWindow().save(shots + QStringLiteral("/reply-properties.png"));
		QTest::keyClick(window, Qt::Key_Escape);
		CHECK(until([&] { return !popup->property("visible").toBool() && tree->hasActiveFocus(); }));
	}
	// The same call again: the time flashes, the unchanged value does not.
	const int flashesAgain = details->property("statusFlashes").toInt();
	click(*window, *control(panel, "callServiceButton"), panel);
	h.pump();
	CHECK(until([&] { return details->property("statusFlashes").toInt() == flashesAgain + 1; }));
	events();
	QTest::qWait(60);
	CHECK(control(panel, "responseCell", "result")->property("flashes").toInt() == 0);
	CHECK(!visibleItem(panel, QStringLiteral("emptyResponseLabel")));
	// A Service that takes nothing and returns nothing: each heading with
	// one quiet line, and line 2 says only its signature.
	select(config, "Ping");
	events();
	CHECK(control(panel, "noArgumentsLabel")->property("text").toString() == QStringLiteral("No request values."));
	CHECK(control(panel, "noResponseLabel")->property("text").toString() == QStringLiteral("No response values."));
	CHECK(control(panel, "endpointSelectionInfo")->property("text").toString() == QStringLiteral("Service \u00b7 () -> ()") + idWords());
	CHECK(!visibleItem(panel, QStringLiteral("responseRow")) && !visibleItem(panel, QStringLiteral("valueRow")));
	CHECK(status() == QStringLiteral("Not called yet"));
	root.reset();
	events();
}

// A struct Field before and after its first Read, through the real panel:
// its whole structure with "–" before; on the first press of Read exactly
// its root and its members, once each, and the same on the second (the
// owner saw the members doubled around the first press); the button and
// the status line while it runs; the time and the changed value flashing.
static void fieldReadJourney()
{
	Harness h;
	giveSchema(h);
	Provider config{h.binding.get()}, value{h.binding.get()};
	select(config, "Config");
	select(value, "Config");
	QQmlEngine engine;
	engine.rootContext()->setContextProperty(QStringLiteral("configProvider"), &config);
	engine.rootContext()->setContextProperty(QStringLiteral("valueProvider"), &value);
	QQmlComponent component{&engine, QUrl::fromLocalFile(QStringLiteral(DYNAMIC_QML_EXAMPLE_MAIN))};
	if (component.isError())
		std::fprintf(stderr, "%s\n", qPrintable(component.errorString()));
	std::unique_ptr<QObject> root{component.create()};
	CHECK(root);
	auto* window = qobject_cast<QQuickWindow*>(root.get());
	CHECK(window);
	auto* panel = control(window->contentItem(), "configPanel");
	auto* details = detailsOf(panel);
	const QStringList members{QStringLiteral("serial"), QStringLiteral("offset"), QStringLiteral("gain"),
	                          QStringLiteral("precise"), QStringLiteral("limit"), QStringLiteral("mode"),
	                          QStringLiteral("samples")};
	const auto settled = [&](const QString& rowName) {
		events();
		QTest::qWait(60);
		events();
		return tableRows(details, rowName);
	};
	const auto names = [](const QStringList& lines) {
		QStringList out;
		for (const auto& line : lines)
			out << line.section(QLatin1Char('|'), 0, 0);
		return out;
	};
	const auto status = [&] { return control(panel, "endpointStatusLine")->property("text").toString(); };
	// On the way, the read the picked Field started by itself: the table the
	// values will take - the root open and every member under it, "–" where
	// each value will be - and the status line says it once. Its members come
	// from the host's schema (no previews here).
	const QStringList once = QStringList{QStringLiteral("Config")} + members;
	CHECK(until([&] { return names(settled(QStringLiteral("valueRow"))) == once; }));
	CHECK(settled(QStringLiteral("endpointRow")).isEmpty());
	CHECK(status() == QStringLiteral("Reading\u2026"));
	CHECK(config.values()->rowCount() == 1 && config.values()->property("shape").toBool());
	{
		const auto lines = settled(QStringLiteral("valueRow"));
		int dashes = 0;
		for (const auto& line : lines)
			dashes += line.endsWith(QStringLiteral("|\u2013")) ? 1 : 0;
		// Every scalar member "–".
		CHECK(dashes == int(members.size()) - 1);
	}
	{
		// The folded array says it where its summary will stand.
		int folded = 0;
		for (auto* summary : allItems(panel, QStringLiteral("foldedSummary")))
			folded += summary->property("text").toString() == QStringLiteral("\u2013") ? 1 : 0;
		CHECK(folded == 1);
	}
	auto* read = control(panel, "refreshButton");
	CHECK(device.reads == 0);
	// Every frame drawn holds that one table.
	FrameWatch firstPress{*window, details, once, {}};
	// In flight: "Reading…", off, and the same message on the status line.
	CHECK(read->property("text").toString() == QStringLiteral("Reading\u2026") && !read->isEnabled());
	CHECK(status() == QStringLiteral("Reading\u2026"));
	h.pump();
	// The first read: the root and its members, each once, in the table
	// of values that takes the definition's place - in every frame drawn.
	CHECK(until([&] { return names(settled(QStringLiteral("valueRow"))) == once; }));
	for (int round = 0; round < 6; ++round)
		CHECK(names(settled(QStringLiteral("valueRow"))) == once);
	CHECK(settled(QStringLiteral("endpointRow")).isEmpty());
	CHECK(firstPress.rightThroughout());
	static const QRegularExpression readWords(QStringLiteral("^Read (\\d\\d:\\d\\d:\\d\\d) \u00b7 took \\d+ ms$"));
	const auto first = readWords.match(status());
	CHECK(first.hasMatch());
	CHECK(read->property("text").toString() == QStringLiteral("Read") && read->isEnabled());
	const int flashes = details->property("statusFlashes").toInt();
	CHECK(flashes >= 1);
	// A second press a second later, with gain changed on the device: the
	// same rows once each, a new time that flashes, gain flashing and limit not.
	const auto second = QTime::currentTime().second();
	CHECK(until([&] { return QTime::currentTime().second() != second; }));
	device.config.gain = 2.5f;
	// The same Field read again keeps its rows: the values change in place,
	// with no reset (DT-2).
	QSignalSpy resets(config.values(), &QAbstractItemModel::modelReset);
	click(*window, *control(panel, "refreshButton"), panel);
	h.pump();
	CHECK(until([&] { return scalar(config.values(), "gain") == QStringLiteral("2.5"); }));
	for (int round = 0; round < 6; ++round)
		CHECK(names(settled(QStringLiteral("valueRow"))) == once);
	CHECK(resets.isEmpty());
	const auto again = readWords.match(status());
	CHECK(again.hasMatch() && again.captured(1) != first.captured(1));
	CHECK(details->property("statusFlashes").toInt() == flashes + 1);
	CHECK(until([&] { return control(panel, "valueCell", "gain")->property("flashes").toInt() == 1; }));
	CHECK(control(panel, "valueCell", "limit")->property("flashes").toInt() == 0);
	// Another Field and back: no row is current that the user did not choose.
	select(config, "Serial");
	events();
	h.pump();
	select(config, "Config");
	// Picking another lets the values go: the same table again, with dashes,
	// while it is read again.
	CHECK(until([&] { return names(settled(QStringLiteral("valueRow"))) == once; }));
	CHECK(settled(QStringLiteral("endpointRow")).isEmpty());
	{
		QList<QQuickItem*> rows;
		collectRows(details, QStringLiteral("valueRow"), rows);
		for (auto* row : rows)
			CHECK(!row->property("current").toBool());
	}
	root.reset();
	events();
	CHECK(warnings == 0);
	std::printf("Dynamic QML Field read journey rows=%d reads=%u warnings=0\n", int(once.size()), device.reads);
}

// The same first Read where the host gives no schema: Details shows the
// Field's definition, then the table of values in its place - one row per
// member on the first press and on every press after it, never twice.
static void fieldReadFromDefinition()
{
	Harness h;
	Provider config{h.binding.get()}, value{h.binding.get()};
	select(config, "Config");
	select(value, "Config");
	QQmlEngine engine;
	engine.rootContext()->setContextProperty(QStringLiteral("configProvider"), &config);
	engine.rootContext()->setContextProperty(QStringLiteral("valueProvider"), &value);
	QQmlComponent component{&engine, QUrl::fromLocalFile(QStringLiteral(DYNAMIC_QML_EXAMPLE_MAIN))};
	std::unique_ptr<QObject> root{component.create()};
	CHECK(root);
	auto* window = qobject_cast<QQuickWindow*>(root.get());
	CHECK(window);
	auto* panel = control(window->contentItem(), "configPanel");
	auto* details = detailsOf(panel);
	const auto settled = [&](const QString& rowName) {
		events();
		QTest::qWait(60);
		events();
		QStringList names;
		for (const auto& line : tableRows(details, rowName))
			names << line.section(QLatin1Char('|'), 0, 0);
		return names;
	};
	CHECK(!config.values()->property("shape").toBool());
	CHECK(until([&] { return settled(QStringLiteral("endpointRow")).value(0) == QStringLiteral("Config"); }));
	const QStringList once{QStringLiteral("Config"), QStringLiteral("serial"), QStringLiteral("offset"),
	                       QStringLiteral("gain"), QStringLiteral("precise"), QStringLiteral("limit"),
	                       QStringLiteral("mode"), QStringLiteral("samples")};
	const auto definition = settled(QStringLiteral("endpointRow"));
	// DT-2: a reset of the values leaves the table's old rows to be deleted on
	// a later turn, and a frame drawn before then showed them beside the new
	// root ("Config, Config, serial, …") - in about one second read of three
	// on the client. Every press after the first is such a second read: it
	// takes its values in place, with no reset, and no layout of the table
	// draws a row twice - right after a reset's layout the old rows are always
	// still there, so this shows the fault on every read, where a frame
	// shows it only when one is drawn in that turn.
	constexpr int presses = 30;
	int wrongReads = 0, doubledLayouts = 0;
	QSignalSpy resets(config.values(), &QAbstractItemModel::modelReset);
	// Hidden while the definition shows: found as an object, not on screen.
	auto* valueTable = details->findChild<QQuickItem*>(QStringLiteral("valueTree"));
	CHECK(valueTable);
	SignalHook layouts(valueTable, "layoutChanged()", [&] {
		QStringList shown;
		for (const auto& line : tableRows(details, QStringLiteral("valueRow")))
			shown << line.section(QLatin1Char('|'), 0, 0);
		const auto all = shown.join(QStringLiteral(", "));
		const auto count = shown.size();
		shown.removeDuplicates();
		if (shown.size() != count && ++doubledLayouts == 1)
			std::fprintf(stderr, "a layout drew a row twice: %s\n", qPrintable(all));
	});
	CHECK(layouts.connected());
	// DT-3: the first Read drew the root alone, closed, for a frame drawn
	// before the next turn restored its folds - about one run in five. What
	// the next frame shows is settled when the read finishes: the table laid
	// out right then must hold every row, on every press, the first included.
	auto* valueSlot = details->findChild<QQuickItem*>(QStringLiteral("valueTableSlot"));
	CHECK(valueSlot);
	int shortAtFinish = 0;
	const auto atFinish = QObject::connect(&config, &Provider::readFinished, &config, [&](bool) {
		QMetaObject::invokeMethod(valueTable, "forceLayout");
		const int rows = valueTable->property("rows").toInt();
		if (valueSlot->isVisible() && rows != int(once.size()) && ++shortAtFinish == 1)
			std::fprintf(stderr, "a read finished with %d of %d rows laid out\n", rows, int(once.size()));
	});
	for (int press = 0; press < presses; ++press) {
		// Every frame drawn: the definition as it was, or the values.
		FrameWatch watch{*window, details, once, press == 0 ? definition : once};
		resets.clear();
		// The first read is the one the picked Field started by itself.
		if (press > 0)
			click(*window, *control(details, "refreshButton"), details);
		h.pump();
		CHECK(until([&] { return settled(QStringLiteral("valueRow")) == once; }));
		for (int round = 0; round < (press < 2 ? 6 : 1); ++round)
			CHECK(settled(QStringLiteral("valueRow")) == once);
		CHECK(settled(QStringLiteral("endpointRow")).isEmpty());
		CHECK(press == 0 || resets.isEmpty());
		if (!watch.rightThroughout()) {
			++wrongReads;
			std::fprintf(stderr, "read %d had a wrong frame\n", press + 1);
		}
	}
	QObject::disconnect(atFinish);
	std::printf("Dynamic QML Field reads with a wrong frame: %d of %d, layouts with a row twice: %d, "
	            "reads finished short: %d\n",
	            wrongReads, presses, doubledLayouts, shortAtFinish);
	CHECK(doubledLayouts == 0);
	CHECK(wrongReads == 0);
	CHECK(shortAtFinish == 0);
	root.reset();
	events();
	CHECK(warnings == 0);
	std::printf("Dynamic QML Field read from its definition rows=%d warnings=0\n", int(once.size()));
}

// One table before and after the first read (DE-1): an array Field and a
// struct with arrays, at three widths - the same rows, folds, lines and cells
// per line, what the user opened still open, and no frame with another table.
// Then what was read stays on show, muted, after a change accepted elsewhere;
// a Field picked again says that nothing is held; a first read that fails.
static QStringList tableShape(QQuickItem* details)
{
	QList<QQuickItem*> rows;
	collectRows(details, QStringLiteral("valueRow"), rows);
	std::sort(rows.begin(), rows.end(), [&](QQuickItem* a, QQuickItem* b) {
		return a->mapToItem(details, QPointF{}).y() < b->mapToItem(details, QPointF{}).y();
	});
	auto* table = details->findChild<QQuickItem*>(QStringLiteral("valueTree"));
	QStringList out{QStringLiteral("rows %1").arg(table ? table->property("rows").toInt() : -1)};
	for (auto* row : rows) {
		// What the pane shows: the table keeps a row or two past its edge.
		if (row->mapToItem(details, QPointF{}).y() >= details->height())
			continue;
		QString line = QStringLiteral("%1|%2|%3|%4")
		                   .arg(row->property("cellName").toString(), row->property("cellType").toString())
		                   .arg(int(row->property("expanded").toBool()))
		                   .arg(row->height());
		QList<QQuickItem*> grids;
		collectRows(row, QStringLiteral("gridCells"), grids);
		for (auto* grid : grids)
			line += QStringLiteral("|%1 cells, %2 a line, %3 lines")
			            .arg(grid->property("count").toInt())
			            .arg(grid->property("perLine").toInt())
			            .arg(grid->property("lines").toInt());
		out << line;
	}
	return out;
}

static QStringList gridTexts(QQuickItem* details)
{
	QStringList out;
	for (auto* label : allItems(details, QStringLiteral("gridCellValue")))
		out << label->property("text").toString();
	return out;
}

static void oneTableBeforeAndAfterTheRead()
{
	Harness h;
	giveSchema(h);
	Provider p{h.binding.get()}, other{h.binding.get()};
	other.setAllowMutations(true);
	QQmlEngine engine;
	engine.rootContext()->setContextProperty(QStringLiteral("fieldProvider"), &p);
	QQmlComponent component{&engine};
	component.setData(R"qml(import QtQuick
import QtQuick.Window
import Telemetry.UX
Window { width: 714; height: 900; visible: true
    FieldEditor { objectName: "panel"; anchors.fill: parent; provider: fieldProvider }
})qml", QUrl{QStringLiteral("qrc:/OneTable.qml")});
	if (component.isError())
		std::fprintf(stderr, "%s\n", qPrintable(component.errorString()));
	std::unique_ptr<QObject> root{component.create()};
	auto* window = qobject_cast<QQuickWindow*>(root.get());
	CHECK(window);
	auto* panel = control(window->contentItem(), "panel");
	const QString shots = qEnvironmentVariable("TELEMETRY_GRID_SHOTS");
	const auto settle = [] {
		for (int i = 0; i < 4; ++i) {
			events();
			QTest::qWait(30);
		}
	};
	select(p, "Config");
	auto* details = detailsOf(panel);
	const auto status = [&] { return control(panel, "endpointStatusLine")->property("text").toString(); };
	// The read the picked Field has on the way, or one asked for with Read.
	const auto read = [&] {
		if (!p.busy())
			click(*window, *control(panel, "refreshButton"), panel);
		h.pump();
		settle();
	};
	// Another Field picked once this one's own read has ended.
	const auto pick = [&](const char* name) {
		settle();
		h.pump();
		settle();
		select(p, name);
		settle();
	};
	for (const int width : {420, 714, 1200}) {
		window->setWidth(width);
		for (const char* name : {"Spectrum", "Config"}) {
			pick("Serial");
			pick(name);
			auto* table = details->findChild<QQuickItem*>(QStringLiteral("valueTree"));
			CHECK(table && until([&] { return table->isVisible() && table->property("rows").toInt() > 1; }));
			// Not read yet: the picked Field's own read is on the way.
			CHECK(!visibleItem(details, QStringLiteral("metadataTree")));
			if (std::string_view(name) == "Config") {
				QList<QQuickItem*> rows;
				collectRows(details, QStringLiteral("valueRow"), rows);
				bool opened = false;
				for (auto* row : rows)
					if (row->property("cellName").toString() == QStringLiteral("samples")) {
						QMetaObject::invokeMethod(table, "expand", Q_ARG(int, row->property("row").toInt()));
						opened = true;
					}
				CHECK(opened);
				settle();
			}
			const auto before = tableShape(details);
			// From its first row on: rows hidden at a reset and used again stayed
			// hidden, and the table then began at its ninth row.
			const auto first = QString::fromLatin1(name) + QLatin1Char('|');
			CHECK(before.size() > 1 && before[1].startsWith(first));
			const auto texts = gridTexts(details);
			CHECK(!texts.isEmpty() && texts.count(QStringLiteral("\u2013")) == texts.size());
			if (!shots.isEmpty())
				window->grabWindow().save(QStringLiteral("%1/de1-%2-%3-before.png")
				                              .arg(shots, QString::fromLatin1(name)).arg(width));
			int frames = 0, wrong = 0;
			const auto watched = QObject::connect(window, &QQuickWindow::afterAnimating, window, [&] {
				const auto shown = tableShape(details);
				++frames;
				if (shown != before && ++wrong == 1)
					std::fprintf(stderr, "%s at %d, another table in frame %d: %s\n before: %s\n", name, width, frames,
					             qPrintable(shown.join(QStringLiteral("; "))), qPrintable(before.join(QStringLiteral("; "))));
			});
			read();
			QObject::disconnect(watched);
			CHECK(frames > 0 && wrong == 0);
			const auto after = tableShape(details);
			if (after != before)
				std::fprintf(stderr, "%s at %d\n before: %s\n after: %s\n", name, width,
				             qPrintable(before.join(QStringLiteral("; "))), qPrintable(after.join(QStringLiteral("; "))));
			CHECK(after == before);
			CHECK(!gridTexts(details).contains(QStringLiteral("\u2013")));
			CHECK(status().startsWith(QStringLiteral("Read ")));
			if (!shots.isEmpty())
				window->grabWindow().save(QStringLiteral("%1/de1-%2-%3-after.png")
				                              .arg(shots, QString::fromLatin1(name)).arg(width));
		}
	}
	// A Command accepted elsewhere: what was read stays, muted and said so;
	// a branch never opened keeps its summary.
	window->setWidth(714);
	pick("Serial");
	pick("Config");
	read();
	const auto shown = tableShape(details);
	// The members' values; a branch's own is its member count while its rows
	// are the device's, and shows as its summary either way.
	const auto values = [&] {
		static const QRegularExpression count(QStringLiteral("\\|\\d+ child(ren)?$"));
		return tableRows(details, QStringLiteral("valueRow")).replaceInStrings(count, QStringLiteral("|"));
	};
	const auto held = values();
	const QString at = status().section(QLatin1Char(' '), 1, 1);
	const auto summary = [&] {
		for (auto* row : allItems(details, QStringLiteral("valueRow")))
			if (row->property("cellName").toString() == QStringLiteral("samples")) {
				QList<QQuickItem*> found;
				collectRows(row, QStringLiteral("foldedSummary"), found);
				return found.isEmpty() ? QString{} : found.first()->property("text").toString();
			}
		return QString{};
	};
	const auto summed = summary();
	select(other, "Reset");
	CHECK(other.executeCommand());
	h.pump();
	settle();
	CHECK(values() == held && tableShape(details) == shown);
	CHECK(summary() == summed && summed != QStringLiteral("\u2013"));
	CHECK(p.values()->property("stale").toBool());
	CHECK(p.values()->property("staleNote").toString() == QStringLiteral("From the read at %1.").arg(at));
	CHECK(status() == QStringLiteral("Read %1 \u00b7 the device may have changed since").arg(at));
	CHECK(control(panel, "endpointStatus") &&
	      p.detailsStatus().value(QStringLiteral("tip")).toString() ==
	          QStringLiteral("A write, a Command or a Service was accepted after this read. Read shows the present values."));
	CHECK(control(panel, "valueSectionCaption")->property("text").toString() ==
	      QStringLiteral("From the read at %1.").arg(at));
	// Picked again as it is: still there.
	select(p, "Config");
	settle();
	CHECK(values() == held);
	if (!shots.isEmpty())
		window->grabWindow().save(shots + QStringLiteral("/de1-stale.png"));
	// The array's cells, muted with the rest.
	pick("Spectrum");
	read();
	select(other, "Reset");
	CHECK(other.executeCommand());
	h.pump();
	settle();
	for (auto* label : allItems(details, QStringLiteral("gridCellValue")))
		CHECK(label->property("font").value<QFont>().italic() &&
		      label->property("text").toString() != QStringLiteral("\u2013"));
	if (!shots.isEmpty())
		window->grabWindow().save(shots + QStringLiteral("/de1-stale-array.png"));
	// Picked again after another: nothing held, and read again.
	pick("Serial");
	pick("Spectrum");
	CHECK(status() == QStringLiteral("Reading\u2026"));
	CHECK(gridTexts(details).count(QStringLiteral("\u2013")) == gridTexts(details).size());
	// A first read that fails: the same table, "\u2013", nothing stale.
	pick("Serial");
	pick("Config");
	const auto unread = tableShape(details);
	CHECK(p.busy());
	static_cast<void>(h.storage->execute(h.storage->offered(), false));
	h.storage->now += 30001;
	h.storage->owner.process(h.storage->now);
	h.binding->poll();
	settle();
	CHECK(status().startsWith(QStringLiteral("Read unknown ")));
	CHECK(tableShape(details) == unread && !p.values()->property("stale").toBool());
	root.reset();
	events();
	std::printf("Dynamic QML one table before and after the read\n");
}

static void threePanelsRetirementAndReconnect()
{
	Harness h;
	Provider a{h.binding.get()}, c{h.binding.get()};
	auto* b = new Provider(h.binding.get());
	a.setAllowMutations(true);
	b->setAllowMutations(true);
	QQmlEngine engine;
	QObject::connect(&engine, &QQmlEngine::warnings, &engine, [](const QList<QQmlError>& errors) {
		for (const auto& error : errors)
			std::fprintf(stderr, "%s\n", qPrintable(error.toString()));
	});
	engine.rootContext()->setContextProperty(QStringLiteral("providerA"), &a);
	engine.rootContext()->setContextProperty(QStringLiteral("providerB"), b);
	engine.rootContext()->setContextProperty(QStringLiteral("providerC"), &c);
	QQmlComponent component{&engine};
	component.setData(threePanels, QUrl{QStringLiteral("qrc:/ThreeDynamicPanels.qml")});
	if (component.isError())
		std::fprintf(stderr, "%s\n", qPrintable(component.errorString()));
	std::unique_ptr<QObject> window{component.create()};
	CHECK(window);
	events();
	QTest::qWait(50);
	auto* panelA = window->findChild<QObject*>(QStringLiteral("panelA"));
	CHECK(panelA);
	CHECK(window->findChild<QObject*>(QStringLiteral("panelB")));
	CHECK(window->findChild<QObject*>(QStringLiteral("panelC")));
	CHECK(!window->findChild<QObject*>(QStringLiteral("watchlistPane")));
	// One palette for every panel, in any window: the Theme's roles, which is
	// what TelemetryWindow gives its panels, are what each panel holds in this
	// plain Window with no palette of its own.
	{
		const QStringList themeRoles{"#11151c", "#e8edf5", "#17202b", "#151d27", "#e8edf5", "#2a3c52", "#e8edf5",
		                             "#215a68", "#ffffff", "#8c9fb3", "#647f9e", "#2a3c52", "#33475f", "#1a2533",
		                             "#0b0f14", "#17202b", "#e8edf5"};
		for (const char* name : {"panelA", "panelB", "panelC"}) {
			QVariant roles;
			CHECK(QMetaObject::invokeMethod(window.get(), "rolesOf", Q_RETURN_ARG(QVariant, roles),
			                                Q_ARG(QVariant, QVariant::fromValue(window->findChild<QObject*>(QString::fromLatin1(name))))));
			CHECK(roles.toStringList() == themeRoles);
		}
	}
	CHECK(panelA->setProperty("watchlistVisible", true));
	events();
	QTest::qWait(20);
	CHECK(!window->findChild<QObject*>(QStringLiteral("watchlistPane")));
	CHECK(panelA->setProperty("watchlistVisible", false));
	QSignalSpy facts(h.binding.get(), SIGNAL(operationFinished(QVariantMap)));
	CHECK(facts.isValid());
	select(a, "Config");
	CHECK(a.refresh());
	select(*b, "Inspect");
	CHECK(edit(*b, "multiplier", "7"));
	CHECK(b->callService());
	select(c, "Serial");
	CHECK(c.refresh());
	CHECK(h.storage->owner.pending() == 3 && a.busy() && b->busy() && c.busy());
	h.storage->execute(h.storage->offered());
	h.binding->poll();
	events();
	CHECK(!a.busy() && a.values()->rowCount() == 0); // Service mutation retired its older read.
	const auto servicePacket = h.storage->offered();
	const auto serviceBytes = h.storage->execute(servicePacket, false);
	CHECK(device.services == 1);
	auto* middle = window->findChild<QObject*>(QStringLiteral("middle"));
	CHECK(middle);
	CHECK(middle->setProperty("active", false));
	events();
	CHECK(!window->findChild<QObject*>(QStringLiteral("panelB")));
	QPointer<Provider> removed(b);
	delete b;
	CHECK(!removed);
	CHECK(!h.binding->drained());
	CHECK(h.storage->owner.onReply(cl::Input{h.storage->reply}.first(serviceBytes),
	                               servicePacket.session, servicePacket.requestId));
	h.storage->owner.process(h.storage->now);
	h.binding->poll();
	events();
	h.pump();
	CHECK(a.connected() && c.connected() && !a.busy() && !c.busy());
	CHECK(device.services == 1 && h.storage->packets == 3);
	CHECK(c.values()->rowCount() == 1);
	bool keptServiceFact = false;
	for (const auto& entry : facts) {
		const auto value = entry.front().toMap();
		if (value.value(QStringLiteral("operation")).toUInt() == unsigned(cl::Operation::Service)) {
			CHECK(value.value(QStringLiteral("succeeded")).toBool());
			CHECK(value.value(QStringLiteral("panelRetired")).toBool());
			CHECK(!value.value(QStringLiteral("published")).toBool());
			keptServiceFact = true;
		}
	}
	CHECK(keptServiceFact);
	CHECK(a.refresh());
	h.pump();
	CHECK(a.values()->rowCount() == 1);
	const auto oldEndpoint = endpoint(a, "Config"), oldValue = member(a.values(), "serial");
	const auto packets = h.storage->packets, services = device.services;
	h.binding->retire();
	h.storage->owner.invalidate();
	h.storage->owner.process(h.storage->now);
	h.binding->poll();
	events();
	CHECK(!a.connected() && !c.connected() && a.values()->rowCount() == 0 &&
	      c.values()->rowCount() == 0);
	CHECK(!a.selectedEndpointIndex().isValid() && !c.selectedEndpointIndex().isValid());
	CHECK(!a.values()->data(oldValue).isValid() && !a.endpoints()->data(oldEndpoint).isValid());
	CHECK(!a.refresh() && !c.refresh());
	CHECK(h.storage->owner.confirmQuiescence({17, true, true, true}));
	CHECK(h.storage->owner.admit(h.storage->schema, cl::Input{h.storage->bytes}.first(64), 18) ==
	      cl::Status::Ok);
	Binding replacement{h.storage->owner, h.storage};
	replacement.setMutationsAllowed(true);
	a.setBinding(&replacement);
	c.setBinding(&replacement);
	events();
	CHECK(a.connected() && c.connected() && !a.allowMutations() && !c.allowMutations());
	CHECK(a.selection().isEmpty() && c.selection().isEmpty());
	CHECK(!a.selectedEndpointIndex().isValid() && !c.selectedEndpointIndex().isValid());
	CHECK(h.storage->packets == packets && device.services == services);
	CHECK(!a.selectEndpoint(oldEndpoint));
	select(a, "Config");
	select(c, "Serial");
	CHECK(a.refresh() && c.refresh());
	h.storage->pump(replacement);
	CHECK(a.values()->rowCount() == 1 && c.values()->rowCount() == 1 &&
	      device.services == services);
	window.reset();
	events();
	replacement.retire();
	h.storage->owner.invalidate();
	h.storage->owner.process(h.storage->now);
	replacement.poll();
	CHECK(replacement.drained());
	CHECK(warnings == 0);
}

static void uncertainCommandFacts()
{
	Harness h;
	auto* provider = new Provider(h.binding.get());
	provider->setAllowMutations(true);
	select(*provider, "Reset");
	CHECK(provider->executeCommand());
	const auto packet = h.storage->offered();
	const auto size = h.storage->execute(packet, false);
	CHECK(device.commands == 1);
	QSignalSpy facts(h.binding.get(), SIGNAL(operationFinished(QVariantMap)));
	CHECK(facts.isValid());
	delete provider;
	h.binding->retire();
	h.storage->owner.invalidate();
	// Revocation forbids new handoff but still permits a correlated passive reply
	// until the existing deadline. Only deadline loss makes this fact uncertain.
	h.storage->now += 30001;
	h.storage->owner.process(h.storage->now);
	h.binding->poll();
	CHECK(h.binding->drained() && device.commands == 1 && facts.size() == 1);
	const auto value = facts.front().front().toMap();
	CHECK(value.value(QStringLiteral("status")).toUInt() == unsigned(cl::Status::OutcomeUnknown));
	CHECK(value.value(QStringLiteral("panelRetired")).toBool());
	CHECK(!h.storage->owner.onReply(cl::Input{h.storage->reply}.first(size), packet.session,
	                                packet.requestId));
	CHECK(h.storage->owner.confirmQuiescence({17, true, true, true}));
	CHECK(h.storage->owner.admit(h.storage->schema, cl::Input{h.storage->bytes}.first(64), 18) ==
	      cl::Status::Ok);
	CHECK(!h.storage->owner.nextPacket() && device.commands == 1);
	CHECK(!h.storage->owner.onReply(cl::Input{h.storage->reply}.first(size), packet.session,
	                                packet.requestId));
}

#if defined(__GNUC__)
__attribute__((noinline))
#endif
static void injectedApplicationLeak()
{
	// In a thread that has ended: what is left of the address in a register or on the stack would count as
	// holding it still, and the leak was missed once in eight runs.
	std::thread([] {
		void* memory = std::malloc(123);
		CHECK(memory);
		std::memset(memory, 0x42, 123);
#if defined(__GNUC__)
		asm volatile("" : : "r"(memory) : "memory");
#endif
	}).join();
}

// A host whose owner runs only when it has work learns of each request a
// provider puts in the owner's queue from submitted(): once per accepted
// submission, with the request already queued, and never for a refusal.
// QtConnectionBinding wakes the Qt session on it (SDK-2b).
// VL-3e R2: Details' root row puts every value that declares a default and
// differs from it back to it, in the draft; nothing is sent until Apply. A
// row path counts only the values at or under it.
static void resetDefaultsInDetails()
{
	Harness h;
	giveSchema(h);
	Provider provider{h.binding.get()};
	provider.setAllowMutations(true);
	select(provider, "Config");
	const auto counts = [&](const char* row, const char* key) {
		return provider.defaultsUnder(QString::fromLatin1(row)).value(QString::fromLatin1(key)).toInt();
	};
	// Before the first read there is no value to differ (DF-1).
	CHECK(counts("", "declared") == 2 && counts("", "differing") == 0 && counts("", "known") == 0 &&
	      provider.resetDefaultsUnder(QString()) == 0);
	CHECK(provider.refresh());
	h.pump();
	CHECK(counts("", "known") == 1);
	// Counting makes no row: a branch nobody opened stays as it is.
	const auto samples = member(provider.values(), "samples");
	CHECK(provider.values()->rowCount(samples) == 0);
	const auto editorText = [&](const char* name) {
		return provider.values()->data(member(provider.values(), name), ValueModel::EditorTextRole).toString();
	};
	CHECK(counts("", "declared") == 2 && counts("", "differing") == 0);
	CHECK(provider.beginEdit() && edit(provider, "limit", "7") && edit(provider, "gain", "3"));
	CHECK(counts("", "differing") == 2 && counts("limit", "declared") == 1 && counts("serial", "declared") == 0);
	const auto writes = device.writes;
	QSignalSpy told(&provider, &Provider::stateChanged);
	CHECK(provider.resetDefaultsUnder(QString()) == 2 && told.size() == 1);
	CHECK(editorText("limit") == QStringLiteral("1") && editorText("gain") == QStringLiteral("1.25"));
	CHECK(counts("", "differing") == 0 && provider.resetDefaultsUnder(QString()) == 0);
	CHECK(device.writes == writes && h.storage->owner.pending() == 0);
	// What it replaced comes back, typed text too, until the next change.
	CHECK(counts("", "replaced") == 2 && provider.takeBackDefaults() == 2 && told.size() == 2);
	CHECK(editorText("limit") == QStringLiteral("7") && editorText("gain") == QStringLiteral("3"));
	CHECK(counts("", "replaced") == 0 && provider.takeBackDefaults() == 0 && counts("", "differing") == 2);
	CHECK(provider.resetDefaultsUnder(QStringLiteral("gain")) == 1 && counts("", "replaced") == 1);
	CHECK(edit(provider, "offset", "5") && counts("", "replaced") == 0 && provider.takeBackDefaults() == 0);
	provider.cancelEdit();
}

// DT-1: an array of scalars shows its elements eight to a grid row - its
// name their range, its cells the elements' own rows - and a path, an edit
// and a read reach an element through its grid row.
static void gridRows()
{
	Harness h;
	giveSchema(h);
	Provider provider{h.binding.get()};
	provider.setAllowMutations(true);
	select(provider, "Config");
	CHECK(provider.refresh());
	h.pump();
	auto* values = provider.values();
	const auto samples = member(values, "samples");
	CHECK(samples.isValid() && values->data(samples, ValueModel::ChildCountRole).toInt() == 38 &&
	      values->data(samples, ValueModel::ItemCountRole).toInt() == 300);
	if (values->canFetchMore(samples))
		values->fetchMore(samples);
	CHECK(values->rowCount(samples) == 38);
	const auto third = values->index(2, 0, samples);
	const auto last = values->index(37, 0, samples);
	CHECK(values->data(third, ValueModel::GridRole).toBool() &&
	      values->data(third, ValueModel::NameRole).toString() == QStringLiteral("[16…23]") &&
	      values->data(last, ValueModel::NameRole).toString() == QStringLiteral("[296…299]") &&
	      values->rowCount(last) == 4);
	CHECK(values->data(third, ValueModel::TypeTextRole).toString() == QStringLiteral("u16") &&
	      !values->data(third, ValueModel::EditableRole).toBool());
	const auto cells = values->data(third, ValueModel::GridCellsRole).toList();
	CHECK(cells.size() == 8 && cells[1].toMap().value(QStringLiteral("name")).toString() == QStringLiteral("[17]") &&
	      cells[1].toMap().value(QStringLiteral("value")).toString() == QStringLiteral("0") &&
	      cells[1].toMap().value(QStringLiteral("path")).toString() == QStringLiteral("samples[17]"));
	CHECK(!values->data(samples, ValueModel::GridRole).toBool() && values->data(third, ValueModel::PathRole).toString() ==
	      QStringLiteral("samples[16…23]"));
	// A path finds the element under its grid row; an edit there tells the
	// grid row's cells, nothing sent.
	QModelIndex element;
	QMetaObject::invokeMethod(values, "indexOfPath", Q_RETURN_ARG(QModelIndex, element),
	                          Q_ARG(QString, QStringLiteral("samples[17]")));
	CHECK(element.isValid() && element.parent() == third && element.row() == 1);
	// A draft makes the rows again: the element is found again in it.
	CHECK(provider.beginEdit());
	QMetaObject::invokeMethod(values, "indexOfPath", Q_RETURN_ARG(QModelIndex, element),
	                          Q_ARG(QString, QStringLiteral("samples[17]")));
	const auto grid = element.parent();
	CHECK(element.isValid() && values->data(grid, ValueModel::GridRole).toBool());
	QSignalSpy told(values, &QAbstractItemModel::dataChanged);
	CHECK(provider.setScalarText(element, QStringLiteral("5")));
	bool cellsTold = false;
	for (const auto& one : std::as_const(told))
		cellsTold = cellsTold || (one.at(0).value<QModelIndex>() == grid &&
		                          one.at(2).value<QList<int>>().contains(ValueModel::GridCellsRole));
	CHECK(cellsTold);
	const auto edited = values->data(grid, ValueModel::GridCellsRole).toList();
	CHECK(edited[1].toMap().value(QStringLiteral("editorText")).toString() == QStringLiteral("5") &&
	      edited[1].toMap().value(QStringLiteral("unsent")).toBool() && device.writes == 0);
	// One value edited is one change, not one for each row above it.
	CHECK(provider.detailsStatus().value(QStringLiteral("text")).toString() == QStringLiteral("Edited, not applied · 1 change"));
	provider.cancelEdit();
	// A deeper level than the elements' never: the grid row stands where they did.
	CHECK(values->property("deepest").toInt() == 2);
}

static void submittedOncePerAcceptedRequest()
{
	Harness h;
	Provider provider{h.binding.get()};
	provider.setAllowMutations(true);
	int signalled = 0;
	std::size_t queuedAtSignal = 0;
	QObject::connect(h.binding.get(), &Binding::submitted, h.binding.get(), [&] {
		++signalled;
		queuedAtSignal = std::size_t(h.storage->owner.pending());
	});
	select(provider, "Config");
	CHECK(provider.refresh());
	CHECK(signalled == 1 && queuedAtSignal == 1);
	CHECK(!provider.refresh() && signalled == 1); // still reading: refused, nothing queued
	h.pump();
	CHECK(provider.beginEdit() && edit(provider, "limit", "7"));
	CHECK(provider.apply() && signalled == 2 && queuedAtSignal == 1);
	h.pump(); // the read back is the Workbench's own, not a second submission
	CHECK(signalled == 2 && device.writes == 1 && device.config.limit == 7);
	select(provider, "Reset");
	CHECK(provider.executeCommand() && signalled == 3 && queuedAtSignal == 1);
	h.pump();
	select(provider, "Ping");
	CHECK(provider.callService() && signalled == 4 && queuedAtSignal == 1);
	h.pump();
	CHECK(device.commands == 1 && device.services == 1);
	// Changes not allowed: refused before the queue, so nothing to wake.
	h.binding->setMutationsAllowed(false);
	select(provider, "Reset");
	CHECK(!provider.executeCommand() && signalled == 4 && h.storage->owner.pending() == 0);
}

// LG-1: every operation tells the Log its target and its outcome - one key
// from its start to its end, the kind of the outcome beside its words - and
// a LogModel given them keeps one line per operation.
// What the device did not take was refused; what ran and did not succeed
// failed, the reason from the one table.
static void refusedOrFailedInDetails()
{
	Harness h;
	Provider provider{h.binding.get()};
	provider.setAllowMutations(true);
	const auto details = [&] { return provider.detailsStatus().value(QStringLiteral("text")).toString(); };
	const auto said = [](const QString& text, const QString& verb, const QString& reason) {
		return QRegularExpression(QStringLiteral("^") + verb + QStringLiteral(" \\d\\d:\\d\\d:\\d\\d \u00b7 ") +
		                          QRegularExpression::escape(reason) + QStringLiteral("$"))
		    .match(text)
		    .hasMatch();
	};
	struct Case {
		const char* endpoint;
		std::vector<std::pair<const char*, const char*>> request;
		telemetry::CommandResult command;
		const char* verb;
		const char* reason;
	};
	using R = telemetry::CommandResult;
	const std::vector<Case> cases{
	    {"Inspect", {{"multiplier", "0"}}, R::Accepted, "Call refused", "the device does not take these request values"},
	    {"Scale", {{"value", "2"}, {"factor", "-1"}}, R::Accepted, "Call failed", "it failed on the device"},
	    {"Accept", {}, R::Unavailable, "Execute refused", "it is unavailable on the device"},
	    {"Accept", {}, R::Failed, "Execute failed", "it failed on the device"},
	};
	for (const auto& each : cases) {
		device.accepts = each.command;
		select(provider, each.endpoint);
		for (const auto& [name, text] : each.request)
			CHECK(edit(provider, name, text));
		CHECK(each.request.empty() ? provider.executeCommand() : provider.callService());
		h.pump();
		CHECK(said(details(), QLatin1String(each.verb), QLatin1String(each.reason)));
	}
	device.accepts = R::Accepted;
}

// A write, a Command or a Service with no reply: Unknown, when it was sent and
// what is known, a warning; why there was no answer is in the tooltip. One
// that never left says so, and no failure of the device.
static void unansweredInDetails()
{
	const auto time = QStringLiteral(" \\d\\d:\\d\\d:\\d\\d \u00b7 ");
	for (const bool sent : {true, false})
		for (const char* endpoint : {"Reset", "Inspect", "Config"}) {
			Harness h;
			Provider provider{h.binding.get()};
			provider.setAllowMutations(true);
			select(provider, endpoint);
			const bool write = QLatin1String(endpoint) == QLatin1String("Config");
			const bool command = QLatin1String(endpoint) == QLatin1String("Reset");
			if (write) {
				CHECK(provider.refresh());
				h.pump();
				CHECK(provider.beginEdit() && edit(provider, "limit", "55") && provider.apply());
			} else {
				CHECK(command ? provider.executeCommand() : provider.callService());
			}
			if (sent)
				static_cast<void>(h.storage->execute(h.storage->offered(), false));
			h.storage->now += 30001;
			h.storage->owner.process(h.storage->now);
			h.binding->poll();
			// A write not done is followed by one read; the line keeps its words.
			if (write && !sent)
				h.pump();
			const auto status = provider.detailsStatus();
			const auto verb = write ? QStringLiteral("Write") : command ? QStringLiteral("Execute") : QStringLiteral("Call");
			const auto known = write     ? QStringLiteral("Read to see what the device holds")
			                   : command ? QStringLiteral("The device may have executed it")
			                             : QStringLiteral("The device may have run it");
			const QRegularExpression words(
			    sent ? QStringLiteral("^Unknown: sent \\d\\d:\\d\\d:\\d\\d, no answer\\. ") + known + QStringLiteral("$")
			         : QStringLiteral("^") + verb + QStringLiteral(" not sent") + time +
			               QRegularExpression::escape(QStringLiteral("it waited too long for the connection")) + QStringLiteral("$"));
			if (!words.match(status.value(QStringLiteral("text")).toString()).hasMatch())
				std::printf("unanswered %s %d: '%s'\n", endpoint, int(sent),
				            qPrintable(status.value(QStringLiteral("text")).toString()));
			CHECK(words.match(status.value(QStringLiteral("text")).toString()).hasMatch());
			CHECK(status.value(QStringLiteral("warning")).toBool() == sent &&
			      status.value(QStringLiteral("failed")).toBool() != sent);
			CHECK(!sent || status.value(QStringLiteral("tip")).toString().startsWith(QStringLiteral("No answer: ")));
			// What Cancel says of a write that was sent, and of nothing else.
			CHECK(status.value(QStringLiteral("unanswered")).toBool() == (write && sent));
		}
}

// A read that does not come after one that did, its reply lost or itself never
// sent: what was read stays, marked, with the time it is from.
static void failedReadKeepsValues()
{
	for (const bool sent : {true, false}) {
		Harness h;
		giveSchema(h);
		Provider provider{h.binding.get()};
		const auto shown = [&] {
			auto* model = provider.values();
			const auto roles = model->roleNames();
			QStringList out;
			const std::function<void(const QModelIndex&)> walk = [&](const QModelIndex& parent) {
				if (model->canFetchMore(parent))
					model->fetchMore(parent);
				for (int row = 0; row < model->rowCount(parent); ++row) {
					const auto index = model->index(row, 0, parent);
					if (!index.data(roles.key("isAggregate")).toBool())
						out << index.data(roles.key("value")).toString();
					walk(index);
				}
			};
			walk({});
			return out;
		};
		select(provider, "Config");
		if (!provider.busy())
			CHECK(provider.refresh());
		h.pump();
		const auto good = shown();
		CHECK(good.size() > 5 && !good.contains(QStringLiteral("\u2013")) && !provider.values()->property("stale").toBool());
		const auto from = provider.detailsStatus().value(QStringLiteral("text")).toString().section(QLatin1Char(' '), 1, 1);
		CHECK(provider.refresh());
		if (sent)
			static_cast<void>(h.storage->execute(h.storage->offered(), false));
		h.storage->now += 30001;
		h.storage->owner.process(h.storage->now);
		h.binding->poll();
		const auto status = provider.detailsStatus().value(QStringLiteral("text")).toString();
		if (shown() != good || !provider.values()->property("stale").toBool())
			std::fprintf(stderr, "sent=%d stale=%d '%s'\n was: %s\n now: %s\n", int(sent),
			             int(provider.values()->property("stale").toBool()), qPrintable(status),
			             qPrintable(good.join(QLatin1Char(' '))), qPrintable(shown().join(QLatin1Char(' '))));
		CHECK(status.startsWith(QStringLiteral("Read unknown ")));
		CHECK(shown() == good && provider.values()->property("stale").toBool());
		CHECK(provider.values()->property("staleNote").toString() == QStringLiteral("From the read at %1.").arg(from));
	}
	// A write the device answered, and the read after it that does not come:
	// the device's values from before, not the draft's. One that was never
	// sent: what was typed stays, said not to be the device's (DE-5).
	// Whether the draft began with a button or a typed text.
	for (const bool written : {false, true})
		for (const bool typed : {false, true}) {
			Harness h;
			giveSchema(h);
			Provider provider{h.binding.get()};
			provider.setAllowMutations(true);
			select(provider, "Config");
			if (!provider.busy())
				CHECK(provider.refresh());
			h.pump();
			const auto limit = [&] {
				return member(provider.values(), "limit").data(provider.values()->roleNames().key("value")).toString();
			};
			const auto good = limit();
			CHECK(good != QStringLiteral("55") && !provider.values()->property("stale").toBool());
			CHECK((typed || provider.beginEdit()) && edit(provider, "limit", "55") && provider.apply());
			if (written) {
				CHECK(h.storage->execute(h.storage->offered(), true));
				h.storage->owner.process(h.storage->now);
				h.binding->poll();
			}
			for (int i = 0; i < 2; ++i) {
				h.storage->now += 30001;
				h.storage->owner.process(h.storage->now);
				h.binding->poll();
			}
			CHECK(!provider.busy());
			CHECK(provider.values()->property("stale").toBool() && provider.editing() == !written);
			CHECK(limit() == (written ? good : QStringLiteral("55")));
			const auto note = member(provider.values(), "limit").data(provider.values()->roleNames().key("note")).toString();
			CHECK(written ? note.isEmpty() : note == QStringLiteral("Not applied \u00b7 last read ") + good);
		}
}

// A value that can be changed has a frame at rest, and the frame stays while
// the owner is busy; nothing that only shows has one.
static void framesOnWritableValues()
{
	Harness h;
	giveSchema(h);
	Provider p{h.binding.get()};
	p.setAllowMutations(true);
	QQmlEngine engine;
	engine.rootContext()->setContextProperty(QStringLiteral("fieldProvider"), &p);
	QQmlComponent component{&engine};
	component.setData(R"qml(import QtQuick
import QtQuick.Window
import Telemetry.UX
Window { width: 714; height: 900; visible: true
    EndpointPanel { objectName: "panel"; anchors.fill: parent; provider: fieldProvider }
})qml", QUrl{QStringLiteral("qrc:/Frames.qml")});
	std::unique_ptr<QObject> root{component.create()};
	auto* window = qobject_cast<QQuickWindow*>(root.get());
	CHECK(window);
	auto* panel = control(window->contentItem(), "panel");
	const auto settle = [] {
		for (int i = 0; i < 4; ++i) {
			events();
			QTest::qWait(30);
		}
	};
	// "framed/cells" of a table, and where each cell stands.
	const auto cells = [&](const QString& tree) {
		auto* table = panel->findChild<QQuickItem*>(tree);
		QList<QQuickItem*> found;
		int framed = 0;
		QStringList places;
		if (table && table->isVisible())
			found = allItems(table, QStringLiteral("valueCell"));
		for (auto* cell : found) {
			framed += allItems(cell, QStringLiteral("valueFrame")).size();
			const auto at = cell->mapToItem(window->contentItem(), QPointF{});
			places << QStringLiteral("%1,%2 %3x%4").arg(at.x()).arg(at.y()).arg(cell->width()).arg(cell->height());
		}
		return std::pair{QStringLiteral("%1/%2").arg(framed).arg(found.size()), places};
	};
	// Picked with changes on, it is read by itself.
	select(p, "Config");
	settle();
	h.pump();
	settle();
	// The Field's own row is a struct: no frame; its seven members: the six
	// scalars framed, the array folded.
	const auto writable = cells(QStringLiteral("valueTree"));
	CHECK(writable.first == QStringLiteral("6/8"));
	click(*window, *control(panel, "refreshButton"), panel);
	CHECK(p.busy());
	events();
	CHECK(cells(QStringLiteral("valueTree")) == writable);
	h.pump();
	settle();
	CHECK(cells(QStringLiteral("valueTree")) == writable);
	p.setAllowMutations(false);
	settle();
	CHECK(cells(QStringLiteral("valueTree")).first == QStringLiteral("0/8"));
	p.setAllowMutations(true);
	// Read-only: none.
	select(p, "Serial");
	settle();
	h.pump();
	settle();
	CHECK(cells(QStringLiteral("valueTree")).first == QStringLiteral("0/1"));
	// A Service: its request framed, its response not, before a call and after.
	select(p, "Scale");
	settle();
	CHECK(cells(QStringLiteral("valueTree")).first == QStringLiteral("2/2"));
	CHECK(cells(QStringLiteral("responseTree")).first.startsWith(QStringLiteral("0/")));
	CHECK(edit(p, "value", "2") && edit(p, "factor", "3"));
	const auto request = cells(QStringLiteral("valueTree"));
	CHECK(p.callService());
	events();
	CHECK(cells(QStringLiteral("valueTree")) == request);
	h.pump();
	settle();
	CHECK(cells(QStringLiteral("valueTree")) == request);
	CHECK(cells(QStringLiteral("responseTree")).first.startsWith(QStringLiteral("0/")));
	CHECK(warnings == 0);
}

// Where an endpoint's facts stand follows from its type (DE-3): beside the
// table of one without arrays, all at one x and 16.5 em wide, the table up to
// their line; above the table of one with an array, which takes the pane.
static void factsByType()
{
	Harness h;
	giveSchema(h);
	Provider p{h.binding.get()};
	p.setAllowMutations(true);
	QQmlEngine engine;
	engine.rootContext()->setContextProperty(QStringLiteral("fieldProvider"), &p);
	QQmlComponent component{&engine};
	component.setData(R"qml(import QtQuick
import QtQuick.Window
import Telemetry.UX
Window { width: 1200; height: 900; visible: true
    EndpointPanel { objectName: "panel"; anchors.fill: parent; provider: fieldProvider }
    function em() { return Math.round(Type.bodyPixels * 16.5) }
})qml", QUrl{QStringLiteral("qrc:/FactsByType.qml")});
	std::unique_ptr<QObject> root{component.create()};
	auto* window = qobject_cast<QQuickWindow*>(root.get());
	CHECK(window);
	auto* panel = control(window->contentItem(), "panel");
	const auto settle = [] {
		for (int i = 0; i < 4; ++i) {
			events();
			QTest::qWait(30);
		}
	};
	QVariant factsWidth;
	CHECK(QMetaObject::invokeMethod(window, "em", Q_RETURN_ARG(QVariant, factsWidth)));
	const auto right = [&](const char* name) {
		auto* item = panel->findChild<QQuickItem*>(QLatin1String(name));
		return item ? item->mapToItem(panel, QPointF{item->width(), 0}).x() : -1.0;
	};
	const auto show = [&](const char* endpointName) {
		select(p, endpointName);
		settle();
		h.pump();
		settle();
	};
	double left = -1;
	for (const char* simple : {"Serial", "Reset", "Scale", "Ping"}) {
		show(simple);
		auto* facts = control(panel, "endpointFacts");
		CHECK(!visibleItem(panel, QStringLiteral("endpointIdentity"), {}));
		const double at = facts->mapToItem(panel, QPointF{}).x();
		std::fprintf(stderr, "facts of %s: from %.1f, %.1f wide; the table to %.1f, the title row to %.1f\n", simple, at, facts->width(),
		             right("valueTableHeader"), right("endpointTitleRow"));
		CHECK(std::abs(facts->width() - factsWidth.toDouble()) < 1.0 && (left < 0 || std::abs(at - left) < 0.5));
		left = at;
		const double line = control(panel, "endpointFactsLine")->mapToItem(panel, QPointF{}).x();
		CHECK(std::abs(right("valueTableHeader") - line) < 1.0 && right("endpointTitleRow") > 1180 && right("endpointStatus") > 1180);
		if (std::string_view(simple) == "Scale")
			CHECK(std::abs(right("responseTableHeader") - line) < 1.0);
	}
	const auto above = [&] {
		return !visibleItem(panel, QStringLiteral("endpointFacts"), {}) && visibleItem(panel, QStringLiteral("endpointIdentity"), {}) && std::abs(right("valueTableHeader") - panel->width()) < 1.0;
	};
	for (const char* wide : {"Config", "Spectrum"}) {
		show(wide);
		CHECK(above());
	}
	// Too narrow for the two, a simple one has them above as well.
	window->setWidth(420);
	show("Serial");
	CHECK(above() && right("endpointTitleRow") > 390);
	CHECK(warnings == 0);
}

// A picked Field is read once by itself, with changes off too: reading changes
// nothing. A Command, a Service and a Field with a draft send nothing.
static void readOnPickWithChangesOff()
{
	Harness h;
	giveSchema(h);
	Provider p{h.binding.get()};
	p.setAllowMutations(false);
	QQmlEngine engine;
	engine.rootContext()->setContextProperty(QStringLiteral("fieldProvider"), &p);
	QQmlComponent component{&engine};
	component.setData(R"qml(import QtQuick
import QtQuick.Window
import Telemetry.UX
Window { width: 714; height: 900; visible: true
    EndpointPanel { objectName: "panel"; anchors.fill: parent; provider: fieldProvider }
})qml", QUrl{QStringLiteral("qrc:/PickRead.qml")});
	std::unique_ptr<QObject> root{component.create()};
	CHECK(qobject_cast<QQuickWindow*>(root.get()));
	const auto settle = [] {
		for (int i = 0; i < 4; ++i) {
			events();
			QTest::qWait(20);
		}
	};
	const auto picked = [&](const char* name) {
		const auto reads = device.reads;
		const auto packets = h.storage->packets;
		select(p, name);
		settle();
		h.pump();
		settle();
		return std::pair{device.reads - reads, h.storage->packets - packets};
	};
	using Sent = std::pair<std::uint32_t, unsigned>;
	CHECK(picked("Serial") == Sent(1, 1));
	CHECK(p.values()->rowCount() == 1);
	CHECK(picked("Config") == Sent(1, 1));
	CHECK(picked("Serial") == Sent(1, 1));
	for (const char* other : {"Reset", "Scale", "Ping"})
		CHECK(picked(other) == Sent(0, 0));
	// A draft that is not applied is left alone.
	p.setAllowMutations(true);
	picked("Config");
	CHECK(p.beginEdit() && edit(p, "limit", "77"));
	p.setAllowMutations(false);
	const auto packets = h.storage->packets;
	select(p, "Config");
	settle();
	CHECK(h.storage->packets == packets && h.storage->owner.pending() == 0);
	CHECK(p.editing() && p.values()->data(member(p.values(), "limit"), ValueModel::EditorTextRole).toString() == "77");
	CHECK(device.writes == 0 && device.commands == 0 && device.services == 0);
	p.cancelEdit();
	// Read is not refused with changes off.
	auto reads = device.reads;
	CHECK(p.refresh());
	h.pump();
	CHECK(device.reads == reads + 1);
	CHECK(device.writes == 0 && device.commands == 0 && device.services == 0 && warnings == 0);
}

// A pick made in the Device tree while a Field's read is on the way is kept:
// ten picks are two reads, the first and the last, and the last is shown. A
// write on the way still refuses a pick, and a lost connection drops it.
static void pickWhileReading()
{
	Harness h;
	giveSchema(h);
	Provider p{h.binding.get()};
	p.setAllowMutations(true);
	QQmlEngine engine;
	engine.rootContext()->setContextProperty(QStringLiteral("fieldProvider"), &p);
	QQmlComponent component{&engine};
	component.setData(R"qml(import QtQuick
import QtQuick.Window
import Telemetry.UX
Window { width: 1100; height: 900; visible: true
    EndpointTreePanel { id: tree; objectName: "tree"; width: 360; height: parent.height; provider: fieldProvider }
    EndpointPanel { x: 360; width: 740; height: parent.height; provider: fieldProvider }
    function pick(index) { return tree.requestSelection(index) }
})qml", QUrl{QStringLiteral("qrc:/PickKept.qml")});
	std::unique_ptr<QObject> root{component.create()};
	auto* window = qobject_cast<QQuickWindow*>(root.get());
	CHECK(window);
	const auto settle = [] {
		for (int i = 0; i < 4; ++i) {
			events();
			QTest::qWait(20);
		}
	};
	const auto pick = [&](const char* name) {
		QVariant taken;
		CHECK(QMetaObject::invokeMethod(window, "pick", Q_RETURN_ARG(QVariant, taken),
		                                Q_ARG(QVariant, QVariant::fromValue(endpoint(p, name)))));
		settle();
		return taken.toBool();
	};
	const auto looksPicked = [&](const char* name) {
		auto* row = endpointRow(window->contentItem(), QLatin1String(name));
		return row && row->property("highlighted").toBool();
	};
	// The device answers, and what the panels ask next, until it is quiet: the
	// kept pick goes out on a later turn than the answer.
	const auto answer = [&] {
		for (int i = 0; i < 16 && h.storage->owner.pending(); ++i) {
			h.storage->execute(h.storage->offered());
			h.binding->poll();
			settle();
		}
		CHECK(h.storage->owner.pending() == 0);
	};
	settle();
	// Ten picks before the device answers.
	auto reads = device.reads;
	CHECK(pick("Serial"));
	CHECK(h.storage->owner.pending() == 1);
	const char* names[] = {"Spectrum", "Config"};
	for (int i = 0; i < 9; ++i) {
		CHECK(!pick(names[i % 2]));
		CHECK(h.storage->owner.pending() == 1 && p.selection() == QStringLiteral("device/Serial"));
		CHECK(looksPicked(names[i % 2]) && !looksPicked("Serial"));
	}
	answer();
	CHECK(device.reads - reads == 2);
	CHECK(p.selection() == QStringLiteral("device/Spectrum") && looksPicked("Spectrum"));
	// The one shown picked again drops what was kept.
	reads = device.reads;
	CHECK(pick("Config") && !pick("Serial"));
	CHECK(pick("Config") && looksPicked("Config") && !looksPicked("Serial"));
	answer();
	CHECK(device.reads - reads == 1 && p.selection() == QStringLiteral("device/Config"));
	// A write on the way: the pick is refused and not made later.
	CHECK(p.beginEdit() && edit(p, "limit", "77") && p.apply());
	settle();
	CHECK(!pick("Serial") && looksPicked("Config"));
	answer();
	CHECK(p.selection() == QStringLiteral("device/Config") && device.writes == 1);
	// The connection lost in between.
	CHECK(p.refresh());
	settle();
	CHECK(!pick("Serial") && looksPicked("Serial"));
	reads = device.reads;
	h.binding->retire();
	h.storage->owner.invalidate();
	h.storage->owner.process(h.storage->now);
	h.binding->poll();
	settle();
	CHECK(device.reads == reads && !p.selectedEndpointIndex().isValid());
	CHECK(warnings == 0);
}

static void operationOutcomes()
{
	using telemetry::ux::LogModel;
	Harness h;
	Provider provider{h.binding.get()};
	provider.setAllowMutations(true);
	QList<QVariantMap> told;
	LogModel log;
	QObject::connect(&provider, &Provider::operationOutcome, &log, [&](const QVariantMap& outcome) {
		told.push_back(outcome);
		log.record(outcome);
	});
	const auto value = [&](int at, const char* key) { return told.value(at).value(QLatin1String(key)).toString(); };
	const auto outcome = [&](int at) { return told.value(at).value(QStringLiteral("result")).toInt(); };
	using telemetry::ux::Outcome;
	// A Command: "pending" at once, then its outcome under the same key.
	select(provider, "Reset");
	CHECK(provider.executeCommand());
	CHECK(told.size() == 1 && outcome(0) == int(Outcome::None) &&
	      value(0, "text") == QStringLiteral("executing…") && value(0, "path") == QStringLiteral("device/Reset") &&
	      value(0, "kind") == QStringLiteral("command") && value(0, "source") == QStringLiteral("Command") &&
	      value(0, "values").isEmpty() && !value(0, "key").isEmpty());
	h.pump();
	CHECK(told.size() == 2 && value(1, "key") == value(0, "key") && outcome(1) == int(Outcome::Done) &&
	      value(1, "text") == QStringLiteral("executed") && value(1, "path") == QStringLiteral("device/Reset"));
	// Accepted is not confirmed finished: the Log warns.
	select(provider, "Accept");
	CHECK(provider.executeCommand());
	h.pump();
	CHECK(told.size() == 4 && outcome(3) == int(Outcome::Accepted) &&
	      value(3, "text") == QStringLiteral("accepted · not confirmed finished") && value(3, "key") != value(1, "key"));
	// One value written: its place in the Field and the value, then what the
	// device reads back - the truth, clamped or not.
	select(provider, "Config");
	CHECK(provider.refresh());
	h.pump();
	CHECK(told.size() == 4); // a read is not logged
	CHECK(provider.beginEdit() && edit(provider, "limit", "7"));
	CHECK(provider.apply());
	h.pump();
	CHECK(told.size() == 6 && outcome(4) == int(Outcome::None) && value(4, "text") == QStringLiteral("writing…") &&
	      value(5, "path") == QStringLiteral("device/Config.limit") && value(5, "values") == QStringLiteral("= 7") &&
	      value(5, "kind") == QStringLiteral("value") && value(5, "source") == QStringLiteral("Field") &&
	      outcome(5) == int(Outcome::Done) && value(5, "text") == QStringLiteral("written · read back 7"));
	CHECK(provider.beginEdit() && edit(provider, "limit", "101"));
	CHECK(provider.apply());
	h.pump();
	CHECK(told.size() == 8 && value(7, "values") == QStringLiteral("= 101") &&
	      value(7, "text") == QStringLiteral("written · read back 100"));
	// Several values: the Field, counted.
	CHECK(provider.beginEdit() && edit(provider, "limit", "9") && edit(provider, "offset", "-5"));
	CHECK(provider.apply());
	h.pump();
	CHECK(told.size() == 10 && value(9, "path") == QStringLiteral("device/Config") && value(9, "values").isEmpty() &&
	      value(9, "kind") == QStringLiteral("struct") && value(9, "text") == QStringLiteral("written · 2 values · read back"));
	// A Service: its request as sent, then what came back, and the time.
	select(provider, "Scale");
	CHECK(edit(provider, "value", "2") && edit(provider, "factor", "3"));
	CHECK(provider.callService());
	CHECK(told.size() == 11 && value(10, "values") == QStringLiteral("(2, 3)") &&
	      value(10, "text") == QStringLiteral("calling…"));
	h.pump();
	CHECK(told.size() == 12 && value(11, "path") == QStringLiteral("device/Scale") &&
	      value(11, "values") == QStringLiteral("(2, 3) → 6") && value(11, "kind") == QStringLiteral("service") &&
	      outcome(11) == int(Outcome::Done) && value(11, "text").startsWith(QStringLiteral("called · ")) &&
	      value(11, "text").endsWith(QStringLiteral(" ms")));
	// Refused by the device: its reason, an error by kind.
	select(provider, "Inspect");
	CHECK(edit(provider, "multiplier", "0"));
	CHECK(provider.callService());
	h.pump();
	CHECK(told.size() == 14 && outcome(13) == int(Outcome::Refused) &&
	      value(13, "values") == QStringLiteral("(0)") &&
	      value(13, "text") == QStringLiteral("refused · the device does not take these request values"));
	// One line per operation, the pending never shown: they were quick.
	CHECK(log.count() == 7 && log.errorCount() == 1);
	CHECK(log.newest() == QStringLiteral("device/Inspect (0)  refused · the device does not take these request values"));
	CHECK(log.index(6).data(LogModel::LineRole).toString() == QStringLiteral("device/Reset  executed"));
	// The developer view (S4-F): the same refusal names the protocol's term.
	telemetry::ux::Wording::showTerms(true);
	CHECK(provider.callService());
	h.pump();
	telemetry::ux::Wording::showTerms(false);
	CHECK(told.size() == 16 &&
	      value(15, "text") == QStringLiteral("refused · the device does not take these request values [Service InvalidArgument (1)]"));
}

// Without a Watchlist source nothing can be watched yet: no box, no reason,
// nothing saved and nothing restored. The S3-A headers stand on their own.
void watchWithoutSource()
{
	Harness h;
	Provider provider{h.binding.get()};
	const auto config = endpoint(provider, "Config");
	CHECK(config.isValid() && provider.watchState(config) == -1 && provider.watchRefusal(config).isEmpty());
	CHECK(provider.watchTally(config).isEmpty() && provider.watchBindings().isEmpty());
	CHECK(provider.addWatchBindings({QVariantMap{{"group", "device"}, {"name", "Config"}, {"member", "gain"}}})
	          .value("status") == "refused");
	static_assert(telemetry::ux::watch_key::member(1, 0) == (quint64{1} << 32 | 1));
	telemetry::ux::WatchLeaves leaves;
	leaves.reset(h.storage->schema);
	const auto type = h.storage->schema.endpoints(telemetry::descriptor::Category::Field)[0].typeId;
	CHECK(leaves.count(type) == 306 && leaves.ordinal(type, u"samples[3]") == 9u);
}

// The live Plot's steps (UR-1), on a provider's own traces: every plot kind
// held to UndoKinds' property - done, undone and redone the same, across the
// provider losing its device and getting it back, and across the Watchlist
// naming other paths, as after another descriptor; curves come back in
// their places with their colours. A provider gives its traces its history.
// restore() records nothing.
static void plotUndoKinds()
{
	using telemetry::ux::UndoHistory;
	using telemetry::ux::WatchTraces;
	Harness h;
	Provider provider{h.binding.get()};
	UndoHistory history;
	qint64 now = 0;
	history.setClock([&now] { return now; });
	auto* traces = qobject_cast<WatchTraces*>(provider.watchTraces());
	CHECK(traces && traces->history() == nullptr);
	provider.setHistory(&history);
	CHECK(traces->history() == &history);
	const QString gain = QStringLiteral("device/Config.gain"), serial = QStringLiteral("device/Serial"),
	              limit = QStringLiteral("device/Config.limit");
	const auto state = [traces] {
		QVariantMap colours;
		for (const auto& path : traces->plotted())
			colours.insert(path, traces->colorIndex(path));
		auto saved = traces->capture();
		saved.insert(QStringLiteral("colours"), colours);
		return QVariant(saved);
	};
	const auto start = [&] {
		if (!provider.connected())
			provider.setBinding(h.binding.get());
		CHECK(traces->restore({{QStringLiteral("plotted"), QStringList{gain, serial}}}));
		// Every curve's look plain, then gain's own.
		for (const auto& path : {gain, serial, limit, QStringLiteral("device/Config.mode")}) {
			CHECK(traces->setAppearance(path, QString{}, 1, 0));
			traces->setPoints(path, 0);
		}
		CHECK(traces->setAppearance(gain, QStringLiteral("#3366cc"), 2, 0.5));
		history.clear();
		now += 10000;
	};
	const auto away = [&] {
		provider.setBinding(nullptr);
		events();
		CHECK(!provider.connected());
	};
	const auto back = [&] {
		provider.setBinding(h.binding.get());
		events();
		CHECK(provider.connected());
	};
	// The Watchlist now names other paths: the curves keep theirs.
	quint64 membership = 100;
	const auto otherPaths = [&] {
		traces->setPaths(++membership, {{7, QStringLiteral("other.Value")}});
	};
	const auto done = [](const QString& outcome, const QString&) { return outcome == QStringLiteral("done"); };
	std::vector<undo_kinds::Case> cases;
	const auto add = [&](const char* kind, const char* name, std::function<void()> act) {
		cases.push_back({QString::fromLatin1(kind), QString::fromLatin1(name), &history, start, std::move(act), state,
		                 away, back, otherPaths, done});
	};
	add("plot.curves", "plot a curve", [&] { CHECK(traces->plot(limit).isEmpty()); });
	add("plot.curves", "remove a curve", [&] { traces->unplot(gain); });
	add("plot.curves", "remove all curves", [&] { traces->unplotMany(traces->plotted()); });
	add("plot.curves", "plot several", [&] {
		CHECK(traces->plotMany({limit, gain, QStringLiteral("device/Config.mode")}).value("added").toInt() == 2);
	});
	add("plot.look", "change a curve", [&] { CHECK(traces->setAppearance(serial, QStringLiteral("#aa0000"), 10, -1)); });
	add("plot.look", "change a curve's points twice", [&] {
		traces->setPoints(gain, 1);
		now += 500;
		traces->setPoints(gain, 2);
	});
	add("plot.points", "show the points", [&] { traces->setShowPoints(true); });
	add("plot.limits", "hide the limit lines", [&] { traces->setShowLimits(false); });
	add("plot.stack", "stack the numbers", [&] { traces->setStacked(true); });
	// Reset Columns (CO-1), the one step the columns record: a step of the
	// workspace, with no device to lose and no descriptor to change.
	const auto column = [](const char* id, const char* kind, const char* anchor, bool optional) {
		return QVariantMap{{QStringLiteral("id"), QString::fromLatin1(id)},
		                   {QStringLiteral("title"), QString::fromLatin1(id)},
		                   {QStringLiteral("kind"), QString::fromLatin1(kind)},
		                   {QStringLiteral("anchor"), QString::fromLatin1(anchor)},
		                   {QStringLiteral("optional"), optional}};
	};
	telemetry::ux::ColumnArrangement columns;
	columns.setColumns({column("name", "name", "start", false), column("value", "number", "", false),
	                    column("type", "text", "", true), column("status", "text", "", true),
	                    column("remove", "action", "end", false)});
	auto* store = telemetry::ux::ColumnStore::instance();
	store->setHistory(&history);
	const auto arranged = [&] {
		columns.restore({{QStringLiteral("version"), 1},
		                 {QStringLiteral("order"), QStringList{QStringLiteral("name"), QStringLiteral("status"),
		                                                       QStringLiteral("value"), QStringLiteral("type"),
		                                                       QStringLiteral("remove")}},
		                 {QStringLiteral("widths"), QVariantMap{{QStringLiteral("value"), 9.5}}},
		                 {QStringLiteral("hidden"), QStringList{QStringLiteral("type")}}});
		CHECK(columns.touched());
		history.clear();
		now += 10000;
	};
	undo_kinds::Case resetColumns;
	resetColumns.kind = QStringLiteral("columns");
	resetColumns.name = QStringLiteral("reset the columns");
	resetColumns.history = &history;
	resetColumns.reset = arranged;
	resetColumns.act = [&] { CHECK(columns.reset()); };
	resetColumns.state = [&] { return QVariant(columns.state()); };
	cases.push_back(resetColumns);
	const auto report = undo_kinds::run(QStringLiteral("dynamic_qml_configurator"), cases);
	CHECK(report.cases == 10 && report.disconnects == 9 && report.descriptors == 9);
	arranged();
	CHECK(columns.reset() && history.undoText() == QStringLiteral("Reset Columns"));
	store->setHistory(nullptr);

	// The words, and a curve back in its place with its colour.
	start();
	CHECK(traces->plot(limit).isEmpty() && history.undoText() == QStringLiteral("Plot device/Config.limit"));
	const auto colour = traces->colorIndex(gain);
	traces->unplot(gain);
	CHECK(history.undoText() == QStringLiteral("Remove device/Config.gain from the Plot"));
	// A curve never plotted takes the first free colour: the one gain left.
	CHECK(traces->plot(QStringLiteral("device/Config.fresh")).isEmpty() &&
	      traces->colorIndex(QStringLiteral("device/Config.fresh")) == colour);
	CHECK(history.undo() && history.undo() && traces->plotted() == QStringList({gain, serial, limit}) &&
	      traces->colorIndex(gain) == colour);
	traces->unplotMany(traces->plotted());
	CHECK(history.undoText() == QStringLiteral("Remove all curves from the Plot") && history.undo() &&
	      traces->plotted() == QStringList({gain, serial, limit}));
	now += 10000;
	traces->setPoints(serial, 1);
	CHECK(history.undoText() == QStringLiteral("Change the points of device/Serial"));
	now += 500;
	traces->setPoints(serial, 0);
	CHECK(history.undoText() != QStringLiteral("Change the points of device/Serial"));
	CHECK(traces->setAppearance(serial, QStringLiteral("#00aa00"), 1, 0) &&
	      history.undoText() == QStringLiteral("Change the curve of device/Serial"));
	traces->setShowPoints(true);
	CHECK(history.undoText() == QStringLiteral("Show measurement points"));
	traces->setShowPoints(false);
	CHECK(history.undoText() == QStringLiteral("Hide measurement points"));
	traces->setStacked(true);
	CHECK(history.undoText() == QStringLiteral("Stack the numbers in lanes"));
	traces->setStacked(false);
	CHECK(history.undoText() == QStringLiteral("Put the numbers on one axis"));
	// A project's Plot put back records nothing, its stacking included.
	const auto steps = history.count();
	CHECK(traces->restore({{QStringLiteral("plotted"), QStringList{serial}}, {QStringLiteral("showPoints"), true},
	                       {QStringLiteral("stacked"), true}}) &&
	      history.count() == steps && traces->stacked() && traces->capture().value(QStringLiteral("stacked")).toBool());
	// A curve taken off since: its plot's undo finds nothing and goes.
	history.clear();
	CHECK(traces->plot(gain).isEmpty());
	CHECK(traces->restore({{QStringLiteral("plotted"), QStringList{serial}}}));
	QString said;
	QObject observer;
	QObject::connect(&history, &UndoHistory::done, &observer,
	                 [&](int, const QString& text, bool undone, const QString& note, const QString& outcome) {
		                 said = history.sentence(text, undone, note, outcome);
	                 });
	CHECK(history.undo() && history.count() == 0 &&
	      said == QStringLiteral("Skipped: Plot device/Config.gain; device/Config.gain is no longer on the Plot."));
	// Without a history its traces record nothing either.
	provider.setHistory(nullptr);
	CHECK(traces->history() == nullptr && traces->plot(limit).isEmpty() && history.count() == 0);
}

// The central Undo's history itself (UR-1), on a target of the check's own: a
// map of keys to values. A step is recorded once its change is made; undo puts
// its states before back, redo its states after. Steps of one merge key within
// two seconds merge, and one back where it started goes. A blocked step keeps
// its words; a skipped one goes; a dead target is skipped. Never more than
// the limit. An action on the device is never a step and clears nothing.
static void undoHistoryCore()
{
	using telemetry::ux::UndoFunctions;
	using telemetry::ux::UndoHistory;
	using telemetry::ux::UndoOutcome;
	using telemetry::ux::UndoPart;
	QVariantMap held;
	QString blocked;
	int applied = 0;
	const auto apply = [&](const QString&, const QVariantMap& state, const QStringList& keys) {
		++applied;
		int present = 0;
		for (const auto& key : keys) {
			if (state.contains(key)) {
				held.insert(key, state.value(key));
				++present;
			} else {
				present += held.remove(key) > 0 ? 1 : 0;
			}
		}
		return present ? UndoOutcome{} : UndoOutcome{UndoOutcome::Kind::Skipped, QStringLiteral("nothing is there")};
	};
	UndoFunctions target(apply, [&blocked] { return blocked; });
	// One part, made apart from the call that records it.
	const auto parts = [](QObject* on, const char* kind, QVariantMap before, QVariantMap after) {
		return QVector<UndoPart>{UndoPart{on, QString::fromLatin1(kind), std::move(before), std::move(after)}};
	};
	UndoHistory history;
	qint64 now = 0;
	history.setClock([&now] { return now; });
	QSignalSpy changed(&history, &UndoHistory::changed), recorded(&history, &UndoHistory::recorded),
	    done(&history, &UndoHistory::done);
	CHECK(!history.canUndo() && !history.canRedo() && history.undoText().isEmpty() && history.undoSerial() == 0 &&
	      history.limit() == 100 && history.clean() && history.count() == 0 && !history.undo() && !history.redo());
	const auto kinds = UndoHistory::kinds();
	CHECK(kinds.contains(QStringLiteral("watch.rows")) && kinds.contains(QStringLiteral("watch.format")) &&
	      kinds.contains(QStringLiteral("file.bytes")));
	// Set a key: the change made, then recorded, which applies nothing.
	const auto set = [&](const QString& key, const QVariant& value, const QString& merge = {}) {
		QVariantMap before, after{{key, value}};
		if (held.contains(key))
			before.insert(key, held.value(key));
		held.insert(key, value);
		return history.record(QStringLiteral("Set %1").arg(key), parts(&target, "watch.rows", before, after),
		                      merge);
	};
	const int first = set(QStringLiteral("a"), 1);
	CHECK(first > 0 && applied == 0 && history.undoSerial() == first && history.undoText() == QStringLiteral("Set a") &&
	      recorded.count() == 1 && recorded.last().at(0).toInt() == first && changed.count() >= 1 && !history.clean());
	now += 5000;
	const int second = set(QStringLiteral("b"), 2);
	CHECK(second > first && history.count() == 2);
	CHECK(history.undo() && held == QVariantMap{{QStringLiteral("a"), 1}} && history.redoSerial() == second &&
	      history.undoSerial() == first && done.last().at(0).toInt() == second && done.last().at(2).toBool() &&
	      done.last().at(4).toString() == QStringLiteral("done"));
	CHECK(history.sentence(done.last().at(1).toString(), true, {}, QStringLiteral("done")) == QStringLiteral("Undone: Set b"));
	// The step's kinds, for the panel whose notice speaks for them (UR-1).
	CHECK(done.last().at(5).toStringList() == QStringList{QStringLiteral("watch.rows")});
	CHECK(history.redo() && held.value(QStringLiteral("b")) == 2 && !done.last().at(2).toBool() &&
	      history.sentence(QStringLiteral("Set b"), false, {}, QStringLiteral("done")) == QStringLiteral("Redone: Set b"));
	// A step that changes nothing is not kept; neither is a kind not declared,
	// nor a target that is not one - both said as warnings.
	CHECK(history.record(QStringLiteral("Nothing"), parts(&target, "watch.rows", {}, {})) == 0);
	const auto warned = warnings;
	QObject plain;
	const QVariantMap x{{QStringLiteral("x"), 1}};
	CHECK(history.record(QStringLiteral("Odd"), parts(&target, "no.such.kind", {}, x)) == 0);
	CHECK(history.record(QStringLiteral("Odd"), parts(&plain, "watch.rows", {}, x)) == 0);
	CHECK(warnings == warned + 2 && history.count() == 2);
	warnings = warned;
	// Merged within two seconds of the same key: the earliest before, the
	// latest after, under the newest serial and words.
	now += 5000;
	const int third = set(QStringLiteral("c"), 1, QStringLiteral("c"));
	now += 1000;
	const int merged = set(QStringLiteral("c"), 2, QStringLiteral("c"));
	CHECK(merged > third && history.count() == 3 && history.undoSerial() == merged);
	CHECK(history.undo() && !held.contains(QStringLiteral("c")) && history.redo() && held.value(QStringLiteral("c")) == 2);
	// Back where it started, the merged step goes.
	now += 5000;
	CHECK(set(QStringLiteral("d"), 1, QStringLiteral("d")) > 0 && history.count() == 4);
	now += 500;
	held.remove(QStringLiteral("d"));
	const QVariantMap d1{{QStringLiteral("d"), 1}};
	const int back = history.record(QStringLiteral("Unset d"), parts(&target, "watch.rows", d1, {}), QStringLiteral("d"));
	CHECK(back == 0 && history.count() == 3 && history.undoSerial() == merged);
	// Past the window, or another key: a step of its own.
	now += 2500;
	CHECK(set(QStringLiteral("c"), 3, QStringLiteral("c")) > 0 && history.count() == 4);
	CHECK(set(QStringLiteral("e"), 1, QStringLiteral("c2")) > 0 && history.count() == 5);
	// Blocked: the step keeps its words, greyed, and says why.
	blocked = QStringLiteral("Stop polling to change the Watchlist.");
	history.refresh();
	CHECK(!history.canUndo() && history.undoText() == QStringLiteral("Set e") && history.blockedReason() == blocked &&
	      !history.undo() && held.contains(QStringLiteral("e")));
	blocked.clear();
	history.refresh();
	CHECK(history.canUndo() && history.blockedReason().isEmpty());
	// Skipped: nothing it names is there; it goes, and says so.
	held.remove(QStringLiteral("e"));
	const auto steps = history.count();
	CHECK(history.undo() && history.count() == steps - 1 && done.last().at(4).toString() == QStringLiteral("skipped") &&
	      done.last().at(3).toString() == QStringLiteral("nothing is there"));
	CHECK(history.sentence(QStringLiteral("Set e"), true, QStringLiteral("nothing is there"), QStringLiteral("skipped")) ==
	      QStringLiteral("Skipped: Set e; nothing is there."));
	CHECK(history.sentence(QStringLiteral("Set e"), true, QStringLiteral("e is missing"), QStringLiteral("partial")) ==
	      QStringLiteral("Undone: Set e. e is missing."));
	// An action on the device: words kept for whatever answers Ctrl+Z, no
	// step, nothing cleared; the next step, or an acknowledgement, ends them.
	const auto before = history.count();
	history.noteIrreversible(QStringLiteral("The write to device/Gain is not undone; write 1.5 to go back."));
	CHECK(history.irreversibleNote().startsWith(QStringLiteral("The write")) && history.count() == before && history.canUndo());
	history.acknowledgeIrreversible();
	CHECK(history.irreversibleNote().isEmpty());
	history.noteIrreversible(QStringLiteral("Undo does not take back what is sent to the device."));
	now += 5000;
	CHECK(set(QStringLiteral("f"), 1) > 0 && history.irreversibleNote().isEmpty());
	// A step taken ends it too: the user is past the action on the device.
	history.noteIrreversible(QStringLiteral("The Command device/Reset was sent; Undo does not take it back."));
	CHECK(history.undo() && history.irreversibleNote().isEmpty() && history.redo());
	// A notice that shows what an undo did says so from done(); the next
	// undo or redo starts unnoticed.
	{
		const auto noticing = QObject::connect(&history, &UndoHistory::done, &history, [&history] { history.markNoticed(); });
		CHECK(history.undo() && history.noticed());
		QObject::disconnect(noticing);
		CHECK(history.redo() && !history.noticed());
	}
	// A redo that waits says why, as an undo does.
	CHECK(history.undo());
	blocked = QStringLiteral("Wait for the Batch to finish.");
	history.refresh();
	CHECK(!history.canRedo() && history.redoText() == QStringLiteral("Set f") && history.redoBlockedReason() == blocked);
	blocked.clear();
	history.refresh();
	CHECK(history.canRedo() && history.redoBlockedReason().isEmpty() && history.redo());
	// Clean: what was saved; an undo past it is no longer.
	history.setClean();
	CHECK(history.clean() && history.undo() && !history.clean() && history.redo() && history.clean());
	// A target gone: its steps are skipped and go.
	{
		UndoFunctions gone(apply, [] { return QString{}; });
		now += 5000;
		held.insert(QStringLiteral("g"), 1);
		const QVariantMap g1{{QStringLiteral("g"), 1}};
		CHECK(history.record(QStringLiteral("Set g"), parts(&gone, "watch.rows", {}, g1)) > 0);
	}
	const auto withGone = history.count();
	CHECK(history.canUndo() && history.undo() && history.count() == withGone - 1 &&
	      done.last().at(4).toString() == QStringLiteral("skipped") && held.contains(QStringLiteral("g")));
	// The limit: the oldest steps go first; setting it drops every step.
	history.setLimit(3);
	CHECK(history.limit() == 3 && history.count() == 0);
	for (int i = 0; i < 5; ++i) {
		now += 5000;
		CHECK(set(QStringLiteral("h%1").arg(i), i) > 0);
	}
	CHECK(history.count() == 3 && history.undoText() == QStringLiteral("Set h4"));
	history.clear();
	CHECK(history.count() == 0 && !history.canUndo() && !history.canRedo());
	// A host's own kind is declared once, then recorded.
	CHECK(!UndoHistory::kinds().contains(QStringLiteral("check.kind")));
	UndoHistory::declareKind(QStringLiteral("check.kind"));
	CHECK(UndoHistory::kinds().contains(QStringLiteral("check.kind")));
	const QVariantMap o1{{QStringLiteral("o"), 1}};
	CHECK(history.record(QStringLiteral("Own"), parts(&target, "check.kind", {}, o1)) > 0);

	// A window of 0: merged for as long as the key stays the same, however
	// long apart - an edited cell until it is left; a window of the caller's
	// own, its length.
	{
		UndoHistory cells;
		qint64 at = 0;
		cells.setClock([&at] { return at; });
		const auto put = [&](const QString& key, const QVariant& value, const QString& merge, qint64 window) {
			QVariantMap before, after{{key, value}};
			if (held.contains(key))
				before.insert(key, held.value(key));
			held.insert(key, value);
			return cells.record(QStringLiteral("Edit %1").arg(key), parts(&target, "watch.rows", before, after), merge,
			                    window);
		};
		held.remove(QStringLiteral("cell"));
		const int cell = put(QStringLiteral("cell"), 1, QStringLiteral("cell/1"), 0);
		at += 60000;
		CHECK(put(QStringLiteral("cell"), 2, QStringLiteral("cell/1"), 0) > cell && cells.count() == 1);
		at += 600000;
		CHECK(put(QStringLiteral("cell"), 3, QStringLiteral("cell/1"), 0) > 0 && cells.count() == 1);
		// Left and edited again: another key, another step.
		at += 100;
		CHECK(put(QStringLiteral("cell"), 4, QStringLiteral("cell/2"), 0) > 0 && cells.count() == 2);
		CHECK(cells.undo() && held.value(QStringLiteral("cell")) == 3 && cells.undo() &&
		      !held.contains(QStringLiteral("cell")) && cells.redo() && held.value(QStringLiteral("cell")) == 3);
		CHECK(cells.redo() && held.value(QStringLiteral("cell")) == 4);
		at += 100;
		CHECK(put(QStringLiteral("w"), 1, QStringLiteral("w"), 10000) > 0 && cells.count() == 3);
		at += 9000;
		CHECK(put(QStringLiteral("w"), 2, QStringLiteral("w"), 10000) > 0 && cells.count() == 3);
		at += 11000;
		CHECK(put(QStringLiteral("w"), 3, QStringLiteral("w"), 10000) > 0 && cells.count() == 4);
	}

	// A provider takes a history and says so; without a Watchlist source it
	// has nothing to record.
	Harness h;
	Provider provider{h.binding.get()};
	QSignalSpy assigned(&provider, &Provider::historyChanged);
	CHECK(provider.history() == nullptr);
	provider.setHistory(&history);
	provider.setHistory(&history);
	CHECK(provider.history() == &history && assigned.count() == 1);
	const auto kept = history.count();
	provider.clearWatch();
	CHECK(history.count() == kept);
	provider.setHistory(nullptr);
	CHECK(provider.history() == nullptr && assigned.count() == 2);
}

// S4-F: every status in plain words from one table - none without words, no
// numbers and no enumerator names in them - each with its own protocol term,
// and the developer view (Wording, one switch from C++ or QML) adding the term.
static void statusWordsTable()
{
	namespace words = telemetry::ux::status_words;
	using telemetry::ux::Wording;
	using Status = telemetry::client::Status;
	using Operation = telemetry::client::Operation;
	const QRegularExpression plain(QStringLiteral("^[a-z][a-z ',-]*[a-z]$"));
	Wording::showTerms(false);
	QSet<QString> terms;
	for (unsigned code = 0; code <= static_cast<unsigned>(Status::Unsupported); ++code) {
		const auto status = static_cast<Status>(code);
		const auto why = words::why(status);
		const auto term = words::term(status);
		if (status == Status::Ok) {
			CHECK(why.isEmpty() && term.isEmpty());
			continue;
		}
		const bool shaped = plain.match(why).hasMatch() && term.startsWith(QStringLiteral("client ")) &&
		                    term.endsWith(QStringLiteral(" (%1)").arg(code)) && !terms.contains(term);
		if (!shaped)
			std::fprintf(stderr, "client status %u: \"%s\" [%s]\n", code, qPrintable(why), qPrintable(term));
		CHECK(shaped);
		CHECK(!why.contains(term.section(QLatin1Char(' '), 1, 1)));
		terms.insert(term);
		CHECK(words::said(status) == why);
	}
	CHECK(words::why(Status::Timeout) == QStringLiteral("the device did not answer in time"));
	// The device's refusals: the router's, then each operation's own codes.
	// One that has no name here ends with its number.
	for (unsigned code = 0; code < 16; ++code) {
		const auto shape = [&](QString why) { return plain.match(why.remove(QStringLiteral(" (number %1)").arg(code))).hasMatch(); };
		for (const auto operation : {Operation::FieldWrite, Operation::Command, Operation::Service, Operation::FieldRead,
		                             Operation::ReadMany, Operation::Batch, Operation::Resource}) {
			const auto why = words::why(operation, 0, std::uint8_t(code));
			const auto term = words::term(operation, 0, std::uint8_t(code));
			const bool success = code == 0 || (operation == Operation::Command && code == 1);
			const bool shaped = success ? why.isEmpty() && term.isEmpty() : shape(why) && !term.isEmpty();
			if (!shaped)
				std::fprintf(stderr, "operation %u code %u: \"%s\" [%s]\n", unsigned(operation), code, qPrintable(why),
				             qPrintable(term));
			CHECK(shaped);
		}
		const auto why = words::why(Operation::FieldWrite, std::uint8_t(code), 0);
		CHECK(code == 0 ? why.isEmpty() : shape(why));
	}
	CHECK(words::why(Operation::FieldWrite, 0, 3) == QStringLiteral("the device does not take this value") &&
	      words::term(Operation::FieldWrite, 0, 3) == QStringLiteral("FieldWrite InvalidValue (3)"));
	CHECK(words::why(Operation::Command, 0, 6) == QStringLiteral("the device was busy") &&
	      words::term(Operation::Command, 0, 6) == QStringLiteral("Command Busy (6)"));
	CHECK(words::why(Operation::Service, 4, 1) == QStringLiteral("the device does not have it") &&
	      words::term(Operation::Service, 4, 1) == QStringLiteral("dispatch NotFound (4)"));
	// Of a device made later: the number, and of a write or a call nobody knows whether it was done.
	CHECK(words::mayHaveRun(Operation::Service, 12, 0) && words::mayHaveRun(Operation::FieldWrite, 0, 40) && !words::mayHaveRun(Operation::FieldRead, 12, 0) &&
	      !words::mayHaveRun(Operation::FieldWrite, 0, 3) && !words::mayHaveRun(Operation::Command, 4, 0));
	CHECK(words::why(Operation::Service, 12, 0) == QStringLiteral("the device reported an error this program does not know (number 12)") &&
	      words::term(Operation::Service, 12, 0) == QStringLiteral("dispatch 12"));
	CHECK(words::why(Operation::FieldWrite, 0, 40) == QStringLiteral("the device reported an error this program does not know (number 40)") &&
	      words::term(Operation::FieldWrite, 0, 40) == QStringLiteral("FieldWrite 40"));
	// The client's status before the device's.
	CHECK(words::why(Status::Timeout, Operation::FieldWrite, 0, 3) == words::why(Status::Timeout));
	CHECK(words::why(Status::Ok, Operation::FieldWrite, 0, 3) == words::why(Operation::FieldWrite, 0, 3));
	// The developer view: the term after the words, from C++ and from QML.
	Wording::showTerms(true);
	CHECK(words::said(Status::Timeout) == QStringLiteral("the device did not answer in time [client Timeout (7)]"));
	CHECK(words::said(Operation::FieldWrite, 0, 2) == QStringLiteral("it is read-only on the device [FieldWrite ReadOnly (2)]"));
	CHECK(words::said(Operation::Command, 0, 1).isEmpty());
	Wording::showTerms(false);
	CHECK(words::said(Status::Timeout) == QStringLiteral("the device did not answer in time"));
	QQmlEngine engine;
	auto* wording = engine.singletonInstance<Wording*>("Telemetry.UX", "Wording");
	CHECK(wording && !wording->property("protocolTerms").toBool());
	if (wording) {
		QSignalSpy changed(wording, &Wording::protocolTermsChanged);
		CHECK(wording->setProperty("protocolTerms", true) && Wording::termsShown() && changed.count() == 1);
		CHECK(wording->setProperty("protocolTerms", true) && changed.count() == 1);
		Wording::showTerms(false);
		CHECK(!wording->property("protocolTerms").toBool() && changed.count() == 2);
	}
}

// LP-2: more Plots on one Watchlist's readings - each its own curves,
// colours, looks, points and steps; the readings shared, counted once, and
// every Plot told when they grow.
static void severalPlots()
{
	using telemetry::ux::TraceReading;
	using telemetry::ux::UndoHistory;
	using telemetry::ux::WatchTraces;
	const QString a = QStringLiteral("device/A"), b = QStringLiteral("device/B");
	WatchTraces first;
	auto owner = std::make_unique<QObject>();
	auto* second = first.newPlot(owner.get());
	CHECK(second && second->parent() == owner.get() && QQmlEngine::objectOwnership(second) == QQmlEngine::CppOwnership);
	QSignalSpy firstGrew(&first, &WatchTraces::appended), secondGrew(second, &WatchTraces::appended);
	first.setRecorded(a, {{1, 1.0}, {2, 2.0}}, false);
	second->setRecorded(b, {{1, 5.0}}, false);
	events();
	// One ring per path, whichever Plot was given it.
	CHECK(first.readings(a) && first.readings(a) == second->readings(a) && second->count(b) == 1 && first.count(b) == 1);
	CHECK(first.total() == 3 && second->total() == 3 && firstGrew.count() >= 1 && secondGrew.count() >= 1);
	// Each its own curves and colours.
	UndoHistory firstSteps, secondSteps;
	first.setHistory(&firstSteps);
	second->setHistory(&secondSteps);
	CHECK(first.plot(a).isEmpty());
	CHECK(second->plot(b).isEmpty() && second->plot(a).isEmpty());
	CHECK(first.plotted() == QStringList{a} && second->plotted() == (QStringList{b, a}));
	CHECK(first.colorIndex(a) == 0 && second->colorIndex(b) == 0 && second->colorIndex(a) == 1);
	CHECK(!first.isPlotted(b) && first.plottedAnywhere(b) && second->plottedAnywhere(a));
	CHECK(second->setAppearance(a, QStringLiteral("#3366cc"), 2, 0) && first.color(a).isEmpty() && second->color(a) == QStringLiteral("#3366cc"));
	second->setStacked(true);
	CHECK(second->stacked() && !first.stacked());
	// Each its own steps: undoing the second's leaves the first as it was.
	CHECK(firstSteps.count() == 1 && secondSteps.count() == 4);
	CHECK(secondSteps.undo() && secondSteps.undo() && second->color(a).isEmpty() && !second->stacked());
	CHECK(secondSteps.undo() && second->plotted() == QStringList{b} && first.plotted() == QStringList{a});
	// What a project keeps, per Plot.
	const auto kept = second->capture();
	CHECK(kept.value(QStringLiteral("plotted")).toStringList() == QStringList{b});
	CHECK(first.restore({{QStringLiteral("plotted"), QStringList{b, a}}}) && first.plotted() == (QStringList{b, a}) &&
	      second->plotted() == QStringList{b});
	// clear() given to one empties the shared rings; the curves stay.
	second->clear();
	events();
	CHECK(first.count(a) == 0 && first.total() == 0 && first.plotted() == (QStringList{b, a}));
	// A Plot closed: the others go on being told.
	owner.reset();
	firstGrew.clear();
	first.setRecorded(a, {{3, 3.0}}, false);
	events();
	CHECK(firstGrew.count() == 1 && first.count(a) == 1 && !first.plottedAnywhere(QStringLiteral("device/C")));
}

// An action in one panel marks every other view of the binding for one
// synchronisation; once they have had it, a progress pass with nothing new says
// nothing: the writer view's mark is cleared where its result is consumed.
static void settledBindingStaysQuiet()
{
	Harness h;
	Provider a{h.binding.get()}, b{h.binding.get()};
	a.setAllowMutations(true);
	select(a, "Config");
	CHECK(a.refresh());
	h.pump();
	CHECK(a.beginEdit() && edit(a, "limit", "55") && a.apply());
	h.pump();
	h.binding->poll();
	int changed = 0;
	QObject::connect(h.binding.get(), &Binding::changed, &a, [&changed] { ++changed; });
	for (int pass = 0; pass < 3; ++pass)
		h.binding->poll();
	CHECK(changed == 0);
}

// A handler of columnsChanged that moves a column finds the arrangement whole:
// the order already holds the new columns, none the new set lacks.
static void columnsChangedFindsOrderWhole()
{
	const auto column = [](const char* id, const char* anchor) {
		return QVariantMap{{QStringLiteral("id"), QString::fromLatin1(id)},
		                   {QStringLiteral("title"), QString::fromLatin1(id)},
		                   {QStringLiteral("kind"), QStringLiteral("text")},
		                   {QStringLiteral("anchor"), QString::fromLatin1(anchor)}};
	};
	telemetry::ux::ColumnArrangement columns;
	columns.setColumns({column("name", "start"), column("a", ""), column("x", ""), column("remove", "end")});
	QStringList seen;
	bool moved = false;
	QObject::connect(&columns, &telemetry::ux::ColumnArrangement::columnsChanged, &columns, [&] {
		moved = columns.move(QStringLiteral("x"), 0);
		seen = columns.order();
	});
	columns.setColumns({column("name", "start"), column("x", ""), column("remove", "end")});
	CHECK(moved || seen == QStringList({QStringLiteral("name"), QStringLiteral("x"), QStringLiteral("remove")}));
	CHECK(columns.order() == QStringList({QStringLiteral("name"), QStringLiteral("x"), QStringLiteral("remove")}));
	for (const auto& id : seen)
		CHECK(columns.column(id).contains(QStringLiteral("id")));
}

#include "UnitsChecks.inc"

int main(int argc, char** argv)
{
	QGuiApplication application(argc, argv);
	QQuickStyle::setStyle(QStringLiteral("Basic"));
	qInstallMessageHandler([](QtMsgType type, const QMessageLogContext&, const QString& message) {
		// Qt's own words about its animation timer off screen, on a busy
		// machine (tests/device_files/panel.cpp has the same case).
		const bool driver = message == QStringLiteral("QUnifiedTimer::stopAnimationDriver: driver is not running");
		if (!driver && (type == QtWarningMsg || type == QtCriticalMsg || type == QtFatalMsg))
			++warnings;
		std::fprintf(stderr, "%s\n", qPrintable(message));
	});
	const auto arguments = application.arguments();
	const auto caseAt = arguments.indexOf(QStringLiteral("--case"));
	const auto selectedCase = caseAt >= 0 ? arguments.value(caseAt + 1) : QString{};
	if (selectedCase.isEmpty() || selectedCase == QStringLiteral("words"))
		statusWordsTable();
	if (selectedCase.isEmpty() || selectedCase == QStringLiteral("plots"))
		severalPlots();
	if (selectedCase.isEmpty() || selectedCase == QStringLiteral("discard"))
		selectionDiscardContract();
	if (selectedCase.isEmpty() || selectedCase == QStringLiteral("defaults"))
		resetDefaultsInDetails();
	if (selectedCase.isEmpty() || selectedCase == QStringLiteral("grid"))
		gridRows();
	if (selectedCase.isEmpty() || selectedCase == QStringLiteral("grid-journey"))
		gridJourney();
	if (selectedCase.isEmpty() || selectedCase == QStringLiteral("independent"))
		independentFieldsAndRefusal();
	if (selectedCase.isEmpty() || selectedCase == QStringLiteral("exact"))
		exactAndOwnedValues();
	if (selectedCase.isEmpty() || selectedCase == QStringLiteral("category"))
		invalidatedRequestKeepsCategory();
	if (selectedCase.isEmpty() || selectedCase == QStringLiteral("deletion"))
		modelNotificationDeletion();
	if (selectedCase.isEmpty() || selectedCase == QStringLiteral("selection"))
		typedSelectionInQml();
	if (selectedCase.isEmpty() || selectedCase == QStringLiteral("panels"))
		threePanelsRetirementAndReconnect();
	if (selectedCase.isEmpty() || selectedCase == QStringLiteral("example"))
		actualExampleInputJourney();
	if (selectedCase.isEmpty() || selectedCase == QStringLiteral("response"))
		serviceResponseJourney();
	if (selectedCase.isEmpty() || selectedCase == QStringLiteral("read"))
		fieldReadJourney();
	if (selectedCase.isEmpty() || selectedCase == QStringLiteral("one-table"))
		oneTableBeforeAndAfterTheRead();
	if (selectedCase.isEmpty() || selectedCase == QStringLiteral("read-definition"))
		fieldReadFromDefinition();
	if (selectedCase.isEmpty() || selectedCase == QStringLiteral("unknown"))
		uncertainCommandFacts();
	if (selectedCase.isEmpty() || selectedCase == QStringLiteral("watch"))
		watchWithoutSource();
	if (selectedCase.isEmpty() || selectedCase == QStringLiteral("submitted"))
		submittedOncePerAcceptedRequest();
	if (selectedCase.isEmpty() || selectedCase == QStringLiteral("reasons"))
		refusedOrFailedInDetails();
	if (selectedCase.isEmpty() || selectedCase == QStringLiteral("reasons"))
		unansweredInDetails();
	if (selectedCase.isEmpty() || selectedCase == QStringLiteral("failed-read"))
		failedReadKeepsValues();
	if (selectedCase.isEmpty() || selectedCase == QStringLiteral("frames"))
		framesOnWritableValues();
	if (selectedCase.isEmpty() || selectedCase == QStringLiteral("form-width"))
		factsByType();
	if (selectedCase.isEmpty() || selectedCase == QStringLiteral("pick-read"))
		readOnPickWithChangesOff();
	if (selectedCase.isEmpty() || selectedCase == QStringLiteral("units"))
		unitsInSight();
	if (selectedCase.isEmpty() || selectedCase == QStringLiteral("units"))
		rangeColumn();
	if (selectedCase.isEmpty() || selectedCase == QStringLiteral("pick-kept"))
		pickWhileReading();
	if (selectedCase.isEmpty() || selectedCase == QStringLiteral("outcomes"))
		operationOutcomes();
	// Before "history", which declares a kind of the check's own that no
	// UndoKinds case proves.
	if (selectedCase.isEmpty() || selectedCase == QStringLiteral("plot"))
		plotUndoKinds();
	if (selectedCase.isEmpty() || selectedCase == QStringLiteral("history"))
		undoHistoryCore();
	if (selectedCase.isEmpty() || selectedCase == QStringLiteral("quiet"))
		settledBindingStaysQuiet();
	if (selectedCase.isEmpty() || selectedCase == QStringLiteral("columns-order"))
		columnsChangedFindsOrderWhole();
	CHECK(warnings == 0);
	if (application.arguments().contains(QStringLiteral("--application-leak-control")))
		injectedApplicationLeak();
	std::printf("Dynamic QML provider checks=%u warnings=%u\n", checks, warnings);
	return 0;
}

#include "main.moc"
