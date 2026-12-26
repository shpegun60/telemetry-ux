// Automatic presentation binding for an owned SDK Qt session. MIT.
#pragma once
#include <Telemetry/UX/DynamicConfiguratorProvider.hpp>
#include <Telemetry/UX/PresentationOverlay.hpp>
#include <Telemetry/UX/WatchSource.hpp>
#include <integration/qt/ConnectionSession.hpp>
#include <QtCore/QPointer>

namespace telemetry::ux {
class ConnectionViews;

// This object adds no client, timer, discovery or transport. The session owns
// one shared view registry, which survives removal of an individual UI adapter
// or panel until accepted native work has drained.
// Those that read the connection without a panel take their turn here (ReadingHost).
class QtConnectionBinding final : public QObject, public ReadingHost {
	Q_OBJECT
	Q_PROPERTY(bool connected READ connected NOTIFY stateChanged)
	Q_PROPERTY(QString problem READ problem NOTIFY stateChanged)
	Q_PROPERTY(QString presentationProblem READ presentationProblem NOTIFY stateChanged)
	Q_PROPERTY(
	    bool mutationsAllowed READ mutationsAllowed WRITE setMutationsAllowed NOTIFY stateChanged)
public:
	explicit QtConnectionBinding(integration::qt::ConnectionSession* session,
	                             QObject* parent = nullptr);
	~QtConnectionBinding() override;
	Q_INVOKABLE telemetry::ux::DynamicConfiguratorProvider* createProvider(QObject* parent = nullptr);
	bool connected() const;
	QString problem() const;
	Q_INVOKABLE bool setPresentation(const QByteArray& json);
	QString presentationProblem() const;
	bool mutationsAllowed() const;
	void setMutationsAllowed(bool allowed);

	integration::qt::ConnectionSession* session() const override;
	void add(ReadingTurn& turn) override;
	void remove(ReadingTurn& turn) override;
	void read(const WatchFrame& frame) override;
	client::Submission write(quint32 field, const QByteArray& value, Written done) override;

Q_SIGNALS:
	void stateChanged();
	void operationFinished(QVariantMap facts);

private:
	friend class TelemetrySession;
	// The program's word on changes, with a device there or without.
	[[nodiscard]] bool programAllows() const;

	QPointer<integration::qt::ConnectionSession> session_;
	QPointer<QObject> views_;
	PresentationOverlay presentation_;
	QString presentationProblem_;
	bool presentationChanging_ = false;
	QList<QPointer<DynamicConfiguratorProvider>> providers_;
};
} // namespace telemetry::ux
