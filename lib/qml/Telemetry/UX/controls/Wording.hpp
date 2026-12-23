/*
 * @file Wording.hpp
 * @brief Plain words, and the developer view that also names the protocol's terms (S4-F).
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * Every status the library says - why a read did not finish, why the device
 * refused a write, why a file did not arrive - is said in plain words from one
 * table (StatusWords for a session's operations, FileStatusWords for a
 * device's files): no numbers, no enumerator names. A developer may want the
 * protocol's own term beside them, as the SDK and a trace name it; with
 * protocolTerms on, each sentence made from then on carries it in brackets:
 * "Couldn't write: the device does not take this value [endpoint InvalidValue (3)]."
 *
 * One switch for the process, off by default: a host shows it as a setting
 * and keeps it. A C++ host without QML calls showTerms(). Texts already made
 * keep their words; the switch applies to the next ones. A host calls
 * registerQmlTypes() first.
 */
#ifndef TELEMETRY_UX_WORDING_HPP
#define TELEMETRY_UX_WORDING_HPP
#pragma once

#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtQml/qqmlregistration.h>

namespace telemetry::ux {
class Wording : public QObject {
	Q_OBJECT
	QML_ELEMENT
	QML_SINGLETON
	// The developer view: a status in plain words also names the protocol's term.
	Q_PROPERTY(bool protocolTerms READ protocolTerms WRITE setProtocolTerms NOTIFY protocolTermsChanged)

public:
	explicit Wording(QObject* parent = nullptr);
	~Wording() override;

	bool protocolTerms() const noexcept;
	void setProtocolTerms(bool on);

	// The same switch, for C++.
	static bool termsShown() noexcept;
	static void showTerms(bool on);
	// The words, and while the terms are shown the term after them in
	// brackets: "the device did not answer in time [client Timeout (7)]".
	static QString withTerm(const QString& words, const QString& term);

Q_SIGNALS:
	void protocolTermsChanged();
};
} // namespace telemetry::ux

#endif // TELEMETRY_UX_WORDING_HPP
