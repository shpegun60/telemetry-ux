// The Watchlist's number formats (UX-4d; doc/AC1H_API_DESIGN.md of the client,
// section 3): how the numbers are shown - "original", "dec" or "hex" - for the
// whole list and, as a row's own, for some of its values. An optional ability
// of WatchValues, reached as `watch.formats`; null where the backend offers no
// formats, and the Watchlist then shows no format control and no format menu.
// All of it is pure: a backend that offers formats offers all of this. The
// format is the view's only: the recording, the Plot and a write are the same
// in every format. MIT.
#ifndef TELEMETRY_UX_WATCH_FORMATS_HPP
#define TELEMETRY_UX_WATCH_FORMATS_HPP
#pragma once
#include "PanelFacet.hpp"
#include <QtCore/QString>
#include <QtCore/QVariantList>
#include <QtCore/QVariantMap>

namespace telemetry::ux {

class WatchFormats : public PanelFacet {
	Q_OBJECT
	QML_ELEMENT
	QML_UNCREATABLE("A backend provides it.")
	// How the Watchlist shows its numbers: "original" (as the type means it),
	// "dec" (every digit a float holds) or "hex" (the bits).
	Q_PROPERTY(QString format READ format NOTIFY changed)
	// Watched rows shown in a format of their own, other than the list's; the
	// panel marks them by their count. Negative: this backend counts and resets
	// nothing, and the panel shows no mark and no reset item.
	Q_PROPERTY(int ownCount READ ownCount NOTIFY changed)
public:
	explicit WatchFormats(QObject* parent = nullptr) : PanelFacet(parent) {}

	virtual QString format() const = 0;
	virtual int ownCount() const = 0;

	// The list's format as the user chooses it: one step to undo where the
	// backend records steps. False, and nothing changed, for a format it does
	// not know.
	Q_INVOKABLE virtual bool choose(const QString& format) = 0;
	// Gives the rows (source rows of WatchValues.rows) a format of their own,
	// or "" to follow the list's, as one step; false, and nothing changed,
	// for a format it does not know.
	Q_INVOKABLE virtual bool setRowFormat(const QVariantList& rows, const QString& format) = 0;
	// Every value back to Original: the list's format and every row's own, as
	// one step. {status: "ok", rows (the rows that had a format of their own),
	// serial (the step, 0 when none)}.
	Q_INVOKABLE virtual QVariantMap reset() = 0;
	// Whether any value is shown other than as Original: the list's format or a
	// row's own. The menus ask it as they open.
	Q_INVOKABLE virtual bool differ() const = 0;
};

} // namespace telemetry::ux
#endif
