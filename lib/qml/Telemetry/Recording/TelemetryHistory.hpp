/*
 * @file TelemetryHistory.hpp
 * @brief A recording to look at: which file, and one plot's own look into it.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 *   TelemetryHistory { id: past; recorder: recorder }         // what is being recorded
 *   TelemetryHistory { id: old; file: "measurements.sqlite" } // what was
 *   TelemetryHistoryPlot { history: past; paths: ["measure/Voltage"] }
 *   TelemetryHistoryPlot { history: past; paths: ["measure/Current"] }
 *
 * The history says what file it is and reads it, once for every plot of it. What is
 * looked at - the run, the values, the zoom - is each plot's: TelemetryHistoryTraces.
 */
#ifndef TELEMETRY_UX_TELEMETRY_HISTORY_HPP
#define TELEMETRY_UX_TELEMETRY_HISTORY_HPP
#pragma once
#include "RecordedTraces.hpp"
#include "TelemetryRecorder.hpp"
#include <Telemetry/UX/Status.hpp>
#include <QtCore/QTimer>

namespace telemetry::ux {

class TelemetryHistory : public QObject {
	Q_OBJECT
	QML_ELEMENT
	// As TelemetryRecorder.file has it. With a recorder, the recorder's.
	Q_PROPERTY(QString file READ file WRITE setFile NOTIFY fileChanged)
	Q_PROPERTY(telemetry::ux::TelemetryRecorder* recorder READ recorder WRITE setRecorder NOTIFY recorderChanged)
	// Where that is; "" while file names no recording.
	Q_PROPERTY(QString filePath READ filePath NOTIFY fileChanged)
	// How large the file is, in bytes; looked at every five seconds while it is recorded. May still
	// change.
	Q_PROPERTY(double size READ size NOTIFY sizeChanged)
	// How much of the table saveValues() writes is written, 0 to 1; -1 while none is. May still
	// change.
	Q_PROPERTY(double saving READ saving NOTIFY savingChanged)
public:
	explicit TelemetryHistory(QObject* parent = nullptr);
	QString file() const;
	void setFile(const QString& file);
	TelemetryRecorder* recorder() const;
	void setRecorder(TelemetryRecorder* recorder);
	QString filePath() const;
	double size() const;
	double saving() const;
	// Every reading into a table a spreadsheet opens (CSV), in the background: of the newest run,
	// whole; or, with times, of every run between the two, a Date or milliseconds of UTC each, one
	// of them alone too. Of these values; none named, of all of them. file is a whole path. True
	// when it has begun, one at a time; finished() says how it ended, the refusal too. The table is
	// there whole or not at all, and one that was there stays until then. May still change.
	Q_INVOKABLE bool saveValues(const QString& file, const QStringList& paths = {}, const QVariant& from = {}, const QVariant& to = {});
	Q_INVOKABLE void cancelSaving();

Q_SIGNALS:
	void fileChanged();
	void recorderChanged();
	void savingChanged();
	void sizeChanged();
	// problem is "" when the table is there.
	void finished(const QString& file, const QString& problem);

private:
	friend class TelemetryHistoryTraces;
	// The run that is open, its device here or away; the one being written, until its last
	// reading is in the file, "" while none is.
	[[nodiscard]] QString open() const;
	[[nodiscard]] QString writing() const;
	// And which of its sessions, 0 while none is.
	[[nodiscard]] qint64 session() const;

	QPointer<TelemetryRecorder> recorder_;
	std::shared_ptr<HistoryReader> reader_;
	TableSaver saver_; // after the reader it goes through
	void lookAtSize();
	QString file_;
	QTimer sizeTimer_;
	double size_ = 0;
};

// One plot's look into a history: its run, its values, what of them is read for its
// zoom. The newest run opens by itself, and the one being written is followed;
// selectRun() and selectAllRuns() choose another, and that stays. A run is one of
// runs however often its connection went: it is drawn whole, a pause at each break.
class TelemetryHistoryTraces : public RecordedTraces, public QQmlParserStatus {
	Q_OBJECT
	Q_INTERFACES(QQmlParserStatus)
	QML_ELEMENT
	Q_PROPERTY(telemetry::ux::TelemetryHistory* history READ history WRITE setHistory NOTIFY historyChanged)
	// What is drawn of every run that has it, until it is taken off.
	Q_PROPERTY(QStringList paths READ paths WRITE setPaths NOTIFY pathsChanged)
	// Telemetry.Idle while there is no file yet, Waiting while its runs are read, Ok,
	// or Failed, with problem saying why.
	Q_PROPERTY(telemetry::ux::states::Status status READ status NOTIFY changed)
	// The history names a file that is not there, and nobody here records into it. It is looked for
	// every five seconds and shown as soon as it is there; what another program does to one that is
	// there is seen as soon. May still change.
	Q_PROPERTY(bool missing READ missing NOTIFY missingChanged)
public:
	explicit TelemetryHistoryTraces(QObject* parent = nullptr);
	TelemetryHistory* history() const;
	void setHistory(TelemetryHistory* history);
	QStringList paths() const;
	void setPaths(const QStringList& paths);
	Status status() const;
	bool missing() const { return missing_; }
	void classBegin() override;
	void componentComplete() override;

Q_SIGNALS:
	void historyChanged();
	void pathsChanged();
	void missingChanged();

private:
	void later();
	void settled();
	void look();
	void drawDeclared();
	void noteTaken();
	void preferRest();
	[[nodiscard]] bool has(const QString& run, qint64 session) const;

	QPointer<TelemetryHistory> history_;
	QStringList paths_;
	// The run the recorder has begun, or begun a session of, and the file has not shown
	// yet: a read that met the writer at its start is made again.
	QString opened_, awaited_;
	// What is drawn, and what of paths_ was taken off and is not drawn again by itself.
	QStringList drawn_;
	QSet<QString> taken_;
	QTimer again_;
	void setMissing(bool missing);
	void lookAtFile();
	QTimer others_;    // without a recorder nobody tells of what comes into the file
	QString fileSeen_; // what it was like when it was read last
	QString newest_;   // the newest of its runs, by its key
	bool complete_ = true, queued_ = false, missing_ = false;
};

} // namespace telemetry::ux
#endif
