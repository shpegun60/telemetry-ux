/*
 * @file QuietClose.cpp
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "QuietClose.hpp"
#include "WatchSource.hpp"

namespace telemetry::ux {
using integration::qt::ConnectionSession;

QuietClose::QuietClose(ConnectionSession* session, QObject* parent) : QObject(parent), session_(session)
{
	bound_.setSingleShot(true);
	connect(&bound_, &QTimer::timeout, this, [this] { settle(true); });
	if (!session)
		return;
	connect(session, &ConnectionSession::progressed, this, [this] { settle(); });
	connect(session, &ConnectionSession::admissionChanged, this, [this] { settle(); });
	connect(session, &ConnectionSession::stateChanged, this, [this] { settle(); });
}

bool QuietClose::closing() const noexcept
{
	return closing_;
}

void QuietClose::close(int boundMs)
{
	if (closing_ || !session_)
		return;
	if (session_->ready() && session_->busy()) {
		closing_ = true;
		holdReads(session_, true);
		bound_.start(boundMs);
		Q_EMIT closingChanged();
		return;
	}
	session_->disconnect();
}

void QuietClose::settle(bool bound)
{
	if (!closing_)
		return;
	if (!bound && session_ && session_->ready() && session_->busy())
		return;
	closing_ = false;
	bound_.stop();
	const QPointer<QuietClose> alive(this);
	const QPointer<ConnectionSession> session = session_;
	Q_EMIT closingChanged();
	if (!alive || !session)
		return;
	session->disconnect();
	if (alive && session)
		holdReads(session, false);
}

} // namespace telemetry::ux
