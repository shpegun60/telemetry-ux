/*
 * @file Wording.cpp
 * @brief The developer view's one switch for the process (S4-F).
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "Wording.hpp"
#include <QtCore/QList>
#include <QtCore/QPointer>
#include <atomic>

namespace telemetry::ux {
namespace {
std::atomic<bool> shown{false};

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
	return shown.load(std::memory_order_relaxed);
}

void Wording::showTerms(bool on)
{
	if (shown.exchange(on, std::memory_order_relaxed) == on)
		return;
	const auto all = instances();
	for (const auto& one : all)
		if (one)
			Q_EMIT one->protocolTermsChanged();
}

QString Wording::withTerm(const QString& words, const QString& term)
{
	if (!termsShown() || term.isEmpty())
		return words;
	return words.isEmpty() ? QStringLiteral("[%1]").arg(term) : QStringLiteral("%1 [%2]").arg(words, term);
}
} // namespace telemetry::ux
