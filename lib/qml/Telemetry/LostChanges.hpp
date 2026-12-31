/*
 * @file LostChanges.hpp
 * @brief The changes a TelemetrySession sent and has no answer to, until each is settled; not installed.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * A write, a Command, a Service or items of a Batch whose answer was lost may have run. Each stands in Problems
 * with whose it was, where that device was connected, when and with what, until
 *
 * - a person puts it away; or
 * - it is a write, that very device is back (sameDevice(): one that says no ID never is) and its values were
 *   read again: the Log then says what they are, and not whether it was that write; or
 * - the same was sent to that device again.
 *
 * One that the device answered in doubt, "an internal error, and it may have run", is not among them: its reply is
 * there, and whoever sent it reads it.
 *
 * Nothing is sent again from here. What only a person can judge, a Command, a Service and a Batch, is asked about
 * before the panels send the same to that device: repeatWords().
 */
#ifndef TELEMETRY_UX_LOST_CHANGES_HPP
#define TELEMETRY_UX_LOST_CHANGES_HPP
#pragma once
#include <Telemetry/UX/EventLog.hpp>
#include <Telemetry/UX/SameDevice.hpp>
#include <QtCore/QDateTime>
#include <QtCore/QList>
#include <QtCore/QMap>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <memory>

namespace telemetry::integration::qt {
struct ConnectionStorage;
}

namespace telemetry::ux {
class DynamicConfiguratorProvider;
class TelemetrySession;

class LostChanges final : public QObject {
public:
	struct Change {
		int category = 1; // 1 a Field, 2 a Command, 3 a Service
		QString path;
		QString values; // as the Log has them: "= 1500", "(2, 3)"
		// What a write sent, by the path of each value: read again, they say what the device has.
		QMap<QString, QString> wrote;
	};

	LostChanges(TelemetrySession& session, ProblemsModel& problems);
	~LostChanges() override;
	// A provider's outcomes, and what its panels ask before they send a Command, a Service or a Batch.
	void follow(DynamicConfiguratorProvider* provider);
	void hear(const QVariantMap& outcome);
	// Sent, and answered or not: what was not known of the same before is past.
	void sent(int category, const QString& path);
	void lost(const QString& source, const QString& why, QList<Change> changes);
	// "" for what is not among them on this device.
	[[nodiscard]] QString repeatWords(int category, const QString& path) const;
	// Which device is here now, and what of its own can be read again.
	void look();

private:
	using Storage = integration::qt::ConnectionStorage;
	struct Lost {
		QString key, source, why, address;
		DeviceSaid device;
		QDateTime at;
		quint64 connection = 0;
		QList<Change> changes;
		// Read again so far: what each value is now.
		QMap<QString, QString> found;
		// Another device with the same name has been here since: named with its ID, too.
		bool byId = false;
		bool settles() const;
	};
	struct Answer;
	[[nodiscard]] SameDevice same(const Lost& lost) const;
	[[nodiscard]] static QString whose(const Lost& lost);
	void put(const Lost& lost);
	void read();
	void take(const Answer& answer);
	void settle();

	// The most kept; an older one leaves Problems, and has its line in the Log.
	static constexpr qsizetype most = 100;
	static constexpr int againMs = 500, tries = 4;
	// Of all sessions: two of them may write into one log.
	static inline quint64 number = 0;

	TelemetrySession& session_;
	QPointer<ProblemsModel> problems_;
	QList<QPointer<DynamicConfiguratorProvider>> providers_;
	// The device that is here, or was here last, and where: what is lost with a connection is told
	// only once that has ended.
	DeviceSaid here_;
	QString address_;
	std::weak_ptr<Storage> storage_;
	quint64 connection_ = 0;
	QList<Lost> lost_;
	// Of this connection: how often a value was asked for in vain, and the one on its way.
	QMap<QString, int> tried_;
	QString reading_;
	QTimer again_;
};

} // namespace telemetry::ux
#endif
