/*
 * @file ModbusMapFile.hpp
 * @brief A device's Modbus map read from the copy a project keeps, for an export without the device.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * MB-1c's offline part (the SDK's doc/ModbusMap.md, "The telemetry client"):
 * with a project open, a host keeps the descriptor and the Modbus map a
 * connection read in a folder it chooses, as telemetry/descriptor.bin and
 * telemetry/modbus.bin (keep()) - the client keeps them in its project's
 * .telemetry/models/<device>/, apart from the files a Download brings. This
 * reads them back and answers the ModbusMap facet as the provider's does -
 * state, summary, values, exportName, exportTo - so the same
 * ModbusExportDialog exports from either. Nothing here talks to a device.
 */
#ifndef TELEMETRY_UX_MODBUS_MAP_FILE_HPP
#define TELEMETRY_UX_MODBUS_MAP_FILE_HPP
#pragma once

#include <Telemetry/UX/ModbusMap.hpp>
#include <QtCore/QByteArray>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QUrl>
#include <QtCore/QVariantMap>
#include <memory>

namespace telemetry::ux {
class ModbusMapFile final : public ModbusMap {
	Q_OBJECT
	// The device's folder in a project ("<root>/devices/bench-a"); its
	// telemetry/descriptor.bin and telemetry/modbus.bin are read on set and on
	// reload(). Empty reads nothing.
	Q_PROPERTY(QString folder READ folder WRITE setFolder NOTIFY changed)
	// The device's name for the export's file name and its Map sheet.
	Q_PROPERTY(QString deviceName READ deviceName WRITE setDeviceName NOTIFY changed)
public:
	explicit ModbusMapFile(QObject* parent = nullptr);
	~ModbusMapFile() override;

	QString folder() const;
	void setFolder(const QString& folder);
	QString deviceName() const;
	void setDeviceName(const QString& name);
	// The facet: state is "absent" (no folder, or no map kept in it), "known"
	// or "unreadable".
	QString state() const override;
	QString problem() const override;
	QString summary() const override;
	QString line(const QString& path) const override;
	QStringList facts(const QString& path) const override;
	int values(const QString& scope) const override;
	QString exportName(const QString& format) const override;
	QVariantMap exportTo(const QString& scope, const QUrl& file, const QString& format) const override;
	// The names this class answered under before it was a facet, for C++ (not
	// QML): each is the facet member of the same meaning.
	QString modbusMapState() const { return state(); }
	QString modbusMapProblem() const { return problem(); }
	QString modbusMapSummary() const { return summary(); }
	int modbusValues(const QString& scope) const { return values(scope); }
	QString modbusExportName(const QString& format) const { return exportName(format); }
	QVariantMap exportModbusMap(const QString& scope, const QUrl& file, const QString& format) const
	{
		return exportTo(scope, file, format);
	}

	// Reads the folder's two files again.
	Q_INVOKABLE void reload();

	// Writes what a connection read into folder/telemetry/: descriptor.bin,
	// and modbus.bin when map is not empty (an old copy of it removed when it
	// is). False with the reason when a file cannot be written.
	static bool keep(const QString& folder, const QByteArray& descriptor, const QByteArray& map, QString& error);

private:
	struct Impl;
	std::unique_ptr<Impl> d;
};
} // namespace telemetry::ux
#endif
