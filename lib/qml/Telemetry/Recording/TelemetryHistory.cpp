/*
 * @file TelemetryHistory.cpp
 * @brief A recording's file, and each plot's look into it.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "TelemetryHistory.hpp"
#include <Telemetry/TelemetrySession.hpp>
#include <Telemetry/Telling.hpp>
#include <Telemetry/UX/DeviceHere.hpp>
#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QMetaMethod>
#include <algorithm>
#include <utility>

namespace telemetry::ux {

TelemetryHistory::TelemetryHistory(QObject* parent) : QObject(parent), reader_(std::make_shared<HistoryReader>())
{
	saver_.setReader(reader_.get());
	connect(&saver_, &ValuesSaver::changed, this, &TelemetryHistory::savingChanged);
	connect(&saver_, &ValuesSaver::finished, this, &TelemetryHistory::finished);
	sizeTimer_.setInterval(5000);
	connect(&sizeTimer_, &QTimer::timeout, this, &TelemetryHistory::lookAtSize);
	connect(this, &TelemetryHistory::fileChanged, this, &TelemetryHistory::lookAtSize);
	sizeTimer_.start();
}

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

double TelemetryHistory::size() const
{
	const auto path = filePath();
	return path.isEmpty() ? 0 : double(QFileInfo(path).size() + QFileInfo(path + QStringLiteral("-wal")).size());
}

// Only for whoever listens: it is asked of the file each time.
void TelemetryHistory::lookAtSize()
{
	static const auto heard = QMetaMethod::fromSignal(&TelemetryHistory::sizeChanged);
	if (!isSignalConnected(heard))
		return;
	if (const auto now = size(); std::exchange(size_, now) != now)
		Q_EMIT sizeChanged();
}

double TelemetryHistory::saving() const
{
	return saver_.saving();
}

bool TelemetryHistory::saveValues(const QString& file, const QStringList& paths, const QVariant& from, const QVariant& to)
{
	// A menu gives a URL; said by hand it is a path.
	const QUrl url(file);
	const auto target = url.isLocalFile() ? url.toLocalFile() : file;
	// Heard after this call, as every end is.
	const auto refuse = [&](const QString& why) {
		QMetaObject::invokeMethod(this, [this, target, why] { Q_EMIT finished(target, why); }, Qt::QueuedConnection);
		return false;
	};
	telemetry::recording::HistoryTable table;
	QString problem;
	if (!TelemetryRecorder::place(this->file(), table.folder, table.file, problem))
		return refuse(problem.isEmpty() ? tr("There is no recording here.") : problem);
	if (!QFileInfo(QDir(table.folder).filePath(table.file)).isFile())
		return refuse(tr("There is no file %1.").arg(filePath()));
	table.target = target;
	for (const auto& path : paths)
		table.columns.push_back({path});
	bool good = true;
	const auto utcNs = [&good](const QVariant& time) -> qint64 {
		if (!time.isValid() || time.isNull())
			return 0;
		if (const auto date = time.toDateTime(); time.typeId() == QMetaType::QDateTime && date.isValid())
			return date.toMSecsSinceEpoch() * 1'000'000;
		const auto ms = time.toDouble(&good);
		good = good && ms >= 0 && ms < 9e12;
		return good ? qint64(ms * 1000) * 1000 : 0;
	};
	table.fromUtcNs = utcNs(from);
	table.throughUtcNs = good ? utcNs(to) : 0;
	if (!good || (table.throughUtcNs && table.throughUtcNs < table.fromUtcNs))
		return refuse(tr("The times are a Date or milliseconds since 1970, the earlier one first."));
	table.everyRun = table.fromUtcNs || table.throughUtcNs;
	if (const auto why = saver_.begin(std::move(table)); !why.isEmpty())
		return refuse(why);
	return true;
}

void TelemetryHistory::cancelSaving()
{
	saver_.cancel();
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
	setProgramWords();
	again_.setSingleShot(true);
	again_.setInterval(500);
	connect(&again_, &QTimer::timeout, this, &TelemetryHistoryTraces::later);
	others_.setInterval(5000);
	connect(&others_, &QTimer::timeout, this, &TelemetryHistoryTraces::lookAtFile);
	others_.start();
	connect(this, &RecordedTraces::runsChanged, this, &TelemetryHistoryTraces::drawDeclared);
	// Another program's run is followed as one's own, from when it is seen until it has ended; one that
	// begins is shown where the newest was shown, unless somebody chose that.
	connect(this, &RecordedTraces::runsChanged, this, [this] {
		if (!history_ || history_->recorder())
			return;
		setLiveRunId(runElsewhere());
		const auto key = runs().value(0).toMap().value(QStringLiteral("key")).toString();
		const auto before = std::exchange(newest_, key);
		if (key == before || before.isEmpty() || picked_ || allRuns() || run().value(QStringLiteral("key")).toString() != before)
			return;
		(void)selectRun(0);
		picked_ = false; // followed, not chosen
	});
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
				connect(now, &TelemetryRecorder::problemChanged, this, &TelemetryHistoryTraces::later, Qt::UniqueConnection);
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
		    // The file has only the ID of a run's device; the one that is there says its name too.
		    auto* recorder = history_ ? history_->recorder() : nullptr;
		    if (auto* session = recorder ? recorder->session() : nullptr) {
			    meet(deviceHere(*session->connection()));
			    // And another one from the moment on in which it has that.
			    connect(session, &TelemetrySession::deviceChanged, this, &TelemetryHistoryTraces::later, Qt::UniqueConnection);
		    }
		    look();
	    },
	    Qt::QueuedConnection);
}

// A file that comes, a run that another program begins in it, one that was caught half made. While
// a run of another program is followed it is read twice a second as it is.
void TelemetryHistoryTraces::lookAtFile()
{
	if (!complete_ || !history_ || history_->recorder())
		return;
	if (missing_) {
		later();
		return;
	}
	if (!hasDatabase() || busy() || writing())
		return;
	QString now;
	for (const auto* end : {"", "-wal"}) {
		const QFileInfo part(databasePath() + QLatin1String(end));
		now += QStringLiteral("%1 %2 ").arg(part.size()).arg(part.lastModified().toMSecsSinceEpoch());
	}
	if (std::exchange(fileSeen_, now) != now)
		refresh();
}

void TelemetryHistoryTraces::setMissing(bool missing)
{
	// Told from a turn of its own, as all of this class are: who hears it may take this away.
	if (std::exchange(missing_, missing) != missing)
		QMetaObject::invokeMethod(this, &TelemetryHistoryTraces::missingChanged, Qt::QueuedConnection);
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
	setOpenRun(history_ ? history_->open() : QString{}, history_ && history_->recorder() ? history_->recorder()->stopReason() : QString{});
	setLiveRunId(writing || (history_ && history_->recorder()) ? run : runElsewhere());
	QString folder, name, problem;
	const auto file = history_ ? history_->file() : QString{};
	if (!TelemetryRecorder::place(file, folder, name, problem)) {
		setMissing(false);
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
	// Nothing is recorded yet: the recorder says when there is. Without one it is a name that is
	// wrong or a file to come, looked for again.
	const bool there = QFileInfo(path).isFile();
	setMissing(!there && !history_->recorder());
	if (!there)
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
