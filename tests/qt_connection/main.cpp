// Installed owner and reusable UI: real TCP, single FIFO, no replay. MIT.
#include <Telemetry/UX/EventLog.hpp>
#include <Telemetry/UX/PathCompletion.hpp>
#include <Telemetry/UX/QmlTypes.hpp>
#include <Telemetry/UX/QtConnectionBinding.hpp>
#include <Telemetry/UX/SessionProblems.hpp>
#include <Telemetry/UX/UndoHistory.hpp>
#include <Telemetry/UX/WatchlistModel.hpp>
#include <Telemetry/UX/WatchTraces.hpp>
#include <integration/qt/ConnectionSession.hpp>
#include "TcpDemoServer.hpp"
#include "../support/UndoKinds.hpp"
#include <QtCore/QRegularExpression>
#include <QtCore/QElapsedTimer>
#include <QtCore/QEventLoop>
#include <QtCore/QTimer>
#include <QtCore/QFile>
#include <QtCore/QTemporaryDir>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QLocale>
#include <QtGui/QClipboard>
#include <QtGui/QGuiApplication>
#include <QtGui/QImage>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlContext>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtQuickControls2/QQuickStyle>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <cstring>
#include <bit>
#include <cstdint>
#include <memory>
#include <vector>

namespace ux = telemetry::ux;
namespace host = telemetry::integration::qt;
namespace cl = telemetry::client;

// Drops.cpp: drag and drop with nested groups and the Watchlist on a group
// tree, through this real provider (the designer's sections 14 and 16).
unsigned dropsAtAnyDepth();
unsigned dropsOnSeveralPlots();

namespace {
unsigned checks = 0, warnings = 0;
#define CHECK(value)                                                                               \
	do {                                                                                           \
		++checks;                                                                                  \
		if (!(value)) {                                                                            \
			std::fprintf(stderr, "Qt Session check %u line %d: %s\n", checks, __LINE__, #value);   \
			std::abort();                                                                          \
		}                                                                                          \
	} while (false)

bool await(const std::function<bool()>& ready)
{
	QElapsedTimer time;
	time.start();
	do {
		QCoreApplication::processEvents();
		if (ready())
			return true;
		QTest::qWait(1);
	} while (time.elapsed() < 10000);
	return ready();
}

QModelIndex endpoint(QAbstractItemModel* model, const QString& name, const QModelIndex& parent = {},
                    int category = 0)
{
	for (int row = 0; row < model->rowCount(parent); ++row) {
		const auto index = model->index(row, 0, parent);
		if (model->data(index, ux::EndpointModel::IsEndpointRole).toBool() &&
		    model->data(index, ux::EndpointModel::NameRole).toString() == name &&
		    (!category || model->data(index, ux::EndpointModel::CategoryRole).toInt() == category))
			return index;
		const auto child = endpoint(model, name, index, category);
		if (child.isValid())
			return child;
	}
	return {};
}

// What a Device tree row's drag carries: an endpoint's path, or every endpoint's
// under a group, in the tree's order - built from the model's own pathOf and
// isGroup, as the panel does.
QStringList pathsUnder(QAbstractItemModel* model, const QModelIndex& at)
{
	QString path;
	bool group = false;
	CHECK(QMetaObject::invokeMethod(model, "pathOf", Q_RETURN_ARG(QString, path), Q_ARG(QModelIndex, at)));
	CHECK(QMetaObject::invokeMethod(model, "isGroup", Q_RETURN_ARG(bool, group), Q_ARG(QModelIndex, at)));
	if (!path.isEmpty() && !group)
		return {path};
	QStringList out;
	for (int row = 0; row < model->rowCount(at); ++row)
		out += pathsUnder(model, model->index(row, 0, at));
	return out;
}

QModelIndex member(QAbstractItemModel* model, const QString& name)
{
	const auto root = model->index(0, 0);
	if (model->canFetchMore(root))
		model->fetchMore(root);
	for (int row = 0; row < model->rowCount(root); ++row) {
		const auto index = model->index(row, 0, root);
		if (model->data(index, ux::ValueModel::NameRole).toString() == name)
			return index;
	}
	return {};
}

void connect(host::ConnectionSession& connection, inspector_qml::TcpDemoServer& peer)
{
	CHECK(await([&] {
		return !peer.hasClient();
	}));
	CHECK(connection.connectTcpReference(QStringLiteral("127.0.0.1"), peer.port()));
	const bool admitted = await([&] {
		return connection.ready();
	});
	if (!admitted)
		std::fprintf(stderr, "Session admission: %s\n", qPrintable(connection.lastError()));
	CHECK(admitted);
}

void readConfig(ux::DynamicConfiguratorProvider& provider)
{
	CHECK(provider.selectEndpoint(endpoint(provider.endpoints(), QStringLiteral("Config"))));
	CHECK(provider.refresh());
	CHECK(await([&] {
		return !provider.busy();
	}));
	CHECK(provider.values()->rowCount() == 1);
}

QQuickItem* visual(QQuickItem* parent, const QString& name, const QString& text = {})
{
	if (parent->isVisible() && parent->objectName() == name &&
	    (text.isEmpty() || parent->property("text").toString() == text))
		return parent;
	for (auto* child : parent->childItems())
		if (auto* item = visual(child, name, text))
			return item;
	return nullptr;
}

QQuickItem* control(QQuickItem* parent, const QString& name, const QString& text = {})
{
	QQuickItem* result = nullptr;
	const bool available = await([&] {
		result = visual(parent, name, text);
		return result && result->width() > 0 && result->height() > 0;
	});
	if (!available)
		std::fprintf(stderr, "Missing control %s text=%s under %s\n", qPrintable(name),
		             qPrintable(text), qPrintable(parent->objectName()));
	CHECK(available);
	return result;
}

void click(QQuickWindow& window, QQuickItem& item)
{
	// Layouts that just became visible (a header shown once something is
	// selected) place the item only when they are polished: from the top down.
	QList<QQuickItem*> chain;
	for (auto* level = &item; level; level = level->parentItem())
		chain.prepend(level);
	for (auto* level : chain)
		level->ensurePolished();
	// A table row keeps its logical width while only its Name column may be
	// visible. Its centre can therefore lie beyond the clipped TreeView and
	// hit another panel. Click the user's visible Name text, not hidden cells.
	auto* target = &item;
	if (item.objectName() == QStringLiteral("endpointRow")) {
		target = visual(&item, QStringLiteral("endpointRowName"));
		CHECK(target);
	}
	QRectF visible = target->mapRectToScene(target->boundingRect());
	for (auto* level = target->parentItem(); level; level = level->parentItem())
		if (level->clip()) visible = visible.intersected(level->mapRectToScene(level->boundingRect()));
	visible = visible.intersected(QRectF(QPointF{}, window.size()));
	const auto point = visible.center().toPoint();
	if (!target->isEnabled() || visible.isEmpty())
		std::fprintf(stderr, "Unreachable native click: %s target=%s visible=%.1f,%.1f %.1fx%.1f\n",
		    qPrintable(item.objectName()), qPrintable(target->objectName()), visible.x(), visible.y(),
		    visible.width(), visible.height());
	CHECK(target->isEnabled() && !visible.isEmpty() && point.x() >= 0 && point.y() >= 0 &&
	      point.x() < window.width() && point.y() < window.height());
	QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, point);
}

// The session runs only when it has work and cannot see a request a provider
// puts straight into its Workbench: each one wakes it (SDK-2b). Without that
// every Refresh, Apply, Command, Service and row write waited for the
// session's idle heartbeat, about a second. Idle, with providers bound and no
// Watchlist or preview running, nothing is published at all.
void wakesTheSession()
{
	inspector_qml::TcpDemoServer peer;
	peer.setWritableDemo(true);
	CHECK(peer.listen());
	host::ConnectionSession connection;
	ux::QtConnectionBinding presentation{&connection};
	presentation.setMutationsAllowed(true);
	auto* provider = presentation.createProvider();
	auto* sibling = presentation.createProvider();
	connect(connection, peer);
	provider->setAllowMutations(true);
	CHECK(sibling && sibling->connected());
	QSignalSpy progressed(&connection, &host::ConnectionSession::progressed);
	const auto idle = [&] {
		CHECK(await([&] {
			return !connection.busy() && !provider->busy() && !provider->watchPending() &&
			       !provider->watchActive() && !provider->watchWriting();
		}));
		QTest::qWait(50);
		progressed.clear();
		QTest::qWait(500);
		return progressed.count();
	};
	const auto quietBefore = idle();
	// Runs the loop as a program does, waiting for the next event and waking at
	// least every millisecond: await()'s 1 ms sleeps last a Windows timer
	// quantum, about 15.6 ms, and would measure the wait, not the request.
	// Each from rest: the pass the Session queues after a completion would
	// otherwise carry the next request out without a wake of its own.
	const auto timed = [&](const std::function<bool()>& submit, const std::function<bool()>& done) {
		CHECK(await([&] { return !connection.busy() && !provider->busy(); }));
		QTest::qWait(50);
		QTimer wake;
		wake.setTimerType(Qt::PreciseTimer);
		wake.start(1);
		QElapsedTimer clock;
		clock.start();
		CHECK(submit());
		while (!done() && clock.elapsed() < 10000)
			QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents);
		CHECK(done());
		return clock.elapsed();
	};
	CHECK(provider->selectEndpoint(endpoint(provider->endpoints(), QStringLiteral("Config"))));
	const auto refresh = timed([&] { return provider->refresh(); },
	                           [&] { return !provider->busy() && provider->values()->rowCount() == 1; });
	CHECK(provider->beginEdit());
	CHECK(provider->setScalarText(member(provider->values(), QStringLiteral("Gain")), QStringLiteral("2.5")));
	QSignalSpy applied(provider, &ux::DynamicConfiguratorProvider::applyFinished);
	const auto writes = peer.nativeWrites();
	const auto apply = timed([&] { return provider->apply(); },
	                         [&] { return applied.count() == 1 && !provider->busy(); });
	CHECK(applied.last().at(0).toBool() && peer.nativeWrites() == writes + 1);
	CHECK(provider->selectEndpoint(endpoint(provider->endpoints(), QStringLiteral("Execute"))));
	const auto commands = peer.executedCommands();
	const auto execute = timed([&] { return provider->executeCommand(); },
	                           [&] { return !provider->busy() && peer.executedCommands() == commands + 1; });
	CHECK(provider->selectEndpoint(endpoint(provider->endpoints(), QStringLiteral("Ping"), {}, 3)));
	QSignalSpy serviced(provider, &ux::DynamicConfiguratorProvider::serviceFinished);
	const auto service = timed([&] { return provider->callService(); },
	                           [&] { return serviced.count() == 1 && !provider->busy(); });
	CHECK(serviced.last().at(0).toBool());
	// A Watchlist row write is two requests: the Field read, then the write
	// with its read back.
	provider->setWatchIndividual(true);
	const auto setpoint = endpoint(provider->endpoints(), QStringLiteral("Setpoint"));
	CHECK(provider->addWatchMany({QVariant::fromValue(setpoint)}).value("added").toInt() == 1);
	CHECK(await([&] { return provider->canWriteWatch(); }));
	QSignalSpy wrote(provider, &ux::DynamicConfiguratorProvider::watchWriteFinished);
	const auto rowWrite = timed([&] { return provider->writeWatch(0, QStringLiteral("321")); },
	                            [&] { return wrote.count() == 1; });
	CHECK(wrote.last().at(0).toBool());
	const auto quietAfter = idle();
	std::printf("Qt Session wake refresh=%lldms apply=%lldms execute=%lldms service=%lldms row_write=%lldms "
	            "idle_progressed=%d,%d\n",
	            static_cast<long long>(refresh), static_cast<long long>(apply),
	            static_cast<long long>(execute), static_cast<long long>(service),
	            static_cast<long long>(rowWrite), int(quietBefore), int(quietAfter));
	CHECK(refresh < 100 && apply < 100 && execute < 100 && service < 100 && rowWrite < 100);
	CHECK(quietBefore == 0 && quietAfter == 0);
	connection.disconnect();
}

void twoPanels()
{
	QByteArray controlPayload;
	{
		inspector_qml::TcpDemoServer control;
		control.setWritableDemo(true);
		CHECK(control.listen());
		host::ConnectionSession session;
		ux::QtConnectionBinding binding{&session};
		binding.setMutationsAllowed(true);
		auto* provider = binding.createProvider();
		connect(session, control);
		readConfig(*provider);
		provider->setAllowMutations(true);
		CHECK(provider->beginEdit());
		CHECK(provider->setScalarText(member(provider->values(), QStringLiteral("Gain")),
		                              QStringLiteral("4.25")));
		QSignalSpy applied(provider, &ux::DynamicConfiguratorProvider::applyFinished);
		CHECK(provider->apply() && await([&] { return applied.count() == 1; }));
		CHECK(applied.last().at(0).toBool());
		controlPayload = control.lastWritePayload();
		CHECK(!controlPayload.isEmpty());
		session.disconnect();
	}
	inspector_qml::TcpDemoServer peer;
	peer.setWritableDemo(true);
	CHECK(peer.listen());
	host::ConnectionSession connection;
	ux::QtConnectionBinding presentation{&connection}, sibling{&connection};
	presentation.setMutationsAllowed(true);
	auto* first = presentation.createProvider();
	auto* second = sibling.createProvider();
	QQmlApplicationEngine engine;
	engine.rootContext()->setContextProperty(QStringLiteral("connection"), &connection);
	engine.rootContext()->setContextProperty(QStringLiteral("configuration"), first);
	engine.rootContext()->setContextProperty(QStringLiteral("measurements"), second);
	engine.load(QUrl{QStringLiteral("qrc:/Main.qml")});
	CHECK(engine.rootObjects().size() == 1);
	auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
	CHECK(window && QTest::qWaitForWindowExposed(window));
	// This journey counts only explicit foreground requests. Exercise the
	// user-visible preview opt-out, while the separate endpoint-preview UI
	// journey verifies background demand and its shared FIFO end to end.
	const auto trees = window->findChildren<QObject*>(QStringLiteral("endpointTreePane"));
	CHECK(trees.size() == 2);
	for (auto* tree : trees) CHECK(tree->setProperty("previewValues", false));
	click(*window, *control(window->contentItem(), QStringLiteral("openPlot")));
	auto* plotWindow = window->findChild<QQuickWindow*>(QStringLiteral("plotWindow"));
	CHECK(plotWindow && QTest::qWaitForWindowExposed(plotWindow));
	CHECK(control(plotWindow->contentItem(), QStringLiteral("plotPanel")));
	plotWindow->hide();
	CHECK(first->selection().isEmpty() && second->selection().isEmpty());
	connect(connection, peer);
	CHECK(first->connected() && second->connected());
	CHECK(first->selection().isEmpty() && second->selection().isEmpty() && peer.fieldReads() == 0);
	// Use the shipped window exactly as a user does: the previously blank
	// second pane must provide its own visible endpoint navigation and Refresh.
	auto* right = control(window->contentItem(), QStringLiteral("measurementPanel"));
	click(*window, *control(right, QStringLiteral("endpointRow"), QStringLiteral("Config")));
	CHECK(!second->selection().isEmpty() && first->selection().isEmpty());
	// A picked Field is read once by itself, for the panel that picked it.
	CHECK(await([&] {
		return !second->busy() && peer.fieldReads() == 1;
	}));
	CHECK(second->values()->rowCount() == 1 && first->values()->rowCount() == 0);
	CHECK(connection.workbench()->pending() == 0);
	auto* left = control(window->contentItem(), QStringLiteral("configurationPanel"));
	click(*window, *control(left, QStringLiteral("endpointRow"), QStringLiteral("Config")));
	CHECK(first->selection() == second->selection());
	CHECK(await([&] {
		return !first->busy() && peer.fieldReads() == 2;
	}));
	click(*window, *control(left, QStringLiteral("refreshButton")));
	CHECK(await([&] {
		return !first->busy() && first->values()->rowCount() == 1;
	}));
	CHECK(peer.fieldReads() == 3 && !second->busy());
	click(*window, *control(right, QStringLiteral("refreshButton")));
	CHECK(await([&] {
		return !second->busy() && second->values()->rowCount() == 1;
	}));
	CHECK(peer.fieldReads() == 4);
	// Concurrent explicit reads still use the one existing FIFO after those
	// independent real-QML selections and Refresh actions.
	CHECK(first->refresh());
	CHECK(second->refresh());
	CHECK(connection.workbench()->pending() == 2);
	CHECK(await([&] {
		return !first->busy() && !second->busy();
	}));
	CHECK(peer.fieldReads() == 6);
	CHECK(first->selection() == second->selection());
	const auto maximum = member(second->values(), QStringLiteral("Counter"));
	CHECK(second->values()->data(maximum, ux::ValueModel::ValueRole).toString() ==
	      QStringLiteral("18446744073709551615"));
	const auto arguments = QCoreApplication::arguments();
	const auto screenshot = arguments.indexOf(QStringLiteral("--screenshot"));
	if (screenshot >= 0 && screenshot + 1 < arguments.size())
		CHECK(window->grabWindow().save(arguments[screenshot + 1]));
	first->setAllowMutations(true);
	CHECK(first->beginEdit());
	CHECK(first->setScalarText(member(first->values(), QStringLiteral("Gain")),
	                           QStringLiteral("4.25")));
	const auto oldSelection = first->selectedEndpointIndex();
	const auto gain = member(first->values(), QStringLiteral("Gain"));
	const auto draftText = first->values()->data(gain, ux::ValueModel::EditorTextRole);
	QVariantList fields;
	for (int i = 0; i < 65; ++i) {
		const auto index = endpoint(first->endpoints(), QStringLiteral("Value_%1").arg(i));
		CHECK(index.isValid() && first->watchCandidate(index));
		fields.push_back(QVariant::fromValue(index));
	}
	const auto requestsBeforeBulk = peer.requests();
	QSignalSpy inserted(first->watchlist(), &QAbstractItemModel::rowsInserted);
	const auto added = first->addWatchMany(fields);
	CHECK(added.value("status") == "ok" && added.value("added").toInt() == 65);
	QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
	QCoreApplication::processEvents();
	CHECK(first->watchCount() == 65 && second->watchCount() == 0 && inserted.count() == 1);
	CHECK(peer.requests() == requestsBeforeBulk && connection.workbench()->pending() == 0);
	CHECK(first->editing() && first->selectedEndpointIndex() == oldSelection);
	CHECK(first->values()->data(gain, ux::ValueModel::EditorTextRole) == draftText);
	// The open draft does not hold the Watchlist. This peer serves no
	// ReadMany, so the refusal is the capability's, said in the status, and
	// the draft stays as it was.
	first->refreshWatch();
	QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
	QCoreApplication::processEvents();
	CHECK(peer.requests() == requestsBeforeBulk && !first->watchPending());
	CHECK(first->watchStatus().startsWith(QStringLiteral("This device can't read several Fields at once:")));
	CHECK(first->editing() && first->values()->data(gain, ux::ValueModel::EditorTextRole) == draftText);
	QSignalSpy applied(first, &ux::DynamicConfiguratorProvider::applyFinished);
	CHECK(first->apply());
	CHECK(await([&] {
		return applied.count() == 1;
	}));
	CHECK(applied.last().at(0).toBool() && peer.nativeWrites() == 1);
	CHECK(peer.lastWritePayload() == controlPayload); // Entire canonical write payload, byte for byte.
	CHECK(first->values()->data(member(first->values(), QStringLiteral("Gain")),
	                            ux::ValueModel::ValueRole).toString() == "4.25");
	// The shared registry tells the sibling, even through another adapter: what
	// it read stays on show, marked as read before the write.
	const auto kept = member(second->values(), QStringLiteral("Gain"));
	CHECK(kept.isValid() && second->values()->data(kept, ux::ValueModel::StaleRole).toBool());
	CHECK(second->values()->data(kept, ux::ValueModel::ValueRole).toString() != "4.25");
	connection.disconnect();
	CHECK(!first->connected() && !second->connected());
	CHECK(!first->writeOutcome().isEmpty());
	connect(connection, peer);
	// The same device: the endpoint is picked again and read, and nothing is written.
	CHECK(first->connected() && second->connected() && peer.nativeWrites() == 1);
	CHECK(!first->selection().isEmpty() && first->selection() == second->selection() && first->busy() && !first->allowMutations());
	CHECK(await([&] { return !first->busy() && !second->busy(); }));
	// Read again, not kept: this device starts from its defaults on every link.
	CHECK(first->values()->data(member(first->values(), QStringLiteral("Gain")), ux::ValueModel::ValueRole).toString() == "1" &&
	      !first->values()->property("stale").toBool());
	CHECK(!first->editing() && peer.nativeWrites() == 1);
}


QByteArray frameBits(const ux::WatchFrameRow& row)
{
	return QByteArray(reinterpret_cast<const char*>(row.value.bytes.data()), row.value.size);
}

void nativeWatchFrames()
{
	// This fixture's ordinary Descriptor does not advertise ReadMany: exercise
	// the real Individual callback, not an invented TCP capability.
	inspector_qml::TcpDemoServer peer;
	CHECK(peer.listen());
	host::ConnectionSession connection;
	ux::QtConnectionBinding presentation{&connection};
	auto* provider = presentation.createProvider();
	connect(connection, peer);
	provider->setWatchIndividual(true);
	for (const auto& name : {QStringLiteral("Counter"), QStringLiteral("Offset"), QStringLiteral("Mode")})
		CHECK(provider->addWatchMany({QVariant::fromValue(endpoint(provider->endpoints(), name))}).value("added").toInt() == 1);
	std::vector<ux::WatchFrame> frames;
	QObject observer;
	QObject::connect(provider, &ux::DynamicConfiguratorProvider::watchCompleted, &observer,
	                 [&](const ux::WatchFrame& frame) { frames.push_back(frame); });
	provider->refreshWatch();
	CHECK(await([&] { return frames.size() == 3 && !provider->watchActive() && !provider->watchPending(); }));
	const auto first = frames;
	for (std::size_t i = 0; i != first.size(); ++i) {
		const auto& frame = first[i];
		CHECK(frame.count == 1 && frame.exact && frame.correlated && frame.operation == ux::WatchOperation::FieldRead);
		CHECK(frame.phase == ux::WatchCompletionPhase::Current && frame.sequence == qint64(i + 1) && frame.portion == qint64(i));
		CHECK(frame.native.client == 0 && frame.native.dispatch == 0 && frame.native.endpoint == 0 &&
		      frame.native.codec == 0 && frame.native.value == 0 && frame.rows[0].itemStatus == 0 && frame.rows[0].valueStatus == 0);
		CHECK(frame.source.nativeSession != 0 && frame.source.fingerprint == connection.storage()->schema.fingerprint() &&
		      frame.source.schemaGeneration == connection.storage()->schema.generation());
		CHECK(frame.completed.monotonicNs >= frame.startedNs && frame.completed.utcMs > 0);
	}
	CHECK(first[0].rows[0].value.type.scalar == ux::WatchScalar::U64 && frameBits(first[0].rows[0]) == QByteArray::fromHex("ffffffffffffffff"));
	CHECK(first[1].rows[0].value.type.scalar == ux::WatchScalar::S64 && frameBits(first[1].rows[0]) == QByteArray::fromHex("0000000000000080"));
	CHECK(first[2].rows[0].value.type.scalar == ux::WatchScalar::S16 && first[2].rows[0].value.type.enumeration &&
	      frameBits(first[2].rows[0]) == QByteArray::fromHex("feff"));
	provider->refreshWatch();
	CHECK(await([&] { return frames.size() == 6 && !provider->watchActive(); }));
	for (std::size_t i = 0; i != first.size(); ++i)
		CHECK(frameBits(frames[i].rows[0]) == frameBits(first[i].rows[0])); // prior RX borrow has been reused
	peer.setNextFieldReadUnavailable();
	provider->refreshWatch();
	CHECK(await([&] { return frames.size() == 9 && !provider->watchActive(); }));
	CHECK(frames[6].count == 1 && frames[6].rows[0].id == first[0].rows[0].id &&
	      frames[6].phase == ux::WatchCompletionPhase::Current && frames[6].rows[0].value.size == 0);
	CHECK(frames[6].native.client == 0 && frames[6].native.dispatch == 9 &&
	      frames[6].rows[0].valueStatus != 0 && frames[6].rows[0].value.type.valid());
	// The live Plot's rings (LP-1): every read kept by its value's path,
	// plotted or not; a number no double holds exactly (Counter's u64 max),
	// or a failed read, keeps its place with no number; an enum is drawn as
	// states.
	auto* traces = qobject_cast<ux::WatchTraces*>(provider->watchTraces());
	auto* watched = provider->watchlist();
	QString counterPath, modePath;
	for (int row = 0; row < watched->rowCount(); ++row) {
		const auto path = watched->index(row, 0).data(ux::WatchlistModel::NameRole).toString();
		if (path.endsWith(QStringLiteral("/Counter")))
			counterPath = path;
		if (path.endsWith(QStringLiteral("/Mode")))
			modePath = path;
	}
	CHECK(traces && !counterPath.isEmpty() && !modePath.isEmpty());
	CHECK(traces->count(modePath) == 3 && traces->latest(modePath).toDouble() == -2.0 && traces->categorical(modePath));
	CHECK(traces->count(counterPath) == 3 && !traces->latest(counterPath).isValid() && !traces->categorical(counterPath));
	CHECK(traces->plot(modePath).isEmpty() && traces->plotted() == QStringList{modePath} && traces->newestNs() > 0);
	peer.setReplyDelay(20);
	provider->refreshWatch();
	CHECK(provider->watchPending());
	provider->stopWatch();
	CHECK(await([&] { return frames.size() == 10 && !provider->watchActive() && !provider->watchPending(); }));
	CHECK(frames.back().phase == ux::WatchCompletionPhase::Drained && frames.back().count == 1 && connection.ready());
	connection.disconnect();

	inspector_qml::TcpDemoServer writable;
	writable.setWritableDemo(true);
	CHECK(writable.listen());
	host::ConnectionSession zeros;
	ux::QtConnectionBinding zeroPresentation{&zeros};
	auto* zeroProvider = zeroPresentation.createProvider();
	connect(zeros, writable);
	zeroProvider->setWatchIndividual(true);
	for (const auto& name : {QStringLiteral("SignedZero32"), QStringLiteral("SignedZero64")})
		CHECK(zeroProvider->addWatchMany({QVariant::fromValue(endpoint(zeroProvider->endpoints(), name))}).value("added").toInt() == 1);
	std::vector<ux::WatchFrame> zeroFrames;
	QObject::connect(zeroProvider, &ux::DynamicConfiguratorProvider::watchCompleted, &observer,
	                 [&](const ux::WatchFrame& frame) { zeroFrames.push_back(frame); });
	zeroProvider->refreshWatch();
	CHECK(await([&] { return zeroFrames.size() == 2 && !zeroProvider->watchActive(); }));
	CHECK(zeroFrames[0].exact && zeroFrames[0].rows[0].value.type.scalar == ux::WatchScalar::F32 &&
	      frameBits(zeroFrames[0].rows[0]) == QByteArray::fromHex("00000080"));
	CHECK(zeroFrames[1].exact && zeroFrames[1].rows[0].value.type.scalar == ux::WatchScalar::F64 &&
	      frameBits(zeroFrames[1].rows[0]) == QByteArray::fromHex("0000000000000080"));
	zeros.disconnect();
}

void bulkSessionWatch()
{
	inspector_qml::TcpDemoServer peer;
	CHECK(peer.listen());
	host::ConnectionSession connection;
	ux::QtConnectionBinding presentation{&connection};
	auto* first = presentation.createProvider();
	auto* second = presentation.createProvider();
	connect(connection, peer);
	const auto voltage = endpoint(first->endpoints(), QStringLiteral("Offset"));
	const auto counter = endpoint(first->endpoints(), QStringLiteral("Counter"));
	const auto samples = endpoint(first->endpoints(), QStringLiteral("Samples"));
	const auto foreign = endpoint(second->endpoints(), QStringLiteral("Counter"));
	CHECK(voltage.isValid() && counter.isValid() && samples.isValid() && foreign.isValid());
	const auto requests = peer.requests();
	QSignalSpy inserted(first->watchlist(), &QAbstractItemModel::rowsInserted);
	const auto invalid = first->addWatchMany({QVariant::fromValue(voltage), QVariant::fromValue(foreign)});
	CHECK(invalid.value("status") == "invalid" && first->watchCount() == 0);
	const auto added = first->addWatchMany({QVariant::fromValue(voltage), QVariant::fromValue(counter),
	                                        QVariant::fromValue(counter), QVariant::fromValue(samples)});
	CHECK(added.value("status") == "ok" && added.value("added").toInt() == 2);
	CHECK(added.value("duplicate").toInt() == 1 && added.value("unsupported").toInt() == 1);
	CHECK(first->watchCount() == 2 && inserted.count() == 1 && peer.requests() == requests);
	CHECK(first->selection().isEmpty() && connection.workbench()->pending() == 0);
	QPointer<ux::DynamicConfiguratorProvider> doomed = presentation.createProvider();
	QObject observer;
	const auto doomedIndex = endpoint(doomed->endpoints(), QStringLiteral("Counter"));
	QObject::connect(doomed->watchlist(), &QAbstractItemModel::rowsAboutToBeInserted, &observer,
	                 [&] { delete doomed.data(); });
	const auto destroyed = doomed->addWatchMany({QVariant::fromValue(doomedIndex)});
	CHECK(!doomed && destroyed.value("added").toInt() == 1 && peer.requests() == requests);
	connection.disconnect();
}

// The Device tree's watch boxes (T-1). A group's box covers every Field under
// it the Watchlist can hold, and shows all, some or none. It watches or stops
// watching them in one step with no request sent. Undo puts the rows back
// where they were; steps stack, the last taken back first (UR-1).
void groupWatchBoxes()
{
	inspector_qml::TcpDemoServer peer;
	peer.setWritableDemo(true);
	CHECK(peer.listen());
	host::ConnectionSession connection;
	ux::QtConnectionBinding presentation{&connection};
	auto* provider = presentation.createProvider();
	auto* other = presentation.createProvider();
	ux::UndoHistory history;
	provider->setHistory(&history);
	CHECK(provider->history() == &history && other->history() == nullptr);
	connect(connection, peer);
	auto* model = provider->endpoints();
	const auto first = endpoint(model, QStringLiteral("Value_0"));
	const auto second = endpoint(model, QStringLiteral("Value_1"));
	const auto third = endpoint(model, QStringLiteral("Value_2"));
	const auto command = endpoint(model, QStringLiteral("Execute"));
	CHECK(first.isValid() && second.isValid() && third.isValid() && command.isValid());
	const auto group = first.parent();
	int holdable = 0;
	for (int row = 0; row < model->rowCount(group); ++row)
		holdable += provider->watchState(model->index(row, 0, group)) >= 0 ? 1 : 0;
	CHECK(holdable >= 3 && holdable <= ux::watchlistRowLimit);
	const auto requests = peer.requests();
	const auto watched = [&](const QModelIndex& index) { return QVariantList{QVariant::fromValue(index)}; };
	// A Command has no box; the Fields start empty.
	CHECK(provider->watchState(command) == -1 && provider->watchState(first) == Qt::Unchecked &&
	      provider->watchState(group) == Qt::Unchecked && !history.canUndo());
	CHECK(provider->watchLimit() == ux::watchlistRowLimit && ux::watchlistRowLimit == 8192);
	auto result = provider->setWatchMany(watched(first), true);
	CHECK(result.value("status") == "ok" && result.value("changed").toInt() == 1);
	CHECK(provider->watchState(first) == Qt::Checked && provider->watchState(group) == Qt::PartiallyChecked);
	CHECK(result.value("serial").toInt() == history.undoSerial() &&
	      history.undoText() == QStringLiteral("Add scaling/Value_0 to the Watchlist"));
	// The group: every Field it holds, the one already watched unchanged.
	QSignalSpy inserted(provider->watchlist(), &QAbstractItemModel::rowsInserted);
	result = provider->setWatchMany(watched(group), true);
	CHECK(result.value("status") == "ok" && result.value("changed").toInt() == holdable - 1 &&
	      result.value("unchanged").toInt() == 1 && result.value("fields").toInt() == holdable);
	CHECK(inserted.count() == 1 && provider->watchCount() == holdable &&
	      provider->watchState(group) == Qt::Checked && history.canUndo());
	CHECK(history.undoText() == QStringLiteral("Add %1 values to the Watchlist").arg(holdable - 1));
	// Undo takes back what the group added, and only that; Redo does it again.
	CHECK(history.undo());
	CHECK(provider->watchCount() == 1 && provider->watchState(group) == Qt::PartiallyChecked &&
	      history.undoText() == QStringLiteral("Add scaling/Value_0 to the Watchlist") && history.canRedo());
	CHECK(history.redo() && provider->watchCount() == holdable && history.undo() && provider->watchCount() == 1);
	// Unwatching the group, then Undo: the rows come back in their order.
	CHECK(provider->setWatchMany(watched(third), true).value("changed").toInt() == 1);
	CHECK(provider->setWatchMany(watched(second), true).value("changed").toInt() == 1);
	const auto names = [&] {
		QStringList list;
		for (int row = 0; row < provider->watchlist()->rowCount(); ++row)
			list << provider->watchlist()->index(row, 0).data(Qt::DisplayRole).toString();
		return list;
	};
	const auto before = names();
	CHECK(before.size() == 3);
	QSignalSpy removed(provider->watchlist(), &QAbstractItemModel::rowsRemoved);
	result = provider->setWatchMany(watched(group), false);
	CHECK(result.value("status") == "ok" && result.value("changed").toInt() == 3 &&
	      provider->watchCount() == 0 && provider->watchState(group) == Qt::Unchecked &&
	      removed.count() == 1);
	CHECK(history.undoText() == QStringLiteral("Remove 3 values from the Watchlist"));
	CHECK(history.undo() && names() == before);
	// Rows apart from one another: taken out run by run, put back in place.
	const auto fourth = endpoint(model, QStringLiteral("Value_3"));
	CHECK(provider->setWatchMany(watched(fourth), true).value("changed").toInt() == 1);
	const auto four = names();
	result = provider->setWatchMany({QVariant::fromValue(first), QVariant::fromValue(second)}, false);
	CHECK(result.value("status") == "ok" && result.value("changed").toInt() == 2 && provider->watchCount() == 2);
	CHECK(history.undo() && names() == four);
	CHECK(provider->setWatchMany(watched(fourth), false).value("changed").toInt() == 1);
	// Steps stack: a row removed after the group was ticked is put back
	// first, then the tick is taken back.
	CHECK(provider->setWatchMany(watched(group), true).value("status") == "ok");
	const auto ticked = history.undoSerial();
	const auto all = names();
	provider->removeWatch(0);
	CHECK(history.undoSerial() != ticked && history.undoText().startsWith(QStringLiteral("Remove scaling/")));
	CHECK(history.undo() && history.undoSerial() == ticked && names() == all);
	// Another provider's index is refused; nothing was sent to the device.
	CHECK(provider->setWatchMany(watched(endpoint(other->endpoints(), QStringLiteral("Value_0"))), true)
	          .value("status") == "invalid");
	CHECK(peer.requests() == requests && connection.workbench()->pending() == 0);
	connection.disconnect();
	CHECK(provider->watchState(group) == -1 &&
	      provider->setWatchMany(watched(group), true).value("status") == "refused");
}

// Values inside struct and array Fields have boxes (S3-A). A struct's box is
// three-state over all its values, opened or not; a member's box is its own.
// Opening a struct changes no box and keeps Undo. One read answers every value
// ticked in one Field. The struct demo's Config holds 21 values: Gain, Counter,
// Offset, Enabled, OperatingMode, Matrix[2][2], FloatBits[6], DoubleBits[6].
void memberWatchBoxes()
{
	inspector_qml::TcpDemoServer peer;
	peer.setWritableDemo(true);
	CHECK(peer.listen());
	host::ConnectionSession connection;
	ux::QtConnectionBinding presentation{&connection};
	auto* provider = presentation.createProvider();
	ux::UndoHistory history;
	provider->setHistory(&history);
	connect(connection, peer);
	auto* model = provider->endpoints();
	// A row under parent by name, its rows fetched first; any provider's model.
	const auto child = [](const QModelIndex& parent, const QString& name) {
		auto* rows = const_cast<QAbstractItemModel*>(parent.model());
		while (rows->canFetchMore(parent))
			rows->fetchMore(parent);
		for (int row = 0; row < rows->rowCount(parent); ++row) {
			const auto index = rows->index(row, 0, parent);
			if (index.data(ux::EndpointModel::NameRole).toString() == name)
				return index;
		}
		return QModelIndex{};
	};
	const auto one = [](const QModelIndex& index) { return QVariantList{QVariant::fromValue(index)}; };
	const auto config = endpoint(model, QStringLiteral("Config"), {}, 1);
	CHECK(config.isValid() && provider->watchState(config) == Qt::Unchecked && provider->watchRefusal(config).isEmpty());
	auto tally = provider->watchTally(config);
	CHECK(tally.value("total").toInt() == 21 && tally.value("watched").toInt() == 0 && tally.value("kind") == "values");
	const auto gain = child(config, QStringLiteral("Gain"));
	CHECK(gain.isValid() && provider->watchState(gain) == Qt::Unchecked);
	auto result = provider->setWatchMany(one(gain), true);
	CHECK(result.value("status") == "ok" && result.value("changed").toInt() == 1 && result.value("values").toBool());
	CHECK(provider->watchState(gain) == Qt::Checked && provider->watchState(config) == Qt::PartiallyChecked &&
	      history.undoText() == QStringLiteral("Add device/Config.Gain to the Watchlist"));
	// Opening more of the struct changes no box and no step.
	const auto matrix = child(config, QStringLiteral("Matrix"));
	const auto second = child(matrix, QStringLiteral("[1]"));
	const auto cell = child(second, QStringLiteral("[0]"));
	CHECK(cell.isValid() && history.count() == 1 && provider->watchState(matrix) == Qt::Unchecked);
	CHECK(provider->watchTally(matrix).value("kind") == "values" && provider->watchTally(matrix).value("total").toInt() == 4);
	CHECK(provider->watchTally(second).value("kind") == "elements");
	CHECK(provider->setWatchMany(one(cell), true).value("changed").toInt() == 1);
	CHECK(provider->watchState(cell) == Qt::Checked && provider->watchState(second) == Qt::PartiallyChecked &&
	      provider->watchState(matrix) == Qt::PartiallyChecked && provider->watchState(gain) == Qt::Checked);
	tally = provider->watchTally(config);
	CHECK(tally.value("watched").toInt() == 2 && tally.value("total").toInt() == 21);
	// Rows are named by path and keep their member text; written from the row
	// by writing Config, a writable struct within one write.
	auto* list = provider->watchlist();
	CHECK(list->rowCount() == 2 && list->index(0, 0).data(Qt::DisplayRole).toString() == "device/Config.Gain" &&
	      list->index(1, 0).data(Qt::DisplayRole).toString() == "device/Config.Matrix[1][0]" &&
	      list->index(1, 0).data(ux::WatchlistModel::MemberRole).toString() == "Matrix[1][0]" &&
	      list->index(0, 0).data(ux::WatchlistModel::WritableRole).toBool());
	// One read of Config answers both, as one frame.
	std::vector<ux::WatchFrame> frames;
	QObject observer;
	QObject::connect(provider, &ux::DynamicConfiguratorProvider::watchCompleted, &observer,
	                 [&](const ux::WatchFrame& frame) { frames.push_back(frame); });
	provider->refreshWatch();
	CHECK(await([&] { return frames.size() == 1 && !provider->watchActive() && !provider->watchPending(); }));
	CHECK(frames[0].operation == ux::WatchOperation::FieldRead && frames[0].count == 2 && frames[0].exact &&
	      frames[0].correlated && frames[0].phase == ux::WatchCompletionPhase::Current);
	CHECK(frames[0].rows[0].id == frames[0].rows[1].id && frames[0].rows[0].leaf == 1 && frames[0].rows[1].leaf == 8);
	CHECK(frames[0].rows[0].value.type.scalar == ux::WatchScalar::F32 &&
	      frames[0].rows[1].value.type.scalar == ux::WatchScalar::S32);
	CHECK(list->index(0, 0).data(ux::WatchlistModel::TextRole).toString() == "1" &&
	      list->index(1, 0).data(ux::WatchlistModel::TextRole).toString() == "3" &&
	      list->index(1, 0).data(ux::WatchlistModel::TypeTextRole).toString() == "i32");
	// Ticking the struct takes the rest; unticking takes all; Undo puts them back.
	result = provider->setWatchMany(one(config), true);
	CHECK(result.value("changed").toInt() == 19 && result.value("unchanged").toInt() == 2 &&
	      result.value("fields").toInt() == 21 && provider->watchState(config) == Qt::Checked);
	CHECK(history.undoText() == QStringLiteral("Add 19 values of device/Config to the Watchlist"));
	result = provider->setWatchMany(one(config), false);
	CHECK(result.value("changed").toInt() == 21 && provider->watchCount() == 0 &&
	      provider->watchState(config) == Qt::Unchecked && provider->watchState(gain) == Qt::Unchecked);
	CHECK(history.undoText() == QStringLiteral("Remove 21 values of device/Config from the Watchlist"));
	CHECK(history.undo() && provider->watchCount() == 21 && provider->watchState(cell) == Qt::Checked);
	connection.disconnect();
	CHECK(provider->watchState(config) == -1 && provider->watchState(gain) == -1);

	// The data demo: an array larger than the room left, a struct with no values,
	// and a range row ticking its 256 elements.
	inspector_qml::TcpDemoServer data;
	CHECK(data.listen());
	host::ConnectionSession dataConnection;
	ux::QtConnectionBinding dataPresentation{&dataConnection};
	auto* dataProvider = dataPresentation.createProvider();
	connect(dataConnection, data);
	auto* dataModel = dataProvider->endpoints();
	const auto samples = endpoint(dataModel, QStringLiteral("Samples"), {}, 1);
	const auto empty = endpoint(dataModel, QStringLiteral("Empty"), {}, 1);
	CHECK(dataProvider->watchState(samples) == Qt::Unchecked);
	CHECK(dataProvider->watchTally(samples).value("kind") == "elements" &&
	      dataProvider->watchTally(samples).value("total").toInt() == 16384);
	result = dataProvider->setWatchMany(one(samples), true);
	CHECK(result.value("status") == "capacity" && result.value("fields").toInt() == 16384 &&
	      result.value("adding").toInt() == 16384 &&
	      result.value("room").toInt() == ux::watchlistRowLimit && result.value("values").toBool() && dataProvider->watchCount() == 0);
	CHECK(dataProvider->watchState(empty) == -1 && dataProvider->watchRefusal(empty) == "data/Empty has no values to watch.");
	// Typed, the same room is said before Enter, and a paste adds all or nothing.
	CHECK(dataProvider->checkWatchPath(QStringLiteral("data/Samples")).value("status") == "error" &&
	      dataProvider->checkWatchPath(QStringLiteral("data/Samples")).value("message").toString().contains(QStringLiteral("room for %1").arg(QLocale().toString(ux::watchlistRowLimit))));
	CHECK(dataProvider->addWatchPaths({QStringLiteral("data/Samples")}).value("status") == "capacity" &&
	      dataProvider->watchCount() == 0);
	CHECK(dataProvider->checkWatchPath(QStringLiteral("data/Samples[300]")).value("message") == "Enter adds data/Samples[300]");
	const auto range = child(samples, QStringLiteral("[256 … 511]"));
	CHECK(range.isValid() && dataProvider->watchState(range) == Qt::Unchecked);
	result = dataProvider->setWatchMany(one(range), true);
	CHECK(result.value("status") == "ok" && result.value("changed").toInt() == 256);
	CHECK(dataProvider->watchState(range) == Qt::Checked && dataProvider->watchState(samples) == Qt::PartiallyChecked);
	auto* dataList = dataProvider->watchlist();
	CHECK(dataList->index(3, 0).data(Qt::DisplayRole).toString() == "data/Samples[259]" &&
	      dataList->index(3, 0).data(ux::WatchlistModel::MemberRole).toString() == "[259]");
	dataConnection.disconnect();
}

// The "+" row's API over a real session (WL-4b): a typed path in words, what
// may come next, and pasted lines added as one change Undo takes back.
void watchPaths()
{
	inspector_qml::TcpDemoServer peer;
	peer.setWritableDemo(true);
	CHECK(peer.listen());
	host::ConnectionSession connection;
	ux::QtConnectionBinding presentation{&connection};
	auto* provider = presentation.createProvider();
	ux::UndoHistory history;
	provider->setHistory(&history);
	connect(connection, peer);
	const auto check = [&](const char* text) { return provider->checkWatchPath(QString::fromUtf8(text)); };
	auto said = check("device/Config.Gain");
	CHECK(said.value("status") == "adds" && said.value("message") == "Enter adds device/Config.Gain" &&
	      said.value("adds").toInt() == 1);
	said = check("device/Config");
	CHECK(said.value("status") == "adds" && said.value("adds").toInt() == 21);
	CHECK(check("control/Execute").value("message") == "control/Execute is a Command: the Watchlist takes Fields. Add it to the Batch.");
	CHECK(check("service/Transform").value("message") == "service/Transform is a Service: the Watchlist takes Fields. Add it to the Batch.");
	// A group adds every value under it (WL-10b).
	CHECK(check("device").value("status") == "adds" && check("device/").value("adds").toInt() > 21);
	CHECK(check("device/Nope").value("status") == "missing");
	CHECK(check("device/Config.Gainn").value("status") == "error" &&
	      check("device/Config.Gainn").value("message").toString().contains("Did you mean Gain?"));
	CHECK(check("Gain").value("status") == "error" && check("  ").value("status") == "empty");
	// What the "+" row lists is PathCompletion's, from the descriptor, in its order.
	ux::PathCompletion completion;
	completion.setSource(provider);
	completion.setText(QStringLiteral("device/Config."));
	CHECK(!completion.paths().isEmpty() && completion.paths().first() == "device/Config.Gain");
	// Found as the Device tree finds: by a segment of the name.
	completion.setText(QStringLiteral("Conf"));
	CHECK(completion.paths().contains(QStringLiteral("device/Config")));
	completion.setSource(nullptr);
	// Pasted lines: a path, a copied "path = value", a struct for all its
	// values, one not on this device, a Command; one change, Undo takes it back.
	auto added = provider->addWatchPaths({QStringLiteral("device/Config.Gain = 1.5"), QStringLiteral("device/SignedZero32\t-0"),
	                                      QStringLiteral("device/Nope"), QStringLiteral("control/Execute"),
	                                      QStringLiteral(""), QStringLiteral("device/Config.Gain")});
	// The one not on this device is kept as a row that says so (WL-4c).
	CHECK(added.value("status") == "ok" && added.value("added").toInt() == 2 && provider->watchCount() == 3);
	CHECK(added.value("missing").toList() == QVariantList({QStringLiteral("device/Nope")}));
	CHECK(added.value("refused").toList().size() == 1 && added.value("serial").toInt() == history.undoSerial() &&
	      history.undoText() == QStringLiteral("Add 3 values to the Watchlist"));
	said = check("device/Config.Gain");
	CHECK(said.value("status") == "watched" && said.value("row").toInt() >= 0);
	said = check("device/Nope");
	CHECK(said.value("status") == "watched" && said.value("row").toInt() == 2);
	CHECK(provider->addWatchPaths({QStringLiteral("device/Nope")}).value("already").toInt() == 1 && provider->watchCount() == 3);
	CHECK(history.undo() && provider->watchCount() == 0);
	CHECK(provider->addWatchPaths({QStringLiteral("device/Config")}).value("added").toInt() == 21 &&
	      provider->watchCount() == 21);
	// While the Watchlist polls, a typed path goes in between two reads (fix 8).
	provider->startWatch();
	CHECK(await([&] { return provider->watchActive(); }));
	CHECK(provider->addWatchPaths({QStringLiteral("device/SignedZero32")}).value("added").toInt() == 1 &&
	      provider->watchCount() == 22);
	provider->stopWatch();
	CHECK(await([&] { return !provider->watchActive(); }));
	connection.disconnect();
}

// A project saves the Watchlist as paths: {group, name} for a whole Field,
// {group, name, member} for a value inside one. Saved rows come back in their
// order; a path this device does not have is reported by its position.
void watchBindings()
{
	inspector_qml::TcpDemoServer peer;
	peer.setWritableDemo(true);
	CHECK(peer.listen());
	host::ConnectionSession connection;
	ux::QtConnectionBinding presentation{&connection};
	auto* provider = presentation.createProvider();
	CHECK(provider->watchBindings().isEmpty() && provider->addWatchBindings({}).value("status") == "refused");
	connect(connection, peer);
	auto* model = provider->endpoints();
	const auto child = [model](const QModelIndex& parent, const QString& name) {
		while (model->canFetchMore(parent))
			model->fetchMore(parent);
		for (int row = 0; row < model->rowCount(parent); ++row) {
			const auto index = model->index(row, 0, parent);
			if (index.data(ux::EndpointModel::NameRole).toString() == name)
				return index;
		}
		return QModelIndex{};
	};
	const auto config = endpoint(model, QStringLiteral("Config"), {}, 1);
	const auto setpoint = endpoint(model, QStringLiteral("Setpoint"), {}, 1);
	const auto gain = child(config, QStringLiteral("Gain"));
	const auto cell = child(child(child(config, QStringLiteral("Matrix")), QStringLiteral("[1]")), QStringLiteral("[0]"));
	CHECK(provider->setWatchMany({QVariant::fromValue(setpoint)}, true).value("changed").toInt() == 1);
	CHECK(provider->setWatchMany({QVariant::fromValue(gain), QVariant::fromValue(cell)}, true).value("changed").toInt() == 2);
	auto* list = provider->watchlist();
	const auto names = [list] {
		QStringList all;
		for (int row = 0; row < list->rowCount(); ++row)
			all << list->index(row, 0).data(Qt::DisplayRole).toString();
		return all;
	};
	const auto before = names();
	const auto saved = provider->watchBindings();
	CHECK(saved.size() == 3);
	CHECK(saved[0].toMap() == QVariantMap({{"group", "device"}, {"name", "Setpoint"}}));
	CHECK(saved[1].toMap() == QVariantMap({{"group", "device"}, {"name", "Config"}, {"member", "Gain"}}));
	CHECK(saved[2].toMap() == QVariantMap({{"group", "device"}, {"name", "Config"}, {"member", "Matrix[1][0]"}}));
	provider->clearWatch();
	CHECK(provider->watchCount() == 0);
	auto entries = saved;
	entries << QVariantMap({{"group", "device"}, {"name", "Config"}, {"member", "Matrix[2][0]"}})
	        << QVariantMap({{"group", "device"}, {"name", "Absent"}})
	        << QVariantMap({{"group", "device"}, {"name", "Config"}});
	const auto result = provider->addWatchBindings(entries);
	CHECK(result.value("status") == "ok" && result.value("added").toInt() == 3);
	CHECK(result.value("missing").toList() == QVariantList({3, 4, 5}));
	// Each one this device has no value for is kept as a row that says why
	// (WL-4c): an element past the end can't be watched, an absent Field is
	// not on the device, and a struct kept whole becomes its other values.
	const auto now = names();
	CHECK(now.mid(0, 5) == before + QStringList({QStringLiteral("device/Config.Matrix[2][0]"), QStringLiteral("device/Absent")}));
	CHECK(list->index(3, 0).data(ux::WatchlistModel::StatusRole) == "Unwatchable" &&
	      !list->index(3, 0).data(ux::WatchlistModel::WriteRefusalRole).toString().isEmpty());
	CHECK(list->index(4, 0).data(ux::WatchlistModel::StatusRole) == "Missing");
	CHECK(now.size() > 6 && !now.contains(QStringLiteral("device/Config")) && now.count(QStringLiteral("device/Config.Gain")) == 1);
	CHECK(provider->watchState(gain) == Qt::Checked);
	// Added again, nothing more: values once, kept paths once.
	const auto again = provider->addWatchBindings(entries);
	CHECK(again.value("status") == "ok" && names() == now);
	const auto kept = provider->watchBindings();
	connection.disconnect();
	// The rows outlive the device, saved by the same paths (WL-4c).
	CHECK(await([&] { return provider->watchBindings() == kept; }));
}

// Finding what to add to the Batch by name or path (BA-1). This server has
// no Batch, so the lines are read and refused in words; adding them, and
// executing what was added, is checked against the Client's demo device,
// which has one.
void batchPaths()
{
	inspector_qml::TcpDemoServer peer;
	peer.setWritableDemo(true);
	CHECK(peer.listen());
	host::ConnectionSession connection;
	ux::QtConnectionBinding presentation{&connection};
	auto* provider = presentation.createProvider();
	CHECK(provider->checkBatchPath(QStringLiteral("  ")).value("status") == "empty");
	connect(connection, peer);
	const auto check = [provider](const char* text) { return provider->checkBatchPath(QString::fromUtf8(text)); };
	// A name two endpoints share asks for a choice; a kind word makes it.
	CHECK(check("Ping").value("status") == "choose" && check("ping").value("message").toString().contains("2 endpoints"));
	const auto command = check("command control/Ping");
	CHECK(command.value("status") == "unsupported" && command.value("operation") == "command" &&
	      command.value("path") == "control/Ping" && command.value("message") == "This device has no Batch.");
	CHECK(check("service Ping").value("operation") == "service");
	// A value inside a Field names the Field, read whole.
	const auto member = check("device/Config.Gain");
	CHECK(member.value("path") == "device/Config" && member.value("operation") == "read");
	CHECK(check("Setpoint").value("path") == "device/Setpoint");
	// One whose input has a struct or an array is added like any other, at
	// its initial values to be set on the item (BA-4b) - had this device a Batch.
	const auto input = check("control/Execute");
	CHECK(input.value("status") == "unsupported" && input.value("operation") == "command" &&
	      input.value("path") == "control/Execute");
	// Input to one that takes none is refused in words; a Field's "= value" still is.
	const auto none = check("command control/Ping now");
	CHECK(none.value("status") == "error" && none.value("message") == "control/Ping takes no input; remove \"now\".");
	// A kind word in the plural chooses as the singular does.
	CHECK(check("commands Ping").value("operation") == "command" && check("Services ping").value("operation") == "service");
	CHECK(check("Nope").value("status") == "missing" && check("Nope").value("message") == "Nothing on this device matches \"Nope\".");
	CHECK(check("device/Nope").value("message") == "Nothing on this device matches \"device/Nope\".");
	// "path = value" writes a Field (WL-10b): understood as a write, refused
	// here only because this device has no Batch.
	CHECK(check("device/Setpoint = 3").value("status") == "unsupported" &&
	      check("device/Setpoint = 3").value("operation") == "write");
	// What the "+" row lists is PathCompletion's (WL-10b): groups first, then
	// Fields, Commands, Services, as the Device tree finds.
	ux::PathCompletion completion;
	completion.setSource(provider);
	completion.setTarget(ux::PathCompletion::Target::Batch);
	const auto rows = [&](const QString& text) {
		completion.setText(text);
		return completion.paths();
	};
	CHECK(!rows(QStringLiteral("dev")).isEmpty() && completion.get(0).value("kind") == "group" &&
	      completion.get(0).value("path") == "device" && completion.get(0).value("completion") == "device/" &&
	      completion.get(0).value("typeText").toString().contains("Field"));
	// Inside a struct Field: its members, each a read of the Field.
	const auto members = rows(QStringLiteral("device/Config."));
	CHECK(!members.isEmpty());
	for (const auto& path : members)
		CHECK(path.startsWith("device/Config."));
	const auto pings = rows(QStringLiteral("Pi"));
	CHECK(pings.contains("control/Ping") && pings.contains("service/Ping") &&
	      pings.indexOf("control/Ping") < pings.indexOf("service/Ping"));
	// A kind word lists that kind only.
	CHECK(rows(QStringLiteral("command Pi")).contains("control/Ping") && !completion.paths().contains("service/Ping"));
	CHECK(completion.get(0).value("completion").toString().startsWith("command "));
	// A group's endpoints, each a Command here.
	CHECK(rows(QStringLiteral("control/")).size() == 4);
	for (int at = 0; at < completion.rowCount(); ++at)
		CHECK(completion.get(at).value("kind") == "command");
	// Half typed: the best match is the first, highlighted for Enter.
	CHECK(rows(QStringLiteral("Setp")).first() == "device/Setpoint" && completion.best() == 0);
	completion.setSource(nullptr);
	// A value inside the Field must be one.
	CHECK(check("device/Config.Gian").value("status") == "error" &&
	      check("device/Config.Gian").value("message").toString().contains("Did you mean Gain?"));
	// Every line or none, each refusal in words.
	const auto added = provider->addBatchPaths({QStringLiteral("device/Setpoint"), QStringLiteral("Nope")});
	CHECK(added.value("status") == "refused" && added.value("added").toInt() == 0 &&
	      added.value("refused").toList().size() == 2 && provider->batchCount() == 0);
	CHECK(added.value("message") == "Not added: line 1, device/Setpoint - This device has no Batch. · 2 of 2 lines refused");
	CHECK(provider->addBatchPaths({QStringLiteral("device/Setpoint")}).value("message") == "This device has no Batch.");
	// A Field is read whole: a struct, any of its members, or the struct with
	// all of them is one item; a group is one per Field; a Command one.
	const auto items = [provider](const QStringList& lines) { return provider->batchItemCount(lines); };
	CHECK(items({QStringLiteral("device/Config")}) == 1);
	CHECK(items({QStringLiteral("device/Config.Gain"), QStringLiteral("device/Config.Matrix[1][0]")}) == 1);
	CHECK(items({QStringLiteral("device/Config.Gain"), QStringLiteral("device/Config"), QStringLiteral("device/Config.Matrix[1][0]")}) == 1);
	const auto groupItems = items({QStringLiteral("device")});
	CHECK(groupItems > 2 && items({QStringLiteral("device"), QStringLiteral("device/Config.Gain")}) == groupItems);
	CHECK(items({QStringLiteral("device/Setpoint"), QStringLiteral("device/Config.Gain")}) == 2);
	CHECK(items({QStringLiteral("command control/Ping")}) == 1);
	connection.disconnect();

	// A Command that takes input, on the demo whose control/Calibrate takes
	// reference (f32): added at its initial values, or at those typed after
	// its path in the item's own form (WL-10b).
	inspector_qml::TcpDemoServer plain;
	CHECK(plain.listen());
	host::ConnectionSession second;
	ux::QtConnectionBinding secondPresentation{&second};
	auto* calibrate = secondPresentation.createProvider();
	connect(second, plain);
	const auto line = [calibrate](const char* text) { return calibrate->checkBatchPath(QString::fromUtf8(text)); };
	auto typed = line("control/Calibrate");
	CHECK(typed.value("status") == "unsupported" && typed.value("operation") == "command" &&
	      typed.value("path") == "control/Calibrate");
	for (const auto* text : {"control/Calibrate reference=1.5", "Calibrate reference=0x3fc00000"}) {
		typed = line(text);
		CHECK(typed.value("status") == "unsupported" && typed.value("operation") == "command" &&
		      typed.value("path") == "control/Calibrate");
	}
	// Listed as a Command, its signature in the type column.
	ux::PathCompletion calibrateRows;
	calibrateRows.setSource(calibrate);
	calibrateRows.setTarget(ux::PathCompletion::Target::Batch);
	calibrateRows.setText(QStringLiteral("Calib"));
	bool signature = false;
	for (int at = 0; at < calibrateRows.rowCount(); ++at)
		signature = signature || (calibrateRows.get(at).value("path") == "control/Calibrate" &&
		                          calibrateRows.get(at).value("kind") == "command" &&
		                          calibrateRows.get(at).value("typeText").toString().startsWith("("));
	CHECK(signature);
	calibrateRows.setSource(nullptr);
	second.disconnect();
}

// The Watchlist outlives its device (WL-4c): a disconnect keeps every row by
// its path with its last value, stale; the next device that has a path reads
// it again in place, and a path it lacks stays a row that says so.
void watchKeptAcrossReconnect()
{
	inspector_qml::TcpDemoServer peer;
	peer.setWritableDemo(true);
	CHECK(peer.listen());
	host::ConnectionSession connection;
	ux::QtConnectionBinding presentation{&connection};
	auto* provider = presentation.createProvider();
	ux::UndoHistory history;
	provider->setHistory(&history);
	connect(connection, peer);
	const auto added = provider->addWatchPaths({QStringLiteral("device/Config.Gain"), QStringLiteral("device/Nope"),
	                                            QStringLiteral("device/Config.Counter")});
	CHECK(added.value("added").toInt() == 2 && added.value("missing").toList().size() == 1 && provider->watchCount() == 3);
	auto* list = provider->watchlist();
	const auto role = [list](int row, int which) { return list->index(row, 0).data(which).toString(); };
	const auto bound = [list](int row) {
		return list->index(row, 0).data(ux::WatchlistModel::WatchKeyRole).toULongLong() < (quint64{1} << 52);
	};
	provider->refreshWatch();
	CHECK(await([&] { return !provider->watchActive() && role(0, ux::WatchlistModel::TextRole) == "1"; }));
	const auto read = role(2, ux::WatchlistModel::TextRole);
	CHECK(read == "18446744073709551615" && role(1, ux::WatchlistModel::StatusRole) == "Missing" && !bound(1));
	const auto saved = provider->watchBindings();
	CHECK(saved.size() == 3 && saved[1].toMap() == QVariantMap({{"group", "device"}, {"name", "Nope"}}));
	// The device goes: the rows stay, with their last values, stale.
	connection.disconnect();
	CHECK(await([&] { return !bound(0) && !bound(2); }));
	CHECK(provider->watchCount() == 3 && role(0, ux::WatchlistModel::NameRole) == "device/Config.Gain");
	CHECK(role(0, ux::WatchlistModel::StatusRole) == "Stale" && role(0, ux::WatchlistModel::TextRole) == "1");
	CHECK(role(2, ux::WatchlistModel::StatusRole) == "Stale" && role(2, ux::WatchlistModel::TextRole) == read);
	CHECK(!list->index(0, 0).data(ux::WatchlistModel::WritableRole).toBool());
	CHECK(provider->watchBindings() == saved);
	// It comes back: found again in place, and read.
	connect(connection, peer);
	CHECK(await([&] { return bound(0) && bound(2); }));
	CHECK(!bound(1) && role(1, ux::WatchlistModel::StatusRole) == "Missing" && provider->watchCount() == 3);
	provider->refreshWatch();
	CHECK(await([&] { return !provider->watchActive() && role(0, ux::WatchlistModel::StatusRole) == "Ok"; }));
	CHECK(role(0, ux::WatchlistModel::TextRole) == "1" && role(2, ux::WatchlistModel::StatusRole) == "Ok");
	// A saved Watchlist comes back in its own order, the absent path in its
	// place: a restore, never a step.
	const auto steps = history.count();
	const auto restored = provider->restoreWatchBindings(QVariantList{saved[2], saved[1], saved[0]});
	CHECK(restored.value("status") == "ok" && restored.value("added").toInt() == 2 &&
	      restored.value("missing").toList() == QVariantList{1});
	CHECK(role(0, ux::WatchlistModel::NameRole) == "device/Config.Counter" && role(1, ux::WatchlistModel::NameRole) == "device/Nope" &&
	      role(2, ux::WatchlistModel::NameRole) == "device/Config.Gain" && history.count() == steps);
	// A saved path the device has but that names nothing to watch says why.
	const auto command = provider->restoreWatchBindings({QVariantMap{{"group", "control"}, {"name", "Execute"}}});
	CHECK(command.value("status") == "ok" && provider->watchCount() == 1 && !provider->watchReadable());
	CHECK(role(0, ux::WatchlistModel::StatusRole) == "Unwatchable" &&
	      role(0, ux::WatchlistModel::WriteRefusalRole).contains("Command"));
	provider->refreshWatch();
	CHECK(!provider->watchActive() && provider->watchStatus() == "Nothing to read: none of these paths is on this device.");
	// A refused restore leaves the list as it was; a binding without a group
	// is reported and kept nowhere, since it could not be saved back.
	QVariantList tooMany;
	for (int i = 0; i <= provider->watchLimit(); ++i)
		tooMany.append(QVariantMap{{"group", "device"}, {"name", QStringLiteral("F%1").arg(i)}});
	CHECK(provider->restoreWatchBindings(tooMany).value("status") == "refused" && provider->watchCount() == 1);
	const auto odd = provider->restoreWatchBindings({QVariantMap{{"group", ""}, {"name", "Lonely"}}, saved[0]});
	CHECK(odd.value("status") == "ok" && odd.value("missing").toList() == QVariantList{0} && provider->watchCount() == 1);
	CHECK(provider->watchBindings() == QVariantList({saved[0]}));
	connection.disconnect();
}

// Polling that only a lost link stopped resumes by itself when the same device is back
// (WL-8, tests/qml_session: the-same-one). These say nothing of which one they are, so
// it may be another with the same descriptor: a person begins it, and is told so. Not after a
// Stop, and not on another device, which forgets it.
void watchResumesOnSameDevice()
{
	inspector_qml::TcpDemoServer peer, other;
	peer.setWritableDemo(true);
	CHECK(peer.listen() && other.listen());
	host::ConnectionSession connection;
	ux::QtConnectionBinding presentation{&connection};
	auto* provider = presentation.createProvider();
	ux::UndoHistory history;
	provider->setHistory(&history);
	// Typed with no device: kept as a row by its path, one step, and read on
	// the device once it is there (WL-8). A path not well formed is refused.
	const auto gain = QStringLiteral("device/Config.Gain");
	CHECK(provider->checkWatchPath(gain).value("status") == "missing");
	CHECK(provider->checkWatchPath(QStringLiteral("device")).value("status") == "error");
	const auto kept = provider->addWatchPaths({gain, QStringLiteral("device")});
	CHECK(kept.value("status") == "ok" && kept.value("offline").toBool() && kept.value("missing").toList().size() == 1 &&
	      kept.value("refused").toList().size() == 1 && kept.value("added").toInt() == 0 && provider->watchCount() == 1);
	CHECK(provider->checkWatchPath(gain).value("status") == "watched" && provider->checkWatchPath(gain).value("row") == 0);
	CHECK(provider->addWatchPaths({gain}).value("already").toInt() == 1 && provider->watchCount() == 1);
	CHECK(history.count() == 1 && history.undoText() == QStringLiteral("Add device/Config.Gain to the Watchlist"));
	auto* list = provider->watchlist();
	const auto bound = [list] {
		return list->rowCount() == 1 &&
		       list->index(0, 0).data(ux::WatchlistModel::WatchKeyRole).toULongLong() < (quint64{1} << 52);
	};
	CHECK(!bound() && list->index(0, 0).data(ux::WatchlistModel::StatusRole).toString().isEmpty());
	connect(connection, peer);
	CHECK(await(bound));
	const auto away = [&] {
		connection.disconnect();
		CHECK(await([&] { return !provider->connected() && !provider->watchActive(); }));
	};
	provider->startWatch();
	CHECK(provider->watchActive());
	away();
	CHECK(!provider->watchStatus().contains(QStringLiteral("polling resumes")));
	connect(connection, peer);
	CHECK(await([&] { return provider->watchStatus().contains(QStringLiteral("does not say which one it is: Start polls it")); }));
	QTest::qWait(50);
	CHECK(!provider->watchActive());
	provider->startWatch();
	CHECK(provider->watchActive());
	// Stopped by hand, it stays stopped.
	provider->stopWatch();
	CHECK(await([&] { return !provider->watchActive(); }));
	away();
	CHECK(!provider->watchStatus().contains(QStringLiteral("polling resumes")));
	connect(connection, peer);
	CHECK(await([&] { return provider->connected(); }));
	QTest::qWait(50);
	CHECK(!provider->watchActive());
	// Another device forgets it: back on the first one, it stays stopped.
	provider->startWatch();
	CHECK(provider->watchActive());
	away();
	connect(connection, other);
	CHECK(await([&] { return provider->connected(); }));
	QTest::qWait(50);
	CHECK(!provider->watchActive());
	away();
	CHECK(!provider->watchStatus().contains(QStringLiteral("polling resumes")));
	connect(connection, peer);
	CHECK(await([&] { return provider->connected(); }));
	QTest::qWait(50);
	CHECK(!provider->watchActive());
	connection.disconnect();
}

// A value inside a struct is written from its row by writing its whole Field:
// the Field is read, the value changed in it, the whole Field written and read
// back. The other values keep what was read. The row says what Write all covers.
void memberRowWrite()
{
	inspector_qml::TcpDemoServer peer;
	peer.setWritableDemo(true);
	CHECK(peer.listen());
	host::ConnectionSession connection;
	ux::QtConnectionBinding presentation{&connection};
	presentation.setMutationsAllowed(true);
	auto* provider = presentation.createProvider();
	connect(connection, peer);
	provider->setAllowMutations(true);
	auto* model = provider->endpoints();
	const auto child = [model](const QModelIndex& parent, const QString& name) {
		while (model->canFetchMore(parent))
			model->fetchMore(parent);
		for (int row = 0; row < model->rowCount(parent); ++row) {
			const auto index = model->index(row, 0, parent);
			if (index.data(ux::EndpointModel::NameRole).toString() == name)
				return index;
		}
		return QModelIndex{};
	};
	const auto config = endpoint(model, QStringLiteral("Config"), {}, 1);
	const auto gain = child(config, QStringLiteral("Gain"));
	const auto counter = child(config, QStringLiteral("Counter"));
	const auto cell = child(child(child(config, QStringLiteral("Matrix")), QStringLiteral("[1]")), QStringLiteral("[0]"));
	CHECK(provider->setWatchMany({QVariant::fromValue(gain), QVariant::fromValue(counter), QVariant::fromValue(cell)}, true)
	          .value("changed").toInt() == 3);
	auto* list = provider->watchlist();
	const auto scope = list->index(0, 0).data(ux::WatchlistModel::WriteScopeRole).toMap();
	CHECK(scope.value("field") == "Config" && scope.value("others").toInt() == 20 && scope.value("kind") == "values");
	CHECK(list->index(0, 0).data(ux::WatchlistModel::WritableRole).toBool() &&
	      list->index(0, 0).data(ux::WatchlistModel::WriteRefusalRole).toString().isEmpty());
	const auto text = [list](int row) { return list->index(row, 0).data(ux::WatchlistModel::TextRole).toString(); };
	provider->refreshWatch();
	CHECK(await([&] { return !provider->watchActive() && text(0) == "1"; }));
	CHECK(text(1) == "18446744073709551615" && text(2) == "3");
	QSignalSpy finished(provider, &ux::DynamicConfiguratorProvider::watchWriteFinished);
	const auto writes = peer.nativeWrites();
	CHECK(provider->writeWatch(0, QStringLiteral("2.0")));
	CHECK(await([&] { return finished.count() == 1; }));
	CHECK(finished.last().at(0).toBool() && peer.nativeWrites() == writes + 1);
	// "Wrote 22:31:05 · device/Config.Gain = 2 · read back 2" (WL-9 C5): the
	// time, then the values in the row's form.
	CHECK(QRegularExpression(QStringLiteral("^Wrote \\d\\d:\\d\\d:\\d\\d · device/Config\\.Gain = 2 · read back 2$"))
	          .match(provider->watchWriteOutcome()).hasMatch() &&
	      provider->watchWriteKind() == QStringLiteral("confirmed") && provider->watchWriteAt() > 0);
	CHECK(await([&] { return !provider->watchActive() && text(0) == "2"; }));
	CHECK(text(1) == "18446744073709551615" && text(2) == "3");
	// The element of a nested array, the same way.
	CHECK(provider->writeWatch(2, QStringLiteral("-7")));
	CHECK(await([&] { return finished.count() == 2; }));
	CHECK(provider->watchWriteOutcome().startsWith(QStringLiteral("Wrote ")) &&
	      provider->watchWriteOutcome().endsWith(QStringLiteral(" · device/Config.Matrix[1][0] = -7 · read back -7")));
	CHECK(await([&] { return !provider->watchActive() && text(2) == "-7"; }));
	CHECK(text(0) == "2" && text(1) == "18446744073709551615");
	// An invalid text is refused locally and nothing is written.
	const auto before = peer.nativeWrites();
	CHECK(provider->writeWatch(0, QStringLiteral("gain")));
	CHECK(await([&] { return finished.count() == 3; }));
	// Said in words: what the text is not, for the row's type (WL-3b).
	CHECK(!finished.last().at(0).toBool() && peer.nativeWrites() == before &&
	      provider->watchWriteOutcome() == QStringLiteral("device/Config.Gain not written: “gain” is not a number for f32.") &&
	      provider->watchWriteKind() == QStringLiteral("refused"));
	// What the device holds already: nothing is sent, and it is no refusal.
	CHECK(provider->writeWatch(0, QStringLiteral("2.0")));
	CHECK(await([&] { return finished.count() == 4; }));
	CHECK(finished.last().at(0).toBool() && peer.nativeWrites() == before && provider->watchWriteEndedNs() > 0);
	CHECK(QRegularExpression(QStringLiteral("^Nothing to write \\d\\d:\\d\\d:\\d\\d · device/Config\\.Gain is 2 already$"))
	          .match(provider->watchWriteOutcome()).hasMatch() &&
	      provider->watchWriteKind() == QStringLiteral("confirmed"));
	CHECK(await([&] { return !provider->watchActive() && text(0) == "2"; }));
	connection.disconnect();
}

// Fix 8: the Watchlist takes changes while it polls a real session. Boxes,
// a struct's member, Undo, remove and Clear change the rows between two reads;
// polling never stops and nothing reports a failure.
void watchChangesWhilePolling()
{
	inspector_qml::TcpDemoServer peer;
	peer.setWritableDemo(true);
	CHECK(peer.listen());
	host::ConnectionSession connection;
	ux::QtConnectionBinding presentation{&connection};
	auto* provider = presentation.createProvider();
	ux::UndoHistory history;
	provider->setHistory(&history);
	connect(connection, peer);
	CHECK(provider->watchChangesWhilePolling());
	auto* model = provider->endpoints();
	const auto child = [](const QModelIndex& parent, const QString& name) {
		auto* rows = const_cast<QAbstractItemModel*>(parent.model());
		while (rows->canFetchMore(parent))
			rows->fetchMore(parent);
		for (int row = 0; row < rows->rowCount(parent); ++row) {
			const auto index = rows->index(row, 0, parent);
			if (index.data(ux::EndpointModel::NameRole).toString() == name)
				return index;
		}
		return QModelIndex{};
	};
	const auto one = [](const QModelIndex& index) { return QVariantList{QVariant::fromValue(index)}; };
	const auto first = endpoint(model, QStringLiteral("Value_0"));
	const auto second = endpoint(model, QStringLiteral("Value_1"));
	const auto gain = child(endpoint(model, QStringLiteral("Config"), {}, 1), QStringLiteral("Gain"));
	CHECK(first.isValid() && second.isValid() && gain.isValid());
	auto* list = provider->watchlist();
	const auto text = [list](int row) { return list->index(row, 0).data(ux::WatchlistModel::TextRole).toString(); };
	CHECK(provider->setWatchMany(one(first), true).value("changed").toInt() == 1);
	provider->setWatchIndividual(true);
	provider->setWatchIntervalMs(20);
	provider->startWatch();
	CHECK(await([&] { return provider->watchActive() && !text(0).isEmpty(); }));
	// Ticked while polling: a whole Field and a struct's member join the reads.
	auto result = provider->setWatchMany({QVariant::fromValue(second), QVariant::fromValue(gain)}, true);
	CHECK(result.value("status") == "ok" && result.value("changed").toInt() == 2 && provider->watchActive());
	CHECK(await([&] { return provider->watchCount() == 3 && !text(1).isEmpty() && text(2) == "1"; }));
	CHECK(provider->watchState(gain) == Qt::Checked && history.canUndo());
	// Undo and Redo while it polls (UR-1): the rows go and come back between
	// two reads, and are read again.
	CHECK(history.undo() && provider->watchCount() == 1 && provider->watchActive());
	CHECK(history.redo() && provider->watchCount() == 3 && provider->watchActive());
	CHECK(await([&] { return !text(1).isEmpty() && text(2) == "1"; }));
	CHECK(history.undo() && provider->watchCount() == 1);
	provider->removeWatch(0);
	CHECK(provider->watchCount() == 0 && provider->watchActive());
	CHECK(history.undo() && provider->watchCount() == 1 && provider->watchActive());
	CHECK(await([&] { return !text(0).isEmpty(); }));
	provider->removeWatch(0);
	CHECK(provider->setWatchMany(one(second), true).value("changed").toInt() == 1);
	CHECK(await([&] { return !text(0).isEmpty(); }));
	provider->clearWatch();
	CHECK(provider->watchCount() == 0 && provider->watchActive() && history.undoText() == QStringLiteral("Clear the Watchlist"));
	CHECK(history.undo() && provider->watchCount() == 1 && provider->watchActive());
	CHECK(history.redo() && provider->watchCount() == 0);
	CHECK(await([&] { return provider->watchStatus() == "Nothing to read. Add a value, or Stop."; }));
	CHECK(!provider->watchStatus().startsWith("Watch read failed"));
	provider->stopWatch();
	CHECK(await([&] { return !provider->watchActive() && !provider->watchPending(); }));
	connection.disconnect();
}

// The Watchlist and the rest of the panel work together. Selecting a Command or
// Service (its request editor is open, so the provider reports editing) leaves
// Read once and polling going. While it polls, the tree selects, Details
// refreshes, a Field draft stays open with polling going on, Apply writes and a
// Command executes, all through the one ordered FIFO. A start refused because an
// operation is in flight says so instead of leaving the last status in place.
void requestSelectionKeepsWatchlist()
{
	inspector_qml::TcpDemoServer peer;
	peer.setWritableDemo(true);
	CHECK(peer.listen());
	host::ConnectionSession connection;
	ux::QtConnectionBinding presentation{&connection};
	presentation.setMutationsAllowed(true);
	auto* provider = presentation.createProvider();
	connect(connection, peer);
	provider->setWatchIndividual(true);
	const auto value = endpoint(provider->endpoints(), QStringLiteral("Value_0"));
	CHECK(value.isValid() && provider->addWatchMany({QVariant::fromValue(value)}).value("added").toInt() == 1);
	const auto readOnce = [&] {
		const auto before = peer.requests();
		provider->refreshWatch();
		const bool started = provider->watchPending();
		CHECK(await([&] {
			return !provider->watchPending() && !provider->watchActive();
		}));
		return started && peer.requests() > before;
	};
	CHECK(readOnce());
	for (const auto* name : {"Execute", "Transform"}) {
		const auto request = endpoint(provider->endpoints(), QString::fromLatin1(name));
		CHECK(request.isValid() && provider->selectEndpoint(request));
		CHECK(provider->editing()); // the request editor is open
		CHECK(readOnce());
		CHECK(!provider->watchStatus().startsWith(QStringLiteral("Not started")));
	}
	// Polling started while the Service is selected keeps reading on its timer.
	provider->setWatchIntervalMs(20);
	provider->startWatch();
	CHECK(provider->watchActive());
	auto polling = peer.requests();
	CHECK(await([&] {
		return peer.requests() >= polling + 3;
	}));
	// The view's busy leaves the Watchlist's reads out: Cancel and Batch editing
	// stay enabled while it polls.
	CHECK(await([&] {
		return provider->watchPending();
	}));
	CHECK(!provider->busy());
	// While it polls, the tree still selects: a Command, then a Field whose
	// Details refresh reads it once beside the Watchlist's own reads.
	CHECK(provider->selectEndpoint(endpoint(provider->endpoints(), QStringLiteral("Execute"))));
	CHECK(provider->commandSelected() && provider->watchActive());
	const auto field = endpoint(provider->endpoints(), QStringLiteral("Value_1"));
	CHECK(await([&] {
		return provider->selectEndpoint(field);
	}));
	CHECK(await([&] {
		return provider->refresh();
	}));
	CHECK(await([&] {
		return !provider->busy() && provider->values()->rowCount() == 1;
	}));
	CHECK(provider->watchActive());
	polling = peer.requests();
	CHECK(await([&] {
		return peer.requests() >= polling + 3;
	}));
	// Writing while it polls: the draft leaves polling going and keeps its text,
	// Apply writes and reads back, then a Command executes.
	const auto config = endpoint(provider->endpoints(), QStringLiteral("Config"));
	CHECK(await([&] {
		return provider->selectEndpoint(config);
	}));
	CHECK(await([&] {
		return provider->refresh();
	}));
	CHECK(await([&] {
		return !provider->busy() && provider->values()->rowCount() == 1;
	}));
	provider->setAllowMutations(true);
	CHECK(await([&] {
		return provider->beginEdit();
	}));
	CHECK(provider->editing() && provider->watchActive());
	const auto gain = member(provider->values(), QStringLiteral("Gain"));
	CHECK(provider->setScalarText(gain, QStringLiteral("4.25")));
	const auto draft = provider->values()->data(gain, ux::ValueModel::EditorTextRole);
	polling = peer.requests();
	CHECK(await([&] {
		return peer.requests() >= polling + 3;
	}));
	CHECK(provider->editing() && provider->values()->data(gain, ux::ValueModel::EditorTextRole) == draft);
	QSignalSpy applied(provider, &ux::DynamicConfiguratorProvider::applyFinished);
	const auto writes = peer.nativeWrites();
	CHECK(await([&] {
		return provider->apply();
	}));
	CHECK(await([&] {
		return applied.count() == 1;
	}));
	CHECK(applied.last().at(0).toBool() && peer.nativeWrites() == writes + 1);
	CHECK(provider->values()->data(member(provider->values(), QStringLiteral("Gain")),
	                               ux::ValueModel::ValueRole).toString() == QStringLiteral("4.25"));
	CHECK(provider->watchActive());
	const auto commands = peer.nativeCommands();
	const auto execute = endpoint(provider->endpoints(), QStringLiteral("Execute"));
	CHECK(await([&] {
		return provider->selectEndpoint(execute);
	}));
	CHECK(await([&] {
		return provider->executeCommand();
	}));
	CHECK(await([&] {
		return !provider->busy() && peer.nativeCommands() == commands + 1;
	}));
	polling = peer.requests();
	CHECK(await([&] {
		return peer.requests() >= polling + 3;
	}));
	provider->stopWatch();
	CHECK(await([&] {
		return !provider->watchPending() && !provider->watchActive();
	}));
	// An operation in flight holds a new start, and the status says so.
	const auto value1 = endpoint(provider->endpoints(), QStringLiteral("Value_1"));
	CHECK(await([&] {
		return provider->selectEndpoint(value1);
	}));
	CHECK(provider->refresh() && provider->busy());
	provider->refreshWatch();
	CHECK(!provider->watchPending());
	CHECK(provider->watchStatus() == QStringLiteral("Not started: another operation is in progress"));
	CHECK(await([&] {
		return !provider->busy();
	}));
	CHECK(readOnce());
	// Polling once a minute: a Command makes the Watchlist read again as soon
	// as it completes, not when the minute is up.
	provider->setWatchIntervalMs(60000);
	provider->startWatch();
	CHECK(await([&] {
		return provider->watchActive() && !provider->watchPending() &&
		       provider->watchStatus().contains(QStringLiteral("complete"));
	}));
	const auto quiet = peer.requests();
	QTest::qWait(200);
	CHECK(peer.requests() == quiet); // nothing until the timer
	const auto executed = peer.nativeCommands();
	CHECK(await([&] {
		return provider->selectEndpoint(execute);
	}));
	CHECK(await([&] {
		return provider->executeCommand();
	}));
	CHECK(await([&] {
		return peer.nativeCommands() == executed + 1 && peer.requests() >= quiet + 2;
	}));
	provider->stopWatch();
	CHECK(await([&] {
		return !provider->watchPending() && !provider->watchActive();
	}));
	connection.disconnect();
}

// A write from another panel on the same session does not stop this panel's
// polling: it goes on and reads the list again.
void siblingWriteKeepsPolling()
{
	inspector_qml::TcpDemoServer peer;
	peer.setWritableDemo(true);
	CHECK(peer.listen());
	host::ConnectionSession connection;
	ux::QtConnectionBinding presentation{&connection};
	presentation.setMutationsAllowed(true);
	auto* watcher = presentation.createProvider();
	auto* writer = presentation.createProvider();
	connect(connection, peer);
	watcher->setWatchIndividual(true);
	const auto value = endpoint(watcher->endpoints(), QStringLiteral("Value_0"));
	CHECK(watcher->addWatchMany({QVariant::fromValue(value)}).value("added").toInt() == 1);
	// A minute between cycles: only the wake can explain a read soon after.
	watcher->setWatchIntervalMs(60000);
	watcher->startWatch();
	CHECK(await([&] {
		return !watcher->watchPending() &&
		       watcher->watchStatus().contains(QStringLiteral("complete"));
	}));
	readConfig(*writer);
	writer->setAllowMutations(true);
	CHECK(writer->beginEdit());
	CHECK(writer->setScalarText(member(writer->values(), QStringLiteral("Gain")), QStringLiteral("2.5")));
	QSignalSpy applied(writer, &ux::DynamicConfiguratorProvider::applyFinished);
	const auto writes = peer.nativeWrites();
	const auto reads = peer.fieldReads();
	CHECK(await([&] {
		return writer->apply();
	}));
	CHECK(await([&] {
		return applied.count() == 1;
	}));
	CHECK(peer.nativeWrites() == writes + 1);
	CHECK(watcher->watchActive());
	CHECK(!watcher->watchStatus().startsWith(QStringLiteral("Stopped")));
	// The writer's confirming read plus the watcher reading its list again.
	CHECK(await([&] {
		return peer.fieldReads() >= reads + 2;
	}));
	watcher->stopWatch();
	CHECK(await([&] {
		return !watcher->watchPending() && !watcher->watchActive();
	}));
	connection.disconnect();
}

// A writable watched Field is written from its own row, as Details would:
// read, exact draft, write, confirming read. The Details selection stays; a
// read-only row, a missing permission, an invalid text and a device refusal
// are each refused in words; a write while polling keeps polling going.
// Never a step (UR-1): Apply, Execute, Call and a Watchlist row's write leave
// the history's steps as they were, and keep their words for the first
// Ctrl+Z - the old value to write again when the row had one - until the next
// step, or one taken.
void deviceActionsNotUndone()
{
	inspector_qml::TcpDemoServer peer;
	peer.setWritableDemo(true);
	CHECK(peer.listen());
	host::ConnectionSession connection;
	ux::QtConnectionBinding presentation{&connection};
	presentation.setMutationsAllowed(true);
	auto* provider = presentation.createProvider();
	connect(connection, peer);
	provider->setAllowMutations(true);
	ux::UndoHistory history;
	provider->setHistory(&history);
	const auto settled = [&] {
		CHECK(await([&] {
			return !connection.busy() && !provider->busy() && !provider->watchPending() && !provider->watchActive() &&
			       !provider->watchWriting();
		}));
	};
	// A step to keep: a value on the Watchlist, read once.
	provider->setWatchIndividual(true);
	const auto setpoint = endpoint(provider->endpoints(), QStringLiteral("Setpoint"));
	CHECK(provider->addWatchMany({QVariant::fromValue(setpoint)}).value("added").toInt() == 1);
	provider->refreshWatch();
	settled();
	const auto steps = history.count();
	const auto kept = history.undoText();
	CHECK(steps == 1 && kept.startsWith(QStringLiteral("Add ")) && history.irreversibleNote().isEmpty());
	const auto unchanged = [&] { return history.count() == steps && history.undoText() == kept && history.canUndo(); };
	// Apply.
	CHECK(provider->selectEndpoint(endpoint(provider->endpoints(), QStringLiteral("Config"))));
	CHECK(provider->refresh());
	settled();
	CHECK(provider->beginEdit());
	CHECK(provider->setScalarText(member(provider->values(), QStringLiteral("Gain")), QStringLiteral("2.5")));
	QSignalSpy applied(provider, &ux::DynamicConfiguratorProvider::applyFinished);
	CHECK(provider->apply());
	CHECK(unchanged() && history.irreversibleNote() ==
	                         QStringLiteral("The write to %1 is not undone; apply the old value to go back.")
	                             .arg(provider->selection()));
	CHECK(await([&] { return applied.count() == 1 && !provider->busy(); }));
	history.acknowledgeIrreversible();
	// Execute.
	CHECK(provider->selectEndpoint(endpoint(provider->endpoints(), QStringLiteral("Execute"))));
	const auto commands = peer.executedCommands();
	CHECK(provider->executeCommand());
	CHECK(unchanged() && history.irreversibleNote() ==
	                         QStringLiteral("The Command %1 was sent; Undo does not take it back.").arg(provider->selection()));
	CHECK(await([&] { return !provider->busy() && peer.executedCommands() == commands + 1; }));
	// Call.
	CHECK(provider->selectEndpoint(endpoint(provider->endpoints(), QStringLiteral("Ping"), {}, 3)));
	QSignalSpy serviced(provider, &ux::DynamicConfiguratorProvider::serviceFinished);
	CHECK(provider->callService());
	CHECK(unchanged() && history.irreversibleNote() ==
	                         QStringLiteral("The request to %1 was sent; Undo does not take it back.").arg(provider->selection()));
	CHECK(await([&] { return serviced.count() == 1 && !provider->busy(); }));
	// A row's write: the value as read, to write again.
	settled();
	auto* rows = provider->watchlist();
	const auto name = rows->data(rows->index(0, 0), ux::WatchlistModel::NameRole).toString();
	const auto before = rows->data(rows->index(0, 0), ux::WatchlistModel::EditorTextRole).toString();
	CHECK(!before.isEmpty() && provider->canWriteWatch());
	QSignalSpy wrote(provider, &ux::DynamicConfiguratorProvider::watchWriteFinished);
	CHECK(provider->writeWatch(0, QStringLiteral("321")));
	CHECK(unchanged() && history.irreversibleNote() ==
	                         QStringLiteral("The write to %1 is not undone; write %2 to go back.").arg(name, before));
	CHECK(await([&] { return wrote.count() == 1; }));
	// A step taken ends the words; so does the next one recorded.
	CHECK(history.undo() && history.irreversibleNote().isEmpty() && provider->watchCount() == 0);
	CHECK(provider->writeWatch(0, QStringLiteral("1")) == false);
	CHECK(history.redo() && provider->watchCount() == 1);
	settled();
	CHECK(provider->canWriteWatch() && provider->writeWatch(0, QStringLiteral("322")) && !history.irreversibleNote().isEmpty());
	CHECK(await([&] { return wrote.count() == 2; }));
	settled();
	const auto value0 = endpoint(provider->endpoints(), QStringLiteral("Value_0"));
	CHECK(provider->addWatchMany({QVariant::fromValue(value0)}).value("added").toInt() == 1);
	CHECK(history.irreversibleNote().isEmpty() && history.count() == steps + 1);
	connection.disconnect();
}

// Details' Apply the device refuses (WL-9 C4): the draft stays a live draft,
// the Field is read once, each edited value says "Not applied · device holds
// …" and no cell is blamed; the status line says the refusal once; Apply stays
// on; Cancel shows the values read and no note.
void detailsRefusedApply()
{
	inspector_qml::TcpDemoServer peer;
	peer.setWritableDemo(true);
	CHECK(peer.listen());
	host::ConnectionSession connection;
	ux::QtConnectionBinding presentation{&connection};
	presentation.setMutationsAllowed(true);
	auto* provider = presentation.createProvider();
	connect(connection, peer);
	provider->setAllowMutations(true);
	const auto setpoint = endpoint(provider->endpoints(), QStringLiteral("Setpoint"));
	CHECK(setpoint.isValid() && provider->selectEndpoint(setpoint));
	QSignalSpy read(provider, &ux::DynamicConfiguratorProvider::readFinished);
	QSignalSpy applied(provider, &ux::DynamicConfiguratorProvider::applyFinished);
	CHECK(provider->refresh());
	CHECK(await([&] { return read.count() == 1; }));
	auto* values = provider->values();
	const auto value = [&](int role) { return values->data(values->index(0, 0), role).toString(); };
	const auto held = value(ux::ValueModel::ValueRole);
	CHECK(!held.isEmpty() && held != QStringLiteral("–"));
	CHECK(provider->setScalarText(values->index(0, 0), QStringLiteral("200000")));
	CHECK(provider->editing() && provider->canApply());
	CHECK(provider->apply());
	CHECK(await([&] { return applied.count() == 1; }));
	CHECK(!applied.last().at(0).toBool());
	// The one read after it, then the draft back over what it read.
	CHECK(await([&] { return read.count() == 2 && !provider->busy(); }));
	CHECK(read.count() == 2 && provider->editing() && provider->canApply());
	const auto status = provider->detailsStatus();
	CHECK(status.value(QStringLiteral("failed")).toBool() &&
	      status.value(QStringLiteral("text")).toString().startsWith(QStringLiteral("Apply refused ")));
	CHECK(value(ux::ValueModel::EditorTextRole) == QStringLiteral("200000") &&
	      values->data(values->index(0, 0), ux::ValueModel::UnsentRole).toBool());
	CHECK(value(ux::ValueModel::NoteRole) == QStringLiteral("Not applied · device holds %1").arg(held));
	// An edit clears its note; Cancel puts back the values read, no note.
	CHECK(provider->setScalarText(values->index(0, 0), QStringLiteral("150000")));
	CHECK(value(ux::ValueModel::NoteRole).isEmpty());
	provider->cancelEdit();
	CHECK(!provider->editing() && value(ux::ValueModel::ValueRole) == held && value(ux::ValueModel::NoteRole).isEmpty());
	// Refused, and the read after it did not come: "holds" is what a read
	// says, so the note names the last one (DE-5).
	CHECK(provider->setScalarText(values->index(0, 0), QStringLiteral("200000")));
	peer.setNextFieldReadUnavailable();
	CHECK(provider->apply());
	CHECK(await([&] { return applied.count() == 2 && read.count() == 3 && !provider->busy(); }));
	CHECK(!read.last().at(0).toBool() && value(ux::ValueModel::ValueRole) == QStringLiteral("200000") && provider->editing());
	CHECK(value(ux::ValueModel::NoteRole) == QStringLiteral("Not applied · last read %1").arg(held));
	connection.disconnect();
}

void watchRowWrite()
{
	inspector_qml::TcpDemoServer peer;
	peer.setWritableDemo(true);
	CHECK(peer.listen());
	host::ConnectionSession connection;
	ux::QtConnectionBinding presentation{&connection};
	presentation.setMutationsAllowed(true);
	auto* provider = presentation.createProvider();
	connect(connection, peer);
	provider->setWatchIndividual(true);
	const auto setpoint = endpoint(provider->endpoints(), QStringLiteral("Setpoint"));
	const auto value0 = endpoint(provider->endpoints(), QStringLiteral("Value_0"));
	CHECK(setpoint.isValid() && value0.isValid());
	CHECK(provider->addWatchMany({QVariant::fromValue(setpoint), QVariant::fromValue(value0)})
	          .value("added")
	          .toInt() == 2);
	auto* rows = provider->watchlist();
	const auto writable = [&](int row) {
		return rows->data(rows->index(row, 0), ux::WatchlistModel::WritableRole).toBool();
	};
	const auto text = [&](int row) {
		return rows->data(rows->index(row, 0), ux::WatchlistModel::TextRole).toString();
	};
	CHECK(writable(0) && !writable(1));
	// Details shows another Field; a row write must leave that selection alone.
	const auto value1 = endpoint(provider->endpoints(), QStringLiteral("Value_1"));
	CHECK(provider->selectEndpoint(value1));
	const auto selected = provider->selectedEndpointIndex();
	CHECK(!provider->canWriteWatch() && !provider->writeWatch(0, QStringLiteral("5")));
	provider->setAllowMutations(true);
	CHECK(provider->canWriteWatch());
	CHECK(!provider->writeWatch(1, QStringLiteral("5"))); // read-only Field
	QSignalSpy finished(provider, &ux::DynamicConfiguratorProvider::watchWriteFinished);
	// The Log's result is an Outcome (AC-1h 2.3): Done once read back, Refused
	// for a value not sent and for one the device refused.
	QList<QVariantMap> told;
	QObject::connect(provider, &ux::DynamicConfiguratorProvider::operationOutcome, provider,
	                 [&](const QVariantMap& outcome) { told.push_back(outcome); });
	const auto toldOutcome = [&] {
		return told.isEmpty() ? -1 : told.last().value(QStringLiteral("result")).toInt();
	};
	const auto rowOutcome = [&] { return rows->data(rows->index(0, 0), ux::WatchlistModel::WriteOutcomeRole).toInt(); };
	auto writes = peer.nativeWrites();
	CHECK(provider->writeWatch(0, QStringLiteral("1234")));
	CHECK(provider->watchWriting() && !provider->canWriteWatch());
	CHECK(rows->data(rows->index(0, 0), ux::WatchlistModel::WritingRole).toBool() && rowOutcome() == int(ux::Outcome::None) &&
	      toldOutcome() == int(ux::Outcome::None));
	CHECK(await([&] {
		return finished.count() == 1;
	}));
	CHECK(toldOutcome() == int(ux::Outcome::Done) && rowOutcome() == int(ux::Outcome::Done) &&
	      !rows->data(rows->index(0, 0), ux::WatchlistModel::WritingRole).toBool());
	CHECK(finished.last().at(0).toBool() && peer.nativeWrites() == writes + 1);
	CHECK(provider->watchWriteOutcome().startsWith(QStringLiteral("Wrote ")) &&
	      provider->watchWriteOutcome().endsWith(QStringLiteral(" · device/Setpoint = 1234 · read back 1234")));
	CHECK(await([&] {
		return text(0) == QStringLiteral("1234");
	}));
	CHECK(await([&] {
		return !provider->watchActive(); // the Read once after the write finishes
	}));
	CHECK(provider->selectedEndpointIndex() == selected && provider->selection().endsWith(QStringLiteral("Value_1")));
	// An invalid text is read, refused locally and never written.
	writes = peer.nativeWrites();
	CHECK(provider->writeWatch(0, QStringLiteral("twelve")));
	CHECK(await([&] {
		return finished.count() == 2;
	}));
	CHECK(!finished.last().at(0).toBool() && peer.nativeWrites() == writes);
	CHECK(provider->watchWriteOutcome().contains(QStringLiteral("not written: “twelve” is not a number for ")));
	CHECK(toldOutcome() == int(ux::Outcome::Refused)); // never sent: known not done
	// The device refuses a value above its limit; the row keeps the old one
	// and holds the refused text, read once to say what the device holds
	// (WL-9 C4).
	CHECK(provider->writeWatch(0, QStringLiteral("200000")));
	CHECK(await([&] {
		return finished.count() == 3;
	}));
	CHECK(!finished.last().at(0).toBool());
	CHECK(provider->watchWriteOutcome().startsWith(QStringLiteral("Write refused ")) &&
	      provider->watchWriteOutcome().contains(QStringLiteral(" · device/Setpoint = 200000 · ")) &&
	      provider->watchWriteKind() == QStringLiteral("refused"));
	CHECK(toldOutcome() == int(ux::Outcome::Refused) && rowOutcome() == int(ux::Outcome::None)); // the device said no
	{
		auto* watched = provider->watchlist();
		CHECK(watched->data(watched->index(0, 0), ux::WatchlistModel::HeldTextRole).toString() == QStringLiteral("200000") &&
		      watched->data(watched->index(0, 0), ux::WatchlistModel::HeldKindRole).toString() == QStringLiteral("refused"));
		CHECK(await([&] { return !provider->watchActive(); }));
		CHECK(provider->watchWriteOutcome().endsWith(QStringLiteral(" · it holds 1234")));
		// Esc on the row lets go of it.
		CHECK(provider->dropWatchHeld(0) &&
		      watched->data(watched->index(0, 0), ux::WatchlistModel::HeldTextRole).toString().isEmpty());
	}
	// While polling: the write goes through and polling goes on.
	provider->setWatchIntervalMs(20);
	provider->startWatch();
	CHECK(provider->watchActive());
	CHECK(await([&] {
		return provider->canWriteWatch();
	}));
	CHECK(provider->writeWatch(0, QStringLiteral("77")));
	CHECK(await([&] {
		return finished.count() == 4;
	}));
	CHECK(finished.last().at(0).toBool());
	CHECK(await([&] {
		return text(0) == QStringLiteral("77");
	}));
	CHECK(provider->watchActive());
	const auto polling = peer.requests();
	const bool kept = await([&] {
		return peer.requests() >= polling + 3;
	});
	CHECK(kept);
	provider->stopWatch();
	CHECK(await([&] {
		return !provider->watchPending() && !provider->watchActive();
	}));
	// Without permission nothing is offered.
	provider->setAllowMutations(false);
	CHECK(!provider->canWriteWatch() && !provider->writeWatch(0, QStringLiteral("1")));
	connection.disconnect();
}

// A row write cut off by the connection ending says so, not that changes are
// not allowed.
void rowWriteCutByDisconnect()
{
	inspector_qml::TcpDemoServer peer;
	peer.setWritableDemo(true);
	CHECK(peer.listen());
	host::ConnectionSession connection;
	ux::QtConnectionBinding presentation{&connection};
	presentation.setMutationsAllowed(true);
	auto* provider = presentation.createProvider();
	connect(connection, peer);
	provider->setAllowMutations(true);
	provider->setWatchIndividual(true);
	const auto setpoint = endpoint(provider->endpoints(), QStringLiteral("Setpoint"));
	CHECK(provider->addWatchMany({QVariant::fromValue(setpoint)}).value("added").toInt() == 1);
	CHECK(await([&] { return provider->canWriteWatch(); }));
	QSignalSpy finished(provider, &ux::DynamicConfiguratorProvider::watchWriteFinished);
	const auto writes = peer.nativeWrites();
	CHECK(provider->writeWatch(0, QStringLiteral("41")));
	connection.disconnect();
	CHECK(await([&] { return finished.count() == 1; }));
	CHECK(!finished.last().at(0).toBool() && peer.nativeWrites() == writes);
	CHECK(provider->watchWriteKind() == QStringLiteral("refused") &&
	      provider->watchWriteOutcome().contains(QStringLiteral("the connection ended")) &&
	      !provider->watchWriteOutcome().contains(QStringLiteral("not allowed")));
}

// A Watchlist row write leaves Details' unsent draft and a prepared request's
// typed arguments where they are (the provider's own comment at the writer
// view says so). When the Field written is the draft's, the status line says
// the device value changed since the draft was made.
void rowWriteKeepsDraft()
{
	inspector_qml::TcpDemoServer peer;
	peer.setWritableDemo(true);
	CHECK(peer.listen());
	host::ConnectionSession connection;
	ux::QtConnectionBinding presentation{&connection};
	presentation.setMutationsAllowed(true);
	auto* provider = presentation.createProvider();
	connect(connection, peer);
	provider->setAllowMutations(true);
	provider->setWatchIndividual(true);
	const auto setpoint = endpoint(provider->endpoints(), QStringLiteral("Setpoint"));
	CHECK(provider->addWatchMany({QVariant::fromValue(setpoint)}).value("added").toInt() == 1);
	CHECK(await([&] { return provider->canWriteWatch(); }));
	QSignalSpy finished(provider, &ux::DynamicConfiguratorProvider::watchWriteFinished);
	// A draft of another Field stays, and says nothing.
	readConfig(*provider);
	CHECK(provider->beginEdit());
	const auto gain = member(provider->values(), QStringLiteral("Gain"));
	CHECK(provider->setScalarText(gain, QStringLiteral("4.25")));
	CHECK(provider->writeWatch(0, QStringLiteral("55")));
	CHECK(await([&] { return finished.count() == 1; }));
	CHECK(finished.last().at(0).toBool());
	CHECK(await([&] { return !provider->watchActive() && !provider->watchWriting(); }));
	CHECK(provider->editing() && provider->canApply() &&
	      provider->values()->data(member(provider->values(), QStringLiteral("Gain")), ux::ValueModel::EditorTextRole).toString() ==
	          QStringLiteral("4.25"));
	// Typed arguments of a prepared Service stay, and it can still be called.
	const auto transform = endpoint(provider->endpoints(), QStringLiteral("Transform"));
	provider->cancelEdit();
	CHECK(provider->selectEndpoint(transform) && provider->editing());
	CHECK(provider->values()->rowCount() > 0);
	const QString argumentName = QStringLiteral("Gain");
	CHECK(provider->setScalarText(member(provider->values(), argumentName), QStringLiteral("3")));
	CHECK(provider->writeWatch(0, QStringLiteral("56")));
	CHECK(await([&] { return finished.count() == 2; }));
	CHECK(await([&] { return !provider->watchActive() && !provider->watchWriting(); }));
	CHECK(provider->editing() && provider->values()->rowCount() > 0 &&
	      member(provider->values(), argumentName).data(ux::ValueModel::EditorTextRole).toString() == QStringLiteral("3"));
	// The Field written is the one in the draft: the draft stays, and the
	// status line says the device's value changed under it.
	provider->cancelEdit();
	CHECK(provider->selectEndpoint(setpoint) && provider->refresh());
	CHECK(await([&] { return !provider->busy() && provider->values()->rowCount() == 1; }));
	CHECK(provider->beginEdit());
	const auto scalar = provider->values()->index(0, 0);
	CHECK(provider->setScalarText(scalar, QStringLiteral("77")));
	CHECK(provider->writeWatch(0, QStringLiteral("88")));
	CHECK(await([&] { return finished.count() == 3; }));
	CHECK(await([&] { return !provider->watchActive() && !provider->watchWriting(); }));
	CHECK(provider->editing() &&
	      provider->values()->index(0, 0).data(ux::ValueModel::EditorTextRole).toString() == QStringLiteral("77"));
	CHECK(provider->statusText().contains(QStringLiteral("changed since")));
	connection.disconnect();
}

// A row write may execute before disconnect loses its ACK. Its presentation
// must preserve that uncertainty, without claiming the Field was not written.
void watchRowWriteUnknown()
{
	inspector_qml::TcpDemoServer peer;
	peer.setWritableDemo(true);
	CHECK(peer.listen());
	host::ConnectionSession connection;
	ux::QtConnectionBinding presentation{&connection};
	presentation.setMutationsAllowed(true);
	auto* provider = presentation.createProvider();
	connect(connection, peer);
	provider->setAllowMutations(true);
	const auto field = endpoint(provider->endpoints(), QStringLiteral("Setpoint"));
	CHECK(field.isValid());
	CHECK(provider->addWatchMany({QVariant::fromValue(field)}).value("added").toInt() == 1);
	QSignalSpy finished(provider, &ux::DynamicConfiguratorProvider::watchWriteFinished);
	// What the Log is told (AC-1h 2.3): its result is an Outcome, and an operation
	// lost after it was sent is Unknown, never Refused.
	QList<QVariantMap> told;
	QObject::connect(provider, &ux::DynamicConfiguratorProvider::operationOutcome, provider,
	                 [&](const QVariantMap& outcome) { told.push_back(outcome); });
	const auto toldOutcome = [&] {
		return told.isEmpty() ? -1 : told.last().value(QStringLiteral("result")).toInt();
	};
	bool armed = false;
	QObject::connect(&presentation, &ux::QtConnectionBinding::operationFinished, &presentation,
	                 [&](const QVariantMap& facts) {
		                 // Completion is published before the row editor submits its
		                 // Write: drop that Write's reply, never the preliminary Read.
		                 if (!armed && facts.value(QStringLiteral("operation")).toUInt() ==
		                                   unsigned(cl::Operation::FieldRead) &&
		                     facts.value(QStringLiteral("succeeded")).toBool()) {
			                 armed = true;
			                 peer.setDropNextEncodedReply();
		                 }
	                 });
	CHECK(provider->writeWatch(0, QStringLiteral("1234")));
	CHECK(await([&] { return peer.nativeWrites() == 1; }));
	CHECK(armed && finished.count() == 0);
	connection.disconnect();
	CHECK(await([&] { return finished.count() == 1 && !provider->watchWriting(); }));
	CHECK(!finished.last().at(0).toBool());
	CHECK(provider->watchWriteOutcome().startsWith(QStringLiteral("Write not confirmed ")) &&
	      provider->watchWriteOutcome().contains(QStringLiteral("the reply was lost; it may have been written")));
	CHECK(!provider->watchWriteOutcome().contains(QStringLiteral("not written")) &&
	      provider->watchWriteKind() == QStringLiteral("unconfirmed"));
	CHECK(!provider->watchWriting() && connection.recoveryRequired());
	// Sent, then lost: the Log's line and the row both say Unknown, never Refused and never
	// stuck on writing.
	auto* rows = provider->watchlist();
	CHECK(rows->rowCount() == 1);
	CHECK(rows->data(rows->index(0, 0), ux::WatchlistModel::WriteOutcomeRole).toInt() == int(ux::Outcome::Unknown));
	CHECK(!rows->data(rows->index(0, 0), ux::WatchlistModel::WritingRole).toBool());
	CHECK(toldOutcome() == int(ux::Outcome::Unknown));
	const auto writes = peer.nativeWrites();
	connect(connection, peer);
	CHECK(!connection.recoveryRequired() && peer.nativeWrites() == writes && finished.count() == 1);
	CHECK(provider->watchWriteOutcome().contains(QStringLiteral("the reply was lost")) &&
	      provider->watchWriteOutcome().contains(QStringLiteral("before the connection dropped")));
	connection.disconnect();
}

// Opening and submitting an unchanged floating-point row must preserve -0.
// Drive the real QML editor with F2/Enter. Unchanged input must not turn into
// a write; explicitly editing +0 back to -0 checks the actual TCP write bytes
// and the separate confirming read, rather than calling writeWatch directly.
void watchRowSignedZero()
{
	inspector_qml::TcpDemoServer peer;
	peer.setWritableDemo(true);
	CHECK(peer.listen());
	host::ConnectionSession connection;
	ux::QtConnectionBinding presentation{&connection};
	presentation.setMutationsAllowed(true);
	auto* provider = presentation.createProvider();
	// The formats' steps (UR-1) on a clock of the check's own: choices merge
	// only within two seconds of each other.
	ux::UndoHistory history;
	qint64 now = 0;
	history.setClock([&now] { return now; });
	provider->setHistory(&history);
	connect(connection, peer);
	provider->setWatchIndividual(true);
	provider->setAllowMutations(true);
	for (const auto& name : {QStringLiteral("SignedZero32"), QStringLiteral("SignedZero64")}) {
		const auto field = endpoint(provider->endpoints(), name);
		CHECK(field.isValid());
		CHECK(provider->addWatchMany({QVariant::fromValue(field)}).value("added").toInt() == 1);
	}
	provider->refreshWatch();
	CHECK(await([&] { return !provider->watchActive(); }));

	QQmlApplicationEngine engine;
	engine.rootContext()->setContextProperty(QStringLiteral("testProvider"), provider);
	QQmlComponent component(&engine);
	component.setData(R"qml(
import QtQuick
import QtQuick.Controls
import Telemetry.UX
ApplicationWindow {
    width: 840; height: 480; visible: true
    WatchlistPanel { anchors.fill: parent; provider: testProvider; collapsible: false }
}
)qml", QUrl(QStringLiteral("signed-zero-row.qml")));
	CHECK(component.isReady());
	std::unique_ptr<QObject> object(component.create());
	auto* window = qobject_cast<QQuickWindow*>(object.get());
	CHECK(window && QTest::qWaitForWindowExposed(window));
	window->requestActivate();
	CHECK(QTest::qWaitForWindowActive(window));
	auto* list = control(window->contentItem(), QStringLiteral("watchlistView"));
	auto* rows = provider->watchlist();
	QSignalSpy finished(provider, &ux::DynamicConfiguratorProvider::watchWriteFinished);
	for (int row = 0; row < 2; ++row) {
		const auto index = rows->index(row, 0);
		CHECK(rows->data(index, ux::WatchlistModel::SampleExactRole).toBool());
		const auto sampleBits = [&] {
			return std::bit_cast<std::uint64_t>(
			    rows->data(index, ux::WatchlistModel::SampleValueRole).toDouble());
		};
		const auto openEditor = [&] {
			CHECK(list->setProperty("currentIndex", row));
			list->forceActiveFocus(Qt::TabFocusReason);
			CHECK(await([&] { return list->hasActiveFocus(); }));
			QTest::keyClick(window, Qt::Key_F2);
			auto* editor = control(window->contentItem(), QStringLiteral("scalarEditor"));
			CHECK(editor->hasActiveFocus());
			return editor;
		};
		CHECK(sampleBits() == UINT64_C(0x8000000000000000));
		auto* opened = openEditor();
		CHECK(opened->property("text").toString() == QStringLiteral("-0"));
		const auto writes = peer.nativeWrites();
		// The text the editor opened with commits nothing: Enter on -0 closes
		// the editor, asks for no write and leaves the device unchanged.
		QTest::keyClick(window, Qt::Key_Return);
		CHECK(await([&] { return !opened->isVisible() && list->hasActiveFocus(); }));
		CHECK(finished.count() == row * 2 && peer.nativeWrites() == writes && !provider->watchActive());
		CHECK(sampleBits() == UINT64_C(0x8000000000000000));
		// Set +0 through this same real editor, then deliberately enter -0.
		CHECK(openEditor()->property("text").toString() == QStringLiteral("-0"));
		QTest::keyClick(window, Qt::Key_0);
		QTest::keyClick(window, Qt::Key_Return);
		CHECK(await([&] { return finished.count() == row * 2 + 1 && !provider->watchActive(); }));
		CHECK(finished.last().at(0).toBool() && peer.nativeWrites() == writes + 1);
		CHECK(peer.lastWritePayload() == QByteArray(row == 0 ? 4 : 8, '\0'));
		CHECK(sampleBits() == 0);
		CHECK(openEditor()->property("text").toString() == QStringLiteral("0"));
		QTest::keyClick(window, Qt::Key_Minus);
		QTest::keyClick(window, Qt::Key_0);
		QTest::keyClick(window, Qt::Key_Return);
		CHECK(await([&] { return finished.count() == row * 2 + 2 && !provider->watchActive(); }));
		CHECK(finished.last().at(0).toBool() && peer.nativeWrites() == writes + 2);
		const auto expected = QByteArray::fromHex(row == 0 ? "00000080" : "0000000000000080");
		std::fprintf(stderr, "Signed zero F%d TCP payload=%s expected=%s\n", row == 0 ? 32 : 64,
		             peer.lastWritePayload().toHex().constData(), expected.toHex().constData());
		CHECK(peer.lastWritePayload() == expected);
		CHECK(sampleBits() == UINT64_C(0x8000000000000000));
	}
	// Hex is taken whatever the row shows (WL-3): a float's bits are written
	// exactly, and a row in hex shows them back.
	CHECK(provider->watchFormat() == QStringLiteral("original"));
	CHECK(provider->writeWatch(0, QStringLiteral("0x4000_0000")));
	CHECK(await([&] { return finished.count() == 5 && !provider->watchActive(); }));
	CHECK(finished.last().at(0).toBool() && peer.lastWritePayload() == QByteArray::fromHex("00000040"));
	CHECK(provider->setWatchRowFormat({0}, QStringLiteral("hex")));
	CHECK(rows->data(rows->index(0, 0), ux::WatchlistModel::ShownTextRole).toString() == QStringLiteral("0x40000000"));
	CHECK(rows->data(rows->index(0, 0), ux::WatchlistModel::TextRole).toString() == QStringLiteral("2"));
	CHECK(provider->watchRowFormats() == QVariantMap({{rows->data(rows->index(0, 0), ux::WatchlistModel::NameRole).toString(),
	                                                   QStringLiteral("hex")}}));
	CHECK(!provider->setWatchRowFormat({0}, QStringLiteral("binary")) && !provider->setWatchRowFormat({9}, QString{}));
	provider->setWatchFormat(QStringLiteral("hex"));
	CHECK(rows->data(rows->index(1, 0), ux::WatchlistModel::ShownTextRole).toString().startsWith(QStringLiteral("0x")));
	provider->setWatchFormat(QStringLiteral("original"));
	// Every value back to Original (WL-3b): the Watchlist's format and every
	// row's own, one for a path not watched now included, as one step; the
	// revision moves.
	{
		const auto gain = rows->data(rows->index(0, 0), ux::WatchlistModel::NameRole).toString();
		const QVariantMap own{{gain, QStringLiteral("hex")}, {QStringLiteral("device/Gone"), QStringLiteral("dec")}};
		CHECK(provider->setWatchRowFormats(own));
		// The mark's count (WL-3c): watched rows in a format other than the
		// Watchlist's; a path not watched now is not one of them.
		CHECK(provider->watchOwnFormatCount() == 1);
		provider->setWatchFormat(QStringLiteral("hex"));
		CHECK(provider->watchOwnFormatCount() == 0);
		provider->setWatchFormat(QStringLiteral("dec"));
		CHECK(provider->watchOwnFormatCount() == 1);
		CHECK(provider->watchFormatsDiffer());
		history.clear();
		QSignalSpy changed(provider, &ux::DynamicConfiguratorProvider::stateChanged);
		const auto revision = provider->watchRevision();
		const auto reset = provider->resetWatchFormats();
		CHECK(reset.value("status") == "ok" && reset.value("rows").toInt() == 1 && changed.count() == 1);
		CHECK(provider->watchFormat() == QStringLiteral("original") && provider->watchRowFormats().isEmpty() &&
		      !provider->watchFormatsDiffer());
		CHECK(rows->data(rows->index(0, 0), ux::WatchlistModel::FormatRole).toString().isEmpty());
		CHECK(provider->watchRevision() != revision && reset.value("serial").toInt() == history.undoSerial() &&
		      history.undoText() == QStringLiteral("Reset number formats to Original"));
		CHECK(provider->resetWatchFormats().value("status") == "unchanged");
		CHECK(history.undo());
		CHECK(provider->watchFormat() == QStringLiteral("dec") && provider->watchRowFormats() == own);
		CHECK(rows->data(rows->index(0, 0), ux::WatchlistModel::FormatRole).toString() == QStringLiteral("hex"));
		CHECK(!history.canUndo() && history.canRedo() && provider->watchOwnFormatCount() == 1);
		// Steps stack (UR-1): a format chosen after a reset is taken back
		// first, then the reset.
		now += 5000;
		CHECK(provider->resetWatchFormats().value("status") == "ok");
		now += 5000;
		CHECK(provider->chooseWatchFormat(QStringLiteral("hex")) && !provider->chooseWatchFormat(QStringLiteral("binary")));
		CHECK(history.count() == 2 && history.undoText() == QStringLiteral("Show the Watchlist in hex"));
		CHECK(history.undo() && provider->watchFormat() == QStringLiteral("original") && provider->watchRowFormats().isEmpty());
		CHECK(history.undoText() == QStringLiteral("Reset number formats to Original") && history.undo());
		CHECK(provider->watchFormat() == QStringLiteral("dec") && provider->watchRowFormats() == own);
		// Choices within two seconds merge into one step; back where they
		// started, no step is left.
		now += 5000;
		CHECK(provider->chooseWatchFormat(QStringLiteral("hex")));
		now += 500;
		CHECK(provider->chooseWatchFormat(QStringLiteral("dec")) && history.count() == 0);
		now += 5000;
		CHECK(provider->chooseWatchFormat(QStringLiteral("hex")));
		now += 500;
		CHECK(provider->chooseWatchFormat(QStringLiteral("original")) && history.count() == 1 &&
		      history.undoText() == QStringLiteral("Show the Watchlist as Original"));
		CHECK(history.undo() && provider->watchFormat() == QStringLiteral("dec") && history.redo() &&
		      provider->watchFormat() == QStringLiteral("original"));
		CHECK(provider->setWatchRowFormats({}));
		history.clear();
		// A format given to many rows: one step, named by their count.
		now += 5000;
		CHECK(provider->setWatchRowFormat({0, 1}, QStringLiteral("dec")) &&
		      history.undoText() == QStringLiteral("Show 2 values in decimal"));
		CHECK(provider->watchRowFormats().size() == 2 && history.undo());
		CHECK(provider->watchRowFormats().isEmpty());
		now += 5000;
		const auto first = rows->data(rows->index(0, 0), ux::WatchlistModel::NameRole).toString();
		CHECK(provider->setWatchRowFormat({0}, QStringLiteral("hex")) &&
		      history.undoText() == QStringLiteral("Show %1 in hex").arg(first));
		CHECK(provider->setWatchRowFormat({0}, QString{}) && history.count() == 0);
		// The property is a project's or a host's: no step of its own; a step
		// before it still puts back what it changed.
		now += 5000;
		CHECK(provider->chooseWatchFormat(QStringLiteral("dec")) && history.count() == 1);
		const auto chosen = history.undoSerial();
		provider->setWatchFormat(QStringLiteral("hex"));
		CHECK(history.undoSerial() == chosen && provider->watchFormat() == QStringLiteral("hex"));
		CHECK(history.undo() && provider->watchFormat() == QStringLiteral("original"));
		CHECK(provider->resetWatchFormats().value("status") == "unchanged");
		CHECK(provider->setWatchRowFormats(own) && history.redoSerial() == chosen && !history.canUndo());
		// A pin to Original shows nothing different, yet a reset clears it.
		CHECK(provider->setWatchRowFormats({}) && provider->setWatchRowFormat({0}, QStringLiteral("original")));
		CHECK(!provider->watchFormatsDiffer() && provider->resetWatchFormats().value("status") == "ok" &&
		      provider->watchRowFormats().isEmpty());
		// Past the limit: refused, nothing changed.
		QVariantMap many;
		for (int at = 0; at <= ux::WatchlistModel::formatLimit; ++at)
			many.insert(QStringLiteral("device/X%1").arg(at), QStringLiteral("hex"));
		CHECK(!provider->setWatchRowFormats(many) && provider->watchRowFormats().isEmpty());
		CHECK(provider->setWatchRowFormat({0}, QStringLiteral("hex")));
	}
	// Too wide for the type: refused in words, nothing written.
	const auto writesBefore = peer.nativeWrites();
	// While typing: the other form of what would be written, or why not (WL-3b).
	CHECK(provider->watchEditPreview(0, QStringLiteral("2")).value("preview") == "= 0x40000000 (f32 bits)");
	CHECK(provider->watchEditPreview(0, QStringLiteral("0x3FC00000")).value("preview") == "= 1.5");
	CHECK(provider->watchEditPreview(0, QStringLiteral("abc")).value("error") == "“abc” is not a number for f32.");
	CHECK(provider->watchEditPreview(0, QString{}).value("preview").toString().isEmpty());
	// A start not yet a number is judged on Enter, not on the key.
	for (const auto* start : {"-", "0x", "1e", "2."})
		CHECK(provider->watchEditPreview(0, QString::fromLatin1(start)).value("error").toString().isEmpty());
	CHECK(!provider->writeWatch(0, QStringLiteral("0x1FFFFFFFF")));
	CHECK(provider->watchWriteOutcome().endsWith(QStringLiteral(" not written: “0x1FFFFFFFF”: f32 takes at most 8 hex digits.")) &&
	      peer.nativeWrites() == writesBefore);
	connection.disconnect();
}

// The live Plot from the Watchlist (LP-1g): Ctrl+P on a row puts its value on
// the Plot and takes it off again; on a selection it takes every value in it,
// and the row menu says how many. Counter reads a u64 no double holds: a
// number type, so it is plotted all the same.
void watchRowsToPlot()
{
	inspector_qml::TcpDemoServer peer;
	CHECK(peer.listen());
	host::ConnectionSession connection;
	ux::QtConnectionBinding presentation{&connection};
	auto* provider = presentation.createProvider();
	connect(connection, peer);
	provider->setWatchIndividual(true);
	for (const auto& name : {QStringLiteral("Counter"), QStringLiteral("Offset"), QStringLiteral("Mode")}) {
		const auto field = endpoint(provider->endpoints(), name);
		CHECK(field.isValid() && provider->addWatchMany({QVariant::fromValue(field)}).value("added").toInt() == 1);
	}
	provider->refreshWatch();
	CHECK(await([&] { return !provider->watchActive() && !provider->watchPending(); }));
	auto* traces = qobject_cast<ux::WatchTraces*>(provider->watchTraces());
	CHECK(traces && traces->plotted().isEmpty());
	// The Plot's changes go to the provider's history (UR-1).
	ux::UndoHistory history;
	provider->setHistory(&history);
	CHECK(traces->history() == &history);

	QQmlApplicationEngine engine;
	engine.rootContext()->setContextProperty(QStringLiteral("testProvider"), provider);
	engine.rootContext()->setContextProperty(QStringLiteral("testHistory"), &history);
	QQmlComponent component(&engine);
	// The window's one Ctrl+Z (UR-1): the router over the provider's history.
	component.setData(R"qml(
import QtQuick
import QtQuick.Controls
import Telemetry.UX
ApplicationWindow {
    width: 840; height: 480; visible: true
    WatchlistPanel { anchors.fill: parent; provider: testProvider; collapsible: false }
    UndoRouter { workspace: testHistory }
}
)qml", QUrl(QStringLiteral("rows-to-plot.qml")));
	CHECK(component.isReady());
	std::unique_ptr<QObject> object(component.create());
	auto* window = qobject_cast<QQuickWindow*>(object.get());
	CHECK(window && QTest::qWaitForWindowExposed(window));
	window->requestActivate();
	CHECK(QTest::qWaitForWindowActive(window));
	auto* list = control(window->contentItem(), QStringLiteral("watchlistView"));
	CHECK(list->setProperty("currentIndex", 0));
	list->forceActiveFocus(Qt::TabFocusReason);
	CHECK(await([&] { return list->hasActiveFocus(); }));
	const auto first = provider->watchlist()->index(0, 0).data(ux::WatchlistModel::NameRole).toString();
	// One row: on, then off; its readings stay.
	QTest::keyClick(window, Qt::Key_P, Qt::ControlModifier);
	CHECK(await([&] { return traces->plotted() == QStringList{first}; }));
	QTest::keyClick(window, Qt::Key_P, Qt::ControlModifier);
	CHECK(await([&] { return traces->plotted().isEmpty() && traces->count(first) > 0; }));
	// The whole list selected: every value, in the order shown.
	QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
	QTest::keyClick(window, Qt::Key_P, Qt::ControlModifier);
	CHECK(await([&] { return traces->plotted().size() == 3 && traces->plotted().first() == first; }));
	// The row menu speaks for the selection.
	QTest::keyClick(window, Qt::Key_Menu);
	auto* item = control(window->contentItem(), QStringLiteral("watchRowPlot"));
	CHECK(item->property("text").toString() == QStringLiteral("Plot 3 values\tCtrl+P") && item->property("enabled").toBool() &&
	      !item->property("checkable").toBool());
	QTest::keyClick(window, Qt::Key_Escape);
	// Every one on it already: Ctrl+P takes them all off.
	CHECK(await([&] { return list->hasActiveFocus(); }));
	const auto three = traces->plotted();
	CHECK(history.undoText() == QStringLiteral("Plot 3 values"));
	QTest::keyClick(window, Qt::Key_P, Qt::ControlModifier);
	CHECK(await([&] { return traces->plotted().isEmpty(); }));
	// One press, one step: the notice offers its Undo, and Ctrl+Z puts every
	// curve back in its place.
	CHECK(history.undoText() == QStringLiteral("Remove all curves from the Plot"));
	CHECK(control(window->contentItem(), QStringLiteral("undoNoticeLink")));
	QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier);
	CHECK(await([&] { return traces->plotted() == three; }));
	QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier);
	CHECK(await([&] { return traces->plotted().isEmpty(); }));
	object.reset();
	connection.disconnect();
}

// The Watchlist's optional columns (S4-H): Min, Max, Mean and Age after
// Value, over the readings the Plot keeps; chosen through the rows, so a host
// keeps them; a bool or an enum has its age only; they give way first.
void watchColumns()
{
	inspector_qml::TcpDemoServer peer;
	CHECK(peer.listen());
	host::ConnectionSession connection;
	ux::QtConnectionBinding presentation{&connection};
	auto* provider = presentation.createProvider();
	connect(connection, peer);
	provider->setWatchIndividual(true);
	// A u64 at its maximum, an enum, and a float: none, a state, a number.
	for (const auto& name : {QStringLiteral("Counter"), QStringLiteral("Mode")}) {
		const auto field = endpoint(provider->endpoints(), name);
		CHECK(field.isValid() && provider->addWatchMany({QVariant::fromValue(field)}).value("added").toInt() == 1);
	}
	CHECK(provider->addWatchPaths({QStringLiteral("measure/Voltage.Ua")}).value("added").toInt() == 1);
	// A few reads, so each value has readings to sum up.
	for (int read = 0; read < 3; ++read) {
		provider->refreshWatch();
		CHECK(await([&] { return !provider->watchActive() && !provider->watchPending(); }));
	}
	auto* traces = qobject_cast<ux::WatchTraces*>(provider->watchTraces());
	CHECK(traces);

	QQmlApplicationEngine engine;
	engine.rootContext()->setContextProperty(QStringLiteral("testProvider"), provider);
	QQmlComponent component(&engine);
	component.setData(R"qml(
import QtQuick
import QtQuick.Controls
import Telemetry.UX
ApplicationWindow {
    width: 900; height: 360; visible: true
    WatchlistPanel { objectName: "panel"; anchors.fill: parent; provider: testProvider; collapsible: false }
}
)qml", QUrl(QStringLiteral("watch-columns.qml")));
	CHECK(component.isReady());
	std::unique_ptr<QObject> object(component.create());
	auto* window = qobject_cast<QQuickWindow*>(object.get());
	CHECK(window && QTest::qWaitForWindowExposed(window));
	auto* panel = window->findChild<QObject*>(QStringLiteral("panel"));
	auto* rows = panel ? panel->property("rows").value<QObject*>() : nullptr;
	CHECK(rows && rows->property("columns").toStringList().isEmpty());
	auto* root = window->contentItem();
	CHECK(!visual(root, QStringLiteral("watchColumn_minimum")));
	// Kept in their own order, each once, the unknown left out.
	rows->setProperty("columns", QStringList{QStringLiteral("age"), QStringLiteral("mean"), QStringLiteral("minimum"),
	                                         QStringLiteral("mean"), QStringLiteral("unit")});
	CHECK(rows->property("columns").toStringList() ==
	      (QStringList{QStringLiteral("minimum"), QStringLiteral("mean"), QStringLiteral("age")}));
	auto* valueTitle = control(root, QStringLiteral("watchColumnValue"));
	auto* minimumTitle = control(root, QStringLiteral("watchColumn_minimum"));
	auto* meanTitle = control(root, QStringLiteral("watchColumn_mean"));
	auto* ageTitle = control(root, QStringLiteral("watchColumn_age"));
	auto* typeTitle = control(root, QStringLiteral("watchColumnType"));
	const auto left = [](QQuickItem* item) { return item->mapToScene(QPointF(0, 0)).x(); };
	const auto right = [&](QQuickItem* item) { return left(item) + item->width(); };
	CHECK(minimumTitle->property("text").toString() == QStringLiteral("Min") && meanTitle->property("text").toString() == QStringLiteral("Mean") &&
	      ageTitle->property("text").toString() == QStringLiteral("Age"));
	CHECK(right(valueTitle) < left(minimumTitle) && right(minimumTitle) < left(meanTitle) && right(meanTitle) < left(ageTitle) &&
	      right(ageTitle) < left(typeTitle));
	CHECK(!visual(root, QStringLiteral("watchColumn_maximum")));
	// Each value's numbers, as WatchTraces sums its kept readings up.
	const auto pathOf = [&](int row) { return provider->watchlist()->index(row, 0).data(ux::WatchlistModel::NameRole).toString(); };
	const auto cellOf = [&](int row, const QString& column) -> QQuickItem* {
		auto* list = control(root, QStringLiteral("watchlistView"));
		QQuickItem* item = nullptr;
		QMetaObject::invokeMethod(list, "itemAtIndex", Q_RETURN_ARG(QQuickItem*, item), Q_ARG(int, row));
		return item ? visual(item, QStringLiteral("watchRow_") + column) : nullptr;
	};
	// Counter is a u64 at its maximum, which no double holds exactly: its
	// readings carry no number, so it has neither statistics nor an age.
	int numbers = 0, states = 0, none = 0;
	for (int row = 0; row < 3; ++row) {
		const auto path = pathOf(row);
		const auto recent = traces->recent(path);
		CHECK(traces->count(path) >= 3);
		auto* minimum = cellOf(row, QStringLiteral("minimum"));
		auto* mean = cellOf(row, QStringLiteral("mean"));
		auto* age = cellOf(row, QStringLiteral("age"));
		CHECK(minimum && mean && age);
		if (!minimum || !mean || !age)
			continue;
		if (recent.value(QStringLiteral("count")).toLongLong() == 0) {
			++none;
			CHECK(minimum->property("text").toString().isEmpty() && mean->property("text").toString().isEmpty() &&
			      age->property("text").toString().isEmpty());
			continue;
		}
		CHECK(QRegularExpression(QStringLiteral("^\\d+\\.\\d s$")).match(age->property("text").toString()).hasMatch());
		if (traces->categorical(path)) {
			++states;
			CHECK(minimum->property("text").toString().isEmpty() && mean->property("text").toString().isEmpty());
			continue;
		}
		++numbers;
		// Six significant digits: the float 230.1f shows as 230.1.
		const double low = recent.value(QStringLiteral("minimum")).toDouble();
		CHECK(minimum->property("text").toString() == QString::number(low, 'g', 6) &&
		      mean->property("text").toString() == QString::number(recent.value(QStringLiteral("mean")).toDouble(), 'g', 6));
	}
	if (numbers < 1 || states < 1 || none != 1)
		std::fprintf(stderr, "watch columns: numbers %d, states %d, none %d\n", numbers, states, none);
	CHECK(numbers >= 1 && states >= 1 && none == 1);
	const auto arguments = QCoreApplication::arguments();
	const auto shot = arguments.indexOf(QStringLiteral("--watch-columns-screenshot"));
	if (shot >= 0 && shot + 1 < arguments.size())
		CHECK(window->grabWindow().save(arguments[shot + 1]));
	// The menu's own way: Age off, Max on.
	QMetaObject::invokeMethod(panel, "setColumn", Q_ARG(QVariant, QStringLiteral("age")), Q_ARG(QVariant, false));
	QMetaObject::invokeMethod(panel, "setColumn", Q_ARG(QVariant, QStringLiteral("maximum")), Q_ARG(QVariant, true));
	CHECK(rows->property("columns").toStringList() ==
	      (QStringList{QStringLiteral("minimum"), QStringLiteral("maximum"), QStringLiteral("mean")}));
	CHECK(await([&] { return visual(root, QStringLiteral("watchColumn_maximum")) && !visual(root, QStringLiteral("watchColumn_age")); }));
	// Too narrow: they give way, all together, and the menu says so.
	window->setWidth(360);
	CHECK(await([&] { return !visual(root, QStringLiteral("watchColumn_minimum")) && panel->property("extrasHidden").toBool(); }));
	window->setWidth(900);
	CHECK(await([&] { return visual(root, QStringLiteral("watchColumn_minimum")) && !panel->property("extrasHidden").toBool(); }));
	rows->setProperty("columns", QStringList{});
	CHECK(await([&] { return !visual(root, QStringLiteral("watchColumn_minimum")); }));
	object.reset();
	connection.disconnect();
}

// A value's limits (S4-H): kept by path, one step each with Undo; a reading
// past them is marked in its row ("Above 100", "Below 300"); the Limits form
// from the row menu; refusals in words; a project's limits put back.
void watchLimits()
{
	inspector_qml::TcpDemoServer peer;
	CHECK(peer.listen());
	host::ConnectionSession connection;
	ux::QtConnectionBinding presentation{&connection};
	auto* provider = presentation.createProvider();
	connect(connection, peer);
	provider->setWatchIndividual(true);
	ux::UndoHistory history;
	provider->setHistory(&history);
	const auto ua = QStringLiteral("measure/Voltage.Ua");
	CHECK(provider->addWatchPaths({QStringLiteral("device/Mode"), ua}).value("added").toInt() == 2);
	provider->refreshWatch();
	CHECK(await([&] { return !provider->watchActive() && !provider->watchPending(); }));
	CHECK(provider->watchLimits().isEmpty());
	int uaRow = -1;
	for (int row = 0; row < provider->watchlist()->rowCount(); ++row)
		if (provider->watchlist()->index(row, 0).data(ux::WatchlistModel::NameRole).toString() == ua)
			uaRow = row;
	CHECK(uaRow >= 0);
	const auto status = [](const QVariantMap& result) { return result.value(QStringLiteral("status")).toString(); };
	const auto message = [](const QVariantMap& result) { return result.value(QStringLiteral("message")).toString(); };
	// Refusals, in words; nothing changed, no step.
	const int added = history.undoSerial();
	auto refused = provider->setWatchLimits({uaRow}, 5.0, 2.0);
	CHECK(status(refused) == QStringLiteral("refused") && message(refused) == QStringLiteral("Low must be below High."));
	refused = provider->setWatchLimits({uaRow}, QStringLiteral("a"), QVariant());
	CHECK(status(refused) == QStringLiteral("refused") && message(refused) == QStringLiteral("Type a number for Low or High, or leave it empty."));
	refused = provider->setWatchLimits({99}, 0.0, 1.0);
	CHECK(status(refused) == QStringLiteral("refused") && message(refused) == QStringLiteral("That row is not in the Watchlist."));
	CHECK(provider->watchLimits().isEmpty() && history.undoSerial() == added);

	QQmlApplicationEngine engine;
	engine.rootContext()->setContextProperty(QStringLiteral("testProvider"), provider);
	engine.rootContext()->setContextProperty(QStringLiteral("testHistory"), &history);
	QQmlComponent component(&engine);
	component.setData(R"qml(
import QtQuick
import QtQuick.Controls
import Telemetry.UX
ApplicationWindow {
    width: 900; height: 360; visible: true
    WatchlistPanel { objectName: "panel"; anchors.fill: parent; provider: testProvider; collapsible: false }
    UndoRouter { workspace: testHistory }
}
)qml", QUrl(QStringLiteral("watch-limits.qml")));
	CHECK(component.isReady());
	std::unique_ptr<QObject> object(component.create());
	auto* window = qobject_cast<QQuickWindow*>(object.get());
	CHECK(window && QTest::qWaitForWindowExposed(window));
	auto* panel = window->findChild<QObject*>(QStringLiteral("panel"));
	auto* root = window->contentItem();
	auto* list = control(root, QStringLiteral("watchlistView"));
	const auto statusOf = [&](int row) {
		QQuickItem* item = nullptr;
		QMetaObject::invokeMethod(list, "itemAtIndex", Q_RETURN_ARG(QQuickItem*, item), Q_ARG(int, row));
		auto* label = item ? visual(item, QStringLiteral("watchRowStatus")) : nullptr;
		return label ? label->property("text").toString() : QString();
	};
	// 230.1 against 0 to 100: above, said in its Status.
	auto set = provider->setWatchLimits({uaRow}, 0.0, 100.0);
	if (status(set) != QStringLiteral("ok") || set.value(QStringLiteral("serial")).toInt() <= 0)
		std::fprintf(stderr, "watch limits: status %s, message %s, serial %d\n", qPrintable(status(set)), qPrintable(message(set)),
		             set.value(QStringLiteral("serial")).toInt());
	CHECK(status(set) == QStringLiteral("ok") && set.value(QStringLiteral("serial")).toInt() > 0);
	CHECK(provider->watchLimits() ==
	      (QVariantMap{{ua, QVariantMap{{QStringLiteral("low"), 0.0}, {QStringLiteral("high"), 100.0}}}}));
	CHECK(history.undoText() == QStringLiteral("Set the limits of measure/Voltage.Ua"));
	// The Plot has them for its lines at once (VL-3), and after every change
	// below: a step back, a step again, a project's.
	const auto* traces = qobject_cast<const ux::WatchTraces*>(provider->watchTraces());
	CHECK(traces);
	const auto limitsOnPlot = [&] {
		QStringList out;
		for (const auto& bound : traces->bounds(ua))
			if (bound.name.endsWith(QStringLiteral("limit")))
				out << QStringLiteral("%1 %2").arg(bound.name).arg(bound.value);
		return out.join(QLatin1Char('|'));
	};
	CHECK(limitsOnPlot() == QStringLiteral("high limit 100|low limit 0"));
	CHECK(await([&] { return statusOf(uaRow) == QStringLiteral("Above 100"); }));
	const auto arguments = QCoreApplication::arguments();
	const auto shot = arguments.indexOf(QStringLiteral("--watch-limits-screenshot"));
	if (shot >= 0 && shot + 1 < arguments.size())
		CHECK(window->grabWindow().save(arguments[shot + 1]));
	CHECK(status(provider->setWatchLimits({uaRow}, 0.0, 100.0)) == QStringLiteral("unchanged"));
	// Undo takes them off, Redo puts them back.
	CHECK(history.undo() && provider->watchLimits().isEmpty() && limitsOnPlot().isEmpty());
	CHECK(await([&] { return statusOf(uaRow).isEmpty(); }));
	CHECK(history.redo() && provider->watchLimits().contains(ua) && limitsOnPlot() == QStringLiteral("high limit 100|low limit 0"));
	// A low bound alone: below.
	CHECK(status(provider->setWatchLimits({uaRow}, 300.0, QVariant())) == QStringLiteral("ok"));
	CHECK(await([&] { return statusOf(uaRow) == QStringLiteral("Below 300"); }));
	// Cleared: one step that says so.
	CHECK(status(provider->setWatchLimits({uaRow}, QVariant(), QVariant())) == QStringLiteral("ok") && provider->watchLimits().isEmpty());
	CHECK(history.undoText() == QStringLiteral("Clear the limits of measure/Voltage.Ua"));
	// The form, from the row's menu: typed with a comma, Enter applies.
	CHECK(QMetaObject::invokeMethod(panel, "openLimits", Q_ARG(QVariant, uaRow)));
	auto* low = control(root, QStringLiteral("watchLimitLow"));
	auto* high = control(root, QStringLiteral("watchLimitHigh"));
	CHECK(low && high && low->property("text").toString().isEmpty() &&
	      control(root, QStringLiteral("watchLimitsTitle"))->property("text").toString() == QStringLiteral("Limits of ") + ua);
	high->setProperty("text", QStringLiteral("x"));
	QMetaObject::invokeMethod(panel, "applyLimits", Q_ARG(QVariant, false));
	CHECK(await([&] {
		auto* said = visual(root, QStringLiteral("watchLimitsRefusal"));
		return said && said->property("text").toString() == QStringLiteral("Type a number for Low or High, or leave it empty.");
	}));
	low->setProperty("text", QStringLiteral("10"));
	high->setProperty("text", QStringLiteral("200,5"));
	low->forceActiveFocus(Qt::TabFocusReason);
	QTest::keyClick(window, Qt::Key_Return);
	CHECK(await([&] { return !visual(root, QStringLiteral("watchLimitLow")); }));
	CHECK(provider->watchLimits() ==
	      (QVariantMap{{ua, QVariantMap{{QStringLiteral("low"), 10.0}, {QStringLiteral("high"), 200.5}}}}));
	CHECK(await([&] { return statusOf(uaRow) == QStringLiteral("Above 200.5"); }));
	// Opened again: what the value has.
	CHECK(QMetaObject::invokeMethod(panel, "openLimits", Q_ARG(QVariant, uaRow)));
	CHECK(control(root, QStringLiteral("watchLimitLow"))->property("text").toString() == QStringLiteral("10") &&
	      control(root, QStringLiteral("watchLimitHigh"))->property("text").toString() == QStringLiteral("200.5"));
	QTest::keyClick(window, Qt::Key_Escape);
	CHECK(await([&] { return !visual(root, QStringLiteral("watchLimitLow")); }));
	// A project's limits back, no step; malformed ones refused, nothing changed.
	const int steps = history.undoSerial();
	CHECK(provider->restoreWatchLimits({{ua, QVariantMap{{QStringLiteral("low"), 1.0}}}}) && history.undoSerial() == steps);
	CHECK(limitsOnPlot() == QStringLiteral("low limit 1"));
	CHECK(await([&] { return statusOf(uaRow).isEmpty(); }));
	CHECK(!provider->restoreWatchLimits({{ua, QVariantMap{{QStringLiteral("low"), 5.0}, {QStringLiteral("high"), 1.0}}}}));
	CHECK(!provider->restoreWatchLimits({{ua, QVariantMap{{QStringLiteral("low"), QStringLiteral("a")}}}}));
	CHECK(!provider->restoreWatchLimits({{ua, QVariantMap{}}}));
	CHECK(provider->watchLimits() == (QVariantMap{{ua, QVariantMap{{QStringLiteral("low"), 1.0}}}}));
	// Copy as table (S3-D): a title line, then a line a value, tab-separated;
	// the optional columns chosen and, with limits on any value, Low and High.
	auto* rows = panel->property("rows").value<QObject*>();
	CHECK(rows && rows->setProperty("columns", QStringList{QStringLiteral("mean")}));
	QVariantList all;
	CHECK(QMetaObject::invokeMethod(rows, "allSourceRows", Q_RETURN_ARG(QVariantList, all)) && all.size() == 2);
	QVariant table;
	CHECK(QMetaObject::invokeMethod(panel, "tableText", Q_RETURN_ARG(QVariant, table), Q_ARG(QVariant, QVariant(all))));
	const auto lines = table.toString().split(QLatin1Char('\n'));
	const auto expected = QStringList{
	    QStringLiteral("Name\tValue\tType\trw\tStatus\tMean\tLow\tHigh"),
	    QStringLiteral("device/Mode\tUnknown (-2)\tdemo::Mode\tr-\tOK\t\t\t"),
	    QStringLiteral("measure/Voltage.Ua\t230.1\tf32\tr-\tOK\t230.1\t1\t")};
	if (lines != expected)
		std::fprintf(stderr, "watch table:\n%s\n", qPrintable(table.toString()));
	CHECK(lines == expected);
	// Ctrl+Shift+C on a row: its line under the titles, on the clipboard.
	window->requestActivate();
	CHECK(QTest::qWaitForWindowActive(window));
	CHECK(list->setProperty("currentIndex", uaRow));
	list->forceActiveFocus(Qt::TabFocusReason);
	CHECK(await([&] { return list->hasActiveFocus(); }));
	QTest::keyClick(window, Qt::Key_C, Qt::ControlModifier | Qt::ShiftModifier);
	CHECK(await([&] { return QGuiApplication::clipboard()->text() == expected.first() + QLatin1Char('\n') + expected.last(); }));
	object.reset();
	connection.disconnect();
}

// A parameter set (S6): the values that can be written saved as "path =
// value" lines; a set read back and compared - a Saved column, "Not as
// saved" in Status, the set's values not watched - its differences added to
// the Batch, one written back directly; refusals in words.
void watchParameterSet()
{
	inspector_qml::TcpDemoServer peer;
	peer.setWritableDemo(true);
	CHECK(peer.listen());
	host::ConnectionSession connection;
	ux::QtConnectionBinding presentation{&connection};
	presentation.setMutationsAllowed(true);
	auto* provider = presentation.createProvider();
	connect(connection, peer);
	provider->setWatchIndividual(true);
	provider->setAllowMutations(true);
	const auto setpointPath = QStringLiteral("device/Setpoint");
	CHECK(provider->addWatchPaths({setpointPath, QStringLiteral("scaling/Value_0")}).value("added").toInt() == 2);
	provider->refreshWatch();
	CHECK(await([&] { return !provider->watchActive() && !provider->watchPending(); }));
	auto* model = provider->watchlist();
	const auto rowOf = [&](const QString& path) {
		for (int row = 0; row < model->rowCount(); ++row)
			if (model->index(row, 0).data(ux::WatchlistModel::NameRole).toString() == path)
				return row;
		return -1;
	};
	const int setpoint = rowOf(setpointPath);
	CHECK(setpoint >= 0 && model->index(setpoint, 0).data(ux::WatchlistModel::WritableRole).toBool());
	const auto current = qobject_cast<ux::WatchlistModel*>(model)->writableText(setpoint);
	CHECK(!current.isEmpty());
	QTemporaryDir folder;
	CHECK(folder.isValid());
	// Saved: the writable value read, under the lines that name it; the
	// read-only one left out and counted.
	const auto savedFile = folder.filePath(QStringLiteral("saved.params"));
	const auto saved = provider->saveWatchSet(QUrl::fromLocalFile(savedFile));
	CHECK(saved.value("status") == "ok" && saved.value("saved").toInt() == 1 && saved.value("skipped").toInt() == 1);
	CHECK(saved.value("message").toString() == QStringLiteral("Saved 1 values to saved.params · 1 left out: not writable or not read"));
	QFile written(savedFile);
	CHECK(written.open(QIODevice::ReadOnly | QIODevice::Text));
	const auto lines = QString::fromUtf8(written.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
	CHECK(lines.size() == 4 && lines.at(0) == QStringLiteral("# Telemetry parameter set") && lines.at(1).startsWith(QStringLiteral("# device: ")) &&
	      lines.at(2).startsWith(QStringLiteral("# saved: ")) && lines.at(3) == setpointPath + QStringLiteral(" = ") + current);
	written.close();
	CHECK(provider->saveWatchSet(QUrl(QStringLiteral("https://example.invalid/set.params"))).value("message") ==
	      QStringLiteral("Choose a file on this computer."));
	// Read back: compared with, nothing differs yet.
	CHECK(provider->loadWatchSet(QUrl::fromLocalFile(savedFile)).value("status") == "ok" && provider->watchSetName() == QStringLiteral("saved.params"));
	CHECK(!provider->watchSetEntry(setpoint).value("differs").toBool() && provider->watchSetEntry(setpoint).value("saved") == current);
	// Another set: a value that differs, one not watched, a line not read.
	const auto otherFile = folder.filePath(QStringLiteral("other.params"));
	{
		QFile other(otherFile);
		CHECK(other.open(QIODevice::WriteOnly | QIODevice::Text));
		other.write("# by hand\n\ndevice/Setpoint = 77\ndata/Nope = 1\nnot a line\n");
	}
	const auto loaded = provider->loadWatchSet(QUrl::fromLocalFile(otherFile));
	CHECK(loaded.value("status") == "ok" && loaded.value("values").toInt() == 2 && loaded.value("ignored").toInt() == 1);
	CHECK(loaded.value("message").toString() == QStringLiteral("Comparing with other.params: 2 values · 1 lines not read"));
	CHECK(provider->watchSetEntry(setpoint).value("saved") == QStringLiteral("77") && provider->watchSetEntry(setpoint).value("differs").toBool());
	CHECK(provider->watchSetMissing() == QStringList{QStringLiteral("data/Nope")});
	// Refused, in words, and the set compared with stays.
	CHECK(provider->loadWatchSet(QUrl::fromLocalFile(folder.filePath(QStringLiteral("none.params")))).value("status") == "refused");
	{
		QFile empty(folder.filePath(QStringLiteral("empty.params")));
		CHECK(empty.open(QIODevice::WriteOnly | QIODevice::Text));
		empty.write("# nothing\n");
	}
	CHECK(provider->loadWatchSet(QUrl::fromLocalFile(folder.filePath(QStringLiteral("empty.params")))).value("message") ==
	      QStringLiteral("empty.params has no \"path = value\" line."));
	CHECK(provider->watchSetName() == QStringLiteral("other.params"));

	QQmlApplicationEngine engine;
	engine.rootContext()->setContextProperty(QStringLiteral("testProvider"), provider);
	QQmlComponent component(&engine);
	component.setData(R"qml(
import QtQuick
import QtQuick.Controls
import Telemetry.UX
ApplicationWindow {
    width: 900; height: 360; visible: true
    WatchlistPanel { objectName: "panel"; anchors.fill: parent; provider: testProvider; collapsible: false }
}
)qml", QUrl(QStringLiteral("watch-set.qml")));
	CHECK(component.isReady());
	std::unique_ptr<QObject> object(component.create());
	auto* window = qobject_cast<QQuickWindow*>(object.get());
	CHECK(window && QTest::qWaitForWindowExposed(window));
	auto* panel = window->findChild<QObject*>(QStringLiteral("panel"));
	auto* root = window->contentItem();
	auto* list = control(root, QStringLiteral("watchlistView"));
	const auto cell = [&](int row, const QString& name) -> QString {
		QQuickItem* item = nullptr;
		QMetaObject::invokeMethod(list, "itemAtIndex", Q_RETURN_ARG(QQuickItem*, item), Q_ARG(int, row));
		auto* found = item ? visual(item, name) : nullptr;
		return found ? found->property("text").toString() : QString();
	};
	CHECK(control(root, QStringLiteral("watchColumn_saved"))->property("text").toString() == QStringLiteral("Saved"));
	CHECK(await([&] { return cell(setpoint, QStringLiteral("watchRow_saved")) == QStringLiteral("77") &&
	                         cell(setpoint, QStringLiteral("watchRowStatus")) == QStringLiteral("Not as saved"); }));
	const auto arguments = QCoreApplication::arguments();
	const auto shot = arguments.indexOf(QStringLiteral("--watch-set-screenshot"));
	if (shot >= 0 && shot + 1 < arguments.size())
		CHECK(window->grabWindow().save(arguments[shot + 1]));
	// Its differences to the Batch, as lines it writes.
	QVariantList all;
	auto* rows = panel->property("rows").value<QObject*>();
	CHECK(QMetaObject::invokeMethod(rows, "allSourceRows", Q_RETURN_ARG(QVariantList, all)));
	QVariant differences;
	CHECK(QMetaObject::invokeMethod(panel, "setDifferences", Q_RETURN_ARG(QVariant, differences), Q_ARG(QVariant, QVariant(all))) &&
	      differences.toStringList() == QStringList{setpointPath + QStringLiteral(" = 77")});
	// This device has no Batch: the set offers none, and asking adds nothing.
	// (The lines above are what a Batch reads; a device with one is not in
	// this suite.)
	CHECK(!provider->batchSupported() && !panel->property("setBatch").toBool());
	CHECK(QMetaObject::invokeMethod(panel, "batchDifferences", Q_ARG(QVariant, QVariant(all))) && provider->batchLines().isEmpty());
	// One value written back directly: as saved, nothing differs.
	QSignalSpy finished(provider, &ux::DynamicConfiguratorProvider::watchWriteFinished);
	CHECK(provider->writeWatch(setpoint, QStringLiteral("77")));
	CHECK(await([&] { return finished.count() == 1; }) && finished.last().at(0).toBool());
	CHECK(await([&] { return !provider->watchSetEntry(setpoint).value("differs").toBool() &&
	                         cell(setpoint, QStringLiteral("watchRowStatus")).isEmpty(); }));
	// Stopped: the Saved column goes.
	provider->clearWatchSet();
	CHECK(provider->watchSetName().isEmpty() && provider->watchSetEntry(setpoint).isEmpty());
	CHECK(await([&] { return !visual(root, QStringLiteral("watchColumn_saved")); }));
	object.reset();
	connection.disconnect();
}

// Drags onto the Plot and the Watchlist (LP-1g3): what a Watchlist row and a
// Device tree row carry, and what a drop of them does - a Watchlist row's
// values plot; a Device tree Field plots, read by the Plot itself (RD-1a); a
// group carries every endpoint under it.
void dragOntoPlot()
{
	inspector_qml::TcpDemoServer peer;
	CHECK(peer.listen());
	host::ConnectionSession connection;
	ux::QtConnectionBinding presentation{&connection};
	auto* provider = presentation.createProvider();
	connect(connection, peer);
	provider->setWatchIndividual(true);
	for (const auto& name : {QStringLiteral("Counter"), QStringLiteral("Offset")}) {
		const auto field = endpoint(provider->endpoints(), name);
		CHECK(field.isValid() && provider->addWatchMany({QVariant::fromValue(field)}).value("added").toInt() == 1);
	}
	provider->refreshWatch();
	CHECK(await([&] { return !provider->watchActive() && !provider->watchPending(); }));
	auto* traces = qobject_cast<ux::WatchTraces*>(provider->watchTraces());

	QQmlApplicationEngine engine;
	engine.rootContext()->setContextProperty(QStringLiteral("testProvider"), provider);
	QQmlComponent component(&engine);
	component.setData(R"qml(
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Telemetry.UX
ApplicationWindow {
    width: 1000; height: 600; visible: true
    RowLayout {
        anchors.fill: parent
        EndpointTreePanel { objectName: "testTree"; provider: testProvider; Layout.fillHeight: true; Layout.preferredWidth: 300 }
        WatchlistPanel { objectName: "testWatch"; provider: testProvider; collapsible: false; Layout.fillHeight: true; Layout.preferredWidth: 350 }
        TracePlot { objectName: "testPlot"; provider: testProvider; Layout.fillHeight: true; Layout.fillWidth: true }
    }
}
)qml", QUrl(QStringLiteral("drag-onto-plot.qml")));
	if (!component.isReady())
		std::fprintf(stderr, "%s\n", qPrintable(component.errorString()));
	CHECK(component.isReady());
	std::unique_ptr<QObject> object(component.create());
	auto* window = qobject_cast<QQuickWindow*>(object.get());
	CHECK(window && QTest::qWaitForWindowExposed(window));
	auto* tree = window->findChild<QQuickItem*>(QStringLiteral("testTree"));
	auto* watch = window->findChild<QQuickItem*>(QStringLiteral("testWatch"));
	auto* plot = window->findChild<QQuickItem*>(QStringLiteral("testPlot"));
	CHECK(tree && watch && plot);
	const auto call = [](QObject* on, const char* method, const QVariant& argument) {
		QVariant out;
		CHECK(QMetaObject::invokeMethod(on, method, Q_RETURN_ARG(QVariant, out), Q_ARG(QVariant, argument)));
		return out;
	};
	// A Watchlist row carries its value's path; dropped on the Plot, it plots.
	const auto first = provider->watchlist()->index(0, 0).data(ux::WatchlistModel::NameRole).toString();
	const auto carried = call(watch, "dragPaths", 0).toStringList();
	CHECK(carried == QStringList{first});
	CHECK(call(plot, "dropPaths", QVariantMap{{"from", "watchlist"}, {"paths", carried}}).toBool() &&
	      traces->plotted() == QStringList{first});
	// Dropped again: said, nothing added twice.
	CHECK(!call(plot, "dropPaths", QVariantMap{{"from", "watchlist"}, {"paths", carried}}).toBool() &&
	      plot->property("notice").toString() == QStringLiteral("%1 is on the Plot already.").arg(first));
	// A Device tree Field not in the Watchlist: its row carries its path, and
	// dropped on the Plot it plots, read by the Plot itself (RD-1a) - the
	// Watchlist keeps its rows.
	const auto mode = endpoint(provider->endpoints(), QStringLiteral("Mode"));
	CHECK(mode.isValid());
	const auto modePaths = pathsUnder(provider->endpoints(), mode);
	CHECK(modePaths.size() == 1 && modePaths.first().endsWith(QStringLiteral("/Mode")));
	const int before = provider->watchCount();
	CHECK(call(plot, "dropPaths", QVariantMap{{"from", "device"}, {"paths", modePaths}}).toBool());
	CHECK(provider->watchCount() == before && traces->isPlotted(modePaths.first()) && provider->plotReadCount() == 1);
	// Its chip's menu takes it into the Watchlist in one step, which then reads it.
	auto* chipMenu = plot->findChild<QObject*>(QStringLiteral("plotChipMenu"));
	auto* watchItem = chipMenu ? chipMenu->findChild<QObject*>(QStringLiteral("plotChipWatch")) : nullptr;
	CHECK(chipMenu && watchItem && QMetaObject::invokeMethod(chipMenu, "openFor", Q_ARG(QVariant, modePaths.first())));
	CHECK(await([&] { return chipMenu->property("opened").toBool(); }));
	CHECK(watchItem->property("visible").toBool() && watchItem->property("enabled").toBool() &&
	      watchItem->property("text").toString() == QStringLiteral("Add to the Watchlist"));
	CHECK(QMetaObject::invokeMethod(watchItem, "triggered"));
	CHECK(provider->watchCount() == before + 1 && provider->plotReadCount() == 0);
	CHECK(!watchItem->property("enabled").toBool() && watchItem->property("text").toString() == QStringLiteral("In the Watchlist"));
	CHECK(QMetaObject::invokeMethod(chipMenu, "close"));
	// A group carries every endpoint under it, in the tree's order.
	const auto group = mode.parent();
	const auto groupPaths = pathsUnder(provider->endpoints(), group);
	CHECK(groupPaths.size() > 1 && groupPaths.contains(modePaths.first()));
	// Dropped on the Watchlist, Device tree paths join it; its own rows do not.
	const auto voltage = endpoint(provider->endpoints(), QStringLiteral("Voltage"));
	const auto voltagePaths = pathsUnder(provider->endpoints(), voltage);
	CHECK(voltagePaths.size() == 1);
	// measure.Voltage is a Field of three values: all three join.
	const int beforeDrop = provider->watchCount();
	CHECK(call(watch, "dropPaths", QVariantMap{{"from", "device"}, {"paths", voltagePaths}}).toBool() &&
	      provider->watchCount() == beforeDrop + 3);
	CHECK(!call(watch, "dropPaths", QVariantMap{{"from", "watchlist"}, {"paths", carried}}).toBool());
	// Rows are dragged with the mouse: the lists no longer scroll by it.
	CHECK(control(window->contentItem(), QStringLiteral("watchlistView"))->property("acceptedButtons").toInt() == int(Qt::NoButton));
	object.reset();
	connection.disconnect();
}

// RD-1a (the client's doc/SHARED_READING.md): the Plot reads the values it
// draws that the Watchlist does not hold. With an empty Watchlist, Read and
// Start read them; a value taken into the Watchlist leaves the Plot's own
// rows (one reader, never both), taken out again while plotted it comes
// back; unplotted it goes, and Undo of the "+ Value" is the Plot's step alone.
void plotOwnCurves()
{
	inspector_qml::TcpDemoServer peer;
	CHECK(peer.listen());
	host::ConnectionSession connection;
	ux::QtConnectionBinding presentation{&connection};
	auto* provider = presentation.createProvider();
	ux::UndoHistory history;
	provider->setHistory(&history);
	connect(connection, peer);
	auto* traces = qobject_cast<ux::WatchTraces*>(provider->watchTraces());
	CHECK(traces && provider->watchCount() == 0 && provider->plotReadCount() == 0 && !provider->watchReadable());
	const auto voltage = QStringLiteral("measure/Voltage.Ua");
	const auto revision = provider->watchRevision();
	const auto plotted = provider->plotPaths({voltage});
	CHECK(plotted.value("status") == "ok" && plotted.value("added").toInt() == 1 && traces->isPlotted(voltage));
	CHECK(provider->watchCount() == 0 && provider->plotReadCount() == 1 && provider->watchReadable());
	CHECK(history.undoText() == QStringLiteral("Plot measure/Voltage.Ua"));
	// Its rows are the provider's plotReads, and they move watchRevision: the
	// Device tree's previews skip a Field the Plot reads whole.
	CHECK(provider->plotReads() && provider->plotReads()->rowCount() == 1 && provider->watchRevision() != revision);
	// Read once: the value is read for the Plot, and its frame offered to the
	// previews (plotReadCompleted), not as the Watchlist's.
	int plotFrames = 0, watchFrames = 0;
	QObject::connect(provider, &ux::DynamicConfiguratorProvider::plotReadCompleted, provider, [&] { ++plotFrames; });
	QObject::connect(provider, &ux::DynamicConfiguratorProvider::watchCompleted, provider, [&] { ++watchFrames; });
	provider->refreshWatch();
	CHECK(await([&] { return traces->count(voltage) >= 1 && !provider->watchActive() && !provider->watchPending(); }));
	CHECK(plotFrames >= 1 && watchFrames == 0);
	// Start: read again and again, with no Watchlist row; Stop ends it. The
	// Watchlist itself reads nothing, and says so.
	provider->startWatch();
	CHECK(provider->watchActive() && !provider->watchlistActive() && !provider->watchlistPending());
	const auto had = traces->count(voltage);
	bool plotAlone = true;
	CHECK(await([&] {
		plotAlone = plotAlone && !provider->watchlistActive() && !provider->watchlistPending();
		return traces->count(voltage) >= had + 2;
	}));
	CHECK(plotAlone);
	provider->stopWatch();
	CHECK(await([&] { return !provider->watchActive() && !provider->watchPending(); }));
	// Into the Watchlist: the Watchlist reads it, the Plot no longer does.
	CHECK(provider->addWatchPaths({voltage}).value("added").toInt() == 1);
	CHECK(provider->watchCount() == 1 && provider->plotReadCount() == 0);
	provider->startWatch();
	CHECK(provider->watchlistActive() && provider->watchlistPending());
	provider->stopWatch();
	CHECK(await([&] { return !provider->watchlistActive() && !provider->watchPending(); }));
	// Out of it while plotted: the Plot reads it again.
	provider->removeWatch(0);
	CHECK(provider->watchCount() == 0 && provider->plotReadCount() == 1);
	// Unplotted: nothing left for the Plot to read; Undo plots it again.
	traces->unplot(voltage);
	CHECK(!traces->isPlotted(voltage) && provider->plotReadCount() == 0);
	CHECK(history.undo() && traces->isPlotted(voltage) && provider->plotReadCount() == 1);
	// A whole Field on this device, which has no ReadMany, is read a Field at
	// a time: the Watchlist's Individual choice is the Plot's too.
	const auto offset = QStringLiteral("device/Offset");
	CHECK(provider->plotPaths({offset}).value("added").toInt() == 1 && provider->plotReadCount() == 2);
	provider->setWatchIndividual(true);
	provider->refreshWatch();
	CHECK(await([&] { return traces->count(offset) >= 1 && !provider->watchActive() && !provider->watchPending(); }));
	connection.disconnect();
}

// A push frame as another session's subscription would make it (SUB-2):
// each item its Field's id and value, little-endian as the wire is.
struct PushItem {
	std::uint32_t id = 0;
	std::uint64_t value = 0;
	std::uint16_t width = 8;
};

QByteArray unaskedPush(std::uint32_t pushSession, std::uint32_t sequence, std::initializer_list<PushItem> items)
{
	namespace sw = telemetry::protocol::encoded::subscribe;
	std::size_t body = 2;
	for (const auto& item : items)
		body += 8u + item.width;
	std::vector<std::byte> frame(telemetry::protocol::encoded::headerBytes + body);
	CHECK(sw::writePushHeader(frame, pushSession, sequence, static_cast<std::uint32_t>(body)));
	auto* at = frame.data() + telemetry::protocol::encoded::headerBytes;
	const auto put = [&at](std::uint64_t number, std::size_t bytes) {
		for (std::size_t i = 0; i < bytes; ++i)
			*at++ = std::byte(static_cast<unsigned char>(number >> (8 * i)));
	};
	put(items.size(), 2);
	for (const auto& item : items) {
		put(item.id, 4);
		put(0, 2); // Ok, and the reserved byte
		put(item.width, 2);
		put(item.value, item.width);
	}
	return QByteArray(reinterpret_cast<const char*>(frame.data()), static_cast<qsizetype>(frame.size()));
}

// SUB-2 through the binding: a push no subscription of this connection asked
// for - written by the demo between replies, as another session's would
// come - shows its value on the watched row of a whole Field, marked 3, and
// reaches the Plot for a value the Plot reads itself; a Field neither holds,
// or one the device does not have, is left out. Problems counts such pushes
// until the connection closes.
void unsolicitedPushes()
{
	inspector_qml::TcpDemoServer peer;
	CHECK(peer.listen());
	host::ConnectionSession connection;
	ux::QtConnectionBinding presentation{&connection};
	auto* provider = presentation.createProvider();
	ux::LogModel log;
	ux::ProblemsModel problems(&log);
	ux::SessionProblems watcher(&connection, &problems);
	connect(connection, peer);
	const auto& schema = connection.storage()->schema;
	const auto* counter = schema.findEndpoint("device/Counter");
	const auto* offset = schema.findEndpoint("device/Offset");
	const auto* mode = schema.findEndpoint("device/Mode");
	CHECK(counter && offset && mode);
	auto* traces = qobject_cast<ux::WatchTraces*>(provider->watchTraces());
	CHECK(traces);
	const auto counterPath = QStringLiteral("device/Counter"), offsetPath = QStringLiteral("device/Offset");
	CHECK(provider->addWatchPaths({counterPath}).value("added").toInt() == 1);
	CHECK(provider->plotPaths({offsetPath}).value("added").toInt() == 1 && provider->plotReadCount() == 1);
	auto* rows = provider->watchlist();
	const auto shown = [&] { return rows->data(rows->index(0, 0), ux::WatchlistModel::TextRole).toString(); };
	const auto marked = [&] { return rows->data(rows->index(0, 0), ux::WatchlistModel::PushedRole).toInt(); };
	std::vector<ux::WatchFrame> frames, plotFrames;
	QObject::connect(provider, &ux::DynamicConfiguratorProvider::watchCompleted, provider,
	                 [&](const ux::WatchFrame& frame) { frames.push_back(frame); });
	QObject::connect(provider, &ux::DynamicConfiguratorProvider::plotReadCompleted, provider,
	                 [&](const ux::WatchFrame& frame) { plotFrames.push_back(frame); });
	// Not polling: counted, not shown.
	CHECK(peer.sendUnprompted(unaskedPush(77, 1, {{counter->id, 4242}})));
	CHECK(await([&] { return connection.unsolicitedPushes() == 1; }));
	CHECK(await([&] { return problems.has(QStringLiteral("session.unsolicited")); }));
	CHECK(problems.warningCount() == 1 &&
	      problems.data(problems.index(0), ux::ProblemsModel::TextRole).toString() ==
	          QStringLiteral("The device sent values without a subscription (1 push)."));
	CHECK(shown() != QStringLiteral("4242") && marked() == 0);
	// Polling, slowly enough that no read comes between the push and the
	// check; a Field at a time, as this demo has no ReadMany.
	provider->setWatchIndividual(true);
	provider->setWatchIntervalMs(60000);
	provider->startWatch();
	const bool started = await([&] {
		return !frames.empty() && !plotFrames.empty() && !provider->watchPending();
	});
	if (!started)
		std::fprintf(stderr, "Unsolicited start: frames=%zu plot=%zu active=%d pending=%d status=%s plotReads=%d\n",
		             frames.size(), plotFrames.size(), int(provider->watchActive()), int(provider->watchPending()),
		             qPrintable(provider->watchStatus()), provider->plotReadCount());
	CHECK(started);
	CHECK(shown() == QStringLiteral("18446744073709551615") && marked() == 0);
	const auto watchBefore = frames.size(), plotBefore = plotFrames.size();
	CHECK(peer.sendUnprompted(unaskedPush(77, 2, {{counter->id, 4242}, {offset->id, std::uint64_t(-5)},
	                                              {mode->id, 1, 1}, {60000, 9, 4}})));
	CHECK(await([&] { return shown() == QStringLiteral("4242"); }));
	CHECK(marked() == 3 && provider->watchPace().value("unsolicited").toInt() == 1);
	CHECK(frames.size() == watchBefore + 1 && frames.back().pushed && frames.back().unsolicited &&
	      frames.back().count == 1 && frames.back().rows[0].id == counter->id);
	CHECK(await([&] { return plotFrames.size() == plotBefore + 1; }));
	CHECK(plotFrames.back().unsolicited && plotFrames.back().count == 1 && plotFrames.back().rows[0].id == offset->id);
	CHECK(await([&] { return traces->latest(offsetPath).toLongLong() == -5; }));
	CHECK(await([&] {
		return problems.data(problems.index(0), ux::ProblemsModel::TextRole).toString() ==
		       QStringLiteral("The device sent values without a subscription (2 pushes).");
	}));
	// Stop: the mark goes; the pushes are still counted.
	provider->stopWatch();
	CHECK(await([&] { return !provider->watchActive() && !provider->watchPending(); }));
	CHECK(marked() == 0);
	// A closed connection takes the problem with it, and a new one counts again.
	connection.disconnect();
	CHECK(await([&] { return !problems.has(QStringLiteral("session.unsolicited")); }));
	connect(connection, peer);
	CHECK(connection.unsolicitedPushes() == 0 && !problems.has(QStringLiteral("session.unsolicited")));
	connection.disconnect();
}

void presentationPanels()
{
	inspector_qml::TcpDemoServer peer;
	peer.setWritableDemo(true);
	CHECK(peer.listen());
	host::ConnectionSession connection;
	ux::QtConnectionBinding presentation{&connection};
	auto* first = presentation.createProvider();
	auto* second = presentation.createProvider();
	ux::UndoHistory history;
	second->setHistory(&history);
	// Before any device the formats wait for the rows, and a reset and its
	// Undo work on them all the same (WL-3b).
	CHECK(second->setWatchRowFormats({{QStringLiteral("device/Config.Gain"), QStringLiteral("hex")}}));
	CHECK(second->resetWatchFormats().value("status") == "ok" && second->watchRowFormats().isEmpty());
	CHECK(history.undo() && second->watchRowFormats().size() == 1);
	CHECK(second->setWatchRowFormats({}) && history.redo() && second->watchRowFormats().isEmpty());
	connect(connection, peer);
	const auto fingerprint = QStringLiteral("0x%1").arg(connection.storage()->schema.fingerprint(),
	                                                    16, 16, QLatin1Char('0'));
	const QJsonArray entries{QJsonObject{{"category", 1},
	                                     {"id", 0},
	                                     {"role", "value"},
	                                     {"path", QJsonArray{}},
	                                     {"label", "Settings"},
	                                     {"help", "Plain device settings"}},
	                         QJsonObject{{"category", 1},
	                                     {"id", 0},
	                                     {"role", "value"},
	                                     {"path", QJsonArray{"Counter"}},
	                                     {"label", "Exact counter"},
	                                     {"unit", "ticks"}}};
	const auto document = [&](const QString& identity) {
		return QJsonDocument(QJsonObject{{"format", "telemetry-presentation"},
		                                 {"version", 1},
		                                 {"fingerprint", identity},
		                                 {"entries", entries}})
		    .toJson(QJsonDocument::Compact);
	};
	const auto metadata = document(fingerprint);
	auto input = metadata;
	const auto requests = peer.requests();
	CHECK(presentation.setPresentation(input));
	input.fill('x'); // The adapter owns its validated copy.
	CHECK(presentation.presentationProblem().isEmpty());
	CHECK(peer.requests() == requests && peer.fieldReads() == 0);
	CHECK(connection.workbench()->pending() == 0);
	CHECK(first->selection().isEmpty() && second->selection().isEmpty());
	CHECK(endpoint(first->endpoints(), QStringLiteral("Settings")).isValid());
	CHECK(endpoint(second->endpoints(), QStringLiteral("Settings")).isValid());
	auto* future = presentation.createProvider();
	CHECK(endpoint(future->endpoints(), QStringLiteral("Settings")).isValid());
	CHECK(peer.requests() == requests && connection.workbench()->pending() == 0);
	for (auto* provider : {first, second, future}) {
		CHECK(
		    provider->selectEndpoint(endpoint(provider->endpoints(), QStringLiteral("Settings"))));
		CHECK(provider->selection().contains(QStringLiteral("Config")));
		CHECK(provider->refresh());
	}
	CHECK(connection.workbench()->pending() == 3);
	CHECK(await([&] {
		return !first->busy() && !second->busy() && !future->busy();
	}));
	CHECK(peer.fieldReads() == 3);
	for (auto* provider : {first, second, future}) {
		const auto counter = member(provider->values(), QStringLiteral("Exact counter"));
		CHECK(counter.isValid());
		CHECK(provider->values()->data(counter, ux::ValueModel::ValueRole) ==
		      QStringLiteral("18446744073709551615 ticks"));
	}
	const auto completedRequests = peer.requests();
	CHECK(!presentation.setPresentation("{"));
	CHECK(!presentation.presentationProblem().isEmpty());
	CHECK(endpoint(first->endpoints(), QStringLiteral("Settings")).isValid());
	CHECK(first->values()->data(member(first->values(), QStringLiteral("Exact counter")),
	                            ux::ValueModel::ValueRole) ==
	      QStringLiteral("18446744073709551615 ticks"));
	delete second;
	second = presentation.createProvider();
	CHECK(endpoint(second->endpoints(), QStringLiteral("Settings")).isValid());
	CHECK(second->selection().isEmpty() && second->values()->rowCount() == 0);
	const auto wrongFingerprint = fingerprint == QStringLiteral("0x0000000000000000")
	                                  ? QStringLiteral("0x0000000000000001")
	                                  : QStringLiteral("0x0000000000000000");
	CHECK(presentation.setPresentation(document(wrongFingerprint)));
	for (auto* provider : {first, second, future}) {
		CHECK(endpoint(provider->endpoints(), QStringLiteral("Config")).isValid());
		CHECK(!endpoint(provider->endpoints(), QStringLiteral("Settings")).isValid());
	}
	CHECK(first->values()->data(member(first->values(), QStringLiteral("Counter")),
	                            ux::ValueModel::ValueRole) ==
	      QStringLiteral("18446744073709551615"));
	CHECK(presentation.setPresentation(metadata));
	CHECK(presentation.presentationProblem().isEmpty());
	CHECK(peer.requests() == completedRequests && peer.fieldReads() == 3);
	CHECK(connection.workbench()->pending() == 0);
	connection.disconnect();
	// What Details showed stays, as last read; nothing can be sent (DE-5).
	CHECK(!first->connected() && first->detailsRetained() && !first->canRefresh() && !first->canApply());
	CHECK(first->values()->data(member(first->values(), QStringLiteral("Exact counter")), ux::ValueModel::ValueRole) ==
	          QStringLiteral("18446744073709551615 ticks") &&
	      first->values()->property("stale").toBool());
	CHECK(second->values()->rowCount() == 0 && !second->detailsRetained());
	// The replacement schema reuses Field ID 0 for Voltage. Retained hints for
	// Config must stay inactive before and after that fresh admission.
	peer.setWritableDemo(false);
	connect(connection, peer);
	CHECK(connection.storage()->schema.fingerprint() !=
	      fingerprint.mid(2).toULongLong(nullptr, 16));
	for (auto* provider : {first, second, future}) {
		CHECK(provider->connected() && provider->selection().isEmpty());
		CHECK(endpoint(provider->endpoints(), QStringLiteral("Voltage")).isValid());
		CHECK(!endpoint(provider->endpoints(), QStringLiteral("Settings")).isValid());
		CHECK(provider->values()->rowCount() == 0);
	}
	CHECK(peer.fieldReads() == 3 && connection.workbench()->pending() == 0);
	CHECK(peer.nativeWrites() == 0 && peer.nativeCommands() == 0 && peer.nativeServices() == 0);
	connection.disconnect();
	peer.setWritableDemo(true);
	connect(connection, peer);
	for (auto* provider : {first, second, future})
		CHECK(endpoint(provider->endpoints(), QStringLiteral("Settings")).isValid());
	CHECK(peer.fieldReads() == 3 && connection.workbench()->pending() == 0);
	const auto finalRequests = peer.requests();
	CHECK(presentation.setPresentation({}));
	for (auto* provider : {first, second, future})
		CHECK(endpoint(provider->endpoints(), QStringLiteral("Config")).isValid());
	CHECK(peer.requests() == finalRequests && peer.fieldReads() == 3);
	CHECK(peer.nativeWrites() == 0 && peer.nativeCommands() == 0 && peer.nativeServices() == 0);
}

void disconnectedPanels()
{
	inspector_qml::TcpDemoServer peer;
	peer.setWritableDemo(true);
	CHECK(peer.listen());
	host::ConnectionSession connection;
	ux::QtConnectionBinding presentation{&connection};
	presentation.setMutationsAllowed(true);
	auto* provider = presentation.createProvider();
	connect(connection, peer);
	provider->setAllowMutations(true);
	readConfig(*provider);
	CHECK(provider->beginEdit());
	CHECK(provider->setScalarText(member(provider->values(), QStringLiteral("Gain")), QStringLiteral("2")));
	CHECK(provider->apply() && await([&] { return !provider->busy(); }));
	CHECK(!provider->writeOutcome().isEmpty());
	CHECK(!provider->writeOutcomeNeedsAttention());
	CHECK(provider->selectEndpoint(endpoint(provider->endpoints(), QStringLiteral("Execute"))));
	CHECK(provider->executeCommand() && await([&] { return !provider->busy(); }));
	CHECK(!provider->commandOutcome().isEmpty());
	CHECK(!provider->commandOutcomeNeedsAttention());
	CHECK(provider->selectEndpoint(endpoint(provider->endpoints(), QStringLiteral("Transform"))));
	CHECK(provider->callService() && await([&] { return !provider->busy(); }));
	CHECK(!provider->serviceOutcome().isEmpty());
	CHECK(!provider->serviceOutcomeNeedsAttention());
	CHECK(provider->selectEndpoint(endpoint(provider->endpoints(), QStringLiteral("Config"))));
	QQmlEngine engine;
	engine.rootContext()->setContextProperty(QStringLiteral("testProvider"), provider);
	QQmlComponent component(&engine);
	component.setData(R"qml(
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Telemetry.UX
ApplicationWindow {
    width: 960; height: 600; visible: true
    RowLayout {
        anchors.fill: parent
        FieldEditor { objectName: "fieldPanel"; Layout.fillWidth: true; Layout.fillHeight: true; provider: testProvider }
        CommandPanel { objectName: "commandPanel"; Layout.fillWidth: true; Layout.fillHeight: true; provider: testProvider }
        ServicePanel { objectName: "servicePanel"; Layout.fillWidth: true; Layout.fillHeight: true; provider: testProvider }
    }
}
)qml", QUrl(QStringLiteral("retained-outcomes.qml")));
	CHECK(component.isReady());
	std::unique_ptr<QObject> object(component.create());
	auto* window = qobject_cast<QQuickWindow*>(object.get());
	CHECK(window && QTest::qWaitForWindowExposed(window));
	// Each panel's outcome is on its status line (family spec C), under the
	// header: the Field's write while Config shows, nothing for the others.
	auto* fieldPanel = window->findChild<QQuickItem*>(QStringLiteral("fieldPanel"));
	auto* commandPanel = window->findChild<QQuickItem*>(QStringLiteral("commandPanel"));
	auto* servicePanel = window->findChild<QQuickItem*>(QStringLiteral("servicePanel"));
	CHECK(fieldPanel && commandPanel && servicePanel);
	const auto statusOf = [](QQuickItem* panel) {
		auto* line = visual(panel, QStringLiteral("endpointStatusLine"));
		return line ? line->property("text").toString() : QString{};
	};
	// The panel reads the Field it shows (changes are allowed), so its line
	// says that read, the newest of the Field's actions.
	CHECK(await([&] { return statusOf(fieldPanel).startsWith(QStringLiteral("Read ")); }));
	CHECK(statusOf(commandPanel).isEmpty() && statusOf(servicePanel).isEmpty());
	const auto writes = peer.nativeWrites(), commands = peer.nativeCommands(), services = peer.nativeServices();
	connection.disconnect();
	CHECK(!provider->writeOutcomeNeedsAttention() && !provider->commandOutcomeNeedsAttention() &&
	      !provider->serviceOutcomeNeedsAttention());
	// After the drop the Field stays in its panel, as last read, and the line
	// says when the connection went; the other panels, with nothing picked,
	// keep their kind's outcome, said as such.
	const QString before = QStringLiteral("Before the connection dropped: ");
	CHECK(await([&] {
		return statusOf(fieldPanel).startsWith(QStringLiteral("Connection dropped ")) &&
		       statusOf(commandPanel).startsWith(before) && statusOf(servicePanel).startsWith(before);
	}));
	CHECK(provider->detailsRetained() && provider->selection().contains(QStringLiteral("Config")));
	CHECK(!visual(window->contentItem(), QStringLiteral("applyButton")) &&
	      !visual(window->contentItem(), QStringLiteral("executeButton")) &&
	      !visual(window->contentItem(), QStringLiteral("callServiceButton")));
	connect(connection, peer);
	CHECK(await([&] { return statusOf(commandPanel).isEmpty() && statusOf(servicePanel).isEmpty(); }));
	CHECK(peer.nativeWrites() == writes && peer.nativeCommands() == commands && peer.nativeServices() == services);
	connection.disconnect();
}

void outcomeAttention()
{
	inspector_qml::TcpDemoServer peer;
	peer.setWritableDemo(true);
	CHECK(peer.listen());
	host::ConnectionSession connection;
	ux::QtConnectionBinding presentation{&connection};
	presentation.setMutationsAllowed(true);
	auto* provider = presentation.createProvider();
	connect(connection, peer);
	provider->setAllowMutations(true);
	CHECK(!provider->writeOutcomeNeedsAttention() && !provider->commandOutcomeNeedsAttention() &&
	      !provider->serviceOutcomeNeedsAttention());
	CHECK(provider->selectEndpoint(endpoint(provider->endpoints(), QStringLiteral("Accept"))));
	CHECK(provider->executeCommand() && !provider->commandOutcomeNeedsAttention());
	CHECK(await([&] { return !provider->busy(); }));
	CHECK(peer.acceptedCommands() == 1 && provider->commandOutcomeNeedsAttention());
	CHECK(provider->selectEndpoint(endpoint(provider->endpoints(), QStringLiteral("Execute"))));
	CHECK(provider->executeCommand() && !provider->commandOutcomeNeedsAttention());
	CHECK(await([&] { return !provider->busy(); }));
	CHECK(peer.executedCommands() == 1 && !provider->commandOutcomeNeedsAttention());
	CHECK(provider->selectEndpoint(endpoint(provider->endpoints(), QStringLiteral("Reject"))));
	CHECK(provider->callService() && !provider->serviceOutcomeNeedsAttention());
	CHECK(await([&] { return !provider->busy(); }));
	CHECK(provider->serviceOutcomeNeedsAttention());
	CHECK(provider->selectEndpoint(endpoint(provider->endpoints(), QStringLiteral("Ping"), {}, 3)));
	QSignalSpy serviceDone(provider, &ux::DynamicConfiguratorProvider::serviceFinished);
	CHECK(provider->callService() && !provider->serviceOutcomeNeedsAttention());
	CHECK(await([&] { return serviceDone.size() == 1 && !provider->busy(); }));
	CHECK(serviceDone.last().at(0).toBool() && !serviceDone.last().at(1).toBool() &&
	      !provider->serviceOutcomeNeedsAttention()); // Successful Void has no response to publish.
	readConfig(*provider);
	CHECK(provider->beginEdit());
	CHECK(provider->setScalarText(member(provider->values(), QStringLiteral("Gain")), QStringLiteral("3.5")));
	CHECK(provider->canApply());
	peer.setNextFieldReadUnavailable();
	QSignalSpy applied(provider, &ux::DynamicConfiguratorProvider::applyFinished);
	CHECK(provider->apply());
	CHECK(!provider->writeOutcomeNeedsAttention());
	CHECK(await([&] { return applied.size() == 1 && !provider->busy(); }));
	CHECK(peer.nativeWrites() == 1 && !applied.last().at(0).toBool() && provider->writeOutcomeNeedsAttention());
	connection.disconnect();
	CHECK(provider->writeOutcomeNeedsAttention() && !provider->commandOutcomeNeedsAttention() &&
	      !provider->serviceOutcomeNeedsAttention());
	connect(connection, peer);
	CHECK(provider->writeOutcomeNeedsAttention() && !provider->commandOutcomeNeedsAttention() &&
	      !provider->serviceOutcomeNeedsAttention());
}

enum class OutcomePhase : std::uint8_t {
	Prepared,
	Executed,
};

void unknownOutcomeAttention(cl::Operation operation, OutcomePhase phase)
{
	const bool service = operation == cl::Operation::Service;
	const bool executed = phase == OutcomePhase::Executed;
	inspector_qml::TcpDemoServer peer;
	peer.setWritableDemo(true);
	CHECK(peer.listen());
	host::ConnectionSession connection;
	ux::QtConnectionBinding presentation{&connection};
	presentation.setMutationsAllowed(true);
	auto* provider = presentation.createProvider();
	connect(connection, peer);
	provider->setAllowMutations(true);
	CHECK(provider->selectEndpoint(endpoint(provider->endpoints(), service ? QStringLiteral("Transform") : QStringLiteral("Execute"))));
	if (executed)
		peer.setDropNextEncodedReply();
	CHECK(service ? provider->callService() : provider->executeCommand());
	CHECK(service ? !provider->serviceOutcomeNeedsAttention() : !provider->commandOutcomeNeedsAttention());
	if (executed) {
		CHECK(await([&] { return service ? peer.nativeServices() == 1 : peer.nativeCommands() == 1; }));
	} else {
		auto* owner = connection.workbench();
		owner->process(connection.storage()->now());
		const auto packet = owner->nextPacket();
		CHECK(bool(packet) && owner->prepareHandoff(packet.session, packet.requestId));
	}
	connection.disconnect();
	CHECK(service ? provider->serviceOutcomeNeedsAttention() : provider->commandOutcomeNeedsAttention());
	const auto mutations = service ? peer.nativeServices() : peer.nativeCommands();
	connect(connection, peer);
	CHECK(service ? provider->serviceOutcomeNeedsAttention() : provider->commandOutcomeNeedsAttention());
	CHECK((service ? peer.nativeServices() : peer.nativeCommands()) == mutations);
}

void phase(const QString& name)
{
	inspector_qml::TcpDemoServer peer;
	peer.setWritableDemo(true);
	CHECK(peer.listen());
	host::ConnectionSession connection;
	ux::QtConnectionBinding presentation{&connection};
	presentation.setMutationsAllowed(true);
	auto* provider = presentation.createProvider();
	QSignalSpy facts(&presentation, &ux::QtConnectionBinding::operationFinished);
	connect(connection, peer);
	readConfig(*provider);
	facts.clear();
	provider->setAllowMutations(true);
	CHECK(provider->beginEdit());
	CHECK(provider->setScalarText(member(provider->values(), QStringLiteral("Gain")),
	                              QStringLiteral("3.5")));
	if (name == QStringLiteral("executed"))
		peer.setDropNextEncodedReply();
	CHECK(provider->apply());
	CHECK(!provider->writeOutcomeNeedsAttention());
	if (name == QStringLiteral("offered") || name == QStringLiteral("prepared")) {
		auto* owner = connection.workbench();
		owner->process(connection.storage()->now());
		const auto packet = owner->nextPacket();
		CHECK(bool(packet));
		if (name == QStringLiteral("prepared"))
			CHECK(owner->prepareHandoff(packet.session, packet.requestId));
	} else if (name == QStringLiteral("executed"))
		CHECK(await([&] {
			return peer.nativeWrites() == 1;
		}));
	connection.disconnect();
	CHECK(provider->writeOutcomeNeedsAttention());
	CHECK(facts.count() == 1);
	const auto fact = facts.last().at(0).toMap();
	const bool possible = name == QStringLiteral("prepared") || name == QStringLiteral("executed");
	CHECK(fact.value(QStringLiteral("status")).toUInt() ==
	      unsigned(possible ? cl::Status::OutcomeUnknown : cl::Status::Cancelled));
	CHECK(connection.recoveryRequired() == possible);
	const auto writes = peer.nativeWrites();
	connect(connection, peer);
	CHECK(!connection.recoveryRequired());
	CHECK(provider->writeOutcomeNeedsAttention());
	CHECK(peer.nativeWrites() == writes && facts.count() == 1);
	std::printf("Qt Session phase=%s status=%u writes=%llu\n", qPrintable(name),
	            fact.value(QStringLiteral("status")).toUInt(),
	            static_cast<unsigned long long>(writes));
}

void removedPanel()
{
	inspector_qml::TcpDemoServer peer;
	peer.setWritableDemo(true);
	CHECK(peer.listen());
	host::ConnectionSession connection;
	auto adapter = std::make_unique<ux::QtConnectionBinding>(&connection);
	adapter->setMutationsAllowed(true);
	auto* provider = adapter->createProvider();
	ux::QtConnectionBinding observer{&connection};
	QSignalSpy facts(&observer, &ux::QtConnectionBinding::operationFinished);
	connect(connection, peer);
	readConfig(*provider);
	facts.clear();
	provider->setAllowMutations(true);
	CHECK(provider->beginEdit());
	CHECK(provider->setScalarText(member(provider->values(), QStringLiteral("Gain")),
	                              QStringLiteral("2")));
	CHECK(provider->apply());
	adapter.reset();
	CHECK(await([&] {
		return facts.count() == 1;
	}));
	CHECK(peer.nativeWrites() == 1 && connection.ready());
}

void removeSessionDuringReset()
{
	inspector_qml::TcpDemoServer peer;
	peer.setWritableDemo(true);
	CHECK(peer.listen());
	auto connection = std::make_unique<host::ConnectionSession>();
	ux::QtConnectionBinding presentation{connection.get()};
	presentation.setMutationsAllowed(true);
	auto* provider = presentation.createProvider();
	QSignalSpy facts(&presentation, &ux::QtConnectionBinding::operationFinished);
	connect(*connection, peer);
	readConfig(*provider);
	facts.clear();
	provider->setAllowMutations(true);
	CHECK(provider->beginEdit());
	CHECK(provider->setScalarText(member(provider->values(), QStringLiteral("Gain")),
	                              QStringLiteral("2")));
	CHECK(provider->apply());
	QObject::connect(provider->endpoints(), &QAbstractItemModel::modelReset, &presentation, [&] {
		connection.reset();
	});
	connection->disconnect();
	CHECK(!connection && !provider->connected());
	CHECK(facts.count() == 1);
	CHECK(facts.last().at(0).toMap().value(QStringLiteral("status")).toUInt() ==
	      unsigned(cl::Status::Cancelled));
	CHECK(peer.nativeWrites() == 0);
}

void reentrantAdmission()
{
	inspector_qml::TcpDemoServer peer;
	CHECK(peer.listen());
	std::unique_ptr<host::ConnectionSession> deleted;
	deleted = std::make_unique<host::ConnectionSession>([&](QByteArray bytes) {
		deleted.reset();
		return std::make_shared<host::ConnectionStorage>(std::move(bytes));
	});
	CHECK(deleted->connectTcpReference(QStringLiteral("127.0.0.1"), peer.port()));
	CHECK(await([&] {
		return !deleted;
	}));
	CHECK(await([&] {
		return !peer.hasClient();
	}));
	host::ConnectionSession connection;
	connect(connection, peer);
	bool cancel = true;
	QObject::connect(&connection, &host::ConnectionSession::aboutToRetire, &connection, [&] {
		if (cancel) {
			cancel = false;
			connection.disconnect();
		}
	});
	const auto before = peer.connections();
	CHECK(!connection.connectTcpReference(QStringLiteral("127.0.0.1"), peer.port()));
	CHECK(!connection.ready() && !connection.connecting());
	QCoreApplication::processEvents();
	CHECK(peer.connections() == before);
	connect(connection, peer);
	CHECK(connection.ready());
}

} // namespace
#if defined(__GNUC__)
__attribute__((noinline))
#endif
// The central Undo over a real session (UR-1). Every kind the Watchlist records
// is held to UndoKinds' property: done, undone and redone the same, across a
// disconnect and across a device with another descriptor. Then steps one after
// another, a list changed with no device and found again on one, and a step
// that finds nothing left to change.
void watchUndoKinds()
{
	inspector_qml::TcpDemoServer peer, other;
	peer.setWritableDemo(true);
	CHECK(peer.listen() && other.listen());
	host::ConnectionSession connection;
	ux::QtConnectionBinding presentation{&connection};
	auto* provider = presentation.createProvider();
	ux::UndoHistory history;
	// A clock of the check's own, a step apart: no two steps merge by time.
	qint64 now = 0;
	history.setClock([&now] { return now += 5000; });
	provider->setHistory(&history);
	auto* list = provider->watchlist();
	const auto bound = [list](int row) {
		return list->index(row, 0).data(ux::WatchlistModel::WatchKeyRole).toULongLong() < (quint64{1} << 52);
	};
	const auto allBound = [&] {
		for (int row = 0; row < list->rowCount(); ++row)
			if (!bound(row))
				return false;
		return true;
	};
	bool onPeer = false;
	const auto attach = [&](inspector_qml::TcpDemoServer& device) {
		if (connection.ready())
			connection.disconnect();
		CHECK(await([&] { return !provider->connected(); }));
		connect(connection, device);
		onPeer = &device == &peer;
		CHECK(await([&] { return provider->connected(); }));
	};
	// Rows by path in order, each with its own format and whether a device
	// holds it; the formats besides.
	const auto rows = [&] {
		QStringList all;
		for (int row = 0; row < list->rowCount(); ++row) {
			const auto index = list->index(row, 0);
			all << index.data(ux::WatchlistModel::NameRole).toString() + QLatin1Char('=') +
			           index.data(ux::WatchlistModel::FormatRole).toString() + (bound(row) ? QString{} : QStringLiteral(" kept"));
		}
		return QVariant(all);
	};
	const auto formats = [&] {
		return QVariant(QVariantMap{{QStringLiteral("format"), provider->watchFormat()},
		                            {QStringLiteral("rows"), provider->watchRowFormats()}});
	};
	const auto limits = [&] { return QVariant(provider->watchLimits()); };
	// The start of every case: three rows on the writable demo, one with a
	// format of its own, and no step.
	const auto start = [&] {
		if (!onPeer || !connection.ready())
			attach(peer);
		provider->clearWatch();
		provider->setWatchFormat(QStringLiteral("original"));
		CHECK(provider->setWatchRowFormats({}) && provider->restoreWatchLimits({}));
		CHECK(provider->addWatchPaths({QStringLiteral("scaling/Value_0"), QStringLiteral("device/Config.Gain"),
		                               QStringLiteral("scaling/Value_1")})
		          .value("added")
		          .toInt() == 3);
		CHECK(provider->setWatchRowFormat({1}, QStringLiteral("hex")));
		CHECK(await([&] { return allBound(); }));
		history.clear();
	};
	const auto away = [&] {
		connection.disconnect();
		CHECK(await([&] { return !provider->connected() && (list->rowCount() == 0 || !bound(0)); }));
	};
	const auto back = [&] {
		attach(peer);
		CHECK(await([&] { return allBound(); }));
	};
	const auto elsewhere = [&] { attach(other); };
	const auto tick = [&](const char* name) {
		return provider->setWatchMany({QVariant::fromValue(endpoint(provider->endpoints(), QString::fromLatin1(name)))}, true);
	};
	const auto done = [](const QString& outcome, const QString&) { return outcome == QStringLiteral("done"); };
	const auto missing = [](const QString& outcome, const QString& note) {
		return outcome == QStringLiteral("partial") && note.contains(QStringLiteral("not on this device"));
	};
	std::vector<undo_kinds::Case> cases;
	const auto rowsCase = [&](const char* name, std::function<void()> act,
	                          std::function<bool(const QString&, const QString&)> judge) {
		cases.push_back({QStringLiteral("watch.rows"), QString::fromLatin1(name), &history, start, std::move(act), rows,
		                 away, back, elsewhere, judge});
	};
	const auto formatCase = [&](const char* name, std::function<void()> act) {
		cases.push_back({QStringLiteral("watch.format"), QString::fromLatin1(name), &history, start, std::move(act),
		                 formats, away, back, elsewhere, done});
	};
	rowsCase("tick a Field", [&] { CHECK(tick("Value_2").value("changed").toInt() == 1); }, done);
	rowsCase("untick a Field", [&] {
		CHECK(provider->setWatchMany({QVariant::fromValue(endpoint(provider->endpoints(), QStringLiteral("Value_0")))}, false)
		          .value("changed").toInt() == 1);
	}, missing);
	rowsCase("add paths", [&] {
		CHECK(provider->addWatchPaths({QStringLiteral("device/Setpoint"), QStringLiteral("device/Nope")}).value("added").toInt() == 1);
	}, done);
	rowsCase("remove rows", [&] { CHECK(provider->removeWatchRows({0, 1}).value("changed").toInt() == 2); }, missing);
	rowsCase("remove one row", [&] { provider->removeWatch(1); }, missing);
	rowsCase("clear", [&] { provider->clearWatch(); }, missing);
	formatCase("choose the Watchlist's format", [&] { CHECK(provider->chooseWatchFormat(QStringLiteral("hex"))); });
	formatCase("a row's own format", [&] { CHECK(provider->setWatchRowFormat({0, 2}, QStringLiteral("dec"))); });
	formatCase("reset the formats", [&] { CHECK(provider->resetWatchFormats().value("status") == "ok"); });
	// Limits are kept by path: the device gone or changed takes nothing from them.
	cases.push_back({QStringLiteral("watch.limits"), QStringLiteral("set two values' limits"), &history, start, [&] {
		                 CHECK(provider->setWatchLimits({0, 2}, 0.0, 10.0).value("status") == "ok");
	                 }, limits, away, back, elsewhere, done});
	const auto report = undo_kinds::run(QStringLiteral("qt_connection"), cases);
	CHECK(report.cases == 10 && report.disconnects == 10 && report.descriptors == 10);
	std::printf("Qt Session UndoKinds cases=%d disconnects=%d descriptors=%d\n", report.cases, report.disconnects,
	            report.descriptors);

	// Steps one after another: undone last first, redone in order.
	start();
	const auto first = rows();
	CHECK(tick("Value_3").value("changed").toInt() == 1);
	const auto second = rows();
	CHECK(provider->removeWatchRows({0}).value("changed").toInt() == 1);
	const auto third = rows();
	CHECK(provider->setWatchRowFormat({0}, QStringLiteral("dec")));
	const auto fourth = formats();
	CHECK(history.count() == 3 && history.undoText() == QStringLiteral("Show device/Config.Gain in decimal"));
	CHECK(history.undo() && history.undo() && rows() == second && history.undo() && rows() == first);
	CHECK(!history.canUndo() && history.redo() && history.redo() && rows() == third && history.redo() &&
	      formats() == fourth && !history.canRedo());

	// Changed with no device, and found again on one: removed while the
	// device is away, put back while it still is - kept by their paths -
	// then read on the device once it is back.
	start();
	const auto before = rows();
	away();
	CHECK(provider->removeWatchRows({0, 2}).value("changed").toInt() == 2 && provider->watchCount() == 1);
	CHECK(history.undoText() == QStringLiteral("Remove 2 values from the Watchlist"));
	QString said;
	QObject observer;
	QObject::connect(&history, &ux::UndoHistory::done, &observer,
	                 [&](int, const QString& text, bool undone, const QString& note, const QString& outcome) {
		                 said = history.sentence(text, undone, note, outcome);
	                 });
	CHECK(history.undo() && provider->watchCount() == 3 && said == QStringLiteral("Undone: Remove 2 values from the Watchlist"));
	CHECK(list->index(0, 0).data(ux::WatchlistModel::StatusRole).toString().isEmpty() && !bound(0));
	back();
	CHECK(rows() == before);
	// Removed with no device and put back once it is there: found at once.
	away();
	CHECK(provider->removeWatchRows({1}).value("changed").toInt() == 1);
	back();
	CHECK(history.undo() && rows() == before);
	// On another device the rows it lacks come back as rows that say so.
	CHECK(provider->removeWatchRows({0, 1}).value("changed").toInt() == 2);
	elsewhere();
	CHECK(history.undo() && provider->watchCount() == 3);
	CHECK(said == QStringLiteral("Undone: Remove 2 values from the Watchlist. 2 values are not on this device; "
	                             "they are back as missing rows."));
	CHECK(list->index(0, 0).data(ux::WatchlistModel::StatusRole).toString() == QStringLiteral("Missing"));
	back();
	CHECK(rows() == before);

	// A step that finds nothing left to change is skipped and goes - one
	// press, one step - and says why; one that finds some of it does what it
	// can. A restore records nothing, so it is what changes the list here.
	start();
	CHECK(tick("Value_4").value("changed").toInt() == 1);
	CHECK(provider->restoreWatchBindings({}).value("status") == "ok" && provider->watchCount() == 0);
	CHECK(history.count() == 1 && history.undo() && history.count() == 0 && !history.canRedo());
	CHECK(said == QStringLiteral("Skipped: Add scaling/Value_4 to the Watchlist; scaling/Value_4 is no longer in the Watchlist."));
	start();
	CHECK(provider->removeWatchRows({0, 2}).value("changed").toInt() == 2);
	CHECK(provider->addWatchBindings({QVariantMap{{"group", "scaling"}, {"name", "Value_0"}}}).value("added").toInt() == 1);
	CHECK(history.undo() && provider->watchCount() == 3 && history.count() == 1);
	CHECK(said == QStringLiteral("Undone: Remove 2 values from the Watchlist. scaling/Value_0 is already watched."));
	// With no history nothing is recorded, and nothing changes for it.
	provider->setHistory(nullptr);
	CHECK(provider->removeWatchRows({0}).value("serial").toInt() == 0 && history.count() == 1);
	provider->setHistory(&history);
	connection.disconnect();
}

static void injectedApplicationLeak()
{
	void* memory = std::malloc(123);
	CHECK(memory);
	std::memset(memory, 0x42, 123);
#if defined(__GNUC__)
	asm volatile("" : : "r"(memory) : "memory");
#endif
}

int main(int argc, char** argv)
{
	QGuiApplication app(argc, argv);
	QQuickStyle::setStyle(QStringLiteral("Basic"));
	// The module's C++ types for the windows made here: UndoRouter, and
	// TraceView for the Plot in dragOntoPlot.
	ux::registerQmlTypes();
	qInstallMessageHandler([](QtMsgType type, const QMessageLogContext&, const QString& text) {
		if (type == QtWarningMsg || type == QtCriticalMsg || type == QtFatalMsg)
			++warnings;
		std::fprintf(stderr, "%s\n", qPrintable(text));
	});
	wakesTheSession();
	twoPanels();
	nativeWatchFrames();
	bulkSessionWatch();
	groupWatchBoxes();
	memberWatchBoxes();
	watchPaths();
	memberRowWrite();
	watchBindings();
	watchKeptAcrossReconnect();
	watchResumesOnSameDevice();
	batchPaths();
	watchChangesWhilePolling();
	watchUndoKinds();
	requestSelectionKeepsWatchlist();
	siblingWriteKeepsPolling();
	watchRowWrite();
	rowWriteKeepsDraft();
	rowWriteCutByDisconnect();
	detailsRefusedApply();
	deviceActionsNotUndone();
	watchRowWriteUnknown();
	watchRowSignedZero();
	watchRowsToPlot();
	watchColumns();
	watchLimits();
	watchParameterSet();
	dragOntoPlot();
	plotOwnCurves();
	unsolicitedPushes();
	checks += dropsAtAnyDepth();
	checks += dropsOnSeveralPlots();
	presentationPanels();
	disconnectedPanels();
	outcomeAttention();
	unknownOutcomeAttention(cl::Operation::Command, OutcomePhase::Prepared);
	unknownOutcomeAttention(cl::Operation::Command, OutcomePhase::Executed);
	unknownOutcomeAttention(cl::Operation::Service, OutcomePhase::Prepared);
	unknownOutcomeAttention(cl::Operation::Service, OutcomePhase::Executed);
	phase(QStringLiteral("queued"));
	phase(QStringLiteral("offered"));
	phase(QStringLiteral("prepared"));
	phase(QStringLiteral("executed"));
	removedPanel();
	removeSessionDuringReset();
	reentrantAdmission();
	CHECK(!warnings);
	if (app.arguments().contains(QStringLiteral("--application-leak-control")))
		injectedApplicationLeak();
	std::printf("Qt owned connection checks=%u warnings=%u panels=2 tcp=1\n", checks, warnings);
}
