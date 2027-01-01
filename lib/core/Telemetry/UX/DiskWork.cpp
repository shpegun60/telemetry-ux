#include "DiskWork.hpp"
#include <QtCore/QFuture>
#include <QtCore/QPromise>
#include <QtCore/QThreadPool>
#include <memory>

namespace telemetry::ux::disk {
namespace {
// One thread, so it is in order. What is left is done before it goes, with the statics of the program.
QThreadPool& pool()
{
	static struct Pool : QThreadPool {
		Pool() { setMaxThreadCount(1); }
	} pool;
	return pool;
}
} // namespace

void later(std::function<QString()> work, QObject* to, std::function<void(const QString&)> done)
{
	auto promise = std::make_shared<QPromise<QString>>();
	if (to && done)
		promise->future().then(to, std::move(done));
	promise->start();
	pool().start([promise, work = std::move(work)] {
		promise->addResult(work());
		promise->finish();
	});
}

void finish()
{
	pool().waitForDone();
}

} // namespace telemetry::ux::disk
