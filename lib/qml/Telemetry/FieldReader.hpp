/*
 * @file FieldReader.hpp
 * @brief The one reader behind a session's TelemetryFields; not installed.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * A Watchlist nobody sees: its rows are the paths the fields ask for, so its
 * grouping, pace, reconnects, writes with their read-back and the device's
 * limits are the Watchlist's own, and no field has a timer or a request. It
 * polls; the device's one push subscription stays the panels'.
 *
 * The fields are told from a turn of the event loop of their own, never from
 * inside the Watchlist's signals: what a program does when a value changes -
 * destroy another field, move it to another path, end the session - finds
 * nothing of this in the middle of its work.
 */
#ifndef TELEMETRY_UX_FIELD_READER_HPP
#define TELEMETRY_UX_FIELD_READER_HPP
#pragma once
#include "TelemetryField.hpp"
#include <Telemetry/UX/WatchFrame.hpp>
#include <QtCore/QHash>
#include <QtCore/QList>
#include <optional>

namespace telemetry::ux {

class FieldReader final : public QObject {
public:
	FieldReader(TelemetrySession& session, DynamicConfiguratorProvider& provider);
	void add(TelemetryField& field);
	void remove(TelemetryField& field);
	void setInterval(int milliseconds);
	void allow(bool changes);
	// "" when it will be sent.
	QString write(const QString& path, const QVariant& value);

private:
	struct Watched {
		QList<QPointer<TelemetryField>> fields;
		TelemetryField::State state;
		// Why the device now connected gives no reading of it.
		QString refusal;
		// After a write: a reading that began later is awaited, and what the
		// device took until then. read: it came, for the next look.
		qint64 awaitedNs = 0;
		std::optional<QVariant> taken;
		bool read = false;
	};
	// A text to write, and the number, bool or code it is.
	struct Write {
		QString path, text;
		QVariant value;
	};

	void later();
	void lookLater();
	void sync();
	void look();
	int rowOf(const QString& path) const;
	void sendNext();
	void publish(const QString& path, int row);
	void finished(bool confirmed);
	void arrived(const WatchFrame& frame);

	TelemetrySession& session_;
	DynamicConfiguratorProvider& provider_;
	QHash<QString, Watched> watched_;
	// In the order first asked, one for a path; the one being written.
	QList<Write> writes_;
	Write writing_;
	qint64 writeEndedNs_ = 0;
	bool queued_ = false, lookQueued_ = false, allowed_ = false;
};

} // namespace telemetry::ux
#endif
