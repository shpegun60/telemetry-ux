// The Batch as BatchPanel and BatchAddRow read it (UX-4e; doc/AC1H_API_DESIGN.md
// of the client, section 3): the items in order, the selected one, the run and
// its outcome, and the edits of the list. A backend of anyone's own -
// DynamicConfiguratorProvider's, a program with its own recipe - derives from
// it and needs no provider, session or protocol. The pure members are the
// minimum: the items, their number, the selection and its change, whether a
// run is under way and whether one can start, and starting it; the rest
// default to "not offered". MIT.
#ifndef TELEMETRY_UX_BATCH_LIST_HPP
#define TELEMETRY_UX_BATCH_LIST_HPP
#pragma once
#include <Telemetry/UX/EndpointDetails.hpp>
#include <Telemetry/UX/PanelFacet.hpp>
#include <QtCore/QAbstractItemModel>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QVariantList>
#include <QtCore/QVariantMap>

namespace telemetry::ux {

class BatchList : public PanelFacet {
	Q_OBJECT
	QML_ELEMENT
	QML_UNCREATABLE("A backend provides it.")
	// The items, in order. The roles the panel reads, by name. Required:
	// name (the item's path), operation ("read", "write", "command" or
	// "service"), status ("Draft", "Pending", "Completed", ...), hasValue and
	// historical (both bool). Optional - a missing one reads as nothing: line
	// (its values in the "+" row's form), changed, failed (bool), outcome (its
	// words after a run; made from the status when missing), notSent (bool),
	// uid (a string that names the item for as long as it lives, to keep what
	// is open in it) and transfer (its transfer's number, where the Batch has
	// several). value, valueUnit and rounded: what a read brought, its unit, and
	// the value as it is drawn, with as many digits after the point as the device
	// says ("" where that is value; may still change).
	Q_PROPERTY(QAbstractItemModel* items READ items NOTIFY changed)
	Q_PROPERTY(int count READ count NOTIFY changed)
	// The current item's row, -1 for none.
	Q_PROPERTY(int selection READ selection NOTIFY changed)
	// A run is under way.
	Q_PROPERTY(bool pending READ pending NOTIFY changed)
	Q_PROPERTY(bool canExecute READ canExecute NOTIFY changed)
	// The selected item as Details shows it; null: no pane.
	Q_PROPERTY(telemetry::ux::EndpointDetails* item READ item NOTIFY changed)
	// The source has a Batch at all.
	Q_PROPERTY(bool supported READ supported NOTIFY changed)
	// The status line's words, empty to let the panel say what to do.
	Q_PROPERTY(QString status READ status NOTIFY changed)
	// The status needs the operator's eye (a refusal, a stop).
	Q_PROPERTY(bool attention READ attention NOTIFY changed)
	// What the Batch holds by kind, {items, commands, services, ...}, for the
	// guard before Execute; {} where it does not say.
	Q_PROPERTY(QVariantMap kinds READ kinds NOTIFY changed)
	// What one transfer of the device takes, {items, requestBytes,
	// replyBytes, most}; {} where it has no limit to say.
	Q_PROPERTY(QVariantMap limits READ limits NOTIFY changed)
	// A Batch longer than one transfer: each {index, first, last, state,
	// stateText, ...} as the panel's section headers show it; [] for none.
	Q_PROPERTY(QVariantList transfers READ transfers NOTIFY changed)
	// "Execute from item N" after a stopped run; 0 for none.
	Q_PROPERTY(int resumeFrom READ resumeFrom NOTIFY changed)
	// Items can be added by name or path (the "+" row, a drop of paths):
	// addPaths() takes them. The default is off, as PlotFeed's.
	Q_PROPERTY(bool canAdd READ canAdd NOTIFY changed)
public:
	explicit BatchList(QObject* parent = nullptr) : PanelFacet(parent) {}

	virtual QAbstractItemModel* items() const = 0;
	virtual int count() const = 0;
	virtual int selection() const = 0;
	virtual bool pending() const = 0;
	virtual bool canExecute() const = 0;
	virtual EndpointDetails* item() const { return nullptr; }
	virtual bool supported() const { return true; }
	virtual QString status() const { return {}; }
	virtual bool attention() const { return false; }
	virtual QVariantMap kinds() const { return {}; }
	virtual QVariantMap limits() const { return {}; }
	virtual QVariantList transfers() const { return {}; }
	virtual int resumeFrom() const { return 0; }
	virtual bool canAdd() const { return false; }

	// Makes row the current item.
	Q_INVOKABLE virtual bool select(int row) = 0;
	// Sends the Batch, in order; the outcome is status() and the items'.
	Q_INVOKABLE virtual bool execute() = 0;
	// From item row (0-based) to the end, in transfers made afresh.
	Q_INVOKABLE virtual bool canExecuteFrom(int row) const
	{
		Q_UNUSED(row)
		return false;
	}
	Q_INVOKABLE virtual bool executeFrom(int row)
	{
		Q_UNUSED(row)
		return false;
	}
	// What executing from row sends again that may already have run, in words that end in
	// the question to ask first ("Items 33-64 may already have run on the device. Send
	// them again?"); empty when nothing would be: the panel then sends at once. Row -1 asks
	// the same of Execute Batch: what it would send again of a run that did not end.
	Q_INVOKABLE virtual QString repeatWords(int row) const
	{
		Q_UNUSED(row)
		return {};
	}
	// The one question before the Batch is sent from row on, or whole with -1, for whatever there is to ask: a Command or
	// a Service in it that the device wants a person asked about, or one that may have run already. Asked before it
	// starts and never in the middle of it. As CallActions::question(): { title, text, reason, device, on, goes }, where goes
	// is every item that would be sent, in its order and with its values, and not the number that it stands at; empty when
	// the panel sends at once. execute() and executeFrom() ask nobody. A backend that has repeatWords() alone is asked with
	// those. May still change.
	Q_INVOKABLE virtual QVariantMap question(int row) const
	{
		const auto words = repeatWords(row);
		return words.isEmpty() ? QVariantMap{} : QVariantMap{{QStringLiteral("reason"), words}};
	}
	Q_INVOKABLE virtual bool remove(int row)
	{
		Q_UNUSED(row)
		return false;
	}
	// One place up (delta -1) or down (+1).
	Q_INVOKABLE virtual bool move(int row, int delta)
	{
		Q_UNUSED(row)
		Q_UNUSED(delta)
		return false;
	}
	// To another place at once, as one step.
	Q_INVOKABLE virtual bool moveTo(int row, int to)
	{
		Q_UNUSED(row)
		Q_UNUSED(to)
		return false;
	}
	Q_INVOKABLE virtual bool clear() { return false; }
	// A copy right below row: {status ("ok" or "refused"), message, serial}.
	Q_INVOKABLE virtual QVariantMap duplicate(int row)
	{
		Q_UNUSED(row)
		return refused();
	}
	Q_INVOKABLE virtual QVariantMap checkDuplicate(int row) const
	{
		Q_UNUSED(row)
		return refused();
	}
	// What Enter would do with the text typed in the "+" row, and the
	// addition itself: {status, message, added, reads, writes, commands,
	// services, calls (uids), allow, kinds, serial}. Refused by default.
	Q_INVOKABLE virtual QVariantMap checkPath(const QString& text) const
	{
		Q_UNUSED(text)
		return refused();
	}
	Q_INVOKABLE virtual QVariantMap addPaths(const QStringList& lines)
	{
		Q_UNUSED(lines)
		return refused();
	}
	// How many items addPaths(lines) would add; 0 where it cannot say.
	Q_INVOKABLE virtual int itemCount(const QStringList& lines) const
	{
		Q_UNUSED(lines)
		return 0;
	}
	// The items with these uids out, as one step in words.
	Q_INVOKABLE virtual QVariantMap removeItems(const QVariantList& uids, const QString& words = {})
	{
		Q_UNUSED(uids)
		Q_UNUSED(words)
		return refused();
	}
	// Every item in the "+" row's own form ("control/Scale value=2"), for
	// Copy; [] lets the panel make them from the rows.
	Q_INVOKABLE virtual QStringList lines() const { return {}; }

Q_SIGNALS:
	// A run ended.
	void finished();

protected:
	static QVariantMap refused()
	{
		return {{QStringLiteral("status"), QStringLiteral("refused")}, {QStringLiteral("message"), QString{}}};
	}
};

} // namespace telemetry::ux
#endif
