/*
 * @file TelemetryRecorder.hpp
 * @brief Values of the device kept in a file while the program runs, no window needed.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 *   import Telemetry.Recording
 *
 *   TelemetryRecorder {
 *       session: dev
 *       file: "measurements.sqlite"
 *       paths: ["measure/Voltage", "measure/Current"]
 *       interval: 1000
 *       active: true
 *   }
 *
 * The exact values, with their units, ranges and enum names, in the Telemetry
 * Client's file format. No plot has to be open and no Watchlist is started: the
 * session's one reader reads for it. active is a wish: it records while there is
 * a device, and goes on when the device is back, the time between a gap: in the
 * same run while it is the same device, by its ID or without one by its address, with
 * the same description. What is read
 * while the file is being opened is kept for it.
 */
#ifndef TELEMETRY_UX_TELEMETRY_RECORDER_HPP
#define TELEMETRY_UX_TELEMETRY_RECORDER_HPP
#pragma once
#include <Telemetry/Recording/RecordingStore.hpp>
#include <Telemetry/SessionElement.hpp>
#include <Telemetry/UX/Status.hpp>
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtQml/qqmlparserstatus.h>
#include <QtQml/qqmlregistration.h>
#include <memory>

namespace telemetry::ux {
class ValueReader;

class TelemetryRecorder : public SessionElement, public QQmlParserStatus {
	Q_OBJECT
	Q_INTERFACES(QQmlParserStatus)
	QML_ELEMENT
	// A name ending in .sqlite, "2026/pump.sqlite", in the program's own data
	// folder, or a whole path to one in a folder that exists. A recording that
	// is there goes on as another run; a file of anything else is left as it is.
	Q_PROPERTY(QString file READ file WRITE setFile NOTIFY fileChanged)
	// Where that is.
	Q_PROPERTY(QString filePath READ filePath NOTIFY fileChanged)
	Q_PROPERTY(QStringList paths READ paths WRITE setPaths NOTIFY pathsChanged)
	// How often each value is kept, in milliseconds, however often others on
	// this session have it read.
	Q_PROPERTY(int interval READ interval WRITE setInterval NOTIFY intervalChanged)
	Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
	// It writes now, and what it has written of this run, in reads.
	Q_PROPERTY(bool recording READ recording NOTIFY recordingChanged)
	Q_PROPERTY(double saved READ saved NOTIFY savedChanged)
	// The run it writes or wrote last, by its name in the file.
	Q_PROPERTY(QString runId READ runId NOTIFY runIdChanged)
	// Why it does not record though it is active: no device, a path the device
	// has not, a file that cannot be written, a disk that does not keep up. What
	// was taken before that is in the file. It is tried again by itself.
	Q_PROPERTY(QString problem READ problem NOTIFY problemChanged)
	// Since when it does not record though it is asked to and the device is there: the time of
	// the last reading in the file, for what waited for the disk is lost with the rest; UTC in
	// ms, 0 otherwise. Why, "the disk is full", and what a person can do about it, "Make room on
	// D:.". It is tried again every ten seconds and then goes on in the same run. May still
	// change.
	Q_PROPERTY(double stoppedUtcMs READ stoppedUtcMs NOTIFY problemChanged)
	Q_PROPERTY(QString stopReason READ stopReason NOTIFY problemChanged)
	Q_PROPERTY(QString stopAdvice READ stopAdvice NOTIFY problemChanged)
	// The same for a program: Telemetry.Ok while it records, Idle while it is not
	// asked to, Waiting, NoDevice, Failed. NoSuchPath: the others are recorded.
	Q_PROPERTY(telemetry::ux::states::Status status READ status NOTIFY statusChanged)
public:
	explicit TelemetryRecorder(QObject* parent = nullptr);
	~TelemetryRecorder() override;

	QString file() const;
	void setFile(const QString& file);
	QString filePath() const;
	QStringList paths() const;
	void setPaths(const QStringList& paths);
	int interval() const;
	void setInterval(int milliseconds);
	bool active() const;
	void setActive(bool active);
	bool recording() const;
	double saved() const;
	QString runId() const;
	QString problem() const;
	Status status() const;
	double stoppedUtcMs() const;
	QString stopReason() const;
	QString stopAdvice() const;

	void classBegin() override;
	void componentComplete() override;
	// A name or a path as file has it: the folder it is in and its name there,
	// both empty with the words why when it names no recording.
	static bool place(const QString& file, QString& folder, QString& name, QString& problem);

Q_SIGNALS:
	void fileChanged();
	void pathsChanged();
	void intervalChanged();
	void activeChanged();
	void recordingChanged();
	void savedChanged();
	void runIdChanged();
	void problemChanged();
	void statusChanged();

private:
	friend class TelemetryHistory; // writing(), session()
	friend class TelemetryHistoryTraces; // hears of store_
	class Client;
	struct State {
		bool recording = false;
		Status status = Status::Idle;
		double saved = 0, stoppedUtcMs = 0;
		QString runId, problem;
	};
	// What stopped it by itself: the word kept in the file with the next session, and those
	// for a person, now and when it is over.
	struct Stop {
		QString kind, words, advice;
		double sinceUtcMs = 0;
	};
	// own: SQLite's words, for whoever opens the line of the log.
	void stopped(Stop stop, const QString& own);
	void goesWell();
	[[nodiscard]] QString problemKey() const;
	void moved() override;
	void lost() override;
	void later();
	void look();
	void tell();
	void end(const QString& kind, const QString& reason, const QString& advice);
	// Which of the run's sessions is being written, from 1. In the file it is a moment later.
	[[nodiscard]] qint64 sessionOfRun() const;
	// The run that is being written or goes on when the device is back, "" without one.
	[[nodiscard]] QString openRun() const;
	// The run that gets readings, or whose last are not in the file yet: recording is over
	// a moment before that. "" for none.
	[[nodiscard]] QString writtenRun() const;

	std::unique_ptr<Client> client_;
	QPointer<ValueReader> reader_;
	telemetry::recording::RecordingStore store_;
	QTimer retry_;
	QString file_, runId_, said_, deviceProblem_;
	Stop stop_; // while said_ is of one
	QPointer<TelemetryLog> raisedIn_;
	double savedBefore_ = 0; // of this run, by the stores before a stop
	Status deviceStatus_ = Status::Idle;
	QStringList paths_;
	State state_;
	int interval_ = 1000;
	bool active_ = false, complete_ = true, queued_ = false, reading_ = false;
};

} // namespace telemetry::ux
#endif
