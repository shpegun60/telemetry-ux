/*
 * @file ColumnArrangement.cpp
 * @brief A panel's columns as its user arranged them, and the store that keeps every panel's.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "ColumnArrangement.hpp"
#include "UndoHistory.hpp"
#include <QtCore/QCoreApplication>
#include <QtQml/QJSEngine>
#include <QtQml/QQmlEngine>
#include <algorithm>
#include <cmath>

namespace telemetry::ux {
namespace {
constexpr int stateVersion = 1;
// The widest a user may make a column, in ems: past this it is a drag gone wrong.
constexpr double widestEms = 200.0;
// A width is kept to a 64th of an em (a fifth of a pixel at 100 %), so that a
// dragged line stays under the pointer (CO-2).
constexpr double widthSteps = 64.0;
} // namespace

ColumnStore::ColumnStore(QObject* parent) : QObject(parent)
{}

ColumnStore* ColumnStore::instance()
{
	static ColumnStore* store = [] {
		auto* made = new ColumnStore(QCoreApplication::instance());
		return made;
	}();
	return store;
}

ColumnStore* ColumnStore::create(QQmlEngine*, QJSEngine*)
{
	auto* store = instance();
	QJSEngine::setObjectOwnership(store, QJSEngine::CppOwnership);
	return store;
}

void ColumnStore::setLayouts(const QVariantMap& layouts)
{
	if (layouts_ == layouts)
		return;
	layouts_ = layouts;
	Q_EMIT layoutsChanged();
	Q_EMIT replaced();
}

QVariantMap ColumnStore::layout(const QString& key) const
{
	return layouts_.value(key).toMap();
}

void ColumnStore::setLayout(const QString& key, const QVariantMap& state)
{
	if (key.isEmpty() || layouts_.value(key).toMap() == state)
		return;
	if (state.isEmpty())
		layouts_.remove(key);
	else
		layouts_.insert(key, state);
	Q_EMIT layoutsChanged();
}

void ColumnStore::setHistory(UndoHistory* history)
{
	if (history_ == history)
		return;
	history_ = history;
	Q_EMIT historyChanged();
}

ColumnArrangement::ColumnArrangement(QObject* parent) : QObject(parent)
{
	connect(ColumnStore::instance(), &ColumnStore::replaced, this, &ColumnArrangement::load);
}

void ColumnArrangement::setKey(const QString& key)
{
	if (key_ == key)
		return;
	key_ = key;
	Q_EMIT keyChanged();
	load();
}

void ColumnArrangement::setColumns(const QVariantList& columns)
{
	if (columns_ == columns)
		return;
	columns_ = columns;
	specs_.clear();
	for (const auto& entry : columns) {
		const auto map = entry.toMap();
		Spec spec;
		spec.id = map.value(QStringLiteral("id")).toString();
		if (spec.id.isEmpty() || this->spec(spec.id))
			continue;
		spec.title = map.value(QStringLiteral("title")).toString();
		spec.kind = map.value(QStringLiteral("kind"), QStringLiteral("text")).toString();
		spec.anchor = map.value(QStringLiteral("anchor")).toString();
		spec.optional = spec.anchor.isEmpty() && map.value(QStringLiteral("optional")).toBool();
		spec.shown = map.value(QStringLiteral("shown"), true).toBool();
		specs_.append(spec);
	}
	// The order is made whole before anyone is told: a handler may move a column.
	load();
	Q_EMIT columnsChanged();
}

bool ColumnArrangement::touched() const
{
	QStringList defaults;
	for (const auto& spec : specs_)
		defaults << spec.id;
	return order_ != normalized(defaults) || !widths_.isEmpty() || !shown_.isEmpty() || !hidden_.isEmpty();
}

const ColumnArrangement::Spec* ColumnArrangement::spec(const QString& id) const
{
	for (const auto& spec : specs_)
		if (spec.id == id)
			return &spec;
	return nullptr;
}

// The wanted order made whole: the start anchors first and the end anchors
// last, each in their default order; every other known column as wanted,
// and one the wanted order lacks after its default predecessor.
QStringList ColumnArrangement::normalized(const QStringList& wanted) const
{
	QStringList start, end, middle;
	for (const auto& spec : specs_) {
		if (spec.anchor == QLatin1String("start"))
			start << spec.id;
		else if (spec.anchor == QLatin1String("end"))
			end << spec.id;
	}
	for (const auto& id : wanted) {
		const auto* known = spec(id);
		if (known && known->anchor.isEmpty() && !middle.contains(id))
			middle << id;
	}
	QString before;
	for (const auto& spec : specs_) {
		if (!spec.anchor.isEmpty())
			continue;
		if (!middle.contains(spec.id))
			middle.insert(before.isEmpty() ? 0 : int(middle.indexOf(before)) + 1, spec.id);
		before = spec.id;
	}
	return start + middle + end;
}

double ColumnArrangement::widthEms(const QString& id) const
{
	return widths_.value(id, -1.0);
}

QString ColumnArrangement::visibility(const QString& id) const
{
	if (hidden_.contains(id))
		return QStringLiteral("hidden");
	if (shown_.contains(id))
		return QStringLiteral("shown");
	return QStringLiteral("auto");
}

bool ColumnArrangement::shownWhen(const QString& id, bool automatic) const
{
	if (hidden_.contains(id))
		return false;
	return shown_.contains(id) || automatic;
}

bool ColumnArrangement::canMove(const QString& id) const
{
	const auto* known = spec(id);
	return known && known->anchor.isEmpty();
}

QVariantMap ColumnArrangement::column(const QString& id) const
{
	const auto* known = spec(id);
	if (!known)
		return {};
	return {{QStringLiteral("id"), known->id},           {QStringLiteral("title"), known->title},
	        {QStringLiteral("kind"), known->kind},       {QStringLiteral("anchor"), known->anchor},
	        {QStringLiteral("optional"), known->optional}, {QStringLiteral("shown"), known->shown}};
}

QVariantList ColumnArrangement::optionalColumns(const QVariantMap& automatic) const
{
	QVariantList out;
	for (const auto& spec : specs_) {
		if (!spec.optional)
			continue;
		const bool byPanel = automatic.contains(spec.id) ? automatic.value(spec.id).toBool() : spec.shown;
		out << QVariantMap{{QStringLiteral("id"), spec.id},
		                   {QStringLiteral("title"), spec.title},
		                   {QStringLiteral("shown"), shownWhen(spec.id, byPanel)}};
	}
	return out;
}

bool ColumnArrangement::move(const QString& id, int index)
{
	if (!canMove(id))
		return false;
	auto order = order_;
	const auto from = int(order.indexOf(id));
	if (from < 0)
		return false;
	order.removeAt(from);
	int first = 0, last = int(order.size());
	const auto anchored = [this, &order](qsizetype at, const char* anchor) {
		const auto* known = spec(order.at(at));
		return known && known->anchor == QLatin1String(anchor);
	};
	while (first < last && anchored(first, "start"))
		++first;
	while (last > first && anchored(last - 1, "end"))
		--last;
	index = std::clamp(index, first, last);
	order.insert(index, id);
	if (order == order_)
		return false;
	order_ = order;
	bump();
	return true;
}

bool ColumnArrangement::moveBy(const QString& id, int step)
{
	const auto at = indexOf(id);
	if (at < 0 || step == 0)
		return false;
	return move(id, at + step);
}

bool ColumnArrangement::setWidthEms(const QString& id, double ems)
{
	const auto* known = spec(id);
	if (!known || known->kind == QLatin1String("action") ||
	    !std::isfinite(ems) || ems <= 0)
		return false;
	ems = std::min(widestEms, std::round(ems * widthSteps) / widthSteps);
	if (widths_.value(id, -1.0) == ems)
		return false;
	widths_.insert(id, ems);
	bump();
	return true;
}

bool ColumnArrangement::fit(const QString& id)
{
	if (!widths_.remove(id))
		return false;
	bump();
	return true;
}

bool ColumnArrangement::setShown(const QString& id, bool shown)
{
	const auto* known = spec(id);
	if (!known || !known->optional)
		return false;
	const bool wasShown = shown_.contains(id), wasHidden = hidden_.contains(id);
	shown_.remove(id);
	hidden_.remove(id);
	(shown ? shown_ : hidden_).insert(id);
	if (wasShown == shown && wasHidden == !shown)
		return false;
	bump();
	return true;
}

bool ColumnArrangement::reset()
{
	if (!touched())
		return false;
	const auto before = state();
	QStringList defaults;
	for (const auto& spec : std::as_const(specs_))
		defaults << spec.id;
	order_ = normalized(defaults);
	widths_.clear();
	shown_.clear();
	hidden_.clear();
	bump();
	if (auto* history = ColumnStore::instance()->history())
		history->record(tr("Reset Columns"), {UndoPart{this, QStringLiteral("columns"), before, state()}});
	return true;
}

QVariantMap ColumnArrangement::state() const
{
	QVariantMap widths;
	for (auto it = widths_.cbegin(); it != widths_.cend(); ++it)
		widths.insert(it.key(), it.value());
	QStringList shown(shown_.cbegin(), shown_.cend()), hidden(hidden_.cbegin(), hidden_.cend());
	shown.sort();
	hidden.sort();
	return {{QStringLiteral("version"), stateVersion},
	        {QStringLiteral("order"), order_},
	        {QStringLiteral("widths"), widths},
	        {QStringLiteral("shown"), shown},
	        {QStringLiteral("hidden"), hidden}};
}

// A state from the store or an undo step: its columns that the panel still
// has, in its order, the rest at their default places.
void ColumnArrangement::apply(const QVariantMap& state)
{
	const bool known = state.value(QStringLiteral("version")).toInt() == stateVersion;
	order_ = normalized(known ? state.value(QStringLiteral("order")).toStringList() : QStringList{});
	widths_.clear();
	shown_.clear();
	hidden_.clear();
	if (!known)
		return;
	const auto widths = state.value(QStringLiteral("widths")).toMap();
	for (auto it = widths.cbegin(); it != widths.cend(); ++it) {
		const auto* column = spec(it.key());
		const auto ems = it.value().toDouble();
		if (column && column->kind != QLatin1String("action") &&
		    std::isfinite(ems) && ems > 0)
			widths_.insert(it.key(), std::min(widestEms, ems));
	}
	const auto shown = state.value(QStringLiteral("shown")).toStringList();
	for (const auto& id : shown)
		if (const auto* column = spec(id); column && column->optional)
			shown_.insert(id);
	const auto hidden = state.value(QStringLiteral("hidden")).toStringList();
	for (const auto& id : hidden)
		if (const auto* column = spec(id); column && column->optional && !shown_.contains(id))
			hidden_.insert(id);
}

bool ColumnArrangement::restore(const QVariantMap& state)
{
	const auto before = this->state();
	apply(state);
	if (this->state() == before)
		return false;
	bump();
	return true;
}

UndoOutcome ColumnArrangement::applyUndoState(const QString& kind, const QVariantMap& state, const QStringList&)
{
	if (kind != QLatin1String("columns"))
		return {UndoOutcome::Kind::Skipped, {}};
	restore(state);
	return {};
}

void ColumnArrangement::load()
{
	loading_ = true;
	const auto before = state();
	apply(key_.isEmpty() ? QVariantMap{} : ColumnStore::instance()->layout(key_));
	loading_ = false;
	if (state() != before || revision_ == 0)
		bump();
}

void ColumnArrangement::save()
{
	if (loading_ || key_.isEmpty() || specs_.isEmpty())
		return;
	ColumnStore::instance()->setLayout(key_, touched() ? state() : QVariantMap{});
}

void ColumnArrangement::bump()
{
	++revision_;
	save();
	Q_EMIT changed();
}
} // namespace telemetry::ux
