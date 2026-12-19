/*
 * @file ConnectionReading.hpp
 * @brief A connection for its readers alone: a program without panels.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 *   ConnectionSession session;
 *   ConnectionReading reading(session);
 *   ValueReader reader(reading);
 *
 * Where there are panels on the session, QtConnectionBinding is this and takes
 * theirs into the turns.
 */
#ifndef TELEMETRY_UX_CONNECTION_READING_HPP
#define TELEMETRY_UX_CONNECTION_READING_HPP
#pragma once
#include "WatchSource.hpp"
#include <QtCore/QPointer>
#include <vector>

namespace telemetry::ux {

class ConnectionReading final : public QObject, public ReadingHost {
	Q_OBJECT
public:
	explicit ConnectionReading(integration::qt::ConnectionSession& session, QObject* parent = nullptr);

	integration::qt::ConnectionSession* session() const override;
	void add(ReadingTurn& turn) override;
	void remove(ReadingTurn& turn) override;
	void read(const WatchFrame& frame) override;
	client::Submission write(quint32 field, const QByteArray& value, Written done) override;

private:
	// To each still here: what one does may take others away.
	void each(const std::function<void(ReadingTurn&)>& step);

	QPointer<integration::qt::ConnectionSession> session_;
	std::vector<ReadingTurn*> turns_;
	std::size_t first_ = 0;
	bool attached_ = false;
};

} // namespace telemetry::ux
#endif
