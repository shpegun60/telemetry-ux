/*
 * @file ProtocolTerms.cpp
 * @brief The developer view's one switch for the process (S4-F).
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "ProtocolTerms.hpp"
#include <atomic>

namespace telemetry::ux::protocol_terms {
namespace {
std::atomic<bool> on{false};
} // namespace

bool shown() noexcept
{
	return on.load(std::memory_order_relaxed);
}

bool show(bool shown) noexcept
{
	return on.exchange(shown, std::memory_order_relaxed);
}

QString with(const QString& words, const QString& term)
{
	if (!shown() || term.isEmpty())
		return words;
	return words.isEmpty() ? QStringLiteral("[%1]").arg(term) : QStringLiteral("%1 [%2]").arg(words, term);
}
} // namespace telemetry::ux::protocol_terms
