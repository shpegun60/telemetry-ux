// What the reading of a recording shares: a statement, and a failure in words. Not
// installed. MIT.
#ifndef TELEMETRY_RECORDING_SQL_HPP
#define TELEMETRY_RECORDING_SQL_HPP
#pragma once
#include <QtCore/QString>
#include <QtCore/QVariantList>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlError>
#include <QtSql/QSqlQuery>
#include <stdexcept>
#include <utility>

namespace telemetry::recording::detail {
// Of a row of batches: a request that was answered, and not one that came back without values or was cut short by another list.
inline QString answeredBatch()
{
    return QStringLiteral("(status=0 AND dispatch=0 AND endpoint_status=0 AND codec=0 AND value_status=0 AND disposition=1)");
}
struct ReadFailure : std::runtime_error {
    explicit ReadFailure(const QString& text, QString native = {})
        : std::runtime_error(text.toUtf8().constData()), code(std::move(native)) {}
    QString code;
};
[[noreturn]] inline void fail(const QString& text) { throw ReadFailure(text); }
// SQLite's own words, without what Qt's driver adds of the statement that could not go on ("Unable to fetch row").
[[noreturn]] inline void fail(const QSqlError& error)
{
    const auto code = error.nativeErrorCode(), words = error.databaseText();
    throw ReadFailure(code == QStringLiteral("26") ? QStringLiteral("this file is not a recording") // SQLITE_NOTADB
                                                   : words.isEmpty() ? error.text() : words, code);
}
inline QSqlQuery prepared(QSqlDatabase& db, const QString& text)
{
    QSqlQuery query(db);
    query.setForwardOnly(true);
    if (!query.prepare(text)) fail(query.lastError());
    return query;
}
inline QSqlQuery sql(QSqlDatabase& db, const QString& text, const QVariantList& values = {})
{
    auto query = prepared(db, text);
    for (const auto& value : values) query.addBindValue(value);
    if (!query.exec()) fail(query.lastError());
    return query;
}
inline QVariant scalar(QSqlDatabase& db, const QString& text, const QVariantList& values = {})
{
    auto query = sql(db, text, values);
    if (!query.next()) fail(QStringLiteral("A required history row is missing."));
    return query.value(0);
}
} // namespace telemetry::recording::detail
#endif
