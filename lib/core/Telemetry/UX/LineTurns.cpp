#include "LineTurns.hpp"
#include <QtCore/QMutex>
#include <QtCore/QThread>
#include <algorithm>
#include <chrono>

namespace telemetry::ux {
namespace {
// Made by whoever comes first, and there for as long as the program: whoever goes last still finds it.
struct All {
	QMutex mutex;
	std::vector<LineTurns*> turns;
};
All& all()
{
	static auto* const turns = new All;
	return *turns;
}
} // namespace

LineTurns::LineTurns(Ask ask) : ask_(std::move(ask)), thread_(QThread::currentThreadId())
{
	const QMutexLocker lock(&all().mutex);
	all().turns.push_back(this);
}

LineTurns::~LineTurns()
{
	const QMutexLocker lock(&all().mutex);
	std::erase(all().turns, this);
}

std::vector<LineTurn> LineTurns::of(const void* line)
{
	std::vector<LineTurn> out;
	const auto here = QThread::currentThreadId();
	const QMutexLocker lock(&all().mutex);
	for (const auto* each : all().turns)
		if (line && each->thread_ == here)
			each->ask_(line, out);
	return out;
}

qint64 LineTurns::nowNs() noexcept
{
	return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

} // namespace telemetry::ux
