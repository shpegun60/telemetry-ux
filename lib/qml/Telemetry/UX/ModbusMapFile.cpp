/*
 * @file ModbusMapFile.cpp
 * @brief A device's Modbus map read from the copy a project keeps.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "ModbusMapFile.hpp"
#include "ModbusExport.hpp"
#include "ModbusMapRows.hpp"
#include <QtCore/QDate>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QSaveFile>
#include <QtCore/QStringList>

namespace telemetry::ux {
namespace {
// What a copy may be: a descriptor and a map past these are not read.
constexpr qint64 descriptorLimit = 16 * 1024 * 1024;
constexpr qint64 mapLimit = qint64(protocol::modbus_map::maxBytes);

QString telemetryFolder(const QString& folder)
{
	return QDir(folder).filePath(QStringLiteral("telemetry"));
}

bool readAll(const QString& path, qint64 limit, QByteArray& out)
{
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly) || file.size() > limit)
		return false;
	out = file.readAll();
	return true;
}
} // namespace

struct ModbusMapFile::Impl {
	QString folder, deviceName, state = QStringLiteral("absent"), problem;
	modbus_rows::Map map;
};

ModbusMapFile::ModbusMapFile(QObject* parent) : QObject(parent), d(std::make_unique<Impl>()) {}

ModbusMapFile::~ModbusMapFile() = default;

QString ModbusMapFile::folder() const
{
	return d->folder;
}

void ModbusMapFile::setFolder(const QString& folder)
{
	if (d->folder == folder)
		return;
	d->folder = folder;
	reload();
}

QString ModbusMapFile::deviceName() const
{
	return d->deviceName;
}

void ModbusMapFile::setDeviceName(const QString& name)
{
	if (d->deviceName == name)
		return;
	d->deviceName = name;
	Q_EMIT modbusMapChanged();
}

QString ModbusMapFile::modbusMapState() const
{
	return d->state;
}

QString ModbusMapFile::modbusMapProblem() const
{
	return d->problem;
}

QString ModbusMapFile::modbusMapSummary() const
{
	if (d->state != QLatin1String("known"))
		return {};
	const auto& header = d->map.header;
	QStringList parts{header.unitId == 0 ? tr("unit any") : tr("unit %1").arg(header.unitId)};
	if (header.tcpPort != 0)
		parts << tr("port %1").arg(header.tcpPort);
	parts << modbus_rows::wordOrderWords(header.wordOrder)
	      << (d->map.rows.size() == 1 ? tr("1 value") : tr("%1 values").arg(d->map.rows.size()));
	return parts.join(QStringLiteral(" · "));
}

void ModbusMapFile::reload()
{
	auto& p = *d;
	p.map = {};
	p.problem.clear();
	p.state = QStringLiteral("absent");
	const auto where = telemetryFolder(p.folder);
	QByteArray descriptor, bytes;
	if (!p.folder.isEmpty() && QFile::exists(QDir(where).filePath(QStringLiteral("modbus.bin")))) {
		if (!readAll(QDir(where).filePath(QStringLiteral("modbus.bin")), mapLimit, bytes)) {
			p.state = QStringLiteral("unreadable");
			p.problem = tr("its modbus.bin cannot be read");
		} else if (!readAll(QDir(where).filePath(QStringLiteral("descriptor.bin")), descriptorLimit, descriptor)) {
			p.state = QStringLiteral("unreadable");
			p.problem = tr("no descriptor is kept beside its modbus.bin");
		} else if (!bytes.isEmpty()) {
			p.map = modbus_rows::read(descriptor, {reinterpret_cast<const std::byte*>(bytes.constData()),
			                                       std::size_t(bytes.size())});
			p.state = p.map.problem.isEmpty() ? QStringLiteral("known") : QStringLiteral("unreadable");
			p.problem = p.map.problem;
		}
	}
	Q_EMIT modbusMapChanged();
}

int ModbusMapFile::modbusValues(const QString& scope) const
{
	return d->state == QLatin1String("known") ? int(modbus_rows::under(d->map.rows, scope).size()) : 0;
}

QString ModbusMapFile::modbusExportName(const QString& format) const
{
	return modbus_export::fileName(d->deviceName, QDate::currentDate(),
	                               format == QLatin1String("csv") ? QStringLiteral("csv") : QStringLiteral("xlsx"));
}

QVariantMap ModbusMapFile::exportModbusMap(const QString& scope, const QUrl& file, const QString& format) const
{
	if (d->state != QLatin1String("known"))
		return {{QStringLiteral("saved"), false},
		        {QStringLiteral("error"), d->problem.isEmpty() ? tr("The project keeps no Modbus map for this device.")
		                                                       : tr("The kept Modbus map cannot be read: %1.").arg(d->problem)}};
	return modbus_export::save(d->map, d->deviceName, scope, file, format);
}

bool ModbusMapFile::keep(const QString& folder, const QByteArray& descriptor, const QByteArray& map, QString& error)
{
	const auto where = telemetryFolder(folder);
	if (folder.isEmpty() || !QDir().mkpath(where)) {
		error = tr("%1 cannot be made").arg(QDir::toNativeSeparators(where));
		return false;
	}
	const auto write = [&](const QString& name, const QByteArray& bytes) {
		const auto path = QDir(where).filePath(name);
		QFile current(path);
		if (current.open(QIODevice::ReadOnly) && current.size() == bytes.size() && current.readAll() == bytes)
			return true;
		current.close();
		QSaveFile file(path);
		if (file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit())
			return true;
		error = tr("%1 cannot be written: %2").arg(QDir::toNativeSeparators(path), file.errorString());
		return false;
	};
	if (!write(QStringLiteral("descriptor.bin"), descriptor))
		return false;
	if (map.isEmpty()) {
		QFile::remove(QDir(where).filePath(QStringLiteral("modbus.bin")));
		return true;
	}
	return write(QStringLiteral("modbus.bin"), map);
}
} // namespace telemetry::ux
