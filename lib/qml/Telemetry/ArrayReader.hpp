/*
 * @file ArrayReader.hpp
 * @brief Reads a session's arrays, each whole and once for everyone; not installed.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * Apart from ValueReader: an array is one request of its own, not a value to
 * group with others. One is on its way at a time, whichever array it is of: on
 * a slow line an array is long, and what else is read waits behind it.
 */
#ifndef TELEMETRY_UX_ARRAY_READER_HPP
#define TELEMETRY_UX_ARRAY_READER_HPP
#pragma once
#include "TelemetryArray.hpp"
#include <Telemetry/UX/LineReaders.hpp>
#include <QtCore/QHash>
#include <QtCore/QTimer>
#include <client/ClientResult.hpp>
#include <memory>

namespace telemetry::ux {

class ArrayReader final : public QObject {
public:
	explicit ArrayReader(TelemetrySession& session);
	// What is known of its path already.
	[[nodiscard]] TelemetryArray::State add(TelemetryArray& array);
	void remove(TelemetryArray& array);
	// What is known of a path somebody shows.
	[[nodiscard]] const TelemetryArray::State& state(const QString& path);
	void later();

private:
	using Storage = std::shared_ptr<integration::qt::ConnectionStorage>;
	// A reply, owned: the session's own view ends with its callback.
	struct Reply {
		QPointer<ArrayReader> to;
		QString path;
		client::ResultView operation;
		QByteArray bytes;
		// The connection it was asked of: an answer is read with that one's schema.
		Storage storage;
		quint32 type = 0;
		qint64 begunMs = 0;
		QDateTime at;
		bool held = false;
	};
	struct Entry {
		QList<QPointer<TelemetryArray>> arrays;
		TelemetryArray::State state;
		std::shared_ptr<Reply> asked;
		quint32 type = 0;
		qint64 begunMs = 0;
		// The shortest interval anyone wants; -1 while nobody does.
		[[nodiscard]] int interval() const;
	};
	void look();
	// Whether the array can be asked for; refused, its state says why.
	[[nodiscard]] bool known(const QString& path, Entry& entry, const Storage& storage) const;
	void ask(const QString& path, Entry& entry, const Storage& storage);
	void answered(const std::shared_ptr<Reply>& reply);
	void tell(const QString& path);

	TelemetrySession& session_;
	QHash<QString, Entry> entries_;
	// The one request on its way, also of an array nobody shows any more.
	std::shared_ptr<Reply> out_;
	// Not before: the line is everyone's for as long as the last array had it.
	qint64 freeMs_ = 0;
	QTimer timer_;
	bool queued_ = false;
	LineReaders reads_;
};

} // namespace telemetry::ux
#endif
