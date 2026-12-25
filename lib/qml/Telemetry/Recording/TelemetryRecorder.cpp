/*
 * @file TelemetryRecorder.cpp
 * @brief The session's readings into a recording, thinned to the recorder's own pace.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "TelemetryRecorder.hpp"
#include "RecordedValues.hpp"
#include <Telemetry/Recording/LocalPath.hpp>
#include <Telemetry/Telling.hpp>
#include <Telemetry/UX/ValueReader.hpp>
#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QStandardPaths>
#include <QtCore/QUrl>
#include <QtCore/QUuid>
#include <QtCore/QtEndian>
#include <algorithm>
#include <utility>

namespace telemetry::ux {
using namespace telemetry::recording;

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
		if (!begun_ || owner_.store_.progress().state != RecordingStore::State::Recording)
			return;
		auto out = recordedFrame(frame, session_);
		// Others on this session may have it read more often: each value is kept
		// at this one's pace, a little early rather than skipped.
		const qint64 pace = qint64(owner_.interval_) * 900'000;
		quint8 count = 0;
		for (std::size_t i = 0; i < out.count; ++i) {
			const auto series = out.rows[i].field;
			const auto type = types_.constFind(series);
			if (type == types_.cend())
				continue;
			const auto& given = frame.rows[i].value.type;
			const bool same = !out.rows[i].width || (given.typeId == type->typeId && given.width == type->width && given.scalar == type->scalar);
			const auto last = kept_.constFind(series);
			if (!same || (last != kept_.cend() && out.completedNs - *last < pace))
				continue;
			kept_.insert(series, out.completedNs);
			out.rows[count++] = out.rows[i];
		}
		if (!count)
			return;
		std::fill(out.rows.begin() + count, out.rows.end(), RecordedRow{});
		out.count = count;
		out.sequence = ++sequence_;
		if (out.startedNs > out.completedNs)
			out.startedNs = out.completedNs;
		const auto taken = owner_.store_.submit(out);
		if (taken == RecordingStore::Submission::Refused)
			owner_.end(tr("A read could not be recorded."));
		else if (taken == RecordingStore::Submission::RetainedAtCapacity || !owner_.store_.hasCapacity())
			owner_.end(tr("The disk does not keep up with the recording."));
	}

	// Into the file: a new run, or a session more of the one being written.
	bool begin(const QString& folder, const QString& name)
	{
		const auto now = WatchTimestamp::now();
		RecordedSession session;
		session.nativeSession = QString::number(native_);
		session.admission = QString::number(admission_);
		session.fingerprint.resize(8);
		qToLittleEndian<quint64>(fingerprint_, session.fingerprint.data());
		session.utcMs = now.utcMs;
		session.monotonicNs = now.monotonicNs;
		session.fields = fields_;
		if (owner_.store_.progress().state == RecordingStore::State::Recording) {
			session.key = session_ + 1;
			session.reason = QStringLiteral("connection");
			if (!owner_.store_.beginSession(std::move(session)))
				return false;
			++session_;
			return begun_ = true;
		}
		session.key = session_ = 1;
		sequence_ = 0;
		RecordingContext context;
		context.folder = folder;
		context.file = name;
		context.runId = owner_.runId_ = QUuid::createUuid().toString(QUuid::WithoutBraces);
		context.sourceId = device_.isEmpty() ? QStringLiteral("connection-%1").arg(context.runId) : device_;
		context.sourceConfidence = device_.isEmpty() ? QStringLiteral("connection-local") : QStringLiteral("device");
		context.startedUtcMs = now.utcMs;
		context.monotonicOriginNs = now.monotonicNs;
		context.initialSession = std::move(session);
		recorded_ = {device_, fingerprint_, folder, name};
		return begun_ = owner_.store_.start(std::move(context));
	}

	// Its values are known, and so is who it is: the device says its name a
	// moment after it connects, and a run is one device's.
	[[nodiscard]] bool ready()
	{
		using Identity = integration::qt::ConnectionSession::IdentityState;
		if (fields_.isEmpty() || !owner_.session())
			return false;
		const auto& connection = *owner_.session()->connection();
		const auto state = connection.identityState();
		if (state == Identity::Reading)
			return false;
		device_ = state == Identity::Known ? connection.deviceId() : QString{};
		return true;
	}
	[[nodiscard]] bool begun() const
	{
		return begun_;
	}
	// Until the reader says what the device has.
	void forget()
	{
		types_.clear();
		kept_.clear();
		fields_.clear();
		begun_ = false;
	}
	// The run has ended, or is ending: what comes next is another.
	void over()
	{
		begun_ = false;
	}
	// What is being written is of this device and to this file.
	[[nodiscard]] bool same(const QString& folder, const QString& name) const
	{
		return recorded_ == Run{device_, fingerprint_, folder, name};
	}
	[[nodiscard]] bool sameFile(const QString& folder, const QString& name) const
	{
		return recorded_.folder == folder && recorded_.name == name;
	}

private:
	struct Run {
		QString device;
		quint64 fingerprint = 0;
		QString folder, name;
		bool operator==(const Run& other) const = default;
	};
	TelemetryRecorder& owner_;
	QVector<RecordedField> fields_;
	QHash<quint64, WatchValueType> types_;
	QHash<quint64, qint64> kept_;
	QString device_;
	quint64 fingerprint_ = 0, admission_ = 0;
	quint32 native_ = 0;
	Run recorded_;
	qint64 session_ = 0, sequence_ = 0;
	bool begun_ = false;
};

TelemetryRecorder::TelemetryRecorder(QObject* parent) : SessionElement(parent), client_(std::make_unique<Client>(*this))
{
	connect(&store_, &RecordingStore::changed, this, &TelemetryRecorder::later);
	connect(&store_, &RecordingStore::finished, this, &TelemetryRecorder::later);
	retry_.setSingleShot(true);
	retry_.setInterval(10000);
	connect(&retry_, &QTimer::timeout, this, &TelemetryRecorder::later);
}

TelemetryRecorder::~TelemetryRecorder()
{
	if (reader_)
		reader_->remove(*client_);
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
		said_ = progress.error.isEmpty() ? tr("The recording failed.") : progress.error;
		client_->over();
		retry_.start();
	}
	const auto stop = [this, writes](const QString& reason) {
		if (!writes)
			return;
		client_->over();
		(void)store_.stop(reason);
	};
	if (!wished) {
		said_.clear();
		retry_.stop();
		stop(QStringLiteral("stopped"));
	} else if (!placed) {
		stop(QStringLiteral("another file"));
	} else if (writes && !client_->sameFile(folder, name)) {
		stop(QStringLiteral("another file"));
	} else if (writes && client_->ready() && !client_->same(folder, name)) {
		stop(QStringLiteral("another device"));
	} else if (client_->ready() && !client_->begun() && progress.state != Is::Starting && progress.state != Is::Draining &&
	           !retry_.isActive() && !client_->begin(folder, name)) {
		said_ = tr("The recording could not be begun.");
		retry_.start();
	}
	if (progress.state == Is::Recording && client_->begun())
		said_.clear();
	deviceProblem_ = problem;
	QStringList refused;
	deviceStatus_ = !wished ? Status::Idle : placed ? Status::Waiting : Status::Failed;
	if (problem.isEmpty() && wished && !session()->connected()) {
		deviceProblem_ = tr("No device is connected.");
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
void TelemetryRecorder::end(const QString& reason)
{
	said_ = reason;
	client_->over();
	(void)store_.stop(reason);
	retry_.start();
	later();
}

void TelemetryRecorder::tell()
{
	const auto progress = store_.progress();
	State now;
	now.recording = progress.state == RecordingStore::State::Recording && client_->begun();
	now.saved = double(progress.committed);
	now.runId = runId_;
	now.problem = !active_ ? QString{} : !said_.isEmpty() ? said_ : deviceProblem_;
	now.status = !active_                                             ? Status::Idle
	             : !said_.isEmpty()                                   ? Status::Failed
	             : now.recording && deviceStatus_ == Status::Waiting ? Status::Ok
	                                                                  : deviceStatus_;
	const State was = std::exchange(state_, now);
	const Telling say(*this);
	say(&TelemetryRecorder::runIdChanged, was.runId != now.runId);
	say(&TelemetryRecorder::recordingChanged, was.recording != now.recording);
	say(&TelemetryRecorder::savedChanged, was.saved != now.saved);
	say(&TelemetryRecorder::problemChanged, was.problem != now.problem);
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
	said_.clear();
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
