// The values a Device tree shows in its rows (UX-4b; doc/AC1H_API_DESIGN.md of
// the client, section 3): whether the backend can read them, how often, and
// which rows are in view. A tree that is offered this facet shows its Values
// menu and column; a tree without it (DeviceTree::previews() null) shows
// neither. The values themselves reach the rows through the endpoints model's
// roles (previewValue, previewState, previewAgeMs, previewReason; see
// DeviceTree), not through this facet. MIT.
#ifndef TELEMETRY_UX_TREE_PREVIEWS_HPP
#define TELEMETRY_UX_TREE_PREVIEWS_HPP
#pragma once
#include <Telemetry/UX/PanelFacet.hpp>
#include <QtCore/QVariantList>

namespace telemetry::ux {

class TreePreviews : public PanelFacet {
	Q_OBJECT
	QML_ELEMENT
	QML_UNCREATABLE("A backend provides it.")
	// Whether the backend can read values for the rows in view. False hides
	// the Values menu and column as if there were no facet.
	Q_PROPERTY(bool supported READ supported NOTIFY changed)
	// How often a cycle reads the rows in view, in milliseconds; one value
	// for every tree of this backend. A backend clamps what it is given.
	Q_PROPERTY(int interval READ interval WRITE setInterval NOTIFY changed)
public:
	explicit TreePreviews(QObject* parent = nullptr) : PanelFacet(parent) {}

	virtual bool supported() const { return true; }
	virtual int interval() const = 0;
	virtual void setInterval(int milliseconds) = 0;

	// Reads the rows in view now, without waiting for the interval.
	Q_INVOKABLE virtual void readNow() = 0;
	// The rows view has in view, as indexes of DeviceTree::endpoints (the
	// model's own, never a filter's); the backend reads their values. One
	// demand per view; asked again at about 4 Hz while the view is shown.
	// False when the backend takes none.
	Q_INVOKABLE virtual bool setDemand(QObject* view, const QVariantList& indexes) = 0;
	// view's rows are no longer in view (hidden, minimised, previews off).
	Q_INVOKABLE virtual void clearDemand(QObject* view) = 0;
};

} // namespace telemetry::ux
#endif
