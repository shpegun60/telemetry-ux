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
 */
#ifndef TELEMETRY_UX_FIELD_READER_HPP
#define TELEMETRY_UX_FIELD_READER_HPP
#pragma once
#include "TelemetryField.hpp"
#include <QtCore/QHash>
#include <QtCore/QList>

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
		QList<TelemetryField*> fields;
		TelemetryField::State state;
		// Why the device now connected gives no reading of it.
		QString refusal;
	};

	void later();
	void sync();
	void look();
	int rowOf(const QString& path) const;
	void sendNext();
	void publish(const QString& path, int row);

	TelemetrySession& session_;
	DynamicConfiguratorProvider& provider_;
	QHash<QString, Watched> watched_;
	// Texts to write, by path, in the order first asked; the one being written.
	QList<std::pair<QString, QString>> writes_;
	QString writing_;
	bool queued_ = false, syncing_ = false, allowed_ = false;
};

} // namespace telemetry::ux
#endif
