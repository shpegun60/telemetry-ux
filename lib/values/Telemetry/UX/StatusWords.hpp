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
} // namespace telemetry::ux::status_words

#endif // TELEMETRY_UX_STATUSWORDS_HPP
