// The base of every typed panel contract (UX-4a; doc/AC1H_API_DESIGN.md of the
// client, section 3). A facet is one capability a panel reads - the Modbus map,
// the Watchlist's values, the Batch - as an abstract QObject: a QML property
// can be typed with it, qmllint checks every member read through it, and a
// backend of anyone's own implements it with no provider, session or
// protocol. Pure virtual members are the minimum a backend implements; the
// rest default to "not offered". MIT.
#ifndef TELEMETRY_UX_PANEL_FACET_HPP
#define TELEMETRY_UX_PANEL_FACET_HPP
#pragma once
#include <Telemetry/UX/UndoHistory.hpp>
#include <QtCore/QObject>
#include <QtQml/qqmlregistration.h>

namespace telemetry::ux {

// What every facet says about its source. Each answer has a default a backend
// that has nothing to say leaves alone; one changed() tells a panel to read
// any of them (and the facet's own members) again.
class PanelFacet : public QObject {
	Q_OBJECT
	QML_ELEMENT
	QML_UNCREATABLE("A backend provides it.")
	// The source is there.
	Q_PROPERTY(bool connected READ connected NOTIFY changed)
	// An operation of this source is in flight.
	Q_PROPERTY(bool busy READ busy NOTIFY changed)
	// Changes off: the panels refuse writes and say so. The default is off and
	// a backend that takes changes overrides both.
	Q_PROPERTY(bool allowMutations READ allowMutations WRITE setAllowMutations NOTIFY changed)
	// Where the changes this source takes are recorded as steps; null records
	// nothing.
	Q_PROPERTY(telemetry::ux::UndoHistory* history READ history NOTIFY changed)
public:
	explicit PanelFacet(QObject* parent = nullptr) : QObject(parent) {}
	~PanelFacet() override = default;

	virtual bool connected() const { return true; }
	virtual bool busy() const { return false; }
	virtual bool allowMutations() const { return false; }
	virtual void setAllowMutations(bool allowed) { Q_UNUSED(allowed) }
	virtual UndoHistory* history() const { return nullptr; }

Q_SIGNALS:
	void changed();
};

} // namespace telemetry::ux
#endif
