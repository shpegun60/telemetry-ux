// A watched value's limits and ranges (UX-4d; doc/AC1H_API_DESIGN.md of the
// client, section 3): the Low and High a user sets for a value, and the values
// whose reading is outside the range their device declares. An optional ability
// of WatchValues, reached as `watch.limits`; null where the backend offers
// none, and the Watchlist then has no Limits item in a row's menu and marks
// nothing. A reading outside its limits is marked in its row: the value in the
// warning colour, "Above 50" or "Below 0" in its Status. MIT.
#ifndef TELEMETRY_UX_WATCH_LIMITS_HPP
#define TELEMETRY_UX_WATCH_LIMITS_HPP
#pragma once
#include <Telemetry/UX/PanelFacet.hpp>
#include <QtCore/QStringList>
#include <QtCore/QVariant>
#include <QtCore/QVariantList>
#include <QtCore/QVariantMap>

namespace telemetry::ux {

class WatchLimits : public PanelFacet {
	Q_OBJECT
	QML_ELEMENT
	QML_UNCREATABLE("A backend provides it.")
	// The limits by path, {"device/Config.Gain": {low: 0, high: 50}}, a bound
	// not set absent. Kept for paths not watched now too.
	Q_PROPERTY(QVariantMap limits READ limits NOTIFY changed)
	// The watched paths whose reading is outside the device's own declared
	// range, in Watchlist order.
	Q_PROPERTY(QStringList rangeBeyond READ rangeBeyond NOTIFY changed)
public:
	explicit WatchLimits(QObject* parent = nullptr) : PanelFacet(parent) {}

	virtual QVariantMap limits() const = 0;
	virtual QStringList rangeBeyond() const = 0;

	// Sets Low and High for the rows (source rows of WatchValues.rows) as one
	// step; null clears a bound, both null clear them. {status: "ok",
	// "unchanged" or "refused", message (why not, in words), serial (the step,
	// 0 when none)}.
	Q_INVOKABLE virtual QVariantMap setLimits(const QVariantList& rows, const QVariant& low, const QVariant& high) = 0;
	// "path = default" for each of the rows whose value has a default the device
	// declares, in their order: the lines of a Batch step that writes them.
	// Default: none declared.
	Q_INVOKABLE virtual QStringList defaultLines(const QVariantList& rows) const
	{
		Q_UNUSED(rows)
		return {};
	}
	// Why a Batch cannot take those lines, in words; empty when it can. A value
	// inside a struct is written with the whole Field, and a line that gives one
	// member would write zero over the others: the menu item is grey then and says
	// it. Default: empty. May still change.
	Q_INVOKABLE virtual QString defaultsRefusal(const QVariantList& rows) const
	{
		Q_UNUSED(rows)
		return {};
	}
};

} // namespace telemetry::ux
#endif
