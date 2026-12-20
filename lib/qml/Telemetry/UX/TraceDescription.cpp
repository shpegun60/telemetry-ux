#include "TraceDescription.hpp"
#include <bit>

namespace telemetry::ux {
bool describeTrace(WatchTraces& traces, const PathValue& value)
{
	const auto& path = value.path;
	const auto& facts = value.facts;
	const bool states = value.states();
	traces.setUnit(path, states ? QString{} : facts.unit);
	if (facts.range && !states)
		traces.setRange(path, value_limits::numberOf(facts.low, facts.number), value_limits::numberOf(facts.high, facts.number),
		                value_limits::beyondWords(facts, value_limits::Beyond::Above),
		                value_limits::beyondWords(facts, value_limits::Beyond::Below),
		                value_limits::beyondWords(facts, value_limits::Beyond::Outside), facts.lowText(), facts.highText());
	else
		traces.clearRange(path);
	if (!states)
		return false;
	// An enum's names by code, as a reading's number is.
	QHash<qint64, QString> names;
	for (auto name = value.names.cbegin(); name != value.names.cend(); ++name)
		names.insert(WatchTraces::stateCode(value_limits::numberOf(name.key(), value.scalar)), name.value());
	traces.setStates(path, std::move(names));
	return true;
}
} // namespace telemetry::ux
