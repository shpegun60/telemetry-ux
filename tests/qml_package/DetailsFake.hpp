// A Details facet over values a QML host binds, for a consumer that has only
// the installed headers (UX-4c): the selection, the two tables and the
// outcome sentences, each a property the host sets; the actions are offered
// but do nothing, and every other member is the facet's default. Creatable
// from QML for the check. MIT.
#ifndef TELEMETRY_UX_PACKAGE_DETAILS_FAKE_HPP
#define TELEMETRY_UX_PACKAGE_DETAILS_FAKE_HPP
#pragma once
#include <Telemetry/UX/CallActions.hpp>
#include <Telemetry/UX/EndpointDetails.hpp>
#include <Telemetry/UX/FieldActions.hpp>
#include <QtQml/qqml.h>

class DetailsFake : public telemetry::ux::EndpointDetails {
	Q_OBJECT
	Q_PROPERTY(QString selection READ selection WRITE setSelection NOTIFY changed)
	Q_PROPERTY(QAbstractItemModel* values READ values WRITE setValues NOTIFY changed)
	Q_PROPERTY(QAbstractItemModel* responses READ responses WRITE setResponses NOTIFY changed)
	Q_PROPERTY(QString serviceResponseEndpoint READ serviceResponseEndpoint WRITE setResponseEndpoint NOTIFY changed)
	Q_PROPERTY(bool connected READ connected WRITE setConnected NOTIFY changed)
	Q_PROPERTY(bool commandSelected READ commandSelected WRITE setCommand NOTIFY changed)
	Q_PROPERTY(bool serviceSelected READ serviceSelected WRITE setService NOTIFY changed)
	Q_PROPERTY(QString writeOutcome WRITE setWrite)
	Q_PROPERTY(QString commandOutcome WRITE setCommandOutcome)
	Q_PROPERTY(QString serviceOutcome WRITE setServiceOutcome)

	class Fields final : public telemetry::ux::FieldActions {
	public:
		bool canRefresh() const override { return false; }
		bool refresh() override { return false; }
		QString outcomeText() const override { return text; }
		QString text;
	};
	class Calls final : public telemetry::ux::CallActions {
	public:
		bool canExecute() const override { return false; }
		bool canCallService() const override { return false; }
		bool executeCommand() override { return false; }
		bool callService() override { return false; }
		QString commandOutcomeText() const override { return command; }
		QString serviceOutcomeText() const override { return service; }
		QString command, service;
	};

public:
	explicit DetailsFake(QObject* parent = nullptr) : EndpointDetails(parent) {}
	QString selection() const override { return selection_; }
	QAbstractItemModel* values() const override { return values_; }
	QAbstractItemModel* responses() const override { return responses_; }
	bool commandSelected() const override { return command_; }
	bool serviceSelected() const override { return service_; }
	QString serviceResponseEndpoint() const override { return responseEndpoint_; }
	bool connected() const override { return connected_; }
	telemetry::ux::FieldActions* fieldActions() const override { return &fields_; }
	telemetry::ux::CallActions* calls() const override { return &calls_; }
	void setSelection(const QString& value) { selection_ = value; Q_EMIT changed(); }
	void setValues(QAbstractItemModel* value) { values_ = value; Q_EMIT changed(); }
	void setResponses(QAbstractItemModel* value) { responses_ = value; Q_EMIT changed(); }
	void setResponseEndpoint(const QString& value) { responseEndpoint_ = value; Q_EMIT changed(); }
	void setConnected(bool value) { connected_ = value; Q_EMIT changed(); }
	void setCommand(bool value) { command_ = value; Q_EMIT changed(); }
	void setService(bool value) { service_ = value; Q_EMIT changed(); }
	void setWrite(const QString& value) { fields_.text = value; Q_EMIT fields_.changed(); }
	void setCommandOutcome(const QString& value) { calls_.command = value; Q_EMIT calls_.changed(); }
	void setServiceOutcome(const QString& value) { calls_.service = value; Q_EMIT calls_.changed(); }
	static void registerQml() { qmlRegisterType<DetailsFake>("Telemetry.Fakes", 1, 0, "FakeEndpointDetails"); }

private:
	QString selection_, responseEndpoint_;
	QAbstractItemModel *values_ = nullptr, *responses_ = nullptr;
	bool connected_ = false, command_ = false, service_ = false;
	mutable Fields fields_;
	mutable Calls calls_;
};
#endif
