// What a host hands a panel as `provider` (UX-4a; doc/AC1H_API_DESIGN.md of the
// client, section 3): an optional convenience that only supplies the default
// of each facet property a panel has. A host may set the facets directly and
// never make one. A facet a provider does not offer is null. MIT.
#ifndef TELEMETRY_UX_PANEL_PROVIDER_HPP
#define TELEMETRY_UX_PANEL_PROVIDER_HPP
#pragma once
#include "BatchList.hpp"
#include "ModbusMap.hpp"
#include "PlotFeed.hpp"
#include <QtCore/QObject>
#include <QtQml/qqmlregistration.h>

namespace telemetry::ux {

class PanelProvider : public QObject {
	Q_OBJECT
	QML_ELEMENT
	QML_UNCREATABLE("A host provides it.")
	// The device's Modbus map: the Modbus line, the count and the export.
	Q_PROPERTY(telemetry::ux::ModbusMap* modbusMap READ modbusMap CONSTANT)
	// The live Plot's data and its "+ Value" (UX-4e).
	Q_PROPERTY(telemetry::ux::PlotFeed* plot READ plot CONSTANT)
	// The Batch (UX-4e).
	Q_PROPERTY(telemetry::ux::BatchList* batch READ batch CONSTANT)
public:
	explicit PanelProvider(QObject* parent = nullptr) : QObject(parent) {}

	virtual ModbusMap* modbusMap() const { return nullptr; }
	virtual PlotFeed* plot() const { return nullptr; }
	virtual BatchList* batch() const { return nullptr; }

Q_SIGNALS:
	void changed();
};

} // namespace telemetry::ux
#endif
