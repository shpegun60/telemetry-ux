/*
 * @file TelemetryRecorder.cpp
 * @brief The session's readings into a recording, thinned to the recorder's own pace.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "TelemetryRecorder.hpp"
#include "RecordedValues.hpp"
#include "RecordingStop.hpp"
#include <Telemetry/Recording/LocalPath.hpp>
#include <Telemetry/Recording/RecordingPace.hpp>
#include <Telemetry/TelemetryLog.hpp>
#include <Telemetry/Telling.hpp>
#include <Telemetry/UX/ValueReader.hpp>
#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QLocale>
#include <QtCore/QStandardPaths>
#include <QtCore/QUrl>
#include <QtCore/QUuid>
#include <QtCore/QtEndian>
#include <algorithm>
#include <deque>
#include <utility>

namespace telemetry::ux {
using namespace telemetry::recording;

namespace {
// The reads kept until the file takes them, up to 32 values and about 1 KiB each: the longest
// list of values four times over.
constexpr qsizetype mostHeld = 1024;
} // namespace

// What the device now connected gives, and the file it goes to. A run is one
// device's: the connection back, or other paths, is another session of it.
class TelemetryRecorder::Client final : public ReadingClient {
public:
	explicit Client(TelemetryRecorder& owner) : owner_(owner)
	{}

	QStringList wantedPaths() const override
	{
		return owner_.paths_;
	}

	int wantedInterval() const override
	{
		return owner_.interval_;
	}

	void placed(const QList<PathValue>& placed) override
	{
		forget();
		since_ = WatchTimestamp::now();
		const auto storage = owner_.session() ? owner_.session()->connection()->storage() : nullptr;
		if (storage && storage->schema.valid()) {
			RecordedValues values(*storage);
			// In the order they were named, which is the file's.
			for (const auto& each : placed)
				if (const auto value = values.describe(each.key(), each.path)) {
					fields_.append(value->field);
					types_.insert(each.key(), value->type);
				}
			fingerprint_ = storage->schema.fingerprint();
			native_ = storage->inspector.session();
			admission_ = storage->schema.generation();
		}
		owner_.later();
	}

	void arrived(const WatchFrame& frame) override
	{
		// A reading may be answered in one turn and arrive in the next: none of a
		// time before its run began is in it.
		if ((!holds_ && !writes()) || (begun_ && frame.completed.monotonicNs < origin_))
			return;
		auto out = recordedFrame(frame, 0);
		// Others on this session may have it read more often: each value is kept
		// at this one's pace, a little early rather than skipped. One that was late, for the line was
		// taken, does not put off the next.
		const qint64 pace = std::max<qint64>(1, owner_.interval_) * 1'000'000;
		quint8 count = 0;
		for (std::size_t i = 0; i < out.count; ++i) {
			const auto series = out.rows[i].field;
			const auto type = types_.constFind(series);
			if (type == types_.cend())
				continue;
			const auto& given = frame.rows[i].value.type;
			const bool same = !out.rows[i].width || (given.typeId == type->typeId && given.width == type->width && given.scalar == type->scalar);
			const auto due = due_.value(series, asked_);
			if (!same || out.completedNs < due - pace / 10)
				continue;
			due_.insert(series, due + pace * (std::max<qint64>(0, out.completedNs - due) / pace + 1));
			out.rows[count++] = out.rows[i];
		}
		if (!count)
			return pace_.alsoCame(out, owner_.store_.sleptNs());
		std::fill(out.rows.begin() + count, out.rows.end(), RecordedRow{});
		out.count = count;
		if (out.startedNs > out.completedNs)
			out.startedNs = out.completedNs;
		if (!begun_ && frame.completed.monotonicNs < since_.monotonicNs)
			since_ = frame.completed;
		// The oldest goes first: the gap before this session is longer by it.
		if (held_.size() == mostHeld)
			held_.removeFirst();
		held_.append({out, pace_.silentBefore(out, owner_.store_.sleptNs(), frame.periodMs < 0 ? -1 : std::max(owner_.interval_, frame.periodMs))});
		write();
	}

	// Whether what is read and has no place in the file yet is kept for it: while it is not
	// known yet whose it is, and while the file is being opened or the run before is ending.
	void hold(bool holds)
	{
		if (holds && !holds_)
			since_ = WatchTimestamp::now();
		holds_ = holds;
		if (!holds)
			held_.clear();
	}

	// What was read goes into the file, in the order it came.
	void write()
	{
		if (!writes())
			return;
		auto held = std::exchange(held_, {});
		for (auto& [out, silence] : held) {
			// The same values go on after it, in a session of their own: the time between is a break with its reason.
			if (silence && std::exchange(readings_, 0)) {
				RecordedSession next;
				next.key = session_ + 1;
				next.nativeSession = QString::number(native_);
				next.admission = QString::number(admission_);
				next.fingerprint.resize(8);
				qToLittleEndian<quint64>(fingerprint_, next.fingerprint.data());
				next.reason = QStringLiteral("silence");
				next.monotonicNs = out.completedNs;
				next.utcMs = startedUtcMs_ + (out.completedNs + owner_.store_.sleptNs() - origin_) / 1'000'000;
				next.fields = fields_;
				if (owner_.store_.beginSession(std::move(next)))
					++session_;
			}
			++readings_;
			out.session = session_;
			out.sequence = ++sequence_;
			const auto taken = owner_.store_.submit(out);
			waits_.emplace_back(sequence_, startedUtcMs_ + (out.completedNs + owner_.store_.sleptNs() - origin_) / 1'000'000);
			if (taken == RecordingStore::Submission::Refused)
				return owner_.end(QStringLiteral("stopped:disk"), tr("a read could not be recorded"), {});
			if (taken == RecordingStore::Submission::RetainedAtCapacity || !owner_.store_.hasCapacity()) {
				const auto slow = RecordingStop::slow();
				return owner_.end(slow.kind, slow.words, slow.advice);
			}
		}
	}

	// The time of the last reading that is in the file, 0 without one.
	double savedThrough(qint64 committed)
	{
		for (; !waits_.empty() && waits_.front().first <= committed; waits_.pop_front())
			savedThrough_ = waits_.front().second;
		return double(savedThrough_);
	}
	// The run is in the file, so that it can go on after a stop.
	void written()
	{
		written_ = true;
	}
	[[nodiscard]] bool isWritten() const
	{
		return written_;
	}
	// Other values are named: the next session is for them.
	void listed()
	{
		listed_ = begun_;
	}

	// Into the file: a new run, or a session more of the one being written. It
	// began when its values were asked for, not now: some may be read already.
	bool begin(const QString& folder, const QString& name)
	{
		RecordedSession session;
		const bool sameConnection = std::exchange(recordedNative_, native_) == native_;
		session.nativeSession = QString::number(native_);
		session.admission = QString::number(admission_);
		session.fingerprint.resize(8);
		qToLittleEndian<quint64>(fingerprint_, session.fingerprint.data());
		session.utcMs = since_.utcMs;
		session.monotonicNs = since_.monotonicNs;
		session.fields = fields_;
		readings_ = 0;
		if (owner_.store_.progress().state == RecordingStore::State::Recording) {
			session.key = session_ + 1;
			// Others may have been chosen while the device was away: it is the connection all the same.
			session.reason = std::exchange(listed_, false) && sameConnection ? QStringLiteral("values") : QStringLiteral("connection");
			if (!owner_.store_.beginSession(std::move(session)))
				return false;
			++session_;
			return begun_ = true;
		}
		listed_ = false;
		// After a stop the same run goes on: what came before stays with it, and the hole
		// between has its reason in the file. Not where that was moved away to make room.
		const bool goesOn = !owner_.stop_.kind.isEmpty() && written_ && same(folder, name) && QFileInfo::exists(QDir(folder).filePath(name));
		owner_.savedBefore_ = goesOn ? owner_.savedBefore_ + double(owner_.store_.progress().committed) : 0;
		if (goesOn) {
			session.key = ++session_;
			session.reason = owner_.stop_.kind;
		} else {
			session.key = session_ = 1;
			sequence_ = savedThrough_ = 0;
			written_ = false;
			startedUtcMs_ = since_.utcMs;
			origin_ = since_.monotonicNs;
			owner_.runId_ = QUuid::createUuid().toString(QUuid::WithoutBraces);
		}
		waits_.clear();
		RecordingContext context;
		context.folder = folder;
		context.file = name;
		context.runId = owner_.runId_;
		context.sourceId = device_.isEmpty() ? QStringLiteral("connection-%1").arg(context.runId) : device_;
		context.sourceConfidence = device_.isEmpty() ? QStringLiteral("connection-local") : QStringLiteral("device");
		context.startedUtcMs = startedUtcMs_;
		context.monotonicOriginNs = origin_;
		context.initialSession = std::move(session);
		recorded_ = now(folder, name);
		return begun_ = owner_.store_.start(std::move(context));
	}

	// Its values are known, and so is who it is: the device says its name a
	// moment after it connects, and a run is one device's. A connection that
	// has ended has no name any more, while its values are here until the
	// session's reader has looked: it is not a device without a name.
	[[nodiscard]] bool ready()
	{
		using Identity = integration::qt::ConnectionSession::IdentityState;
		if (fields_.isEmpty() || !owner_.session())
			return false;
		const auto& connection = *owner_.session()->connection();
		const auto storage = connection.storage();
		if (!storage || storage->inspector.session() != native_)
			return false;
		const auto state = connection.identityState();
		if (state == Identity::Reading)
			return false;
		device_ = state == Identity::Known ? connection.deviceId() : QString{};
		// A connection the program opened itself: nobody has said where to, so it is the same place as itself and no other.
		address_ = owner_.session()->place();
		if (address_.isEmpty())
			address_ = QStringLiteral("connection %1").arg(native_);
		return true;
	}
	[[nodiscard]] bool begun() const
	{
		return begun_;
	}
	[[nodiscard]] qint64 session() const
	{
		return session_;
	}
	// What was due by another pace is not any more.
	void paceIsNew()
	{
		due_.clear();
		asked_ = WatchTimestamp::now().monotonicNs;
	}
	// Until the reader says what the device has.
	void forget()
	{
		types_.clear();
		paceIsNew();
		pace_.forget();
		fields_.clear();
		held_.clear();
		begun_ = false;
	}
	// The run has ended, or is ending: what comes next is another.
	void over()
	{
		if (std::exchange(begun_, false) && held_.isEmpty())
			since_ = WatchTimestamp::now();
	}
	// What is being written is of this device and to this file.
	[[nodiscard]] bool same(const QString& folder, const QString& name) const
	{
		return recorded_ == now(folder, name);
	}
	[[nodiscard]] bool sameFile(const QString& folder, const QString& name) const
	{
		return recorded_.folder == folder && recorded_.name == name;
	}

private:
	[[nodiscard]] bool writes() const
	{
		return begun_ && owner_.store_.progress().state == RecordingStore::State::Recording;
	}
	// A device is known by its ID, wherever it is. One that says none is taken for the same at the same
	// address, for else all before a break would be gone from the plot; whoever shows the run says that
	// it may be another (HistoryRun::maybeAnother).
	struct Run {
		QString device, address;
		quint64 fingerprint = 0;
		QString folder, name;
		bool operator==(const Run& other) const = default;
	};
	[[nodiscard]] Run now(const QString& folder, const QString& name) const
	{
		return {device_, device_.isEmpty() ? address_ : QString{}, fingerprint_, folder, name};
	}
	TelemetryRecorder& owner_;
	QVector<RecordedField> fields_;
	QHash<quint64, WatchValueType> types_;
	// When each is to be kept next; and since when it is read, which the first is due by.
	QHash<quint64, qint64> due_;
	qint64 asked_ = 0;
	// Read and not in the file yet, without their session and number; and whether nothing came for long before it.
	struct Held {
		RecordedFrame frame;
		bool silence = false;
	};
	QList<Held> held_;
	RecordingPace pace_;
	// Since when what is read is of the session being written, or of the next.
	WatchTimestamp since_;
	// When the run began.
	qint64 origin_ = 0;
	QString device_, address_;
	quint64 fingerprint_ = 0, admission_ = 0;
	quint32 native_ = 0, recordedNative_ = 0; // of the values asked for now, and of the session begun last
	Run recorded_;
	qint64 session_ = 0, sequence_ = 0, startedUtcMs_ = 0;
	qint64 readings_ = 0; // given to the store in this session
	// What was given to the store and is not in the file yet, by its number: when it was read.
	std::deque<std::pair<qint64, qint64>> waits_;
	qint64 savedThrough_ = 0;
	bool begun_ = false, holds_ = false, written_ = false, listed_ = false;
};

TelemetryRecorder::TelemetryRecorder(QObject* parent) : SessionElement(parent), client_(std::make_unique<Client>(*this))
{
	connect(&store_, &RecordingStore::changed, this, &TelemetryRecorder::later);
	connect(&store_, &RecordingStore::finished, this, &TelemetryRecorder::later);
	retry_.setSingleShot(true);
	retry_.setInterval(RecordingStop::retryMs);
	connect(&retry_, &QTimer::timeout, this, &TelemetryRecorder::later);
}

TelemetryRecorder::~TelemetryRecorder()
{
	if (reader_)
		reader_->remove(*client_);
	goesWell();
	// The store saves what it has taken as it goes.
	disconnect(&store_, nullptr, this, nullptr);
}

bool TelemetryRecorder::place(const QString& file, QString& folder, QString& name, QString& problem)
{
	folder.clear();
	name.clear();
	problem.clear();
	const auto path = file.startsWith(QStringLiteral("file:")) ? QUrl(file).toLocalFile() : file;
	if (path.isEmpty()) {
		problem = tr("file names no recording.");
		return false;
	}
	const QFileInfo whole(path);
	const bool own = !whole.isAbsolute();
	auto in = own ? QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) : whole.absolutePath();
	if (own && !QDir().mkpath(in)) {
		problem = tr("The program's data folder %1 cannot be made.").arg(QDir::toNativeSeparators(in));
		return false;
	}
	const auto canonical = QFileInfo(in).canonicalFilePath();
	if (canonical.isEmpty()) {
		problem = tr("There is no folder %1.").arg(QDir::toNativeSeparators(in));
		return false;
	}
	const auto within = own ? path : whole.fileName();
	if (!databaseName(within)) {
		problem = tr("%1 is no name for a recording: it ends in .sqlite and stays in its folder.").arg(file);
		return false;
	}
	folder = canonical;
	name = within;
	return true;
}

void TelemetryRecorder::later()
{
	if (std::exchange(queued_, true))
		return;
	QTimer::singleShot(0, this, [this] {
		queued_ = false;
		look();
	});
}

// What is wished against what is being written.
void TelemetryRecorder::look()
{
	using Is = RecordingStore::State;
	const auto progress = store_.progress();
	const bool wished = complete_ && active_ && session() && !paths_.isEmpty();
	// Read for only while it is wished.
	if (reader_ && reading_ != wished) {
		reading_ = wished;
		// What the device had before is not what it has when asked again.
		client_->forget();
		if (wished)
			reader_->add(*client_);
		else
			reader_->remove(*client_);
	}
	QString folder, name, problem;
	const bool placed = !wished || place(file_, folder, name, problem);
	const bool writes = progress.state == Is::Starting || progress.state == Is::Recording;
	if (progress.state == Is::Failed && client_->begun()) {
		// Tried again after a while, its words kept until it records.
		client_->over();
		retry_.start();
		const auto why = RecordingStop::of(progress, filePath(), client_->isWritten());
		Stop stop{why.kind, why.words, why.advice};
		if (stop.kind.isEmpty())
			said_ = progress.error.isEmpty() ? tr("The recording failed.") : progress.error;
		else
			stopped(std::move(stop), progress.error);
	}
	(void)client_->savedThrough(progress.lastCommitted);
	const auto stop = [this, writes](const QString& reason) {
		if (!writes)
			return;
		client_->over();
		(void)store_.stop(reason);
	};
	client_->hold(wished && placed && !retry_.isActive());
	if (!wished) {
		goesWell();
		retry_.stop();
		stop(QStringLiteral("stopped"));
	} else if (!placed) {
		stop(QStringLiteral("another file"));
	} else if (writes && !client_->sameFile(folder, name)) {
		stop(QStringLiteral("another file"));
	} else if (!client_->begun() && client_->ready()) {
		// Asked once of each connection and each list of values: what is
		// being recorded is of the device it was begun with.
		if (writes && !client_->same(folder, name)) {
			stop(QStringLiteral("another device"));
		} else if (progress.state != Is::Starting && progress.state != Is::Draining && !retry_.isActive() &&
		           !client_->begin(folder, name)) {
			said_ = tr("The recording could not be begun.");
			retry_.start();
			client_->hold(false);
		}
	}
	client_->write();
	if (progress.state == Is::Recording && client_->begun()) {
		client_->written();
		goesWell();
	}
	deviceProblem_ = problem;
	QStringList refused;
	deviceStatus_ = !wished ? Status::Idle : placed ? Status::Waiting : Status::Failed;
	if (problem.isEmpty() && wished && !session()->connected()) {
		deviceProblem_ = absence();
		deviceStatus_ = Status::NoDevice;
	} else if (problem.isEmpty() && wished) {
		for (const auto& path : std::as_const(paths_))
			if (const auto why = reader_ ? reader_->refusal(path) : QString{}; !why.isEmpty()) {
				if (deviceProblem_.isEmpty())
					deviceProblem_ = why;
				refused.append(path);
			}
		if (!deviceProblem_.isEmpty())
			deviceStatus_ = Status::NoSuchPath;
	}
	lacks(refused);
	tell();
}

// It cannot go on with what it took: what was taken is saved.
void TelemetryRecorder::end(const QString& kind, const QString& reason, const QString& advice)
{
	client_->over();
	(void)store_.stop(reason);
	stopped({kind, reason, advice}, {});
	retry_.start();
	later();
}

void TelemetryRecorder::stopped(Stop stop, const QString& own)
{
	// Tried again in vain it is the same stop still, though another thing may be in the way by now.
	const auto through = client_->savedThrough(store_.progress().lastCommitted);
	stop.sinceUtcMs = stop_.kind.isEmpty() ? (through > 0 ? through : double(QDateTime::currentMSecsSinceEpoch())) : stop_.sinceUtcMs;
	stop_ = std::move(stop);
	said_ = stop_.words.left(1).toUpper() + stop_.words.mid(1) + QLatin1Char('.');
	raisedIn_ = session() ? session()->log() : nullptr;
	if (!raisedIn_)
		return;
	// A problem of the program for as long as it lasts, whether anything on the screen shows the recording or not.
	const auto since = QDateTime::fromMSecsSinceEpoch(qint64(stop_.sinceUtcMs));
	const auto when = since.date() == QDate::currentDate() ? since.toString(QStringLiteral("HH:mm")) : QLocale().toString(since, QStringLiteral("d MMM HH:mm"));
	raisedIn_->problems()->raise(problemKey(), int(Severity::Error), tr("Recording"), tr("Not recording since %1: %2").arg(when, stop_.words), {},
	                                    own.isEmpty() ? QStringList{} : QStringList{own});
}

// It records, or nobody asks it to: nothing is in its way.
void TelemetryRecorder::goesWell()
{
	said_.clear();
	if (stop_.kind.isEmpty())
		return;
	stop_ = {};
	if (raisedIn_)
		raisedIn_->problems()->resolve(problemKey());
	raisedIn_.clear();
}

QString TelemetryRecorder::problemKey() const
{
	return QStringLiteral("recording.%1").arg(quintptr(this), 0, 16);
}

void TelemetryRecorder::tell()
{
	const auto progress = store_.progress();
	State now;
	now.recording = progress.state == RecordingStore::State::Recording && client_->begun();
	now.saved = savedBefore_ + double(progress.committed);
	now.stoppedUtcMs = stop_.sinceUtcMs;
	now.runId = runId_;
	now.problem = !active_ ? QString{} : !said_.isEmpty() ? said_ : deviceProblem_;
	now.status = !active_                                             ? Status::Idle
	             : !said_.isEmpty()                                   ? Status::Failed
	             : now.recording && deviceStatus_ == Status::Waiting ? Status::Ok
	                                                                  : deviceStatus_;
	const State was = std::exchange(state_, now);
	const Telling say(*this);
	if (!active_ || now.recording)
		wants(active_);
	say(&TelemetryRecorder::runIdChanged, was.runId != now.runId);
	say(&TelemetryRecorder::recordingChanged, was.recording != now.recording);
	say(&TelemetryRecorder::savedChanged, was.saved != now.saved);
	say(&TelemetryRecorder::problemChanged, was.problem != now.problem || was.stoppedUtcMs != now.stoppedUtcMs);
	say(&TelemetryRecorder::statusChanged, was.status != now.status);
}

void TelemetryRecorder::moved()
{
	if (reader_ && reading_)
		reader_->remove(*client_);
	reading_ = false;
	reader_ = session() ? session()->reader() : nullptr;
	if (session()) {
		connect(session(), &TelemetrySession::stateChanged, this, &TelemetryRecorder::later);
		connect(session(), &TelemetrySession::deviceChanged, this, &TelemetryRecorder::later);
	}
	client_->forget();
	later();
}

void TelemetryRecorder::lost()
{
	moved();
}

QString TelemetryRecorder::file() const
{
	return file_;
}

void TelemetryRecorder::setFile(const QString& file)
{
	if (file_ == file)
		return;
	file_ = file;
	// What stopped the other file is nothing of this one.
	goesWell();
	retry_.stop();
	later();
	Q_EMIT fileChanged();
}

QString TelemetryRecorder::filePath() const
{
	QString folder, name, problem;
	return place(file_, folder, name, problem) ? QDir(folder).filePath(name) : QString{};
}

QStringList TelemetryRecorder::paths() const
{
	return paths_;
}

void TelemetryRecorder::setPaths(const QStringList& paths)
{
	if (paths_ == paths)
		return;
	paths_ = paths;
	client_->listed();
	if (reader_)
		reader_->later();
	later();
	Q_EMIT pathsChanged();
}

int TelemetryRecorder::interval() const
{
	return interval_;
}

void TelemetryRecorder::setInterval(int milliseconds)
{
	milliseconds = std::max(1, milliseconds);
	if (interval_ == milliseconds)
		return;
	interval_ = milliseconds;
	client_->paceIsNew();
	if (reader_)
		reader_->later();
	Q_EMIT intervalChanged();
}

bool TelemetryRecorder::active() const
{
	return active_;
}

void TelemetryRecorder::setActive(bool active)
{
	if (active_ == active)
		return;
	active_ = active;
	later();
	Q_EMIT activeChanged();
}

bool TelemetryRecorder::recording() const
{
	return state_.recording;
}

qint64 TelemetryRecorder::sessionOfRun() const
{
	return client_->session();
}

QString TelemetryRecorder::openRun() const
{
	const auto state = store_.progress().state;
	// Stopped by itself it is tried again, and the same run goes on.
	return state == RecordingStore::State::Starting || state == RecordingStore::State::Recording || (!stop_.kind.isEmpty() && client_->isWritten())
	           ? runId_
	           : QString{};
}

QString TelemetryRecorder::writtenRun() const
{
	const auto progress = store_.progress();
	const bool on = progress.state == RecordingStore::State::Draining ||
	                (progress.state == RecordingStore::State::Recording && progress.accepted > progress.committed);
	return state_.recording || on ? runId_ : QString{};
}

double TelemetryRecorder::saved() const
{
	return state_.saved;
}

QString TelemetryRecorder::runId() const
{
	return state_.runId;
}

QString TelemetryRecorder::problem() const
{
	return state_.problem;
}

double TelemetryRecorder::stoppedUtcMs() const
{
	return state_.stoppedUtcMs;
}

QString TelemetryRecorder::stopReason() const
{
	return stop_.words;
}

QString TelemetryRecorder::stopAdvice() const
{
	return stop_.advice;
}

Status TelemetryRecorder::status() const
{
	return state_.status;
}

void TelemetryRecorder::classBegin()
{
	complete_ = false;
}

void TelemetryRecorder::componentComplete()
{
	complete_ = true;
	later();
}

} // namespace telemetry::ux
