// The live Plot's data as TracePlot reads it (UX-4e; doc/AC1H_API_DESIGN.md of
// the client, section 3): the WatchTraces the Plot draws and, where the
// backend can plot a path typed, "+ Value". A backend of anyone's own -
// DynamicConfiguratorProvider's, a program that draws its own samples - makes
// one over its WatchTraces; it needs no provider, session, WatchFrame or
// protocol ID (WatchTraces::append, Q12). MIT.
#ifndef TELEMETRY_UX_PLOT_FEED_HPP
#define TELEMETRY_UX_PLOT_FEED_HPP
#pragma once
#include <Telemetry/UX/PanelFacet.hpp>
#include <Telemetry/UX/WatchTraces.hpp>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QVariantMap>

namespace telemetry::ux {

class PlotFeed : public PanelFacet {
	Q_OBJECT
	QML_ELEMENT
	QML_UNCREATABLE("A backend provides it.")
	// The data the Plot draws. Owned by the backend; the same object for its
	// life, and so it says no change: a host's binding on traces.newPlot() is
	// made once, not again at every changed(), each time with no curves.
	Q_PROPERTY(telemetry::ux::WatchTraces* traces READ traces CONSTANT)
	// "+ Value" and a drop of paths are offered: addPaths() plots a value by
	// its path. The default is off.
	Q_PROPERTY(bool canAdd READ canAdd NOTIFY changed)
public:
	explicit PlotFeed(QObject* parent = nullptr) : PanelFacet(parent) {}

	virtual WatchTraces* traces() const = 0;
	virtual bool canAdd() const { return false; }

	// What Enter would do with the text typed in "+ Value": {status ("adds",
	// "watched", "missing", "refused", "busy" or "empty"), words, ...}, the
	// shape PathCompletion's check has. Refused by default.
	Q_INVOKABLE virtual QVariantMap checkPath(const QString& text) const
	{
		Q_UNUSED(text)
		return refused();
	}
	// Plots the values these lines name, as one step: {status ("ok" or
	// "refused"), message, refusal, added, serial}. Refused by default.
	Q_INVOKABLE virtual QVariantMap addPaths(const QStringList& lines)
	{
		Q_UNUSED(lines)
		return refused();
	}
	// The feed of another Plot on the same readings (WatchTraces::newPlot): its
	// traces are these, and addPaths() plots there, against that Plot's free
	// curves. TracePlot asks for it when its `traces` are not this feed's, so a
	// host with several Plots writes `provider` and each Plot's own `traces`. The
	// same feed for the same traces, the backend's own. Default: null, the
	// backend has one Plot. May still change.
	Q_INVOKABLE virtual telemetry::ux::PlotFeed* forPlot(telemetry::ux::WatchTraces* traces)
	{
		Q_UNUSED(traces)
		return nullptr;
	}

protected:
	// {status: "refused", message: ""}: what a default answers.
	static QVariantMap refused()
	{
		return {{QStringLiteral("status"), QStringLiteral("refused")}, {QStringLiteral("message"), QString{}}};
	}
};

} // namespace telemetry::ux
#endif
