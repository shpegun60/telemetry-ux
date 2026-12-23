// What a host hands a panel as `provider` (UX-4a, UX-4b, UX-4c; doc/AC1H_API_DESIGN.md of the
// client, section 3): an optional convenience that only supplies the default
// of each facet property a panel has. A host may set the facets directly and
// never make one. A facet a provider does not offer is null. MIT.
#ifndef TELEMETRY_UX_PANEL_PROVIDER_HPP
#define TELEMETRY_UX_PANEL_PROVIDER_HPP
#pragma once
#include <Telemetry/UX/BatchList.hpp>
#include <Telemetry/UX/DeviceTree.hpp>
#include <Telemetry/UX/EndpointDetails.hpp>
#include <Telemetry/UX/ModbusMap.hpp>
#include <Telemetry/UX/PlotFeed.hpp>
#include <Telemetry/UX/TreeDrops.hpp>
#include <Telemetry/UX/ValueDeclarations.hpp>
#include <Telemetry/UX/WatchValues.hpp>
#include <QtCore/QObject>
#include <QtQml/qqmlregistration.h>

namespace telemetry::ux {

class PanelProvider : public QObject {
	Q_OBJECT
	QML_ELEMENT
	QML_UNCREATABLE("A host provides it.")
	// The device's Modbus map: the Modbus line, the count and the export.
	Q_PROPERTY(telemetry::ux::ModbusMap* modbusMap READ modbusMap CONSTANT)
	// The Device tree: the endpoints, the selection and, as tree.previews, the
	// values in the rows (UX-4b).
	Q_PROPERTY(telemetry::ux::DeviceTree* tree READ tree CONSTANT)
	// A drag from the Device tree onto a panel.
	Q_PROPERTY(telemetry::ux::TreeDrops* drops READ drops CONSTANT)
	// What the device declares of a value: unit, range, step, default.
	Q_PROPERTY(telemetry::ux::ValueDeclarations* declarations READ declarations CONSTANT)
	// The selected endpoint as Details shows it: values, request, response and,
	// as details.fieldActions and details.calls, what it can do (UX-4c).
	Q_PROPERTY(telemetry::ux::EndpointDetails* details READ details CONSTANT)
	// The Watchlist's values and, as watch.formats, watch.limits and watch.sets,
	// its optional abilities (UX-4d).
	Q_PROPERTY(telemetry::ux::WatchValues* watch READ watch CONSTANT)
	// The live Plot's data and its "+ Value" (UX-4e).
	Q_PROPERTY(telemetry::ux::PlotFeed* plot READ plot CONSTANT)
	// The Batch (UX-4e).
	Q_PROPERTY(telemetry::ux::BatchList* batch READ batch CONSTANT)
public:
	explicit PanelProvider(QObject* parent = nullptr) : QObject(parent) {}

	virtual ModbusMap* modbusMap() const { return nullptr; }
	virtual DeviceTree* tree() const { return nullptr; }
	virtual TreeDrops* drops() const { return nullptr; }
	virtual ValueDeclarations* declarations() const { return nullptr; }
	virtual EndpointDetails* details() const { return nullptr; }
	virtual WatchValues* watch() const { return nullptr; }
	virtual PlotFeed* plot() const { return nullptr; }
	virtual BatchList* batch() const { return nullptr; }

Q_SIGNALS:
	void changed();
};

} // namespace telemetry::ux
#endif
