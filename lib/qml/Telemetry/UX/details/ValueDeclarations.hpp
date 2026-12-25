// What a device declares about a value: its unit, range, step and default
// (UX-4b; doc/AC1H_API_DESIGN.md of the client, section 3). Shown in a
// value's properties beside its row in the Device tree, the Watchlist and
// Details. MIT.
#ifndef TELEMETRY_UX_VALUE_DECLARATIONS_HPP
#define TELEMETRY_UX_VALUE_DECLARATIONS_HPP
#pragma once
#include <Telemetry/UX/PanelFacet.hpp>
#include <QtCore/QString>
#include <QtCore/QVariantMap>

namespace telemetry::ux {

class ValueDeclarations : public PanelFacet {
	Q_OBJECT
	QML_ELEMENT
	QML_UNCREATABLE("A backend provides it.")
public:
	explicit ValueDeclarations(QObject* parent = nullptr) : PanelFacet(parent) {}

	// The declarations of the value at path in the one grammar
	// ("device/Config.Gain"): {path, unit, range, step, defaultWords,
	// declared}. A value that declares nothing answers declared: false.
	// array: the path of the array of numbers a picture can show (a
	// TelemetryArrayPanel does) that the path names or that its element is in;
	// left out where there is none. May still change.
	Q_INVOKABLE virtual QVariantMap properties(const QString& path) const = 0;
};

} // namespace telemetry::ux
#endif
