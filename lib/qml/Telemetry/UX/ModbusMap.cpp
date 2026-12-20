/*
 * @file ModbusMap.cpp
 * @brief A device's Modbus map and what is answered about it.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "ModbusMap.hpp"
#include "ModbusExport.hpp"
#include "ModbusMapRows.hpp"
#include <QtCore/QDate>
#include <QtCore/QStringList>

namespace telemetry::ux {
struct ModbusMap::Impl {
	Source source;
	QString state = QStringLiteral("absent"), problem, deviceName;
	std::function<quint64()> stamp;
	std::function<modbus_rows::Map()> join;
	mutable modbus_rows::Map map;
	mutable quint64 builtFor = 0;
	mutable bool built = false;

	bool known() const { return state == QLatin1String("known"); }
};

ModbusMap::ModbusMap(Source source, QObject* parent) : QObject(parent), d(std::make_unique<Impl>())
{
	d->source = source;
}

ModbusMap::~ModbusMap() = default;

void ModbusMap::follow(std::function<quint64()> stamp, std::function<modbus_rows::Map()> join)
{
	d->stamp = std::move(stamp);
	d->join = std::move(join);
	d->built = false;
}

void ModbusMap::set(const QString& state, const QString& problem)
{
	d->state = state;
	d->problem = problem;
	d->built = false;
	Q_EMIT changed();
}

void ModbusMap::set(const QString& state, const QString& problem, modbus_rows::Map rows)
{
	d->map = std::move(rows);
	d->builtFor = 0;
	d->built = true;
	d->state = state;
	d->problem = problem;
	Q_EMIT changed();
}

const modbus_rows::Map& ModbusMap::rows() const
{
	static const modbus_rows::Map none;
	if (!d->known())
		return none;
	if (d->join) {
		const quint64 now = d->stamp ? d->stamp() : 0;
		if (!d->built || d->builtFor != now) {
			d->map = d->join();
			d->builtFor = now;
			d->built = true;
		}
	}
	return d->map;
}

QString ModbusMap::state() const
{
	return d->state;
}

QString ModbusMap::problem() const
{
	// The session checks what the SDK can; the rows check the join again, so
	// a map they cannot read says why here too.
	return d->known() ? rows().problem : d->problem;
}

QString ModbusMap::summary() const
{
	if (!d->known())
		return {};
	const auto& map = rows();
	if (!map.problem.isEmpty())
		return {};
	const auto& header = map.header;
	QStringList parts{header.unitId == 0 ? tr("unit any") : tr("unit %1").arg(header.unitId)};
	if (header.tcpPort != 0)
		parts << tr("port %1").arg(header.tcpPort);
	parts << modbus_rows::wordOrderWords(header.wordOrder)
	      << (map.rows.size() == 1 ? tr("1 value") : tr("%1 values").arg(map.rows.size()));
	return parts.join(QStringLiteral(" · "));
}

QString ModbusMap::deviceName() const
{
	return d->deviceName;
}

void ModbusMap::setDeviceName(const QString& name)
{
	if (d->deviceName == name)
		return;
	d->deviceName = name;
	Q_EMIT changed();
}

int ModbusMap::values(const QString& scope) const
{
	return d->known() ? int(modbus_rows::under(rows().rows, scope).size()) : 0;
}

QString ModbusMap::exportName(const QString& format) const
{
	return modbus_export::fileName(d->deviceName, QDate::currentDate(),
	                               format == QLatin1String("csv") ? QStringLiteral("csv") : QStringLiteral("xlsx"));
}

QVariantMap ModbusMap::save(const QString& scope, const QUrl& file, const QString& format) const
{
	if (!d->known()) {
		QString error;
		if (d->source == Source::Device)
			error = tr("The device publishes no Modbus map.");
		else
			error = d->problem.isEmpty() ? tr("The project keeps no Modbus map for this device.")
			                             : tr("The kept Modbus map cannot be read: %1.").arg(d->problem);
		return {{QStringLiteral("saved"), false}, {QStringLiteral("error"), error}};
	}
	return modbus_export::save(rows(), d->deviceName, scope, file, format);
}
} // namespace telemetry::ux
