/*
 * @file SessionReader.hpp
 * @brief The one reader behind everything a session's QML elements show; not installed.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * Every element says what it wants read and how often; a path is read once, at
 * the shortest interval anyone asks for, and everyone who asked gets every
 * reading of it.
 *
 * A lane is a Watchlist nobody sees, its rows the paths of one interval: its
 * grouping, portions, reconnects, writes with their read-back and the device's
 * limits are the Watchlist's own. What the panels' Watchlist reads at least as
 * often is not read again: its rows serve here. The lanes poll; the device's
 * one push subscription stays the panels'.
 *
 * The elements are told from a turn of the event loop of their own, never from
 * inside a Watchlist's signals: what a program does when a value changes -
 * destroy another field, move it to another path, end the session - finds
 * nothing of this in the middle of its work.
 */
#ifndef TELEMETRY_UX_SESSION_READER_HPP
#define TELEMETRY_UX_SESSION_READER_HPP
#pragma once
#include "TelemetryField.hpp"
#include <Telemetry/UX/WatchFrame.hpp>
#include <QtCore/QHash>
#include <QtCore/QList>
#include <QtCore/QModelIndex>
#include <map>
#include <optional>

namespace telemetry::ux {

// One that takes the readings as they come, as frames: a plot, a recorder.
// What it is told it is told from the reader's own turn, the frames in their
// order; it must say so with SessionReader::later() when its wishes change.
class ReadingClient {
public:
	virtual ~ReadingClient() = default;
	[[nodiscard]] virtual QStringList wantedPaths() const = 0;
	[[nodiscard]] virtual int wantedInterval() const = 0;
	// One of its paths on the device connected now: the series a frame's rows
	// name it with, and a WatchlistModel's row of it, good for this call.
	struct Placed {
		QString path;
		QModelIndex row;
	};
	// All of them, when they change; none while no device is connected.
	virtual void placed(const QHash<quint64, Placed>& series) = 0;
	virtual void arrived(const WatchFrame& frame) = 0;
};

class SessionReader final : public QObject {
public:
	explicit SessionReader(TelemetrySession& session);
	~SessionReader() override;

	// What is known of its path already.
	[[nodiscard]] TelemetryField::State add(TelemetryField& field);
	void remove(TelemetryField& field);
	void add(ReadingClient& client);
	void remove(ReadingClient& client);
	// Someone's wishes changed: looked at once in the next turn.
	void later();
	void allow(bool changes);
	// Why a path names no single value of that device; "" when it does.
	[[nodiscard]] static QString refusal(const runtime::RuntimeSchema& schema, const QString& path);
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
	// A Watchlist that is read here, and where in it each path is.
	struct Source {
		DynamicConfiguratorProvider* provider = nullptr;
		QHash<QString, int> rows;
		bool known = false;
	};
	// A path's row: in the panels' Watchlist or in a lane.
	struct Place {
		DynamicConfiguratorProvider* provider = nullptr;
		int row = -1;
		[[nodiscard]] QModelIndex index() const;
		[[nodiscard]] bool read() const;
	};
	struct Client {
		ReadingClient* client = nullptr;
		QHash<quint64, QString> series;
		quint64 fingerprint = 0;
	};

	void lookLater();
	void sync();
	void look();
	void publish(const QString& path, const Place& place);
	void sendNext();
	void finished(const DynamicConfiguratorProvider* by, bool confirmed);
	void arrived(const WatchFrame& frame);
	void deliver();
	// The interval each path is read at, for the paths this device has.
	[[nodiscard]] QHash<QString, int> wanted();
	[[nodiscard]] bool panelsRead(const QString& path, int interval);
	[[nodiscard]] Place placeOf(const QString& path);
	void follow(Source& source);
	[[nodiscard]] static int rowOf(Source& source, const QString& path);
	Source& lane(int interval);
	// Into that lane's rows; what it refuses now is asked again.
	bool put(Source& lane, const QStringList& paths);

	TelemetrySession& session_;
	Source panels_;
	std::map<int, Source> lanes_;
	QHash<QString, int> paces_;
	QHash<QString, Watched> watched_;
	QList<Client> clients_;
	QList<WatchFrame> frames_;
	// In the order first asked, one for a path; the one being written, and the
	// lane that writes it.
	QList<Write> writes_;
	Write writing_;
	DynamicConfiguratorProvider* writer_ = nullptr;
	qint64 writeEndedNs_ = 0;
	bool queued_ = false, lookQueued_ = false, allowed_ = false;
};

} // namespace telemetry::ux
#endif
