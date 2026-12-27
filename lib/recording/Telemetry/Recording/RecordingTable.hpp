// A table of a recording's readings, written a slice at a time by the reader's thread
// (HistoryReader::write). Not installed. MIT.
#ifndef TELEMETRY_RECORDING_TABLE_HPP
#define TELEMETRY_RECORDING_TABLE_HPP
#pragma once
#include "RecordingHistory.hpp"
#include <QtCore/QElapsedTimer>
#include <QtCore/QHash>
#include <QtCore/QSaveFile>
#include <QtCore/QSet>
#include <atomic>
#include <memory>
#include <vector>

class QSqlDatabase;

namespace telemetry::recording::detail {
// The rows are the requests that were answered, in the order of their time: a session's come
// out of batch_end, some thousands at a time, and beside them the samples of each of its values
// between the first and the last of their numbers. So a value costs one seek for each some
// thousand rows and not one for each row, and what is held is those rows, however long the
// recording is. Sessions that lie beside one another in time (a value of another run) are
// merged as they come.
class TableWork final {
public:
    // counts: only how many rows there would be.
    TableWork(HistoryTable table, bool counts) : asked_(std::move(table)), counts_(counts) {}
    // Some 20 ms of it, inside a read transaction: there is more; it is written, or there was
    // nothing to write (result has the rows); or it was cancelled on its way. It throws what the
    // reader's statements throw. The file is let go unfinished with this.
    enum class Part { More, Written, Cancelled };
    Part slice(QSqlDatabase& db, const std::atomic_bool& cancelled, HistoryResult& result);
    double progress() const { return total_ > 0 ? double(read_) / double(total_) : 0; }
    qint64 rows() const { return rows_; }
    // Whether it is time to tell of it again.
    bool tells();

private:
    struct Value {
        qint64 field = 0;
        int column = 0;
        RecordedScalar scalar = RecordedScalar::U8;
        bool enumeration = false;
        QHash<quint64, QByteArray> names{};
    };
    struct Cell {
        quint32 row = 0;
        quint32 value = 0; // of the session's values
        quint64 bits = 0;
        bool empty = false; // a read that failed
    };
    // One session of a run, and where its next rows are.
    struct Session {
        qint64 run = 0, key = 0;
        qint64 movedNs = 0; // from its steady clock to UTC, and to where it is shown
        qint64 fromNs = 0, throughNs = 0, afterNs = -1, afterSequence = -1;
        std::vector<Value> values{};
        // The rows read and not written yet: their times, and each one's cells from first[row] on.
        std::vector<qint64> times{};
        std::vector<quint32> first{};
        std::vector<Cell> cells{};
        std::size_t at = 0;
        bool named = false, over = false;
    };
    void prepare(QSqlDatabase& db);
    // A table takes the place of no recording: looked at before anything is written, and once more at the end.
    void lookAtTarget() const;
    // The columns asked for by their paths that none of the runs has are said.
    void lookForColumns(const QVector<int>& own) const;
    void find(QSqlDatabase& db, qint64 run, qint64 session, const QVector<int>& columns, qint64 movedNs);
    void load(QSqlDatabase& db, Session& session);
    void names(QSqlDatabase& db, Session& session);
    void row(QSqlDatabase& db);
    void line(qint64 utcNs, std::vector<std::pair<int, QByteArray>>& cells);
    void flush();

    HistoryTable asked_;
    std::unique_ptr<QSaveFile> out_;
    QByteArray text_;
    std::vector<Session> sessions_; // by their first time
    std::vector<std::size_t> open_; // those the rows come from now
    std::size_t next_ = 0;
    QSet<int> found_; // the columns whose values the runs have
    qint64 startUtcNs_ = 0;
    qint64 total_ = 0, read_ = 0, rows_ = 0, bytes_ = 0;
    int size_ = 256; // rows asked for at once: what takes some milliseconds
    int columns_ = 0;
    // The second written last and its words: a time of day costs more than the rest of a row.
    qint64 second_ = -1;
    QByteArray secondText_;
    QElapsedTimer told_;
    void countRows(QSqlDatabase& db, const Session& session, qint64 batches);
    bool prepared_ = false, counts_ = false, about_ = false;
};
} // namespace telemetry::recording::detail
#endif
