/*
 * @file ValueReader.hpp
 * @brief The one typed reader behind everything that shows a session's values; not installed.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * Whoever wants a value says which and how often. A value is read once, at the
 * shortest interval anyone asks for, and everyone who asked gets every reading.
 *
 * - A lane is a list that polls the values of one interval: grouping, portions
 *   and reconnects are DynamicWatchlist's own. What somebody else reads at least
 *   as often - the panels' Watchlist - is in no lane: its readings serve here.
 *   The lanes poll; the device's one push subscription stays the panels'.
 * - One cache holds the newest reading of each value, by when its read began.
 *   Whoever read it, an older one never comes after a newer, and a reading of
 *   another connection is nobody's.
 * - A write goes out alone and its value is read back at once. Until a reading
 *   that began after it comes, the value is still the one before and the write is
 *   on its way.
 *
 * Everyone is told from a turn of the event loop of its own, never from inside
 * the session's work, and may do anything then: go, ask for something else, end
 * the session and this reader with it.
 */
#ifndef TELEMETRY_UX_VALUE_READER_HPP
#define TELEMETRY_UX_VALUE_READER_HPP
#pragma once
#include <Telemetry/UX/PathValue.hpp>
#include <Telemetry/UX/StatusWords.hpp>
#include "ValueState.hpp"
#include "WatchSource.hpp"
#include <QtCore/QElapsedTimer>
#include <QtCore/QList>
#include <QtCore/QMultiHash>
#include <QtCore/QPointer>
#include <functional>
#include <map>
#include <memory>
#include <optional>

namespace telemetry::ux {

// One that shows a value: told its state whenever anything of it changed.
class ValueClient {
public:
	virtual ~ValueClient() = default;
	// In milliseconds; 0, as the reader's own.
	[[nodiscard]] virtual int wantedInterval() const = 0;
	virtual void take(const ValueState& state) = 0;
};

// One that takes the readings as they come, as frames: a plot, a recorder. It
// must say so with ValueReader::later() when its wishes change.
class ReadingClient {
public:
	virtual ~ReadingClient() = default;
	[[nodiscard]] virtual QStringList wantedPaths() const = 0;
	[[nodiscard]] virtual int wantedInterval() const = 0;
	// Those of its paths the device connected now has, in its order, when they
	// change; none while no device is connected.
	virtual void placed(const QList<PathValue>& values) = 0;
	// Every answer on this connection, in its order, also one with none of those values.
	virtual void arrived(const WatchFrame& frame) = 0;
};

// What became of a write, for whoever keeps a log of them. May still change.
struct WriteNews {
	// The write's own, the same in everything that is said of it.
	quint64 number = 0;
	QString path;
	// What was asked, as a reading of it is written.
	QString value;
	// None: it is on its way.
	Outcome outcome = Outcome::None;
	// "written", "refused · the device does not take this value", "not sent · m/Rate is read-only".
	QString words;
	qint64 tookMs = 0;
	// It was sent and no answer came: not for one that the device answered in doubt.
	bool lost = false;
};

class ValueReader final : public QObject {
public:
	explicit ValueReader(ReadingHost& host);
	~ValueReader() override;

	// Added to what reads that path; what is known of it already.
	[[nodiscard]] ValueState add(const QString& path, ValueClient& client);
	void remove(const QString& path, ValueClient& client);
	void add(ReadingClient& client);
	void remove(ReadingClient& client);
	// Someone's wishes changed: looked at once in the next turn.
	void later();
	// For those that name no interval of their own.
	void setInterval(int milliseconds);
	// Whether this program may write at all.
	void allow(bool changes);
	// What everyone is told while no device is connected: "No device is connected.", until
	// the host knows better.
	void setAbsence(const QString& words);
	// Another reader of this connection: how often it polls a value now, in
	// milliseconds, or less than 0. Its readings come by arrived(); when what it
	// polls changes it says so with later().
	void share(std::function<int(WatchKey key)> polled);
	void arrived(const WatchFrame& frame);
	// Why a path names no single value of the device connected now; "" when it
	// does, or while there is none.
	[[nodiscard]] QString refusal(const QString& path);
	// "" when it will be sent.
	QString write(const QString& path, const QVariant& value);
	// Told of each write: that it is on its way, how it ended, and after a refusal once more, with what the
	// device holds instead. Of several to one path only the one that is sent. One asked while no device
	// is connected is told of to nobody but the caller. From inside this reader's work: it is written
	// down there, and nothing else done. May still change.
	void tellWrites(std::function<void(const WriteNews& news)> hear);

private:
	class Lane;
	struct Watched {
		QList<ValueClient*> clients;
		ValueState state;
		// The newest reading on this connection, and why it gave no value.
		WatchValueBits reading;
		QString failure;
		bool good = false;
		qint64 begunNs = 0;
		// After a write: a reading begun at this time or later is awaited, and
		// what the device took until then.
		qint64 awaitedNs = 0;
		std::optional<QVariant> taken;
		// Something of it changed and its clients were not told.
		bool changed = true;
	};
	struct Write {
		QString path;
		WatchValueBits bits;
		QVariant value;
		QString text;
		quint64 number = 0;
		// Runs from its turn to be sent.
		QElapsedTimer begun;
	};
	struct Client {
		ReadingClient* client = nullptr;
		QList<WatchKey> keys;
		// Placed on a device that is gone, and not told so yet.
		bool stale = false;
	};
	struct Reply;

	void sync();
	void lookLater();
	void look();
	void deliver();
	// Another device than before, or none: nothing read of that one is of this.
	void follow(std::shared_ptr<integration::qt::ConnectionStorage> device);
	[[nodiscard]] std::shared_ptr<integration::qt::ConnectionStorage> connected() const;
	// The path on this device; the reference is good until the next one asked.
	[[nodiscard]] const PathValue& on(const QString& path);
	[[nodiscard]] QHash<WatchKey, int> paces();
	void publish(const QString& path);
	// A reading of everyone who watches key; nothing when a newer one came.
	void take(WatchKey key, const WatchValueBits& value, const QString& failure, qint64 begunNs);
	void sendNext();
	void send(const Write& write, const QByteArray& field);
	void written(const Write& write, const status_words::NotDone& end, bool lost = false);
	void tell(const Write& write, Outcome outcome, const QString& words, bool lost = false) const;
	// The whole Field once, for every value of it that is watched, or for done.
	bool readField(quint32 field, std::function<void(const QByteArray& bytes, const QString& failure, qint64 begunNs)> done);

	ReadingHost& host_;
	std::shared_ptr<integration::qt::ConnectionStorage> device_;
	WatchSourceSnapshot source_;
	WatchLeaves leaves_;
	QHash<QString, PathValue> values_;
	std::function<int(WatchKey)> polled_;
	// Declared after what they read through, gone before it.
	std::map<int, std::unique_ptr<Lane>> lanes_;
	QHash<QString, Watched> watched_;
	QMultiHash<WatchKey, QString> byKey_;
	QList<Client> clients_;
	QList<WatchFrame> frames_;
	// In the order first asked, one for a path; and the one on its way.
	QList<Write> writes_;
	QString writing_;
	QVariant writingValue_;
	std::optional<Write> onWay_;
	quint64 written_ = 0;
	std::function<void(const WriteNews&)> hear_;
	QString absence_;
	// It is with the device: without an answer nobody knows.
	bool sent_ = false;
	int interval_ = 500;
	bool queued_ = false, lookQueued_ = false, allowed_ = false;
};

} // namespace telemetry::ux
#endif
