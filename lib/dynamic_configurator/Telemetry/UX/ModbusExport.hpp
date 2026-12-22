/*
 * @file ModbusExport.hpp
 * @brief A device's Modbus map as a file for whoever configures the SCADA: CSV, or an Excel workbook.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * The rows of modbus_rows, written as the SDK's doc/ModbusMap.md lays the
 * export out: one row per served value with its address in both numberings,
 * the table and function codes, the path, name and type, the served type and
 * scale, the registers, the access, the unit, range and default, the origin,
 * and a mark on a Field past one request. CSV is one header row and the
 * rows (UTF-8 with a BOM, so Excel opens it as UTF-8); each row also names the
 * unit id and word order, which every importer needs. Excel is a workbook of
 * its own making - a Map sheet with the device, the scope, the unit id, the
 * port, the word order and the map's hash, then a sheet per table, each with
 * a bold header row, frozen panes and a filter. No library: an xlsx is a zip of
 * a few XML parts, stored here uncompressed. Internal to the module.
 */
#ifndef TELEMETRY_UX_MODBUS_EXPORT_HPP
#define TELEMETRY_UX_MODBUS_EXPORT_HPP
#pragma once

#include "ModbusMapRows.hpp"
#include <QtCore/QByteArray>
#include <QtCore/QDateTime>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QUrl>
#include <QtCore/QVariantMap>
#include <QtCore/QVector>

namespace telemetry::ux::modbus_export {
// What the file says about the map besides its rows.
struct Facts {
	QString device;   // the device's name, or "" for none known
	QString scope;    // the node exported, "" the whole device
	QDateTime when;   // the moment of the export
	protocol::modbus_map::Header header;
};

// The column titles, in order: "Address", "Modicon", "Table", ...
QStringList columns();
// One row's cells as text, in columns()' order.
QStringList cells(const modbus_rows::Row& row);

// The file's bytes.
QByteArray csv(const QVector<modbus_rows::Row>& rows, const Facts& facts);
QByteArray xlsx(const QVector<modbus_rows::Row>& rows, const Facts& facts);

// Writes the rows of a map under scope to file as "xlsx" or "csv":
// {saved, values, path} or {saved: false, error} in words. map's problem, an
// empty scope's rows or no file chosen are said, nothing written.
QVariantMap save(const modbus_rows::Map& map, const QString& device, const QString& scope, const QUrl& file,
                 const QString& format);

// A file name for the export: "bench-a-modbus-2026-12-12.xlsx"; the device's
// name cut to what a file name can hold, "device" for none.
QString fileName(const QString& device, const QDate& date, const QString& suffix);

// A zip of stored (uncompressed) entries, in order: what xlsx() writes, for a
// check to read back. Each entry is {name, bytes}.
struct Entry {
	QString name;
	QByteArray bytes;
};
QByteArray zip(const QVector<Entry>& entries, const QDateTime& when);
// The entries of a zip zip() wrote (stored only); empty for anything else.
QVector<Entry> unzip(const QByteArray& bytes);
} // namespace telemetry::ux::modbus_export
#endif
