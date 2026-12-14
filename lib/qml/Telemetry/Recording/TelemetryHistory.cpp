#include "TelemetryHistory.hpp"
#include <Telemetry/Telling.hpp>
#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <algorithm>
#include <utility>

namespace telemetry::ux {

TelemetryHistory::TelemetryHistory(QObject* parent) : RecordedTraces(nullptr, parent)
{
	again_.setSingleShot(true);
	again_.setInterval(500);
	connect(&again_, &QTimer::timeout, this, &TelemetryHistory::later);
}

bool TelemetryHistory::has(const QString& run) const
{
	const auto all = runs();
	return std::any_of(all.cbegin(), all.cend(), [&run](const QVariant& each) { return each.toMap().value(QStringLiteral("runId")) == run; });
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
	later();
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
		connect(recorder, &TelemetryRecorder::fileChanged, this, &TelemetryHistory::later);
		connect(recorder, &TelemetryRecorder::fileChanged, this, &TelemetryHistory::fileChanged);
		connect(recorder, &TelemetryRecorder::recordingChanged, this, &TelemetryHistory::later);
		connect(recorder, &TelemetryRecorder::runIdChanged, this, &TelemetryHistory::later);
		connect(recorder, &QObject::destroyed, this, &TelemetryHistory::later);
	}
	later();
	const Telling tell(*this);
	tell(&TelemetryHistory::recorderChanged);
	tell(&TelemetryHistory::fileChanged);
}

void TelemetryHistory::classBegin()
{
	complete_ = false;
}

void TelemetryHistory::componentComplete()
{
	complete_ = true;
	later();
}

void TelemetryHistory::later()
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

void TelemetryHistory::look()
{
	if (!complete_)
		return;
	const bool writing = recorder_ && recorder_->recording();
	const auto run = writing ? recorder_->runId() : QString{};
	// The run shown is the one written before, or nothing was chosen yet: the
	// new one is shown. A person who chose another stays there.
	const bool follows = !hasDatabase() || showsLiveRun();
	setLiveRunId(run);
	QString folder, name, problem;
	if (!TelemetryRecorder::place(file(), folder, name, problem)) {
		closeDatabase();
		opened_.clear();
		return;
	}
	const auto path = QDir(folder).filePath(name);
	if (path != opened_) {
		setFolder({});
		setFolder(folder);
		opened_.clear();
	}
	// Nothing is recorded yet: the recorder says when there is.
	if (!QFileInfo(path).isFile())
		return;
	const bool waits = writing && awaited_ == run;
	if (opened_.isEmpty() || (writing && follows && !waits) || (waits && !has(run) && !busy())) {
		opened_ = path;
		awaited_ = run;
		(void)open(name, run);
	}
	if (awaited_ != run || has(run))
		awaited_.clear();
	if (!awaited_.isEmpty())
		again_.start();
}

} // namespace telemetry::ux
