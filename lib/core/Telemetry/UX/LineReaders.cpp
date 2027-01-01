#include "LineReaders.hpp"
#include <QtCore/QMutex>
#include <QtCore/QThread>
#include <algorithm>
#include <vector>

namespace telemetry::ux {
namespace {
// Made by whoever comes first, and there for as long as the program: whoever goes last still finds it.
struct All {
	QMutex mutex;
	std::vector<LineReaders*> readers;
};
All& all()
{
	static auto* const readers = new All;
	return *readers;
}
} // namespace

LineReaders::LineReaders(Reads reads) : reads_(std::move(reads)), thread_(QThread::currentThreadId())
{
	const QMutexLocker lock(&all().mutex);
	all().readers.push_back(this);
}

LineReaders::~LineReaders()
{
	const QMutexLocker lock(&all().mutex);
	std::erase(all().readers, this);
}

bool LineReaders::any(const void* line)
{
	const auto here = QThread::currentThreadId();
	const QMutexLocker lock(&all().mutex);
	return line && std::any_of(all().readers.cbegin(), all().readers.cend(), [&](const LineReaders* each) { return each->thread_ == here && each->reads_(line); });
}

} // namespace telemetry::ux
