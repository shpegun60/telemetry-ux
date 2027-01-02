/*
 * @file StatusWords.cpp
 * @brief The one table of a session's statuses in plain words (S4-F).
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "StatusWords.hpp"
#include <Telemetry/UX/ProtocolTerms.hpp>
#include <QtCore/QCoreApplication>

namespace telemetry::ux::status_words {
namespace {
struct Entry {
	const char* words; // the plain clause, translated in the "StatusWords" context
	const char* name;  // the protocol's name, never translated
};

// Of a device made later than this program: the number is all there is to say of it.
constexpr Entry unknownNumber{QT_TRANSLATE_NOOP("StatusWords", "the device reported an error this program does not know (number %1)"), nullptr};

QString translated(const char* text)
{
	return text && *text ? QCoreApplication::translate("StatusWords", text) : QString();
}

// Every enumerator, so a new one fails to compile quietly into "refused".
Entry clientEntry(client::Status status)
{
	switch (status) {
		case client::Status::Ok:
			return {"", "Ok"};
		case client::Status::QueueFull:
			return {QT_TRANSLATE_NOOP("StatusWords", "the connection was busy"), "QueueFull"};
		case client::Status::PayloadFull:
			return {QT_TRANSLATE_NOOP("StatusWords", "the request was too large to send"), "PayloadFull"};
		case client::Status::NotAdmitted:
			return {QT_TRANSLATE_NOOP("StatusWords", "the connection does not allow it"), "NotAdmitted"};
		case client::Status::ReadOnly:
			return {QT_TRANSLATE_NOOP("StatusWords", "changes are off on this connection"), "ReadOnly"};
		case client::Status::Closed:
			return {QT_TRANSLATE_NOOP("StatusWords", "the connection was closed"), "Closed"};
		case client::Status::Cancelled:
			return {QT_TRANSLATE_NOOP("StatusWords", "it was cancelled"), "Cancelled"};
		case client::Status::Timeout:
			return {QT_TRANSLATE_NOOP("StatusWords", "the device did not answer in time"), "Timeout"};
		case client::Status::SessionLost:
			return {QT_TRANSLATE_NOOP("StatusWords", "the connection dropped"), "SessionLost"};
		case client::Status::OutcomeUnknown:
			return {QT_TRANSLATE_NOOP("StatusWords", "the reply was lost, and it may have run"), "OutcomeUnknown"};
		case client::Status::MalformedReply:
			return {QT_TRANSLATE_NOOP("StatusWords", "the device's reply was not a valid answer"), "MalformedReply"};
		case client::Status::TransportError:
			return {QT_TRANSLATE_NOOP("StatusWords", "the connection dropped"), "TransportError"};
		case client::Status::CodecError:
			return {QT_TRANSLATE_NOOP("StatusWords", "the reply could not be read"), "CodecError"};
		case client::Status::BufferTooSmall:
			return {QT_TRANSLATE_NOOP("StatusWords", "the reply was too large to take"), "BufferTooSmall"};
		case client::Status::InvalidArgument:
			return {QT_TRANSLATE_NOOP("StatusWords", "the request was not valid"), "InvalidArgument"};
		case client::Status::Busy:
			return {QT_TRANSLATE_NOOP("StatusWords", "the connection was busy"), "Busy"};
		case client::Status::RecoveryRequired:
			return {QT_TRANSLATE_NOOP("StatusWords", "the connection has to be opened again"), "RecoveryRequired"};
		case client::Status::IdsExhausted:
			return {QT_TRANSLATE_NOOP("StatusWords", "too many requests were waiting"), "IdsExhausted"};
		case client::Status::Unsupported:
			return {QT_TRANSLATE_NOOP("StatusWords", "the connection does not support it"), "Unsupported"};
	}
	return {QT_TRANSLATE_NOOP("StatusWords", "the request did not complete"), nullptr};
}

constexpr const char* notFound = QT_TRANSLATE_NOOP("StatusWords", "the device does not have it");
constexpr const char* unavailable = QT_TRANSLATE_NOOP("StatusWords", "it is unavailable on the device");
constexpr const char* busy = QT_TRANSLATE_NOOP("StatusWords", "the device was busy");
constexpr const char* failed = QT_TRANSLATE_NOOP("StatusWords", "it failed on the device");

// The router's answer (DispatchStatus): the same for every operation.
Entry dispatchEntry(std::uint8_t code)
{
	switch (code) {
		case 0:
			return {"", "Ok"};
		case 4:
			return {notFound, "NotFound"};
		case 5:
			return {QT_TRANSLATE_NOOP("StatusWords", "the device could not read the request"), "InvalidPayload"};
		case 6:
			return {QT_TRANSLATE_NOOP("StatusWords", "the answer was too large for the device"), "BufferTooSmall"};
		case 7:
			return {QT_TRANSLATE_NOOP("StatusWords", "the device had too little memory to run it"), "WorkspaceTooSmall"};
		case 8:
			return {QT_TRANSLATE_NOOP("StatusWords", "the device reported an internal error"), "InternalError"};
		case 9:
			return {unavailable, "Unavailable"};
		default:
			return unknownNumber;
	}
}

// The endpoint's answer, whose codes each operation numbers its own way
// (RpcMailboxV1 section 5; a read's are a ReadMany item's).
Entry endpointEntry(client::Operation operation, std::uint8_t code)
{
	switch (operation) {
		case client::Operation::FieldWrite:
			switch (code) {
				case 0: return {"", "Applied"};
				case 1: return {notFound, "NotFound"};
				case 2: return {QT_TRANSLATE_NOOP("StatusWords", "it is read-only on the device"), "ReadOnly"};
				case 3: return {QT_TRANSLATE_NOOP("StatusWords", "the device does not take this value"), "InvalidValue"};
				case 4: return {busy, "Busy"};
				case 5: return {unavailable, "Unavailable"};
				default: break;
			}
			break;
		case client::Operation::Command:
			switch (code) {
				case 0: return {"", "Executed"};
				case 1: return {"", "Accepted"};
				case 2: return {notFound, "NotFound"};
				case 3: return {unavailable, "Unavailable"};
				case 4: return {QT_TRANSLATE_NOOP("StatusWords", "the device expects other arguments"), "ArgumentCountMismatch"};
				case 5: return {QT_TRANSLATE_NOOP("StatusWords", "the device does not take these arguments"), "InvalidValue"};
				case 6: return {busy, "Busy"};
				case 7: return {failed, "Failed"};
				default: break;
			}
			break;
		case client::Operation::Service:
			switch (code) {
				case 0: return {"", "Ok"};
				case 1: return {QT_TRANSLATE_NOOP("StatusWords", "the device does not take these request values"), "InvalidArgument"};
				case 2: return {unavailable, "Unavailable"};
				case 3: return {busy, "Busy"};
				case 4: return {failed, "Failed"};
				default: break;
			}
			break;
		case client::Operation::FieldRead:
		case client::Operation::ReadMany:
			switch (code) {
				case 0: return {"", "Ok"};
				case 1: return {notFound, "NotFound"};
				case 2: return {QT_TRANSLATE_NOOP("StatusWords", "the device cannot send this type"), "UnsupportedType"};
				case 3: return {unavailable, "Unavailable"};
				case 4: return {QT_TRANSLATE_NOOP("StatusWords", "the device could not read it"), "ReadError"};
				default: break;
			}
			break;
		case client::Operation::Batch:
		case client::Operation::Resource:
			// No endpoint of their own: 0 is no refusal, any other code one without a name.
			if (code == 0)
				return {"", "Ok"};
			break;
	}
	return unknownNumber;
}

// What the device said in words; its number where it has none here.
QString answered(const Entry& entry, std::uint8_t code)
{
	const auto words = translated(entry.words);
	return entry.name ? words : words.arg(code);
}

const char* operationName(client::Operation operation)
{
	switch (operation) {
		case client::Operation::FieldWrite: return "FieldWrite";
		case client::Operation::Command: return "Command";
		case client::Operation::Service: return "Service";
		case client::Operation::FieldRead: return "FieldRead";
		case client::Operation::ReadMany: return "ReadMany";
		case client::Operation::Batch: return "Batch";
		case client::Operation::Resource: return "Resource";
	}
	return "endpoint";
}

// "client Timeout (7)"; an unnamed code keeps its number: "dispatch 12".
QString termOf(const char* scope, const Entry& entry, unsigned code)
{
	return entry.name ? QStringLiteral("%1 %2 (%3)").arg(QLatin1String(scope), QLatin1String(entry.name)).arg(code)
	                  : QStringLiteral("%1 %2").arg(QLatin1String(scope)).arg(code);
}
} // namespace

QString notSentWhy(client::Status status)
{
	if (status == client::Status::Timeout)
		return QCoreApplication::translate("StatusWords", "it waited too long for the connection");
	return why(status);
}

QString why(client::Status status)
{
	return translated(clientEntry(status).words);
}

QString term(client::Status status)
{
	return status == client::Status::Ok ? QString() : termOf("client", clientEntry(status), static_cast<unsigned>(status));
}

QString said(client::Status status)
{
	return protocol_terms::with(why(status), term(status));
}

QString why(client::Operation operation, std::uint8_t dispatchCode, std::uint8_t endpointCode)
{
	return dispatchCode != 0 ? answered(dispatchEntry(dispatchCode), dispatchCode) : answered(endpointEntry(operation, endpointCode), endpointCode);
}

bool mayHaveRun(client::Operation operation, std::uint8_t dispatchCode, std::uint8_t endpointCode)
{
	if (client::isReadOnly(operation))
		return false;
	return (dispatchCode >= 6 && dispatchCode <= 8) || !(dispatchCode != 0 ? dispatchEntry(dispatchCode) : endpointEntry(operation, endpointCode)).name;
}

QString term(client::Operation operation, std::uint8_t dispatchCode, std::uint8_t endpointCode)
{
	if (dispatchCode != 0)
		return termOf("dispatch", dispatchEntry(dispatchCode), dispatchCode);
	const auto entry = endpointEntry(operation, endpointCode);
	return entry.words && *entry.words ? termOf(operationName(operation), entry, endpointCode) : QString();
}

QString said(client::Operation operation, std::uint8_t dispatchCode, std::uint8_t endpointCode)
{
	return protocol_terms::with(why(operation, dispatchCode, endpointCode), term(operation, dispatchCode, endpointCode));
}

QString why(client::Status status, client::Operation operation, std::uint8_t dispatchCode, std::uint8_t endpointCode)
{
	return status != client::Status::Ok ? why(status) : why(operation, dispatchCode, endpointCode);
}

QString term(client::Status status, client::Operation operation, std::uint8_t dispatchCode, std::uint8_t endpointCode)
{
	return status != client::Status::Ok ? term(status) : term(operation, dispatchCode, endpointCode);
}

QString said(client::Status status, client::Operation operation, std::uint8_t dispatchCode, std::uint8_t endpointCode)
{
	return protocol_terms::with(why(status, operation, dispatchCode, endpointCode),
	                         term(status, operation, dispatchCode, endpointCode));
}

QString because(const QString& verb, QString why, const QString& path)
{
	if (why.endsWith(QLatin1Char('.')))
		why.chop(1);
	if (!why.startsWith(path) && why.size() > 1 && why[1].isLower())
		why[0] = why[0].toLower();
	return verb + QStringLiteral(" · ") + why;
}

NotDone notDone(client::Status status, client::Operation operation, std::uint8_t dispatchCode, std::uint8_t endpointCode, const QString& path)
{
	const auto tr = [](const char* words) { return QCoreApplication::translate("StatusWords", words); };
	const auto name = term(status, operation, dispatchCode, endpointCode);
	const bool answered = status == client::Status::Ok;
	if (status == client::Status::OutcomeUnknown || (answered && mayHaveRun(operation, dispatchCode, endpointCode))) {
		// 7 means "to run it" only when it has not run.
		const auto what = !answered           ? tr("the reply was lost")
		                  : dispatchCode == 7 ? tr("the device had too little memory for it")
		                                      : why(operation, dispatchCode, endpointCode);
		const auto reason = (operation == client::Operation::FieldWrite ? tr("%1; it may have been written") : tr("%1, and it may have run")).arg(what);
		return {Outcome::Unknown, reason, because(tr("not confirmed"), protocol_terms::with(reason, name), path)};
	}
	const auto reason = answered ? why(operation, dispatchCode, endpointCode) : notSentWhy(status);
	if (answered && ranAndFailed(operation, dispatchCode, endpointCode))
		return {Outcome::Refused, reason, protocol_terms::with(tr("failed on the device"), name)};
	return {Outcome::Refused, reason, because(answered ? tr("refused") : tr("not sent"), protocol_terms::with(reason, name), path)};
}
} // namespace telemetry::ux::status_words
