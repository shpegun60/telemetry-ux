#include "TraceDescription.hpp"
#include <bit>

namespace telemetry::ux {
bool describeTrace(WatchTraces& traces, const PathValue& value)
{
	const auto& path = value.path;
	const auto& facts = value.facts;
	const bool states = value.states();
	traces.setUnit(path, states ? QString{} : facts.unit);
	// A reading comes here as a number: its bits are those of the value's own type.
	traces.setDecimals(path, states ? -1 : facts.decimals, [facts, code = value.scalar](double number) {
		const auto bits = code == ScalarCode::F32 ? std::uint64_t(std::bit_cast<std::uint32_t>(static_cast<float>(number))) : std::bit_cast<std::uint64_t>(number);
		const auto whole = detail::scalarEditorBits(bits, code), drawn = value_limits::rounded(facts, bits, code);
		return WatchTraces::Drawn{drawn.isEmpty() ? whole : drawn, whole};
	});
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
