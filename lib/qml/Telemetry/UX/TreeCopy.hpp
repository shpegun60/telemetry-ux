/*
 * @file TreeCopy.hpp
 * @brief Copy of a viewer's tree as text, JSON or TSV, bounded, and its words.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * The Descriptor and Values viewers copy a row, or everything shown, three
 * ways and stop at a bound of rows, saying so in the copy and to the view.
 * The walks are each one's own; the three formats' frame is here.
 */
#ifndef TELEMETRY_UX_TREE_COPY_HPP
#define TELEMETRY_UX_TREE_COPY_HPP
#pragma once

#include <Telemetry/UX/SchemaText.hpp>
#include <QtCore/QCoreApplication>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QString>

namespace telemetry::ux::tree_copy {
// The last line of a copy that reached its bound of rows.
inline QString cutShort(std::size_t bound)
{
	return QCoreApplication::translate("TreeCopy", "… copied the first %L1 rows; the rest was not copied").arg(bound);
}

// What the view says after a copy: empty after a whole one.
inline QString note(bool cut, std::size_t bound)
{
	return cut ? QCoreApplication::translate("TreeCopy", "Copied the first %L1 rows; the rest was not copied.").arg(bound)
	           : QString{};
}

// The copy in `format`: "json" (fillJson puts the nodes into the object), "tsv"
// (tsv() is the whole table) or else indented text (lines()). The note of a
// cut is added after the walk, which is what tells whether the bound was reached.
template<class FillJson, class Tsv, class Lines>
QString text(const QString& format, schema_text::RowBudget& budget, bool& cut, std::size_t bound, FillJson&& fillJson,
             Tsv&& tsv, Lines&& lines)
{
	if (format == QStringLiteral("json")) {
		QJsonObject object;
		fillJson(object);
		if ((cut = budget.cut))
			object.insert(QStringLiteral("…"), cutShort(bound));
		return QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Indented));
	}
	auto out = format == QStringLiteral("tsv") ? tsv() : lines();
	if ((cut = budget.cut))
		out += cutShort(bound) + QLatin1Char('\n');
	return out;
}
} // namespace telemetry::ux::tree_copy
#endif
