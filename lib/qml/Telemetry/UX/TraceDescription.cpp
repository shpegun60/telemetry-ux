#include "TraceDescription.hpp"
#include "ValueLimitsWords.hpp"
#include "WatchlistModel.hpp"

namespace telemetry::ux {
bool describeTrace(WatchTraces& traces, const QString& path, const QModelIndex& row, const runtime::RuntimeSchema& schema)
{
	const bool states = row.data(WatchlistModel::CategoricalRole).toBool();
	traces.setUnit(path, states ? QString{} : row.data(WatchlistModel::UnitRole).toString());
	const auto utf8 = path.toUtf8();
	const auto facts = !states && schema.valid()
	                       ? value_limits::facts(schema, std::string_view(utf8.constData(), std::size_t(utf8.size())))
	                       : value_limits::Facts{};
	if (facts.range)
		traces.setRange(path, value_limits::numberOf(facts.low, facts.number), value_limits::numberOf(facts.high, facts.number),
		                value_limits::beyondWords(facts, value_limits::Beyond::Above),
		                value_limits::beyondWords(facts, value_limits::Beyond::Below),
		                value_limits::beyondWords(facts, value_limits::Beyond::Outside), facts.lowText(), facts.highText());
	else
		traces.clearRange(path);
	if (!states)
		return false;
	// An enum's names by code, from its editor's choices ("Idle (0)" and "0").
	QHash<qint64, QString> names;
	const auto choices = row.data(WatchlistModel::EditorChoicesRole).toList();
	for (const auto& choice : choices) {
		const auto map = choice.toMap();
		bool ok = false;
		const auto code = map.value(QStringLiteral("text")).toString().toLongLong(&ok);
		const auto label = map.value(QStringLiteral("label")).toString();
		const auto open = label.lastIndexOf(QStringLiteral(" ("));
		if (ok && open > 0)
			names.insert(code, label.left(open));
	}
	traces.setStates(path, std::move(names));
	return true;
}
} // namespace telemetry::ux
