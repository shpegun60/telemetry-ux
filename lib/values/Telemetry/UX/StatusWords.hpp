/*
 * @file StatusWords.hpp
 * @brief Why a session's operation did not finish, in plain words, from one table (S4-F).
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * One table for every status an operation can end with: the client's (the
 * connection, the queue, the reply), the device's router (dispatch) and the
 * endpoint's own answer, which means something different for each operation
 * (RpcMailboxV1 section 5). why() gives the plain clause that follows
 * "Couldn't read: " or "refused · " - no numbers and no enumerator names,
 * the same words wherever the library says it. term() gives the protocol's
 * name for the same thing, "client Timeout (7)", "endpoint ReadOnly (2)",
 * for the developer view (Wording.protocolTerms); said() is why() with the
 * term after it while that view is on.
 *
 * A Command that was Accepted or Executed, or anything that succeeded, has
 * no why: "" (and no term).
 */
#ifndef TELEMETRY_UX_STATUSWORDS_HPP
#define TELEMETRY_UX_STATUSWORDS_HPP
#pragma once

#include <Telemetry/UX/Status.hpp>
#include <client/ClientResult.hpp>
#include <QtCore/QString>
#include <cstdint>

namespace telemetry::ux::status_words {
// The connection's, the queue's or the reply's: "the device did not answer in time".
QString why(client::Status status);
QString term(client::Status status);
QString said(client::Status status);

// The device's own refusal, its client status Ok: the router's (dispatch)
// when it is not Ok, the endpoint's otherwise, read for the operation.
QString why(client::Operation operation, std::uint8_t dispatch, std::uint8_t endpoint);
QString term(client::Operation operation, std::uint8_t dispatch, std::uint8_t endpoint);
QString said(client::Operation operation, std::uint8_t dispatch, std::uint8_t endpoint);

// A whole outcome: the client's status when it is not Ok, the device's
// refusal otherwise.
QString why(client::Status status, client::Operation operation, std::uint8_t dispatch, std::uint8_t endpoint);
QString term(client::Status status, client::Operation operation, std::uint8_t dispatch, std::uint8_t endpoint);
QString said(client::Status status, client::Operation operation, std::uint8_t dispatch, std::uint8_t endpoint);
// Whether an answer that was not success ran on the device and failed there
// (a Service's 4, a Command's 7); every other one the device did not take.
[[nodiscard]] inline bool ranAndFailed(client::Operation operation, std::uint8_t dispatch, std::uint8_t endpoint)
{
	return dispatch == 0 && ((operation == client::Operation::Service && endpoint == 4) ||
	                         (operation == client::Operation::Command && endpoint == 7));
}
// Whether a write or a call the router answered so may have been done all the same: it says that it had too
// little room, or an internal error, also when the setter, the Command or the Service has run and its answer
// could not be made. Nor does anybody know it of a number without a name here. May still change.
[[nodiscard]] bool mayHaveRun(client::Operation operation, std::uint8_t dispatch, std::uint8_t endpoint = 0);
// Whether a request turned away with this status only came too early: the
// session is in the middle of its work, or its queue has no place, or no room
// for so many bytes, just then. Asked again in a moment it is taken; nothing is
// wrong with it. Every other refusal is of the request itself, or the
// connection is at its end.
[[nodiscard]] inline bool passes(client::Status status)
{
	return status == client::Status::Busy || status == client::Status::QueueFull || status == client::Status::PayloadFull;
}

// Whether a request that ended with this status certainly never left this
// computer. A request that changes the device ends as OutcomeUnknown once it
// was handed off, whatever the cause, so any other status of it was never
// sent. A read keeps its cause: only the statuses that turn a request away
// before its handoff say so.
[[nodiscard]] inline bool neverSent(client::Status status, bool mutating)
{
	if (status == client::Status::Ok || status == client::Status::OutcomeUnknown)
		return false;
	if (mutating)
		return true;
	switch (status) {
		case client::Status::QueueFull:
		case client::Status::PayloadFull:
		case client::Status::NotAdmitted:
		case client::Status::ReadOnly:
		case client::Status::Closed:
		case client::Status::Busy:
		case client::Status::IdsExhausted:
		case client::Status::InvalidArgument:
		case client::Status::RecoveryRequired:
		case client::Status::Unsupported:
			return true;
		default:
			return false;
	}
}
// Why one that was never sent was not: a time out there is a wait for the
// connection, not the device.
[[nodiscard]] QString notSentWhy(client::Status status);
// A line of the Log for what was not done, "not sent · m/Rate is read-only": a reason that may be a sentence
// elsewhere, about the thing at that path, after the verb. May still change.
[[nodiscard]] QString because(const QString& verb, QString why, const QString& path);
// A write or a call that did not succeed, for the Log and for the words beside its control. Who reads "refused"
// asks again, so that is said only of what the device did not do. May still change.
struct NotDone {
	// Refused: known not done as it was asked. Unknown: it may have been done.
	Outcome outcome = Outcome::Refused;
	// "the device does not take this value"; "the device reported an internal error; it may have been written".
	QString why;
	// "refused · the device does not take this value", "failed on the device", "not sent · it waited too long
	// for the connection", "not confirmed · the reply was lost, and it may have run"; with the protocol's term
	// while those are shown.
	QString words;
};
[[nodiscard]] NotDone notDone(client::Status status, client::Operation operation, std::uint8_t dispatch, std::uint8_t endpoint,
                              const QString& path = {});
} // namespace telemetry::ux::status_words

#endif // TELEMETRY_UX_STATUSWORDS_HPP
