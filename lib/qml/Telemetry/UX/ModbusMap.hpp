// The device's Modbus map as a panel reads it (UX-4a; doc/AC1H_API_DESIGN.md of
// the client, section 3): the state of the map, the Modbus line of a value,
// how many values serve under a scope, and the export. Telemetry never speaks
// Modbus; a backend that keeps a map - DynamicConfiguratorProvider's, a
// project's ModbusMapFile, a host's own - answers these and a panel shows and
// exports it. MIT.
#ifndef TELEMETRY_UX_MODBUS_MAP_HPP
#define TELEMETRY_UX_MODBUS_MAP_HPP
#pragma once
#include <Telemetry/UX/PanelFacet.hpp>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QUrl>
#include <QtCore/QVariantMap>

namespace telemetry::ux {

class ModbusMap : public PanelFacet {
	Q_OBJECT
	QML_ELEMENT
	QML_UNCREATABLE("A backend provides it.")
	// "absent", "reading", "known" or "unreadable".
	Q_PROPERTY(QString state READ state NOTIFY changed)
	// Why the map is unreadable, one clause; empty otherwise.
	Q_PROPERTY(QString problem READ problem NOTIFY changed)
	// The map's header in words once known ("unit any · port 502 · high word
	// first · 31 values"); empty otherwise.
	Q_PROPERTY(QString summary READ summary NOTIFY changed)
public:
	explicit ModbusMap(QObject* parent = nullptr) : PanelFacet(parent) {}

	virtual QString state() const = 0;
	virtual QString problem() const { return {}; }
	virtual QString summary() const { return {}; }

	// Where a Modbus master reads the value or Field at path, in words
	// ("Holding 0x0000 · 40001 · FC 03/06/16"); empty where the map serves
	// nothing.
	Q_INVOKABLE virtual QString line(const QString& path) const
	{
		Q_UNUSED(path)
		return {};
	}
	// The same as the facts beside a table say it, one a line: {"Holding
	// 0x0005-0x0007", "40006-40008, 3 registers", "FC 03, 06, 16"}. Empty,
	// the default: the panel shows line() as it is.
	Q_INVOKABLE virtual QStringList facts(const QString& path) const
	{
		Q_UNUSED(path)
		return {};
	}
	// How many values the map serves at or under scope ("" the whole device).
	Q_INVOKABLE virtual int values(const QString& scope) const = 0;
	// The file name an export of format ("xlsx" or "csv") takes.
	Q_INVOKABLE virtual QString exportName(const QString& format) const = 0;
	// Saves what the map serves under scope; {saved, path, values} or
	// {saved: false, error}.
	Q_INVOKABLE virtual QVariantMap exportTo(const QString& scope, const QUrl& file, const QString& format) const = 0;
};

} // namespace telemetry::ux
#endif
