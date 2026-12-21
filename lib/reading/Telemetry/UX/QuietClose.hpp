/*
 * @file QuietClose.hpp
 * @brief A deliberate close of a connection: the reads stop, what is on the wire is answered, then it disconnects.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#ifndef TELEMETRY_UX_QUIET_CLOSE_HPP
#define TELEMETRY_UX_QUIET_CLOSE_HPP
#pragma once
#include <integration/qt/ConnectionSession.hpp>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QTimer>

namespace telemetry::ux {

// A request cut off by a disconnect leaves the session to be recovered from the same
// peer, so a close the operator asks for must not cut one off. `close()` holds the
// session's reads (holdReads), waits until nothing is on the wire, then disconnects and
// lets the hold go. A device silent for `bound` is not coming back: the session then ends
// as it does for any close that cuts a request off. A dropped link and the destruction of
// the owner are not this: they end at once, and a hold goes with the session.
//
// One per ConnectionSession, made by its owner and destroyed before it.
class QuietClose : public QObject {
	Q_OBJECT
public:
	// The SDK's own exchange time limit; the default bound.
	static constexpr int defaultBoundMs = 10000;

	explicit QuietClose(integration::qt::ConnectionSession* session, QObject* parent = nullptr);

	// Disconnects now when nothing is on the wire, else after it is answered or after the
	// bound. Does nothing while a close is already going on.
	void close(int boundMs = defaultBoundMs);
	[[nodiscard]] bool closing() const noexcept;

Q_SIGNALS:
	// closing() changed; false is emitted before the disconnect it ends with.
	void closingChanged();

private:
	void settle(bool bound = false);

	QPointer<integration::qt::ConnectionSession> session_;
	QTimer bound_;
	bool closing_ = false;
};

} // namespace telemetry::ux
#endif
