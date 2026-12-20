/*
 * @file ModbusMapFile.cpp
 * @brief A device's Modbus map read from the copy a project keeps.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "ModbusMapFile.hpp"
#include "ModbusMapRows.hpp"
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QSaveFile>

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
	QString folder;
	ModbusMap* map = nullptr;
};

ModbusMapFile::ModbusMapFile(QObject* parent) : QObject(parent), d(std::make_unique<Impl>())
{
	d->map = new ModbusMap(ModbusMap::Source::Project, this);
}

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

ModbusMap* ModbusMapFile::map() const
{
	return d->map;
}

void ModbusMapFile::reload()
{
	modbus_rows::Map rows;
	QString state = QStringLiteral("absent"), problem;
	const auto where = telemetryFolder(d->folder);
	QByteArray descriptor, bytes;
	if (!d->folder.isEmpty() && QFile::exists(QDir(where).filePath(QStringLiteral("modbus.bin")))) {
		if (!readAll(QDir(where).filePath(QStringLiteral("modbus.bin")), mapLimit, bytes)) {
			state = QStringLiteral("unreadable");
			problem = tr("its modbus.bin cannot be read");
		} else if (!readAll(QDir(where).filePath(QStringLiteral("descriptor.bin")), descriptorLimit, descriptor)) {
			state = QStringLiteral("unreadable");
			problem = tr("no descriptor is kept beside its modbus.bin");
		} else if (!bytes.isEmpty()) {
			rows = modbus_rows::read(descriptor, {reinterpret_cast<const std::byte*>(bytes.constData()),
			                                      std::size_t(bytes.size())});
			state = rows.problem.isEmpty() ? QStringLiteral("known") : QStringLiteral("unreadable");
			problem = rows.problem;
		}
	}
	d->map->set(state, problem, std::move(rows));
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
