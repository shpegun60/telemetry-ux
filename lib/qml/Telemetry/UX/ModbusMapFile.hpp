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
 * reads them back into a ModbusMap, the object the provider holds for a
 * connected device (provider.modbusMap), so the same ModbusExportDialog
 * exports from either. Nothing here talks to a device.
 */
#ifndef TELEMETRY_UX_MODBUS_MAP_FILE_HPP
#define TELEMETRY_UX_MODBUS_MAP_FILE_HPP
#pragma once

#include "ModbusMap.hpp"
#include <QtCore/QByteArray>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <memory>

namespace telemetry::ux {
class ModbusMapFile final : public QObject {
	Q_OBJECT
	// The device's folder in a project ("<root>/devices/bench-a"); its
	// telemetry/descriptor.bin and telemetry/modbus.bin are read on set and on
	// reload(). Empty reads nothing.
	Q_PROPERTY(QString folder READ folder WRITE setFolder)
	// What they say, and the device's name for the export (map.deviceName).
	Q_PROPERTY(telemetry::ux::ModbusMap* map READ map CONSTANT)
public:
	explicit ModbusMapFile(QObject* parent = nullptr);
	~ModbusMapFile() override;

	QString folder() const;
	void setFolder(const QString& folder);
	ModbusMap* map() const;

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
