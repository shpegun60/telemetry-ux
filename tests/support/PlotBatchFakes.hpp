// Test backends for the Plot and the Batch (UX-4e; doc/AC1H_API_DESIGN.md, 3.7
// and 3.8): each derives from its facet alone - no provider, no session, no
// WatchFrame, no protocol ID - so a check proves a panel needs nothing else.
// A header of its own beside PanelFakes.hpp so the facets' PRs do not meet in
// one file. MIT.
#ifndef TELEMETRY_TESTS_PLOT_BATCH_FAKES_HPP
#define TELEMETRY_TESTS_PLOT_BATCH_FAKES_HPP
#pragma once
#include <Telemetry/UX/BatchList.hpp>
#include <Telemetry/UX/PlotFeed.hpp>
#include <Telemetry/UX/WatchTraces.hpp>
#include <QtCore/QAbstractItemModel>
#include <QtCore/QList>
#include <QtCore/QStringList>
#include <functional>

namespace telemetry::ux::fakes {

// The Plot of a program that draws its own samples: it owns a WatchTraces and
// the program appends to it (the design's AnalyzerPlot, 3.7). "+ Value" is off
// unless a check turns it on, and then it only records what it was asked.
class FakePlotFeed final : public PlotFeed {
	Q_OBJECT
public:
	explicit FakePlotFeed(QObject* parent = nullptr) : PlotFeed(parent), traces_(new WatchTraces(this)) {}

	WatchTraces* traces() const override { return traces_; }
	bool canAdd() const override { return canAdd_; }
	QVariantMap checkPath(const QString& text) const override
	{
		checked_ << text;
		return {{QStringLiteral("status"), QStringLiteral("adds")}, {QStringLiteral("words"), QStringLiteral("Plots ") + text}};
	}
	QVariantMap addPaths(const QStringList& lines) override
	{
		added_ << lines;
		const bool ok = traces_->plotMany(lines).value(QStringLiteral("added")).toInt() > 0;
		return {{QStringLiteral("status"), ok ? QStringLiteral("ok") : QStringLiteral("refused")},
		        {QStringLiteral("added"), ok ? int(lines.size()) : 0},
		        {QStringLiteral("message"), QStringLiteral("fake plotted %1").arg(lines.join(QLatin1Char(',')))}};
	}

	void setCanAdd(bool canAdd)
	{
		canAdd_ = canAdd;
		Q_EMIT changed();
	}
	void setConnected(bool connected)
	{
		connected_ = connected;
		Q_EMIT changed();
	}
	bool connected() const override { return connected_; }
	const QList<QStringList>& added() const { return added_; }

private:
	WatchTraces* traces_;
	bool canAdd_ = false, connected_ = true;
	mutable QStringList checked_;
	QList<QStringList> added_;
};

// A Batch of a program's own: the items are a model the check fills, the rest
// is state the check sets and calls the check watches. Every edit records what
// it was asked and does nothing else unless a hook is given.
class FakeBatchList final : public BatchList {
	Q_OBJECT
public:
	explicit FakeBatchList(QAbstractItemModel* items, QObject* parent = nullptr) : BatchList(parent), items_(items) {}

	QAbstractItemModel* items() const override { return items_; }
	int count() const override { return count_ >= 0 ? count_ : items_->rowCount(); }
	int selection() const override { return selection_; }
	bool pending() const override { return pending_; }
	bool canExecute() const override { return canExecute_; }
	EndpointDetails* item() const override { return item_; }
	bool supported() const override { return supported_; }
	QString status() const override { return status_; }
	bool attention() const override { return attention_; }
	bool canAdd() const override { return canAdd_; }
	bool busy() const override { return busy_; }
	bool allowMutations() const override { return allowed_; }
	void setAllowMutations(bool allowed) override
	{
		allowed_ = allowed;
		Q_EMIT changed();
	}
	QVariantList transfers() const override { return transfers_; }
	int resumeFrom() const override { return resumeFrom_; }

	bool select(int row) override
	{
		selection_ = row;
		selected << row;
		Q_EMIT changed();
		return true;
	}
	bool execute() override
	{
		++executed;
		if (onExecute)
			onExecute();
		return true;
	}
	bool canExecuteFrom(int row) const override { return row >= 0 && resumeFrom_ > 0; }
	bool executeFrom(int row) override
	{
		executedFrom << row;
		return true;
	}
	bool remove(int row) override
	{
		removed << row;
		return onRemove ? onRemove(row) : false;
	}
	bool move(int row, int delta) override
	{
		moved << QStringLiteral("%1:%2").arg(row).arg(delta);
		return onMove ? onMove(row, delta) : false;
	}
	bool moveTo(int row, int to) override
	{
		movedTo << QStringLiteral("%1>%2").arg(row).arg(to);
		return onMoveTo ? onMoveTo(row, to) : true;
	}
	bool clear() override
	{
		++cleared;
		return true;
	}
	QVariantMap checkPath(const QString& text) const override
	{
		return onCheck ? onCheck(text) : BatchList::checkPath(text);
	}
	QVariantMap addPaths(const QStringList& lines) override
	{
		return onAdd ? onAdd(lines) : BatchList::addPaths(lines);
	}
	int itemCount(const QStringList& lines) const override { return int(lines.size()); }

	// Setters that tell the panel (one changed(), as a provider's).
	void setCount(int count) { count_ = count; Q_EMIT changed(); }
	void setPending(bool pending) { pending_ = pending; Q_EMIT changed(); }
	void setCanExecute(bool canExecute) { canExecute_ = canExecute; Q_EMIT changed(); }
	void setStatus(const QString& status, bool attention = false) { status_ = status; attention_ = attention; Q_EMIT changed(); }
	void setSelection(int row) { selection_ = row; Q_EMIT changed(); }
	Q_INVOKABLE void setItem(EndpointDetails* item) { item_ = item; Q_EMIT changed(); }
	void setSupported(bool supported) { supported_ = supported; Q_EMIT changed(); }
	void setCanAdd(bool canAdd) { canAdd_ = canAdd; Q_EMIT changed(); }
	void setBusy(bool busy) { busy_ = busy; Q_EMIT changed(); }
	void setTransfers(QVariantList transfers) { transfers_ = std::move(transfers); Q_EMIT changed(); }
	void setResumeFrom(int row) { resumeFrom_ = row; Q_EMIT changed(); }
	// A run ends: pending off, the status said, finished() once.
	void finish(const QString& status, bool attention = false)
	{
		pending_ = false;
		status_ = status;
		attention_ = attention;
		Q_EMIT changed();
		Q_EMIT finished();
	}

	// What the panel asked.
	QList<int> selected, removed, executedFrom;
	QStringList moved, movedTo;
	int executed = 0, cleared = 0;
	// What a check makes of an edit instead of the default.
	std::function<void()> onExecute;
	std::function<bool(int)> onRemove;
	std::function<bool(int, int)> onMove, onMoveTo;
	std::function<QVariantMap(const QString&)> onCheck;
	std::function<QVariantMap(const QStringList&)> onAdd;

private:
	QAbstractItemModel* items_;
	EndpointDetails* item_ = nullptr;
	int count_ = -1, selection_ = -1, resumeFrom_ = 0;
	bool pending_ = false, canExecute_ = false, supported_ = true, attention_ = false, canAdd_ = false, busy_ = false,
	     allowed_ = true;
	QString status_;
	QVariantList transfers_;
};

} // namespace telemetry::ux::fakes
#endif
