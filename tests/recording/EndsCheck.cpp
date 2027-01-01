// A program that ends by exit() in the first moments of a recording, or of reading one. Windows takes its threads away then
// wherever they are, and one that had a lock of Qt or of the C++ runtime in its hand left the end of the program waiting for that
// without end: one writer in a hundred, one reader in thirty. So SQLite's driver is there before such a thread begins, and the
// thread has ended before the statics have gone. Both are held for certain. The ends beside them are few, for each is a
// program of its own and a thousand of them are a burden for the computer; one that stands is ended by the handle of who
// started it. MIT.
#include "RealisticRecording.hpp"
#include <Telemetry/Recording/RecordingHistory.hpp>
#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QEventLoop>
#include <QtCore/QFile>
#include <QtCore/QProcess>
#include <QtCore/QTemporaryDir>
#include <QtCore/QThread>
#include <cstdio>
#include <cstdlib>
#include <list>
#include <memory>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

using namespace telemetry::recording;
namespace {
int checks = 0, failures = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++failures; std::fprintf(stderr, "FAIL %d: %s\n", __LINE__, #x); } } while (false)
void goesOn(int microseconds)
{
    QElapsedTimer clock;
    clock.start();
    do QCoreApplication::processEvents(QEventLoop::AllEvents, 1);
    while (clock.nsecsElapsed() < qint64(microseconds) * 1000);
}
// Whether Qt's SQLite driver is in this program now.
bool driverIsHere()
{
#ifdef Q_OS_WIN
    return GetModuleHandleW(L"qsqlite.dll") || GetModuleHandleW(L"qsqlited.dll");
#else
    QFile maps(QStringLiteral("/proc/self/maps"));
    return !maps.open(QIODevice::ReadOnly) || maps.readAll().contains("libqsqlite");
#endif
}
enum { Went = 0, NotBegun = 3, WasHere = 4, NotHere = 5, NotAwaited = 6 };
// What is left as the last static goes, after those of the library.
struct Left {
    const RecordingStore* store = nullptr;
    const HistoryReader* reader = nullptr;
    ~Left()
    {
        if (store && store->progress().state != RecordingStore::State::Finished) std::_Exit(NotAwaited);
        if (reader && reader->statistics().open > 0) std::_Exit(NotAwaited);
    }
} left;
// The program that ends: it writes its first recording, or reads one. "-1": not for how long, but whether the driver is here
// as soon as it has been asked for, when the thread has had no time yet. "-2": whether the thread is awaited, in the middle of it.
int ends(const QStringList& arguments)
{
    const auto what = arguments.value(2), root = arguments.value(3);
    const int after = arguments.value(4).toInt();
    if (what == u"stands")
        for (;;) QThread::sleep(1);
    RecordingStore store;
    HistoryReader reader;
    bool read = false;
    if (driverIsHere() && after < 0) return WasHere;
    if (what == u"writes") {
        if (!store.start(realistic::context(root, realistic::Shape::Mixture, QStringLiteral("ends-%1.sqlite").arg(QCoreApplication::applicationPid())))) return NotBegun;
    } else {
        HistoryRequest request;
        request.mode = HistoryRequest::Mode::Catalog;
        request.folder = root;
        request.file = QStringLiteral("read.sqlite");
        if (!reader.submit(&store, request, [&read](HistoryResult) { read = true; })) return NotBegun;
    }
    if (after == -1) return driverIsHere() ? Went : NotHere;
    if (after == -2) {
        while (what == u"writes" ? store.progress().state == RecordingStore::State::Starting : !read) goesOn(1000);
        if (what == u"writes" ? store.progress().state != RecordingStore::State::Recording : reader.statistics().open != 1) return NotBegun;
        if (what == u"writes") left.store = &store;
        else left.reader = &reader;
        std::exit(Went);
    }
    goesOn(after);
    std::exit(Went);
}
std::unique_ptr<QProcess> program(const QString& what, const QString& root, qint64 after)
{
    auto process = std::make_unique<QProcess>();
    process->setProcessChannelMode(QProcess::ForwardedErrorChannel);
    process->start(QCoreApplication::applicationFilePath(), {QStringLiteral("ends"), what, root, QString::number(after)});
    return process;
}
struct Result {
    int stood = 0, badly = 0;
};
// So many of them, each after another time within the first `within` ms, four side by side; no more once `enough` have stood.
Result many(const QString& what, const QString& root, int times, int within, int standsMs, int enough)
{
    struct One {
        std::unique_ptr<QProcess> process;
        QElapsedTimer since;
    };
    std::list<One> running;
    Result result;
    for (int given = 0; given < times || !running.empty();) {
        if (result.stood >= enough) given = times;
        while (given < times && running.size() < 4) {
            One one{program(what, root, qint64(given) * within * 1000 / times), {}};
            one.since.start();
            running.push_back(std::move(one));
            ++given;
        }
        QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
        for (auto one = running.begin(); one != running.end();) {
            const bool over = one->process->state() == QProcess::NotRunning;
            const bool stands = !over && one->since.elapsed() > standsMs;
            if (stands) {
                ++result.stood;
                one->process->kill();
                CHECK(one->process->waitForFinished(10000));
            } else if (over && (one->process->exitStatus() != QProcess::NormalExit || one->process->exitCode() != Went)) {
                ++result.badly;
            }
            one = over || stands ? running.erase(one) : std::next(one);
        }
        QThread::msleep(1);
    }
    return result;
}
} // namespace

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    const auto arguments = app.arguments();
    if (arguments.value(1) == u"ends") return ends(arguments);
    QTemporaryDir folder(QDir::currentPath() + QStringLiteral("/ends-XXXXXX"));
    CHECK(folder.isValid());
    const auto root = QFileInfo(folder.path()).canonicalFilePath();
    {
        RecordingStore store;
        CHECK(store.start(realistic::context(root, realistic::Shape::Mixture, QStringLiteral("read.sqlite"))));
        while (store.progress().state == RecordingStore::State::Starting) goesOn(1000);
        CHECK(store.progress().state == RecordingStore::State::Recording);
        CHECK(store.stop());
        while (store.progress().state == RecordingStore::State::Draining) goesOn(1000);
    }
    // One that stands is ended, and does not take this check with it.
    CHECK(many(QStringLiteral("stands"), root, 1, 1, 1000, 1).stood == 1);
    // By hand: how many.
    const int times = arguments.size() > 1 ? arguments[1].toInt() : 60;
    for (const auto& [what, within] : {std::pair{"writes", 120}, {"reads", 5}}) {
        const auto says = [&, what = what](int question) {
            const auto asked = program(QLatin1String(what), root, question);
            return asked->waitForFinished(60000) && asked->exitStatus() == QProcess::NormalExit && asked->exitCode() == Went;
        };
        const bool there = says(-1), awaited = says(-2);
        std::printf("a program that %s a recording: the driver is %s as its thread begins, and that is %s under exit()\n", what, there ? "there" : "NOT there", awaited ? "awaited" : "NOT awaited");
        CHECK(there && awaited);
        QElapsedTimer clock;
        clock.start();
        const auto of = many(QLatin1String(what), root, times, within, 30000, 1);
        std::printf("  and it ends by exit() in its first %d ms: %d ends, %d stood, %d went wrong, %.1f s\n", within, times, of.stood, of.badly, double(clock.elapsed()) / 1000);
        CHECK(of.stood == 0 && of.badly == 0);
    }
    std::printf("recording-ends: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
