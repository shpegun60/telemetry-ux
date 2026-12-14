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
 * a device, and goes on when the device is back, the time between a gap.
 */
#ifndef TELEMETRY_UX_TELEMETRY_RECORDER_HPP
#define TELEMETRY_UX_TELEMETRY_RECORDER_HPP
#pragma once
#include <Telemetry/Recording/RecordingStore.hpp>
#include <Telemetry/TelemetrySession.hpp>
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtQml/qqmlparserstatus.h>
#include <QtQml/qqmlregistration.h>
#include <memory>

namespace telemetry::ux {
class SessionReader;

class TelemetryRecorder : public QObject, public QQmlParserStatus {
	Q_OBJECT
	Q_INTERFACES(QQmlParserStatus)
	QML_ELEMENT
	Q_PROPERTY(telemetry::ux::TelemetrySession* session READ session WRITE setSession NOTIFY sessionChanged)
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
public:
	explicit TelemetryRecorder(QObject* parent = nullptr);
	~TelemetryRecorder() override;

	TelemetrySession* session() const;
	void setSession(TelemetrySession* session);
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

	void classBegin() override;
	void componentComplete() override;
	// A name or a path as file has it: the folder it is in and its name there,
	// both empty with the words why when it names no recording.
	static bool place(const QString& file, QString& folder, QString& name, QString& problem);

Q_SIGNALS:
	void sessionChanged();
	void fileChanged();
	void pathsChanged();
	void intervalChanged();
	void activeChanged();
	void recordingChanged();
	void savedChanged();
	void runIdChanged();
	void problemChanged();

private:
	class Client;
	struct State {
		bool recording = false;
		double saved = 0;
		QString runId, problem;
	};
	void later();
	void look();
	void tell();
	void end(const QString& reason);

	std::unique_ptr<Client> client_;
	QPointer<TelemetrySession> session_;
	QPointer<SessionReader> reader_;
	telemetry::recording::RecordingStore store_;
	QTimer retry_;
	QString file_, runId_, said_, deviceProblem_;
	QStringList paths_;
	State state_;
	int interval_ = 1000;
	bool active_ = false, complete_ = true, queued_ = false, reading_ = false;
};

} // namespace telemetry::ux
#endif
