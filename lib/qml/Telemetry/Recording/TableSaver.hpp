/*
 * @file TableSaver.hpp
 * @brief Every reading of a recording into a CSV, in the background, one file at a time.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#ifndef TELEMETRY_UX_TABLE_SAVER_HPP
#define TELEMETRY_UX_TABLE_SAVER_HPP
#pragma once
#include <Telemetry/Recording/RecordingHistory.hpp>
#include <Telemetry/UX/ValuesSaver.hpp>
#include <QtCore/QElapsedTimer>
#include <QtCore/QPointer>
#include <functional>

namespace telemetry::ux {

// Through the reader that reads the recording for its plots, which answers them meanwhile.
// May still change.
class TableSaver final : public ValuesSaver {
	Q_OBJECT
public:
	// What of a plot is a table: what is drawn, between two times of its axis.
	using Source = std::function<telemetry::recording::HistoryTable(qint64 fromNs, qint64 throughNs)>;
	using ValuesSaver::ValuesSaver;
	~TableSaver() override;
	void setSource(Source source) { source_ = std::move(source); }
	// Another reader: what is being saved through the one before is given up.
	void setReader(telemetry::recording::HistoryReader* reader);
	// Empty when it has begun, else why not; waited for so many ms.
	QString begin(telemetry::recording::HistoryTable table, int waitMs = 0);

	double saving() const override { return token_ ? saving_ : -1; }
	QString file() const override { return file_; }
	double rows() const override { return double(rows_); }
	double bytes() const override { return double(bytes_); }
	double secondsLeft() const override { return token_ ? left_ : -1; }
	QString save(const QString& file, qint64 fromNs, qint64 throughNs, bool brief) override;
	void cancel() override;

private:
	void ended(telemetry::recording::HistoryResult result);

	Source source_;
	QPointer<telemetry::recording::HistoryReader> reader_;
	QString file_;
	quint64 token_ = 0;
	double saving_ = 0, left_ = -1;
	qint64 rows_ = 0, bytes_ = 0;
	QElapsedTimer clock_;
};

} // namespace telemetry::ux
#endif
