/*
 * @file LookAgain.cpp
 * @brief When a connection that is gone is asked for again.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "LookAgain.hpp"
#include <algorithm>
#include <iterator>
#include <utility>

namespace telemetry::ux {
using integration::qt::ConnectionSession;

LookAgain::LookAgain(ConnectionSession* session, QObject* parent) : QObject(parent), session_(session)
{
	next_.setSingleShot(true);
	connect(&next_, &QTimer::timeout, this, [this] {
		++tries_;
		const QPointer<LookAgain> alive(this);
		Q_EMIT due();
		// Refused before the session was asked, a port that has no name say: nobody else says so.
		if (alive)
			wait();
	});
	if (session)
		connect(session, &ConnectionSession::stateChanged, this, &LookAgain::follow);
	follow();
}

int LookAgain::pauseBefore(int tries) noexcept
{
	constexpr int pauses[]{1000, 2000, 5000, longestMs};
	return pauses[std::clamp(tries, 0, int(std::size(pauses)) - 1)];
}

void LookAgain::setEvery(int milliseconds)
{
	milliseconds = std::max(0, milliseconds);
	if (std::exchange(every_, milliseconds) == milliseconds)
		return;
	next_.stop();
	wait();
}

int LookAgain::every() const noexcept
{
	return every_;
}

bool LookAgain::looking() const noexcept
{
	return looking_;
}

void LookAgain::start()
{
	follow(); // whoever calls may have heard of the end before this did
	if (there_)
		return;
	const bool began = !std::exchange(looking_, true);
	wait();
	if (began)
		Q_EMIT lookingChanged();
}

void LookAgain::stop()
{
	next_.stop();
	if (std::exchange(looking_, false))
		Q_EMIT lookingChanged();
}

void LookAgain::follow()
{
	const bool was = std::exchange(there_, session_ && (session_->ready() || session_->filesOnly()));
	if (there_) {
		if (!was)
			since_.start();
		stop();
		return;
	}
	if (was && since_.hasExpired(longestMs))
		tries_ = 0;
	wait();
}

void LookAgain::wait()
{
	if (!looking_ || there_ || (session_ && session_->connecting()))
		next_.stop();
	else if (!next_.isActive())
		next_.start(every_ > 0 ? every_ : pauseBefore(tries_));
}

} // namespace telemetry::ux
