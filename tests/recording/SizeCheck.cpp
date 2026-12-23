// What a recording costs on disk: a realistic one (the emulator's Rich profile, see
// RealisticRecording.hpp) is written and the file's bytes are divided by its samples.
// An older file in the way is refused in words, not read. MIT.
#include "RealisticRecording.hpp"
#include <Telemetry/Recording/RecordingHistory.hpp>
#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFileInfo>
#include <QtCore/QEventLoop>
#include <QtCore/QTemporaryDir>
#include <QtCore/QThread>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlQuery>
#include <cstdio>
#include <functional>
#include <optional>

using namespace telemetry::recording;
namespace {
int checks = 0, failures = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++failures; std::fprintf(stderr, "FAIL %d: %s\n", __LINE__, #x); } } while (false)
// The cost on disk, in bytes of file per sample, of the real mixture (RealisticRecording.hpp)
// and of the 78-sample shape; the worst case, only batches of 3, is reported.
constexpr double maximumBytesPerSample = 50.0;
// Under a sanitizer the same code runs over a tenth of the samples: 250,000 took
// seven minutes there, and the cost per sample is the plain build's to measure.
#if defined(__SANITIZE_ADDRESS__)
#define RECORDING_SIZE_SANITIZED 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define RECORDING_SIZE_SANITIZED 1
#endif
#endif
#ifdef RECORDING_SIZE_SANITIZED
constexpr qint64 targetSamples = 25'000;
#else
constexpr qint64 targetSamples = 250'000;
#endif

bool waitFor(const std::function<bool()>& done, int milliseconds = 120000)
{
    QElapsedTimer timer;
    timer.start();
    while (!done() && timer.elapsed() < milliseconds) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
        QThread::msleep(1);
    }
    return done();
}
class Db {
public:
    explicit Db(const QString& path) : name_(QUuid::createUuid().toString()), db_(QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name_))
    { db_.setDatabaseName(path); CHECK(db_.open()); }
    ~Db() { db_.close(); db_ = {}; QSqlDatabase::removeDatabase(name_); }
    QVariant scalar(const QString& text)
    {
        QSqlQuery query(db_);
        if (!query.exec(text) || !query.next()) return {};
        return query.value(0);
    }
    void exec(const QString& text) { QSqlQuery query(db_); CHECK(query.exec(text)); }
private:
    QString name_;
    QSqlDatabase db_;
};

double size(const QString& root, realistic::Shape shape, const QString& name)
{
    const auto parameters = realistic::context(root, shape, name);
    realistic::Generator generator(shape);
    {
        RecordingStore store;
        CHECK(store.start(parameters, {4096, 64 * 1024 * 1024}));
        CHECK(waitFor([&] { return store.progress().state == RecordingStore::State::Recording; }));
        while (generator.samples() < targetSamples) {
            while (!store.hasCapacity()) {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
                QThread::msleep(1);
            }
            CHECK(store.submit(generator.next()) == RecordingStore::Submission::Queued);
        }
        CHECK(store.stop());
        CHECK(waitFor([&] { return store.progress().state == RecordingStore::State::Finished; }));
        CHECK(store.progress().committed == generator.sequence());
    }
    const auto path = QDir(parameters.folder).filePath(parameters.file);
    qint64 samples = 0, pages = 0, pageSize = 0, free = 0;
    {
        Db db(path);
        samples = db.scalar(QStringLiteral("SELECT count(*) FROM samples")).toLongLong();
        // Whatever the WAL still holds goes into the file first.
        db.exec(QStringLiteral("PRAGMA wal_checkpoint(TRUNCATE)"));
        pages = db.scalar(QStringLiteral("PRAGMA page_count")).toLongLong();
        pageSize = db.scalar(QStringLiteral("PRAGMA page_size")).toLongLong();
        free = db.scalar(QStringLiteral("PRAGMA freelist_count")).toLongLong();
    }
    const qint64 bytes = QFileInfo(path).size();
    CHECK(samples == generator.samples());
    CHECK(bytes == pages * pageSize);
    const double perSample = samples ? double(bytes) / double(samples) : 1e9;
    std::printf("Recording size, %s: %lld samples in %lld batches, %lld bytes (%lld pages, %lld free), %.1f bytes per sample\n",
                realistic::nameOf(shape), (long long)samples, (long long)generator.sequence(), (long long)bytes,
                (long long)pages, (long long)free, perSample);
    return perSample;
}

// A file of an older schema version is refused in words by the writer and by the
// reader, and left as it was. Version 6 is the last of the old layout.
void oldVersionRefused(const QString& root)
{
    for (const int version : {1, 5, 6}) {
        const auto parameters = realistic::context(root, realistic::Shape::Mixture, QStringLiteral("old/v%1.sqlite").arg(version));
        QDir().mkpath(QDir(parameters.folder).filePath(QStringLiteral("old")));
        const auto path = QDir(parameters.folder).filePath(parameters.file);
        {
            Db db(path);
            db.exec(QStringLiteral("CREATE TABLE stand_in(x)"));
            db.exec(QStringLiteral("PRAGMA application_id=%1").arg(0x544c5231));
            db.exec(QStringLiteral("PRAGMA user_version=%1").arg(version));
        }
        const auto before = QFileInfo(path).size();
        RecordingStore store;
        CHECK(store.start(parameters));
        CHECK(waitFor([&] { return store.progress().state == RecordingStore::State::Failed; }));
        const auto error = store.progress().error;
        CHECK(error.contains(QStringLiteral("older format")) && error.contains(QStringLiteral("v%1.sqlite").arg(version)));
        CHECK(!error.contains(QStringLiteral("Unsupported")));

        HistoryReader reader;
        HistoryRequest request;
        request.folder = parameters.folder;
        request.file = parameters.file;
        request.mode = HistoryRequest::Mode::Catalog;
        std::optional<HistoryResult> result;
        QObject consumer;
        CHECK(reader.submit(&consumer, request, [&](HistoryResult value) { result = std::move(value); }) != 0);
        CHECK(waitFor([&] { return result.has_value(); }));
        CHECK(result && result->oldPaths && result->error == recordingOldPathsWords() && result->seriesList.isEmpty());
        CHECK(result && result->error.contains(QStringLiteral("older format")));
        reader.release(parameters.folder, [] {});
        CHECK(QFileInfo(path).size() == before);
    }
}
} // namespace

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir directory;
    CHECK(directory.isValid());
    CHECK(size(directory.path(), realistic::Shape::Mixture, QStringLiteral("mixture.sqlite")) <= maximumBytesPerSample);
    CHECK(size(directory.path(), realistic::Shape::Wide, QStringLiteral("wide.sqlite")) <= maximumBytesPerSample);
    size(directory.path(), realistic::Shape::Three, QStringLiteral("three.sqlite")); // reported only
    oldVersionRefused(directory.path());
    std::printf("Recording size checks=%d failures=%d\n", checks, failures);
    return failures ? 1 : 0;
}
