// A parameter set the Watchlist is compared with (UX-4d;
// doc/AC1H_API_DESIGN.md of the client, section 3): a file of "path = value"
// lines saved from the values that can be written, or loaded to compare the
// Watchlist with - a Saved column, "Not as saved" in Status, and a saved value
// written back. An optional ability of WatchValues, reached as `watch.sets`;
// null where the backend offers none, and the Watchlist then has no set items
// in its menu and no Saved column. MIT.
#ifndef TELEMETRY_UX_WATCH_SETS_HPP
#define TELEMETRY_UX_WATCH_SETS_HPP
#pragma once
#include <Telemetry/UX/PanelFacet.hpp>
#include <QtCore/QStringList>
#include <QtCore/QUrl>
#include <QtCore/QVariantList>
#include <QtCore/QVariantMap>

namespace telemetry::ux {

class WatchSets : public PanelFacet {
	Q_OBJECT
	QML_ELEMENT
	QML_UNCREATABLE("A backend provides it.")
	// The set compared with, {path: value} as its file has them; empty when none.
	Q_PROPERTY(QVariantMap set READ set NOTIFY changed)
	// The file's name; empty when no set is compared with.
	Q_PROPERTY(QString name READ name NOTIFY changed)
public:
	explicit WatchSets(QObject* parent = nullptr) : PanelFacet(parent) {}

	virtual QVariantMap set() const = 0;
	virtual QString name() const = 0;

	// Saves the values that can be written - of the rows (source rows of
	// WatchValues.rows) given, else of all - as "path = value" lines.
	// {status: "ok" | "refused", saved, skipped, message}.
	Q_INVOKABLE virtual QVariantMap save(const QUrl& file, const QVariantList& rows = {}) = 0;
	// Reads a set to compare the Watchlist with; blank and "#" lines are
	// skipped. {status: "ok" | "refused", values, ignored, message}.
	Q_INVOKABLE virtual QVariantMap load(const QUrl& file) = 0;
	// Stops comparing.
	Q_INVOKABLE virtual void clear() = 0;
	// How the value of a source row compares with the set: {saved (the set's
	// value, absent when it has none), current (as a write takes it), differs
	// (bool)}; empty without a set.
	Q_INVOKABLE virtual QVariantMap entry(int row) const = 0;
	// The set's paths the Watchlist does not watch, in the file's order.
	Q_INVOKABLE virtual QStringList missing() const = 0;
};

} // namespace telemetry::ux
#endif
