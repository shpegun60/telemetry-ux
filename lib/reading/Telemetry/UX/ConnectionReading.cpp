/*
 * @file ConnectionReading.cpp
 * @brief A connection for its readers alone.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "ConnectionReading.hpp"
#include <algorithm>

namespace telemetry::ux {
using integration::qt::ConnectionSession;

ConnectionReading::ConnectionReading(ConnectionSession& session, QObject* parent) : QObject(parent), session_(&session)
{
	const auto gone = [this] {
		if (std::exchange(attached_, false))
			each([](ReadingTurn& turn) { turn.detach(); });
	};
	const auto admitted = [this, gone] {
		if (!session_->ready())
			return gone();
		if (!std::exchange(attached_, true))
			each([this](ReadingTurn& turn) { turn.attach(watchSource(session_)); });
	};
	connect(&session, &ConnectionSession::aboutToRetire, this, gone);
	connect(&session, &ConnectionSession::admissionChanged, this, admitted);
	connect(&session, &ConnectionSession::progressed, this, [this] {
		++first_;
		each([](ReadingTurn& turn) { turn.poll(); });
	});
	admitted();
}

void ConnectionReading::each(const std::function<void(ReadingTurn&)>& step)
{
	const QPointer<ConnectionReading> alive(this);
	const auto turns = turns_;
	for (std::size_t at = 0; alive && at < turns.size(); ++at) {
		auto* turn = turns[(at + first_) % turns.size()];
		if (std::find(turns_.cbegin(), turns_.cend(), turn) != turns_.cend())
			step(*turn);
	}
}

ConnectionSession* ConnectionReading::session() const
{
	return session_;
}

void ConnectionReading::add(ReadingTurn& turn)
{
	turns_.push_back(&turn);
	if (attached_)
		turn.attach(watchSource(session_));
}

void ConnectionReading::remove(ReadingTurn& turn)
{
	std::erase(turns_, &turn);
}

void ConnectionReading::read(const WatchFrame&)
{}

client::Submission ConnectionReading::write(quint32 field, const QByteArray& value, Written done)
{
	return writeField(session_, field, value, std::move(done));
}

} // namespace telemetry::ux
