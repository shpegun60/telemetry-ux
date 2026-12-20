/*
 * @file ArrayReader.hpp
 * @brief Reads a session's arrays, each whole and once for everyone; not installed.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * Apart from ValueReader: an array is one request of its own, not a value to
 * group with others, and the next is asked only when the last has come.
 */
#ifndef TELEMETRY_UX_ARRAY_READER_HPP
#define TELEMETRY_UX_ARRAY_READER_HPP
#pragma once
#include "TelemetryArray.hpp"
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
	void later();

private:
	// A reply, owned: the session's own view ends with its callback.
	struct Reply {
		QPointer<ArrayReader> to;
		QString path;
		client::ResultView operation;
		QByteArray bytes;
		// The connection it was asked of: an answer is read with that one's schema.
		std::shared_ptr<integration::qt::ConnectionStorage> storage;
		quint32 type = 0;
		bool held = false;
	};
	struct Entry {
		QList<QPointer<TelemetryArray>> arrays;
		TelemetryArray::State state;
		std::shared_ptr<Reply> asked;
		qint64 begunMs = 0;
	};
	void look();
	void ask(const QString& path, Entry& entry);
	void answered(const std::shared_ptr<Reply>& reply);
	void tell(const QString& path);

	TelemetrySession& session_;
	QHash<QString, Entry> entries_;
	QTimer timer_;
	bool queued_ = false;
};

} // namespace telemetry::ux
#endif
