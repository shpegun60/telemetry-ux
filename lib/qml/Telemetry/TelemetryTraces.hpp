/*
 * @file TelemetryTraces.hpp
 * @brief The readings of a plot declared in QML: paths, an interval, each curve's look.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * TelemetryPlot makes its own; a program that lays a TracePlot out itself, with
 * its own controls in the header, gives it these:
 *
 *   TelemetryTraces { id: readings; session: dev; paths: ["measure/Voltage"]; interval: 100 }
 *   TracePlot { traces: readings.traces; curvesFixed: true }
 *
 * They are read by the session's one reader, with no Watchlist behind them and
 * none started; the last ten minutes of each are kept in memory.
 */
#ifndef TELEMETRY_UX_TELEMETRY_TRACES_HPP
#define TELEMETRY_UX_TELEMETRY_TRACES_HPP
#pragma once
#include "SessionElement.hpp"
#include <Telemetry/UX/WatchTraces.hpp>
#include <Telemetry/UX/Status.hpp>
#include <QtCore/QPointer>
#include <QtQml/QQmlListProperty>
#include <memory>

namespace telemetry::ux {
class ValueReader;

// One curve with a look of its own:
//   TelemetryCurve { path: "measure/Current"; color: "#58a6ff"; multiplier: 10 }
class TelemetryCurve : public QObject {
	Q_OBJECT
	QML_ELEMENT
	Q_PROPERTY(QString path READ path WRITE setPath NOTIFY pathChanged)
	// "#rrggbb"; empty for the plot palette's next.
	Q_PROPERTY(QString color READ color WRITE setColor NOTIFY lookChanged)
	// Drawn as multiplier x value + offset, and its chip says so; the readings
	// stay as they were read.
	Q_PROPERTY(double multiplier READ multiplier WRITE setMultiplier NOTIFY lookChanged)
	Q_PROPERTY(double offset READ offset WRITE setOffset NOTIFY lookChanged)
public:
	explicit TelemetryCurve(QObject* parent = nullptr);
	QString path() const;
	void setPath(const QString& path);
	QString color() const;
	void setColor(const QString& color);
	double multiplier() const;
	void setMultiplier(double multiplier);
	double offset() const;
	void setOffset(double offset);

Q_SIGNALS:
	void pathChanged();
	void lookChanged();

private:
	QString path_, color_;
	double multiplier_ = 1, offset_ = 0;
};

class TelemetryTraces : public SessionElement {
	Q_OBJECT
	QML_ELEMENT
	Q_CLASSINFO("DefaultProperty", "curves")
	// The short way, each in the palette's next colour; before the curves.
	Q_PROPERTY(QStringList paths READ paths WRITE setPaths NOTIFY pathsChanged)
	Q_PROPERTY(QQmlListProperty<telemetry::ux::TelemetryCurve> curves READ curves CONSTANT)
	// In milliseconds. Read once for everyone who shows the value, at the
	// shortest interval asked: a curve may have readings closer than this.
	Q_PROPERTY(int interval READ interval WRITE setInterval NOTIFY intervalChanged)
	// What a TracePlot draws.
	Q_PROPERTY(telemetry::ux::WatchTraces* traces READ traces CONSTANT)
	// Why a curve is not drawn: the first path this device has no value at, or
	// more curves than a plot has. "" when all are.
	Q_PROPERTY(QString problem READ problem NOTIFY problemChanged)
	// Telemetry.Ok while every curve is drawn; Idle when none is declared. No
	// device is said here and not in problem: the plot says it by itself.
	Q_PROPERTY(telemetry::ux::states::Status status READ status NOTIFY statusChanged)
public:
	explicit TelemetryTraces(QObject* parent = nullptr);
	~TelemetryTraces() override;
	QStringList paths() const;
	void setPaths(const QStringList& paths);
	QQmlListProperty<TelemetryCurve> curves();
	int interval() const;
	void setInterval(int milliseconds);
	WatchTraces* traces();
	QString problem() const;
	Status status() const;

Q_SIGNALS:
	void pathsChanged();
	void intervalChanged();
	void problemChanged();
	void statusChanged();

private:
	class Client;
	static void append(QQmlListProperty<TelemetryCurve>* list, TelemetryCurve* curve);
	static qsizetype count(QQmlListProperty<TelemetryCurve>* list);
	static TelemetryCurve* at(QQmlListProperty<TelemetryCurve>* list, qsizetype index);
	static void clear(QQmlListProperty<TelemetryCurve>* list);
	void moved() override;
	void named();
	void lost() override;
	QStringList wanted() const;
	void draw();
	void plot();
	void dress(const TelemetryCurve& curve);
	void later();
	void say();

	std::unique_ptr<Client> client_;
	QPointer<ValueReader> reader_;
	QStringList paths_, drawn_;
	QList<QPointer<TelemetryCurve>> curves_;
	WatchTraces traces_;
	QString problem_;
	Status status_ = Status::Idle;
	int interval_ = 100;
	bool queued_ = false;
};

} // namespace telemetry::ux
#endif
