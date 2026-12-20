/*
 * @file ModbusMap.hpp
 * @brief A device's Modbus map and what is answered about it: state, problem, summary, values, export.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * MB-1c (the SDK's doc/ModbusMap.md, "The telemetry client"). One object says
 * the answers for both places a map comes from, so they cannot differ: the
 * provider holds one for the connected device (provider.modbusMap), and
 * ModbusMapFile fills one from the copy a project keeps (file.map). Telemetry
 * never speaks Modbus; it shows and exports the map.
 */
#ifndef TELEMETRY_UX_MODBUS_MAP_HPP
#define TELEMETRY_UX_MODBUS_MAP_HPP
#pragma once

#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QUrl>
#include <QtCore/QVariantMap>
#include <functional>
#include <memory>

namespace telemetry::ux {
namespace modbus_rows {
struct Map;
}

class ModbusMap final : public QObject {
	Q_OBJECT
	// "absent", "reading", "known" or "unreadable".
	Q_PROPERTY(QString state READ state NOTIFY changed)
	// Why the map is unreadable, one clause; empty otherwise.
	Q_PROPERTY(QString problem READ problem NOTIFY changed)
	// The map's header in words once known: "unit any · port 502 · high word
	// first · 31 values"; empty otherwise.
	Q_PROPERTY(QString summary READ summary NOTIFY changed)
	// The device's name for the export's file name and its Map sheet.
	Q_PROPERTY(QString deviceName READ deviceName WRITE setDeviceName NOTIFY changed)
public:
	// Where the map comes from; only the words of a refused export differ.
	enum class Source { Device, Project };

	explicit ModbusMap(Source source, QObject* parent = nullptr);
	~ModbusMap() override;

	QString state() const;
	QString problem() const;
	QString summary() const;
	QString deviceName() const;
	void setDeviceName(const QString& name);

	// How many values the map serves under a path in the one grammar - a
	// Field, a member or a group; "" the whole device.
	Q_INVOKABLE int values(const QString& scope) const;
	// The file name an export takes: "bench-a-modbus-2026-12-12.xlsx" after
	// deviceName; format is "xlsx" or "csv".
	Q_INVOKABLE QString exportName(const QString& format) const;
	// Writes the map's rows under scope ("" the whole device) to file, as an
	// Excel workbook ("xlsx") or CSV ("csv"): {saved, values, path} or
	// {saved: false, error} in words. Nothing is read from the device.
	Q_INVOKABLE QVariantMap save(const QString& scope, const QUrl& file, const QString& format) const;

	// For the module's own filling (ModbusMapRows.hpp is not installed).
	// A map joined when asked, to what stamp() says now: the rows are read
	// again when it changes, and after every set().
	void follow(std::function<quint64()> stamp, std::function<modbus_rows::Map()> join);
	void set(const QString& state, const QString& problem);
	// The rows are given.
	void set(const QString& state, const QString& problem, modbus_rows::Map rows);
	// The joined rows; none unless the state is "known".
	const modbus_rows::Map& rows() const;

Q_SIGNALS:
	void changed();

private:
	struct Impl;
	std::unique_ptr<Impl> d;
};
} // namespace telemetry::ux
#endif
