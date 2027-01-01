/*
 * @file SessionElement.cpp
 * @brief An element's session: given, taken away, destroyed under it.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "SessionElement.hpp"
#include "Telling.hpp"

namespace telemetry::ux {

SessionElement::SessionElement(QObject* parent) : QObject(parent)
{}

SessionElement::~SessionElement()
{
	lacks({});
	wants(false);
}

void SessionElement::lacks(const QStringList& paths)
{
	if (!session_ || (paths.isEmpty() && !lacking_))
		return;
	lacking_ = !paths.isEmpty();
	session_->lacks(this, paths);
}

void SessionElement::wants(bool device)
{
	if (session_ && std::exchange(wanting_, device) != device)
		session_->wants(this, device);
}

QString SessionElement::absence() const
{
	return session_ ? session_->absence() : QString{};
}

TelemetrySession* SessionElement::session() const
{
	return session_;
}

void SessionElement::setSession(TelemetrySession* session)
{
	if (session_ == session)
		return;
	lacks({});
	wants(false);
	if (session_)
		disconnect(session_, nullptr, this, nullptr);
	session_ = session;
	lacking_ = wanting_ = false;
	// Told after it is gone, not from inside its destructor, where whoever
	// destroys it is in the middle of that. By then there may be another one.
	if (session)
		connect(
		    session, &QObject::destroyed, this,
		    [this] {
			    if (session_)
				    return;
			    const Telling tell(*this);
			    lost();
			    tell(&SessionElement::sessionChanged);
		    },
		    Qt::QueuedConnection);
	const Telling tell(*this);
	moved();
	tell(&SessionElement::sessionChanged);
}

} // namespace telemetry::ux
