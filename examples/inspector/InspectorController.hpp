/*
 * @file InspectorController.hpp
 * @brief Qt owner loop for runtime inspection and explicit Field/Command/Service actions.
 * @author Ruslan Kovtun (shpegun60), codexAi
 * SPDX-License-Identifier: MIT
 */
#ifndef TELEMETRY_EXAMPLES_INSPECTOR_QML_INSPECTOR_CONTROLLER_HPP
#define TELEMETRY_EXAMPLES_INSPECTOR_QML_INSPECTOR_CONTROLLER_HPP
#pragma once

#include "Models.hpp"
#include <Telemetry/UX/DynamicConfiguratorProvider.hpp>
#include "WatchlistModel.hpp"
#include <QtCore/QByteArray>
#include <QtCore/QObject>
#include <QtCore/QTimer>
#include <QtCore/QUrl>
#include <QtCore/QStringList>
#include <QtCore/QSet>
#include <memory>
#include <optional>
#include <utility>

namespace telemetry::integration::qt {
class DeviceTransport;
class ConnectionSession;
} // namespace telemetry::integration::qt

namespace inspector_qml {

class InspectorController;

// The controller's Watchlist as the panel reads it (UX-4d): the rows model,
// polling, the interval and the Read modes, each forwarded to the controller.
// No writes, formats, limits or sets are offered: the controller hands the
// panel none of those, and a list of rows read as the controller reads them.
class InspectorWatch final : public telemetry::ux::WatchValues {
	Q_OBJECT
public:
	explicit InspectorWatch(InspectorController* controller);
	QAbstractItemModel* rows() const override;
	// A plain list, as the inspector always showed its rows.
	QObject* shown() const override { return nullptr; }
	bool connected() const override;
	bool busy() const override;
	bool active() const override;
	int interval() const override;
	void setInterval(int milliseconds) override;
	void start() override;
	void stop() override;
	void refresh() override;
	int count() const override;
	bool pending() const override;
	QString status() const override;
	bool individual() const override;
	void setIndividual(bool individual) override;
	bool readManySupported() const override { return true; }
	// The controller reads between rows one cycle at a time: the list is locked while it polls.
	bool changesWhilePolling() const override { return false; }
	bool canAdd() const override;
	bool addSelection() override;
	QVariantMap removeRows(const QVariantList& rows) override;
	void clear() override;

private:
	InspectorController* controller_;
};

// The controller's Device tree as the panel reads it (UX-4b): the endpoints
// model, the connection state and the selection request, each forwarded to the
// controller, and the model's descriptions (widest type, totals, paths, IDs)
// from its EndpointModel. No previews, drops or declarations are offered, so
// the controller hands the panel none of those facets.
class InspectorTree final : public telemetry::ux::DeviceTree {
	Q_OBJECT
public:
	explicit InspectorTree(InspectorController* controller);
	QAbstractItemModel* endpoints() const override;
	bool connected() const override;
	bool busy() const override;
	bool selectEndpoint(const QModelIndex& index) override;
	QString widestFieldType() const override;
	QString widestShortFieldType() const override;
	int fieldTotal() const override;
	int commandTotal() const override;
	int serviceTotal() const override;
	int deepestGroup() const override;
	QString fingerprint() const override;
	QString pathOf(const QModelIndex& index) const override;
	bool isGroup(const QModelIndex& index) const override;
	QModelIndex indexOfPath(const QString& names) override;
	QModelIndex indexOfGroupPath(const QString& path) override;
	QVariantMap endpoint(const QModelIndex& index) const override;
	QString requestHex(const QModelIndex& index) const override;

private:
	InspectorController* controller_;
	EndpointModel* model_;
};

class InspectorController final : public QObject {

	Q_OBJECT
	Q_PROPERTY(QAbstractItemModel* endpoints READ endpoints CONSTANT)
	// The Device tree facet the panels read (endpoints, selection, descriptions).
	Q_PROPERTY(telemetry::ux::DeviceTree* tree READ tree CONSTANT)
	Q_PROPERTY(QAbstractItemModel* values READ values CONSTANT)
	Q_PROPERTY(QAbstractItemModel* responses READ responses CONSTANT)
	// The selected endpoint as Details shows it (UX-4c): the facets over this controller.
	Q_PROPERTY(telemetry::ux::EndpointDetails* details READ details CONSTANT)
	Q_PROPERTY(bool connected READ connected NOTIFY stateChanged)
	Q_PROPERTY(bool busy READ busy NOTIFY stateChanged)
	Q_PROPERTY(bool canRefresh READ canRefresh NOTIFY stateChanged)
	Q_PROPERTY(QString selection READ selection NOTIFY stateChanged)
	Q_PROPERTY(QString statusText READ statusText NOTIFY stateChanged)
	Q_PROPERTY(QString tcpHost READ tcpHost NOTIFY stateChanged)
	Q_PROPERTY(quint16 tcpPort READ tcpPort NOTIFY stateChanged)
	Q_PROPERTY(bool serialAvailable READ serialAvailable CONSTANT)
	Q_PROPERTY(QString serialPort READ serialPort NOTIFY stateChanged)
	Q_PROPERTY(qint32 serialBaud READ serialBaud NOTIFY stateChanged)
	Q_PROPERTY(bool writesEnabled READ writesEnabled WRITE setWritesEnabled NOTIFY stateChanged)
	Q_PROPERTY(bool writeProfileSupported READ writeProfileSupported NOTIFY stateChanged)
	Q_PROPERTY(bool canEdit READ canEdit NOTIFY stateChanged)
	Q_PROPERTY(bool editing READ editing NOTIFY stateChanged)
	Q_PROPERTY(bool canApply READ canApply NOTIFY stateChanged)
	Q_PROPERTY(QString writeOutcome READ writeOutcome NOTIFY stateChanged)
	Q_PROPERTY(bool commandSelected READ commandSelected NOTIFY stateChanged)
	Q_PROPERTY(bool canExecute READ canExecute NOTIFY stateChanged)
	Q_PROPERTY(QString commandOutcome READ commandOutcome NOTIFY stateChanged)
	Q_PROPERTY(bool serviceSelected READ serviceSelected NOTIFY stateChanged)
	Q_PROPERTY(bool canCallService READ canCallService NOTIFY stateChanged)
	Q_PROPERTY(QString serviceOutcome READ serviceOutcome NOTIFY stateChanged)
	Q_PROPERTY(QString serviceResponseEndpoint READ serviceResponseEndpoint NOTIFY stateChanged)
	Q_PROPERTY(QAbstractItemModel* watchlist READ watchlist CONSTANT)
	Q_PROPERTY(telemetry::ux::WatchValues* watch READ watch CONSTANT)
	Q_PROPERTY(bool watchRunning READ watchRunning NOTIFY stateChanged)
	Q_PROPERTY(bool watchPending READ watchPending NOTIFY stateChanged)
	Q_PROPERTY(bool watchActive READ watchActive NOTIFY stateChanged)
	Q_PROPERTY(bool canAddWatch READ canAddWatch NOTIFY stateChanged)
	Q_PROPERTY(int watchCount READ watchCount NOTIFY stateChanged)
	Q_PROPERTY(QString watchStatus READ watchStatus NOTIFY stateChanged)
	Q_PROPERTY(
	    int watchIntervalMs READ watchIntervalMs WRITE setWatchIntervalMs NOTIFY stateChanged)
	Q_PROPERTY(
	    bool watchIndividual READ watchIndividual WRITE setWatchIndividual NOTIFY stateChanged)
	Q_PROPERTY(bool requireReadMany READ requireReadMany WRITE setRequireReadMany NOTIFY
	               stateChanged)

public:
	explicit InspectorController(QObject* parent = nullptr);
	~InspectorController() override;

	QAbstractItemModel* endpoints() noexcept
	{
		return &endpoints_;
	}
	telemetry::ux::DeviceTree* tree() noexcept
	{
		return tree_;
	}
	telemetry::ux::WatchValues* watch() noexcept
	{
		return watch_;
	}

	QAbstractItemModel* values() noexcept
	{
		return &values_;
	}

	QAbstractItemModel* responses() noexcept
	{
		return &responses_;
	}

	telemetry::ux::EndpointDetails* details() const noexcept
	{
		return details_;
	}

	bool connected() const noexcept
	{
		return connected_;
	}

	bool busy() const noexcept
	{
		return busy_ || connecting_;
	}

	bool canRefresh() const noexcept;

	QString selection() const
	{
		return selection_;
	}

	QString statusText() const
	{
		return status_;
	}

	QString tcpHost() const
	{
		return peerHost_;
	}

	quint16 tcpPort() const noexcept
	{
		return peerPort_;
	}

	bool cleanupPending() const noexcept;

	bool serialAvailable() const noexcept;

	QString serialPort() const
	{
		return serialPort_;
	}

	qint32 serialBaud() const noexcept
	{
		return serialBaud_;
	}

	Q_INVOKABLE QStringList serialPorts() const;
	Q_INVOKABLE bool connectSerial(const QString& port, qint32 baud = 115200);
	void setSerialWriteChunkBytes(int bytes) noexcept;
	Q_INVOKABLE bool connectDemo();
	Q_INVOKABLE bool connectWritableDemo();
	Q_INVOKABLE bool connectReadManyDemo();
	// Explicit larger host profile for application qualification; the shipped
	// no-argument demo retains its original Descriptor.
	bool connectReadManyDemo(bool extended);
	// Each returned provider has independent selection/draft/snapshot and borrows
	// this controller's one owner/FIFO. The controller owns the QObject by default.
	Q_INVOKABLE QObject* createConfigurator();
	Q_INVOKABLE bool connectTcp(const QString& host, quint16 port = 5577);
	Q_INVOKABLE bool loadDescriptor(const QUrl& path);
	Q_INVOKABLE bool openDescriptorPath(const QString& path);
	Q_INVOKABLE bool selectEndpoint(const QModelIndex& index);
	Q_INVOKABLE bool refresh();
	Q_INVOKABLE bool beginEdit();
	Q_INVOKABLE void cancelEdit();
	Q_INVOKABLE bool setScalarText(const QModelIndex& index, const QString& text);
	Q_INVOKABLE bool apply();
	// What Details asks before it sends the one that is picked, as CallActions::question() has it.
	QVariantMap callQuestion() const;
	Q_INVOKABLE bool executeCommand();
	Q_INVOKABLE bool callService();
	void setWritesEnabled(bool enabled);

	bool writesEnabled() const noexcept
	{
		return writesEnabled_;
	}

	bool writeProfileSupported() const noexcept;
	bool canEdit() const noexcept;
	bool editing() const noexcept;
	bool canApply() const noexcept;
	bool commandSelected() const noexcept;
	bool canExecute() const noexcept;
	QString commandOutcome() const;
	bool serviceSelected() const noexcept;
	bool canCallService() const noexcept;
	QString serviceOutcome() const;

	QString serviceResponseEndpoint() const
	{
		return responses_.rowCount() ? serviceOutcomeEndpoint_ : QString{};
	}

	QString writeOutcome() const
	{
		if (writeOutcome_.isEmpty() || writeOutcomeSession_ == 0 ||
		    writeOutcomeSession_ == session_)
			return writeOutcome_;
		return QStringLiteral("Previous session %1 (current session %2) · %3")
		    .arg(writeOutcomeSession_)
		    .arg(session_)
		    .arg(writeOutcome_);
	}

	Q_INVOKABLE void disconnectDevice();

	QAbstractItemModel* watchlist() noexcept
	{
		return &watchlist_;
	}

	bool watchRunning() const noexcept
	{
		return watchRunning_;
	}

	bool watchPending() const noexcept
	{
		return watchPending_;
	}

	// Includes an Individual cycle paused behind a foreground request and the
	// accepted read being drained after Stop. Its row set and mode stay fixed.
	bool watchActive() const noexcept
	{
		return watchRunning_ || watchCycle_ || watchPending_;
	}

	bool canAddWatch() const noexcept;

	int watchCount() const noexcept
	{
		return watchlist_.count();
	}

	QString watchStatus() const
	{
		return watchStatus_;
	}

	int watchIntervalMs() const noexcept
	{
		return watchIntervalMs_;
	}

	bool watchIndividual() const noexcept
	{
		return watchIndividual_;
	}

	// Whether the next UART connection must end in a device that lists
	// read-many.bin. The transport admits a device without it; this is the
	// Inspector's own policy, checked once the Descriptor is read.
	bool requireReadMany() const noexcept
	{
		return requireReadMany_;
	}

	void setWatchIntervalMs(int milliseconds);
	void setWatchIndividual(bool individual);
	void setRequireReadMany(bool required);
	Q_INVOKABLE bool addWatch();
	Q_INVOKABLE bool removeWatch(int row);
	Q_INVOKABLE void clearWatch();
	Q_INVOKABLE bool startWatch();
	Q_INVOKABLE void stopWatch();
	Q_INVOKABLE bool refreshWatch();

	// Host-port controls also let the Qt tests exercise actual asynchronous reads.
	void pump();
	void setReplyDelay(int milliseconds) noexcept;
	void setDropReplies(bool drop) noexcept;
	void setRejectWrites(bool reject) noexcept;
	quint64 demoWriteCount() const noexcept;
	quint64 demoCommandCount() const noexcept;
	quint64 demoExecutedCount() const noexcept;
	quint64 demoAcceptedCount() const noexcept;
	quint64 demoCommandCounter() const noexcept;
	float demoCommandGain() const noexcept;
	quint64 demoServiceCount() const noexcept;
	// Explicit enqueue deadline, including for serial reads; does not add an airtime allowance.
	void setReadTimeout(int milliseconds) noexcept;
	void setTcpWriteChunkBytes(int bytes) noexcept;
	QByteArray demoDescriptor() const;
	Workbench& inspector() noexcept;

Q_SIGNALS:
	void configuratorOperationFinished(QVariantMap facts);
	void stateChanged();
	void readFinished(bool published);
	void applyFinished(bool confirmed);
	void commandFinished(bool executed, bool accepted);
	void serviceFinished(bool operationSucceeded, bool responsePublished);

private:
	telemetry::ux::EndpointDetails* details_ = nullptr;
	struct Completion {
		std::optional<bool> applied;
		std::optional<std::pair<bool, bool>> command;
		std::optional<std::pair<bool, bool>> service;
	};
	struct State;
	std::shared_ptr<State> state_;
	std::shared_ptr<State> retiredState_;
	std::unique_ptr<telemetry::ux::DynamicConfiguratorBinding> dynamicBinding_;
	std::unique_ptr<telemetry::integration::qt::DeviceTransport> transport_;
	std::unique_ptr<telemetry::integration::qt::ConnectionSession> tcpSession_;
	EndpointModel endpoints_;
	InspectorTree* tree_ = nullptr;
	InspectorWatch* watch_ = nullptr;
	ValueModel values_;
	ValueModel responses_;
	WatchlistModel watchlist_;
	QTimer timer_;
	QString selection_, status_ = QStringLiteral("Connect the demo or open a Descriptor file.");
	QString peerHost_ = QStringLiteral("10.50.0.0"), peerAddress_;
	QString retiredPeerHost_, retiredPeerAddress_;
	quint16 peerPort_ = 5577, retiredPeerPort_ = 0;
	QString serialPort_, retiredSerialPort_;
	qint32 serialBaud_ = 115200, retiredSerialBaud_ = 0;
	bool serial_ = false, retiredSerial_ = false;
	int serialWriteChunk_ = 0;
	quint32 session_ = 0;
	quint64 epoch_ = 0;
	int replyDelay_ = 0, readTimeout_ = 3000;
	bool readTimeoutExplicit_ = false;
	int tcpWriteChunk_ = 0;
	bool connecting_ = false;
	bool connected_ = false, busy_ = false, dropReplies_ = false, updating_ = false;
	bool writesEnabled_ = false;
	bool watchRunning_ = false, watchPending_ = false, watchIndividual_ = false;
	bool requireReadMany_ = false, watchCycle_ = false;
	int watchIntervalMs_ = 1000, watchCursor_ = 0;
	quint32 watchDue_ = 0;
	quint64 watchRevision_ = 0;
	QString watchStatus_ = QStringLiteral("Select scalar Fields to watch.");
	QString writeOutcome_;
	quint32 writeOutcomeSession_ = 0;
	QString commandOutcome_, commandOutcomeEndpoint_;
	quint32 commandOutcomeSession_ = 0;
	QString serviceOutcome_, serviceOutcomeEndpoint_;
	quint32 serviceOutcomeSession_ = 0;
	QSet<quintptr> invalidEditors_;
	bool replaceDescriptor(QByteArray bytes, bool demo, bool remote = false,
	                       bool writableDemo = false, bool readManyDemo = false,
	                       bool extendedDemo = false);
	bool submitWatch();
	void retireWatch(bool clear);
	void invalidateSession(State& state);
	bool consumeWatch(State& state);
	Completion retire();
	std::optional<bool> consumeApply(State& state, bool displaySnapshot);
	std::optional<std::pair<bool, bool>> consumeCommand(State& state, bool live);
	std::optional<std::pair<bool, bool>> consumeService(State& state, bool live);
	void notifyState(Completion completion, std::optional<bool> read = {});
	void bindTransportSignals();
	QString filesOnlyText() const;
	void bindCurrentState();
	// A request accepted straight into the TCP session's Workbench, past the
	// session: wake it, since it runs only when it has work.
	void wakeTcpSession();
	void tcpAdmissionChanged();
	void transportFailed(quint64 epoch, QString error);
	void transportDescriptor(quint64 epoch, QByteArray bytes);
};

} // namespace inspector_qml
#endif
