/*
 * @file TelemetryHistory.cpp
 * @brief A recording's file, and each plot's look into it.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "TelemetryHistory.hpp"
#include <Telemetry/Telling.hpp>
#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <algorithm>
#include <utility>

namespace telemetry::ux {

TelemetryHistory::TelemetryHistory(QObject* parent) : QObject(parent), reader_(std::make_shared<HistoryReader>())
{}

QString TelemetryHistory::file() const
{
	return recorder_ ? recorder_->file() : file_;
}

void TelemetryHistory::setFile(const QString& file)
{
	if (file_ == file)
		return;
	file_ = file;
	if (!recorder_)
		Q_EMIT fileChanged();
}

TelemetryRecorder* TelemetryHistory::recorder() const
{
	return recorder_;
}

void TelemetryHistory::setRecorder(TelemetryRecorder* recorder)
{
	if (recorder_ == recorder)
		return;
	if (recorder_)
		disconnect(recorder_, nullptr, this, nullptr);
	recorder_ = recorder;
	if (recorder) {
		connect(recorder, &TelemetryRecorder::fileChanged, this, &TelemetryHistory::fileChanged);
		// Gone, its own file again; after it, not from inside its destructor.
		connect(
		    recorder, &QObject::destroyed, this,
		    [this] {
			    if (recorder_)
				    return;
			    const Telling tell(*this);
			    tell(&TelemetryHistory::recorderChanged);
			    tell(&TelemetryHistory::fileChanged);
		    },
		    Qt::QueuedConnection);
	}
	const Telling tell(*this);
	tell(&TelemetryHistory::recorderChanged);
	tell(&TelemetryHistory::fileChanged);
}

QString TelemetryHistory::filePath() const
{
	QString folder, name, problem;
	return TelemetryRecorder::place(file(), folder, name, problem) ? QDir(folder).filePath(name) : QString{};
}

QString TelemetryHistory::open() const
{
	return recorder_ ? recorder_->openRun() : QString{};
}

QString TelemetryHistory::writing() const
{
	return recorder_ ? recorder_->writtenRun() : QString{};
}

qint64 TelemetryHistory::session() const
{
	return recorder_ && recorder_->recording() ? recorder_->sessionOfRun() : 0;
}

TelemetryHistoryTraces::TelemetryHistoryTraces(QObject* parent) : RecordedTraces(nullptr, parent)
{
	setWholeRuns();
	again_.setSingleShot(true);
	again_.setInterval(500);
	connect(&again_, &QTimer::timeout, this, &TelemetryHistoryTraces::later);
	connect(this, &RecordedTraces::runsChanged, this, &TelemetryHistoryTraces::drawDeclared);
	connect(&watchTraces(), &WatchTraces::plottedChanged, this, &TelemetryHistoryTraces::noteTaken);
}

// What the shown run has is known, or another run is among every one: the declared that were not
// there before are drawn too. One that was taken off stays off, and so is one that a saved choice
// left out.
void TelemetryHistoryTraces::drawDeclared()
{
	if (restoring() || values().isEmpty())
		return;
	if (const auto saved = std::exchange(restored_, {})) {
		taken_.clear();
		for (const auto& path : std::as_const(paths_))
			if (!saved->contains(path))
				taken_.insert(path);
		preferRest();
	}
	auto& traces = watchTraces();
	for (const auto& path : std::as_const(paths_))
		if (!traces.isPlotted(path) && !taken_.contains(path))
			(void)add(path);
}

// A declared value that goes while no run is being changed was taken off by somebody; one that
// the run shown has not went by itself, and comes back with a run that has it.
void TelemetryHistoryTraces::noteTaken()
{
	const auto now = watchTraces().plotted();
	if (!switching_)
		for (const auto& path : std::as_const(drawn_))
			if (!now.contains(path) && paths_.contains(path))
				taken_.insert(path);
	for (const auto& path : now)
		taken_.remove(path);
	drawn_ = now;
	preferRest();
}

// What an empty plot is filled with when the run changes: the declared, without what was taken off.
// With nothing declared preferredPaths is the host's own.
void TelemetryHistoryTraces::preferRest()
{
	if (paths_.isEmpty())
		return;
	auto rest = paths_;
	rest.removeIf([this](const QString& path) { return taken_.contains(path); });
	setPreferredPaths(rest);
}

bool TelemetryHistoryTraces::has(const QString& run, qint64 session) const
{
	const auto all = runs();
	return std::any_of(all.cbegin(), all.cend(), [&](const QVariant& each) {
		const auto entry = each.toMap();
		return entry.value(QStringLiteral("runId")) == run && entry.value(QStringLiteral("session")).toLongLong() >= session;
	});
}

TelemetryHistory* TelemetryHistoryTraces::history() const
{
	return history_;
}

void TelemetryHistoryTraces::setHistory(TelemetryHistory* history)
{
	if (history_ == history)
		return;
	if (history_) {
		disconnect(history_, nullptr, this, nullptr);
		if (history_->recorder())
			disconnect(history_->recorder(), nullptr, this, nullptr);
	}
	history_ = history;
	if (history) {
		share(history->reader_);
		const auto recorder = [this] {
			if (auto* now = history_ ? history_->recorder() : nullptr) {
				connect(now, &TelemetryRecorder::recordingChanged, this, &TelemetryHistoryTraces::later, Qt::UniqueConnection);
				connect(now, &TelemetryRecorder::runIdChanged, this, &TelemetryHistoryTraces::later, Qt::UniqueConnection);
				// The last readings are in the file.
				connect(now, &TelemetryRecorder::savedChanged, this, &TelemetryHistoryTraces::settled, Qt::UniqueConnection);
				connect(&now->store_, &recording::RecordingStore::finished, this, &TelemetryHistoryTraces::settled, Qt::UniqueConnection);
			}
			later();
		};
		connect(history, &TelemetryHistory::recorderChanged, this, recorder);
		connect(history, &TelemetryHistory::fileChanged, this, &TelemetryHistoryTraces::later);
		connect(
		    history, &QObject::destroyed, this,
		    [this] {
			    if (history_)
				    return;
			    later();
			    Q_EMIT historyChanged();
		    },
		    Qt::QueuedConnection);
		recorder();
	}
	later();
	Q_EMIT historyChanged();
}

QStringList TelemetryHistoryTraces::paths() const
{
	return paths_;
}

// Those declared are drawn, of the run shown now too, and no others.
void TelemetryHistoryTraces::setPaths(const QStringList& paths)
{
	if (paths_ == paths)
		return;
	paths_ = paths;
	taken_.clear();
	restored_.reset();
	setPreferredPaths(paths);
	auto& traces = watchTraces();
	const auto plotted = traces.plotted();
	for (const auto& path : plotted)
		if (!paths.contains(path))
			remove(path);
	if (hasDatabase() && !runs().isEmpty())
		for (const auto& path : paths)
			if (!traces.isPlotted(path))
				(void)add(path);
	Q_EMIT pathsChanged();
}

Status TelemetryHistoryTraces::status() const
{
	return !problem().isEmpty()              ? Status::Failed
	       : !hasDatabase()                  ? Status::Idle
	       : runs().isEmpty() && busy()      ? Status::Waiting
	                                         : Status::Ok;
}

void TelemetryHistoryTraces::classBegin()
{
	complete_ = false;
}

void TelemetryHistoryTraces::componentComplete()
{
	complete_ = true;
	later();
}

void TelemetryHistoryTraces::settled()
{
	if (history_ && history_->recorder() && !history_->recorder()->recording())
		later();
}

void TelemetryHistoryTraces::later()
{
	if (std::exchange(queued_, true))
		return;
	QMetaObject::invokeMethod(
	    this,
	    [this] {
		    queued_ = false;
		    look();
	    },
	    Qt::QueuedConnection);
}

void TelemetryHistoryTraces::look()
{
	if (!complete_)
		return;
	const auto run = history_ ? history_->writing() : QString{};
	// Not while only the last readings are on their way into the file: there is no new session to look for.
	const bool writing = !run.isEmpty() && history_->session() > 0;
	// Nobody chose the run shown - it was the newest of the file, from an earlier
	// start of the program too - or it is the one written before: the new one is
	// shown. A person who chose another stays there.
	const bool follows = !picked_ || showsLiveRun();
	setOpenRun(history_ ? history_->open() : QString{});
	setLiveRunId(run);
	QString folder, name, problem;
	const auto file = history_ ? history_->file() : QString{};
	if (!TelemetryRecorder::place(file, folder, name, problem)) {
		closeDatabase();
		opened_.clear();
		// No file yet is nothing to complain of.
		setProblem(file.isEmpty() ? QString{} : problem);
		return;
	}
	const auto path = QDir(folder).filePath(name);
	if (path != opened_) {
		setFolder({});
		setFolder(folder);
		opened_.clear();
		taken_.clear();
		preferRest();
	}
	// Nothing is recorded yet: the recorder says when there is.
	if (!QFileInfo(path).isFile())
		return;
	const bool waits = writing && awaited_ == run, listed = has(run, history_ ? history_->session() : 0);
	if (opened_.isEmpty() || (writing && follows && (!waits || (!listed && !catalogOut_)))) {
		opened_ = path;
		awaited_ = run;
		(void)open(name, run);
		picked_ = false; // followed, not chosen
	}
	if (awaited_ != run || listed || !follows)
		awaited_.clear();
	if (!awaited_.isEmpty())
		again_.start();
}

} // namespace telemetry::ux
