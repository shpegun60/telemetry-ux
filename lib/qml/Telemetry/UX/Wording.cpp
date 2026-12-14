/*
 * @file Wording.cpp
 * @brief The developer view's one switch for the process (S4-F).
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "Wording.hpp"
#include <Telemetry/UX/ProtocolTerms.hpp>
#include <QtCore/QList>
#include <QtCore/QPointer>

namespace telemetry::ux {
namespace {
// Every engine makes its own singleton; each hears the switch.
QList<QPointer<Wording>>& instances()
{
	static QList<QPointer<Wording>> list;
	return list;
}
} // namespace

Wording::Wording(QObject* parent) : QObject(parent)
{
	instances().append(this);
}

Wording::~Wording()
{
	instances().removeAll(this);
}

bool Wording::protocolTerms() const noexcept
{
	return termsShown();
}

void Wording::setProtocolTerms(bool on)
{
	showTerms(on);
}

bool Wording::termsShown() noexcept
{
	return protocol_terms::shown();
}

void Wording::showTerms(bool on)
{
	if (protocol_terms::show(on) == on)
		return;
	const auto all = instances();
	for (const auto& one : all)
		if (one)
			Q_EMIT one->protocolTermsChanged();
}

QString Wording::withTerm(const QString& words, const QString& term)
{
	return protocol_terms::with(words, term);
}
} // namespace telemetry::ux
