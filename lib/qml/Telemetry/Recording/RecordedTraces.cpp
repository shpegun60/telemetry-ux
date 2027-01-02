// A recording's runs, drawn by the live Plot's TracePlot (TR-2; here since DQ-1f). MIT.
#include "RecordedTraces.hpp"
#include <Telemetry/Recording/LocalPath.hpp>
#include <Telemetry/Telling.hpp>
#include <Telemetry/UX/DeviceNames.hpp>
#include <Telemetry/UX/TraceView.hpp>
#include <Telemetry/UX/ValueLimitsWords.hpp>
#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QHash>
#include <QtCore/QLocale>
#include <QtCore/QSet>
#include <QtCore/QUuid>
#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <limits>
#include <utility>

namespace telemetry::ux {
namespace {
constexpr quint32 catalogLane = 0;
// Past every curve's: the values of the session chosen, those of another one, the parts of
// what is plotted across every run.
constexpr quint32 chosenLane = 0xfffffff0, otherLane = 0xfffffff1, partsLane = 0xfffffff2;
constexpr quint32 countLane = 0xfffffff4; // three of them: what can be saved
constexpr quint32 everLane = 0xfffffff7; // two of them: the run shown, and another one asked for
constexpr int pagePoints = 4096;
// Between a value's path and the run in a part's key: a unit separator never appears in a path.
constexpr QChar partMark{0x1f};
constexpr qint64 farFuture = std::numeric_limits<qint64>::max();
// The live Plot's palette (TracePlot.curveColors), so a saved colour of the
// old Trend that is its palette place's stays "the palette's".
constexpr std::array<QLatin1StringView, 16> palette{{
    QLatin1StringView{"#58a6ff"}, QLatin1StringView{"#f3b562"}, QLatin1StringView{"#56c8a0"}, QLatin1StringView{"#d49bff"},
    QLatin1StringView{"#ff7e8f"}, QLatin1StringView{"#62d4e6"}, QLatin1StringView{"#d8ce67"}, QLatin1StringView{"#a3b8cc"},
    QLatin1StringView{"#9cc3ff"}, QLatin1StringView{"#e98b55"}, QLatin1StringView{"#a5d98c"}, QLatin1StringView{"#ed9fce"},
    QLatin1StringView{"#b6a0ef"}, QLatin1StringView{"#7ac7c4"}, QLatin1StringView{"#cfaa85"}, QLatin1StringView{"#c7cdd5"}}};

quint32 laneOf(int slot, int kind)
{
    return 1 + quint32(slot) * 3 + quint32(kind);
}
bool validColor(const QString& value)
{
    if (value.size() != 7 || value.front() != u'#')
        return false;
    for (const auto c : QStringView(value).mid(1))
        if (!((c >= u'0' && c <= u'9') || (c >= u'a' && c <= u'f') || (c >= u'A' && c <= u'F')))
            return false;
    return true;
}
// A saved number of the old Trend: its exact text, finite.
bool finiteText(const QVariant& value, double& number)
{
    if (value.metaType().id() != QMetaType::QString)
        return false;
    const auto text = value.toString();
    if (text.isEmpty() || text.size() > 32 || text.trimmed() != text)
        return false;
    bool valid = false;
    const auto parsed = text.toDouble(&valid);
    if (!valid || !std::isfinite(parsed))
        return false;
    number = parsed;
    return true;
}
bool numeric(const QVariant& value)
{
    const auto type = value.metaType().id();
    return type == QMetaType::Int || type == QMetaType::UInt || type == QMetaType::LongLong ||
           type == QMetaType::ULongLong || type == QMetaType::Double;
}
// A run, session and Field as the old Trend saved them: strings.
bool savedIdentity(const QVariantMap& value, QString& run, qint64& session, qint64& field)
{
    for (const auto* key : {"runId", "session", "field"})
        if (value.value(QLatin1String(key)).metaType().id() != QMetaType::QString)
            return false;
    const auto runText = value.value(QStringLiteral("runId")).toString();
    const auto sessionText = value.value(QStringLiteral("session")).toString();
    const auto fieldText = value.value(QStringLiteral("field")).toString();
    if (runText.size() > 38 || sessionText.size() > 20 || fieldText.size() > 19)
        return false;
    const auto uuid = QUuid::fromString(runText);
    bool sessionOk = false, fieldOk = false;
    session = sessionText.toLongLong(&sessionOk);
    field = fieldText.toLongLong(&fieldOk);
    if (uuid.isNull() || !sessionOk || session <= 0 || !fieldOk || field < 0 || field >= (qint64{1} << 51))
        return false;
    run = uuid.toString(QUuid::WithoutBraces);
    return true;
}
bool states(const HistorySeries& series)
{
    return series.enumeration || series.scalar == RecordedScalar::Boolean;
}
// An enum label's code: its little-endian bytes, signed when the type is.
qint64 codeOf(RecordedScalar scalar, const QByteArray& raw)
{
    quint64 bits = 0;
    for (int i = 0; i < raw.size() && i < 8; ++i)
        bits |= quint64(quint8(raw[i])) << (8 * i);
    const bool isSigned = scalar == RecordedScalar::S8 || scalar == RecordedScalar::S16 || scalar == RecordedScalar::S32 ||
                          scalar == RecordedScalar::S64;
    if (isSigned && raw.size() > 0 && raw.size() < 8 && (bits & (quint64{1} << (raw.size() * 8 - 1))))
        bits |= ~quint64{0} << (raw.size() * 8);
    return qint64(bits);
}
// What a recording kept of a number's declaration, as the live Plot takes it.
value_limits::Facts factsOf(const HistorySeries& series)
{
    namespace limits = value_limits;
    using Code = telemetry::ScalarCode;
    constexpr std::array codes{Code::Bool, Code::U8, Code::S8, Code::U16, Code::S16, Code::U32,
                               Code::S32, Code::U64, Code::S64, Code::F32, Code::F64}; // RecordedScalar's order, from 1
    const auto bits = [](const QByteArray& raw) {
        return limits::littleEndian({reinterpret_cast<const std::byte*>(raw.constData()), std::size_t(raw.size())});
    };
    limits::Facts facts;
    facts.unit = series.unit;
    facts.range = !series.low.isEmpty() && !series.high.isEmpty();
    facts.number = codes[std::size_t(series.scalar) - 1];
    facts.low = bits(series.low);
    facts.high = bits(series.high);
    return facts;
}
// A state's words by code: a bool's "false" and "true", an enum's names.
QHash<qint64, QString> namesOf(const HistorySeries& series)
{
    QHash<qint64, QString> names;
    if (series.scalar == RecordedScalar::Boolean && !series.enumeration) {
        names.insert(0, QStringLiteral("false"));
        names.insert(1, QStringLiteral("true"));
    } else {
        for (const auto& label : series.labels)
            names.insert(codeOf(series.scalar, label.raw), label.name);
    }
    return names;
}
// The readings of a read within [from, through]: a state's read brings its
// neighbours outside the range too.
std::vector<TraceReading> clipped(std::vector<TraceReading> rows, qint64 from, qint64 through)
{
    rows.erase(std::remove_if(rows.begin(), rows.end(),
                              [&](const TraceReading& r) { return r.ns < from || r.ns > through; }),
               rows.end());
    return rows;
}
// A session that began because other values were chosen, by a program or in the Watchlist.
bool otherValues(const QString& reason)
{
    return reason == QStringLiteral("values") || reason == QStringLiteral("watchlist");
}
// "Today", "Yesterday", "14 Nov", "14 Nov 2025"; lower case for inside a sentence.
QString dayWords(const QDate& date, bool sentence)
{
    const auto today = QDate::currentDate();
    if (date == today)
        return sentence ? RecordedTraces::tr("today") : RecordedTraces::tr("Today");
    if (date == today.addDays(-1))
        return sentence ? RecordedTraces::tr("yesterday") : RecordedTraces::tr("Yesterday");
    return QLocale().toString(date, date.year() == today.year() ? QStringLiteral("d MMM") : QStringLiteral("d MMM yyyy"));
}
// "42 s", "15 min", "2 h 05 min".
QString durationWords(qint64 ms)
{
    const qint64 seconds = std::max<qint64>(0, (ms + 500) / 1000);
    if (seconds < 60)
        return RecordedTraces::tr("%1 s").arg(seconds);
    const qint64 minutes = (seconds + 30) / 60;
    if (minutes < 60)
        return RecordedTraces::tr("%1 min").arg(minutes);
    return RecordedTraces::tr("%1 h %2 min").arg(minutes / 60).arg(minutes % 60, 2, 10, QLatin1Char('0'));
}
// The same for a run of days: "7 days", "3 days 4 h"; under two days as above.
QString longDurationWords(qint64 ms)
{
    const qint64 hours = (ms + 1'800'000) / 3'600'000, days = hours / 24, rest = hours % 24;
    if (days < 2)
        return durationWords(ms);
    return rest ? RecordedTraces::tr("%1 days %2 h").arg(days).arg(rest) : RecordedTraces::tr("%1 days").arg(days);
}
// "Yesterday 07:05 to 22:40", "16 Dec 08:00 to 23 Dec 08:00": the day of both where they are not
// one, the seconds where a minute would say nothing.
QString spanWords(qint64 fromUtcMs, qint64 toUtcMs)
{
    const auto from = QDateTime::fromMSecsSinceEpoch(fromUtcMs), to = QDateTime::fromMSecsSinceEpoch(toUtcMs);
    const bool oneDay = from.date() == to.date();
    const auto form = oneDay && toUtcMs - fromUtcMs < 120'000 ? QStringLiteral("HH:mm:ss") : QStringLiteral("HH:mm");
    return RecordedTraces::tr("%1 %2 to %3").arg(dayWords(from.date(), false), from.toString(form),
                                                 (oneDay ? QString() : dayWords(to.date(), true) + u' ') + to.toString(form));
}
// "14 min 51 s", "42 s", "2 h 5 min 3 s".
QString exactDuration(qint64 ms)
{
    const qint64 seconds = std::max<qint64>(0, (ms + 500) / 1000);
    const qint64 h = seconds / 3600, m = seconds % 3600 / 60, s = seconds % 60;
    if (h > 0)
        return RecordedTraces::tr("%1 h %2 min %3 s").arg(h).arg(m).arg(s);
    if (m > 0)
        return RecordedTraces::tr("%1 min %2 s").arg(m).arg(s);
    return RecordedTraces::tr("%1 s").arg(s);
}
} // namespace

RecordedTraces::RecordedTraces(HistoryReader* reader, QObject* parent)
    : QObject(parent), owned_(reader ? nullptr : std::make_shared<HistoryReader>()),
      reader_(reader ? reader : owned_.get())
{
    setObjectName(QStringLiteral("recordedTraces"));
    saver_.setReader(reader_);
    saver_.setSource([this](qint64 fromNs, qint64 throughNs) { return tableOf(fromNs, throughNs); });
    traces_.setSaver(&saver_);
    // A device of these runs is called otherwise now.
    QObject::connect(&DeviceNames::instance(), &DeviceNames::changed, this, &RecordedTraces::refreshLists);
    followTimer_.setInterval(followMs);
    QObject::connect(&followTimer_, &QTimer::timeout, this, [this] { follow(); });
    // A view moved: what it needs read in full is asked for at most every
    // 150 ms, the newest view's; a read on a curve's lane replaces its older one.
    rangeTimer_.setInterval(150);
    rangeTimer_.setSingleShot(true);
    QObject::connect(&rangeTimer_, &QTimer::timeout, this, &RecordedTraces::requestRanges);
    // A run being written gains sessions and values: its catalogue is read again. Not while one is on its
    // way: only the newest asked for counts, and where each takes longer than this none would ever be taken.
    catalogTimer_.setInterval(3000);
    QObject::connect(&catalogTimer_, &QTimer::timeout, this, [this] {
        if (!catalogOut_ && (writing() || (allRuns() && !liveRun_.isEmpty())))
            readCatalog();
    });
    QObject::connect(&traces_, &WatchTraces::plottedChanged, this, [this] {
        if (!switching_)
            reconcile();
        notify();
    });
}

RecordedTraces::~RecordedTraces()
{
    saver_.setReader(nullptr);
    // Others may read through it too.
    if (reader_)
        reader_->cancel(this);
}

QString RecordedTraces::pathOf(const HistorySeries& series)
{
    // As the recording names it, which is how the Watchlist and the live
    // Plot name it: "device/Config.Gain".
    return series.path;
}

void RecordedTraces::share(std::shared_ptr<HistoryReader> reader)
{
    if (!reader || reader.get() == reader_)
        return;
    closeDatabase();
    saver_.setReader(reader.get());
    owned_ = std::move(reader);
    reader_ = owned_.get();
}

void RecordedTraces::tell(unsigned what)
{
    const bool queued = std::exchange(told_, told_ | what) != 0;
    if (queued)
        return;
    QMetaObject::invokeMethod(
        this,
        [this] {
            const auto now = std::exchange(told_, 0);
            const Telling tell(*this);
            tell(&RecordedTraces::viewChanged, now & View);
            tell(&RecordedTraces::runsChanged, now & Runs);
            tell(&RecordedTraces::runChanged, now & Run);
            tell(&RecordedTraces::refreshing, now & Refreshing);
            tell(&RecordedTraces::refreshed, now & Refreshed);
            tell(&RecordedTraces::changed, now & Changed);
        },
        Qt::QueuedConnection);
}

void RecordedTraces::setProblem(const QString& text)
{
    problem_ = text;
    failed_.clear();
    notify();
}

HistoryRequest RecordedTraces::base() const
{
    HistoryRequest request;
    request.folder = folder_;
    request.file = relative_;
    request.generation = generation_;
    return request;
}

void RecordedTraces::clear()
{
    followTimer_.stop();
    rangeTimer_.stop();
    catalogTimer_.stop();
    if (reader_)
        reader_->cancel(this);
    ++generation_;
    catalogOut_ = 0;
    switching_ = true;
    for (const auto paths = traces_.plotted(); const auto& path : paths)
        traces_.unplot(path);
    for (const auto& [key, overlay] : overlays_)
        traces_.setRecordedAnchor(key, {});
    overlays_.clear();
    traces_.clear();
    switching_ = false;
    curves_.clear();
    joins_.clear();
    byParts_ = false;
    catalog_.clear();
    ever_.clear();
    known_.clear();
    asked_.clear();
    parts_.clear();
    partsIn_.clear();
    through_.clear();
    recent_.clear();
    whole_ = true;
    cut_ = partsCut_ = settleWanted_ = keepWanted_ = false;
    ++partsTicket_;
    runs_.clear();
    rowOf_.clear();
    firstRows_.clear();
    only_.clear();
    elsewhere_.clear();
    runIndex_ = -1;
    relative_.clear();
    database_.clear();
    problem_.clear();
    preferredRun_.clear();
    preferredSession_ = 0;
    picked_ = false;
    restored_.reset();
    catalogLimited_ = emptyView_ = false;
    pending_.reset();
    tailsOut_ = 0;
    followAgain_ = false;
    ++followEpoch_;
    refreshLists();
    tell(Run);
    notify();
}

void RecordedTraces::closeDatabase()
{
    if (hasDatabase() || busy())
        clear();
}

void RecordedTraces::setFolder(const QString& folder)
{
    if (folder_ == folder)
        return;
    clear();
    folder_ = folder;
}

bool RecordedTraces::accepts(const QString& file) const
{
    return databaseName(file);
}

RecordedTraces::Words RecordedTraces::words() const
{
    return {tr("No folder of recordings is open."), tr("There is no such recording in this folder."),
            tr("The saved recording %1 is missing."), tr("The saved choice of a recording could not be read."),
            tr("The recording could not be read: %1.")};
}

QString RecordedTraces::unreadable(QString why) const
{
    // Its own full stop is the sentence's.
    while (why.endsWith(u'.') || why.endsWith(u' '))
        why.chop(1);
    // A program's own window: what it is and what to do, for the reasons that are known.
    if (programWords_) {
        if (why == QStringLiteral("this file is not a recording") || why == QStringLiteral("Unsupported history database application/version"))
            return tr("This file is not a recording.");
        if (recordingNewerWords().startsWith(why))
            return tr("A newer program recorded this file, and it cannot be read here. This program needs an update.");
        if (recordingOldPathsWords().startsWith(why))
            return tr("This file is of an older format and is not read any more.");
    }
    return words().unreadable.arg(why);
}

QString RecordedTraces::full(const QString& path) const
{
    return programWords_ ? tr("%1 values are drawn, the most there can be. Take one off to draw %2.").arg(limit).arg(path)
                         : tr("The Trend holds %1 curves. Remove one to add %2.").arg(limit).arg(path);
}

QString RecordedTraces::nameOf(const QString& database) const
{
    if (database.isEmpty() || folder_.isEmpty())
        return {};
    const QDir folder(folder_);
    const auto name = QDir::isAbsolutePath(database) ? folder.relativeFilePath(QDir::cleanPath(database)) : database;
    const auto path = folder.filePath(name);
    return accepts(name) && databaseName(name) && QFileInfo(path).isFile() && !linkedComponent(path) ? name : QString();
}

bool RecordedTraces::open(const QString& database, const QString& preferredRun)
{
    if (folder_.isEmpty()) {
        setProblem(words().noFolder);
        return false;
    }
    const auto name = nameOf(database);
    const auto uuid = QUuid::fromString(preferredRun);
    if (name.isEmpty() || (!preferredRun.isEmpty() && uuid.isNull())) {
        setProblem(words().notFound);
        return false;
    }
    const auto path = QDir(folder_).filePath(name);
    // Another file: everything of the old one goes, the looks too. The same
    // file again: its runs are read again and the preferred one chosen.
    const bool another = path != database_;
    if (another)
        clear();
    picked_ = picked_ || another || !preferredRun.isEmpty();
    relative_ = name;
    database_ = path;
    preferredRun_ = preferredRun.isEmpty() ? QString() : uuid.toString(QUuid::WithoutBraces);
    preferredSession_ = 0;
    problem_.clear();
    readCatalog();
    notify();
    return true;
}

void RecordedTraces::refresh()
{
    lookBeside();
    if (hasDatabase())
        readCatalog();
}

void RecordedTraces::readCatalog()
{
    if (!hasDatabase())
        return;
    auto request = base();
    request.mode = HistoryRequest::Mode::Catalog;
    request.maximumSeries = recording::recordingValues;
    const auto ticket = ++catalogTicket_;
    catalogOut_ = ticket;
    const auto generation = generation_;
    ++inFlight_;
    const auto token = reader_->submit(this, request, [this, ticket, generation](HistoryResult result) {
        --inFlight_;
        if (ticket == catalogOut_)
            catalogOut_ = 0;
        if (generation != generation_ || ticket != catalogTicket_ || result.cancelled) {
            notify();
            return;
        }
        catalogArrived(std::move(result));
    }, catalogLane);
    if (!token) {
        --inFlight_;
        catalogOut_ = 0;
        setProblem(unreadable(reader_->problem()));
    }
    notify();
}

void RecordedTraces::catalogArrived(HistoryResult result)
{
    // A recording of the older form is not read: its own words say why.
    if (result.oldPaths && !programWords_) {
        setProblem(result.error);
        return;
    }
    if (!result.error.isEmpty()) {
        setProblem(unreadable(result.error));
        return;
    }
    problem_.clear();
    std::erase_if(ever_, [](const Ever& ever) { return ever.failed; });
    // Of the newest run that is open: an older one was left so.
    const auto newestOpen = std::find_if(result.runs.cbegin(), result.runs.cend(), [](const HistoryRun& run) { return run.state == QStringLiteral("open"); });
    elsewhere_ = result.writer == HistoryWriter::Another && newestOpen != result.runs.cend() && newestOpen->runId != openRun_ ? newestOpen->runId : QString();
    const auto* before = chosen();
    const QString previousRun = before ? before->runId : QString();
    const qint64 previousSession = before ? before->session : 0;
    // The sessions listed whole. One whose values the answer cut short is read by itself when it
    // is wanted; that nothing fits is a file with more values in a session than one is given.
    const auto old = std::exchange(catalog_, std::move(result.seriesList));
    const auto knownBefore = std::exchange(known_, {});
    rebuildRuns(result.runs);
    through_.removeIf([&](const auto& session) { return !rowOf_.contains(session.key()); });
    const auto listed = [&](const RunRow& row) {
        known_.insert(row.key);
        through_.insert(row.key, row.sessionLastNs);
    };
    for (int i = 0; i < result.sessionsListed; ++i)
        listed(runs_[std::size_t(i)]);
    whole_ = result.sessionsListed == result.runs.size() && !result.sessionsTruncated;
    cut_ = result.sessionsTruncated || (result.sessionsListed == 0 && !catalog_.isEmpty());
    if (result.sessionsListed == 0 && !catalog_.isEmpty())
        listed(runs_.front());
    while (!catalog_.isEmpty() && !known_.contains(sessionKey(catalog_.back().runId, catalog_.back().session)))
        catalog_.removeLast();
    // What was read by itself, or was listed until now and is shown, stays: a few sessions. One
    // that gained readings since is read again: the one shown at once, another when it is wanted.
    const auto shown = before && !allRuns() ? sessionKey(previousRun, previousSession) : QString();
    if (!shown.isEmpty()) {
        recent_.removeAll(shown);
        recent_ << shown;
    }
    recent_.removeIf([&](const QString& key) {
        return !knownBefore.contains(key) || known_.contains(key) || !rowOf_.contains(key) || (key != shown && gained(key));
    });
    takeOldest(shown);
    const QSet<QString> kept(recent_.cbegin(), recent_.cend());
    QString key;
    const HistorySeries* last = nullptr;
    for (const auto& series : old) {
        if (!last || last->session != series.session || last->runId != series.runId)
            key = sessionKey(series.runId, series.session);
        last = &series;
        if (known_.contains(key))
            continue;
        // A session listed no more has no place on the axis of every run.
        if (kept.contains(key) || laid(series) || (byParts_ && rowOf_.contains(key) && parts_.contains(pathOf(series))))
            catalog_.push_back(series);
    }
    known_ += kept;
    // A session that began since the parts were looked up, or gained readings, and whose values the
    // file's newest no longer brought: they are looked up again.
    partsIn_.removeIf([&](const QString& key) { return gained(key); });
    if (byParts_ && std::any_of(runs_.begin(), runs_.end(), [&](const RunRow& row) {
            return among(row.runId) && !known(row) && !partsIn_.contains(row.key);
        }))
        parts_.clear();
    const auto find = [&](const QString& run, qint64 session) {
        for (int i = 0; i < int(runs_.size()); ++i)
            if (runs_[std::size_t(i)].runId == run && (session <= 0 || runs_[std::size_t(i)].session == session))
                return i;
        return -1;
    };
    // Every run shown: the runs and values new since join the axis.
    if (allRuns() && !pending_) {
        if (const auto* anchor = runOf(previousRun, previousSession)) {
            runIndex_ = int(anchor - runs_.data());
            lookAgain();
            setRunGaps();
            reconcile();
            refreshLists();
            updateFollowTimers();
            notify();
            return;
        }
        // The run whose clock is the axis's is listed no more: the oldest that is takes its place.
        if (!runs_.empty()) {
            enterParts({}, true);
            updateFollowTimers();
            notify();
            return;
        }
    }
    if (pending_ && pending_->allRuns && !runs_.empty()) {
        enterParts({}, false);
        applyPending();
        refreshLists();
        updateFollowTimers();
        notify();
        return;
    }
    if (wholeRuns_) {
        showWholeRun(previousRun);
        return;
    }
    int index = -1;
    bool keep = true;
    if (pending_) {
        index = find(pending_->runId, pending_->session);
        keep = false;
    } else if (!preferredRun_.isEmpty()) {
        index = find(preferredRun_, preferredSession_);
        preferredRun_.clear();
        preferredSession_ = 0;
    }
    if (index < 0 && !previousRun.isEmpty())
        index = find(previousRun, previousSession);
    if (index < 0 && !runs_.empty())
        index = 0;
    const bool same = index >= 0 && runs_[std::size_t(index)].runId == previousRun &&
                      runs_[std::size_t(index)].session == previousSession;
    if (same) {
        runIndex_ = index;
        const auto& row = runs_[std::size_t(index)];
        if (!known(row))
            readValues(row, true);
        else if (settleWanted_)
            settle(keepWanted_);
        if (known(row) && gained(row.key))
            readValues(row, true);
        // The same run read again: its values' extents may have grown.
        lookAgain();
    } else {
        runIndex_ = -1;
        if (index >= 0)
            choose(index, keep);
        else
            reconcile();
    }
    readLaid();
    applyPending();
    refreshLists();
    updateFollowTimers();
    notify();
}

void RecordedTraces::showWholeRun(const QString& previousRun)
{
    QString meant;
    const auto take = [&](const QString& run) {
        if (meant.isEmpty() && !run.isEmpty() && newestOf(run))
            meant = run;
    };
    if (pending_) {
        take(pending_->runId);
    } else {
        take(preferredRun_);
        preferredRun_.clear();
        preferredSession_ = 0;
    }
    take(previousRun);
    if (!runs_.empty())
        take(runs_.front().runId);
    if (meant.isEmpty()) {
        byParts_ = false;
        only_.clear();
        runIndex_ = -1;
        reconcile();
    } else if (!byParts_ || only_ != meant) {
        enterParts(meant, !pending_);
    } else {
        // The same run: a session that began since joins it, and the time without one is a pause.
        const auto* row = newestOf(meant);
        runIndex_ = int(row - runs_.data());
        if (!known(*row) || gained(row->key))
            readValues(*row, true);
        if (known(*row) && settleWanted_)
            settle(keepWanted_);
        lookAgain();
        setRunGaps();
        reconcile();
        readEver(meant);
    }
    readLaid();
    applyPending();
    refreshLists();
    updateFollowTimers();
    notify();
}

void RecordedTraces::rebuildRuns(const QVector<HistoryRun>& runs)
{
    QHash<QString, qint64> wentOn;
    for (const auto& row : runs_)
        wentOn.insert(row.key, row.goesOnFrom);
    runs_.clear();
    runs_.reserve(std::size_t(runs.size()));
    rowOf_.clear();
    firstRows_.clear();
    QHash<QString, int> sessions;
    QHash<QString, std::pair<qint64, qint64>> extents;
    for (const auto& run : runs) {
        if (run.hasSamples) {
            auto& extent = extents[run.runId];
            extent.first = extent.first ? std::min(extent.first, run.firstSampleNs) : run.firstSampleNs;
            extent.second = std::max(extent.second, run.lastSampleNs);
        }
        if (++sessions[run.runId] == 1 && wholeRuns_)
            firstRows_.push_back(int(runs_.size()));
        RunRow row;
        row.key = sessionKey(run.runId, run.session);
        row.runId = run.runId;
        row.device = run.sourceId;
        row.session = run.session;
        row.state = run.state;
        row.reason = run.reason;
        row.maybeAnother = run.maybeAnother;
        row.goesOnFrom = run.goesOnFrom;
        row.runUtcMs = run.utcMs;
        row.originNs = run.monotonicOriginNs;
        row.sessionUtcMs = run.sessionUtcMs;
        row.sessionFirstNs = run.hasSamples ? run.firstSampleNs : 0;
        row.sessionLastNs = run.hasSamples ? run.lastSampleNs : 0;
        row.valueFirstNs = run.firstValueNs;
        row.valueLastNs = run.lastValueNs;
        rowOf_.insert(row.key, int(runs_.size()));
        runs_.push_back(std::move(row));
    }
    for (auto& row : runs_) {
        row.sessions = sessions.value(row.runId, 1);
        const auto extent = extents.value(row.runId);
        row.any = extent.second > 0;
        row.firstNs = extent.first;
        row.lastNs = extent.second;
    }
    // A break is all the time between two values, whatever sessions without one lie in it: its reason is the first
    // stop among theirs, else that the connection was lost, and any of them may say that it is another device since.
    const auto rank = [](const QString& reason) { return reason.startsWith(QStringLiteral("stopped:")) ? 2 : reason == QStringLiteral("connection") ? 1 : 0; };
    for (std::size_t i = 0; i < runs_.size() && wholeRuns_; ++i) {
        auto& row = runs_[i];
        for (auto before = i + 1; row.valueLastNs > 0 && before < runs_.size() && runs_[before].runId == row.runId && runs_[before].valueLastNs <= 0; ++before) {
            if (rank(runs_[before].reason) > 0 && rank(runs_[before].reason) >= rank(row.reason))
                row.reason = runs_[before].reason;
            row.maybeAnother = row.maybeAnother || runs_[before].maybeAnother;
        }
    }
    // Whether a session is a break of its run shows with its next readings: the lines that are drawn go by what it is now.
    if (byParts_ && std::any_of(runs_.begin(), runs_.end(), [&](const RunRow& row) { return wentOn.value(row.key, row.goesOnFrom) != row.goesOnFrom; }))
        for (const auto plotted = traces_.plotted(); const auto& path : plotted)
            if (inParts(path))
                queueJoin(path);
}

bool RecordedTraces::laid(const HistorySeries& series) const
{
    return std::any_of(overlays_.begin(), overlays_.end(), [&](const auto& overlay) {
        return (!overlay.second.session || overlay.second.session == series.session) && overlay.second.path == pathOf(series) &&
               overlay.second.runId == series.runId;
    });
}

bool RecordedTraces::gained(const QString& key) const
{
    const auto at = rowOf_.constFind(key);
    return at != rowOf_.cend() && runs_[std::size_t(*at)].sessionLastNs > through_.value(key);
}

int RecordedTraces::rowAt(int index) const
{
    if (index < 0 || index >= int(wholeRuns_ ? firstRows_.size() : runs_.size()))
        return -1;
    return wholeRuns_ ? firstRows_[std::size_t(index)] : index;
}

const RecordedTraces::RunRow* RecordedTraces::newestOf(const QString& runId) const
{
    for (const int row : firstRows_)
        if (runs_[std::size_t(row)].runId == runId)
            return &runs_[std::size_t(row)];
    return nullptr;
}

int RecordedTraces::runIndex() const
{
    const auto* row = chosen();
    if (!wholeRuns_ || !row)
        return runIndex_;
    for (std::size_t i = 0; i < firstRows_.size(); ++i)
        if (runs_[std::size_t(firstRows_[i])].runId == row->runId)
            return int(i);
    return -1;
}

bool RecordedTraces::covered(const QString& run) const
{
    return whole_ || (!run.isEmpty() && std::all_of(runs_.begin(), runs_.end(), [&](const RunRow& row) { return row.runId != run || known(row); }));
}

bool RecordedTraces::inParts(const QString& path) const
{
    const auto laid = overlays_.find(path);
    return byParts_ && (laid == overlays_.end() || !laid->second.session);
}

QString RecordedTraces::recordedPath(const QString& path) const
{
    const auto laid = overlays_.find(path);
    return laid == overlays_.end() ? path : laid->second.path;
}

bool RecordedTraces::partsKnown(const QString& path) const
{
    const auto laid = overlays_.find(path);
    return parts_.contains(recordedPath(path)) || covered(laid == overlays_.end() ? only_ : laid->second.runId);
}

bool RecordedTraces::written(const HistorySeries& series) const
{
    if (liveRun_.isEmpty() || series.runId != liveRun_)
        return false;
    // Of a run shown whole the newest session: those before it have ended.
    const auto* newest = wholeRuns_ ? newestOf(liveRun_) : nullptr;
    return !newest || newest->session == series.session;
}

int RecordedTraces::shareOf(qint64 own, qint64 all, int parts)
{
    return own <= 0 ? std::max(1, parts) : int(std::clamp<qint64>((all + own / 2) / own, 1, std::max(1, parts)));
}

bool RecordedTraces::waiting() const
{
    const auto* row = allRuns() ? nullptr : chosen();
    return row && !known(*row);
}

void RecordedTraces::readValues(const RunRow& row, bool toShow)
{
    if (asked_.contains(row.key))
        return;
    auto request = base();
    request.mode = HistoryRequest::Mode::Values;
    request.runId = row.runId;
    request.session = row.session;
    request.maximumSeries = recording::recordingValues;
    asked_.insert(row.key);
    ++inFlight_;
    // The run chosen last is the one waited for: a newer one takes its place.
    const auto token = reader_->submit(this, request, [this, key = row.key, through = row.sessionLastNs, generation = generation_](HistoryResult result) {
        --inFlight_;
        if (generation != generation_) {
            notify();
            return;
        }
        asked_.remove(key);
        const bool good = !result.cancelled && result.error.isEmpty();
        if (!result.cancelled)
            valuesArrived(key, through, std::move(result));
        // Superseded by a choice since taken back: asked for again.
        else if (const auto* row = chosen(); row && row->key == key && waiting())
            readValues(*row, true);
        // Not after one that failed: that would be asked for again and again.
        if (good)
            readLaid();
        notify();
    }, toShow ? chosenLane : otherLane);
    if (!token) {
        --inFlight_;
        asked_.remove(row.key);
        setProblem(unreadable(reader_->problem()));
    }
    notify();
}

const QVector<HistorySeries>* RecordedTraces::everOf(const QString& run) const
{
    for (const auto& ever : ever_)
        if (!run.isEmpty() && ever.run == run && !ever.values.isEmpty())
            return &ever.values;
    return nullptr;
}

void RecordedTraces::readEver(const QString& run)
{
    const auto* newest = newestOf(run);
    if (!wholeRuns_ || !newest || covered(run))
        return;
    const auto at = std::find_if(ever_.begin(), ever_.end(), [&](const Ever& ever) { return ever.run == run; });
    // Read before, and of the sessions since every value is known: they are among the newest.
    if (at != ever_.end() && (at->out || at->failed || std::all_of(runs_.begin(), runs_.end(), [&](const RunRow& row) {
            return row.runId != run || row.session <= at->session || known(row);
        })))
        return;
    // Of one that is new, what is known of the others gives way first: `at` is no place in the list after that.
    const bool added = at == ever_.end();
    if (added)
        std::erase_if(ever_, [&](const Ever& ever) { return ever.run != only_; });
    auto& ever = added ? ever_.emplace_back(Ever{run, 0, false, false, {}}) : *at;
    ever.out = true;
    ever.session = newest->session;
    auto request = base();
    request.mode = HistoryRequest::Mode::Values;
    request.runId = run;
    request.maximumSeries = recording::recordingValues;
    ++inFlight_;
    const auto token = reader_->submit(this, request, [this, run, generation = generation_](HistoryResult result) {
        --inFlight_;
        const auto at = std::find_if(ever_.begin(), ever_.end(), [&](const Ever& ever) { return ever.run == run; });
        if (generation == generation_ && at != ever_.end()) {
            at->out = false;
            // That it failed is not said: the sessions' own reads say it.
            at->failed = !result.error.isEmpty();
            if (result.cancelled) {
                ever_.erase(at); // another run is asked for now
            } else if (!at->failed) {
                at->values = std::move(result.seriesList);
                refreshLists();
                tell(Runs); // valuesOf() has them now
            }
        }
        notify();
    }, everLane + (run == only_ ? 0U : 1U));
    if (!token) {
        --inFlight_;
        std::erase_if(ever_, [&](const Ever& each) { return each.run == run; });
    }
}

void RecordedTraces::readLaid()
{
    if (!asked_.isEmpty())
        return;
    for (const auto& [key, overlay] : overlays_)
        if (const auto* row = overlay.session ? runOf(overlay.runId, overlay.session) : newestOf(overlay.runId); row && gained(row->key)) {
            readValues(*row, false);
            return;
        }
}

QStringList RecordedTraces::takeOldest(const QString& shown)
{
    QStringList gone;
    for (qsizetype i = 0; recent_.size() > recentSessions && i < recent_.size();) {
        if (recent_[i] == shown)
            ++i;
        else
            gone << recent_.takeAt(i);
    }
    return gone;
}

void RecordedTraces::valuesArrived(const QString& key, qint64 through, HistoryResult result)
{
    if (!result.error.isEmpty()) {
        setProblem(result.oldPaths && !programWords_ ? result.error : unreadable(result.error));
        failed_ = key;
        return;
    }
    // Read after all: what was said of them holds no more.
    if (failed_ == key)
        setProblem({});
    if (!known_.contains(key) || gained(key)) {
        // Single values of it may be here: one laid over another run, a part of every run's.
        // Or all of them, as they were before its newest readings.
        const auto at = rowOf_.constFind(key);
        if (at == rowOf_.cend())
            return; // gone from the file meanwhile
        const auto& arrived = runs_[std::size_t(*at)];
        catalog_.removeIf([&](const HistorySeries& series) { return series.session == arrived.session && series.runId == arrived.runId; });
        catalog_ += result.seriesList;
        through_.insert(key, through);
    }
    if (!known_.contains(key)) {
        known_.insert(key);
        recent_ << key;
        // A few sessions are kept, the chosen one always.
        const auto* row = allRuns() ? nullptr : chosen();
        const auto oldest = takeOldest(row ? row->key : QString());
        for (const auto& gone : oldest) {
            known_.remove(gone);
            const auto of = rowOf_.constFind(gone);
            if (of == rowOf_.cend())
                continue;
            const auto& left = runs_[std::size_t(*of)];
            catalog_.removeIf([&](const HistorySeries& series) {
                return series.session == left.session && series.runId == left.runId && !laid(series) &&
                       !(byParts_ && parts_.contains(pathOf(series)));
            });
        }
    }
    if (settleWanted_ && !waiting()) {
        settle(keepWanted_);
        applyPending();
        updateFollowTimers();
    } else {
        lookAgain();
    }
    refreshLists();
    tell(Runs); // valuesOf() has them now
    // The list was read again meanwhile, and told of newer readings yet.
    if (gained(key))
        readValues(runs_[std::size_t(rowOf_.value(key))], !allRuns() && chosen() && chosen()->key == key);
}

void RecordedTraces::readParts(QStringList paths)
{
    paths.removeDuplicates();
    auto request = base();
    request.mode = HistoryRequest::Mode::Catalog;
    request.maximumSeries = recording::recordingValues;
    request.paths = paths;
    const auto ticket = ++partsTicket_;
    // What the answer covers for sure: later sessions may be in it, and are looked up again.
    QHash<QString, qint64> in;
    for (const auto& row : runs_)
        in.insert(row.key, row.sessionLastNs);
    ++inFlight_;
    const auto token = reader_->submit(this, request, [this, ticket, paths, in, generation = generation_](HistoryResult result) {
        --inFlight_;
        if (generation == generation_ && ticket == partsTicket_ && !result.cancelled && byParts_) {
            if (!result.error.isEmpty()) {
                setProblem(unreadable(result.error));
                return;
            }
            // Of a path asked for again, the parts it had give way.
            dropParts(paths);
            // The file may have more sessions than are listed: a run's clock and its time of day are
            // the list's, and without them its readings have no place on the axis (catalogLimited).
            for (const auto& series : std::as_const(result.seriesList))
                if (const auto key = sessionKey(series.runId, series.session); rowOf_.contains(key) && !known_.contains(key))
                    catalog_.push_back(series);
            for (const auto& [key, last] : in.asKeyValueRange())
                if (!known_.contains(key))
                    through_.insert(key, parts_.isEmpty() ? last : std::min(through_.value(key, last), last));
            const QSet<QString> sessions(in.keyBegin(), in.keyEnd());
            partsIn_ = parts_.isEmpty() ? sessions : partsIn_ & sessions;
            for (const auto& path : paths)
                parts_.insert(path);
            partsCut_ = partsCut_ || result.truncated;
            nameStates();
            applyPending();
            lookAgain();
            reconcile();
            refreshLists();
        }
        notify();
    }, partsLane);
    if (!token) {
        --inFlight_;
        setProblem(unreadable(reader_->problem()));
    }
    notify();
}

void RecordedTraces::dropParts(const QStringList& paths)
{
    // The catalogue's series stand session by session: each one's key is made once.
    QString key, run;
    qint64 session = 0;
    QVector<HistorySeries> kept;
    kept.reserve(catalog_.size());
    for (auto& series : catalog_) {
        if (key.isEmpty() || series.session != session || series.runId != run) {
            run = series.runId;
            session = series.session;
            key = sessionKey(run, session);
        }
        // A laid value's stay but where they are read anew.
        if (known_.contains(key) || (paths.isEmpty() ? laid(series) : !paths.contains(pathOf(series))))
            kept.push_back(std::move(series));
    }
    catalog_ = std::move(kept);
}

const RecordedTraces::RunRow* RecordedTraces::chosen() const
{
    return runIndex_ >= 0 && runIndex_ < int(runs_.size()) ? &runs_[std::size_t(runIndex_)] : nullptr;
}

const HistorySeries* RecordedTraces::seriesOf(const QString& path) const
{
    if (const auto found = overlays_.find(path); found != overlays_.end()) {
        if (!found->second.session) {
            const HistorySeries* newest = nullptr;
            for (const auto* series : partsOf(path))
                if (!newest || series->session > newest->session)
                    newest = series;
            return newest;
        }
        for (const auto& series : catalog_)
            if (series.runId == found->second.runId && series.session == found->second.session &&
                pathOf(series) == found->second.path)
                return &series;
        return nullptr;
    }
    if (byParts_) {
        // The newest run's, and its newest session's.
        const HistorySeries* newest = nullptr;
        for (const auto& series : catalog_)
            if (among(series.runId) && pathOf(series) == path &&
                (!newest || series.runUtcMs > newest->runUtcMs || (series.runUtcMs == newest->runUtcMs && series.session > newest->session)))
                newest = &series;
        if (const auto* ever = newest ? nullptr : everOf(only_))
            for (const auto& series : *ever)
                if (pathOf(series) == path)
                    return &series;
        return newest;
    }
    const auto* row = chosen();
    if (!row)
        return nullptr;
    for (const auto& series : catalog_)
        if (series.runId == row->runId && series.session == row->session && pathOf(series) == path)
            return &series;
    return nullptr;
}

std::vector<const HistorySeries*> RecordedTraces::partsOf(const QString& path) const
{
    std::vector<const HistorySeries*> parts;
    const auto laid = overlays_.find(path);
    const auto recorded = recordedPath(path);
    for (const auto& series : catalog_)
        if ((laid == overlays_.end() ? among(series.runId) : series.runId == laid->second.runId) && pathOf(series) == recorded)
            parts.push_back(&series);
    return parts;
}

QString RecordedTraces::partKey(const QString& path, const HistorySeries& series)
{
    return path + partMark + series.runId + u'/' + QString::number(series.session);
}

bool RecordedTraces::hasRun(const QString& runId) const
{
    for (const auto& row : runs_)
        if (row.runId == runId)
            return true;
    return false;
}

qint64 RecordedTraces::runShift(const RunRow& row) const
{
    const auto* anchor = chosen();
    return anchor ? anchor->originNs - row.originNs + (row.runUtcMs - anchor->runUtcMs) * 1'000'000 : 0;
}

QVariantMap RecordedTraces::listAllRuns() const
{
    if (runs_.empty())
        return {};
    QSet<QString> ids;
    qint64 first = 0, last = 0;
    bool recording = false;
    for (const auto& row : runs_) {
        ids.insert(row.runId);
        first = first ? std::min(first, row.runUtcMs) : row.runUtcMs;
        last = std::max(last, row.any ? row.runUtcMs + (row.lastNs - row.originNs) / 1'000'000 : row.runUtcMs);
        recording = recording || (!liveRun_.isEmpty() && row.runId == liveRun_);
    }
    const auto from = QDateTime::fromMSecsSinceEpoch(first), to = QDateTime::fromMSecsSinceEpoch(last);
    const auto start = tr("%1 %2").arg(dayWords(from.date(), false), from.toString(QStringLiteral("HH:mm")));
    const auto span = recording ? tr("%1 to now").arg(start)
                                : tr("%1 to %2 %3").arg(start, dayWords(to.date(), true), to.toString(QStringLiteral("HH:mm")));
    const int count = int(ids.size());
    const auto runsWords = count == 1 ? tr("1 run") : tr("%1 runs").arg(count);
    return {{QStringLiteral("key"), QStringLiteral("all")},
            {QStringLiteral("label"), tr("All runs")},
            {QStringLiteral("name"), span},
            {QStringLiteral("title"), tr("All runs")},
            {QStringLiteral("detail"), tr("%1 · %2").arg(runsWords, span)},
            {QStringLiteral("tooltip"), tr("Every run of this recording one after another on the time of day; between two runs "
                                           "a band shows the hours nothing was recorded.\nFile: %1")
                                            .arg(database_)},
            {QStringLiteral("runs"), count},
            {QStringLiteral("recording"), recording}};
}

QString RecordedTraces::whyOf(const QString& reason, bool* wrong)
{
    const bool stopped = reason.startsWith(QStringLiteral("stopped:"));
    if (wrong)
        *wrong = stopped;
    if (reason == QStringLiteral("connection"))
        return tr("no connection");
    if (reason == QStringLiteral("silence"))
        return tr("nothing came");
    if (otherValues(reason))
        return tr("other values were chosen");
    if (!stopped)
        return {};
    const auto what = QStringView(reason).mid(8);
    return what == u"full"       ? tr("the disk was full")
           : what == u"readonly" ? tr("the file could not be written, it was read-only")
           : what == u"locked"   ? tr("another program held the file")
           : what == u"slow"     ? tr("the disk did not keep up")
                                 : tr("the file could not be written");
}

QString RecordedTraces::doubted(const QString& why)
{
    const auto says = tr("the device says no ID, so it may be another one since");
    return why.isEmpty() ? says : tr("%1; %2").arg(why, says);
}

void RecordedTraces::setKnownDevices(const QVariantList& devices)
{
    if (met_ == devices)
        return;
    met_ = devices;
    refreshLists();
}

void RecordedTraces::meet(const DeviceSaid& device)
{
    if (device.id.isEmpty() || device.reading)
        return;
    auto devices = met_;
    devices.removeIf([&device](const QVariant& each) { return each.toMap().value(QStringLiteral("id")).toString() == device.id; });
    devices.prepend(QVariantMap{{QStringLiteral("id"), device.id}, {QStringLiteral("name"), device.name}, {QStringLiteral("keeps"), device.keeps}});
    setKnownDevices(devices);
}

void RecordedTraces::setBeside(const QVariantList& recordings, const QString& note)
{
    if (beside_ == recordings && besideNote_ == note)
        return;
    beside_ = recordings;
    besideNote_ = note;
    refreshLists();
}

QHash<QString, QString> RecordedTraces::whoseAll() const
{
    QVariantList devices;
    QSet<QString> seen;
    const auto add = [&](const QString& id) {
        if (id.isEmpty() || seen.contains(id))
            return;
        seen.insert(id);
        const auto known = std::find_if(met_.cbegin(), met_.cend(), [&id](const QVariant& each) { return each.toMap().value(QStringLiteral("id")).toString() == id; });
        devices.append(known == met_.cend() ? QVariant(QVariantMap{{QStringLiteral("id"), id}}) : *known);
    };
    for (const auto& row : runs_)
        add(row.device);
    for (const auto& each : beside_)
        add(each.toMap().value(QStringLiteral("device")).toString());
    const auto called = DeviceNames::instance().calledAll(devices);
    // Of several that say none nobody knows whether they are one.
    QHash<QString, QString> out{{QString(), tr("Without an ID")}};
    for (qsizetype at = 0; at < devices.size(); ++at)
        out.insert(devices[at].toMap().value(QStringLiteral("id")).toString(), called[at]);
    return out;
}

QVariantList RecordedTraces::listBeside(const QHash<QString, QString>& whose) const
{
    QVariantList out;
    for (const auto& each : beside_) {
        const auto it = each.toMap();
        const auto device = it.value(QStringLiteral("device")).toString();
        const auto from = it.value(QStringLiteral("startUtcMs")).toLongLong(), to = it.value(QStringLiteral("endUtcMs")).toLongLong();
        const int runs = it.value(QStringLiteral("runs")).toInt();
        const auto run = it.value(QStringLiteral("runId")).toString();
        // As listWhole() has them.
        const bool elsewhere = it.value(QStringLiteral("elsewhere")).toBool();
        const bool recording = !elsewhere && !run.isEmpty() && run == liveRun_;
        const bool waits = !recording && !elsewhere && !run.isEmpty() && run == openRun_;
        const bool cut = !recording && !elsewhere && !waits && it.value(QStringLiteral("open")).toBool();
        const auto start = QDateTime::fromMSecsSinceEpoch(from);
        auto detail = stateWords(recording, elsewhere, waits, cut, to);
        if (runs > 1)
            detail << tr("The newest of %L1 runs").arg(runs);
        out.append(QVariantMap{{QStringLiteral("key"), it.value(QStringLiteral("key"))},
                               {QStringLiteral("device"), device},
                               {QStringLiteral("whose"), whose.value(device)},
                               {QStringLiteral("title"), recording || elsewhere ? tr("%1 %2 to now").arg(dayWords(start.date(), false), start.toString(QStringLiteral("HH:mm")))
                                                                                : tr("%1, %2").arg(spanWords(from, to), longDurationWords(to - from))},
                               {QStringLiteral("detail"), detail.join(QStringLiteral(". "))},
                               {QStringLiteral("unclean"), cut},
                               {QStringLiteral("startUtcMs"), double(from)},
                               {QStringLiteral("endUtcMs"), double(to)}});
    }
    return out;
}

QStringList RecordedTraces::stateWords(bool recording, bool elsewhere, bool waits, bool cut, qint64 endUtcMs) const
{
    QStringList words;
    if (recording)
        words << tr("Recording");
    if (elsewhere)
        words << tr("Another program is recording it");
    if (waits)
        words << (!openStop_.isEmpty()    ? tr("Not recording: %1").arg(openStop_)
                  : !openWaits_.isEmpty() ? openWaits_
                                          : tr("Goes on when the device is connected again"));
    if (cut)
        words << tr("Cut short: nothing was written after %1").arg(QDateTime::fromMSecsSinceEpoch(endUtcMs).toString(QStringLiteral("HH:mm")));
    return words;
}

QVariantList RecordedTraces::listWhole(const QHash<QString, QString>& whose) const
{
    QVariantList out;
    for (int index = 0, at = rowAt(0); at >= 0; at = rowAt(++index)) {
        // The sessions of a run lie together, the newest first.
        const auto& row = runs_[std::size_t(at)];
        const auto utc = [&row](qint64 ns) { return row.runUtcMs + (ns - row.originNs) / 1'000'000; };
        QVariantList breaks;
        QStringList told, causes;
        qint64 between = 0;
        int wrongs = 0;
        bool doubts = false;
        const RunRow* later = nullptr;
        for (std::size_t i = std::size_t(at); i < runs_.size() && runs_[i].runId == row.runId; ++i) {
            const auto& session = runs_[i];
            if (session.valueLastNs <= 0)
                continue;
            const auto from = utc(session.valueLastNs), to = later ? utc(later->valueFirstNs) : 0;
            if (later && to > from && later->goesOnFrom != session.session) {
                bool wrong = false;
                const auto why = whyOf(later->reason, &wrong);
                wrongs += wrong;
                if (!why.isEmpty() && !causes.contains(why))
                    causes.prepend(why);
                between += to - from;
                doubts = doubts || later->maybeAnother;
                breaks.prepend(QVariantMap{{QStringLiteral("fromUtcMs"), double(from)}, {QStringLiteral("toUtcMs"), double(to)},
                                           {QStringLiteral("why"), later->maybeAnother ? doubted(why) : why}, {QStringLiteral("wrong"), wrong}});
            }
            later = &session;
        }
        // The oldest of them first, as they were.
        constexpr int most = 6;
        for (const auto& each : std::as_const(breaks)) {
            const auto one = each.toMap();
            const auto times = spanWords(one.value(QStringLiteral("fromUtcMs")).toLongLong(), one.value(QStringLiteral("toUtcMs")).toLongLong());
            const auto why = one.value(QStringLiteral("why")).toString();
            if (told.size() < most)
                told << (why.isEmpty() ? times : tr("%1: %2").arg(times, why));
        }
        const qint64 endUtc = row.any ? utc(row.lastNs) : row.runUtcMs;
        const bool elsewhere = !elsewhere_.isEmpty() && row.runId == elsewhere_;
        const bool recording = !elsewhere && !liveRun_.isEmpty() && row.runId == liveRun_;
        const bool ended = row.state == QStringLiteral("closed") || row.state == QStringLiteral("backpressure");
        // This program's own while it waits for the device or for the disk: nothing has ended.
        const bool waits = !recording && !elsewhere && !openRun_.isEmpty() && row.runId == openRun_;
        const bool cut = !recording && !elsewhere && !waits && !ended;
        const auto start = QDateTime::fromMSecsSinceEpoch(row.runUtcMs);
        const auto day = dayWords(start.date(), false), hm = start.toString(QStringLiteral("HH:mm"));
        const auto title = recording || elsewhere ? tr("%1 %2 to now").arg(day, hm)
                                                  : tr("%1, %2").arg(spanWords(row.runUtcMs, endUtc), longDurationWords(endUtc - row.runUtcMs));
        auto detail = stateWords(recording, elsewhere, waits, cut, endUtc);
        if (!breaks.isEmpty())
            detail << (breaks.size() == 1 ? tr("1 break of %1").arg(longDurationWords(between))
                                          : tr("%1 breaks, %2 in all").arg(breaks.size()).arg(longDurationWords(between))) +
                          (causes.isEmpty() && !doubts ? QString() : QStringLiteral(": ")) +
                          (doubts ? doubted(causes.join(QStringLiteral(", "))) : causes.join(QStringLiteral(", ")));
        auto tooltip = title;
        if (!told.isEmpty())
            tooltip += u'\n' + tr("Not recorded:") + u'\n' + told.join(u'\n');
        if (breaks.size() > told.size())
            tooltip += u'\n' + tr("and %1 more").arg(breaks.size() - told.size());
        out.push_back(QVariantMap{{QStringLiteral("key"), row.runId},
                                  {QStringLiteral("device"), row.device},
                                  {QStringLiteral("whose"), whose.value(row.device)},
                                  {QStringLiteral("runId"), row.runId},
                                  {QStringLiteral("session"), row.session},
                                  {QStringLiteral("sessions"), row.sessions},
                                  {QStringLiteral("label"), tr("%1 %2").arg(day, hm)},
                                  {QStringLiteral("name"), tr("%1 %2").arg(dayWords(start.date(), true), hm)},
                                  {QStringLiteral("title"), title},
                                  {QStringLiteral("detail"), detail.join(QStringLiteral(". "))},
                                  {QStringLiteral("tooltip"), tooltip},
                                  {QStringLiteral("recording"), recording},
                                  {QStringLiteral("elsewhere"), elsewhere},
                                  {QStringLiteral("waits"), waits},
                                  {QStringLiteral("breaks"), breaks},
                                  {QStringLiteral("wrongs"), wrongs},
                                  {QStringLiteral("any"), row.any},
                                  {QStringLiteral("unclean"), cut},
                                  {QStringLiteral("startUtcMs"), double(row.runUtcMs)},
                                  {QStringLiteral("endUtcMs"), double(endUtc)}});
    }
    return out;
}

QVariantList RecordedTraces::listRuns(const QHash<QString, QString>& whose) const
{
    if (wholeRuns_)
        return listWhole(whose);
    QVariantList out;
    for (const auto& row : runs_) {
        const auto start = QDateTime::fromMSecsSinceEpoch(row.runUtcMs);
        const qint64 endUtc = row.any ? row.runUtcMs + (row.lastNs - row.originNs) / 1'000'000 : row.runUtcMs;
        const auto end = QDateTime::fromMSecsSinceEpoch(endUtc);
        const bool recording = !liveRun_.isEmpty() && row.runId == liveRun_;
        // Open but not this program's run: its writer did not stop cleanly.
        const bool unclean = !recording && row.runId != openRun_ && row.state != QStringLiteral("closed");
        const auto day = dayWords(start.date(), false), hm = start.toString(QStringLiteral("HH:mm"));
        const auto shortRun = row.runId.left(8);
        const auto label = row.sessions > 1 ? tr("%1 %2 · session %3").arg(day, hm).arg(row.session) : tr("%1 %2").arg(day, hm);
        // The day it ended, where that is another.
        const auto ended = end.date() == start.date() ? QString() : dayWords(end.date(), true) + u' ';
        QString title = recording ? tr("%1 %2 – now · Recording").arg(day, hm)
                        : !ended.isEmpty() ? tr("%1 %2 to %3 · %4").arg(day, hm, ended + end.toString(QStringLiteral("HH:mm")),
                                                                             longDurationWords(endUtc - row.runUtcMs))
                                  : tr("%1 %2–%3 · %4").arg(day, hm, end.toString(QStringLiteral("HH:mm")),
                                                            durationWords(endUtc - row.runUtcMs));
        if (unclean)
            title += tr(" · ended unexpectedly");
        const auto from = tr("%1 %2").arg(dayWords(start.date(), true), start.toString(QStringLiteral("HH:mm:ss")));
        const auto of = tr("session %1 of %2").arg(row.session).arg(row.sessions);
        auto tooltip = recording ? tr("Run %1, %2, recording now, %3").arg(shortRun, from, of)
                                 : tr("Run %1, %2 to %3 (%4), %5")
                                       .arg(shortRun, from, ended + end.toString(QStringLiteral("HH:mm:ss")), exactDuration(endUtc - row.runUtcMs), of);
        if (unclean)
            tooltip += tr("; it ended unexpectedly");
        tooltip += tr("\nFile: %1").arg(database_);
        out.push_back(QVariantMap{{QStringLiteral("key"), row.key},
                                  {QStringLiteral("device"), row.device},
                                  {QStringLiteral("whose"), whose.value(row.device)},
                                  {QStringLiteral("runId"), row.runId},
                                  {QStringLiteral("session"), row.session},
                                  {QStringLiteral("sessions"), row.sessions},
                                  {QStringLiteral("label"), label},
                                  {QStringLiteral("name"), tr("%1 %2").arg(dayWords(start.date(), true), hm)},
                                  {QStringLiteral("title"), title},
                                  {QStringLiteral("detail"), tr("session %1 · %2").arg(row.session).arg(shortRun)},
                                  {QStringLiteral("tooltip"), tooltip},
                                  {QStringLiteral("recording"), recording},
                                  {QStringLiteral("any"), row.any},
                                  {QStringLiteral("unclean"), unclean},
                                  {QStringLiteral("startUtcMs"), double(row.runUtcMs)},
                                  {QStringLiteral("endUtcMs"), double(endUtc)}});
    }
    return out;
}

QVariantMap RecordedTraces::run() const
{
    return allRuns() ? allRunsCache_ : runsCache_.value(runIndex()).toMap();
}

void RecordedTraces::refreshLists()
{
    const auto whose = whoseAll();
    auto runs = listRuns(whose);
    // What lies beside is there for the sake of the others: of one device, or where none says who it is, the list is that of the file.
    QSet<QString> devices;
    for (const auto& row : runs_)
        devices.insert(row.device);
    for (const auto& each : std::as_const(beside_))
        devices.insert(each.toMap().value(QStringLiteral("device")).toString());
    const bool several = devices.size() > 1;
    auto beside = several ? listBeside(whose) : QVariantList{};
    const auto note = beside.isEmpty() ? QString{} : besideNote_;
    auto values = listValues();
    auto all = listAllRuns();
    const bool limited = cut_ || (allRuns() && !whole_) || (byParts_ && partsCut_);
    // run and runIndex hang on runsChanged too: the chosen index is part of what it says.
    if (runs == runsCache_ && beside == besideCache_ && note == besideNoteCache_ && several == ofSeveral_ && values == valuesCache_ && all == allRunsCache_ && runIndex_ == shownRunIndex_ &&
        allRuns() == shownAllRuns_ && limited == catalogLimited_)
        return;
    catalogLimited_ = limited;
    shownRunIndex_ = runIndex_;
    shownAllRuns_ = allRuns();
    allRunsCache_ = std::move(all);
    runsCache_ = std::move(runs);
    besideCache_ = std::move(beside);
    besideNoteCache_ = note;
    ofSeveral_ = several;
    valuesCache_ = std::move(values);
    tell(Runs);
}

QVariantList RecordedTraces::listValues() const
{
    QVariantList out;
    if (byParts_) {
        // By parts: each value once, with readings when any of its parts has them.
        QHash<QString, qsizetype> at;
        const auto* newest = only_.isEmpty() ? nullptr : chosen();
        const bool waits = newest && !known(*newest);
        const auto put = [&](const HistorySeries& series) {
            const auto path = pathOf(series);
            if (const auto found = at.constFind(path); found != at.cend()) {
                if (series.hasSamples && !out[*found].toMap().value(QStringLiteral("hasSamples")).toBool()) {
                    auto entry = out[*found].toMap();
                    entry.insert(QStringLiteral("hasSamples"), true);
                    out[*found] = entry;
                }
                return;
            }
            at.insert(path, out.size());
            out.push_back(QVariantMap{{QStringLiteral("path"), path},
                                      {QStringLiteral("states"), states(series)},
                                      {QStringLiteral("hasSamples"), series.hasSamples}});
        };
        // One run's: its newest session's first, and while those are read what is known of the
        // others, not the few of what is plotted.
        const auto of = [&](const HistorySeries& series) { return newest && series.session == newest->session; };
        for (const bool first : {true, false})
            for (const auto& series : catalog_)
                if (among(series.runId) && of(series) == first && (!waits || known_.contains(sessionKey(series.runId, series.session))))
                    put(series);
        if (const auto* ever = newest && !waits ? everOf(only_) : nullptr)
            for (const auto& series : *ever)
                put(series);
        return out;
    }
    const auto* row = chosen();
    if (!row || !known(*row))
        return out;
    for (const auto& series : catalog_)
        if (series.runId == row->runId && series.session == row->session) {
            const auto path = pathOf(series);
            out.push_back(QVariantMap{{QStringLiteral("path"), path},
                                      {QStringLiteral("states"), states(series)},
                                      {QStringLiteral("hasSamples"), series.hasSamples}});
        }
    return out;
}

bool RecordedTraces::loading() const
{
    // A read failed and nothing goes on: what is missing comes when it is asked for again.
    if (!problem_.isEmpty() && !busy())
        return false;
    if (waiting() || restoring())
        return true;
    if (byParts_ && !whole_)
        for (const auto paths = traces_.plotted(); const auto& path : paths)
            if (inParts(path) && !partsKnown(path))
                return true;
    for (const auto& [path, curve] : curves_)
        if (!curve.loaded)
            return true;
    // Read, and joined in the next turn.
    if (!joins_.isEmpty())
        return true;
    // None has a reading, but one may be in the file by now: the run is still written and follow()
    // looks for it, or something is being read this moment.
    const auto plotted = traces_.plotted();
    return (writing() || busy()) && !plotted.isEmpty() &&
           std::none_of(plotted.begin(), plotted.end(), [this](const QString& path) { return traces_.count(path) > 0; });
}

bool RecordedTraces::partial() const
{
    for (const auto& [path, curve] : curves_)
        if (curve.capped)
            return true;
    return false;
}

bool RecordedTraces::writing() const
{
    if (liveRun_.isEmpty())
        return false;
    // Every run shown: the run written is one of them.
    if (allRuns())
        return hasRun(liveRun_);
    const auto* row = chosen();
    return row && row->runId == liveRun_;
}

void RecordedTraces::setLiveRunId(const QString& runId)
{
    if (runId == liveRun_)
        return;
    const bool wasWriting = writing();
    liveRun_ = runId;
    if (!runId.isEmpty())
        lastLiveRun_ = runId;
    if (wasWriting && !writing()) {
        // The run has ended: its last readings and its end are read once more.
        follow(true);
        readCatalog();
    } else if (hasDatabase()) {
        // Begun; or ended before its runs were listed, perhaps from before its last readings.
        readCatalog();
    }
    refreshLists();
    updateFollowTimers();
    notify();
}

void RecordedTraces::setOpenRun(const QString& runId, const QString& stopped, const QString& goesOn)
{
    if (runId == openRun_ && stopped == openStop_ && goesOn == openWaits_)
        return;
    openRun_ = runId;
    openStop_ = stopped;
    openWaits_ = goesOn;
    // The file says nothing new of it, so nobody reads it again: what is said of the run is another thing now.
    refreshLists();
}

bool RecordedTraces::showsLiveRun() const
{
    // Every run shown: a new run joins them (its catalogue read again); it
    // does not take their place.
    if (allRuns())
        return false;
    const auto* row = chosen();
    return row && (row->runId == liveRun_ || row->runId == lastLiveRun_);
}

void RecordedTraces::updateFollowTimers()
{
    if (writing()) {
        if (!followTimer_.isActive())
            followTimer_.start();
        if (!catalogTimer_.isActive())
            catalogTimer_.start();
    } else {
        followTimer_.stop();
        // Every run shown and a run being written that is not among them
        // yet: the catalogue is read until it is.
        if (allRuns() && !liveRun_.isEmpty()) {
            if (!catalogTimer_.isActive())
                catalogTimer_.start();
        } else {
            catalogTimer_.stop();
        }
    }
}

void RecordedTraces::setFromStart(bool fromStart)
{
    if (fromStart == fromStart_)
        return;
    fromStart_ = fromStart;
    notify();
}

void RecordedTraces::setView(QObject* view)
{
    if (view == view_)
        return;
    if (view_)
        disconnect(view_, nullptr, this, nullptr);
    view_ = view;
    if (view_) {
        connect(view_, SIGNAL(drawn()), this, SLOT(viewMoved()));
        connect(view_, SIGNAL(viewChanged()), this, SLOT(viewMoved()));
    }
    tell(View);
    viewMoved();
}

void RecordedTraces::setPreferredPaths(const QStringList& paths)
{
    if (paths == preferred_)
        return;
    preferred_ = paths;
    notify();
}

bool RecordedTraces::selectRun(int index)
{
    index = rowAt(index);
    if (index < 0)
        return false;
    picked_ = true;
    if (index == runIndex_ && !allRuns()) {
        if (!problem_.isEmpty())
            refresh();
        return true;
    }
    redirectPending(&runs_[std::size_t(index)]);
    if (wholeRuns_)
        enterParts(QString(runs_[std::size_t(index)].runId), true);
    else
        choose(index, true);
    applyPending();
    updateFollowTimers();
    notify();
    return true;
}

bool RecordedTraces::choose(int index, bool keepPlotted)
{
    const auto& row = runs_[std::size_t(index)];
    for (const auto& [path, curve] : curves_)
        for (int kind = 0; kind < 3; ++kind)
            reader_->cancel(this, laneOf(curve.slot, kind));
    switching_ = true;
    curves_.clear();
    joins_.clear();
    // One run again: its own clock, no gaps between runs, and no fault of what was shown before.
    byParts_ = false;
    problem_.clear();
    traces_.clear();
    tailsOut_ = 0;
    followAgain_ = false;
    ++followEpoch_;
    runIndex_ = index;
    // Every time of day of the run: its UTC at its steady-clock origin.
    traces_.setAnchor({row.originNs, row.runUtcMs});
    switching_ = false;
    if (known(row)) {
        settle(keepPlotted);
    } else {
        // Its values first: what is plotted waits for them, and stays when they have it.
        settleWanted_ = true;
        keepWanted_ = keepPlotted;
        readValues(row, true);
        refreshLists();
    }
    tell(Run);
    return true;
}

void RecordedTraces::settle(bool keepPlotted)
{
    settleWanted_ = false;
    if (byParts_) {
        // What is plotted stays: whether the run has it is known when its parts are.
        switching_ = true;
        nameStates();
        plotPreferred();
        switching_ = false;
        reconcile();
        refreshLists();
        return;
    }
    const auto& row = runs_[std::size_t(runIndex_)];
    const auto plotted = traces_.plotted();
    switching_ = true;
    for (const auto& path : plotted)
        if (!keepPlotted || !seriesOf(path))
            traces_.unplot(path);
    // A bool's words for its lane and its chip; an enum's names come with
    // its first read (the catalogue does not carry them).
    for (const auto& series : std::as_const(catalog_))
        if (series.runId == row.runId && series.session == row.session && states(series))
            traces_.setStates(pathOf(series), namesOf(series));
    // Nothing kept: the values the live Plot shows, when this run has them.
    plotPreferred();
    switching_ = false;
    reconcile();
    refreshLists();
}

void RecordedTraces::plotPreferred()
{
    if (traces_.plotted().isEmpty() && !pending_)
        for (const auto& path : std::as_const(preferred_))
            if (seriesOf(path) && traces_.plotted().size() < limit)
                traces_.plot(path);
}

bool RecordedTraces::selectAllRuns()
{
    if (runs_.empty())
        return false;
    picked_ = true;
    if (allRuns()) {
        if (!problem_.isEmpty())
            refresh();
        return true;
    }
    redirectPending(nullptr);
    enterParts({}, true);
    applyPending();
    updateFollowTimers();
    notify();
    return true;
}

void RecordedTraces::redirectPending(const RunRow* row)
{
    if (!pending_)
        return;
    // The old Trend names its values by their Fields' ids in the run it was made in.
    if (!pending_->fields.empty()) {
        pending_.reset();
        return;
    }
    pending_->allRuns = !row;
    if (row) {
        pending_->runId = row->runId;
        pending_->session = row->session;
    }
}

void RecordedTraces::enterParts(const QString& only, bool keepPlotted)
{
    for (const auto& [key, curve] : curves_)
        for (int kind = 0; kind < 3; ++kind)
            reader_->cancel(this, laneOf(curve.slot, kind));
    switching_ = true;
    // Values of another run laid over this one: every run is on the axis now.
    if (only.isEmpty()) {
        for (const auto& [key, overlay] : overlays_) {
            traces_.unplot(key);
            traces_.setRecordedAnchor(key, {});
        }
        overlays_.clear();
    }
    const auto plotted = traces_.plotted();
    curves_.clear();
    joins_.clear();
    traces_.clear();
    tailsOut_ = 0;
    followAgain_ = false;
    ++followEpoch_;
    byParts_ = true;
    only_ = only;
    problem_.clear();
    settleWanted_ = partsCut_ = false;
    // The parts are read anew, and those an earlier time left behind are not counted beside them.
    parts_.clear();
    dropParts();
    // The oldest run's clock is the axis's: every other run is moved onto it
    // by its time of day, so no reading lands before the clock's origin.
    std::size_t axis = 0;
    for (std::size_t i = 1; i < runs_.size() && only.isEmpty(); ++i)
        if (runs_[i].runUtcMs < runs_[axis].runUtcMs)
            axis = i;
    // One run's is its own, the same in all its sessions.
    if (const auto* newest = only.isEmpty() ? nullptr : newestOf(only))
        axis = std::size_t(newest - runs_.data());
    runIndex_ = int(axis);
    traces_.setAnchor({runs_[axis].originNs, runs_[axis].runUtcMs});
    // Which runs have a value is known when its parts are (readParts).
    for (const auto& path : plotted)
        if (!keepPlotted || (partsKnown(path) && !seriesOf(path)))
            traces_.unplot(path);
    nameStates();
    plotPreferred();
    switching_ = false;
    // The values of the run's newest session first: with them an empty plot is filled.
    if (waiting()) {
        settleWanted_ = keepWanted_ = true;
        readValues(runs_[axis], true);
    }
    setRunGaps();
    reconcile();
    readEver(only_);
    refreshLists();
    tell(Run);
}

void RecordedTraces::nameStates()
{
    // A state's words, the newest run's.
    QHash<QString, const HistorySeries*> newest;
    for (const auto& series : std::as_const(catalog_)) {
        if (!among(series.runId) || !states(series))
            continue;
        auto& kept = newest[pathOf(series)];
        if (!kept || series.runUtcMs > kept->runUtcMs || (series.runUtcMs == kept->runUtcMs && series.session > kept->session))
            kept = &series;
    }
    for (auto it = newest.cbegin(); it != newest.cend(); ++it)
        traces_.setStates(it.key(), namesOf(*it.value()));
    // The catalogue does not carry an enum's names: those the parts have read stay.
    for (const auto paths = traces_.plotted(); const auto& path : paths)
        nameState(path);
}

void RecordedTraces::nameState(const QString& path)
{
    const HistorySeries* newest = nullptr;
    // The parts of a value stand together, by their keys.
    for (auto at = curves_.lower_bound(path + partMark); at != curves_.end() && at->second.owner == path; ++at) {
        const auto& series = at->second.series;
        if (!at->second.states || (series.enumeration && series.labels.isEmpty()))
            continue;
        if (!newest || series.runUtcMs > newest->runUtcMs || (series.runUtcMs == newest->runUtcMs && series.session > newest->session))
            newest = &series;
    }
    if (newest)
        traces_.setStates(path, namesOf(*newest));
}

void RecordedTraces::setRunGaps()
{
    if (!byParts_ || !chosen())
        return;
    // Each run's readings, all its sessions together, on the axis's clock; with whole runs
    // each session's. The catalogue's times are near enough for a list; a drawn value's own
    // are exact (loadWhole), and no band lies over a reading that is drawn.
    struct Span {
        qint64 first, second;
        const RunRow* row;
    };
    struct Drawn {
        qint64 first = 0, second = 0, step = 0;
    };
    std::vector<Span> spans;
    QHash<QString, Drawn> drawn;
    for (const auto& [key, curve] : curves_)
        if (curve.series.firstSampleNs > 0) {
            const auto& of = curve.series;
            auto& span = drawn[wholeRuns_ ? sessionKey(of.runId, of.session) : of.runId];
            span.first = span.first ? std::min(span.first, of.firstSampleNs) : of.firstSampleNs;
            span.second = std::max({span.second, of.lastSampleNs, curve.lastNs});
            if (curve.rows > 1)
                span.step = std::max(span.step, (curve.overviewThroughNs - of.firstSampleNs) / curve.rows);
        }
    QSet<QString> seen;
    for (const auto& row : runs_) {
        const auto& part = wholeRuns_ ? row.key : row.runId;
        const auto exact = drawn.find(part);
        bool begun = wholeRuns_ ? row.sessionLastNs > 0 || exact != drawn.end() : row.any;
        // What came back without a value at either end of a session lies in the break, also of a curve that is drawn. Of the
        // one that is being written the list may not have the newest yet.
        if (wholeRuns_ && row.sessionLastNs > 0 && (exact == drawn.end() || exact->second <= row.sessionLastNs)) {
            begun = row.valueLastNs > 0;
            if (exact != drawn.end()) {
                exact->first = std::max(exact->first, row.valueFirstNs);
                exact->second = std::min(exact->second, row.valueLastNs);
            }
        }
        if (!begun || !among(row.runId) || seen.contains(part))
            continue;
        seen.insert(part);
        qint64 first = wholeRuns_ ? row.valueFirstNs : row.firstNs, last = wholeRuns_ ? row.valueLastNs : row.lastNs;
        if (exact != drawn.end()) {
            // Another value that was read half a second later is not seen: the band begins where the
            // line ends, and ends where it goes on. Not when what is drawn had long gone before.
            const auto near = [&](qint64 ns) { return wholeRuns_ && std::abs(ns) <= std::max<qint64>(2'000'000'000, 2 * exact->step); };
            first = !first || near(exact->first - first) ? exact->first : std::min(first, exact->first);
            last = near(last - exact->second) ? exact->second : std::max(last, exact->second);
        }
        const qint64 shift = runShift(row);
        spans.push_back({first + shift, last + shift, &row});
    }
    std::sort(spans.begin(), spans.end(), [](const Span& a, const Span& b) { return std::pair(a.first, a.second) < std::pair(b.first, b.second); });
    std::deque<WatchTraces::Pause> gaps;
    for (std::size_t i = 0; i < spans.size(); ++i) {
        const bool goesOn = i > 0 && spans[i].row->runId == spans[i - 1].row->runId && spans[i].row->goesOnFrom == spans[i - 1].row->session;
        if (i > 0 && !(wholeRuns_ && goesOn) && spans[i].first > spans[i - 1].second) {
            WatchTraces::Pause gap{spans[i - 1].second, spans[i].first, WatchTraces::PauseReason::NotRecorded, {}, false};
            // Between two sessions of a run the file says why; between two runs nobody recorded.
            if (wholeRuns_ && spans[i].row->runId == spans[i - 1].row->runId) {
                gap.why = whyOf(spans[i].row->reason, &gap.wrong);
                if (spans[i].row->maybeAnother)
                    gap.why = doubted(gap.why);
            }
            gaps.push_back(std::move(gap));
        }
        // Runs that overlap are one stretch.
        if (i > 0)
            spans[i].second = std::max(spans[i].second, spans[i - 1].second);
    }
    traces_.setRecordedPauses(std::move(gaps));
}

void RecordedTraces::applyPending()
{
    if (!pending_ || !chosen() || waiting())
        return;
    if (byParts_ && !std::all_of(pending_->paths.begin(), pending_->paths.end(), [this](const QString& path) { return partsKnown(path); })) {
        readParts(pending_->paths);
        return;
    }
    const auto saved = std::move(*pending_);
    pending_.reset();
    switching_ = true;
    for (const auto paths = traces_.plotted(); const auto& path : paths)
        traces_.unplot(path);
    if (!saved.fields.empty()) {
        // The old Trend: series by Field id, visible ones plotted in order,
        // a palette colour kept as the palette's.
        const auto* row = chosen();
        const auto session = wholeRuns_ && saved.session > 0 ? saved.session : row->session;
        for (const auto& old : saved.fields) {
            for (const auto& series : std::as_const(catalog_)) {
                if (series.runId != row->runId || series.session != session || series.field != old.field)
                    continue;
                const auto path = pathOf(series);
                if (!traces_.plot(path).isEmpty())
                    break;
                const int place = traces_.colorIndex(path);
                const auto color = place >= 0 && place < int(palette.size()) && palette[place] == old.color ? QString() : old.color;
                traces_.setAppearance(path, color, old.multiplier, old.offset);
                break;
            }
        }
    } else {
        QStringList present;
        for (const auto& path : saved.paths)
            if (seriesOf(path))
                present << path;
        traces_.restore({{QStringLiteral("plotted"), present},
                         {QStringLiteral("curves"), saved.curves},
                         {QStringLiteral("showPoints"), saved.showPoints}});
    }
    restored_ = saved.fields.empty() ? saved.paths : traces_.plotted();
    switching_ = false;
    reconcile();
    notify();
}

void RecordedTraces::reconcile()
{
    const auto plotted = traces_.plotted();
    for (auto it = curves_.begin(); it != curves_.end();) {
        // A run's part of a value goes with the value.
        const QString owner = it->second.owner.isEmpty() ? it->first : it->second.owner;
        if (plotted.contains(owner)) {
            ++it;
            continue;
        }
        for (int kind = 0; kind < 3; ++kind)
            reader_->cancel(this, laneOf(it->second.slot, kind));
        // Off the Trend: its readings go; the recording is unchanged.
        traces_.setRecorded(owner, {}, it->second.states);
        it = curves_.erase(it);
    }
    // A value of another run taken off the Trend leaves no anchor behind.
    for (auto it = overlays_.begin(); it != overlays_.end();) {
        if (plotted.contains(it->first)) {
            ++it;
            continue;
        }
        const auto key = it->first;
        it = overlays_.erase(it);
        traces_.setRecordedAnchor(key, {});
    }
    QStringList missing, unread;
    for (const auto& path : plotted) {
        // Whether the run has it is not known yet.
        if (waiting() && !byParts_ && !overlays_.count(path))
            continue;
        const bool apart = inParts(path);
        if (apart && !partsKnown(path)) {
            unread << path;
            continue;
        }
        if (apart) {
            // A part for each run and session that recorded the value.
            const auto parts = partsOf(path);
            if (parts.empty())
                missing << path;
            bool first = std::none_of(curves_.begin(), curves_.end(), [&](const auto& curve) { return curve.second.owner == path; });
            // The runs share the budget alike, the sessions of one run by the time each takes of it.
            qint64 all = 0;
            for (const auto* series : parts)
                all += series->lastSampleNs - series->firstSampleNs;
            const int count = int(parts.size());
            const bool oneRun = !only_.isEmpty() || overlays_.count(path);
            for (const auto* series : parts)
                if (!curves_.count(partKey(path, *series)))
                    startPart(path, *series, !oneRun ? count : shareOf(series->lastSampleNs - series->firstSampleNs, all, count),
                              std::exchange(first, false));
            continue;
        }
        if (!curves_.count(path) && !seriesOf(path))
            missing << path;
        else if (!curves_.count(path))
            startCurve(path);
    }
    if (!unread.isEmpty()) {
        QStringList asked;
        for (const auto& path : std::as_const(unread))
            asked << recordedPath(path);
        readParts(asked);
    }
    for (const auto& path : plotted)
        if (!missing.contains(path) && !unread.contains(path))
            declare(path);
    if (!missing.isEmpty() && chosen()) {
        // Not recorded in this run: not on its Trend.
        switching_ = true;
        for (const auto& path : std::as_const(missing))
            traces_.unplot(path);
        switching_ = false;
    }
    updateEmptyView();
    notify();
}

void RecordedTraces::declare(const QString& path)
{
    // Only what the recording kept: the device connected now may have another
    // firmware, and its unit is not borrowed for an older run.
    std::vector<const HistorySeries*> series;
    if (inParts(path))
        series = partsOf(path);
    else if (const auto* one = seriesOf(path))
        series = {one};
    // Every run shown: what the runs that kept it agree on.
    const HistorySeries *unit = nullptr, *range = nullptr;
    bool units = true, ranges = true;
    for (const auto* part : series) {
        if (states(*part))
            return;
        if (!part->unit.isEmpty()) {
            units = units && (!unit || unit->unit == part->unit);
            unit = part;
        }
        if (!part->low.isEmpty()) {
            ranges = ranges && (!range || (range->scalar == part->scalar && range->low == part->low && range->high == part->high &&
                                           range->unit == part->unit));
            range = part;
        }
    }
    traces_.setUnit(path, unit && units ? unit->unit : QString());
    if (!range || !ranges || !units) {
        traces_.clearRange(path);
        return;
    }
    using value_limits::Beyond;
    const auto facts = factsOf(*range);
    traces_.setRange(path, value_limits::numberOf(facts.low, facts.number), value_limits::numberOf(facts.high, facts.number),
                     value_limits::beyondWords(facts, Beyond::Above), value_limits::beyondWords(facts, Beyond::Below),
                     value_limits::beyondWords(facts, Beyond::Outside), facts.lowText(), facts.highText());
}

void RecordedTraces::startCurve(const QString& path)
{
    const auto* series = seriesOf(path);
    if (!series)
        return;
    Curve curve;
    curve.series = *series;
    curve.states = states(*series);
    curve.generation = ++curveGeneration_;
    curve.slot = slots_++;
    curves_[path] = std::move(curve);
    // Another run's value: its own run's anchor, and its states' words.
    if (const auto found = overlays_.find(path); found != overlays_.end()) {
        if (const auto* row = runOf(found->second.runId, found->second.session))
            traces_.setRecordedAnchor(path, {row->originNs, row->runUtcMs});
        if (states(*series))
            traces_.setStates(path, namesOf(*series));
    }
    // Empty until read: a state is a lane from the start.
    traces_.setRecorded(path, {}, states(*series));
    loadWhole(path);
}

void RecordedTraces::startPart(const QString& path, const HistorySeries& series, int share, bool first)
{
    Curve curve;
    curve.series = series;
    curve.states = states(series);
    curve.generation = ++curveGeneration_;
    curve.owner = path;
    curve.share = std::max(1, share);
    curve.slot = slots_++;
    const auto* row = runOf(series.runId, series.session);
    const bool laid = overlays_.count(path) > 0;
    // A laid run's own anchor moves it, as the axis has it: the traces do that.
    curve.shift = row && !laid ? runShift(*row) : 0;
    curve.startUtcMs = row ? row->runUtcMs : series.runUtcMs;
    if (laid && first && row)
        traces_.setRecordedAnchor(path, {row->originNs, row->runUtcMs});
    if (laid && states(series) && !(series.enumeration && series.labels.isEmpty()))
        traces_.setStates(path, namesOf(series));
    const auto key = partKey(path, series);
    curves_[key] = std::move(curve);
    // Empty until read: a state is a lane from the start.
    if (first)
        traces_.setRecorded(path, {}, states(series));
    loadWhole(key);
}

void RecordedTraces::lookAgain(const QString& path, const HistorySeries& now)
{
    auto& curve = curves_.at(path);
    const bool begun = !curve.series.hasSamples && now.hasSamples;
    if (begun) {
        curve.series.hasSamples = true;
        curve.series.firstSampleNs = now.firstSampleNs;
        curve.series.lastSampleNs = now.lastSampleNs;
    }
    if (curve.unread || (begun && curve.loaded)) {
        if (begun)
            curve.loaded = curve.exact = false;
        curve.wholePending = false;
        loadWhole(path);
    }
    curve.listedNs = std::max(curve.listedNs, now.lastSampleNs);
}

bool RecordedTraces::behind(const Curve& curve) const
{
    return curve.loaded && curve.listedNs > curve.lastNs && (!written(curve.series) || !writing());
}

void RecordedTraces::lookAgain()
{
    if (byParts_) {
        QHash<QString, const HistorySeries*> byKey;
        for (const auto& series : std::as_const(catalog_))
            if (among(series.runId))
                byKey.insert(partKey(pathOf(series), series), &series);
        for (const auto& [key, overlay] : overlays_)
            if (!overlay.session)
                for (const auto* series : partsOf(key))
                    byKey.insert(partKey(key, *series), series);
        for (const auto& [key, curve] : curves_)
            if (const auto* series = curve.owner.isEmpty() ? seriesOf(key) : byKey.value(key))
                lookAgain(key, *series);
    } else {
        for (const auto& [path, curve] : curves_)
            if (const auto* series = seriesOf(path))
                lookAgain(path, *series);
    }
    if (std::any_of(curves_.begin(), curves_.end(), [this](const auto& curve) { return behind(curve.second); }))
        follow(true);
}

void RecordedTraces::loadWhole(const QString& path)
{
    auto& curve = curves_.at(path);
    if (!curve.series.hasSamples) {
        // Nothing recorded yet: Follow reads it from its first reading.
        curve.loaded = curve.exact = true;
        curve.overviewThroughNs = curve.lastNs = 0;
        publish(path);
        return;
    }
    // The whole is asked for, and clipped, from the value's first time to its last. The
    // catalogue takes those over a few readings at each end of its hundreds of values, and
    // a slow read may end after more pushes than that: a read of the one value knows them.
    auto bounds = base();
    bounds.runId = curve.series.runId;
    bounds.session = curve.series.session;
    bounds.field = curve.series.field;
    bounds.mode = HistoryRequest::Mode::Nearest;
    bounds.cursorNs = curve.series.lastSampleNs;
    read(path, Overview, bounds, 1, [this, path](Curve* curve, Read& got) {
        if (!curve)
            return;
        if (got.lastNs > 0) {
            const bool wider = got.firstNs < curve->series.firstSampleNs || got.lastNs > curve->series.lastSampleNs;
            curve->series.firstSampleNs = got.firstNs;
            curve->series.lastSampleNs = got.lastNs;
            if (wider)
                setRunGaps();
        }
        readWhole(path);
    });
}

void RecordedTraces::readWhole(const QString& path)
{
    auto& curve = curves_.at(path);
    // A run's part of a value across every run reads its share: the page,
    // the buckets and what is read whole, divided among the runs.
    const int share = std::max(1, curve.share);
    const qint64 first = curve.series.firstSampleNs, last = curve.series.lastSampleNs;
    auto request = base();
    request.runId = curve.series.runId;
    request.session = curve.series.session;
    request.field = curve.series.field;
    request.mode = HistoryRequest::Mode::PlotRange;
    request.shape = HistoryRequest::Shape::Columns;
    request.fromNs = first;
    request.throughNs = last;
    request.maximumPoints = pagePoints;
    // Every reading, read again in place of the buckets or the changes when
    // there are few enough of them.
    const auto readEvery = [this, path, request, first, last, share] {
        auto every = request;
        every.detail = HistoryRequest::Detail::Every;
        curves_.at(path).wholePending = true;
        read(path, Overview, every, int(wholeReadings / share / pagePoints) + 1, [this, path, first, last](Curve* curve, Read& got) {
            if (!curve)
                return;
            curve->wholePending = false;
            if (got.capped) {
                planRanges();
                return;
            }
            curve->overview = clipped(std::move(got.rows), first, last);
            curve->exact = true;
            curve->detail.reset();
            // Every reading is here: a read of a view of them is not needed.
            reader_->cancel(this, laneOf(curve->slot, Range));
            publish(path);
        });
    };
    if (curve.states) {
        request.detail = HistoryRequest::Detail::Changes;
        read(path, Overview, request, std::max(1, int(changesKept / share / pagePoints)),
             [this, path, first, last, share, readEvery](Curve* curve, Read& got) {
            if (!curve)
                return;
            // The reading after the range comes with a state's changes, and is not counted.
            const auto given = got.rows.size();
            curve->overview = clipped(std::move(got.rows), first, last);
            curve->capped = got.capped;
            curve->rows = got.scanned - qint64(given - curve->overview.size());
            curve->overviewThroughNs = last;
            curve->lastNs = std::max(curve->lastNs, last);
            curve->tail.erase(std::remove_if(curve->tail.begin(), curve->tail.end(), [last](const TraceReading& r) { return r.ns <= last; }),
                              curve->tail.end());
            curve->loaded = true;
            curve->exact = false;
            publish(path);
            if (!got.capped && got.scanned <= wholeReadings / share)
                readEvery();
        });
        return;
    }
    // The probe: one page of every reading. All of them in it: done.
    auto probe = request;
    probe.detail = HistoryRequest::Detail::Every;
    probe.maximumPoints = std::max(256, pagePoints / share);
    read(path, Overview, probe, 1, [this, path, request, first, last, share, readEvery](Curve* curve, Read& got) {
        if (!curve)
            return;
        if (!got.capped) {
            curve->overview = clipped(std::move(got.rows), first, last);
            curve->rows = qint64(curve->overview.size());
            curve->tail.erase(std::remove_if(curve->tail.begin(), curve->tail.end(), [last](const TraceReading& r) { return r.ns <= last; }),
                              curve->tail.end());
            curve->overviewThroughNs = last;
            curve->lastNs = std::max(curve->lastNs, last);
            curve->loaded = curve->exact = true;
            publish(path);
            return;
        }
        // More: the buckets over the run, two reads of the reader's 1,024.
        const qint64 middle = first + (last - first) / 2;
        auto left = request, right = request;
        left.detail = right.detail = HistoryRequest::Detail::Envelope;
        left.buckets = right.buckets = std::max(16, overviewBuckets / 2 / share);
        left.throughNs = middle;
        right.fromNs = std::min(last, middle + 1);
        curve->pieceNs = (last - first) / 2 / left.buckets + 1;
        const int pages = 64;
        read(path, Overview, left, pages, [this, path, right, first, last, middle, share, readEvery](Curve* curve, Read& got) {
            if (!curve)
                return;
            auto rows = std::make_shared<std::vector<TraceReading>>(clipped(std::move(got.rows), first, middle));
            const qint64 scanned = got.scanned;
            const auto finish = [this, path, rows, scanned, first, last, share, readEvery](Curve* curve, Read& more) {
                if (!curve)
                    return;
                auto whole = std::move(*rows);
                if (last > first + (last - first) / 2) {
                    auto tail = clipped(std::move(more.rows), first + (last - first) / 2 + 1, last);
                    whole.insert(whole.end(), tail.begin(), tail.end());
                }
                curve->overview = std::move(whole);
                curve->rows = scanned + more.scanned;
                curve->overviewThroughNs = last;
                curve->lastNs = std::max(curve->lastNs, last);
                curve->tail.erase(std::remove_if(curve->tail.begin(), curve->tail.end(),
                                                 [last](const TraceReading& r) { return r.ns <= last; }),
                                  curve->tail.end());
                curve->loaded = true;
                curve->exact = false;
                publish(path);
                planRanges();
                if (curve->rows <= wholeReadings / share)
                    readEvery();
            };
            if (last <= middle) {
                Read none;
                finish(curve, none);
                return;
            }
            read(path, Overview, right, pages, finish);
        });
    });
}

void RecordedTraces::read(const QString& path, Kind kind, HistoryRequest request, int maximumPages, Finish finish)
{
    auto& curve = curves_.at(path);
    auto state = std::make_shared<Read>();
    state->request = std::move(request);
    state->generation = curve.generation;
    state->ticket = ++curve.tickets[kind];
    if (kind == Overview)
        curve.unread = false;
    state->maximumPages = std::max(1, maximumPages);
    // The lane's older read, queued or running, gives way.
    reader_->cancel(this, laneOf(curve.slot, kind));
    submitPage(path, kind, std::move(state), std::move(finish));
}

void RecordedTraces::submitPage(const QString& path, Kind kind, std::shared_ptr<Read> state, Finish finish)
{
    const auto it = curves_.find(path);
    if (it == curves_.end())
        return;
    ++inFlight_;
    if (kind == Overview)
        it->second.wholeOut = true;
    const auto token = reader_->submit(
        this, state->request,
        [this, path, kind, state, finish](HistoryResult result) {
            --inFlight_;
            const auto found = curves_.find(path);
            Curve* curve = found != curves_.end() && found->second.generation == state->generation &&
                                   found->second.tickets[kind] == state->ticket
                               ? &found->second
                               : nullptr;
            // What it brings may ask for the next part, and sets it again.
            if (curve && kind == Overview)
                curve->wholeOut = false;
            if (curve && kind == Overview && (result.cancelled || !result.error.isEmpty()))
                curve->unread = true;
            if (!curve || result.cancelled) {
                finish(nullptr, *state);
                notify();
                return;
            }
            if (!result.error.isEmpty()) {
                setProblem(unreadable(result.error));
                finish(nullptr, *state);
                return;
            }
            // An enum's names arrive with its reads.
            if (curve->states && curve->series.labels.isEmpty() && !result.series.labels.isEmpty()) {
                curve->series.labels = result.series.labels;
                curve->series.labelsComplete = result.series.labelsComplete;
                if (curve->owner.isEmpty())
                    traces_.setStates(path, namesOf(curve->series));
                else
                    nameState(curve->owner);
            }
            if (result.series.hasSamples) {
                state->firstNs = result.series.firstSampleNs;
                state->lastNs = result.series.lastSampleNs;
            }
            const auto& columns = result.columns;
            state->rows.reserve(state->rows.size() + std::size_t(columns.size()));
            for (qsizetype i = 0; i < columns.size(); ++i)
                state->rows.push_back({columns.monotonicNs[i], columns.values[i]});
            state->scanned += result.scannedRows;
            if (result.truncated && result.next.valid && ++state->pages < state->maximumPages) {
                state->request.after = result.next;
                submitPage(path, kind, state, finish);
                return;
            }
            state->capped = result.truncated;
            finish(curve, *state);
            notify();
        },
        laneOf(it->second.slot, kind));
    if (!token) {
        --inFlight_;
        setProblem(unreadable(reader_->problem()));
        it->second.unread = it->second.unread || kind == Overview;
        it->second.wholeOut = it->second.wholeOut && kind != Overview;
        finish(nullptr, *state);
    }
}

void RecordedTraces::publish(const QString& path)
{
    const auto found = curves_.find(path);
    if (found == curves_.end())
        return;
    // The file's runs were read again while the whole was on its way.
    if (behind(found->second))
        follow(true);
    if (!found->second.owner.isEmpty()) {
        queueJoin(found->second.owner);
        return;
    }
    traces_.setRecorded(path, mergedOf(found->second), found->second.states, thinnedOf(found->second));
    updateEmptyView();
    notify();
}

void RecordedTraces::queueJoin(const QString& path)
{
    joins_.insert(path);
    if (joinQueued_)
        return;
    joinQueued_ = true;
    QMetaObject::invokeMethod(
        this,
        [this] {
            joinQueued_ = false;
            const auto paths = std::exchange(joins_, {});
            for (const auto& path : paths)
                publishJoined(path);
            notify(); // loading() is over with the last of them
        },
        Qt::QueuedConnection);
}

void RecordedTraces::publishJoined(const QString& path)
{
    if (!byParts_ || !traces_.isPlotted(path))
        return;
    std::vector<const Curve*> parts;
    for (const auto& [key, curve] : curves_)
        if (curve.owner == path)
            parts.push_back(&curve);
    if (parts.empty())
        return;
    std::sort(parts.begin(), parts.end(), [](const Curve* a, const Curve* b) {
        return a->startUtcMs != b->startUtcMs ? a->startUtcMs < b->startUtcMs : a->series.session < b->series.session;
    });
    std::vector<TraceReading> joined;
    std::vector<WatchTraces::Thinned> thinned;
    bool ordered = true;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        const auto* part = parts[i];
        auto rows = mergedOf(*part);
        if (rows.empty())
            continue;
        for (auto& reading : rows)
            reading.ns += part->shift;
        for (const auto& time : thinnedOf(*part))
            thinned.push_back({time.fromNs + part->shift, time.throughNs + part->shift, time.readings, time.about, time.pieceNs});
        ordered = ordered && (joined.empty() || rows.front().ns > joined.back().ns);
        joined.insert(joined.end(), rows.begin(), rows.end());
        // The line ends with its run, a whole run's with each session but its last; the one
        // still written goes on, and one that only other values were chosen after.
        const auto* next = wholeRuns_ && i + 1 < parts.size() ? runOf(parts[i + 1]->series.runId, parts[i + 1]->series.session) : nullptr;
        const bool goesOn = next && next->runId == part->series.runId && next->goesOnFrom == part->series.session;
        if (!goesOn && (only_.isEmpty() ? !written(part->series) : part != parts.back()))
            joined.push_back({joined.back().ns + 1, std::numeric_limits<double>::quiet_NaN()});
    }
    if (!ordered)
        std::stable_sort(joined.begin(), joined.end(), [](const TraceReading& a, const TraceReading& b) { return a.ns < b.ns; });
    traces_.setRecorded(path, std::move(joined), parts.back()->states, std::move(thinned));
    updateEmptyView();
    notify();
}

std::vector<TraceReading> RecordedTraces::mergedOf(const Curve& curve) const
{
    std::vector<TraceReading> merged;
    merged.reserve(curve.overview.size() + curve.tail.size() + (curve.detail ? curve.detail->rows.size() : 0));
    if (curve.detail) {
        // The buckets, with every reading in place of them over the span read.
        const auto& detail = *curve.detail;
        for (const auto& reading : curve.overview)
            if (reading.ns < detail.fromNs)
                merged.push_back(reading);
        merged.insert(merged.end(), detail.rows.begin(), detail.rows.end());
        for (const auto& reading : curve.overview)
            if (reading.ns > detail.throughNs)
                merged.push_back(reading);
    } else {
        merged = curve.overview;
    }
    merged.insert(merged.end(), curve.tail.begin(), curve.tail.end());
    return merged;
}

std::vector<WatchTraces::Thinned> RecordedTraces::thinnedOf(const Curve& curve)
{
    // The readings after overviewThroughNs are Follow's, every one of them.
    const qint64 first = curve.series.firstSampleNs, last = curve.overviewThroughNs;
    if (!curve.loaded || curve.exact || last <= first)
        return {};
    // More changes than are kept: how many readings there are nobody has counted.
    if (curve.capped && !curve.detail)
        return {{first, last, curve.rows, true, 0}};
    if (curve.rows <= qint64(curve.overview.size()))
        return {};
    if (!curve.detail)
        return {{first, last, curve.rows, false, curve.pieceNs}};
    // Before and after the part read whole the rest of them, by the time each has.
    const auto& detail = *curve.detail;
    const qint64 before = std::max<qint64>(0, detail.fromNs - first), after = std::max<qint64>(0, last - detail.throughNs);
    const qint64 rest = curve.rows - qint64(detail.rows.size());
    if (rest <= 0 || before + after <= 0)
        return {};
    const auto share = [&](qint64 time) { return qint64(double(rest) * double(time) / double(before + after)); };
    std::vector<WatchTraces::Thinned> out;
    if (before > 0)
        out.push_back({first, detail.fromNs - 1, share(before), true, curve.pieceNs});
    if (after > 0)
        out.push_back({detail.throughNs + 1, last, share(after), true, curve.pieceNs});
    return out;
}

void RecordedTraces::follow(bool force)
{
    if (tailsOut_ > 0) {
        followAgain_ = followAgain_ || force;
        return;
    }
    if (!force && !writing())
        return;
    std::vector<QString> paths;
    const auto* newest = wholeRuns_ ? newestOf(lastLiveRun_) : nullptr;
    for (const auto& [path, curve] : curves_) {
        // A value of another run, or a run's part of a value across every
        // run, follows only when that run is being written; a part once more
        // when it has just stopped (force), for its last readings.
        const bool own = curve.owner.isEmpty() && !overlays_.count(path);
        const bool live = written(curve.series) || (force && !curve.owner.isEmpty() && curve.series.runId == lastLiveRun_ &&
                                                    (!newest || newest->session == curve.series.session));
        if (curve.loaded && (own || live || behind(curve)))
            paths.push_back(path);
    }
    if (paths.empty()) {
        tell(Refreshed);
        return;
    }
    tailsOut_ = int(paths.size());
    // A read of an earlier follow that finishes late is not counted in this one's.
    const auto epoch = followEpoch_;
    tell(Refreshing);
    for (const auto& path : paths) {
        auto& curve = curves_.at(path);
        auto request = base();
        request.runId = curve.series.runId;
        request.session = curve.series.session;
        request.field = curve.series.field;
        request.mode = HistoryRequest::Mode::PlotRange;
        request.shape = HistoryRequest::Shape::Columns;
        // A state's too, and not its changes alone: what is after the overview is taken for every reading.
        request.detail = HistoryRequest::Detail::Every;
        request.fromNs = curve.lastNs;
        request.throughNs = farFuture;
        request.maximumPoints = pagePoints;
        // After the newest reading read: every row at a later time.
        if (curve.lastNs > 0)
            request.after = {curve.lastNs, std::numeric_limits<qint64>::max(), 31, true};
        read(path, Tail, request, 8, [this, path, epoch](Curve* curve, Read& got) {
            if (curve) {
                const auto after = curve->lastNs;
                std::vector<TraceReading> rows;
                rows.reserve(got.rows.size());
                for (const auto& reading : got.rows)
                    if (reading.ns > after)
                        rows.push_back(reading);
                if (!rows.empty()) {
                    curve->lastNs = rows.back().ns;
                    curve->series.hasSamples = true;
                    const bool begins = !curve->series.firstSampleNs;
                    if (begins)
                        curve->series.firstSampleNs = rows.front().ns;
                    curve->series.lastSampleNs = curve->lastNs;
                    // The time without a session ends with its first reading.
                    if (begins && wholeRuns_)
                        setRunGaps();
                    curve->tail.insert(curve->tail.end(), rows.begin(), rows.end());
                    // Only the new readings are added to what is drawn: to
                    // the value's one curve for a part of it, moved onto its
                    // clock; a run no longer written is joined again, its
                    // line ended.
                    if (curve->owner.isEmpty()) {
                        traces_.appendRecorded(path, rows);
                    } else if (written(curve->series)) {
                        auto moved = rows;
                        for (auto& reading : moved)
                            reading.ns += curve->shift;
                        traces_.appendRecorded(curve->owner, moved);
                    } else {
                        queueJoin(curve->owner);
                    }
                    // Grown past what is kept whole: read as buckets again. A long run is read again
                    // for more than a short one, for it takes longer; and not while it is being
                    // read, for a new read would take that one's place and none would end.
                    const auto kept = curve->exact ? 2 * wholeReadings - qint64(curve->overview.size())
                                                   : std::clamp(curve->rows / 8, wholeReadings, changesKept);
                    if (!curve->wholeOut && qint64(curve->tail.size()) > kept) {
                        if (!only_.isEmpty() && !curve->owner.isEmpty()) {
                            // The session takes more of the run's time than when it began.
                            qint64 all = 0;
                            int count = 0;
                            for (const auto& [key, part] : curves_)
                                if (part.owner == curve->owner) {
                                    all += part.series.lastSampleNs - part.series.firstSampleNs;
                                    ++count;
                                }
                            curve->share = shareOf(curve->series.lastSampleNs - curve->series.firstSampleNs, all, count);
                        }
                        loadWhole(path);
                    }
                }
            }
            if (epoch == followEpoch_ && tailsOut_ > 0 && --tailsOut_ == 0) {
                updateEmptyView();
                tell(Refreshed);
                if (std::exchange(followAgain_, false))
                    follow(true);
            }
        });
    }
}

std::pair<qint64, qint64> RecordedTraces::viewNs() const
{
    const auto* row = chosen();
    if (!view_ || !row)
        return {0, 0};
    const double rightUtc = view_->property("rightUtcMs").toDouble();
    if (!(rightUtc > 0))
        return {0, 0};
    const qint64 right = row->originNs + qint64((rightUtc - double(row->runUtcMs)) * 1e6);
    if (view_->property("showAll").toBool()) {
        qint64 oldest = 0;
        for (const auto paths = traces_.plotted(); const auto& path : paths) {
            const auto* readings = traces_.readings(path);
            if (readings && !readings->empty())
                oldest = oldest ? std::min(oldest, readings->front().ns) : readings->front().ns;
        }
        return {oldest ? oldest : right, right};
    }
    return {right - qint64(view_->property("spanSeconds").toDouble() * 1e9), right};
}

void RecordedTraces::viewMoved()
{
    planRanges();
    updateEmptyView();
}

void RecordedTraces::planRanges()
{
    const auto [left, right] = viewNs();
    if (right <= left)
        return;
    bool need = false;
    // Every run shown: the parts of a value in view share what is read in
    // full, as one run's value has it alone.
    std::map<QString, int> inView;
    for (const auto& [path, curve] : curves_)
        if (!curve.owner.isEmpty() && curve.loaded &&
            std::min(right - curve.shift, curve.overviewThroughNs) > std::max(left - curve.shift, curve.series.firstSampleNs))
            ++inView[curve.owner];
    // The view is in the shared time; the curve's readings in its run's. Past the buckets the
    // readings are Follow's, every one of them.
    const auto viewed = [&](const QString& path, const Curve& curve) {
        const qint64 shift = shiftOf(path, curve);
        return std::pair(std::max(left - shift, curve.series.firstSampleNs), std::min(right - shift, curve.overviewThroughNs));
    };
    const auto readingsOf = [](const Curve& curve, qint64 from, qint64 through) {
        const double span = double(std::max<qint64>(1, curve.overviewThroughNs - curve.series.firstSampleNs));
        return through > from ? double(curve.rows) * double(through - from) / span : 0;
    };
    // One run's sessions are its readings one after another: how many of them all are in view counts,
    // however often the connection went.
    std::map<QString, double> ofRun;
    if (!only_.isEmpty())
        for (const auto& [path, curve] : curves_)
            if (!curve.owner.isEmpty() && curve.loaded) {
                const auto [from, through] = viewed(path, curve);
                ofRun[curve.owner] += readingsOf(curve, from, through);
            }
    for (auto& [path, curve] : curves_) {
        curve.detailWanted = false;
        if (!curve.loaded || curve.exact || curve.wholePending)
            continue;
        const bool part = !curve.owner.isEmpty(), whole = part && !only_.isEmpty();
        const double bound = double(wholeReadings) / double(part && !whole ? std::max(1, inView[curve.owner]) : 1);
        const auto [from, through] = viewed(path, curve);
        const double estimate = whole ? ofRun[curve.owner] : readingsOf(curve, from, through);
        if (through <= from || estimate > bound) {
            // Too many to read whole, or nothing of the buckets in view: the
            // buckets, as Measure's range shows.
            if (curve.detail && estimate > bound) {
                curve.detail.reset();
                publish(path);
            }
            continue;
        }
        if (curve.detail && curve.detail->fromNs <= from && curve.detail->throughNs >= through)
            continue;
        curve.detailWanted = true;
        need = true;
    }
    if (need && !rangeTimer_.isActive())
        rangeTimer_.start();
}

void RecordedTraces::requestRanges()
{
    const auto [left, right] = viewNs();
    if (right <= left)
        return;
    const qint64 margin = (right - left) / 2;
    for (auto& [path, curve] : curves_) {
        if (!curve.detailWanted)
            continue;
        curve.detailWanted = false;
        const qint64 shift = shiftOf(path, curve);
        const qint64 from = std::max(curve.series.firstSampleNs, left - shift - margin);
        const qint64 through = std::min(curve.overviewThroughNs, right - shift + margin);
        if (through <= from)
            continue;
        auto request = base();
        request.runId = curve.series.runId;
        request.session = curve.series.session;
        request.field = curve.series.field;
        request.mode = HistoryRequest::Mode::PlotRange;
        request.shape = HistoryRequest::Shape::Columns;
        request.detail = HistoryRequest::Detail::Every;
        request.fromNs = from;
        request.throughNs = through;
        request.maximumPoints = pagePoints;
        const QString key = path;
        read(path, Range, request, int(2 * wholeReadings / pagePoints) + 1, [this, key, from, through](Curve* curve, Read& got) {
            // More readings there than the estimate said: the buckets stay.
            if (!curve || got.capped)
                return;
            curve->detail = Detail{from, through, clipped(std::move(got.rows), from, through)};
            publish(key);
            planRanges(); // the view may have gone on to one these are too many for
        });
    }
}

void RecordedTraces::updateEmptyView()
{
    bool empty = false;
    const auto [left, right] = viewNs();
    if (right > left && !curves_.empty() && !loading()) {
        empty = true;
        for (const auto paths = traces_.plotted(); const auto& path : paths) {
            const auto* readings = traces_.readings(path);
            if (!readings || readings->empty())
                continue;
            const auto it = std::lower_bound(readings->begin(), readings->end(), left,
                                             [](const TraceReading& r, qint64 at) { return r.ns < at; });
            if (it != readings->end() && it->ns <= right) {
                empty = false;
                break;
            }
        }
    }
    if (empty != emptyView_) {
        emptyView_ = empty;
        notify();
    }
}

QString RecordedTraces::add(const QString& path)
{
    if (restoring())
        return programWords_ ? tr("The recording is being read. Try again in a moment.") : tr("The saved Trend is being read. Try again in a moment.");
    if (waiting())
        return tr("The values of this run are being read. Try again in a moment.");
    if (!seriesOf(path))
        return tr("%1 was not recorded in this run.").arg(path);
    if (traces_.isPlotted(path))
        return {};
    if (traces_.plotted().size() >= limit)
        return full(path);
    return traces_.plot(path);
}

void RecordedTraces::remove(const QString& path)
{
    traces_.unplot(path);
}

const RecordedTraces::RunRow* RecordedTraces::runOf(const QString& runId, qint64 session) const
{
    const auto at = rowOf_.constFind(sessionKey(runId, session));
    return at != rowOf_.cend() ? &runs_[std::size_t(*at)] : nullptr;
}

QString RecordedTraces::suffixOf(const RunRow& row) const
{
    const auto start = QDateTime::fromMSecsSinceEpoch(row.runUtcMs);
    auto text = start.toString(QStringLiteral("HH:mm"));
    // Two runs of the same minute are told apart by the second; a whole run says its day, and is
    // taken for no other day's.
    const auto minute = wholeRuns_ ? QStringLiteral("yyyyMMddHHmm") : QStringLiteral("HHmm");
    for (const auto& other : runs_)
        if (other.runId != row.runId && QDateTime::fromMSecsSinceEpoch(other.runUtcMs).toString(minute) == start.toString(minute)) {
            text = start.toString(QStringLiteral("HH:mm:ss"));
            break;
        }
    if (wholeRuns_)
        return QLocale().toString(start.date(), QStringLiteral("d MMM ")) + text;
    if (row.sessions > 1)
        text += tr(" · session %1").arg(row.session);
    return text;
}

QVariantList RecordedTraces::valuesOf(int runIndex) const
{
    QVariantList out;
    runIndex = rowAt(runIndex);
    if (runIndex < 0)
        return out;
    const auto& row = runs_[std::size_t(runIndex)];
    // Read when asked for: that is no change of what this says of itself.
    if (!known(row)) {
        const_cast<RecordedTraces*>(this)->readValues(row, false);
        return out;
    }
    const bool shown = runIndex == runIndex_;
    if (shown && !only_.isEmpty()) {
        // The run shown: the values of all its sessions.
        out = listValues();
        for (auto& each : out) {
            auto entry = each.toMap();
            const auto path = entry.value(QStringLiteral("path")).toString();
            entry.insert(QStringLiteral("key"), path);
            entry.insert(QStringLiteral("plotted"), traces_.isPlotted(path));
            each = entry;
        }
        return out;
    }
    const auto suffix = shown ? QString() : suffixOf(row);
    // A whole run's in all of its sessions, each once.
    QHash<QString, qsizetype> at;
    const_cast<RecordedTraces*>(this)->readEver(row.runId);
    const auto put = [&](const HistorySeries& series) {
        const auto path = pathOf(series);
        if (const auto found = at.constFind(path); found != at.cend()) {
            if (auto entry = out[*found].toMap(); series.hasSamples && !entry.value(QStringLiteral("hasSamples")).toBool()) {
                entry.insert(QStringLiteral("hasSamples"), true);
                out[*found] = entry;
            }
            return;
        }
        at.insert(path, out.size());
        const auto key = shown ? path : overlayKey(path, suffix);
        out.push_back(QVariantMap{{QStringLiteral("path"), path},
                                  {QStringLiteral("states"), states(series)},
                                  {QStringLiteral("hasSamples"), series.hasSamples},
                                  {QStringLiteral("key"), key},
                                  {QStringLiteral("plotted"), traces_.isPlotted(key)}});
    };
    for (const auto& series : catalog_)
        if (series.runId == row.runId && (wholeRuns_ || series.session == row.session))
            put(series);
    if (const auto* ever = everOf(row.runId))
        for (const auto& series : *ever)
            put(series);
    return out;
}

QString RecordedTraces::addFromRun(int runIndex, const QString& path)
{
    runIndex = rowAt(runIndex);
    if (runIndex < 0)
        return tr("That run is not in this recording.");
    if (allRuns())
        return tr("Every run is shown already: + Value plots %1 across them.").arg(path);
    if (runIndex == runIndex_ || restoring()) // add() says what is waited for
        return add(path);
    const auto& row = runs_[std::size_t(runIndex)];
    if (!known(row)) {
        readValues(row, false);
        return tr("The values of that run are being read. Try again in a moment.");
    }
    bool recorded = false;
    for (const auto& series : std::as_const(catalog_))
        recorded = recorded || (series.runId == row.runId && (wholeRuns_ || series.session == row.session) && pathOf(series) == path);
    if (const auto* ever = everOf(row.runId))
        recorded = recorded || std::any_of(ever->begin(), ever->end(), [&](const HistorySeries& series) { return pathOf(series) == path; });
    if (!recorded)
        return tr("%1 was not recorded in that run.").arg(path);
    const auto key = overlayKey(path, suffixOf(row));
    if (traces_.isPlotted(key))
        return {};
    if (traces_.plotted().size() >= limit)
        return full(key);
    overlays_[key] = Overlay{row.runId, path, wholeRuns_ ? 0 : row.session};
    const auto why = traces_.plot(key);
    if (!why.isEmpty()) {
        overlays_.erase(key);
        traces_.setRecordedAnchor(key, {});
    }
    return why;
}

HistoryTable RecordedTraces::tableOf(qint64 fromNs, qint64 throughNs) const
{
    HistoryTable table;
    const auto* row = chosen();
    if (!row)
        return table;
    table.folder = folder_;
    table.file = relative_;
    table.everyRun = allRuns();
    table.runId = row->runId;
    table.session = byParts_ ? 0 : row->session;
    const auto anchor = traces_.anchor();
    const auto utcOf = [&](qint64 ns) { return anchor.utcMs * 1'000'000 + ns - anchor.monotonicNs; };
    table.startUtcNs = anchor.utcMs * 1'000'000;
    table.fromUtcNs = utcOf(fromNs);
    table.throughUtcNs = utcOf(throughNs);
    for (const auto plotted = traces_.plotted(); const auto& path : plotted) {
        const auto laid = overlays_.find(path);
        if (laid == overlays_.end()) {
            table.columns.push_back({path});
            continue;
        }
        // Another run's: where it is drawn, by the name it has there.
        const auto* of = laid->second.session ? runOf(laid->second.runId, laid->second.session) : newestOf(laid->second.runId);
        if (!of)
            continue;
        const auto unit = traces_.unit(path);
        table.columns.push_back({laid->second.path, unit.isEmpty() ? path : QStringLiteral("%1 (%2)").arg(path, unit), of->runId, laid->second.session,
                                 utcOf(of->originNs + traces_.shiftNs(path)) - of->runUtcMs * 1'000'000});
    }
    return table;
}

HistoryTable RecordedTraces::tableOf(const QString& what) const
{
    if (what == QStringLiteral("view")) {
        const auto* graph = qobject_cast<const TraceView*>(view_.data());
        if (!graph)
            return {};
        const auto [from, through] = graph->measuredNs();
        return tableOf(from, through);
    }
    // The runs themselves, from their first reading to their last.
    auto table = tableOf(0, 0);
    table.fromUtcNs = table.throughUtcNs = 0;
    table.columns.removeIf([](const HistoryTable::Column& column) { return !column.runId.isEmpty(); });
    if (what == QStringLiteral("all"))
        table.columns.clear();
    return table;
}

void RecordedTraces::tellSavings()
{
    QMetaObject::invokeMethod(this, &RecordedTraces::savingsChanged, Qt::QueuedConnection);
}

void RecordedTraces::countSavings()
{
    const auto ticket = ++savingsTicket_;
    savings_.clear();
    viewTable_.reset();
    const auto* row = chosen();
    if (!row || !hasDatabase()) {
        tellSavings();
        return;
    }
    int own = 0, read = 0;
    for (const auto plotted = traces_.plotted(); const auto& path : plotted)
        own += !overlays_.count(path);
    for (const auto& value : std::as_const(valuesCache_))
        read += value.toMap().value(QStringLiteral("hasSamples")).toBool();
    // The runs' own times, for those that are whole.
    double from = 0, to = 0;
    for (const auto& each : std::as_const(runsCache_)) {
        const auto run = each.toMap();
        if (!allRuns() && run.value(QStringLiteral("runId")).toString() != row->runId)
            continue;
        const auto first = run.value(QStringLiteral("startUtcMs")).toDouble(), last = run.value(QStringLiteral("endUtcMs")).toDouble();
        from = from > 0 ? std::min(from, first) : first;
        to = std::max(to, last);
    }
    // A session apart is what is shown, and what goes into the file.
    if (!wholeRuns_ && !allRuns() && row->sessionLastNs > 0) {
        const auto utc = [row](qint64 ns) { return double(row->runUtcMs + (ns - row->originNs) / 1'000'000); };
        from = utc(row->sessionFirstNs);
        to = utc(row->sessionLastNs);
    }
    const auto put = [&](const QString& what, int values, double fromUtcMs, double toUtcMs) {
        savings_.push_back(QVariantMap{{QStringLiteral("what"), what}, {QStringLiteral("values"), values}, {QStringLiteral("fromUtcMs"), fromUtcMs},
                                       {QStringLiteral("toUtcMs"), toUtcMs}, {QStringLiteral("rows"), -1}, {QStringLiteral("about"), false}});
    };
    const int drawn = int(traces_.plotted().size());
    if (const auto* graph = qobject_cast<const TraceView*>(view_.data()); graph && drawn) {
        const auto range = graph->measureRange();
        // The whole of it in view is said once; with another run's value laid over it, it is not the
        // same.
        if (range.value(QStringLiteral("toUtcMs")).toDouble() > 0 && !emptyView_ &&
            (range.value(QStringLiteral("pinned")).toBool() || !graph->showAll() || own < drawn))
            put(QStringLiteral("view"), drawn, range.value(QStringLiteral("fromUtcMs")).toDouble(), range.value(QStringLiteral("toUtcMs")).toDouble());
        if (!savings_.isEmpty()) {
            auto entry = savings_[0].toMap();
            entry.insert(QStringLiteral("pinned"), range.value(QStringLiteral("pinned")));
            savings_[0] = entry;
        }
    }
    if (own)
        put(QStringLiteral("run"), own, from, to);
    // Not when what is drawn is all that was read of it.
    if (read > own)
        put(QStringLiteral("all"), int(valuesCache_.size()), from, to);
    for (qsizetype i = 0; i < savings_.size(); ++i) {
        const auto what = savings_[i].toMap().value(QStringLiteral("what")).toString();
        auto table = tableOf(what);
        if (what == QStringLiteral("view"))
            viewTable_ = table;
        (void)reader_->count(this, std::move(table), [this, ticket, i](HistoryResult result) {
            if (ticket != savingsTicket_ || result.cancelled || i >= savings_.size())
                return;
            auto entry = savings_[i].toMap();
            entry.insert(QStringLiteral("rows"), result.error.isEmpty() ? double(result.rows) : 0);
            entry.insert(QStringLiteral("about"), result.truncated);
            savings_[i] = entry;
            tellSavings();
        }, countLane + quint32(i));
    }
    tellSavings();
}

QString RecordedTraces::saveReadings(const QString& what, const QUrl& file)
{
    if (what != QStringLiteral("again"))
        savedTable_ = what == QStringLiteral("view") && viewTable_ ? *viewTable_ : tableOf(what);
    savedTable_.target = file.isLocalFile() ? file.toLocalFile() : file.toString();
    return saver_.begin(savedTable_);
}

double RecordedTraces::fileBytes() const
{
    return hasDatabase() ? double(QFileInfo(database_).size() + QFileInfo(database_ + QStringLiteral("-wal")).size()) : 0;
}

QVariantMap RecordedTraces::capture() const
{
    if (!hasDatabase())
        return {};
    QVariantMap value{{QStringLiteral("version"), 4}, {QStringLiteral("database"), relative_},
                      {QStringLiteral("fromStart"), fromStart_}};
    if (pending_ && pending_->fields.empty()) {
        // Not opened yet: what was restored, as it was.
        if (!pending_->runId.isEmpty()) {
            value.insert(QStringLiteral("runId"), pending_->runId);
            value.insert(QStringLiteral("session"), QString::number(pending_->session));
        }
        value.insert(QStringLiteral("plotted"), pending_->paths);
        value.insert(QStringLiteral("curves"), pending_->curves);
        value.insert(QStringLiteral("showPoints"), pending_->showPoints);
        if (pending_->allRuns)
            value.insert(QStringLiteral("allRuns"), true);
        return value;
    }
    if (const auto* row = chosen()) {
        value.insert(QStringLiteral("runId"), row->runId);
        value.insert(QStringLiteral("session"), QString::number(row->session));
    }
    // Values of other runs are not kept.
    const auto looks = traces_.capture();
    QStringList kept;
    for (const auto paths = looks.value(QStringLiteral("plotted")).toStringList(); const auto& path : paths)
        if (!overlays_.count(path))
            kept << path;
    auto curves = looks.value(QStringLiteral("curves")).toMap();
    for (const auto& [key, overlay] : overlays_)
        curves.remove(key);
    value.insert(QStringLiteral("plotted"), kept);
    value.insert(QStringLiteral("curves"), curves);
    value.insert(QStringLiteral("showPoints"), looks.value(QStringLiteral("showPoints")));
    if (allRuns())
        value.insert(QStringLiteral("allRuns"), true);
    return value;
}

bool RecordedTraces::restore(const QVariantMap& value)
{
    if (value.isEmpty()) {
        clear();
        return true;
    }
    const QSet<QString> allowed = {QStringLiteral("version"), QStringLiteral("database"), QStringLiteral("runId"),
                                   QStringLiteral("session"), QStringLiteral("field"), QStringLiteral("traces"),
                                   QStringLiteral("plotted"), QStringLiteral("curves"), QStringLiteral("showPoints"),
                                   QStringLiteral("fromStart"), QStringLiteral("allRuns")};
    const auto refuse = [this](const QString& why) {
        setProblem(why);
        return false;
    };
    const auto malformed = words().malformed;
    for (auto at = value.begin(); at != value.end(); ++at)
        if (!allowed.contains(at.key()))
            return refuse(malformed);
    const auto savedVersion = value.value(QStringLiteral("version"));
    bool versionOk = false;
    const int version = savedVersion.toInt(&versionOk);
    if (!numeric(savedVersion) || !versionOk || savedVersion.toDouble() != version || version < 1 || version > 4 ||
        value.value(QStringLiteral("database")).metaType().id() != QMetaType::QString)
        return refuse(malformed);
    if (folder_.isEmpty())
        return refuse(words().noFolder);
    const auto relative = value.value(QStringLiteral("database")).toString();
    if (relative.isEmpty() || relative.size() > 512)
        return refuse(malformed);
    Pending pending;
    bool fromStart = true;
    if (version <= 3) {
        // The old Trend's series: by run, session and Field id.
        const int present = int(value.contains(QStringLiteral("runId"))) + int(value.contains(QStringLiteral("session"))) +
                            int(value.contains(QStringLiteral("field")));
        qint64 field = 0;
        if (present && (present != 3 || !savedIdentity(value, pending.runId, pending.session, field)))
            return refuse(malformed);
        if (version == 1) {
            if (value.contains(QStringLiteral("traces")))
                return refuse(malformed);
            if (present)
                pending.fields.push_back({field, palette.front(), 1, 0});
        } else {
            if (value.value(QStringLiteral("traces")).metaType().id() != QMetaType::QVariantList)
                return refuse(malformed);
            const auto entries = value.value(QStringLiteral("traces")).toList();
            if (entries.size() > limit || entries.isEmpty() != (present == 0))
                return refuse(malformed);
            for (const auto& entry : entries) {
                if (entry.metaType().id() != QMetaType::QVariantMap)
                    return refuse(malformed);
                const auto fields = entry.toMap();
                QString run;
                qint64 session = 0, id = 0;
                double multiplier = 1, offset = 0;
                if (!savedIdentity(fields, run, session, id) || run != pending.runId || session != pending.session ||
                    fields.value(QStringLiteral("color")).metaType().id() != QMetaType::QString ||
                    !validColor(fields.value(QStringLiteral("color")).toString()) ||
                    fields.value(QStringLiteral("visible")).metaType().id() != QMetaType::Bool ||
                    (version == 3 && (!finiteText(fields.value(QStringLiteral("multiplier")), multiplier) ||
                                      !finiteText(fields.value(QStringLiteral("offset")), offset))))
                    return refuse(malformed);
                // A hidden curve of the old Trend: the Trend has no hidden curves.
                if (fields.value(QStringLiteral("visible")).toBool())
                    pending.fields.push_back({id, fields.value(QStringLiteral("color")).toString().toLower(), multiplier, offset});
            }
        }
    } else {
        if (value.contains(QStringLiteral("runId"))) {
            const auto run = QUuid::fromString(value.value(QStringLiteral("runId")).toString());
            bool sessionOk = false;
            pending.session = value.value(QStringLiteral("session")).toString().toLongLong(&sessionOk);
            if (run.isNull() || !sessionOk || pending.session <= 0)
                return refuse(malformed);
            pending.runId = run.toString(QUuid::WithoutBraces);
        }
        const auto plotted = value.value(QStringLiteral("plotted"));
        if ((value.contains(QStringLiteral("plotted")) && plotted.metaType().id() != QMetaType::QVariantList &&
             plotted.metaType().id() != QMetaType::QStringList) ||
            plotted.toList().size() > limit)
            return refuse(malformed);
        for (const auto paths = plotted.toList(); const auto& path : paths) {
            if (path.metaType().id() != QMetaType::QString || path.toString().isEmpty() || path.toString().size() > 1024)
                return refuse(malformed);
            pending.paths << path.toString();
        }
        pending.curves = value.value(QStringLiteral("curves")).toMap();
        pending.showPoints = value.value(QStringLiteral("showPoints")).toBool();
        if (value.contains(QStringLiteral("fromStart")))
            fromStart = value.value(QStringLiteral("fromStart")).toBool();
        if (value.contains(QStringLiteral("allRuns"))) {
            if (value.value(QStringLiteral("allRuns")).metaType().id() != QMetaType::Bool)
                return refuse(malformed);
            pending.allRuns = value.value(QStringLiteral("allRuns")).toBool();
        }
    }
    const auto name = nameOf(relative);
    if (name.isEmpty())
        return refuse(words().missing.arg(relative));
    clear();
    picked_ = true;
    pending_ = std::move(pending);
    fromStart_ = fromStart;
    relative_ = name;
    database_ = QDir(folder_).filePath(name);
    readCatalog();
    notify();
    return true;
}
} // namespace telemetry::ux
