/*
 * @file SentChange.hpp
 * @brief One change that was sent to a device, as an outcome tells it to whoever keeps account of the unanswered.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * `changes` of DynamicConfiguratorProvider::operationOutcome() and batchOutcome() is a list of these.
 */
#ifndef TELEMETRY_UX_SENT_CHANGE_HPP
#define TELEMETRY_UX_SENT_CHANGE_HPP
#pragma once
#include <QtCore/QString>
#include <QtCore/QVariantMap>

namespace telemetry::ux::sent_change {
// category: 1 a Field's write, 2 a Command, 3 a Service. values as the Log has them, "= 1500", "(2, 3)".
// lost: its answer did not come. One that says nothing certain, an internal error, is an answer.
inline QVariantMap map(int category, const QString& path, const QString& values, bool lost)
{
	return {{QStringLiteral("category"), category}, {QStringLiteral("path"), path}, {QStringLiteral("values"), values}, {QStringLiteral("lost"), lost}};
}
} // namespace telemetry::ux::sent_change
#endif
