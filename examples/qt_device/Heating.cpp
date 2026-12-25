#include "Heating.hpp"

void Heating::warmer()
{
	const auto limit = session->connection()->endpoint("room/Limit");
	limit.read<float>(this, [this, limit](const auto& now) {
		if (!now) return say(now.problem());
		limit.write(this, now.value() + 0.5F, [this](const auto& answer) {
			say(answer ? "done" : answer.problem());
		});
	});
}
