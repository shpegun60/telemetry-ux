// A table of a recording's readings, a slice at a time. MIT.
#include "RecordingTable.hpp"
#include "RecordingSql.hpp"
#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QStorageInfo>
#include <QtCore/QUuid>
#include <algorithm>
#include <charconv>
#include <cstring>
#include <limits>
#include <map>
#include <tuple>

namespace telemetry::recording::detail {
namespace {
constexpr int sliceMs = 20, tellMs = 100;
constexpr int leastRows = 64, mostRows = 8192;
constexpr qsizetype buffered = 256 * 1024;

QByteArray quoted(QByteArray text)
{
    if (!text.contains(',') && !text.contains('"') && !text.contains('\n') && !text.contains('\r')) return text;
    text.replace('"', "\"\"");
    return '"' + text + '"';
}
quint64 bitsOf(const QByteArray& raw)
{
    quint64 bits = 0;
    for (qsizetype i = 0; i < raw.size() && i < 8; ++i) bits |= quint64(quint8(raw[i])) << (i * 8);
    return bits;
}
// Shorter than any other text that reads back as the same number.
template <class Number>
QByteArray exact(Number value)
{
    std::array<char, 64> text;
    const auto end = std::to_chars(text.data(), text.data() + text.size(), value).ptr;
    return QByteArray(text.data(), end - text.data());
}
QByteArray number(RecordedScalar scalar, quint64 bits)
{
    switch (scalar) {
    case RecordedScalar::S8: return exact(int(qint8(bits)));
    case RecordedScalar::S16: return exact(int(qint16(bits)));
    case RecordedScalar::S32: return exact(qint32(bits));
    case RecordedScalar::S64: return exact(qint64(bits));
    case RecordedScalar::F32: {
        const auto narrow = quint32(bits);
        float value;
        std::memcpy(&value, &narrow, sizeof(value));
        return exact(value);
    }
    case RecordedScalar::F64: {
        double value;
        std::memcpy(&value, &bits, sizeof(value));
        return exact(value);
    }
    default: return exact(bits);
    }
}
// The file's own failure in words, with what a person can do about it.
[[noreturn]] void unwritten(const QSaveFile& file, bool named)
{
    const QFileInfo target(file.fileName());
    const QStorageInfo disk(target.absolutePath());
    if (!target.dir().exists()) fail(RecordingStore::tr("there is no folder %1").arg(QDir::toNativeSeparators(target.absolutePath())));
    if (disk.isValid() && disk.bytesAvailable() < 1024 * 1024) fail(RecordingStore::tr("there is not enough space on the disk"));
    if (named && target.exists()) fail(RecordingStore::tr("another program has the file open, or it may not be written"));
    auto why = file.errorString();
    while (why.endsWith(u'.') || why.endsWith(u' ')) why.chop(1);
    fail(why);
}
bool keepsUnits(QSqlDatabase& db)
{
    return scalar(db, QStringLiteral("SELECT count(*) FROM sqlite_master WHERE type='table' AND name='field_limits'")).toInt() > 0;
}
} // namespace

bool TableWork::tells()
{
    if (told_.isValid() && told_.elapsed() < tellMs) return false;
    told_.start();
    return true;
}

TableWork::Part TableWork::slice(QSqlDatabase& db, const std::atomic_bool& cancelled, HistoryResult& result)
{
    QElapsedTimer clock;
    clock.start();
    if (!prepared_) {
        prepare(db);
        prepared_ = true;
        if (counts_) {
            result.rows = rows_;
            result.truncated = about_;
            return Part::Written;
        }
    }
    for (int written = 0; !cancelled.load(std::memory_order_relaxed); ++written) {
        // The sessions that begin before the next row: their rows go among the others'.
        const auto head = [this] {
            qint64 least = std::numeric_limits<qint64>::max();
            for (const auto at : open_) least = std::min(least, sessions_[at].times[sessions_[at].at]);
            return least;
        };
        for (std::size_t i = 0; i < open_.size();) {
            auto& session = sessions_[open_[i]];
            if (session.at == session.times.size() && !session.over) load(db, session);
            if (session.at < session.times.size()) { ++i; continue; }
            if (!session.over) { // no row of it in what was read
                if (clock.elapsed() >= sliceMs) return Part::More;
                continue;
            }
            session = {};
            open_.erase(open_.begin() + std::ptrdiff_t(i));
        }
        if (next_ < sessions_.size() && (open_.empty() || sessions_[next_].fromNs + sessions_[next_].movedNs <= head())) {
            open_.push_back(next_++);
            continue;
        }
        if (open_.empty()) {
            if (rows_ > 0) {
                flush();
                lookAtTarget();
                if (!out_->commit()) unwritten(*out_, true);
            }
            out_.reset();
            result.rows = rows_;
            result.bytes = rows_ > 0 ? bytes_ : 0;
            return Part::Written;
        }
        row(db);
        if (written % 64 == 63 && clock.elapsed() >= sliceMs) return Part::More;
    }
    return Part::Cancelled;
}

void TableWork::lookAtTarget() const
{
    if (holdsDatabase(asked_.target))
        fail(RecordingStore::tr("it is a recording or another database, and a table does not take its place; give the table another name"));
}

void TableWork::lookForColumns(const QVector<int>& own) const
{
    constexpr qsizetype most = 3;
    QStringList missing;
    for (const int column : own)
        if (!found_.contains(column) && !missing.contains(asked_.columns[column].path)) missing << asked_.columns[column].path;
    if (missing.isEmpty()) return;
    if (missing.size() == 1)
        fail((asked_.everyRun ? RecordingStore::tr("%1 is not in this recording") : RecordingStore::tr("%1 is not in this run")).arg(missing[0]));
    const auto last = missing.size() > most ? RecordingStore::tr("%1 more").arg(missing.size() - most) : missing.last();
    const auto named = QStringList(missing.mid(0, std::min(most, missing.size() - 1))).join(QStringLiteral(", "));
    fail((asked_.everyRun ? RecordingStore::tr("%1 and %2 are not in this recording") : RecordingStore::tr("%1 and %2 are not in this run")).arg(named, last));
}

void TableWork::prepare(QSqlDatabase& db)
{
    if (!counts_) {
        lookAtTarget();
        out_ = std::make_unique<QSaveFile>(asked_.target);
        if (!out_->open(QIODevice::WriteOnly)) unwritten(*out_, true);
    }
    const auto uuid = [](const QString& text) { return QUuid::fromString(text).toString(QUuid::WithoutBraces); };
    struct Run {
        qint64 id = 0, utcMs = 0, originNs = 0;
        qint64 utcOf() const { return utcMs * 1'000'000 - originNs; }
    };
    const auto runs = [&](const QString& where, const QVariantList& values) {
        std::vector<Run> found;
        auto rows = sql(db, QStringLiteral("SELECT id,utc,origin_ns FROM runs %1").arg(where), values);
        while (rows.next()) found.push_back({rows.value(0).toLongLong(), rows.value(1).toLongLong(), rows.value(2).toLongLong()});
        return found;
    };
    // The newest first, as the catalogue has them.
    const auto newest = QStringLiteral("ORDER BY utc DESC,id"), named = QStringLiteral("WHERE uuid=?");
    const auto chosen = asked_.everyRun         ? runs(newest, {})
                        : asked_.runId.isEmpty() ? runs(newest + QStringLiteral(" LIMIT 1"), {})
                                                 : runs(named, {uuid(asked_.runId)});
    if (chosen.empty() && !asked_.everyRun && !asked_.runId.isEmpty()) fail(QStringLiteral("this run is not in the recording"));
    qint64 begun = std::numeric_limits<qint64>::max();

    // The columns: those asked for, or every value of the runs by its path.
    const bool byName = !asked_.columns.isEmpty();
    if (!byName) {
        QSet<QString> paths;
        for (const auto& run : chosen) {
            auto rows = asked_.session ? sql(db, QStringLiteral("SELECT DISTINCT path FROM fields WHERE run=? AND session=?"), {run.id, asked_.session})
                                       : sql(db, QStringLiteral("SELECT DISTINCT path FROM fields WHERE run=?"), {run.id});
            while (rows.next()) paths.insert(rows.value(0).toString());
        }
        auto sorted = paths.values();
        std::sort(sorted.begin(), sorted.end());
        for (const auto& path : std::as_const(sorted)) asked_.columns.push_back({path});
    }
    columns_ = int(asked_.columns.size());
    // The columns that come of one run and stand as far aside together, a session's rows being
    // read once.
    QVector<int> own;
    std::map<std::tuple<QString, qint64, qint64>, QVector<int>> others;
    for (int i = 0; i < columns_; ++i) {
        const auto& column = asked_.columns[i];
        if (column.runId.isEmpty()) own.push_back(i);
        else others[{uuid(column.runId), column.session, column.shiftNs}].push_back(i);
    }
    for (const auto& run : chosen) {
        const auto before = total_;
        find(db, run.id, asked_.session, own, run.utcOf());
        if (total_ > before) begun = std::min(begun, run.utcMs * 1'000'000);
    }
    if (byName && !chosen.empty()) lookForColumns(own);
    // Without a row of the runs themselves, only of others beside them, it is their start all the same.
    if (begun == std::numeric_limits<qint64>::max()) begun = chosen.empty() ? 0 : chosen.front().utcMs * 1'000'000;
    startUtcNs_ = asked_.startUtcNs ? asked_.startUtcNs : begun;
    for (const auto& [of, columns] : others)
        for (const auto& run : runs(named, {std::get<0>(of)})) find(db, run.id, std::get<1>(of), columns, run.utcOf() + std::get<2>(of));
    std::sort(sessions_.begin(), sessions_.end(), [](const Session& a, const Session& b) { return a.fromNs + a.movedNs < b.fromNs + b.movedNs; });

    QByteArray head = "\xEF\xBB\xBF" + quoted((asked_.timeTitle.isEmpty() ? QStringLiteral("Time of day") : asked_.timeTitle).toUtf8()) + ',' +
                      quoted((asked_.secondsTitle.isEmpty() ? QStringLiteral("Seconds from start") : asked_.secondsTitle).toUtf8());
    for (const auto& column : std::as_const(asked_.columns)) head += ',' + quoted((column.title.isEmpty() ? column.path : column.title).toUtf8());
    text_.reserve(buffered + 4096);
    text_ = head + '\n';
}

// The sessions of a run that have one of the columns' values, their rows counted between the two times.
void TableWork::find(QSqlDatabase& db, qint64 run, qint64 session, const QVector<int>& columns, qint64 movedNs)
{
    if (columns.isEmpty()) return;
    QMultiHash<QString, int> columnOf;
    for (const int column : columns) columnOf.insert(asked_.columns[column].path, column);
    std::map<qint64, std::vector<Value>> values;
    QHash<int, QString> units;
    QSet<int> mixed;
    const bool all = columnOf.size() > 64; // the statement's own length has an end
    auto text = QStringLiteral("SELECT f.session,f.id,f.path,f.enumeration,f.scalar,%1 FROM fields f %2WHERE f.run=?")
                    .arg(keepsUnits(db) ? QStringLiteral("l.unit") : QStringLiteral("NULL"),
                         keepsUnits(db) ? QStringLiteral("LEFT JOIN field_limits l ON l.run=f.run AND l.session=f.session AND l.field=f.id ") : QString());
    QVariantList bound{run};
    if (session) { text += QStringLiteral(" AND f.session=?"); bound.push_back(session); }
    if (!all) {
        const auto paths = columnOf.uniqueKeys();
        text += QStringLiteral(" AND f.path IN(?%1)").arg(QStringLiteral(",?").repeated(paths.size() - 1));
        for (const auto& path : paths) bound.push_back(path);
    }
    auto rows = sql(db, text, bound);
    while (rows.next()) {
        const auto path = rows.value(2).toString();
        for (auto at = columnOf.constFind(path); at != columnOf.cend() && at.key() == path; ++at) {
            const int code = rows.value(4).toInt();
            if (code < int(RecordedScalar::Boolean) || code > int(RecordedScalar::F64)) fail(QStringLiteral("Unknown recording scalar code."));
            found_.insert(at.value());
            values[rows.value(0).toLongLong()].push_back({rows.value(1).toLongLong(), at.value(), RecordedScalar(code), rows.value(3).toInt() == 1});
            // A unit the sessions agree on stands in the head, as on the plot.
            if (const auto unit = rows.value(5).toString(); !unit.isEmpty()) {
                if (units.contains(at.value()) && units.value(at.value()) != unit) mixed.insert(at.value());
                units.insert(at.value(), unit);
            }
        }
    }
    for (auto at = units.cbegin(); at != units.cend(); ++at)
        if (auto& column = asked_.columns[at.key()]; column.title.isEmpty() && !mixed.contains(at.key()))
            column.title = QStringLiteral("%1 (%2)").arg(column.path, at.value());
    const qint64 from = asked_.fromUtcNs ? std::max<qint64>(0, asked_.fromUtcNs - movedNs) : 0;
    const qint64 through = asked_.throughUtcNs ? asked_.throughUtcNs - movedNs : std::numeric_limits<qint64>::max();
    if (through < from) return;
    auto count = prepared(db, QStringLiteral("SELECT count(*),min(end_ns),max(end_ns) FROM batches INDEXED BY batch_end "
                                             "WHERE run=? AND session=? AND end_ns>=? AND end_ns<=?"));
    for (auto& [key, own] : values) {
        for (const QVariant& value : QVariantList{run, key, from, through}) count.addBindValue(value);
        if (!count.exec() || !count.next()) fail(count.lastError());
        const auto there = count.value(0).toLongLong();
        if (!there) continue;
        std::sort(own.begin(), own.end(), [](const Value& a, const Value& b) { return a.column < b.column; });
        Session found;
        found.run = run;
        found.key = key;
        found.movedNs = movedNs;
        // What comes while it is written is not in it: the last one is that of this moment.
        found.fromNs = count.value(1).toLongLong();
        found.throughNs = count.value(2).toLongLong();
        found.values = std::move(own);
        if (counts_) countRows(db, found, there);
        else sessions_.push_back(std::move(found));
        total_ += there;
    }
}

// The rows a session gives: where all of its values are wanted its requests, those that ended in
// one moment as one, else the readings of the value that has most of them, for to ask each request
// for its values would take too long.
void TableWork::countRows(QSqlDatabase& db, const Session& session, qint64 batches)
{
    const auto fields = scalar(db, QStringLiteral("SELECT count(*) FROM fields WHERE run=? AND session=?"), {session.run, session.key}).toLongLong();
    if (qint64(session.values.size()) >= fields) {
        rows_ += scalar(db, QStringLiteral("SELECT count(DISTINCT end_ns) FROM batches INDEXED BY batch_end WHERE run=? AND session=? AND end_ns>=? AND end_ns<=?"),
                        {session.run, session.key, session.fromNs, session.throughNs}).toLongLong();
        return;
    }
    const auto end = [&](bool last) {
        return scalar(db, QStringLiteral("SELECT sequence FROM batches INDEXED BY batch_end WHERE run=? AND session=? AND end_ns>=? AND end_ns<=? "
                                         "ORDER BY end_ns %1,sequence %1 LIMIT 1").arg(last ? QStringLiteral("DESC") : QStringLiteral("ASC")),
                      {session.run, session.key, session.fromNs, session.throughNs}).toLongLong();
    };
    // Requests end out of their order, by at most so many places (seriesSql() says why): within that of
    // either end each one's own time says whether it is a row. Of a long list that would take too long.
    constexpr qint64 apart = 256;
    constexpr std::size_t few = 64;
    const auto [first, last] = std::minmax({end(false), end(true)});
    const bool looks = session.values.size() <= few;
    const auto readingsOf = [&](qint64 field, qint64 from, qint64 through) {
        return through < from ? 0 : scalar(db, QStringLiteral("SELECT count(*) FROM samples WHERE run=? AND session=? AND field=? AND sequence>=? AND sequence<=?"),
                                           {session.run, session.key, field, from, through}).toLongLong();
    };
    const auto rowsOf = [&](qint64 field, qint64 from, qint64 through) {
        return scalar(db, QStringLiteral("SELECT count(*) FROM samples v CROSS JOIN batches b ON b.run=v.run AND b.sequence=v.sequence "
                                         "WHERE v.run=? AND v.session=? AND v.field=? AND v.sequence>=? AND v.sequence<=? AND b.end_ns>=? AND b.end_ns<=?"),
                      {session.run, session.key, field, from, through, session.fromNs, session.throughNs}).toLongLong();
    };
    about_ = about_ || !looks;
    qint64 most = 0, all = 0;
    for (const auto& value : session.values) {
        const auto readings = !looks                    ? readingsOf(value.field, first, last)
                              : last - first <= 2 * apart ? rowsOf(value.field, first - apart, last + apart)
                                                          : rowsOf(value.field, first - apart, first + apart) +
                                                                readingsOf(value.field, first + apart + 1, last - apart - 1) +
                                                                rowsOf(value.field, last - apart, last + apart);
        most = std::max(most, readings);
        all += readings;
    }
    rows_ += most;
    about_ = about_ || std::min(all, batches) != most;
}

void TableWork::names(QSqlDatabase& db, Session& session)
{
    session.named = true;
    if (std::none_of(session.values.begin(), session.values.end(), [](const Value& value) { return value.enumeration; })) return;
    QHash<qint64, std::vector<Value*>> of;
    for (auto& value : session.values)
        if (value.enumeration) of[value.field].push_back(&value);
    auto rows = sql(db, QStringLiteral("SELECT field,raw,name FROM enum_labels WHERE run=? AND session=?"), {session.run, session.key});
    while (rows.next())
        for (auto* value : of.value(rows.value(0).toLongLong())) value->names.insert(bitsOf(rows.value(1).toByteArray()), quoted(rows.value(2).toString().toUtf8()));
}

// The next rows of a session: what takes a quarter of a slice, by what the last took.
void TableWork::load(QSqlDatabase& db, Session& session)
{
    QElapsedTimer clock;
    clock.start();
    if (!session.named) names(db, session);
    session.times.clear();
    session.first.clear();
    session.cells.clear();
    session.at = 0;
    struct Row {
        qint64 sequence = 0;
        quint32 row = 0;
        bool good = false;
    };
    std::vector<Row> order;
    order.reserve(std::size_t(size_));
    auto rows = sql(db, QStringLiteral("SELECT end_ns,sequence,(status=0 AND dispatch=0 AND endpoint_status=0 AND codec=0 AND value_status=0 AND disposition=1) "
                                       "FROM batches INDEXED BY batch_end WHERE run=? AND session=? AND end_ns>=? AND end_ns<=? "
                                       "AND (end_ns>? OR sequence>?) ORDER BY end_ns,sequence LIMIT ?"),
                    {session.run, session.key, std::max(session.fromNs, session.afterNs), session.throughNs, session.afterNs, session.afterSequence, size_});
    while (rows.next()) {
        const auto ns = rows.value(0).toLongLong();
        order.push_back({rows.value(1).toLongLong(), quint32(session.times.size()), rows.value(2).toBool()});
        session.times.push_back(ns + session.movedNs);
        session.afterNs = ns;
        session.afterSequence = order.back().sequence;
    }
    session.over = int(order.size()) < size_;
    read_ += qint64(order.size());
    if (order.empty()) return;
    std::sort(order.begin(), order.end(), [](const Row& a, const Row& b) { return a.sequence < b.sequence; });
    auto samples = prepared(db, QStringLiteral("SELECT sequence,raw,status,value_status FROM samples "
                                               "WHERE run=? AND session=? AND field=? AND sequence>=? AND sequence<=? ORDER BY sequence,ordinal"));
    for (std::size_t i = 0; i < session.values.size(); ++i) {
        for (const QVariant& value : QVariantList{session.run, session.key, session.values[i].field, order.front().sequence, order.back().sequence})
            samples.addBindValue(value);
        if (!samples.exec()) fail(samples.lastError());
        auto at = order.cbegin();
        while (samples.next()) {
            const auto sequence = samples.value(0).toLongLong();
            while (at != order.cend() && at->sequence < sequence) ++at;
            if (at == order.cend()) break;
            // Of a request that ended out of its order, and stands among other rows.
            if (at->sequence != sequence) continue;
            const auto raw = samples.value(1).toByteArray();
            const bool good = at->good && !raw.isEmpty() && !samples.value(2).toInt() && !samples.value(3).toInt();
            session.cells.push_back({at->row, quint32(i), good ? bitsOf(raw) : 0, !good});
        }
    }
    // By row, each in the order of its columns.
    std::stable_sort(session.cells.begin(), session.cells.end(), [](const Cell& a, const Cell& b) { return a.row < b.row; });
    // The rows without any of the values were other requests.
    std::size_t kept = 0;
    session.first.reserve(session.times.size() + 1);
    for (std::size_t cell = 0; cell < session.cells.size();) {
        const auto row = session.cells[cell].row;
        session.times[kept++] = session.times[row];
        session.first.push_back(quint32(cell));
        while (cell < session.cells.size() && session.cells[cell].row == row) ++cell;
    }
    session.times.resize(kept);
    session.first.push_back(quint32(session.cells.size()));
    const auto took = clock.elapsed();
    if (took < sliceMs / 5) size_ = std::min(mostRows, size_ * 2);
    else if (took > sliceMs / 2) size_ = std::max(leastRows, size_ / 2);
}

// The row at the earliest time there is: of all the sessions that have one then, and of all the
// requests that ended in that moment.
void TableWork::row(QSqlDatabase& db)
{
    qint64 now = std::numeric_limits<qint64>::max();
    for (const auto at : open_) now = std::min(now, sessions_[at].times[sessions_[at].at]);
    std::vector<std::pair<int, QByteArray>> cells;
    for (const auto at : open_) {
        auto& session = sessions_[at];
        while (session.at < session.times.size() && session.times[session.at] == now) {
            for (auto i = session.first[session.at]; i < session.first[session.at + 1]; ++i) {
                const auto& cell = session.cells[i];
                const auto& value = session.values[cell.value];
                QByteArray words;
                if (cell.empty) words = {};
                else if (value.enumeration) {
                    words = value.names.value(cell.bits);
                    if (words.isEmpty()) words = number(value.scalar, cell.bits);
                } else if (value.scalar == RecordedScalar::Boolean && cell.bits <= 1) words = cell.bits ? "true" : "false";
                else words = number(value.scalar, cell.bits);
                cells.emplace_back(value.column, std::move(words));
            }
            // The next one may have ended with it, and not have been read yet.
            if (++session.at == session.times.size() && !session.over) load(db, session);
        }
    }
    std::stable_sort(cells.begin(), cells.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    // A value read twice in one moment has two rows.
    while (!cells.empty()) line(now, cells);
}

void TableWork::line(qint64 utcNs, std::vector<std::pair<int, QByteArray>>& cells)
{
    const auto ms = utcNs / 1'000'000;
    if (const auto second = ms / 1000; second != second_) {
        second_ = second;
        secondText_ = QDateTime::fromSecsSinceEpoch(second).toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.")).toLatin1();
    }
    const int part = int(ms % 1000);
    text_ += secondText_;
    text_ += char('0' + part / 100);
    text_ += char('0' + part / 10 % 10);
    text_ += char('0' + part % 10);
    text_ += ',';
    text_ += QByteArray::number(double(utcNs - startUtcNs_) / 1e9, 'f', 3);
    int column = 0;
    std::size_t left = 0;
    for (auto& cell : cells) {
        if (cell.first < column) { // its column has one already
            cells[left++] = std::move(cell);
            continue;
        }
        text_.append(cell.first - column + 1, ',');
        text_ += cell.second;
        column = cell.first + 1;
    }
    cells.resize(left);
    text_.append(columns_ - column, ',');
    text_ += '\n';
    ++rows_;
    if (text_.size() >= buffered) flush();
}

void TableWork::flush()
{
    if (out_->write(text_) != text_.size() || !out_->flush()) unwritten(*out_, false);
    bytes_ += text_.size();
    text_.resize(0);
}
} // namespace telemetry::recording::detail
