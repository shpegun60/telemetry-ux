#include "DiskWork.hpp"
#include "SamePlace.hpp"
#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QFuture>
#include <QtCore/QHash>
#include <QtCore/QMutex>
#include <QtCore/QPromise>
#include <QtCore/QSaveFile>
#include <QtCore/QThreadPool>
#include <QtCore/QWaitCondition>
#include <atomic>
#include <memory>

namespace telemetry::ux::disk {
namespace {
// One thread, so it is in order. It is waited for as the application object goes: of a program that ends by exit() with its statics, and then exit() holds a lock. Whatever Qt makes the
// first time it is used needs that lock, and the two would stand for ever. So what is used to write a file is used once here, in a file that is never there, and nothing is put on the
// disk for good by that: whoever gives something away first is the thread of a window, and would wait for it.
QThreadPool& pool()
{
	static auto* const pool = [] {
		// What refuses says why, too.
		QSaveFile refused(QDir::tempPath());
		(void)refused.open(QIODevice::WriteOnly);
		(void)refused.errorString();
		QSaveFile first(QDir::temp().filePath(QStringLiteral("telemetry-%1").arg(QCoreApplication::applicationPid())));
		(void)QDir().mkpath(QDir::tempPath());
		if (first.open(QIODevice::WriteOnly)) {
			(void)first.write(QDateTime::currentDateTime().toString(Qt::ISODateWithMs).toUtf8());
			first.cancelWriting();
		}
		auto* made = new QThreadPool;
		made->setMaxThreadCount(1);
		return made;
	}();
	static const struct Last {
		~Last() { pool->waitForDone(10000); }
	} last;
	return *pool;
}
std::atomic<bool> awaited = false;
// How much is on its way of each file, and why the last of it was refused.
struct Files {
	QMutex mutex;
	QWaitCondition less;
	QHash<QString, int> open;
	QHash<QString, QString> refused;
};
Files& files()
{
	static auto* const all = new Files;
	return *all;
}
// Under the lock: the place as it was written when something was given for it, or as it is written here where nothing was.
QString keyOf(const QString& file)
{
	if (file.isEmpty())
		return {};
	const auto place = QDir::cleanPath(QFileInfo(file).absoluteFilePath());
	const auto& all = files();
	if (all.open.contains(place) || all.refused.contains(place))
		return place;
	for (auto each = all.open.keyBegin(); each != all.open.keyEnd(); ++each)
		if (samePlace(*each, place))
			return *each;
	for (auto each = all.refused.keyBegin(); each != all.refused.keyEnd(); ++each)
		if (samePlace(*each, place))
			return *each;
	return place;
}
} // namespace

void later(std::function<QString()> work, QObject* to, std::function<void(const QString&)> done, const QString& file)
{
	// Before there is an application object, and after it has gone, nobody would wait for that thread.
	if (!QCoreApplication::instance()) {
		finish();
		if (const auto why = work(); to && done)
			done(why);
		return;
	}
	QString key;
	if (!file.isEmpty()) {
		const QMutexLocker lock(&files().mutex);
		key = keyOf(file);
		++files().open[key];
	}
	auto promise = std::make_shared<QPromise<QString>>();
	if (to && done)
		promise->future().then(to, std::move(done));
	promise->start();
	if (!awaited.exchange(true))
		qAddPostRoutine([] {
			awaited = false;
			finish();
		});
	pool().start([promise, key, work = std::move(work)] {
		const auto why = work();
		if (!key.isEmpty()) {
			const QMutexLocker lock(&files().mutex);
			if (--files().open[key] == 0)
				files().open.remove(key);
			if (why.isEmpty())
				files().refused.remove(key);
			else
				files().refused.insert(key, why);
			files().less.wakeAll();
		}
		promise->addResult(why);
		promise->finish();
	});
}

QString finish(const QString& file)
{
	const QMutexLocker lock(&files().mutex);
	const auto key = keyOf(file);
	while (files().open.contains(key))
		files().less.wait(&files().mutex);
	return files().refused.take(key);
}

void finish()
{
	pool().waitForDone();
}

} // namespace telemetry::ux::disk
