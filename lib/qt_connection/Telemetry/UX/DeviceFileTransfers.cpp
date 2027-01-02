/*
 * @file DeviceFileTransfers.cpp
 * @brief The device's files read and written back: one at a time, with progress, never waiting on the device.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "DeviceFileTransfers.hpp"
#include <Telemetry/UX/CalledAmong.hpp>
#include "FileStatusWords.hpp"
#include <Telemetry/UX/Wording.hpp>
#include <Telemetry/UX/DiskWork.hpp>
#include <Telemetry/UX/SameDevice.hpp>
#include <Telemetry/UX/StatusWords.hpp>
#include <Telemetry/UX/DeviceBytes.hpp>
#include "DeviceFilesModel.hpp"
#include <Telemetry/UX/FileContent.hpp>
#include <integration/files/Client.hpp>
#include <integration/qt/ConnectionStorage.hpp>
#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QLocale>
#include <QtCore/QRandomGenerator>
#include <QtCore/QCryptographicHash>
#include <QtCore/QSaveFile>
#include <QtCore/QTimer>
#include <optional>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <system_error>

namespace telemetry::ux {
namespace files = integration::files;
using Session = integration::qt::ConnectionSession;

struct DeviceFileTransfers::Job {
	struct Sink {
		Job* job;

		bool operator()(client::Input piece) noexcept
		{
			++job->pieces;
			const auto bytes = static_cast<qint64>(piece.size());
			job->largest = std::max(job->largest, bytes);
			// An upload reads the device's file into memory, at most the
			// copy's size: a longer one is not the file to write.
			if (job->upload) {
				if (job->device.size() + bytes > job->local.size())
					return false;
				job->device.append(reinterpret_cast<const char*>(piece.data()), bytes);
				return true;
			}
			const QByteArrayView data(reinterpret_cast<const char*>(piece.data()), bytes);
			job->sum.addData(data);
			return job->file.write(data.data(), bytes) == bytes;
		}
	};

	using Reader = files::FileReader<Session, Sink>;
	using Writer = files::FileWriter<Session>;

	// Keeps a job whose reader still has a request in flight after the model
	// has gone; the session drains it, and this ends with it.
	class Orphan;

	QString path, localFile, result;
	// The device had another file of its name when it was asked for.
	bool twin = false;
	// The device's folder localFile is in, for the device's bytes as read.
	QString deviceFolder;
	int fileIndex = -1;
	quint64 size = 0, lastReceived = 0;
	// Never reused, unlike the job's address or its row.
	quint64 id = 0, generation = 0;
	State state = State::Waiting;
	// Read to be shown: the viewer's tab follows this job (openIn).
	QPointer<OpenFiles> viewer;
	bool opening = false, viewerTold = false;
	// Read for the viewer and shown, with nothing to add: its tab says it all,
	// so the row leaves once it has ended.
	bool leaves = false;
	QSaveFile file;
	// Of the bytes as they came: what is on the disk may be somebody's by the time it is looked at.
	QCryptographicHash sum{QCryptographicHash::Sha256};
	// What stood at localFile when the download was asked for, or its person was: that is what may be replaced.
	Place place;
	// It ended because something else stood there: Retry says that it replaces that.
	bool foundOther = false;
	std::unique_ptr<Reader> reader;
	// An upload: the copy's bytes, the device's as read, the writer. A
	// cancel is kept until the step that is running ends, so the next one
	// never starts after it.
	bool upload = false, overwrite = false, kept = false, untilRestart = false, cancelRequested = false;
	// Cancelled by the program's lock, not by a person at its row.
	bool locked = false;
	// The host keeps something first (goOnWriting), and has.
	bool waits = false, goesOn = false;
	// What was written is read back once more at this moment, for the device had said not now; and has been.
	qint64 againMs = 0;
	bool again = false;
	Step step = Step::Check;
	Outcome outcome = Outcome::None;
	QByteArray local, device;
	// Why the device did not keep what was written, when it did not.
	QString unkept;
	std::unique_ptr<Writer> writer;
	quint64 sent = 0;
	qint64 startedMs = 0, sampleMs = 0, publishedMs = -1000, dataMs = 0;
	// Of what is read, the largest piece; and how the device's file was read before it was written.
	qint64 largest = 0;
	Pace first;
	double rate = 0, shownLeft = -1;
	unsigned pieces = 0;
	int tries = 1;

	bool active() const noexcept
	{
		return state == State::Waiting || state == State::Reading || state == State::Writing;
	}

	quint64 received() const noexcept
	{
		if (upload) {
			if (step == Step::Write)
				return writer ? writer->written() : sent;
			if (reader)
				return reader->received();
			return step == Step::Save || waits ? size : sent;
		}
		return reader ? reader->received() : lastReceived;
	}

	// Its reader and writer have no request in flight.
	bool idle() const noexcept
	{
		return (!reader || reader->finished()) && (!writer || writer->finished());
	}
};

struct DeviceFileTransfers::Looking {
	// The end of the file, a little of it, which shows how long a piece would take: how large a piece is says the device, but for the last one.
	struct Probe {
		bool over = false, notNow = false;
		qint64 bytes = 0;
	};
	std::unique_ptr<Job> job = std::make_unique<Job>();
	std::function<bool()> free;
	std::function<void(const Look&)> done;
	bool pressed = false, begun = false;
	Pace before;
	std::shared_ptr<Probe> probe;
	// How much of it is asked for next.
	static constexpr qint64 firstProbe = 16;
	qint64 probes = firstProbe;
	// When it was asked for, and the last of it left, which is -1 while nothing is on its way; and how much had come before that.
	qint64 askedMs = 0, sentNs = -1, had = 0;
	// Nothing is asked before this, for the device said not now.
	qint64 restsToMs = 0;
	// How long a byte on the line takes, by the last that came.
	double byteNs = 0;
	// The shortest exchange and the longest, in bytes and in time.
	double fewBytes = 0, fewNs = 0, mostBytes = 0, mostNs = 0;
};

class DeviceFileTransfers::Job::Orphan final : public QObject {
public:
	Orphan(std::unique_ptr<Job> job, Session* session) : QObject(session), job_(std::move(job))
	{
		connect(session, &Session::progressed, this, [this] {
			check();
		});
		connect(session, &Session::stateChanged, this, [this] {
			check();
		});
	}

private:
	void check()
	{
		if (job_->idle())
			deleteLater();
	}

	std::unique_ptr<Job> job_;
};

// A direct Qt receiver may clear completed rows while they are being
// announced. Defer that clear until the whole outcome (including finished)
// has been delivered. The guard also survives deletion of the model itself.
class DeviceFileTransfers::Notification {
public:
	explicit Notification(DeviceFileTransfers* owner) : owner_(owner) { ++owner_->notificationDepth_; }
	~Notification()
	{
		if (!owner_ || --owner_->notificationDepth_ != 0)
			return;
		if (!owner_->forgetQueued_.isEmpty())
			QTimer::singleShot(0, owner_, [owner = owner_, ids = std::exchange(owner_->forgetQueued_, {})] {
				if (owner)
					owner->forget(ids);
			});
		if (owner_->clearQueued_) {
			owner_->clearQueued_ = false;
			QTimer::singleShot(0, owner_, [owner = owner_] {
				if (owner)
					owner->clearFinished();
			});
		}
	}
private:
	QPointer<DeviceFileTransfers> owner_;
};

namespace {
QByteArray fileSum(const QString& file)
{
	QFile there(file);
	QCryptographicHash sum(QCryptographicHash::Sha256);
	return there.open(QIODevice::ReadOnly) && sum.addData(&there) ? sum.result() : QByteArray{};
}

// What was read takes the place of the copy that was looked at, `looked`. Somebody may have opened that one since, and what he writes is in a file without
// a name then: so it has a second name until it was looked at once more. Where he has changed it, it gets its place back, and `changed` says so; or it keeps that
// second name, `keptAs`, where that is refused. Not to be seen is only a program that holds the file open and writes into it later still. A disk without second
// names does without.
bool putOver(QSaveFile& file, const QString& place, const QByteArray& looked, bool& changed, QString& keptAs)
{
	const auto aside = QStringLiteral("%1.%2").arg(place, QString::number(QRandomGenerator::global()->generate64(), 36));
	const std::filesystem::path there(place.toStdU16String()), kept(aside.toStdU16String());
	std::error_code none;
	std::filesystem::create_hard_link(there, kept, none);
	if (!file.commit()) {
		(void)QFile::remove(aside);
		return false;
	}
	if (none || fileSum(aside) == looked) {
		(void)QFile::remove(aside);
		return true;
	}
	std::filesystem::rename(kept, there, none);
	if (none)
		keptAs = aside;
	changed = true;
	return true;
}

// Gives a download's file up: the temporary file is removed and the file is
// closed, which cancelWriting alone does not do - an open QSaveFile refuses to
// be opened again, so a retry of the row would fail on it.
void discard(QSaveFile& file)
{
	file.cancelWriting();
	(void)file.commit();
}

// The largest piece of a file the device takes in one request (SV-1). A frame
// over its receive buffer closes the connection, and the Batch request it
// announces is that buffer less the frame's header; a file's piece comes with
// 16 bytes of its own. 1024 at most, and for a device that announces none.
std::size_t pieceBytes(const Session& session)
{
	constexpr std::size_t most = 1024;
	const auto batch = session.batchCapability();
	return batch ? (std::min)(most, batch->requestLimit + protocol::encoded::headerBytes -
	                                    ::resource::protocol::wire::writeRequestHeaderSize)
	             : most;
}

constexpr qint64 publishEveryMs = 500;
// How soon a device that says not now is asked again.
constexpr int lookAgainMs = 500;
constexpr double rateWindowSeconds = 2.0;

// Received and total in the total's unit, written once: "96 / 128 KiB", or as
// pattern words it ("%1 of %2 %3").
QString pairInUnit(quint64 received, quint64 total, const QString& pattern = QStringLiteral("%1 / %2 %3"))
{
	static const char* const units[] = {"B", "KiB", "MiB", "GiB", "TiB"};
	int unit = 0;
	double scale = 1;
	while (unit < 4 && static_cast<double>(total) >= scale * 1024) {
		scale *= 1024;
		++unit;
	}
	const auto number = [&](quint64 bytes) {
		const double value = static_cast<double>(bytes) / scale;
		return QLocale().toString(value, 'f', unit == 0 || value >= 10 ? 0 : 1);
	};
	// The total and its unit never part at a line's end.
	return QString(pattern).arg(number(received), number(total), QString::fromLatin1(units[unit]))
	    .replace(QStringLiteral(" ") + QString::fromLatin1(units[unit]), QChar(0x00A0) + QString::fromLatin1(units[unit]));
}

// In the same units as every size the panel shows: B below 1 KiB.
QString rateText(double bytesPerSecond)
{
	if (bytesPerSecond < 1024)
		return DeviceFileTransfers::tr("%1 B/s").arg(static_cast<int>(bytesPerSecond)).replace(QLatin1Char(' '), QChar(0x00A0));
	return DeviceFileTransfers::tr("%1/s").arg(
	    QLocale().formattedDataSize(static_cast<qint64>(bytesPerSecond), 0,
	                                QLocale::DataSizeIecFormat).replace(QLatin1Char(' '), QChar(0x00A0)));
}

// Two parts of a progress line, joined so a translator can reorder them.
QString joined(const QString& first, const QString& second)
{
	return DeviceFileTransfers::tr("%1 · %2", "joins two parts of a progress line").arg(first, second);
}

QString leftText(double seconds)
{
	if (seconds < 60) {
		const int rounded = std::max(5, static_cast<int>(std::ceil(seconds / 5.0)) * 5);
		return DeviceFileTransfers::tr("about %1 s left").arg(rounded);
	}
	return DeviceFileTransfers::tr("about %n min left", nullptr,
	                               static_cast<int>(std::lround(seconds / 60.0)));
}
} // namespace

DeviceFileTransfers::DeviceFileTransfers(Session* session, QObject* parent)
    : QAbstractListModel(parent), session_(session)
{
	clock_.start();
	// The session runs only when it has work: while it waits on the device it
	// publishes nothing, and the rate and "waiting for the device" would stand
	// still. Twice a publication period, so a row is never more than
	// publishEveryMs + 250 ms behind.
	live_.setInterval(250);
	lookTimer_.setSingleShot(true);
	// Another one comes half a second late after ten.
	lookTimer_.setTimerType(Qt::PreciseTimer);
	connect(&lookTimer_, &QTimer::timeout, this, &DeviceFileTransfers::lookStep);
	connect(&live_, &QTimer::timeout, this, [this] {
		if (std::any_of(jobs_.begin(), jobs_.end(), [](const auto& job) {
			    return job->state == State::Reading || job->state == State::Writing;
		    }))
			schedulePoll();
		else
			live_.stop();
	});
	if (session_) {
		// The session signals from inside its own progress pass, when it takes
		// no new request; poll on the next turn of the event loop instead.
		connect(session_, &Session::progressed, this, &DeviceFileTransfers::schedulePoll);
		connect(session_, &Session::stateChanged, this, [this] {
			if (!session_->filesSupported())
				++sessionGeneration_;
			schedulePoll();
		});
	}
}

DeviceFileTransfers::~DeviceFileTransfers()
{
	if (looking_)
		looking_->done = {};
	stopLook();
	disk::finish();
	for (auto& job : jobs_) {
		// An upload cut short past its check may have changed the device's
		// file: its record would no longer be true.
		if (job->upload && job->state == State::Writing && job->step != Step::Check)
			DeviceBytes::forget(job->localFile);
		if (job->reader)
			job->reader->cancel();
		if (job->writer)
			job->writer->cancel();
		// A reader or writer whose request is still in flight must outlive it.
		if (!job->idle() && session_)
			new Job::Orphan(std::move(job), session_);
	}
}

int DeviceFileTransfers::activeCount() const noexcept
{
	return static_cast<int>(std::count_if(jobs_.begin(), jobs_.end(), [](const auto& job) {
		return job->active();
	}));
}

QString DeviceFileTransfers::called(const Job& job) const
{
	return job.twin ? job.path : calledAmong(job.path, session_ ? session_->discoveredPaths() : QStringList{});
}

QString DeviceFileTransfers::summary() const
{
	const auto running = std::find_if(jobs_.begin(), jobs_.end(), [](const auto& job) {
		return job->state == State::Reading || job->state == State::Writing;
	});
	if (running == jobs_.end())
		return {};
	const auto& job = **running;
	const auto others = activeCount() - 1;
	const auto progress = summaryProgress();
	// Whole patterns, one per case; the device's name goes in through a single
	// arg() call, so nothing in it is ever read as a placeholder.
	if (job.upload) {
		if (progress < 0)
			return others > 0 ? tr("Writing %1 · %n more", nullptr, others).arg(called(job))
			                  : tr("Writing %1").arg(called(job));
		const auto percent = QString::number(static_cast<int>(std::floor(progress * 100)));
		return others > 0 ? tr("Writing %1 · %2 % · %n more", nullptr, others).arg(called(job), percent)
		                  : tr("Writing %1 · %2 %").arg(called(job), percent);
	}
	if (progress < 0)
		return others > 0 ? tr("Downloading %1 · %n more", nullptr, others).arg(called(job))
		                  : tr("Downloading %1").arg(called(job));
	const auto percent = QString::number(static_cast<int>(std::floor(progress * 100)));
	return others > 0 ? tr("Downloading %1 · %2 % · %n more", nullptr, others).arg(called(job), percent)
	                  : tr("Downloading %1 · %2 %").arg(called(job), percent);
}

qreal DeviceFileTransfers::summaryProgress() const
{
	for (const auto& job : jobs_) {
		if (job->state == State::Writing)
			return job->step != Step::Save && job->size > 0 && job->received() <= job->size
			           ? static_cast<qreal>(job->received()) / static_cast<qreal>(job->size)
			           : -1;
		if (job->state == State::Reading) {
			const auto received = job->received();
			return job->size > 0 && received <= job->size
			           ? static_cast<qreal>(received) / static_cast<qreal>(job->size)
			           : -1;
		}
	}
	return -1;
}

QString DeviceFileTransfers::localPathFor(const QString& folder, const QString& devicePath)
{
	// The device names its files, so its names decide nothing about where they
	// land: every segment is made a plain local name, and the result must stay
	// inside the chosen folder.
	static const QStringList reserved{
	    QStringLiteral("CON"),  QStringLiteral("PRN"),  QStringLiteral("AUX"),  QStringLiteral("NUL"),
	    QStringLiteral("COM1"), QStringLiteral("COM2"), QStringLiteral("COM3"), QStringLiteral("COM4"),
	    QStringLiteral("COM5"), QStringLiteral("COM6"), QStringLiteral("COM7"), QStringLiteral("COM8"),
	    QStringLiteral("COM9"), QStringLiteral("LPT1"), QStringLiteral("LPT2"), QStringLiteral("LPT3"),
	    QStringLiteral("LPT4"), QStringLiteral("LPT5"), QStringLiteral("LPT6"), QStringLiteral("LPT7"),
	    QStringLiteral("LPT8"), QStringLiteral("LPT9")};
	static const QString forbidden = QStringLiteral("<>:\"|?*");
	auto normalized = devicePath;
	normalized.replace(QLatin1Char('\\'), QLatin1Char('/'));
	QStringList safe;
	const auto parts = normalized.split(QLatin1Char('/'), Qt::SkipEmptyParts);
	for (auto segment : parts) {
		if (segment == QStringLiteral(".") || segment == QStringLiteral(".."))
			continue;
		for (auto& character : segment)
			if (character.unicode() < 0x20 || forbidden.contains(character))
				character = QLatin1Char('_');
		// Windows drops trailing dots and spaces, which could merge two names.
		while (segment.endsWith(QLatin1Char('.')) || segment.endsWith(QLatin1Char(' ')))
			segment.chop(1);
		if (segment.isEmpty())
			segment = QStringLiteral("_");
		if (reserved.contains(segment.section(QLatin1Char('.'), 0, 0).toUpper()))
			segment.prepend(QLatin1Char('_'));
		// The records folder is the program's own: a device's name cannot be it.
		if (safe.isEmpty() && segment.compare(DeviceBytes::folderName(), Qt::CaseInsensitive) == 0)
			segment.prepend(QLatin1Char('_'));
		safe << segment;
	}
	if (safe.isEmpty())
		safe << QStringLiteral("file");
	const QDir root(folder);
	const auto path = QDir::cleanPath(root.filePath(safe.join(QLatin1Char('/'))));
	const auto relative = root.relativeFilePath(path);
	// "..foo" is a name; only ".." itself, or a path through it, leaves the folder.
	if (relative.isEmpty() || relative == QStringLiteral("..") ||
	    relative.startsWith(QStringLiteral("../")) || QDir::isAbsolutePath(relative))
		return {};
	return path;
}

QString DeviceFileTransfers::localFileOf(const QUrl& url)
{
	return url.isLocalFile() ? url.toLocalFile() : QString{};
}

QUrl DeviceFileTransfers::urlOfLocalFile(const QString& path)
{
	return QUrl::fromLocalFile(path);
}

bool DeviceFileTransfers::makeFolder(const QString& path)
{
	return !path.isEmpty() && QDir().mkpath(path);
}

QVariantMap DeviceFileTransfers::copyState(const QString& localFile, const QString& devicePath)
{
	const auto copy = DeviceBytes::compare(localFile, devicePath);
	QVariantMap state{{QStringLiteral("exists"), copy.exists},
	                  {QStringLiteral("known"), copy.known},
	                  {QStringLiteral("differs"), copy.differs},
	                  {QStringLiteral("written"), copy.written}};
	if (copy.savedAt.isValid())
		state.insert(QStringLiteral("savedAt"), copy.savedAt);
	if (copy.readAt.isValid())
		state.insert(QStringLiteral("readAt"), copy.readAt);
	return state;
}

QString DeviceFileTransfers::devicePathOf(const QString& localFile)
{
	return DeviceBytes::devicePathOf(localFile);
}

QString DeviceFileTransfers::copyFile(const QString& from, const QString& to)
{
	if (from.isEmpty() || to.isEmpty())
		return tr("No file to save.");
	if (QFileInfo(from).canonicalFilePath() == QFileInfo(to).canonicalFilePath() && QFileInfo::exists(to))
		return {};
	QFile source(from);
	if (!source.open(QIODevice::ReadOnly))
		return tr("Could not read %1: %2").arg(QFileInfo(from).fileName(), source.errorString());
	QSaveFile target(to);
	if (!target.open(QIODevice::WriteOnly))
		return tr("Could not write %1: %2").arg(QFileInfo(to).fileName(), target.errorString());
	while (!source.atEnd()) {
		const auto piece = source.read(1024 * 1024);
		if (piece.isEmpty() && source.error() != QFileDevice::NoError)
			return tr("Could not read %1: %2").arg(QFileInfo(from).fileName(), source.errorString());
		if (target.write(piece) != piece.size())
			return tr("Could not write %1: %2").arg(QFileInfo(to).fileName(), target.errorString());
	}
	if (!target.commit())
		return tr("Could not write %1: %2").arg(QFileInfo(to).fileName(), target.errorString());
	DeviceBytes::changed();
	return {};
}

bool DeviceFileTransfers::folderHasFiles(const QString& path)
{
	return !path.isEmpty() && QDir(path).exists() && !QDir(path).isEmpty(QDir::AllEntries | QDir::NoDotAndDotDot);
}

namespace {
// The label a device's folder is named after: "<name> [<id>]", or the id alone.
QString identityLabel(const integration::qt::ConnectionSession& session)
{
	// The id is already a plain name (the wire allows nothing else); the name
	// is the device's text: one segment, cut short for the path limit.
	const auto id = session.deviceId();
	auto name = session.deviceName().simplified();
	name.replace(QLatin1Char('/'), QLatin1Char('_')).replace(QLatin1Char('\\'), QLatin1Char('_'));
	if (name.size() > 32)
		name = name.left(32).trimmed();
	return name.isEmpty() ? id : name + QStringLiteral(" [%1]").arg(id);
}
// The folders called by this device's ID, the shortest name first: one that a person has made of it, "A copy of Store [S-0001]", is called by more than the program's own.
QStringList foldersOf(const QDir& root, const QString& id)
{
	auto all = root.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
	const auto suffix = QStringLiteral(" [%1]").arg(id);
	all.removeIf([&](const QString& each) { return each.compare(id, Qt::CaseInsensitive) != 0 && !each.endsWith(suffix, Qt::CaseInsensitive); });
	std::stable_sort(all.begin(), all.end(), [](const QString& one, const QString& other) { return one.size() < other.size(); });
	return all;
}
} // namespace

QString DeviceFileTransfers::deviceFolderName() const
{
	if (!session_ || session_->identityState() != integration::qt::ConnectionSession::IdentityState::Known)
		return {};
	return QFileInfo(localPathFor(QDir::rootPath(), identityLabel(*session_))).fileName();
}

QString DeviceFileTransfers::deviceFolder(const QString& root, const QString& fallbackLabel, QObject* viewer) const
{
	const auto made = [](const QString& path) {
		return makeFolder(path) ? path : QString{};
	};
	if (!session_ || session_->identityState() != integration::qt::ConnectionSession::IdentityState::Known)
		return made(localPathFor(root, fallbackLabel));
	const auto target = localPathFor(root, identityLabel(*session_));
	if (target.isEmpty())
		return {};
	// The same device under an earlier name keeps its folder, renamed when
	// nothing in it is in use; otherwise it is used as it is. One of its name now is
	// the one, whatever else there is: as deviceFolderFound() finds it.
	if (QFileInfo(target).isDir())
		return target;
	const QDir folder(root);
	// What is still on its way into it is there first.
	if (const auto entry = foldersOf(folder, session_->deviceId()).value(0); !entry.isEmpty() && (disk::finish(), true))
		if (const auto earlier = folder.filePath(entry); inUse(earlier, viewer) || !QDir(root).rename(entry, QFileInfo(target).fileName()))
			return earlier;
	return made(target);
}

QString DeviceFileTransfers::deviceFolderFound(const QString& root, const QString& fallbackLabel) const
{
	const auto existing = [](const QString& path) { return !path.isEmpty() && QFileInfo(path).isDir() ? path : QString{}; };
	if (root.isEmpty())
		return {};
	if (!session_ || session_->identityState() != integration::qt::ConnectionSession::IdentityState::Known)
		return existing(localPathFor(root, fallbackLabel));
	const auto target = localPathFor(root, identityLabel(*session_));
	if (target.isEmpty())
		return {};
	if (QFileInfo(target).isDir())
		return target;
	// The same device under an earlier name, as deviceFolder() finds it.
	const QDir folder(root);
	const auto entry = foldersOf(folder, session_->deviceId()).value(0);
	return entry.isEmpty() ? QString{} : folder.filePath(entry);
}

QVariantMap DeviceFileTransfers::keepOtherDescriptor(const QString& deviceFolder, const QString& versionFolder) const
{
	if (deviceFolder.isEmpty() || versionFolder.isEmpty() || !session_)
		return {};
	const auto storage = session_->storage();
	if (!storage || !storage->schema.valid())
		return {};
	const auto connected = FileContent::descriptorFingerprint(storage->descriptor);
	const auto devicePath = QStringLiteral("/telemetry/descriptor.bin");
	const auto copy = localPathFor(deviceFolder, devicePath);
	QFile file(copy);
	if (connected.isEmpty() || copy.isEmpty() || !file.open(QIODevice::ReadOnly))
		return {};
	const auto found = FileContent::descriptorFingerprint(file.peek(24));
	file.close();
	if (found.isEmpty() || found == connected)
		return {};
	QVariantMap result{{QStringLiteral("copy"), found},
	                   {QStringLiteral("connected"), connected},
	                   {QStringLiteral("kept"), false}};
	// Kept already, on an earlier connect: a version of this fingerprint.
	const QDir versions(QFileInfo(versionFolder).absolutePath());
	const auto entries = versions.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
	for (const auto& entry : entries) {
		const auto earlier = localPathFor(versions.filePath(entry), devicePath);
		QFile kept(earlier);
		if (!earlier.isEmpty() && kept.open(QIODevice::ReadOnly) &&
		    FileContent::descriptorFingerprint(kept.peek(24)) == found) {
			result.insert(QStringLiteral("version"), earlier);
			return result;
		}
	}
	const auto version = localPathFor(versionFolder, devicePath);
	if (version.isEmpty() || !makeFolder(QFileInfo(version).absolutePath())) {
		result.insert(QStringLiteral("problem"), tr("Could not make the folder for %1.")
		                                             .arg(QDir::toNativeSeparators(version)));
		return result;
	}
	if (const auto problem = copyFile(copy, version); !problem.isEmpty()) {
		result.insert(QStringLiteral("problem"), problem);
		return result;
	}
	// The device's bytes as read then go with it: the version is what the
	// device gave before its firmware changed, and says so.
	if (const auto device = DeviceBytes::reference(copy, devicePath))
		(void)DeviceBytes::keepBytes(deviceFolder, version, devicePath, device->bytes, device->at, device->written);
	result.insert(QStringLiteral("version"), version);
	result.insert(QStringLiteral("kept"), true);
	return result;
}

bool DeviceFileTransfers::inUse(const QString& folder, QObject* viewer) const
{
	const auto inside = [prefix = QDir::cleanPath(folder) + QLatin1Char('/')](const QString& path) {
		return QDir::cleanPath(path).startsWith(prefix, Qt::CaseInsensitive);
	};
	for (const auto& job : jobs_)
		if (job->active() && inside(job->localFile))
			return true;
	if (const auto* open = qobject_cast<const OpenFiles*>(viewer))
		for (int row = 0; row < open->rowCount(); ++row)
			if (inside(open->data(open->index(row), OpenFiles::LocalFileRole).toString()))
				return true;
	return false;
}

QString DeviceFileTransfers::localFileAt(int row) const
{
	if (row < 0 || row >= static_cast<int>(jobs_.size()))
		return {};
	return jobs_[static_cast<std::size_t>(row)]->localFile;
}

QString DeviceFileTransfers::idAt(int row) const
{
	if (row < 0 || row >= static_cast<int>(jobs_.size()))
		return {};
	return QString::number(jobs_[static_cast<std::size_t>(row)]->id);
}

int DeviceFileTransfers::rowOfId(const QString& id) const
{
	bool valid = false;
	const auto number = id.toULongLong(&valid);
	if (!valid || number == 0 || QString::number(number) != id)
		return -1;
	for (std::size_t row = 0; row < jobs_.size(); ++row)
		if (jobs_[row]->id == number)
			return static_cast<int>(row);
	return -1;
}

int DeviceFileTransfers::outcomeAt(int row) const
{
	if (row < 0 || row >= static_cast<int>(jobs_.size()))
		return static_cast<int>(Outcome::None);
	return static_cast<int>(jobs_[static_cast<std::size_t>(row)]->outcome);
}

int DeviceFileTransfers::stateAt(int row) const
{
	if (row < 0 || row >= static_cast<int>(jobs_.size()))
		return -1;
	return static_cast<int>(jobs_[static_cast<std::size_t>(row)]->state);
}

int DeviceFileTransfers::download(const QString& path, int fileIndex, qulonglong size,
                                  const QString& localFile)
{
	return queue(path, fileIndex, size, localFile, Place::of(localFile), nullptr);
}

int DeviceFileTransfers::download(const QString& path, int fileIndex, qulonglong size, const QString& localFile, const Place& was)
{
	return queue(path, fileIndex, size, localFile, was, nullptr);
}

DeviceFileTransfers::Place DeviceFileTransfers::Place::of(const QString& path)
{
	const QFileInfo info(path);
	// A folder is no file that could be lost: it stays anyway.
	return info.exists() && !info.isDir() ? Place{true, info.size(), info.lastModified()} : Place{};
}

int DeviceFileTransfers::openIn(QObject* viewer, const QString& path, int fileIndex, qulonglong size,
                                const QString& localFile, const QString& deviceFolder)
{
	return openIn(viewer, path, fileIndex, size, localFile, deviceFolder, Place::of(localFile));
}

int DeviceFileTransfers::openIn(QObject* viewer, const QString& path, int fileIndex, qulonglong size, const QString& localFile,
                                const QString& deviceFolder, const Place& was)
{
	auto* files = qobject_cast<OpenFiles*>(viewer);
	if (!files)
		return -1;
	return queue(path, fileIndex, size, localFile, was, files, deviceFolder);
}

int DeviceFileTransfers::pieceSize() const
{
	return session_ ? int(pieceBytes(*session_)) : 0;
}

int DeviceFileTransfers::upload(const QString& path, int fileIndex, const QString& localFile,
                                const QString& deviceFolder, bool overwrite, QObject* viewer)
{
	QFile copy(localFile);
	return uploadBytes(path, fileIndex, localFile, copy.open(QIODevice::ReadOnly) ? copy.readAll() : QByteArray{}, deviceFolder, overwrite, viewer);
}

int DeviceFileTransfers::uploadBytes(const QString& path, int fileIndex, const QString& localFile, const QByteArray& bytes,
                                     const QString& deviceFolder, bool overwrite, QObject* viewer)
{
	// The protocol's own files are never written from here, whatever their Stat
	// says: the session refuses them (ConnectionSession::protocolFile).
	if (!session_ || !session_->filesSupported() || fileIndex < 0 || localFile.isEmpty() ||
	    !DeviceBytes::inside(deviceFolder, localFile) || session_->protocolFile(path))
		return -1;
	auto job = std::make_unique<Job>();
	job->id = ++lastJobId_;
	job->generation = sessionGeneration_;
	job->path = path;
	job->twin = calledAmong(path, session_->discoveredPaths()) == path;
	job->fileIndex = fileIndex;
	job->size = static_cast<quint64>(bytes.size());
	job->localFile = localFile;
	job->deviceFolder = deviceFolder;
	job->upload = true;
	job->overwrite = overwrite;
	job->local = bytes;
	job->viewer = qobject_cast<OpenFiles*>(viewer);
	const auto row = static_cast<int>(jobs_.size());
	const QPointer<DeviceFileTransfers> alive(this);
	beginInsertRows({}, row, row);
	if (!alive)
		return -1;
	jobs_.push_back(std::move(job));
	endInsertRows();
	if (!alive)
		return -1;
	if (!allowChanges_)
		stopUploads();
	if (!alive)
		return -1;
	startNext();
	if (alive)
		Q_EMIT summaryChanged();
	return row;
}

void DeviceFileTransfers::setAllowChanges(bool allowed)
{
	if (allowed == allowChanges_)
		return;
	allowChanges_ = allowed;
	const QPointer<DeviceFileTransfers> alive(this);
	if (!allowed)
		stopUploads();
	if (alive)
		Q_EMIT allowChangesChanged();
}

namespace {
QString lockedText()
{
	return DeviceFileTransfers::tr("Not written: changes to the device were locked");
}
} // namespace

void DeviceFileTransfers::stopUploads()
{
	// A connection that has ended says so itself, and nothing is written over the next one.
	if (!session_ || !session_->filesSupported())
		return;
	const QPointer<DeviceFileTransfers> alive(this);
	for (int row = static_cast<int>(jobs_.size()) - 1; row >= 0; --row) {
		auto& job = *jobs_[static_cast<std::size_t>(row)];
		if (!job.upload)
			continue;
		if (job.state == State::Waiting) {
			job.outcome = Outcome::Failed;
			end(job, State::Cancelled, lockedText());
			if (!complete(row) || !alive)
				return;
		} else if (job.state == State::Writing && job.step == Step::Check) {
			// It ends before its first WRITE; the READ on its way comes back first.
			job.cancelRequested = job.locked = true;
			schedulePoll();
		}
	}
}

QByteArray DeviceFileTransfers::sumOf(const QString& id) const
{
	const int row = rowOfId(id);
	return row < 0 || jobs_[std::size_t(row)]->upload || jobs_[std::size_t(row)]->state != State::Saved ? QByteArray{} : jobs_[std::size_t(row)]->sum.result();
}

bool DeviceFileTransfers::untilRestartAt(int row) const
{
	return row >= 0 && row < int(jobs_.size()) && jobs_[std::size_t(row)]->untilRestart;
}

QString DeviceFileTransfers::unkeptAt(int row) const
{
	if (row < 0 || row >= int(jobs_.size()))
		return {};
	const auto& job = *jobs_[std::size_t(row)];
	return job.state == State::Written && !job.untilRestart && !job.kept ? job.unkept : QString{};
}

bool DeviceFileTransfers::uploading(const QString& localFile) const
{
	return std::any_of(jobs_.begin(), jobs_.end(), [&](const auto& job) {
		return job->upload && job->active() && job->localFile == localFile;
	});
}

QString DeviceFileTransfers::runningText() const
{
	const auto running = std::find_if(jobs_.begin(), jobs_.end(), [](const auto& job) {
		return job->state == State::Reading || job->state == State::Writing;
	});
	if (running == jobs_.end())
		return {};
	const auto progress = summaryProgress();
	return progress < 0 ? called(**running)
	                    : tr("%1, %2 %", "a file and how far it is")
	                          .arg(called(**running), QString::number(static_cast<int>(std::floor(progress * 100))));
}

QString DeviceFileTransfers::waitingFor(const QString& localFile) const
{
	const bool waits = std::any_of(jobs_.begin(), jobs_.end(), [&](const auto& job) {
		return job->state == State::Waiting && job->localFile == localFile;
	});
	return waits ? runningText() : QString{};
}

void DeviceFileTransfers::cancelFor(const QString& localFile)
{
	const QPointer<DeviceFileTransfers> alive(this);
	for (int row = static_cast<int>(jobs_.size()) - 1; row >= 0; --row) {
		const auto& job = *jobs_[static_cast<std::size_t>(row)];
		if (job.active() && !job.upload && job.localFile == localFile)
			cancel(row);
		if (!alive)
			return;
	}
}

int DeviceFileTransfers::queue(const QString& path, int fileIndex, qulonglong size, const QString& localFile, const Place& was,
                               OpenFiles* viewer, const QString& deviceFolder)
{
	if (!session_ || !session_->filesSupported() || fileIndex < 0 || localFile.isEmpty())
		return -1;
	auto job = std::make_unique<Job>();
	job->id = ++lastJobId_;
	job->generation = sessionGeneration_;
	job->path = path;
	job->twin = calledAmong(path, session_->discoveredPaths()) == path;
	job->fileIndex = fileIndex;
	job->size = size;
	job->localFile = localFile;
	job->place = was;
	job->deviceFolder = deviceFolder;
	if (viewer) {
		// The tab is there before the first byte, reading.
		const QPointer<DeviceFileTransfers> alive(this);
		const QPointer<OpenFiles> shown(viewer);
		viewer->reading(localFile, path);
		if (!alive || !shown)
			return -1;
		job->viewer = viewer;
		job->opening = true;
	}
	const auto row = static_cast<int>(jobs_.size());
	const QPointer<DeviceFileTransfers> alive(this);
	beginInsertRows({}, row, row);
	if (!alive)
		return -1;
	jobs_.push_back(std::move(job));
	endInsertRows();
	if (!alive)
		return -1;
	startNext();
	if (alive)
		Q_EMIT summaryChanged();
	return row;
}

int DeviceFileTransfers::nextWaiting() const
{
	int first = -1;
	for (std::size_t row = 0; row < jobs_.size(); ++row) {
		const auto& job = *jobs_[row];
		if (job.state != State::Waiting)
			continue;
		if (job.opening)
			return static_cast<int>(row);
		if (first < 0)
			first = static_cast<int>(row);
		if (job.upload)
			break;
	}
	return first;
}

void DeviceFileTransfers::startNext()
{
	// One that cannot begin ends, and the next has its turn. Whoever is told of its end may have
	// cleared rows or begun another, so everything is looked at again.
	while (std::none_of(jobs_.begin(), jobs_.end(), [](const auto& job) {
		return job->state == State::Reading || job->state == State::Writing;
	})) {
		const int row = nextWaiting();
		if (row < 0)
			return;
		// Whatever anybody wants goes before what nobody waits for.
		if (looking_) {
			const QPointer<DeviceFileTransfers> alive(this);
			stopLook();
			if (!alive)
				return;
			continue;
		}
		auto& job = *jobs_[static_cast<std::size_t>(row)];
		if (job.upload) {
			const bool started = session_ && beginUpload(job);
			if (!started && !session_) {
				job.outcome = Outcome::Failed;
				end(job, State::Failed, tr("Not written: not connected"));
			}
			if (!started) {
				if (!complete(row))
					return;
				continue;
			}
			if (!publish(row))
				return;
			poll();
			return;
		}
		auto why = readProblem(job);
		if (why.isEmpty() && job.opening && mayOpen_)
			why = mayOpen_(QString::number(job.id), job.localFile);
		if (!why.isEmpty()) {
			end(job, State::Failed, why);
			if (!complete(row))
				return;
			continue;
		}
		QDir().mkpath(QFileInfo(job.localFile).absolutePath());
		job.file.setFileName(job.localFile);
		job.sum.reset();
		if (!job.file.open(QIODevice::WriteOnly)) {
			end(job, State::Failed,
			    tr("Could not write %1: %2").arg(QDir::toNativeSeparators(job.localFile),
			                                     job.file.errorString()));
			if (!complete(row))
				return;
			continue;
		}
		if (!session_) {
			discard(job.file);
			end(job, State::Failed, tr("not connected"));
			if (!complete(row))
				return;
			continue;
		}
		job.reader = std::make_unique<Job::Reader>(*session_, Job::Sink{&job});
		job.state = State::Reading;
		job.startedMs = job.sampleMs = job.dataMs = clock_.elapsed();
		(void)job.reader->start(static_cast<resource::FileIndex>(job.fileIndex));
		keepLive();
		if (!publish(row))
			return;
		poll();
		return;
	}
}

// The copy read whole, then the device's file read into memory, to be
// compared with its record before anything is written.
bool DeviceFileTransfers::beginUpload(Job& job)
{
	job.outcome = Outcome::Failed;
	job.cancelRequested = job.locked = job.waits = job.goesOn = job.again = false;
	job.againMs = 0;
	if (job.generation != sessionGeneration_) {
		end(job, State::Failed, tr("Not written: the connection changed; start a new upload from the current device"));
		return false;
	}
	// Writes go by index; the index must still name this path.
	const auto paths = session_->discoveredPaths();
	if (job.fileIndex >= paths.size() || paths[job.fileIndex] != job.path) {
		end(job, State::Failed, tr("Not written: the device's list of files is not the one this was opened from"));
		return false;
	}
	// Read when it was asked for (upload) or tried again (retry).
	if (job.local.isNull()) {
		QFile source(job.localFile);
		if (!source.open(QIODevice::ReadOnly)) {
			end(job, State::Failed,
			    tr("Not written: could not read %1: %2").arg(QDir::toNativeSeparators(job.localFile), source.errorString()));
			return false;
		}
		job.local = source.readAll();
	}
	job.size = static_cast<quint64>(job.local.size());
	job.device.clear();
	job.step = Step::Check;
	job.kept = job.untilRestart = false;
	job.unkept.clear();
	job.sent = 0;
	job.reader = std::make_unique<Job::Reader>(*session_, Job::Sink{&job});
	job.state = State::Writing;
	job.startedMs = job.sampleMs = job.dataMs = clock_.elapsed();
	(void)job.reader->start(static_cast<resource::FileIndex>(job.fileIndex));
	keepLive();
	return true;
}

namespace {
// Received and total in the total's unit: "5.0 of 64 KiB", as the bar shows them.
QString ofInUnit(quint64 done, quint64 total)
{
	// A little of a large file would read "0.0 of 1.0 MiB": each in its own unit then.
	double scale = 1;
	for (int unit = 0; unit < 4 && static_cast<double>(total) >= scale * 1024; ++unit)
		scale *= 1024;
	if (done > 0 && static_cast<double>(done) < scale / 20)
		return DeviceFileTransfers::tr("%1 of %2").arg(DeviceFilesModel::sizeText(done), DeviceFilesModel::sizeText(total));
	return pairInUnit(done, total, DeviceFileTransfers::tr("%1 of %2 %3", "done of total, then the unit"));
}

// When a record was read, for a sentence: "12:33" today, otherwise with its date.
QString whenText(const QDateTime& at)
{
	const QLocale locale;
	const auto time = locale.toString(at.time(), QLocale::ShortFormat);
	return at.date() == QDate::currentDate()
	           ? time
	           : DeviceFileTransfers::tr("%1 %2").arg(locale.toString(at.date(), QLocale::ShortFormat), time);
}

// Why a read of the device's file did not complete, as the end of a sentence.
QString readFailure(files::ReadState state, client::Status clientStatus, resource::Status deviceStatus)
{
	switch (state) {
		case files::ReadState::Cancelled:
			return DeviceFileTransfers::tr("cancelled");
		case files::ReadState::SinkStopped:
			return DeviceFileTransfers::tr("the device's file is longer than this copy");
		case files::ReadState::Refused:
			// That it can be asked again, and a number that nobody here knows, are worth saying; its other reasons come to this.
			return deviceStatus >= resource::Status::NoRoom ? file_status_words::said(deviceStatus) : DeviceFileTransfers::tr("the device could not read it");
		case files::ReadState::NotReadable:
			return DeviceFileTransfers::tr("the device does not allow reading it");
		case files::ReadState::Malformed:
			return DeviceFileTransfers::tr("the device's answers were not valid");
		case files::ReadState::Stalled:
			return DeviceFileTransfers::tr("the device stopped sending the file");
		default:
			return status_words::said(clientStatus == client::Status::Ok ? client::Status::SessionLost : clientStatus);
	}
}

// Why a write or a save did not complete, as the end of a sentence; `room`, what there is no room for, where that is known.
QString writeFailure(files::WriteState state, client::Status clientStatus, resource::Status deviceStatus, const QString& room)
{
	switch (state) {
		case files::WriteState::Cancelled:
			return DeviceFileTransfers::tr("cancelled");
		case files::WriteState::NotWritable:
			return DeviceFileTransfers::tr("the device does not allow writing it");
		case files::WriteState::SizeMismatch:
			return DeviceFileTransfers::tr("the device's file is not this copy's size");
		case files::WriteState::Refused:
			return deviceStatus == resource::Status::NoRoom && !room.isEmpty()
			           ? Wording::withTerm(DeviceFileTransfers::tr("there is no room on the device for %1").arg(room), file_status_words::term(deviceStatus))
			           : file_status_words::said(deviceStatus);
		case files::WriteState::Malformed:
			return DeviceFileTransfers::tr("the device's answers were not valid");
		case files::WriteState::Stalled:
			return DeviceFileTransfers::tr("the device stopped taking the file");
		default:
			if (clientStatus == client::Status::ReadOnly)
				return DeviceFileTransfers::tr("it is one of the connection's own files");
			return status_words::said(clientStatus == client::Status::Ok ? client::Status::SessionLost : clientStatus);
	}
}
} // namespace

bool DeviceFileTransfers::advanceUpload(Job& job)
{
	const auto index = static_cast<resource::FileIndex>(job.fileIndex);
	const auto ending = [&](State state, Outcome outcome, QString result) {
		job.reader.reset();
		job.writer.reset();
		job.local.clear();
		job.device.clear();
		job.outcome = outcome;
		end(job, state, std::move(result));
		// The copy's reference follows the record: kept anew, or gone. A
		// device's file found changed is said in its state line until read.
		if (job.viewer)
			if (auto* content = job.viewer->contentFor(job.localFile)) {
				content->refreshReference();
				if (outcome == Outcome::Changed)
					content->setDeviceChanged(true);
			}
		return true;
	};
	// Past the check the device's file may have changed: its record goes.
	const auto unknown = [&] {
		DeviceBytes::forget(job.localFile);
	};
	// Written whole; what the device did to keep it, for the end of a line.
	const auto keeping = [&](const QString& line) {
		if (job.untilRestart)
			return tr("%1 · kept until the device restarts").arg(line);
		if (!job.kept)
			return tr("%1 · may be lost when the device restarts: %2").arg(line, job.unkept);
		return line;
	};
	const auto notChecked = [&](const QString& why) {
		unknown();
		return ending(State::Written, Outcome::NotChecked, keeping(tr("Written · not checked: %1").arg(why)));
	};
	const auto readBack = [&] {
		job.device.clear();
		job.reader = std::make_unique<Job::Reader>(*session_, Job::Sink{&job});
		(void)job.reader->start(index);
		return false;
	};
	if (!session_) {
		// Part written only while the write itself was on its way; once it was
		// whole, what is lost is the save or the read back.
		if (job.step == Step::Check)
			return ending(State::Failed, Outcome::Failed, tr("Stopped: not connected"));
		if (job.step == Step::Write) {
			unknown();
			return ending(State::Failed, Outcome::Partial, tr("Stopped: not connected"));
		}
		if (job.step == Step::Save)
			job.unkept = tr("the connection was lost before it was saved");
		return notChecked(tr("not connected"));
	}
	// What was next is not admitted any more: by a connection that is over, and no rule of it.
	const auto over = [&](client::Status status) { return status == client::Status::NotAdmitted && !session_->filesSupported(); };
	// Nothing of it has gone yet. The host looks once more after it has waited, for much may be another by then.
	const auto goes = [&] {
		if (job.cancelRequested)
			return ending(State::Cancelled, Outcome::Failed, job.locked ? lockedText() : tr("Cancelled · nothing written"));
		if (job.generation != sessionGeneration_)
			return ending(State::Failed, Outcome::Failed, tr("Not written: %1").arg(tr("the connection was lost")));
		const auto stop = beforeWrite_ ? beforeWrite_(QString::number(job.id), job.localFile, job.path, job.device) : Stop{};
		if (!stop.why.isEmpty())
			return ending(State::Failed, stop.changed ? Outcome::Changed : Outcome::Failed, tr("Not written: %1").arg(stop.why));
		if ((job.waits = stop.waits))
			return false;
		job.step = Step::Write;
		job.writer = std::make_unique<Job::Writer>(*session_);
		(void)job.writer->start(index,
		                        client::Input{reinterpret_cast<const std::byte*>(job.local.constData()),
		                                      static_cast<std::size_t>(job.local.size())},
		                        pieceBytes(*session_));
		return false;
	};
	if (job.againMs) {
		const bool lost = job.generation != sessionGeneration_;
		if (!lost && !job.cancelRequested && clock_.elapsed() < job.againMs)
			return false;
		job.againMs = 0;
		return lost ? notChecked(tr("the connection was lost")) : job.cancelRequested ? notChecked(tr("cancelled")) : readBack();
	}
	if (job.waits)
		return job.goesOn || job.cancelRequested || job.generation != sessionGeneration_ ? (job.waits = job.goesOn = false, goes()) : false;
	if (job.reader) {
		if (!job.reader->finished())
			return false;
		const auto state = job.reader->state();
		const auto status = job.reader->clientStatus();
		const auto said = job.reader->deviceStatus();
		const auto listed = static_cast<quint64>(job.reader->size());
		job.reader.reset();
		if (job.step == Step::Check) {
			job.first = {std::max<qint64>(1, clock_.elapsed() - job.startedMs), job.largest};
			const auto otherSize = [&](quint64 device) {
				return ending(State::Failed, Outcome::SizeDiffers,
				              tr("Not written: the device's file is %1; this copy is %2; the device cannot change "
				                 "a file's size")
				                  .arg(DeviceFilesModel::sizeText(device), DeviceFilesModel::sizeText(job.size)));
			};
			// Longer than the copy: read no further, and say both sizes.
			if (state == files::ReadState::SinkStopped)
				return otherSize(listed);
			if (job.cancelRequested && (state == files::ReadState::Cancelled || state == files::ReadState::Complete))
				return ending(State::Cancelled, Outcome::Failed, job.locked ? lockedText() : tr("Cancelled · nothing written"));
			// The session cancels too what is on its way when it ends: that is nobody's wish.
			if (state == files::ReadState::Cancelled)
				return ending(State::Failed, Outcome::Failed, tr("Not written: %1").arg(tr("the connection was lost")));
			if (state != files::ReadState::Complete)
				return ending(State::Failed, Outcome::Failed,
				              tr("Not written: the device's file could not be read first: %1")
				                  .arg(over(status) ? tr("the connection has ended") : readFailure(state, status, said)));
			if (job.device.size() != job.local.size())
				return otherSize(static_cast<quint64>(job.device.size()));
			if (!job.overwrite && !DeviceBytes::matches(job.localFile, job.path, job.device)) {
				const auto record = DeviceBytes::find(job.localFile);
				// The copy lies in the folder of this device's ID; or of none, and then it may be another's.
				const DeviceSaid it{.id = session_->deviceId()};
				if (record && record->devicePath == job.path)
					return ending(State::Failed, Outcome::Changed,
					              (sameDevice(it, it) == SameDevice::Yes
					                   ? tr("Not written: the device's file changed after it was read at %1")
					                   : tr("Not written: the device's file is not the one that was read at %1: changed there, or another device"))
					                  .arg(whenText(record->readAt)));
				return ending(State::Failed, Outcome::NotKnown,
				              tr("Not written: what the device had is not known, so it cannot be compared"));
			}
			return goes();
		}
		// Read back: what the device holds now is the record.
		if (job.cancelRequested)
			return notChecked(tr("cancelled"));
		// Nobody cancelled it: its connection went.
		if (state == files::ReadState::Cancelled)
			return notChecked(tr("the connection was lost"));
		// A device that is still at what it was given says not now: asked once more in a moment.
		if (state == files::ReadState::Refused && said == resource::Status::Busy && !job.again) {
			job.again = true;
			job.againMs = clock_.elapsed() + lookAgainMs;
			return false;
		}
		if (state != files::ReadState::Complete)
			return notChecked(over(status) ? tr("the connection has ended") : readFailure(state, status, said));
		if (job.device.size() != job.local.size())
			return notChecked(tr("read back %1 of %2").arg(DeviceFilesModel::sizeText(static_cast<quint64>(job.device.size())),
			                                               DeviceFilesModel::sizeText(job.size)));
		qint64 differing = 0;
		for (qsizetype at = 0; at < job.local.size(); ++at)
			differing += job.device[at] != job.local[at];
		const auto notKept = keepDeviceBytes_ ? DeviceBytes::keepLater(job.deviceFolder, job.localFile, job.path,
		                                                               job.device, QDateTime::currentDateTime(), true)
		                                      : tr("not kept");
		if (!notKept.isEmpty())
			unknown();
		// Whole phrases: without a translation %n would read "1 byte(s)".
		const auto line = differing == 0   ? tr("Written · checked")
		                  : differing == 1 ? tr("Written · 1 byte reads back different")
		                                   : tr("Written · %1 bytes read back different")
		                                         .arg(QLocale().toString(differing));
		return ending(State::Written, differing == 0 ? Outcome::Checked : Outcome::ReadBackDiffers, keeping(line));
	}
	if (!job.writer || !job.writer->finished())
		return false;
	const auto state = job.writer->state();
	const bool lost = state == files::WriteState::Cancelled && !job.cancelRequested;
	const auto reason = lost ? tr("the connection was lost") : over(job.writer->clientStatus()) ? tr("the connection has ended")
	                         : writeFailure(state, job.writer->clientStatus(), job.writer->deviceStatus(),
	                                        job.step != Step::Write ? QString{} : job.writer->written() > 0 ? tr("the rest") : tr("a file of %1").arg(DeviceFilesModel::sizeText(job.size)));
	if (job.step == Step::Write) {
		job.sent = job.writer->written();
		if (state == files::WriteState::Complete) {
			if (job.cancelRequested) {
				job.unkept = tr("cancelled before it was saved");
				return notChecked(tr("cancelled"));
			}
			job.step = Step::Save;
			(void)job.writer->save(index);
			return false;
		}
		// Nothing reached the file when its Stat stopped it - or never came
		// back, so no WRITE left - or the device refused the first piece, or
		// the session refused it before it left; anything else may have
		// changed it, and so may a refusal of which nobody here knows what it is.
		const bool statted = job.writer->size() == job.size && job.size != 0;
		const bool heldBack = job.writer->clientStatus() == client::Status::ReadOnly && job.sent == 0;
		const bool untouched = state == files::WriteState::NotWritable ||
		                       state == files::WriteState::SizeMismatch || (job.sent == 0 && !statted) ||
		                       (((state == files::WriteState::Refused && job.writer->deviceStatus() <= resource::Status::Busy) || state == files::WriteState::Cancelled) &&
		                        job.sent == 0) ||
		                       heldBack;
		if (untouched) {
			if (state == files::WriteState::Cancelled && !lost)
				return ending(State::Cancelled, Outcome::Failed, tr("Cancelled · nothing written"));
			const bool refused =
			    state == files::WriteState::NotWritable || state == files::WriteState::Refused || heldBack;
			return ending(State::Failed, refused ? Outcome::NotWritable : Outcome::Failed,
			              tr("Not written: %1").arg(reason));
		}
		unknown();
		if (state == files::WriteState::Cancelled && !lost)
			return ending(State::Cancelled, Outcome::Partial,
			              tr("Cancelled at %1. The device's %2 may now be part old, part new.")
			                  .arg(ofInUnit(job.sent, job.size), called(job)));
		return ending(State::Failed, Outcome::Partial,
		              tr("Writing stopped at %1: %2. The device's %3 may now be part old, part new.")
		                  .arg(ofInUnit(job.sent, job.size), reason, called(job)));
	}
	// Saved, or why not; then read back either way, unless cancelled.
	job.kept = state == files::WriteState::Complete;
	job.untilRestart = state == files::WriteState::NotWritable;
	if (!job.kept && !job.untilRestart)
		job.unkept = lost ? tr("the connection was lost before it was saved") : reason;
	job.writer.reset();
	if (lost)
		return notChecked(tr("the connection was lost"));
	if (job.cancelRequested || state == files::WriteState::Cancelled)
		return notChecked(tr("cancelled"));
	job.step = Step::Verify;
	return readBack();
}

void DeviceFileTransfers::goOnWriting(const QString& id)
{
	if (const int row = rowOfId(id); row >= 0 && jobs_[std::size_t(row)]->waits) {
		jobs_[std::size_t(row)]->goesOn = true;
		schedulePoll();
	}
}

void DeviceFileTransfers::keepLive()
{
	if (!live_.isActive())
		live_.start();
}

void DeviceFileTransfers::schedulePoll()
{
	if (pollQueued_)
		return;
	pollQueued_ = true;
	QTimer::singleShot(0, this, [this] {
		pollQueued_ = false;
		poll();
	});
}

namespace {
// What is on the line at the least for the question what a file is, and for a piece of it beside its bytes, both ways.
constexpr qint64 statBytes = 11, readBytes = 25;
constexpr qint64 msNs = 1000000;
} // namespace

bool DeviceFileTransfers::look(const QString& path, int fileIndex, qulonglong size, Pace before, std::function<bool()> free, std::function<void(const Look&)> done)
{
	if (looking_ || activeCount() > 0 || !session_ || !session_->filesSupported() || fileIndex < 0 || session_->discoveredPaths().value(fileIndex) != path)
		return false;
	looking_ = std::make_unique<Looking>();
	auto& job = *looking_->job;
	// As what is read before a write: into memory, and no more than that.
	job.upload = true;
	job.fileIndex = fileIndex;
	job.size = size;
	job.local = QByteArray(qsizetype(size), '\0');
	job.reader = std::make_unique<Job::Reader>(*session_, Job::Sink{&job});
	looking_->done = std::move(done);
	looking_->pressed = !free;
	looking_->free = std::move(free);
	looking_->before = before;
	looking_->byteNs = double(before.took * msNs) / double(std::max<qulonglong>(size, 1));
	looking_->askedMs = clock_.elapsed();
	lookTimer_.start(0);
	return true;
}

void DeviceFileTransfers::stopLook()
{
	if (looking_)
		looked(Look{.stopped = true});
}

double DeviceFileTransfers::lookProgress() const
{
	return !looking_ ? -1 : looking_->job->size == 0 ? 0 : std::min(1.0, double(looking_->job->device.size()) / double(looking_->job->size));
}

void DeviceFileTransfers::looked(Look look)
{
	lookTimer_.stop();
	const auto was = std::exchange(looking_, nullptr);
	if (was->begun && !was->job->reader->finished()) {
		// The piece on its way comes to its end, and nobody asks for the next.
		was->job->reader->stopAfterCurrent();
		if (!was->job->idle() && session_)
			new Job::Orphan(std::move(was->job), session_);
	}
	if (was->done)
		was->done(look);
}

int DeviceFileTransfers::lookPending() const
{
	return looking_ && (looking_->job->reader->inFlight() || (looking_->probe && !looking_->probe->over)) ? 1 : 0;
}

qint64 DeviceFileTransfers::lookTakes(qint64 bytes, Pace before, Answer least, Answer most)
{
	if (least.bytes <= 0)
		return before.took;
	// Each answer takes its time, however short it is, and each byte. Two answers differ by chance as well, by some 30 ms on a busy computer, and that is multiplied by how much larger the
	// file is than what they differ by: so it holds where that makes no second, or not the half of it.
	const double size = double(bytes), pieces = std::ceil(size / double(std::max<qint64>(before.piece, 1))), more = most.bytes - least.bytes;
	if (more > 0) {
		const double byte = std::max(0.0, (most.ms - least.ms) / more), answer = std::max(0.0, least.ms - byte * least.bytes);
		const double takes = (pieces + 1) * answer + byte * (size + pieces * readBytes + statBytes) + 1, chance = 30 * size / more;
		if (chance <= 1000 || takes >= 2 * chance)
			return qint64(takes);
	}
	// Else it is what it took before, unless the line is another one by now.
	return least.ms > double(before.took) * least.bytes / std::max(size, 1.0) + 20 ? 0 : before.took;
}

void DeviceFileTransfers::lookStep()
{
	if (!looking_)
		return;
	auto& at = *looking_;
	auto& job = *at.job;
	const auto elapsed = clock_.elapsed() - at.askedMs;
	const bool over = !session_ || !session_->filesSupported();
	// The device says not now, and nobody waits: asked again in a moment, a little of the file first, for as long as it may take by itself. How long such an answer took says
	// nothing of a piece.
	const auto notNow = [&] {
		if (elapsed + lookAgainMs >= lookMostMs)
			return looked(Look{.late = true, .takesMs = at.before.took});
		at.probe.reset();
		at.probes = Looking::firstProbe;
		at.sentNs = -1;
		at.restsToMs = clock_.elapsed() + lookAgainMs;
		lookTimer_.start(lookAgainMs);
	};
	if (at.begun && job.reader->finished()) {
		const auto state = job.reader->state();
		if (!at.pressed && !over && state == files::ReadState::Refused && job.reader->deviceStatus() == resource::Status::Busy) {
			at.begun = false;
			job.device.clear();
			return notNow();
		}
		Look out;
		out.whole = state == files::ReadState::Complete;
		out.longer = state == files::ReadState::SinkStopped;
		out.lost = !out.whole && !out.longer && (over || state == files::ReadState::Cancelled);
		if (out.whole)
			out.bytes = job.device;
		else if (!out.longer && !out.lost)
			out.why = readFailure(state, job.reader->clientStatus(), job.reader->deviceStatus());
		looked(std::move(out));
		return;
	}
	const auto piece = std::min<qint64>(std::max<qint64>(0, qint64(job.size) - job.device.size()), at.before.piece > 0 ? at.before.piece : qint64(files::maxReplyBytes));
	const auto late = [&] { looked(Look{.late = true, .takesMs = lookTakes(qint64(job.size), at.before, {at.fewBytes, at.fewNs / msNs}, {at.mostBytes, at.mostNs / msNs})}); };
	// By itself no longer than that, whatever it is waiting for.
	if (!at.pressed && elapsed >= lookMostMs)
		return late();
	if (lookPending() > 0) {
		if (!at.pressed)
			lookTimer_.start(int(lookMostMs - elapsed));
		return;
	}
	if (over) {
		looked(Look{.lost = true});
		return;
	}
	if (at.probe && at.probe->notNow)
		return notNow();
	if (const auto rest = at.restsToMs - clock_.elapsed(); rest > 0) {
		lookTimer_.start(int(rest));
		return;
	}
	if (at.sentNs >= 0) {
		const auto took = double(clock_.nsecsElapsed() - at.sentNs);
		const auto bytes = at.probe ? at.probe->bytes : job.device.size() - at.had;
		const auto line = double(bytes > 0 ? readBytes + bytes : statBytes);
		at.byteNs = took / line;
		if (at.fewBytes == 0 || line < at.fewBytes)
			at.fewBytes = line, at.fewNs = took;
		if (line >= at.mostBytes)
			at.mostBytes = line, at.mostNs = took;
		at.probe.reset();
		at.sentNs = -1;
		const QPointer<DeviceFileTransfers> alive(this);
		Q_EMIT lookProgressed();
		if (!alive || !looking_)
			return;
	}
	// How large a piece is says the device, and how long it takes is not to be seen by a few bytes: a part of the file's end goes first, and then a larger one.
	const auto probe = !at.pressed && at.begun && job.device.isEmpty() && 2 * piece > 3 * at.probes ? at.probes : 0;
	// Somebody reads values; or whoever begins to in a moment would wait for it too long.
	if (!at.pressed && (!at.free() || at.byteNs * double(readBytes + (probe > 0 ? probe : piece)) > double(lookPieceMs * msNs)))
		return late();
	at.had = job.device.size();
	at.sentNs = clock_.nsecsElapsed();
	bool asked = true;
	if (probe > 0) {
		at.probe = std::make_shared<Looking::Probe>();
		asked = bool(files::read(*session_, static_cast<resource::FileIndex>(job.fileIndex), resource::Cursor(qint64(job.size) - probe), [probe = at.probe](const files::ReadResult& result) noexcept {
			probe->bytes = qint64(result.reply.data.size());
			probe->notNow = result.parsed && result.reply.status == resource::Status::Busy;
			probe->over = true;
		}));
		if (!looking_)
			return;
		if (asked)
			at.probes = 4 * probe;
		else
			at.probe.reset();
	} else {
		if (std::exchange(at.begun, true))
			(void)job.reader->poll();
		else
			(void)job.reader->start(static_cast<resource::FileIndex>(job.fileIndex));
		if (!looking_)
			return;
		asked = job.reader->inFlight();
	}
	// The queue was full, or it ended at once.
	if (!asked) {
		at.sentNs = -1;
		lookTimer_.start(20);
	} else if (!at.pressed)
		lookTimer_.start(int(lookMostMs - elapsed));
}

DeviceFileTransfers::Pace DeviceFileTransfers::readFirst(const QString& id) const
{
	const int row = rowOfId(id);
	return row < 0 ? Pace{} : jobs_[std::size_t(row)]->first;
}

void DeviceFileTransfers::judge(const QString& id, bool well, const QString& result)
{
	const int row = rowOfId(id);
	if (row < 0 || jobs_[std::size_t(row)]->active())
		return;
	auto& job = *jobs_[std::size_t(row)];
	if (!well && job.result == result)
		return;
	job.result = result;
	if (well) {
		job.state = State::Written;
		job.outcome = Outcome::Checked;
		job.kept = true;
		job.unkept.clear();
	}
	const QPointer<DeviceFileTransfers> alive(this);
	if (publish(row) && alive)
		Q_EMIT summaryChanged();
}

void DeviceFileTransfers::poll()
{
	const QPointer<DeviceFileTransfers> aliveModel(this);
	lookStep();
	if (!aliveModel)
		return;
	for (std::size_t row = 0; row < jobs_.size(); ++row) {
		auto& job = *jobs_[row];
		if (job.state == State::Writing) {
			// The session gone first: it finished every request it had, and
			// a reader or writer polled now would submit through it. The step
			// below ends the job without touching them.
			if (session_) {
				// A cancel waits for the request on its way, then stops before
				// the next: one already sent is never cancelled in the queue,
				// which would leave a WRITE's outcome not known and the session
				// to recover.
				if (job.cancelRequested && job.reader && !job.reader->inFlight())
					job.reader->cancel();
				if (job.cancelRequested && job.writer && !job.writer->inFlight())
					job.writer->cancel();
				if (job.reader)
					(void)job.reader->poll();
				if (job.writer)
					(void)job.writer->poll();
			}
			// A step may end and start the next at once: go on while it does.
			const auto stepBefore = job.step;
			// Ending an upload refreshes the copy's reference, and a receiver
			// of that may clear finished rows: deferred until this row has
			// been completed and announced.
			std::optional<Notification> held(std::in_place, this);
			const bool ended = advanceUpload(job);
			if (!aliveModel)
				return;
			if (!ended) {
				if (job.step != stepBefore) {
					schedulePoll();
					if (!publish(static_cast<int>(row)))
						return;
				} else if (clock_.elapsed() - job.publishedMs >= publishEveryMs) {
					if (!publish(static_cast<int>(row)))
						return;
				}
				continue;
			}
			if (!complete(static_cast<int>(row)))
				return;
			// Completed and announced: a deferred clear may run now, and a
			// receiver of what follows may retry.
			held.reset();
			const QPointer<DeviceFileTransfers> alive(this);
			startNext();
			if (alive)
				Q_EMIT summaryChanged();
			return;
		}
		if (job.state != State::Reading || !job.reader)
			continue;
		if (!session_) {
			// The session gone first: no request is left to complete and none
			// may be submitted. The download ends here.
			discard(job.file);
			end(job, State::Failed, tr("not connected"));
			job.reader.reset();
			if (!complete(static_cast<int>(row)))
				return;
			const QPointer<DeviceFileTransfers> alive(this);
			startNext();
			if (alive)
				Q_EMIT summaryChanged();
			return;
		}
		(void)job.reader->poll();
		// Asked for by its path alone, its size is known once the reader has it.
		if (job.size == 0)
			job.size = static_cast<quint64>(job.reader->size());
		const auto now = clock_.elapsed();
		const auto received = job.reader->received();
		if (received != job.lastReceived) {
			const double seconds = static_cast<double>(now - job.sampleMs) / 1000.0;
			if (seconds > 0) {
				const double instant = static_cast<double>(received - job.lastReceived) / seconds;
				const double weight = 1.0 - std::exp(-seconds / rateWindowSeconds);
				job.rate = job.rate == 0 ? instant : weight * instant + (1 - weight) * job.rate;
			}
			job.lastReceived = received;
			job.sampleMs = job.dataMs = now;
		}
		if (job.reader->finished()) {
			const auto state = job.reader->state();
			const bool whole = state == files::ReadState::Complete;
			const auto present = Place::of(job.localFile);
			// It has these bytes already, for it was asked for twice, or the device has nothing new: then nothing takes its place, and whoever has it open
			// writes into it as he meant to.
			const auto looked = whole && present.there && job.opening ? fileSum(job.localFile) : QByteArray{};
			const bool same = !looked.isEmpty() && looked == job.sum.result();
			bool changed = false;
			QString kept, keptAs;
			// Its tab has Read again and its row Try again: the words fit both. What reading it again does
			// with a copy that was changed is the host's, where it keeps what is replaced.
			const auto stays = [&] {
				job.foundOther = true;
				end(job, State::Failed,
				    !keptAs.isEmpty() ? tr("The copy here was changed meanwhile and was kept as %1.").arg(QDir::toNativeSeparators(keptAs))
				    : job.opening && beforeReplace_
				                      ? job.place.there ? tr("The copy here was changed meanwhile and was kept.")
				                                        : tr("A file came to its place meanwhile and was kept.")
				    : job.opening     ? job.place.there ? tr("The copy here was changed meanwhile and was kept. Reading it again replaces it.")
				                                        : tr("A file came to its place meanwhile and was kept. Reading it again replaces it.")
				    : job.place.there ? tr("Not saved: the file there was changed meanwhile and was kept. Try again replaces it.")
				                      : tr("Not saved: a file came there meanwhile and was kept. Try again replaces it."));
			};
			if (whole && job.opening && mayOpen_ && !(kept = mayOpen_(QString::number(job.id), job.localFile)).isEmpty()) {
				discard(job.file);
				end(job, State::Failed, kept);
			} else if (whole && present.there && present != job.place) {
				// Somebody wrote there while it waited or was read.
				discard(job.file);
				stays();
			} else if (whole && present.there && !same && job.opening && beforeReplace_ &&
			           !(kept = beforeReplace_(QString::number(job.id), job.localFile)).isEmpty()) {
				discard(job.file);
				end(job, State::Failed, kept);
			} else if (state == files::ReadState::Complete) {
				// What a person wrote to the device, and the device has it still: its record goes on saying that it is his, and when it went there. The device may forget
				// it at its restart, and here is the only one then.
				const auto record = same ? DeviceBytes::find(job.localFile) : std::nullopt;
				const bool his = record && record->written && record->devicePath == job.path && record->sha256 == job.sum.result();
				if (same) {
					discard(job.file);
					// It was read now, as the times beside it say.
					if (QFile there(job.localFile); !his && there.open(QIODevice::ReadWrite))
						(void)there.setFileTime(QDateTime::currentDateTime(), QFileDevice::FileModificationTime);
				}
				const bool written = same || (looked.isEmpty() ? job.file.commit() : putOver(job.file, job.localFile, looked, changed, keptAs));
				DeviceBytes::changed();
				// Others to the same place, asked for with this one. By the names first: for two paths Qt asks the disk or the
				// network, and hundreds may wait.
				std::vector<Job*> others;
				if (written) {
					const QFileInfo placed(job.localFile);
					for (const auto& other : jobs_)
						if (!other->upload && other->active()) {
							const QFileInfo place(other->localFile);
							if (place.fileName().compare(placed.fileName(), Qt::CaseInsensitive) == 0 && place == placed)
								others.push_back(other.get());
						}
				}
				// A file read for the viewer: the device's bytes as read, kept in
				// the device's folder the host named. Any other write of a copy
				// with a record removes it, since it would no longer be true.
				// Somebody may have written into it since it came, a moment ago: then it is his, and nobody takes it for the device's.
				const bool keeps = written && keepDeviceBytes_ && job.opening && !job.deviceFolder.isEmpty();
				QString notKept;
				if (written && !changed) {
					const auto now = Place::of(job.localFile);
					QByteArray bytes;
					bool ours = false;
					QFile there(job.localFile);
					if ((keeps || !others.empty()) && there.open(QIODevice::ReadOnly)) {
						QCryptographicHash sum(QCryptographicHash::Sha256);
						if (keeps) {
							bytes = there.readAll();
							sum.addData(bytes);
						} else {
							sum.addData(&there);
						}
						ours = sum.result() == job.sum.result();
					}
					for (auto* other : others)
						if (ours)
							other->place = now;
					if (!keeps)
						DeviceBytes::forget(job.localFile);
					else if (!his)
						notKept = ours ? DeviceBytes::keepBytes(job.deviceFolder, job.localFile, job.path, bytes, QDateTime::currentDateTime())
						          : there.isOpen() ? tr("it was changed on this computer as it came")
						                           : there.errorString();
					if (!notKept.isEmpty())
						DeviceBytes::forget(job.localFile);
				}
				if (changed)
					stays();
				else if (!written)
					end(job, State::Failed,
					    tr("Could not write %1: %2")
					        .arg(QDir::toNativeSeparators(job.localFile), job.file.errorString()));
				else if (job.size != 0 && received > job.size)
					end(job, State::Saved,
					    tr("Saved %1. The device listed %2; the file grew while it was read.")
					        .arg(DeviceFilesModel::sizeText(received),
					             DeviceFilesModel::sizeText(job.size)));
				else {
					// The static generators take a downloaded descriptor for the
					// device's: one that is not the descriptor read at connect
					// says so, and keeps its row.
					const auto otherDescriptor = descriptorNote(job.path, job.localFile);
					job.leaves = job.opening && notKept.isEmpty() && otherDescriptor.isEmpty();
					auto line = !notKept.isEmpty()
					                ? tr("Opened · the device's bytes were not kept: %1").arg(notKept)
					            : job.opening ? tr("Opened")
					                          : tr("Saved");
					if (!otherDescriptor.isEmpty())
						line = tr("%1 · %2").arg(line, otherDescriptor);
					end(job, State::Saved, line);
				}
			} else {
				const auto writeError = job.file.errorString();
				discard(job.file);
				switch (state) {
					case files::ReadState::Cancelled:
						// The session cancels too what is on its way when it ends: that is nobody's wish.
						if (job.cancelRequested)
							end(job, State::Cancelled, tr("Cancelled, nothing saved"));
						else
							end(job, State::Failed, tr("the connection dropped"));
						break;
					case files::ReadState::SinkStopped:
						end(job, State::Failed,
						    tr("Could not write %1: %2")
						        .arg(QDir::toNativeSeparators(job.localFile), writeError));
						break;
					case files::ReadState::Refused:
						end(job, State::Failed, readFailure(state, job.reader->clientStatus(), job.reader->deviceStatus()));
						break;
					case files::ReadState::NotReadable:
						end(job, State::Failed, tr("the device does not allow reading it"));
						break;
					case files::ReadState::Malformed:
						end(job, State::Failed, tr("the device's answers were not valid"));
						break;
					case files::ReadState::Stalled:
						end(job, State::Failed, tr("the device stopped sending the file"));
						break;
					default:
						end(job, State::Failed,
						    job.reader->clientStatus() == client::Status::Timeout
						        ? tr("the device did not answer in time")
						        : tr("the connection dropped"));
						break;
				}
			}
			job.reader.reset();
			if (!complete(static_cast<int>(row)))
				return;
			const QPointer<DeviceFileTransfers> alive(this);
			startNext();
			if (alive)
				Q_EMIT summaryChanged();
			return;
		}
		if (now - job.publishedMs >= publishEveryMs)
			if (!publish(static_cast<int>(row)))
				return;
	}
}

void DeviceFileTransfers::end(Job& job, State state, QString result)
{
	job.state = state;
	job.result = std::move(result);
}

void DeviceFileTransfers::leave(quint64 ended)
{
	const auto at = std::find_if(jobs_.begin(), jobs_.end(),
	                             [ended](const auto& job) { return job->id == ended; });
	// Only once a tab showed the file: one closed while it was read leaves
	// the row as the file's only trace.
	if (at == jobs_.end() || !(*at)->leaves || !(*at)->viewerTold || (*at)->active())
		return;
	const auto row = static_cast<int>(at - jobs_.begin());
	const QPointer<DeviceFileTransfers> alive(this);
	beginRemoveRows({}, row, row);
	if (!alive)
		return;
	jobs_.erase(at);
	endRemoveRows();
}

bool DeviceFileTransfers::publish(int row)
{
	Notification notifying(this);
	const QPointer<DeviceFileTransfers> alive(this);
	auto& job = *jobs_[static_cast<std::size_t>(row)];
	job.publishedMs = clock_.elapsed();
	const auto changed = index(row);
	Q_EMIT dataChanged(changed, changed);
	if (!alive)
		return false;
	// Those behind it say what they wait for.
	for (int waiting = 0; waiting < rowCount(); ++waiting) {
		if (jobs_[static_cast<std::size_t>(waiting)]->state != State::Waiting)
			continue;
		Q_EMIT dataChanged(index(waiting), index(waiting), {WaitingForRole});
		if (!alive)
			return false;
	}
	Q_EMIT summaryChanged();
	if (!alive)
		return false;
	// A file read to be shown: its tab follows, then shows it or says why not.
	if (!job.opening || job.viewerTold || !job.viewer)
		return true;
	auto* content = job.viewer->contentFor(job.localFile);
	if (!content)
		return true;
	if (job.active())
		content->setReading(data(changed, ProgressRole).toReal(), data(changed, FiguresRole).toString());
	else {
		job.viewerTold = true;
		content->finishReading(job.state == State::Saved, job.result);
	}
	return !alive.isNull();
}

bool DeviceFileTransfers::complete(int row)
{
	Notification notifying(this);
	const QPointer<DeviceFileTransfers> alive(this);
	const auto id = jobs_[static_cast<std::size_t>(row)]->id;
	const auto state = jobs_[static_cast<std::size_t>(row)]->state;
	const auto result = jobs_[static_cast<std::size_t>(row)]->result;
	if (!publish(row))
		return false;
	Q_EMIT finished(row, state, result);
	if (!alive)
		return false;
	leave(id);
	return !alive.isNull();
}

QString DeviceFileTransfers::descriptorNote(const QString& path, const QString& localFile) const
{
	if (!session_)
		return {};
	const auto storage = session_->storage();
	if (!storage || !storage->schema.valid())
		return {};
	return descriptorNote(path, localFile, storage->descriptor);
}

QString DeviceFileTransfers::descriptorNote(const QString& path, const QString& localFile, const QByteArray& connectedBytes)
{
	if (path != QStringLiteral("/telemetry/descriptor.bin"))
		return {};
	QFile file(localFile);
	const auto read = file.open(QIODevice::ReadOnly)
	                      ? FileContent::descriptorFingerprint(file.read(24))
	                      : QString{};
	const auto connected = FileContent::descriptorFingerprint(connectedBytes);
	if (connected.isEmpty() || read == connected)
		return {};
	return read.isEmpty() ? tr("not a descriptor, unlike the one read at connect (%1)").arg(connected)
	                      : tr("its fingerprint %1 is not the one read at connect (%2): connect again")
	                            .arg(read, connected);
}

QString DeviceFileTransfers::readProblem(const Job& job) const
{
	if (!session_ || !session_->filesSupported() || job.generation != sessionGeneration_)
		return tr("Not downloaded: the connection changed; start a new download from the current device");
	const auto paths = session_->discoveredPaths();
	if (job.fileIndex < 0 || job.fileIndex >= paths.size() || paths[job.fileIndex] != job.path)
		return tr("Not downloaded: the device's list of files changed; select the file again");
	// Windows names are case-insensitive and sanitising a device name may
	// merge two different paths. Refuse either ambiguous file instead of
	// silently replacing a different download under the same local name.
	const auto mapped = localPathFor(QDir::rootPath(), job.path).toCaseFolded();
	for (const auto& path : paths)
		if (path != job.path && localPathFor(QDir::rootPath(), path).toCaseFolded() == mapped)
			return tr("Not downloaded: %1 and %2 would have the same local name").arg(job.path, path);
	return {};
}

void DeviceFileTransfers::cancel(int row)
{
	if (row < 0 || row >= static_cast<int>(jobs_.size()))
		return;
	auto& job = *jobs_[static_cast<std::size_t>(row)];
	if (job.state == State::Waiting) {
		end(job, State::Cancelled, job.upload ? tr("Cancelled") : tr("Cancelled, nothing saved"));
		(void)complete(row);
	} else if (job.state == State::Reading && job.reader) {
		job.cancelRequested = true;
		job.reader->cancel();
		schedulePoll();
	} else if (job.state == State::Writing) {
		job.cancelRequested = true;
		schedulePoll();
	}
}

bool DeviceFileTransfers::retry(int row, bool overwrite)
{
	if (row < 0 || row >= static_cast<int>(jobs_.size()))
		return false;
	auto& job = *jobs_[static_cast<std::size_t>(row)];
	if (notificationDepth_ != 0)
		return false;
	if (job.upload && writeAgain_)
		if (const auto asked = writeAgain_(QString::number(job.id)))
			return *asked;
	if (job.generation != sessionGeneration_) {
		job.result = tr("Not tried again: the connection is another one now. Choose the file again.");
		(void)publish(row);
		return false;
	}
	if (job.active() || job.state == State::Saved ||
	    (job.state == State::Written && job.outcome != Outcome::NotChecked) || !session_ ||
	    !session_->filesSupported() || (job.upload && !allowChanges_))
		return false;
	// The same row starts again from the first byte, under the same name.
	job.state = State::Waiting;
	job.cancelRequested = false;
	++job.tries;
	if (std::exchange(job.foundOther, false))
		job.place = Place::of(job.localFile);
	job.result.clear();
	job.lastReceived = 0;
	job.pieces = 0;
	job.rate = 0;
	job.shownLeft = -1;
	job.publishedMs = -1000;
	job.sent = 0;
	if (job.upload) {
		job.overwrite = job.overwrite || overwrite;
		job.outcome = Outcome::None;
		job.local = QByteArray();
		if (QFile copy(job.localFile); copy.open(QIODevice::ReadOnly))
			job.local = copy.readAll();
	}
	if (job.opening && job.viewer) {
		// A read for the viewer tells its tab again from the start: reading,
		// then the file or why not - and its row leaves once the tab shows it.
		job.viewerTold = false;
		job.leaves = false;
		const auto id = job.id;
		const QPointer<DeviceFileTransfers> alive(this);
		const QPointer<OpenFiles> shown(job.viewer);
		const auto localFile = job.localFile;
		const auto devicePath = job.path;
		shown->reading(localFile, devicePath);
		if (!alive || !shown)
			return false;
		const auto at = std::find_if(jobs_.begin(), jobs_.end(), [id](const auto& other) { return other->id == id; });
		if (at == jobs_.end())
			return false;
		row = static_cast<int>(at - jobs_.begin());
	}
	if (!publish(row))
		return false;
	startNext();
	return true;
}

void DeviceFileTransfers::cancelAll()
{
	const QPointer<DeviceFileTransfers> alive(this);
	for (int row = static_cast<int>(jobs_.size()) - 1; row >= 0; --row) {
		cancel(row);
		if (!alive)
			return;
	}
}

void DeviceFileTransfers::clearFinished()
{
	if (notificationDepth_ != 0) {
		clearQueued_ = true;
		return;
	}
	const QPointer<DeviceFileTransfers> alive(this);
	for (int row = static_cast<int>(jobs_.size()) - 1; row >= 0; --row) {
		if (jobs_[static_cast<std::size_t>(row)]->active())
			continue;
		beginRemoveRows({}, row, row);
		if (!alive)
			return;
		jobs_.erase(jobs_.begin() + row);
		endRemoveRows();
		if (!alive)
			return;
	}
	Q_EMIT summaryChanged();
}

void DeviceFileTransfers::forget(const QStringList& ids)
{
	if (notificationDepth_ != 0) {
		forgetQueued_ += ids;
		return;
	}
	const QPointer<DeviceFileTransfers> alive(this);
	for (const auto& id : ids) {
		const int row = rowOfId(id);
		if (row < 0 || jobs_[static_cast<std::size_t>(row)]->active())
			continue;
		beginRemoveRows({}, row, row);
		if (!alive)
			return;
		jobs_.erase(jobs_.begin() + row);
		endRemoveRows();
		if (!alive)
			return;
	}
	Q_EMIT summaryChanged();
}

QString DeviceFileTransfers::figures(quint64 received, quint64 size, double rate,
                                     double secondsLeft, bool rateTrusted)
{
	if (size != 0 && received > size)
		return tr("%1 (more than the listed %2: the file is growing)")
		    .arg(DeviceFilesModel::sizeText(received), DeviceFilesModel::sizeText(size));
	QString text = size != 0 ? pairInUnit(received, size) : DeviceFilesModel::sizeText(received);
	if (rateTrusted && rate > 0)
		text = joined(text, rateText(rate));
	if (secondsLeft > 0)
		text = joined(text, leftText(secondsLeft));
	return text;
}

bool DeviceFileTransfers::stalled(const Job& job) const
{
	return job.pieces > 0 && clock_.elapsed() - job.dataMs >= 3000;
}

bool DeviceFileTransfers::rateTrusted(const Job& job) const
{
	return clock_.elapsed() - job.startedMs >= 2000 && job.pieces >= 3 && job.rate > 0;
}

// Of a read that takes longer than ten seconds; -1 otherwise.
double DeviceFileTransfers::secondsLeft(Job& job) const
{
	const auto received = job.received();
	if (!rateTrusted(job) || job.size <= received)
		return -1;
	const double estimate = static_cast<double>(job.size - received) / job.rate;
	if (static_cast<double>(clock_.elapsed() - job.startedMs) / 1000.0 + estimate <= 10)
		return -1;
	// Moves only by a tenth or more, so it never jitters upwards.
	if (job.shownLeft < 0 || std::abs(estimate - job.shownLeft) >= 0.1 * job.shownLeft)
		job.shownLeft = estimate;
	return job.shownLeft;
}

int DeviceFileTransfers::rowCount(const QModelIndex& parent) const
{
	return parent.isValid() ? 0 : static_cast<int>(jobs_.size());
}

QVariant DeviceFileTransfers::data(const QModelIndex& index, int role) const
{
	if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(jobs_.size()))
		return {};
	auto& job = *jobs_[static_cast<std::size_t>(index.row())];
	const auto received = job.received();
	switch (role) {
		case IdRole:
			return QString::number(job.id);
		case Qt::DisplayRole:
		case NameRole:
			return called(job);
		case PathRole:
			return job.path;
		case LocalPathRole:
			return QDir::toNativeSeparators(job.localFile);
		case StateRole:
			return static_cast<int>(job.state);
		case ReceivedRole:
			return QVariant::fromValue<qulonglong>(received);
		case SizeRole:
			return QVariant::fromValue<qulonglong>(job.size);
		case ProgressRole:
			if (job.state == State::Saved || job.state == State::Written)
				return 1.0;
			if (job.state == State::Writing)
				return job.step != Step::Save && job.size > 0 && received <= job.size
				           ? static_cast<double>(received) / static_cast<double>(job.size)
				           : -1.0;
			if (job.state == State::Waiting)
				return 0.0;
			return job.size > 0 && received <= job.size
			           ? static_cast<double>(received) / static_cast<double>(job.size)
			           : -1.0;
		case FiguresRole: {
			if (job.state == State::Writing) {
				switch (job.step) {
					case Step::Check:
						return joined(tr("checking"), pairInUnit(received, job.size));
					case Step::Write:
						return pairInUnit(received, job.size);
					case Step::Save:
						return tr("asking the device to keep it");
					case Step::Verify:
						return joined(tr("reading it back to check"), pairInUnit(received, job.size));
				}
			}
			if (job.state != State::Reading)
				return job.state == State::Waiting ? tr("waiting") : QString{};
			if (stalled(job))
				return joined(figures(received, job.size, 0, -1, false), tr("waiting for the device…"));
			return figures(received, job.size, job.rate, secondsLeft(job), rateTrusted(job));
		}
		case AmountRole:
			return job.state == State::Reading ? figures(received, job.size, 0, -1, false) : QString{};
		case TimeLeftRole: {
			if (job.state != State::Reading)
				return QString{};
			if (stalled(job))
				return tr("waiting for the device…");
			const auto left = secondsLeft(job);
			return left > 0 ? leftText(left) : QString{};
		}
		case ResultRole:
			return job.result;
		case ActiveRole:
			return job.active();
		case OpeningRole:
			return job.opening;
		case UploadRole:
			return job.upload;
		case OutcomeRole:
			return static_cast<int>(job.outcome);
		case StepRole:
			return static_cast<int>(job.step);
		case TriesRole:
			return job.tries;
		case WaitingForRole:
			return job.state == State::Waiting ? runningText() : QString{};
		default:
			return {};
	}
}

QHash<int, QByteArray> DeviceFileTransfers::roleNames() const
{
	return {{NameRole, "name"},         {PathRole, "path"},       {LocalPathRole, "localPath"},
	        {StateRole, "state"},       {ReceivedRole, "received"}, {SizeRole, "size"},
	        {ProgressRole, "progress"}, {FiguresRole, "figures"},   {ResultRole, "result"},
	        {ActiveRole, "active"},     {OpeningRole, "opening"},   {UploadRole, "upload"},
	        {OutcomeRole, "outcome"},   {StepRole, "step"},       {IdRole, "id"},
	        {TriesRole, "tries"},       {WaitingForRole, "waitingFor"},
	        {AmountRole, "amount"},     {TimeLeftRole, "timeLeft"}};
}
} // namespace telemetry::ux
