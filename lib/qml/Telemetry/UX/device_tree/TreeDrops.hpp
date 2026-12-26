// A drag from the Device tree onto a panel, and the same actions from the
// tree's menu and keys (UX-4b; doc/AC1H_API_DESIGN.md of the client, section
// 3): what a drop would do, counted, and doing it. The items are what the tree
// carries, [{kind, path}], kind one of "field", "member", "element", "group",
// "command", "service"; the backend expands them (a group into its Fields) at
// any depth. MIT.
#ifndef TELEMETRY_UX_TREE_DROPS_HPP
#define TELEMETRY_UX_TREE_DROPS_HPP
#pragma once
#include <Telemetry/UX/PanelFacet.hpp>
#include <Telemetry/UX/WatchTraces.hpp>
#include <QtCore/QString>
#include <QtCore/QVariantList>
#include <QtCore/QVariantMap>

namespace telemetry::ux {

class TreeDrops : public PanelFacet {
	Q_OBJECT
	QML_ELEMENT
	QML_UNCREATABLE("A backend provides it.")
public:
	explicit TreeDrops(QObject* parent = nullptr) : PanelFacet(parent) {}

	// What dropping items on target would do, for the frame while it is
	// dragged over and for the menu's words: {status: "ok", "held"
	// (everything is in the Watchlist already), "refused" or "empty"; count
	// (values, or Batch items); already; words; refusal (why not); leftOut;
	// from (the first row's name); kinds {commands, services, reads, writes}
	// for the Batch}. target is "watchlist", "plot" or "batch".
	Q_INVOKABLE virtual QVariantMap plan(const QVariantList& items, const QString& target) const = 0;
	// Does it, as one Undo step: the plan with {added, serial, message,
	// calls (the Batch's Commands and Services, by uid), kinds}; a refusal is
	// {status: "refused", message}.
	Q_INVOKABLE virtual QVariantMap drop(const QVariantList& items, const QString& target) = 0;
	// The same drops, with "plot" the Plot these traces are of: one of several on
	// the same readings (WatchTraces::newPlot), where "plot" is else the backend's
	// first. TracePlot asks for it by itself, as for PlotFeed::forPlot(); a tree or a
	// Watchlist whose menu plots on the Plot last used is given it. Default: null,
	// the backend has one Plot. Null alone does not say that the traces are another
	// Plot's, so over such a backend a TracePlot with `traces` and `drops` also needs
	// `plot` or `provider`: by the feed's traces it knows another Plot's, and then takes
	// no drop for it. Without a feed the drops are used as they are, on the backend's
	// Plot. May still change.
	Q_INVOKABLE virtual telemetry::ux::TreeDrops* forPlot(telemetry::ux::WatchTraces* traces)
	{
		Q_UNUSED(traces)
		return nullptr;
	}
};

} // namespace telemetry::ux
#endif
