#include "Heating.hpp"

void Heating::warmer()
{
	// connection() goes past allowChanges, which the elements in QML ask by themselves: ask it here.
	if (!session->allowChanges()) return say("This program does not change the device.");
	say({}); // what was said of the time before
	const auto limit = session->connection()->endpoint("room/Limit");
	limit.read<float>(this, [this, limit](const auto& now) {
		if (!now) return say(now.problem());
		limit.write(this, now.value() + 0.5F, [this](const auto& answer) {
			say(answer ? "done" : answer.problem());
			// The log hears of the elements by itself, and of this from here.
			if (answer) session->log()->add("Half a degree more", "Heating");
			else session->log()->error(answer.problem(), "Heating");
		});
	});
}
