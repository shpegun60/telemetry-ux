/*
 * @file TelemetryHistory.hpp
 * @brief The runs of a recording, for a plot of them.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 *   TelemetryHistory { id: past; recorder: recorder }      // what is being recorded
 *   TelemetryHistory { id: old; file: "measurements.sqlite" } // what was
 *   TelemetryHistoryPlot { history: past; paths: ["measure/Voltage"] }
 *
 * The newest run opens by itself; runs, run and selectRun() choose another,
 * selectAllRuns() shows every run on one axis. With a recorder the run being
 * written is followed.
 */
#ifndef TELEMETRY_UX_TELEMETRY_HISTORY_HPP
#define TELEMETRY_UX_TELEMETRY_HISTORY_HPP
#pragma once
#include "RecordedTraces.hpp"
#include "TelemetryRecorder.hpp"
#include <QtCore/QTimer>

namespace telemetry::ux {

class TelemetryHistory : public RecordedTraces, public QQmlParserStatus {
	Q_OBJECT
	Q_INTERFACES(QQmlParserStatus)
	QML_ELEMENT
	// As TelemetryRecorder.file has it. With a recorder, the recorder's.
	Q_PROPERTY(QString file READ file WRITE setFile NOTIFY fileChanged)
	Q_PROPERTY(telemetry::ux::TelemetryRecorder* recorder READ recorder WRITE setRecorder NOTIFY recorderChanged)
public:
	explicit TelemetryHistory(QObject* parent = nullptr);
	QString file() const;
	void setFile(const QString& file);
	TelemetryRecorder* recorder() const;
	void setRecorder(TelemetryRecorder* recorder);
	void classBegin() override;
	void componentComplete() override;

Q_SIGNALS:
	void fileChanged();
	void recorderChanged();

private:
	void later();
	void look();
	[[nodiscard]] bool has(const QString& run) const;

	QPointer<TelemetryRecorder> recorder_;
	// The run the recorder has begun and the file has not shown yet: a read that
	// met the writer at its start is made again.
	QString file_, opened_, awaited_;
	QTimer again_;
	bool complete_ = true, queued_ = false;
};

} // namespace telemetry::ux
#endif
