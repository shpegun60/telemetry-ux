// Test backends for the typed panel contracts (doc/AC1H_API_DESIGN.md, 3.8):
// each derives from its facet alone - no provider, no session, no protocol -
// so a check proves a panel needs nothing else. One header the checks share;
// a facet's fake is added here with its PR. MIT.
#ifndef TELEMETRY_TESTS_PANEL_FAKES_HPP
#define TELEMETRY_TESTS_PANEL_FAKES_HPP
#pragma once
#include <Telemetry/UX/DeviceTree.hpp>
#include <Telemetry/UX/ModbusMap.hpp>
#include <Telemetry/UX/TreeDrops.hpp>
#include <Telemetry/UX/TreePreviews.hpp>
#include <Telemetry/UX/UndoHistory.hpp>
#include <Telemetry/UX/UndoStep.hpp>
#include <Telemetry/UX/ValueDeclarations.hpp>
#include <QtCore/QStringList>
#include <QtCore/QVariantList>
#include <QtQml/qqml.h>
#include <array>
#include <QtCore/QPair>

namespace telemetry::ux::fakes {

// A Modbus map of a program's own: a few values by path, a state a check moves,
// and an export that only records what it was asked.
class FakeModbusMap final : public ModbusMap {
	Q_OBJECT
public:
	explicit FakeModbusMap(QStringList paths = {}) : paths_(std::move(paths)) {}

	QString state() const override { return state_; }
	QString problem() const override { return problem_; }
	QString summary() const override { return state_ == QLatin1String("known") ? QStringLiteral("fake map") : QString{}; }
	QString line(const QString& path) const override
	{
		return paths_.contains(path) ? QStringLiteral("Holding ") + path : QString{};
	}
	int values(const QString& scope) const override
	{
		if (state_ != QLatin1String("known"))
			return 0;
		int count = 0;
		for (const auto& path : paths_)
			count += scope.isEmpty() || path == scope || path.startsWith(scope + QLatin1Char('/'));
		return count;
	}
	QString exportName(const QString& format) const override { return QStringLiteral("fake-modbus.") + format; }
	QVariantMap exportTo(const QString& scope, const QUrl& file, const QString& format) const override
	{
		asked_ = {scope, file.toString(), format};
		return {{QStringLiteral("saved"), true}, {QStringLiteral("values"), values(scope)},
		        {QStringLiteral("path"), file.toLocalFile()}};
	}

	void set(const QString& state, const QString& problem = {})
	{
		state_ = state;
		problem_ = problem;
		Q_EMIT changed();
	}
	// scope, file and format of the last exportTo().
	QStringList asked() const { return asked_; }

private:
	QStringList paths_;
	QString state_ = QStringLiteral("known"), problem_;
	mutable QStringList asked_;
};

// The values of a tree's rows, as a program of its own would offer them: it
// records what the tree asked (the demand, the reads) and answers nothing else.
class FakeTreePreviews final : public TreePreviews {
	Q_OBJECT
public:
	int interval() const override { return interval_; }
	void setInterval(int milliseconds) override
	{
		interval_ = milliseconds;
		Q_EMIT changed();
	}
	bool supported() const override { return supported_; }
	void setSupported(bool supported)
	{
		supported_ = supported;
		Q_EMIT changed();
	}
	void readNow() override { ++reads_; }
	bool setDemand(QObject* view, const QVariantList& indexes) override
	{
		demand_ = indexes;
		viewer_ = view;
		++demands_;
		return true;
	}
	void clearDemand(QObject* view) override
	{
		if (viewer_ == view) {
			viewer_ = nullptr;
			demand_.clear();
		}
		++clears_;
	}
	int reads() const { return reads_; }
	int demands() const { return demands_; }
	int clears() const { return clears_; }
	QVariantList demand() const { return demand_; }
	QObject* viewer() const { return viewer_; }

private:
	int interval_ = 2000, reads_ = 0, demands_ = 0, clears_ = 0;
	bool supported_ = true;
	QVariantList demand_;
	QObject* viewer_ = nullptr;
};

// A Device tree over any model, with no provider behind it: selection that
// the check can refuse and count, previews when one is set, and the groups it
// was asked to reveal. Everything else is the facet's own defaults, computed
// from the model's roles - which is what the written contract promises a
// backend of its own. Creatable from QML for the checks (registerQml()).
class FakeDeviceTree : public DeviceTree {
	Q_OBJECT
	Q_PROPERTY(QAbstractItemModel* model READ endpoints WRITE setModel NOTIFY changed)
	Q_PROPERTY(bool refuse MEMBER refuse_)
	Q_PROPERTY(int selections READ selections NOTIFY changed)
	Q_PROPERTY(QStringList revealed READ revealed NOTIFY changed)
public:
	explicit FakeDeviceTree(QAbstractItemModel* model = nullptr, QObject* parent = nullptr)
	    : DeviceTree(parent), model_(model)
	{
	}
	QAbstractItemModel* endpoints() const override { return model_; }
	void setModel(QAbstractItemModel* model)
	{
		model_ = model;
		Q_EMIT changed();
	}
	QModelIndex selectedEndpointIndex() const override { return selected_; }
	TreePreviews* previews() const override { return previews_; }
	void setPreviews(TreePreviews* previews) { previews_ = previews; }
	bool selectEndpoint(const QModelIndex& index) override
	{
		if (refuse_)
			return false;
		selected_ = index;
		++selections_;
		Q_EMIT changed();
		return true;
	}
	void revealGroup(const QString& path) override
	{
		revealed_ << path;
		DeviceTree::revealGroup(path);
	}
	// What the checks read.
	int selections() const { return selections_; }
	QStringList revealed() const { return revealed_; }
	void setFingerprint(const QString& fingerprint)
	{
		fingerprint_ = fingerprint;
		Q_EMIT changed();
	}
	QString fingerprint() const override { return fingerprint_; }
	void setTotals(int fields, int commands, int services)
	{
		totals_ = {fields, commands, services};
		Q_EMIT changed();
	}
	int fieldTotal() const override { return totals_[0]; }
	int commandTotal() const override { return totals_[1]; }
	int serviceTotal() const override { return totals_[2]; }
	static void registerQml() { qmlRegisterType<FakeDeviceTree>("Telemetry.Fakes", 1, 0, "FakeDeviceTree"); }

private:
	QAbstractItemModel* model_ = nullptr;
	TreePreviews* previews_ = nullptr;
	QModelIndex selected_;
	QStringList revealed_;
	QString fingerprint_;
	std::array<int, 3> totals_{-1, -1, -1};
	int selections_ = 0;
	bool refuse_ = false;
};

// Drops that plan and record: every item is a value. A drop keeps an Undo step
// in the facet's own history and answers its serial, as a backend that takes
// drops as steps does; `held` makes the plan say everything is in already.
class FakeTreeDrops final : public TreeDrops {
	Q_OBJECT
public:
	FakeTreeDrops()
	    : target_([](const QString&, const QVariantMap&, const QStringList&) { return UndoOutcome{}; },
	              [] { return QString{}; })
	{
	}
	QVariantMap plan(const QVariantList& items, const QString& target) const override
	{
		const int count = int(items.size());
		if (refuse_)
			return {{QStringLiteral("status"), QStringLiteral("refused")}, {QStringLiteral("refusal"), QStringLiteral("not here")}};
		const bool held = held_ && target == QLatin1String("watchlist");
		return {{QStringLiteral("status"), held ? QStringLiteral("held") : QStringLiteral("ok")}, {QStringLiteral("count"), count},
		        {QStringLiteral("from"), QStringLiteral("measure")},
		        {QStringLiteral("words"), QStringLiteral("%1 into %2").arg(count).arg(target)}};
	}
	QVariantMap drop(const QVariantList& items, const QString& target) override
	{
		dropped_.append({target, items});
		auto result = plan(items, target);
		if (!refuse_) {
			result.insert(QStringLiteral("added"), int(items.size()));
			result.insert(QStringLiteral("message"), QStringLiteral("Added %1 to %2").arg(items.size()).arg(target));
			UndoPart part{&target_, QStringLiteral("watch.rows"), {}, {{QStringLiteral("n"), int(dropped_.size())}}};
			result.insert(QStringLiteral("serial"), history_.record(QStringLiteral("Add to %1").arg(target), {part}));
		}
		return result;
	}
	UndoHistory* history() const override { return &history_; }
	void setRefuse(bool refuse) { refuse_ = refuse; }
	void setHeld(bool held) { held_ = held; }
	// target and items of each drop, in order.
	const QList<QPair<QString, QVariantList>>& dropped() const { return dropped_; }

private:
	bool refuse_ = false, held_ = false;
	mutable UndoHistory history_;
	UndoFunctions target_;
	QList<QPair<QString, QVariantList>> dropped_;
};

// Declarations for the paths given; others declare nothing.
class FakeValueDeclarations final : public ValueDeclarations {
	Q_OBJECT
public:
	explicit FakeValueDeclarations(QStringList paths = {}) : paths_(std::move(paths)) {}
	QVariantMap properties(const QString& path) const override
	{
		asked_ << path;
		const bool known = paths_.contains(path);
		return {{QStringLiteral("path"), path}, {QStringLiteral("unit"), known ? QStringLiteral("V") : QString{}},
		        {QStringLiteral("range"), known ? QStringLiteral("0 to 10") : QString{}}, {QStringLiteral("declared"), known}};
	}
	QStringList asked() const { return asked_; }

private:
	QStringList paths_;
	mutable QStringList asked_;
};

} // namespace telemetry::ux::fakes
#endif
