/*
 * @file FileDifference.cpp
 * @brief Of two small files with values in them the first value that is another, by its name.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "FileDifference.hpp"
#include <Telemetry/UX/FileContent.hpp>
#include <QtCore/QCoreApplication>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QStringList>
#include <algorithm>

namespace telemetry::ux {
namespace {
constexpr qsizetype atOnce = 1024 * 1024;

struct Found {
	QVariantMap first;
	int count = 0;

	void add(const QString& what, const QVariant& device, const QVariant& yours)
	{
		if (++count > 1)
			return;
		first.insert(QStringLiteral("what"), what);
		if (device.isValid())
			first.insert(QStringLiteral("device"), device);
		if (yours.isValid())
			first.insert(QStringLiteral("yours"), yours);
	}
	QVariantMap facts() const
	{
		auto out = first;
		if (count > 0)
			out.insert(QStringLiteral("more"), count - 1);
		return out;
	}
};

QVariant shortText(const QJsonValue& value)
{
	if (value.isUndefined())
		return {};
	auto text = value.isObject()  ? QStringLiteral("{\u2026}")
	            : value.isArray() ? QStringLiteral("[%1]").arg(value.toArray().size())
	            : value.isNull()  ? QStringLiteral("null")
	                              : value.toVariant().toString();
	return text.size() > 40 ? text.left(39) + QChar(0x2026) : text;
}

void compare(const QString& at, const QJsonValue& device, const QJsonValue& yours, Found& found)
{
	if (device == yours)
		return;
	if (device.isObject() && yours.isObject()) {
		const auto a = device.toObject(), b = yours.toObject();
		auto names = a.keys() + b.keys();
		names.sort();
		names.removeDuplicates();
		for (const auto& name : std::as_const(names))
			compare(at.isEmpty() ? name : at + QLatin1Char('.') + name, a.value(name), b.value(name), found);
	} else if (device.isArray() && yours.isArray() && device.toArray().size() == yours.toArray().size()) {
		for (qsizetype i = 0; i < device.toArray().size(); ++i)
			compare(QStringLiteral("%1[%2]").arg(at).arg(i), device.toArray().at(i), yours.toArray().at(i), found);
	} else {
		// The whole of it has no name of its own.
		found.add(!at.isEmpty() ? at
		          : device.isArray() && yours.isArray() ? QCoreApplication::translate("FileDifference", "the list")
		                                                : QCoreApplication::translate("FileDifference", "all of it"),
		          shortText(device), shortText(yours));
	}
}

void compare(const FileTableModel& device, const FileTableModel& yours, Found& found)
{
	if (device.fileHeadings() != yours.fileHeadings())
		return;
	if (device.rowCount() != yours.rowCount())
		return found.add(QCoreApplication::translate("FileDifference", "rows"), QString::number(device.rowCount()), QString::number(yours.rowCount()));
	const int columns = device.fileColumnCount();
	for (int row = 0; row < device.rowCount(); ++row)
		for (int column = 0; column < columns; ++column) {
			const auto &a = device.fileCell(row, column), &b = yours.fileCell(row, column);
			if (a == b)
				continue;
			// By what stands first in the row, as a person finds it; of a table with a name and a value that is enough.
			const auto name = column > 0 ? device.fileCell(row, 0) : QString{};
			found.add(name.isEmpty() ? QCoreApplication::translate("FileDifference", "row %L1, %2").arg(row + 1).arg(device.fileHeadings().value(column))
			          : columns == 2 ? name
			                         : QStringLiteral("%1, %2").arg(name, device.fileHeadings().value(column)),
			          a, b);
		}
}
} // namespace

QVariantMap fileDifference(const QString& name, const QByteArray& device, const QByteArray& yours)
{
	if (device == yours)
		return {{QStringLiteral("same"), true}};
	if (std::max(device.size(), yours.size()) > atOnce)
		return {};
	Found found;
	if (name.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive)) {
		QJsonParseError one, other;
		const auto a = QJsonDocument::fromJson(device, &one), b = QJsonDocument::fromJson(yours, &other);
		if (one.error == QJsonParseError::NoError && other.error == QJsonParseError::NoError)
			compare({}, a.isArray() ? QJsonValue(a.array()) : QJsonValue(a.object()), b.isArray() ? QJsonValue(b.array()) : QJsonValue(b.object()), found);
	} else if (name.endsWith(QStringLiteral(".csv"), Qt::CaseInsensitive)) {
		FileTableModel a, b;
		if (a.setText(QString::fromUtf8(device)) && b.setText(QString::fromUtf8(yours)))
			compare(a, b, found);
	}
	return found.facts();
}
} // namespace telemetry::ux
