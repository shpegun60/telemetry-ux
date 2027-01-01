/*
 * @file TableSaver.cpp
 * @brief Every reading of a recording into a CSV, in the background, one file at a time.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "TableSaver.hpp"
#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <utility>

namespace telemetry::ux {
using telemetry::recording::HistoryReader;
using telemetry::recording::HistoryResult;
using telemetry::recording::HistoryTable;

namespace {
// What a person does not feel; a short one takes some milliseconds.
constexpr int briefMs = 250;
} // namespace

TableSaver::~TableSaver()
{
	if (token_ && reader_)
		reader_->cancel(this);
}

void TableSaver::setReader(HistoryReader* reader)
{
	if (reader_ == reader)
		return;
	cancel();
	reader_ = reader;
}

QString TableSaver::save(const QString& file, qint64 fromNs, qint64 throughNs, bool brief)
{
	if (!source_)
		return tr("There is no recording here.");
	auto table = source_(fromNs, throughNs);
	table.target = file;
	return begin(std::move(table), brief ? briefMs : 0);
}

QString TableSaver::begin(HistoryTable table, int waitMs)
{
	if (token_)
		return tr("%1 is still being saved.").arg(QFileInfo(file_).fileName());
	if (!reader_ || table.file.isEmpty())
		return tr("There is no recording here.");
	const QFileInfo target(table.target);
	if (!target.isAbsolute() || target.fileName().isEmpty() || target.isDir())
		return tr("Say the file with its whole path, \"D:/bench/room.csv\" for one.");
	const auto file = QDir::cleanPath(table.target);
	table.target = file;
	table.timeTitle = tr("Time of day");
	table.secondsTitle = tr("Seconds from start");
	const auto token = reader_->write(
	    this, std::move(table),
	    [this](double done, qint64 rows) {
		    saving_ = done;
		    rows_ = rows;
		    const auto seconds = double(clock_.elapsed()) / 1000;
		    left_ = seconds >= 1 && done > 0.01 ? seconds * (1 - done) / done : -1;
		    Q_EMIT changed();
	    },
	    [this](HistoryResult result) { ended(std::move(result)); });
	if (!token)
		return reader_->problem();
	token_ = token;
	file_ = file;
	saving_ = 0;
	left_ = -1;
	rows_ = bytes_ = 0;
	clock_.start();
	if (waitMs > 0)
		(void)reader_->waitFor(token, waitMs);
	QMetaObject::invokeMethod(this, &ValuesSaver::changed, Qt::QueuedConnection);
	return {};
}

void TableSaver::ended(HistoryResult result)
{
	token_ = 0;
	rows_ = result.rows;
	bytes_ = result.bytes;
	const auto problem = result.cancelled         ? tr("Cancelled, nothing saved")
	                     : !result.error.isEmpty() ? result.error
	                     : result.rows == 0        ? tr("there are no readings in it")
	                                               : QString{};
	const auto file = file_;
	// Who hears it may take this away.
	const QPointer<TableSaver> alive(this);
	Q_EMIT changed();
	if (alive)
		Q_EMIT finished(file, problem);
}

void TableSaver::cancel()
{
	if (token_ && reader_)
		reader_->cancel(this);
}

} // namespace telemetry::ux
