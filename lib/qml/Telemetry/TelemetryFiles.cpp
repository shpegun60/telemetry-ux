/*
 * @file TelemetryFiles.cpp
 * @brief The files of a session's device: their copies here, the questions before one is replaced, what became of each.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "TelemetryFiles.hpp"
#include "FileDifference.hpp"
#include "TelemetryLog.hpp"
#include "TelemetrySession.hpp"
#include <Telemetry/UX/CalledAmong.hpp>
#include <Telemetry/UX/DeviceBytes.hpp>
#include <Telemetry/UX/DeviceHere.hpp>
#include <Telemetry/UX/DeviceNames.hpp>
#include <Telemetry/UX/EventLog.hpp>
#include <Telemetry/UX/SameDevice.hpp>
#include <Telemetry/UX/TelemetryCodecs.hpp>
#include <integration/qt/ConnectionSession.hpp>
#include <QtCore/QCryptographicHash>
#include <QtCore/QDir>
#include <QtCore/QDirIterator>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QLocale>
#include <QtCore/QMetaMethod>
#include <QtCore/QPointer>
#include <QtCore/QSaveFile>
#include <Telemetry/UX/DiskWork.hpp>
#include <Telemetry/UX/SamePlace.hpp>
#include <Telemetry/UX/LineReaders.hpp>
#include <QtCore/QStandardPaths>
#include <QtCore/QTimer>
#include <QtCore/QUrl>
#include <QtGui/QGuiApplication>
#include <algorithm>
#include <utility>

namespace telemetry::ux {
using integration::qt::ConnectionSession;
using State = DeviceFileTransfers::State;

namespace {
QString nameOf(const QString& path)
{
	return path.section(QLatin1Char('/'), -1);
}

// "14:20", with the date when it is not today's, in the computer's own form.
QString timeOf(const QDateTime& at)
{
	const QLocale locale;
	return at.date() == QDate::currentDate() ? locale.toString(at.time(), QLocale::ShortFormat) : locale.toString(at, QLocale::ShortFormat);
}

// In the program's own data folder, or "" where the system names none.
QString inOwnFolder(const QString& name)
{
	const auto data = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
	return data.isEmpty() ? QString{} : QDir::cleanPath(QDir(data).filePath(name));
}

// The same place whatever it is called: by the real name of what is there of it already. A folder at a time, for a junction
// of Windows is no link for canonicalFilePath().
QString realPath(const QString& path, int links = 40)
{
	const QFileInfo info(QDir::cleanPath(QFileInfo(path).absoluteFilePath()));
	const auto above = info.absolutePath();
	if (above == info.absoluteFilePath())
		return above;
	if (links > 0)
		if (const auto to = info.isJunction() ? info.junctionTarget() : info.isSymbolicLink() ? info.symLinkTarget() : QString{}; !to.isEmpty())
			return realPath(to, links - 1);
	const auto real = QDir(realPath(above, links)).filePath(info.fileName());
	const auto named = QFileInfo(real).canonicalFilePath();
	return named.isEmpty() ? real : named;
}

QByteArray sumOf(const QString& path)
{
	QFile file(path);
	QCryptographicHash sum(QCryptographicHash::Sha256);
	return file.open(QIODevice::ReadOnly) && sum.addData(&file) ? sum.result() : QByteArray{};
}

bool isBelow(QString folder, const QString& file)
{
	// "C:/" and "/" have theirs already.
	if (folder.endsWith(QLatin1Char('/')))
		folder.chop(1);
	return file.size() > folder.size() && file.at(folder.size()) == QLatin1Char('/') && ux::disk::samePlace(file.first(folder.size()), folder);
}

QString wholePath(const QString& path)
{
	return QDir::cleanPath(QFileInfo(path).absoluteFilePath());
}

// Two ways to write one place; of files that are not there too.
bool samePlace(const QString& one, const QString& other)
{
	return wholePath(one) == wholePath(other) || (QFileInfo::exists(one) && QFileInfo::exists(other) && QFileInfo(one) == QFileInfo(other));
}

// By its name, or by where that really is: a folder in there may be a link to another place, and a way to it one from elsewhere.
bool isInside(const QString& folder, const QString& file)
{
	return isBelow(wholePath(folder), wholePath(file)) || isBelow(realPath(folder), realPath(file));
}

// Where the links among the copies lead to: what is there is a copy too.
QStringList linkedPlaces(const QString& folder)
{
	QStringList out;
	for (const auto& each : QDir(folder).entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot)) {
		if (each.isJunction() || each.isSymbolicLink())
			out.append(realPath(each.filePath()));
		else if (each.isDir())
			out.append(linkedPlaces(each.filePath()));
	}
	return out;
}

bool isAmong(const QString& root, const QStringList& places, const QString& file)
{
	if (!root.isEmpty() && isInside(root, file))
		return true;
	const auto real = places.isEmpty() ? QString{} : realPath(file);
	return std::any_of(places.begin(), places.end(), [&real](const QString& place) { return real == place || isBelow(place, real); }) ||
	       !DeviceBytes::devicePathOf(file).isEmpty();
}

QString keyOf(const QString& id)
{
	return QStringLiteral("transfer:") + id;
}

QString idOf(const QString& key)
{
	return key.section(QLatin1Char(':'), 1);
}

// A folder that is called by this device's ID, whatever its name was then: "Pump 3 [L-0001]", "L-0001".
bool isFolderOf(const QString& id, const QString& folder)
{
	return !id.isEmpty() && (folder.compare(id, Qt::CaseInsensitive) == 0 || folder.endsWith(QStringLiteral(" [%1]").arg(id), Qt::CaseInsensitive));
}

QString nativeOf(const QString& path)
{
	return QDir::toNativeSeparators(path);
}

QString placeOf(const QString& said)
{
	return said.startsWith(QStringLiteral("file:")) ? QUrl(said).toLocalFile() : said;
}

bool sameBytes(const QString& one, const QString& other)
{
	QFile a(one), b(other);
	if (!a.open(QIODevice::ReadOnly) || !b.open(QIODevice::ReadOnly) || a.size() != b.size())
		return false;
	while (!a.atEnd()) {
		constexpr qint64 piece = 1024 * 1024;
		const auto bytes = a.read(piece);
		if (bytes.isEmpty() || bytes != b.read(piece))
			return false;
	}
	return true;
}

const QString versions = QStringLiteral("/device versions/");
// What a person wrote to the device, which has another one now: no version of the device's.
const QString written = QStringLiteral("/your versions/");
// Behind the time of one that was the copy until a person made another one of it.
const QString copyMark = QStringLiteral(" copy");

// What a file under the copies is, "<device>/cfg/settings.csv" or "<device>/device versions/<which>/cfg/settings.csv".
struct Kept {
	// The device's folder, whole; and the file in it, "/cfg/settings.csv".
	QString folder, rest;
	// Of a version "latest", the device's own file as it was read last beside a copy, or its time; "" for the copy itself. `yours`: a person wrote it to the device.
	QString which;
	bool yours = false;

	QString copy() const { return folder + rest; }
	bool wasCopy() const { return yours && which.endsWith(copyMark); }
};
std::optional<Kept> keptOf(const QString& root, const QString& file)
{
	const auto parts = root.isEmpty() ? QStringList{} : QDir(root).relativeFilePath(file).split(QLatin1Char('/'));
	if (parts.size() < 2 || parts[0] == QStringLiteral("..") || QDir::isAbsolutePath(parts[0]))
		return {};
	const auto kind = QLatin1Char('/') + parts[1] + QLatin1Char('/');
	const bool yours = kind == written, version = parts.size() > 3 && (yours || kind == versions);
	return Kept{root + QLatin1Char('/') + parts[0], QLatin1Char('/') + parts.mid(version ? 3 : 1).join(QLatin1Char('/')), version ? parts[2] : QString{}, version && yours};
}
// "2026-12-31 14-20-05", and " (2)" where there were two in one second.
QDateTime timeOfVersion(const QString& which)
{
	return QDateTime::fromString(which.left(19), QStringLiteral("yyyy-MM-dd HH-mm-ss"));
}
} // namespace

QString TelemetryFiles::called(const QString& path) const
{
	auto all = connection_.discoveredPaths();
	// Those that are open too: there may be no device.
	for (int row = 0; opened_ && row < opened_->rowCount(); ++row)
		all.append(opened_->data(opened_->index(row), OpenFiles::DevicePathRole).toString());
	return calledAmong(path, all);
}

bool TelemetryFiles::Stand::asks() const
{
	return edited || (state.value(QStringLiteral("exists")).toBool() &&
	                  (!state.value(QStringLiteral("known")).toBool() || state.value(QStringLiteral("differs")).toLongLong() > 0));
}

// Nothing that waits is looked at while one is: whoever hears of it may ask for another.
class TelemetryFiles::Deciding {
public:
	explicit Deciding(TelemetryFiles& files) : files_(&files), before_(std::exchange(files.deciding_, true))
	{}
	~Deciding()
	{
		if (files_)
			files_->deciding_ = before_;
	}
	Q_DISABLE_COPY_MOVE(Deciding)

private:
	QPointer<TelemetryFiles> files_;
	const bool before_;
};

TelemetryFiles::TelemetryFiles(TelemetrySession& session, TelemetryLog& log, bool says)
    : QObject(&session), session_(session), connection_(*session.connection()), log_(log), says_(says)
{
	there_ = there();
	number_ = there_ ? 1 : 0;
	saidAvailable_ = available();
	said_ = problem();
	connect(&connection_, &ConnectionSession::stateChanged, this, &TelemetryFiles::connectionChanged);
	connect(&connection_, &ConnectionSession::identityChanged, this, &TelemetryFiles::moved);
	connect(&DeviceNames::instance(), &DeviceNames::changed, this, &TelemetryFiles::calledOtherwise);
	connect(&connection_, &ConnectionSession::progressed, this, [this] {
		if (!writing_.isEmpty())
			(void)othersAsk();
	});
	connect(&session_, &TelemetrySession::allowChangesChanged, this, [this] {
		const QPointer<TelemetryFiles> alive(this);
		if (transfers_)
			transfers_->setAllowChanges(session_.allowChanges());
		if (alive)
			Q_EMIT writingChanged();
	});
	connect(log_.problems(), &ProblemsModel::fixAsked, this, &TelemetryFiles::tryAgain);
	connect(log_.problems(), &ProblemsModel::alsoAsked, this, [this](const QString& key) {
		if (const auto ways = raised_.contains(key) ? troubleAt(idOf(key)).ways : QList<std::pair<QString, QString>>{}; ways.size() > 1)
			(void)pressed(idOf(key), [this, id = idOf(key), way = ways[1].first] { return goOn(id, way); });
	});
	// After a break everything else has its turn first: who it is, its list. And a program that asks by itself every two seconds or more often has been seen by then.
	checkSoon_.setSingleShot(true);
	checkSoon_.setInterval(2000);
	connect(&checkSoon_, &QTimer::timeout, this, &TelemetryFiles::lookAgain);
	connect(this, &TelemetryFiles::questionChanged, &checkSoon_, qOverload<>(&QTimer::start));
}

TelemetryFiles::~TelemetryFiles()
{
	// Nothing is told to an object that is going, and nobody is left to try again.
	for (QObject* each : std::initializer_list<QObject*>{list_.get(), transfers_.get(), opened_.get(), &connection_, &session_, log_.problems()})
		if (each)
			disconnect(each, nullptr, this, nullptr);
	for (const auto& key : std::as_const(raised_))
		log_.problems()->withdraw(key);
	// What was given to be kept is on the disk before this is gone.
	disk::finish();
}

QString TelemetryFiles::folder() const
{
	return folder_ ? *folder_ : inOwnFolder(QStringLiteral("devices"));
}

void TelemetryFiles::setFolder(const QString& folder)
{
	auto place = placeOf(folder).trimmed();
	if (!place.isEmpty())
		place = QFileInfo(place).isAbsolute() ? QDir::cleanPath(QDir::fromNativeSeparators(place)) : inOwnFolder(place);
	if (folder_ && *folder_ == place)
		return;
	const bool differs = this->folder() != place;
	folder_ = place;
	if (!differs)
		return;
	const QPointer<TelemetryFiles> alive(this);
	Q_EMIT folderChanged();
	// What is on its way into the folder of before.
	const auto ids = alive ? reading_.keys() : QStringList{};
	for (const auto& id : ids)
		if (const int row = alive ? transfers_->rowOfId(id) : -1; row >= 0 && transfers_->stateAt(row) <= int(State::Reading) && !mayOpen(transfers_->localFileAt(row)).isEmpty())
			transfers_->cancel(row);
	if (alive)
		moved();
}

QString TelemetryFiles::deviceLabel() const
{
	if (!label_.isEmpty())
		return label_;
	const auto where = session_.place();
	return where.isEmpty() ? tr("Unnamed device") : where;
}

void TelemetryFiles::setDeviceLabel(const QString& label)
{
	if (label_ == label)
		return;
	label_ = label;
	const QPointer<TelemetryFiles> alive(this);
	Q_EMIT deviceLabelChanged();
	if (alive)
		moved();
}

bool TelemetryFiles::there() const
{
	return connection_.filesSupported();
}

bool TelemetryFiles::known() const
{
	return there() && connection_.identityState() != ConnectionSession::IdentityState::Reading;
}

bool TelemetryFiles::unsaid() const
{
	// The folder is found by the device's ID, so what lies in it was read from one with the same; or from one without, as this.
	const DeviceSaid it{.id = connection_.deviceId()};
	return known() && sameDevice(it, it) == SameDevice::NotSaid;
}

// Two boards that change places at one address have one folder here, and nothing in it tells them apart.
QString TelemetryFiles::unsureOf(const QString& copy, const QString& path) const
{
	const auto record = DeviceBytes::find(copy);
	if (!record || record->devicePath != path)
		return tr("This device does not say which one it is, and what your copy was read from is not known.");
	const auto when = timeOf(record->readAt);
	const auto where = place();
	return (record->written ? tr("This device does not say which one it is: your copy was written at %1 to %2.")
	                        : tr("This device does not say which one it is: your copy was read at %1 from %2."))
	    .arg(when, where.isEmpty() ? tr("what was connected then") : tr("what was on %1 then").arg(where));
}

bool TelemetryFiles::available() const
{
	return there() && !connection_.discoveredPaths().isEmpty();
}

QString TelemetryFiles::problem() const
{
	if (!refusal_.isEmpty())
		return refusal_;
	if (available())
		return list_ && !list_->problem().isEmpty() ? tr("Could not read the list of files: %1.").arg(list_->problem()) : QString{};
	return there() || connection_.ready() ? tr("This device has no files.") : tr("No device is connected.");
}

void TelemetryFiles::tell()
{
	const bool was = std::exchange(saidAvailable_, available());
	const auto now = problem();
	if (was == saidAvailable_ && said_ == now)
		return;
	said_ = now;
	Q_EMIT stateChanged();
}

DeviceFilesModel* TelemetryFiles::list()
{
	if (!list_) {
		list_ = std::make_unique<DeviceFilesModel>(&connection_);
		connect(list_.get(), &DeviceFilesModel::stateChanged, this, [this] {
			const QPointer<TelemetryFiles> alive(this);
			tell();
			if (alive)
				look();
			if (alive)
				Q_EMIT writingChanged();
			// A write waits for the list: what the device lets be written stands there.
			if (alive)
				next();
			if (alive)
				checkSoon_.start();
		});
		// In a turn of its own: a panel that asks for the list is in the middle of being made.
		QTimer::singleShot(0, this, [this] {
			const QPointer<TelemetryFiles> alive(this);
			Q_EMIT usedChanged();
			if (alive)
				look();
		});
	}
	return list_.get();
}

DeviceFileTransfers* TelemetryFiles::transfers()
{
	if (!transfers_) {
		transfers_ = std::make_unique<DeviceFileTransfers>(&connection_);
		// Each copy is compared against the device's bytes it was read from.
		transfers_->setKeepDeviceBytes(true);
		transfers_->setAllowChanges(session_.allowChanges());
		transfers_->setMayOpen([this](const QString&, const QString& file) { return mayOpen(file); });
		transfers_->setBeforeReplace([this](const QString& id, const QString& file) { return keepEarlier(id, file); });
		transfers_->setBeforeWrite([this](const QString& id, const QString& file, const QString& path, const QByteArray& device) { return keepBefore(id, file, path, device); });
		transfers_->setWriteAgain([this](const QString& id) { return writing_.contains(id) ? std::optional(pressed(id, [this, id] { return writeAgain(id); })) : std::nullopt; });
		connect(transfers_.get(), &DeviceFileTransfers::finished, this, &TelemetryFiles::ended);
		connect(transfers_.get(), &DeviceFileTransfers::allowChangesChanged, this, [this] {
			const QPointer<TelemetryFiles> alive(this);
			offerAll();
			if (alive)
				Q_EMIT writingChanged();
		});
		connect(transfers_.get(), &DeviceFileTransfers::dataChanged, this, &TelemetryFiles::offerAll);
		connect(transfers_.get(), &DeviceFileTransfers::rowsRemoved, this, &TelemetryFiles::cleared);
		connect(transfers_.get(), &DeviceFileTransfers::summaryChanged, this, &TelemetryFiles::lookOnTheWay);
		connect(transfers_.get(), &DeviceFileTransfers::lookProgressed, this, [this] {
			// Under a second nobody is told; and then twice a second at most.
			if (checking_.isEmpty() || checkTime_.elapsed() < checkQuietMs || (checkSaid_.isValid() && checkSaid_.elapsed() < 500))
				return;
			checkSaid_.start();
			sayTrouble(checking_);
		});
	}
	return transfers_.get();
}

OpenFiles* TelemetryFiles::opened()
{
	if (!opened_) {
		opened_ = std::make_unique<OpenFiles>();
		installTelemetryCodecs(*opened_);
		opened_->setReferenceLookup(DeviceBytes::lookup());
		// The connection's own files are nobody's to edit: the firmware makes the descriptor, a rename writes the identity.
		opened_->setCalledLookup([this](const QString& path) { return called(path); });
		opened_->setReadOnlyLookup([this](const QString& path) {
			if (!connection_.protocolFile(path))
				return QString{};
			return path == QStringLiteral("/telemetry/descriptor.bin") ? tr("Read-only: the device's firmware makes %1.").arg(called(path))
			       : path == QStringLiteral("/telemetry/identity.bin") ? tr("Read-only: %1 holds the device's name.").arg(called(path))
			                                                           : tr("Read-only: %1 is one of the connection's own files.").arg(called(path));
		});
		opened_->setShownOnlyLookup([this](const QString& file) {
			const auto kept = keptOf(folder(), file);
			return !kept || kept->which.isEmpty() ? QString{} : kept->wasCopy() ? tr("Read-only: this is kept as your copy was.") : kept->yours ? tr("Read-only: this is kept as you wrote it to the device.")
			       : kept->which == QStringLiteral("latest") ? tr("Read-only: this is the device's file, as it was read beside your copy.") : tr("Read-only: this is kept as the device had it.");
		});
		connectTelemetryDevice(*opened_, &connection_, list(), [this] {
			const auto kept = folder();
			return kept.isEmpty() ? QStringList{} : QStringList{kept};
		});
		connect(opened_.get(), &OpenFiles::fileSaved, this, [this] {
			const QPointer<TelemetryFiles> alive(this);
			list_->refreshCopies();
			if (alive)
				Q_EMIT copiesChanged();
		});
		connect(opened_.get(), &OpenFiles::rowsInserted, this, [this](const QModelIndex&, int first, int last) {
			for (int row = first; row <= last; ++row)
				if (auto* content = qobject_cast<FileContent*>(opened_->data(opened_->index(row), OpenFiles::ContentRole).value<QObject*>()))
					// Its edits are gone: what another program wrote meanwhile can be seen. Or they are there again.
					connect(content, &FileContent::editChanged, this, [this, content, was = content->modified()]() mutable {
						if (std::exchange(was, content->modified()) != content->modified())
							QMetaObject::invokeMethod(this, &TelemetryFiles::copiesChanged, Qt::QueuedConnection);
						if (!content->modified())
							QMetaObject::invokeMethod(this, [this, it = QPointer<FileContent>(content)] { follow(it); }, Qt::QueuedConnection);
					});
		});
		connect(qGuiApp, &QGuiApplication::focusWindowChanged, this, [this](const QWindow* window) {
			if (window)
				follow();
		});
	}
	return opened_.get();
}

TelemetryFiles::Listed TelemetryFiles::find(const QString& path) const
{
	if (list_)
		if (const auto file = list_->fileAt(list_->indexOfPath(path)); !file.isEmpty())
			return {file.value(QStringLiteral("fileIndex")).toInt(), file.value(QStringLiteral("size")).toULongLong()};
	return {static_cast<int>(connection_.discoveredPaths().indexOf(path)), 0};
}

bool TelemetryFiles::refuse(const QString& why)
{
	const QPointer<TelemetryFiles> alive(this);
	// Pressed again and again it is one line that counts.
	if (!why.isEmpty() && says_)
		log_.lines()->post({.severity = Severity::Error, .source = tr("Files"), .text = why, .join = true});
	if (!alive)
		return false;
	refusal_ = why;
	tell();
	return false;
}

// In a list of problems or of transfers, where nobody hears what a call answers: it asks, or begins, or says why not.
bool TelemetryFiles::pressed(const QString& id, const std::function<bool()>& way)
{
	const QPointer<TelemetryFiles> alive(this);
	const auto at = writing_.constFind(id);
	const auto copy = at == writing_.cend() ? QString{} : copyNow(*at);
	(void)refuse({});
	const bool begun = alive && way();
	if (alive && !begun && !refusal_.isEmpty())
		Q_EMIT refused(refusal_, copy);
	return begun;
}

void TelemetryFiles::giveUp(const Wanted& wanted, const QString& why)
{
	const auto words = notBegun(wanted, why);
	const bool told = wanted.number != 0 && wanted.number == calling_;
	refused_ = refused_ || told;
	const QPointer<TelemetryFiles> alive(this);
	refuse(words);
	for (const auto& path : wanted.paths)
		// A second one for a file that is on its way: the end of that is the end of both.
		if (alive && !told && !(wanted.how == How::Write && onTheWay_.contains(path)))
			Q_EMIT finished(path, words);
	if (alive && !told && wanted.button)
		Q_EMIT refused(words, {});
}

QString TelemetryFiles::notBegun(const Wanted& wanted, const QString& why) const
{
	return (wanted.how == How::Into    ? tr("%1 not downloaded: %2.")
	        : wanted.how == How::Write ? tr("%1 was not written: %2.")
	                                   : tr("%1 was not opened: %2."))
	    .arg(wanted.paths.size() == 1 ? called(wanted.path()) : tr("%L1 device files").arg(wanted.paths.size()), why);
}

// Why no file can be had at all, "" while they can.
QString TelemetryFiles::absence() const
{
	return there()                 ? QString{}
	       : connection_.ready() ? tr("this device has no files")
	       : ended_                ? tr("the connection ended")
	                               : tr("no device is connected");
}

bool TelemetryFiles::open(const QString& path, const QString& view)
{
	Wanted wanted;
	wanted.paths = QStringList{path};
	wanted.view = view;
	return want(std::move(wanted));
}

bool TelemetryFiles::openBeside(const QString& path)
{
	Wanted wanted;
	wanted.how = How::Beside;
	wanted.paths = QStringList{path};
	return want(std::move(wanted));
}

bool TelemetryFiles::replaceCopy(const QString& path)
{
	Wanted wanted;
	wanted.how = How::Replace;
	wanted.paths = QStringList{path};
	return want(std::move(wanted));
}

bool TelemetryFiles::downloadInto(const QStringList& paths, const QString& folder)
{
	Wanted wanted;
	wanted.how = How::Into;
	wanted.paths = paths;
	wanted.folder = QDir::cleanPath(placeOf(folder));
	if (paths.isEmpty())
		return false;
	if (const auto why = absence(); !why.isEmpty())
		return refuse(notBegun(wanted, why));
	if (placeOf(folder).isEmpty() || !QFileInfo(wanted.folder).isAbsolute())
		return refuse(notBegun(wanted, tr("\"%1\" is not a whole path of a folder on this computer").arg(folder)));
	return want(std::move(wanted));
}

bool TelemetryFiles::want(Wanted wanted)
{
	if (const auto why = absence(); !why.isEmpty())
		return refuse(notBegun(wanted, why));
	const bool nowhere = wanted.how != How::Into && folder().isEmpty();
	if (nowhere && !hears(SIGNAL(folderWanted())))
		return refuse(notBegun(wanted, tr("this program keeps no files on this computer")));
	if (wanted.paths.size() == 1 && find(wanted.path()).index < 0)
		return refuse(notBegun(wanted, tr("the device does not list it now")));
	const QPointer<TelemetryFiles> alive(this);
	// What is said of a question that nobody was left to answer stays said.
	const bool alone = !question_.isEmpty() && !asksHere();
	// One file is asked about once: it is on the screen already, or it waits and comes next.
	if (wanted.how == How::Write && !alone) {
		const auto waits = std::find_if(waiting_.begin(), waiting_.end(), [&](const Wanted& each) { return each.how == How::Write && each.path() == wanted.path(); });
		const bool asked = question_.value(QStringLiteral("what")) == QStringLiteral("write") && question_.value(QStringLiteral("path")) == wanted.path();
		if (asked || (!question_.isEmpty() && waits != waiting_.end())) {
			if (!asked)
				waiting_.move(waits - waiting_.begin(), 0);
			(void)refuse({});
			return true;
		}
	}
	if (alone)
		leftAlone();
	else
		refuse({});
	if (!alive)
		return false;
	if (wanted.how != How::Into)
		(void)opened();
	wanted.number = ++numbers_;
	const int outer = std::exchange(calling_, wanted.number);
	const bool outerRefused = std::exchange(refused_, false);
	if ((wanted.how == How::Beside || wanted.how == How::Open) && due(wanted)) {
		// It needs no answer, so it waits behind none.
		const Deciding hold(*this);
		decide(std::move(wanted));
	} else {
		waiting_.append(std::move(wanted));
	}
	// Once for all that are asked for before it is named.
	if (alive && nowhere && std::count_if(waiting_.cbegin(), waiting_.cend(), [](const Wanted& each) { return each.how != How::Into; }) == 1)
		Q_EMIT folderWanted();
	if (alive)
		next();
	if (!alive)
		return false;
	calling_ = outer;
	return !std::exchange(refused_, outerRefused);
}

void TelemetryFiles::next()
{
	if (deciding_)
		return;
	const QPointer<TelemetryFiles> alive(this);
	const Deciding hold(*this);
	while (alive && question_.isEmpty()) {
		const auto at = std::find_if(waiting_.cbegin(), waiting_.cend(), [this](const Wanted& each) { return due(each); });
		if (at == waiting_.cend())
			break;
		decide(waiting_.takeAt(at - waiting_.cbegin()));
	}
	if (alive)
		sayAwaiting();
}

bool TelemetryFiles::due(const Wanted& wanted) const
{
	return known() && (wanted.how == How::Into || !folder().isEmpty() || !hears(SIGNAL(folderWanted()))) && (wanted.how != How::Write || !list_ || !list_->loading());
}

QStringList TelemetryFiles::awaiting() const
{
	QStringList out;
	if (there() && !known() && !folder().isEmpty())
		for (const auto& each : waiting_)
			if (each.how != How::Into && each.how != How::Write)
				out << each.path();
	return out;
}

void TelemetryFiles::sayAwaiting()
{
	auto now = awaiting();
	if (now == saidAwaiting_)
		return;
	saidAwaiting_ = std::move(now);
	Q_EMIT awaitingChanged();
}

void TelemetryFiles::cancelAwaiting()
{
	QStringList gone;
	for (qsizetype at = 0; at < waiting_.size();)
		if (waiting_[at].how != How::Into && !due(waiting_[at])) {
			refused_ = refused_ || (calling_ != 0 && waiting_[at].number == calling_);
			gone << waiting_.takeAt(at).path();
		} else {
			++at;
		}
	const QPointer<TelemetryFiles> alive(this);
	sayAwaiting();
	for (const auto& path : std::as_const(gone))
		if (alive)
			Q_EMIT finished(path, tr("Cancelled"));
}

QUrl TelemetryFiles::saveFolder() const
{
	return saveFolder_ ? *saveFolder_ : QUrl::fromLocalFile(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation));
}

void TelemetryFiles::setSaveFolder(const QUrl& folder)
{
	if (saveFolder() == folder)
		return;
	saveFolder_ = folder;
	Q_EMIT saveFolderChanged();
}

QVariantMap TelemetryFiles::factsOf(const QString& file)
{
	QVariantMap facts;
	const auto root = folder();
	auto* content = opened()->contentFor(file);
	if (content && content->loaded() && (content->modified() || content->history()->canRedo()) && content->savedAt().isValid())
		if (const QFileInfo now(file); now.exists() && now.lastModified() != content->savedAt()) {
			facts.insert(QStringLiteral("outside"), true);
			if (over_.value(content->localFile()) == now.lastModified())
				facts.insert(QStringLiteral("downloaded"), true);
		}
	const bool here = known() && !list()->copyFolder().isEmpty() && isInside(list()->copyFolder(), file), unsure = here && unsaid();
	if (here)
		facts.insert(QStringLiteral("here"), true);
	if (root.isEmpty())
		return facts;
	const auto kept = keptOf(root, file);
	if (kept && kept->yours)
		facts.insert(QVariantMap{{QStringLiteral("yours"), true}, {QStringLiteral("path"), kept->rest}, {QStringLiteral("name"), nameOf(kept->rest)}, {QStringLiteral("now"), kept->copy()}, {QStringLiteral("wasCopy"), kept->wasCopy()}});
	if (!kept || kept->yours || kept->which.isEmpty()) {
		if (unsure && content && !content->devicePath().isEmpty())
			facts.insert(QStringLiteral("unsure"), unsureOf(file, content->devicePath()));
		return facts;
	}
	const auto path = content && !content->devicePath().isEmpty() ? content->devicePath() : kept->rest;
	const auto copy = kept->copy();
	const auto stand = standOf(copy, path);
	const auto* mine = stand.edited ? opened()->contentFor(copy) : nullptr;
	const bool exists = stand.state.value(QStringLiteral("exists")).toBool(), known = stand.state.value(QStringLiteral("known")).toBool();
	facts.insert(QVariantMap{{QStringLiteral("beside"), true},
	                         {QStringLiteral("latest"), kept->which == QStringLiteral("latest")},
	                         {QStringLiteral("path"), path},
	                         {QStringLiteral("name"), nameOf(path)},
	                         {QStringLiteral("copy"), copy},
	                         {QStringLiteral("changed"), !exists                            ? 0
	                                                     : mine && mine->hasReference() ? mine->referenceDiffers()
	                                                     : !known                           ? -1
	                                                                                        : stand.state.value(QStringLiteral("differs")).toLongLong()}});
	if (unsure && exists)
		facts.insert(QStringLiteral("unsure"), unsureOf(copy, path));
	return facts;
}

QVariantMap TelemetryFiles::difference(const QString& file)
{
	const auto kept = keptOf(folder(), file);
	const auto copy = kept && !kept->which.isEmpty() ? kept->copy() : QString{};
	if (copy.isEmpty() || !QFileInfo::exists(copy))
		return {};
	const auto editsOf = [this](const QString& of) -> const FileContent* {
		const auto* content = opened()->contentFor(of);
		return content && content->modified() ? content : nullptr;
	};
	const auto *one = editsOf(file), *other = editsOf(copy);
	const auto sizeOf = [](const FileContent* edits, const QString& of) { return edits ? qint64(edits->size()) : QFileInfo(of).size(); };
	const auto size = sizeOf(one, file), yours = sizeOf(other, copy);
	// Large ones do not come into memory for it: the same bytes or not, a piece at a time.
	if (std::max(size, yours) > fileDifferenceMost)
		return size == yours && !one && !other && sameBytes(file, copy) ? QVariantMap{{QStringLiteral("same"), true}} : QVariantMap{};
	const auto bytesOf = [](const FileContent* edits, const QString& of) {
		if (edits)
			return edits->bytes();
		QFile read(of);
		return read.open(QIODevice::ReadOnly) ? read.readAll() : QByteArray{};
	};
	return fileDifference(nameOf(copy), bytesOf(one, file), bytesOf(other, copy));
}

void TelemetryFiles::follow()
{
	if (!opened_)
		return;
	const QPointer<TelemetryFiles> alive(this);
	QList<QPointer<FileContent>> all;
	for (int row = 0; row < opened_->rowCount(); ++row)
		all.append(qobject_cast<FileContent*>(opened_->data(opened_->index(row), OpenFiles::ContentRole).value<QObject*>()));
	for (const auto& each : std::as_const(all))
		if (alive)
			follow(each);
	if (alive)
		list_->refreshCopies();
	if (alive)
		Q_EMIT copiesChanged();
}

void TelemetryFiles::follow(FileContent* content, bool looksInto)
{
	// Edits that were undone can be done again, over the file as it was.
	if (!content || content->retiring() || !content->loaded() || content->loading() || content->modified() || content->writing() || content->history()->canRedo())
		return;
	const QFileInfo now(content->localFile());
	if (!now.exists() || (now.lastModified() == content->savedAt() && now.size() == qint64(content->size()) &&
	                      (!looksInto || sumOf(content->localFile()) == QCryptographicHash::hash(content->bytes(), QCryptographicHash::Sha256))))
		return;
	const QPointer<TelemetryFiles> alive(this);
	content->reload();
	if (alive)
		list_->refreshCopies();
	if (alive)
		Q_EMIT copiesChanged();
}

void TelemetryFiles::decide(Wanted wanted)
{
	if (wanted.how == How::Into)
		return decideInto(std::move(wanted));
	if (wanted.how == How::Write)
		return decideWrite(std::move(wanted));
	const auto path = wanted.path();
	// The list, and the folder, may be another by now.
	if (find(path).index < 0)
		return giveUp(wanted, tr("the device does not list it now"));
	const auto root = this->folder();
	if (root.isEmpty())
		return giveUp(wanted, tr("this program keeps no files on this computer"));
	const QPointer<TelemetryFiles> alive(this);
	const auto folder = deviceFolder();
	if (!alive)
		return;
	const auto file = folder.isEmpty() ? QString{} : DeviceFileTransfers::localPathFor(folder, path);
	if (file.isEmpty())
		return giveUp(wanted, tr("no folder for its copy can be made in %1").arg(nativeOf(root)));
	const auto beside = [&] {
		Stand latest;
		latest.file = latestFile(folder, path);
		latest.place = DeviceFileTransfers::Place::of(latest.file);
		read(wanted, folder, latest, true);
	};
	if (wanted.how == How::Beside)
		return beside();
	// Not as it was remembered for the marks in the list: a tool may keep the time of what it changes.
	DeviceBytes::changed();
	const auto stand = standOf(file, path);
	if (!stand.asks() || wanted.answered == stand)
		return read(wanted, folder, stand, false);
	if (wanted.how == How::Open)
		return beside();
	const auto nobody = tr("its copy on this computer was changed, and nothing in this program asks what becomes of it");
	if (!asksHere())
		return giveUp(wanted, nobody);
	auto facts = stand.state;
	const auto* content = stand.edited ? opened()->contentFor(file) : nullptr;
	facts.insert(QVariantMap{{QStringLiteral("what"), QStringLiteral("copy")},
	                         {QStringLiteral("path"), path},
	                         {QStringLiteral("name"), called(path)},
	                         {QStringLiteral("file"), file},
	                         {QStringLiteral("edited"), stand.edited},
	                         {QStringLiteral("changed"), content && content->hasReference() ? QVariant(content->referenceDiffers())
	                                                                                      : stand.state.value(QStringLiteral("differs"))}});
	if (unsaid())
		facts.insert(QStringLiteral("unsure"), unsureOf(file, path));
	ask(std::move(wanted), stand, std::move(facts), nobody);
}

void TelemetryFiles::decideInto(Wanted wanted)
{
	Stand stand;
	stand.file = wanted.folder;
	const auto root = folder();
	const auto places = root.isEmpty() ? QStringList{} : linkedPlaces(root);
	for (const auto& path : std::as_const(wanted.paths))
		if (isAmong(root, places, DeviceFileTransfers::localPathFor(wanted.folder, path)))
			return giveUp(wanted, tr("%1 holds the copies of opened files, and they would take the place of those").arg(nativeOf(wanted.folder)));
	for (const auto& path : std::as_const(wanted.paths)) {
		const auto file = DeviceFileTransfers::localPathFor(wanted.folder, path);
		const auto place = DeviceFileTransfers::Place::of(file);
		// Nothing there, or what the person agreed to lose.
		if (place.there && place != wanted.agreed.value(path)) {
			stand.places.insert(path, place);
			stand.files.append(QVariantMap{{QStringLiteral("path"), path},
			                               {QStringLiteral("file"), file},
			                               {QStringLiteral("size"), place.size},
			                               {QStringLiteral("savedAt"), place.changed}});
		}
	}
	if (stand.files.isEmpty())
		return save(wanted);
	const auto nobody = stand.files.size() == 1 ? tr("one of them is in %1 already, and nothing in this program asks what becomes of it").arg(nativeOf(wanted.folder))
	                                            : tr("%L1 of them are in %2 already, and nothing in this program asks what becomes of them").arg(stand.files.size()).arg(nativeOf(wanted.folder));
	if (!asksHere())
		return giveUp(wanted, nobody);
	QVariantMap facts{{QStringLiteral("what"), QStringLiteral("files")},
	                  {QStringLiteral("folder"), wanted.folder},
	                  {QStringLiteral("total"), wanted.paths.size()},
	                  {QStringLiteral("since"), wanted.asked},
	                  {QStringLiteral("files"), stand.files}};
	ask(std::move(wanted), stand, std::move(facts), nobody);
}

TelemetryFiles::Stand TelemetryFiles::diskStand(const QString& file, const QString& path)
{
	Stand stand;
	stand.file = file;
	// Before it is looked into: one that changes meanwhile is another then.
	stand.place = DeviceFileTransfers::Place::of(file);
	stand.sum = sumOf(file);
	stand.state = DeviceFileTransfers::copyState(file, path);
	return stand;
}

TelemetryFiles::Stand TelemetryFiles::standOf(const QString& file, const QString& path)
{
	auto stand = diskStand(file, path);
	if (const auto* content = opened()->contentFor(file); content && content->modified()) {
		stand.edited = true;
		stand.bytes = content->bytes();
	}
	return stand;
}

bool TelemetryFiles::asksHere() const
{
	return receivers(SIGNAL(asked(QVariantMap))) > 0;
}

void TelemetryFiles::ask(Wanted wanted, const Stand& stand, QVariantMap facts, const QString& nobody)
{
	// Somebody is at it: what is read by itself has its turn again after the answer.
	const QPointer<TelemetryFiles> alive(this);
	if (transfers_)
		transfers_->stopLook();
	if (!alive)
		return;
	facts.insert(QStringLiteral("number"), ++numbers_);
	question_ = std::move(facts);
	asked_ = std::move(wanted);
	standing_ = stand;
	// In a turn of its own: this may be the answer to the one before, in a dialog that closes after it. Answered by then, or
	// gone, it is asked no more.
	QTimer::singleShot(0, this, [this, number = numbers_] {
		if (question_.value(QStringLiteral("number")).toInt() != number)
			return;
		if (!asksHere())
			return leftAlone();
		// Settled by itself meanwhile, for a file that was on its way took its place: looked at again.
		if (asked_.how == How::Into || standOf(standing_.file, asked_.path()) == standing_) {
			Q_EMIT asked(question_);
			return;
		}
		const QPointer<TelemetryFiles> alive(this);
		waiting_.prepend(takeQuestion());
		Q_EMIT questionChanged();
		if (alive)
			next();
	});
	const int number = numbers_;
	Q_EMIT questionChanged();
	if (!alive || question_.value(QStringLiteral("number")).toInt() != number || asksHere())
		return;
	// Who would ask takes other kinds, and has let go of this one: it is as where nobody asks. What waits behind it has its turn.
	const auto left = takeQuestion();
	Q_EMIT questionChanged();
	if (!alive)
		return;
	const bool heard = left.button || (left.number != 0 && left.number == calling_);
	giveUp(left, nobody);
	if (alive && !heard)
		Q_EMIT refused(notBegun(left, nobody), {});
}

void TelemetryFiles::leftAlone()
{
	if (question_.isEmpty() || asksHere())
		return;
	const auto why = tr("nobody is there any more to answer what is asked about it");
	const QPointer<TelemetryFiles> alive(this);
	auto left = takeQuestion();
	Q_EMIT questionChanged();
	if (!alive)
		return;
	// Another kind may still have somebody: what waits has its turn then.
	if (!asksHere()) {
		waiting_.prepend(std::move(left));
		return drop(why);
	}
	giveUp(left, why);
	if (alive)
		next();
}

// Not here: it may come from the middle of whoever goes.
void TelemetryFiles::disconnectNotify(const QMetaMethod& signal)
{
	if (signal == QMetaMethod::fromSignal(&TelemetryFiles::asked))
		QMetaObject::invokeMethod(this, &TelemetryFiles::leftAlone, Qt::QueuedConnection);
}

TelemetryFiles::Wanted TelemetryFiles::takeQuestion()
{
	question_.clear();
	standing_ = {};
	return std::exchange(asked_, {});
}

bool TelemetryFiles::answer(int number, Answer how)
{
	if (question_.isEmpty() || question_.value(QStringLiteral("number")).toInt() != number)
		return false;
	const QPointer<TelemetryFiles> alive(this);
	{
		const Deciding hold(*this);
		const auto stood = standing_;
		// What was there to be pressed is an answer, and one that cannot be done any more says why.
		const bool back = how == PutBack && !question_.value(QStringLiteral("before")).toString().isEmpty();
		auto wanted = takeQuestion();
		const auto paths = wanted.paths;
		bool goesOn = true;
		wanted.asked = true;
		const bool writes = wanted.how == How::Write;
		if (writes ? how == Write || back : how == Replace) {
			wanted.answered = stood;
			wanted.agreed.insert(stood.places);
			wanted.putBack = how == PutBack;
		} else if (how == Skip && wanted.how == How::Into) {
			for (const auto& each : stood.files)
				wanted.paths.removeAll(each.toMap().value(QStringLiteral("path")).toString());
			goesOn = !wanted.paths.isEmpty();
		} else {
			goesOn = false;
		}
		const auto left = goesOn ? wanted.paths : QStringList{};
		if (goesOn)
			waiting_.prepend(std::move(wanted));
		Q_EMIT questionChanged();
		for (const auto& path : paths)
			if (alive && !left.contains(path))
				Q_EMIT finished(path, tr("Cancelled"));
	}
	if (alive)
		next();
	return true;
}

void TelemetryFiles::read(const Wanted& wanted, const QString& folder, const Stand& stand, bool beside)
{
	const QPointer<TelemetryFiles> alive(this);
	const auto path = wanted.path(), file = stand.file;
	const auto at = find(path);
	const int begun = file.isEmpty() ? -1 : transfers()->openIn(opened(), path, at.index, at.size, file, beside ? QString{} : folder, stand.place);
	if (!alive)
		return;
	if (begun < 0)
		return giveUp(wanted, tr("it was closed as it began to be read"));
	// The last row of this file is the one: whoever heard of it may have cleared others.
	for (int row = transfers_->rowCount() - 1; row >= 0; --row)
		if (transfers_->localFileAt(row) == file) {
			// Edits that were given up for it stay in the tab until it is there.
			reading_.insert(transfers_->idAt(row), Reading{beside, path, folder, here(), number_, {}, wanted.answered.has_value(), stand.sum, stand.edited ? std::optional(stand.bytes) : std::nullopt});
			break;
		}
	Q_EMIT opening(path, file, wanted.view, beside);
}

void TelemetryFiles::save(const Wanted& wanted)
{
	const QPointer<TelemetryFiles> alive(this);
	const auto together = std::make_shared<Together>();
	together->folder = wanted.folder;
	auto gone = wanted;
	gone.paths.clear();
	bool any = false;
	for (const auto& path : wanted.paths) {
		const auto at = find(path);
		const int row = transfers()->download(path, at.index, at.size, DeviceFileTransfers::localPathFor(wanted.folder, path), wanted.agreed.value(path));
		if (!alive)
			return;
		if (row < 0) {
			gone.paths.append(path);
			continue;
		}
		any = true;
		// One that could not even begin has said so.
		if (transfers_->stateAt(row) > int(State::Reading))
			continue;
		++together->left;
		together_.insert(transfers_->idAt(row), together);
	}
	if (gone.paths.isEmpty())
		return;
	// Its caller hears false only where nothing began.
	if (any)
		gone.number = 0;
	giveUp(gone, tr("the device does not list %1 now").arg(gone.paths.size() == 1 ? tr("it") : tr("them")));
}

QString TelemetryFiles::latestFile(const QString& folder, const QString& path)
{
	return DeviceFileTransfers::localPathFor(folder + versions + QStringLiteral("latest"), path);
}

QString TelemetryFiles::versionFile(const QString& folder, const QString& path, const QDateTime& readAt, bool yours, bool copy)
{
	const auto time = readAt.toString(QStringLiteral("yyyy-MM-dd HH-mm-ss"));
	for (int again = 1;; ++again) {
		const auto file = DeviceFileTransfers::localPathFor(folder + (yours ? written : versions) + (again == 1 ? time : QStringLiteral("%1 (%2)").arg(time).arg(again)) + (copy ? copyMark : QString{}), path);
		if (file.isEmpty() || !QFileInfo::exists(file))
			return file;
	}
}

QString TelemetryFiles::mayOpen(const QString& file) const
{
	const auto root = folder();
	return root.isEmpty()        ? tr("this program keeps no files on this computer")
	       : isInside(root, file) ? QString{}
	                              : tr("the copies are kept in another folder now");
}

// By its size and time the copy is what it was when it was agreed to go, or the transfers keep it: here its bytes are looked
// at. The device's bytes as they were read are nobody's change and go too: it was opened once more before it was there, or put
// back as it was. But one that was written to the device is somebody's: a device that keeps nothing over its restart has the old
// one again, and here is the only one left. That one, and the device's own file beside a copy, are kept as a version.
QString TelemetryFiles::keepEarlier(const QString& id, const QString& file)
{
	const auto at = reading_.find(id);
	if (at == reading_.end())
		return {};
	if (!at->beside) {
		DeviceBytes::changed();
		const auto now = diskStand(file, at->path);
		if (now.asks() && now.sum != at->sum)
			return tr("The copy here was changed meanwhile and was kept.");
		if (now.asks() ? at->agreed : !now.state.value(QStringLiteral("written")).toBool())
			return {};
		// Nobody was asked: it was the device's when this was decided, and by now the device has another one. It is a person's, and lies apart then.
	}
	const auto older = versionFile(at->folder, at->path, QFileInfo(file).lastModified(), !at->beside);
	if (!QDir().mkpath(QFileInfo(older).absolutePath()) || !QFile::rename(file, older))
		return tr("the version that was read before could not be kept as %1").arg(nativeOf(older));
	at->older = older;
	return {};
}

QString TelemetryFiles::settle(const QString& id, const QString& file, bool saved)
{
	const auto at = reading_.find(id);
	if (at == reading_.end() || at->older.isEmpty())
		return {};
	const auto older = std::exchange(at->older, {});
	const bool tidy = saved ? sameBytes(older, file) && QFile::remove(older) : !QFileInfo::exists(file) && QFile::rename(older, file);
	if (tidy)
		QDir().rmpath(QFileInfo(older).absolutePath());
	return tidy ? QString{} : older;
}

QString TelemetryFiles::deviceFolder()
{
	const auto root = folder();
	if (root.isEmpty() || !known())
		return {};
	auto made = transfers()->deviceFolder(root, QLatin1Char('/') + deviceLabel(), opened_.get());
	// Made or renamed just now: the list compares its copies there.
	if (!list_)
		return made;
	const QPointer<TelemetryFiles> alive(this);
	const bool other = std::exchange(looked_, made) != made;
	list_->setCopyFolder(made);
	if (alive && other)
		Q_EMIT copiesChanged();
	return made;
}

QVariantList TelemetryFiles::versionsOf(const QString& file) const
{
	const auto kept = keptOf(folder(), file);
	if (!kept)
		return {};
	struct Version {
		QString which, file;
		bool yours;
	};
	std::vector<Version> all;
	for (const bool yours : {false, true}) {
		const auto among = kept->folder + (yours ? written : versions);
		const auto times = QDir(among).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
		for (const auto& which : times)
			if (const auto there = among + which + kept->rest; which != QStringLiteral("latest") && QFileInfo::exists(there))
				all.push_back({which, there, yours});
	}
	// Two in one second are told apart by the number behind it.
	std::sort(all.begin(), all.end(), [](const Version& one, const Version& other) {
		return std::pair(one.which.left(19), one.which.size()) != std::pair(other.which.left(19), other.which.size())
		           ? std::pair(one.which.left(19), one.which.size()) > std::pair(other.which.left(19), other.which.size())
		           : one.which > other.which;
	});
	QVariantList out;
	for (const auto& each : all)
		out.append(QVariantMap{{QStringLiteral("file"), each.file}, {QStringLiteral("at"), timeOfVersion(each.which)}, {QStringLiteral("size"), QFileInfo(each.file).size()}, {QStringLiteral("yours"), each.yours}, {QStringLiteral("wasCopy"), each.yours && each.which.endsWith(copyMark)}});
	return out;
}

bool TelemetryFiles::takeBack(const QString& file)
{
	const auto kept = keptOf(folder(), file);
	const auto no = [&](const QString& why) { return refuse(tr("%1 was not made your copy: %2").arg(kept ? called(kept->rest) : nameOf(file), why)); };
	if (!kept || kept->which.isEmpty())
		return no(tr("it is none of the earlier files that are kept"));
	// As its tab shows it: that is what was read before it was pressed.
	const auto* shown = opened()->contentFor(file);
	QFile version(file);
	if (!(shown && shown->loaded()) && !version.open(QIODevice::ReadOnly))
		return no(version.errorString());
	const auto bytes = shown && shown->loaded() ? shown->bytes() : version.readAll();
	const auto copy = kept->copy();
	if (!QFileInfo::exists(copy))
		return no(tr("there is no copy of it on this computer: open it first"));
	const QPointer<TelemetryFiles> alive(this);
	if (!opened()->contentFor(copy))
		(void)opened()->open(copy, kept->rest);
	const QPointer<FileContent> content(alive ? opened()->contentFor(copy) : nullptr);
	if (!alive || !content)
		return alive && no(tr("your copy cannot be opened"));
	// What another program wrote there since is what goes on: Undo leads back to that.
	follow(content, true);
	if (!alive || !content)
		return false;
	if (!content->problem().isEmpty())
		return no(content->problem());
	const auto was = content->bytes();
	const bool mine = !content->hasReference() || content->referenceDiffers() != 0;
	const auto why = content->takeBytes(bytes, kept->wasCopy() ? tr("Take back what your copy was, in %1").arg(called(kept->rest))
	                                           : kept->yours   ? tr("Take back what you wrote, in %1").arg(called(kept->rest))
	                                                           : tr("Take back what the device had, in %1").arg(called(kept->rest)));
	if (!alive)
		return false;
	if (!why.isEmpty())
		return no(why);
	(void)refuse({});
	// A person's work that the device never had would be nowhere once this is saved and its tab is closed.
	if (alive && mine)
		keepCopy(kept->folder, kept->rest, was);
	return true;
}

void TelemetryFiles::saveLater(const QString& file, const QByteArray& bytes, const QString& copy, std::function<void(const QString& why)> done)
{
	disk::later([file, bytes] {
		const auto folder = QFileInfo(file).absolutePath();
		if (file.isEmpty() || !QDir().mkpath(folder))
			return tr("the folder %1 cannot be made").arg(nativeOf(folder));
		QSaveFile out(file);
		return out.open(QIODevice::WriteOnly) && out.write(bytes) == bytes.size() && out.commit() ? QString{} : out.errorString();
	}, this, std::move(done), copy);
}

// What the copy was, among "your versions", unless it is one of them already.
void TelemetryFiles::keepCopy(const QString& folder, const QString& path, const QByteArray& bytes)
{
	const auto copy = folder + path;
	(void)disk::finish(copy);
	const auto same = [&](const QString& place) {
		QFile there(place);
		return there.size() == bytes.size() && there.open(QIODevice::ReadOnly) && there.readAll() == bytes;
	};
	for (const auto& each : versionsOf(copy))
		if (same(each.toMap().value(QStringLiteral("file")).toString()))
			return;
	const QPointer<FileContent> content(opened()->contentFor(copy));
	saveLater(versionFile(folder, path, QDateTime::currentDateTime(), true, true), bytes, copy, [this, copy, path, content, step = content ? content->history()->undoSerial() : 0](const QString& why) {
		if (why.isEmpty())
			return;
		(void)disk::finish(copy);
		const QPointer<TelemetryFiles> alive(this);
		// It is as before this, where nothing has been done since.
		const bool back = content && content->history()->undoSerial() == step && content->history()->undo();
		if (alive)
			(void)refuse(back ? tr("%1 was not made your copy: what your copy is now could not be kept on this computer first: %2").arg(called(path), why)
			                  : tr("What your copy of %1 was could not be kept on this computer: %2. Undo leads back to it until its tab is closed.").arg(called(path), why));
	});
}

bool TelemetryFiles::amongCopies(const QString& file) const
{
	const auto root = folder();
	return !file.isEmpty() && isAmong(root, root.isEmpty() ? QStringList{} : linkedPlaces(root), file);
}

bool TelemetryFiles::download(const QString& path, const QString& file)
{
	Wanted wanted;
	wanted.how = How::Into;
	wanted.paths = QStringList{path};
	const auto place = placeOf(file);
	const QFileInfo target(place);
	const auto at = find(path);
	auto why = absence();
	if (!why.isEmpty())
		;
	else if (at.index < 0)
		why = tr("the device does not list it now");
	// Where a path that is not whole would lead is nobody's guess.
	else if (place.isEmpty() || !target.isAbsolute())
		why = tr("\"%1\" is not a whole path of a file on this computer").arg(file);
	else if (target.isDir())
		why = tr("%1 is a folder, name the file in it").arg(nativeOf(place));
	else if (amongCopies(place))
		why = tr("%1 is among the copies of opened files, and it would take the place of one").arg(nativeOf(place));
	if (!why.isEmpty())
		return refuse(notBegun(wanted, why));
	const QPointer<TelemetryFiles> alive(this);
	refuse({});
	if (!alive)
		return false;
	if (transfers()->download(path, at.index, at.size, QDir::cleanPath(place)) >= 0)
		return true;
	return alive ? refuse(notBegun(wanted, tr("it cannot be saved there"))) : false;
}

// Every request that waits is of the device that has gone, an answer too: the next one may be another, at the same
// address and with the same files.
void TelemetryFiles::drop(const QString& why)
{
	auto all = std::exchange(waiting_, {});
	const QPointer<TelemetryFiles> alive(this);
	if (!question_.isEmpty()) {
		all.prepend(takeQuestion());
		Q_EMIT questionChanged();
	}
	for (const auto& each : std::as_const(all))
		if (alive)
			giveUp(each, why);
	if (alive)
		sayAwaiting();
}

void TelemetryFiles::connectionChanged()
{
	const QPointer<TelemetryFiles> alive(this);
	const bool was = std::exchange(there_, there());
	number_ += there_ && !was ? 1 : 0;
	if (was != there_) {
		refusal_.clear();
		if (was) {
			ended_ = true;
			drop(tr("the connection ended"));
			if (!alive)
				return;
		}
	}
	tell();
	if (alive)
		look();
	if (alive && known())
		sayTroubles();
	if (alive)
		next();
}

void TelemetryFiles::moved()
{
	const QPointer<TelemetryFiles> alive(this);
	if (!question_.isEmpty() && asked_.how != How::Into) {
		const auto root = folder();
		const auto now = root.isEmpty() || !known() ? QString{} : transfers()->deviceFolderFound(root, QLatin1Char('/') + deviceLabel());
		if (now.isEmpty() || DeviceFileTransfers::localPathFor(now, asked_.path()) != standing_.file) {
			waiting_.prepend(takeQuestion());
			Q_EMIT questionChanged();
		}
	}
	if (alive)
		look();
	if (alive && known())
		sayTroubles();
	if (alive)
		next();
}

// Every line that stays says whose it is as that is called now, with a device there or none; and who is asked is told so.
void TelemetryFiles::calledOtherwise()
{
	const QPointer<TelemetryFiles> alive(this);
	if (const auto asked = question_.value(QStringLiteral("device")).toString(), now = device(); !asked.isEmpty() && known() && asked != now) {
		question_.insert(QStringLiteral("device"), now);
		Q_EMIT questionChanged();
	}
	if (alive)
		sayTroubles();
	if (alive)
		Q_EMIT stateChanged();
}

// Where the copies of the device's files are, for the marks in its list. Nothing is made or renamed for that.
void TelemetryFiles::look()
{
	if (!list_)
		return;
	const auto root = folder();
	const auto found = root.isEmpty() || !known() ? QString{} : transfers()->deviceFolderFound(root, QLatin1Char('/') + deviceLabel());
	const QPointer<TelemetryFiles> alive(this);
	const bool other = std::exchange(looked_, found) != found;
	list_->setCopyFolder(found);
	if (alive)
		checkDescriptor(found);
	if (alive && other)
		Q_EMIT copiesChanged();
}

// Once a connection. The copy itself stays until the device's file is read again.
void TelemetryFiles::checkDescriptor(const QString& folder)
{
	if (folder.isEmpty() || !connection_.ready()) {
		checkedIn_.clear();
		return;
	}
	if (std::exchange(checkedIn_, folder) == folder)
		return;
	const auto now = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH-mm-ss"));
	const auto facts = transfers()->keepOtherDescriptor(folder, folder + versions + now);
	if (!facts.contains(QStringLiteral("copy")))
		return;
	const QPointer<TelemetryFiles> alive(this);
	list_->refreshCopies();
	if (!alive)
		return;
	if (says_) {
		const auto was = facts.value(QStringLiteral("copy")).toString().mid(2, 4).toLower();
		const auto is = facts.value(QStringLiteral("connected")).toString().mid(2, 4).toLower();
		// The fingerprint is the firmware's. Which device it is only the device can say.
		const auto what = (unsaid() ? tr("This is another firmware than the files on this computer are of, or another device: it does not say which one it is (%1… against %2…)")
		                            : tr("The device has another firmware than its files on this computer (%1… against %2…)")).arg(was, is);
		if (const auto why = facts.value(QStringLiteral("problem")).toString(); !why.isEmpty())
			log_.error(tr("%1, and the old descriptor could not be kept: %2").arg(what, why), tr("Files"));
		else
			log_.add(tr("%1. The old descriptor is kept as %2").arg(what, nativeOf(facts.value(QStringLiteral("version")).toString())), tr("Files"));
	}
	if (alive)
		Q_EMIT otherFirmware(facts);
}

// Its row's name; where the program says it by itself and has saved it under another one, that.
QString TelemetryFiles::calledAt(int row) const
{
	const auto role = [this, row](int which) { return transfers_->data(transfers_->index(row), which).toString(); };
	const auto file = nameOf(transfers_->localFileAt(row));
	return says_ || file == nameOf(role(DeviceFileTransfers::PathRole)) ? role(DeviceFileTransfers::NameRole) : file;
}

void TelemetryFiles::ended(int row, State state, const QString& result)
{
	const auto id = transfers_->idAt(row);
	if (id.isEmpty())
		return;
	const auto role = [this, row](int which) { return transfers_->data(transfers_->index(row), which); };
	const auto path = role(DeviceFileTransfers::PathRole).toString(), file = transfers_->localFileAt(row);
	const bool opening = role(DeviceFileTransfers::OpeningRole).toBool(), upload = role(DeviceFileTransfers::UploadRole).toBool();
	const bool mixed = transfers_->outcomeAt(row) == int(DeviceFileTransfers::Outcome::Partial);
	if (upload)
		belongs(id);
	keeping_.remove(id);
	const auto writing = writing_.constFind(id);
	const bool ours = upload && writing != writing_.cend();
	const auto key = keyOf(id), name = ours ? tr("%1, %2: %3").arg(whose(*writing), timeOf(writing->at), called(*writing)) : calledAt(row);
	const int tries = role(DeviceFileTransfers::TriesRole).toInt();
	const QPointer<TelemetryFiles> alive(this);
	const auto older = settle(id, file, state == State::Saved);
	// Asked for once more while it was read: the next one finds what the device sent, and nobody's change. Its record says so as
	// well, where there is one.
	if (const auto came = opening ? transfers_->sumOf(id) : QByteArray{}; !came.isEmpty())
		for (auto next = reading_.begin(); next != reading_.end(); ++next)
			if (next.key() != id && !next->beside && transfers_->localFileAt(transfers_->rowOfId(next.key())) == file)
				next->sum = came;
	const bool mine = !older.isEmpty() && !reading_.value(id).beside;
	// The edits that were given up for it: it is there now, and nobody has typed on meanwhile.
	if (const auto reading = reading_.constFind(id); state == State::Saved && reading != reading_.cend() && reading->edits)
		if (auto* content = opened()->contentFor(file); content && (!content->modified() || content->bytes() == *reading->edits))
			content->reload();
	if (!alive)
		return;
	if (list_)
		list_->refreshCopies();
	if (alive)
		Q_EMIT copiesChanged();
	if (!alive)
		return;
	// Saved over a file that is open: its tab shows what is there now.
	if (alive && state == State::Saved && !opening && opened_ && !amongCopies(file)) {
		QList<QPointer<FileContent>> same;
		for (int tab = 0; tab < opened_->rowCount(); ++tab) {
			auto* content = qobject_cast<FileContent*>(opened_->data(opened_->index(tab), OpenFiles::ContentRole).value<QObject*>());
			if (!content || QFileInfo(content->localFile()) != QFileInfo(file))
				continue;
			if (content->modified())
				over_.insert(content->localFile(), QFileInfo(file).lastModified());
			else
				same.append(content);
		}
		for (const auto& content : std::as_const(same))
			if (content)
				content->reload();
	}
	if (!alive)
		return;
	// One that stopped in the middle of a write stays a problem until the device's file is written whole, whoever gives up.
	auto* problems = log_.problems();
	const bool wasMixed = mixed_.contains(key);
	if (mixed)
		mixed_.insert(key);
	else if (state != State::Cancelled)
		mixed_.remove(key);
	// One that was ordered here is well only when it is there whole and has read back the same: anything else stays a problem, whoever has ended it.
	const auto outcome = DeviceFileTransfers::Outcome(transfers_->outcomeAt(row));
	const bool well = outcome == DeviceFileTransfers::Outcome::Checked && transfers_->unkeptAt(row).isEmpty();
	// It says that it has taken it, and has something else; and what was there before was part old, part new.
	const bool still = ours && outcome == DeviceFileTransfers::Outcome::ReadBackDiffers && std::any_of(mixed_.cbegin(), mixed_.cend(), [&](const QString& each) {
		const auto other = writing_.constFind(idOf(each));
		return each != key && other != writing_.cend() && other->path == writing->path && (idOf(each) == writing->after || sameDevice(other->device, writing->device, other->connection == writing->connection) == SameDevice::Yes);
	});
	if (still)
		mixed_.insert(key);
	if (const auto at = writing_.find(id); ours && at != writing_.end()) {
		auto& it = *at;
		it.touched = state == State::Written || outcome == DeviceFileTransfers::Outcome::Partial;
		it.outcome = outcome;
		it.result = result;
		it.unkept = transfers_->unkeptAt(row);
		it.untilRestart = transfers_->untilRestartAt(row);
		it.pace = transfers_->readFirst(id);
		it.warns = !still && state == State::Written;
	}
	// Failed, stopped part way, or nobody has heard whether it was kept, and what stands there; or the device could not keep it, or made something else of it.
	if (ours && (state == State::Failed || (state == State::Cancelled && mixed) || (state == State::Written && !well)))
		sayTrouble(id);
	else if (state == State::Failed || (state == State::Cancelled && mixed && problems->has(key)))
		raise(key, says_ && tries > 1 ? tr("%1: %2, tried %L3 times").arg(name, result, QLocale().toString(tries)) : tr("%1: %2").arg(name, result));
	else if (state == State::Saved || state == State::Written)
		problems->resolve(key);
	else if (state == State::Cancelled && !wasMixed)
		problems->resolveWith(key, tr("%1: tried again and cancelled").arg(name));
	if (!alive)
		return;
	if (!problems->has(key))
		raised_.remove(key);
	if (!older.isEmpty()) {
		if (says_)
			log_.add((mine ? tr("%1: the device has another one than was written to it. That one is kept as %2")
			               : tr("%1: what was read of the device before is kept as %2")).arg(name, nativeOf(older)), tr("Files"));
		if (alive)
			Q_EMIT versionKept(path, older);
		if (!alive)
			return;
	}
	if (says_ && !opening && !upload)
		saySaved(id, path, file, state == State::Saved);
	if (alive && !upload)
		Q_EMIT finished(path, state == State::Saved ? QString{} : result);
	if (alive && ours)
		ran(id, row, state, result);
}

DeviceSaid TelemetryFiles::here() const
{
	return deviceHere(connection_);
}

QString TelemetryFiles::place() const
{
	return label_.isEmpty() ? session_.place() : label_;
}

QString TelemetryFiles::unsettled(const QString& path, const DeviceSaid& device, int connection) const
{
	qulonglong latest = 0;
	for (auto each = writing_.cbegin(); each != writing_.cend(); ++each)
		if (each->path == path && !each->settled && sameDevice(each->device, device, each->connection == connection) == SameDevice::Yes)
			latest = std::max(latest, each.key().toULongLong());
	return latest == 0 ? QString{} : QString::number(latest);
}

// Where a file or a folder of a device is by now: one that was given another name has its folder called by it since. The folder that it has now goes before another one that is called
// by its ID. As it was, where it is nowhere.
QString TelemetryFiles::placeNow(const DeviceSaid& device, const QString& place) const
{
	if (device.id.isEmpty() || place.isEmpty() || QFileInfo::exists(place))
		return place;
	const auto parts = place.split(QLatin1Char('/'));
	for (qsizetype at = parts.size() - 1; at > 0; --at) {
		if (!isFolderOf(device.id, parts[at]))
			continue;
		const auto above = parts.first(at).join(QLatin1Char('/')) + QLatin1Char('/'), below = parts.size() > at + 1 ? QLatin1Char('/') + parts.sliced(at + 1).join(QLatin1Char('/')) : QString{};
		auto all = QDir(above).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
		if (transfers_ && known() && connection_.deviceId() == device.id)
			all.prepend(QFileInfo(transfers_->deviceFolderFound(above, QLatin1Char('/') + deviceLabel())).fileName());
		for (const auto& each : std::as_const(all))
			if (isFolderOf(device.id, each) && QFileInfo::exists(above + each + below))
				return above + each + below;
	}
	return place;
}

bool TelemetryFiles::goesBack(const Writing& writing) const
{
	return (writing.touched || writing.putBack || !writing.left.isEmpty()) && writing.found != Found::Old && !beforeNow(writing).isEmpty();
}

QString TelemetryFiles::beforeNow(const Writing& writing) const
{
	const auto now = placeNow(writing.device, writing.before);
	return QFileInfo::exists(now) ? now : QString{};
}

QString TelemetryFiles::homeNow(const Writing& writing) const
{
	const auto now = beforeNow(writing);
	return now.isEmpty() ? QString{} : now.chopped(writing.before.size() - writing.home.size());
}

QString TelemetryFiles::copyNow(const Writing& writing) const
{
	return placeNow(writing.device, DeviceFileTransfers::localPathFor(writing.folder, writing.path));
}

QString TelemetryFiles::keptWords(const Writing& writing) const
{
	const auto had = placeNow(writing.device, writing.before.isEmpty() ? writing.earlier : writing.before);
	if (writing.putBack || !QFileInfo::exists(had))
		return {};
	const auto kept = keptFiles();
	const int count = kept.value(QStringLiteral("count")).toInt();
	return count > 1 ? tr("What it had is kept as %1, one of %2 earlier files of this device, %3 together").arg(nativeOf(had), QLocale().toString(count), DeviceFilesModel::sizeText(kept.value(QStringLiteral("size")).toULongLong()))
	                 : tr("What it had is kept as %1").arg(nativeOf(had));
}

QString TelemetryFiles::named(const DeviceSaid& device, const QString& folder) const
{
	const auto name = device.words();
	if (device.id.isEmpty() || device.shown().isEmpty())
		return name;
	const auto byId = tr("%1, ID %2").arg(name, device.id);
	if (const auto now = here(); there() && now.shown() == name && now.id != device.id)
		return byId;
	// A folder is called as its device calls itself: of a name given here it says nothing.
	if (folder.isEmpty() || name != device.name)
		return name;
	// "Pump 3 [L-0001]" and "Pump 3 [L-0002]".
	const QFileInfo own(folder);
	const auto mine = own.fileName(), kind = mine.left(mine.lastIndexOf(QStringLiteral(" [")) + 2);
	if (kind.size() < 3)
		return name;
	const auto all = own.dir().entryList(QDir::Dirs | QDir::NoDotAndDotDot);
	const bool twin = std::any_of(all.cbegin(), all.cend(), [&](const QString& each) { return each != mine && each.startsWith(kind) && each.lastIndexOf(QStringLiteral(" [")) == kind.size() - 2; });
	return twin ? byId : name;
}

// For what is said once and stays as it was said: a name may be another device's by the time that it is read.
QString TelemetryFiles::nameAndId(const DeviceSaid& device)
{
	return device.id.isEmpty() ? tr("a device without an ID") : device.shown().isEmpty() ? device.id : tr("%1, ID %2").arg(device.shown(), device.id);
}

// Where a person is asked about that device, or looks at its files: a name that is its firmware's has its sign.
QString TelemetryFiles::told(const DeviceSaid& device, const QString& folder) const
{
	const auto name = named(device, folder);
	return name == device.words() ? device.told() : name;
}

QString TelemetryFiles::device() const
{
	if (!there())
		return {};
	const auto root = folder();
	const auto name = told(here(), root.isEmpty() || !transfers_ ? QString{} : transfers_->deviceFolderFound(root, QLatin1Char('/') + deviceLabel()));
	return name.isEmpty() ? place() : name;
}

QString TelemetryFiles::whose(const Writing& writing) const
{
	const auto name = named(writing.device, writing.folder);
	return name.isEmpty() ? (writing.place.isEmpty() ? tr("the device") : writing.place) : writing.place.isEmpty() ? name : tr("%1 (%2)").arg(name, writing.place);
}

bool TelemetryFiles::writes() const
{
	return session_.allowChanges();
}

void TelemetryFiles::setWriteBlocked(const QString& why)
{
	if (writeBlocked_ == why)
		return;
	writeBlocked_ = why;
	Q_EMIT writingChanged();
}

bool TelemetryFiles::write(const QString& path, const QString& copy)
{
	Wanted wanted;
	wanted.how = How::Write;
	wanted.paths = QStringList{path};
	wanted.copy = copy;
	// A button of the program's own names no copy, and hears nothing but "false": then it is said as of a press.
	wanted.button = copy.isEmpty();
	const QPointer<TelemetryFiles> alive(this);
	const bool begun = want(std::move(wanted));
	if (alive && !begun && copy.isEmpty() && !refusal_.isEmpty())
		Q_EMIT refused(refusal_, {});
	return begun;
}

bool TelemetryFiles::writeAgain(const QString& id)
{
	// Its row may be gone: what it left is known without it.
	const int row = transfers_ ? transfers_->rowOfId(id) : -1;
	const auto writing = writing_.value(id);
	if (row < 0 ? writing.path.isEmpty() : transfers_->stateAt(row) <= int(State::Reading) || transfers_->stateAt(row) == int(State::Writing))
		return false;
	Wanted wanted;
	wanted.how = How::Write;
	wanted.paths = QStringList{writing.path.isEmpty() ? transfers_->data(transfers_->index(row), DeviceFileTransfers::PathRole).toString() : writing.path};
	// It goes on with what was ordered last, from whichever row or problem that comes: the copy, or what the device had before.
	const auto last = writing_.constFind(unsettled(writing.path, writing.device, writing.connection));
	// That very copy: of a device without an ID another one may be there, and the program may keep its copies elsewhere by now.
	if (!writing.path.isEmpty())
		wanted.copy = copyNow(writing);
	wanted.after = writing.settled ? QString{} : last != writing_.cend() && (last->putBack || last->touched) ? last.key() : id;
	// It is that device's file: another one has its own copy, and its own write.
	const auto now = here();
	if (there() && known() && writing.connection != number_ && sameDevice(writing.device, now) == SameDevice::No) {
		// Two of one kind have one name as a rule.
		return refuse(notBegun(wanted, tr("it was ordered for %1, and this is %2").arg(nameAndId(writing.device), nameAndId(now))));
	}
	return want(std::move(wanted));
}

void TelemetryFiles::lookOnTheWay()
{
	if (transfers_->activeCount() == 0)
		checkSoon_.start();
	QStringList now;
	if (transfers_->activeCount() > 0)
		for (int row = 0; row < transfers_->rowCount(); ++row)
			if (transfers_->index(row).data(DeviceFileTransfers::UploadRole).toBool() && transfers_->index(row).data(DeviceFileTransfers::ActiveRole).toBool())
				now << transfers_->index(row).data(DeviceFileTransfers::PathRole).toString();
	if (std::exchange(onTheWay_, now) != now)
		Q_EMIT writingChanged();
}

QString TelemetryFiles::whyNotWrite(const QString& path, bool putBack, const QString& said)
{
	if (!session_.allowChanges())
		return tr("this program does not change the device");
	if (!writeBlocked_.isEmpty())
		return writeBlocked_;
	// By a program that locks them for a while.
	if (!transfers()->allowChanges())
		return tr("changes to the device are locked");
	if (const auto why = absence(); !why.isEmpty())
		return why;
	if (!known())
		return tr("the device has not said yet which one it is");
	if (connection_.protocolFile(path))
		return path == QStringLiteral("/telemetry/identity.bin") ? tr("it holds the device's name and is not written here") : tr("it is one of the connection's own files");
	const auto root = folder();
	if (root.isEmpty())
		return tr("this program keeps no files on this computer");
	const auto found = transfers()->deviceFolderFound(root, QLatin1Char('/') + deviceLabel());
	const auto file = found.isEmpty() ? QString{} : DeviceFileTransfers::localPathFor(found, path);
	// A's copy never goes to B.
	const auto copy = placeNow(here(), said);
	if (!putBack && !copy.isEmpty() && (file.isEmpty() || !samePlace(copy, file))) {
		const auto below = DeviceFileTransfers::localPathFor(root, path).mid(QDir::cleanPath(root).size());
		const QFileInfo own(!below.isEmpty() && copy.endsWith(below) ? copy.chopped(below.size()) : QString{});
		const auto id = connection_.deviceId();
		if (isFolderOf(id, own.fileName()))
			return samePlace(own.absolutePath(), root) && !found.isEmpty() ? tr("your copy is in the folder %1, and the files of this device are in %2 now").arg(own.fileName(), QFileInfo(found).fileName())
			                                                               : tr("your copy is in %1, and this program keeps the files of its devices in %2 now").arg(nativeOf(own.absolutePath()), nativeOf(root));
		if (id.isEmpty() && !own.fileName().isEmpty() && !own.fileName().endsWith(QLatin1Char(']')))
			return tr("your copy is of what was on %1, and this device does not say which one it is").arg(own.fileName());
		return isInside(root, copy) ? tr("it is the copy of %1, and another device is connected").arg(QDir(root).relativeFilePath(copy).section(QLatin1Char('/'), 0, 0))
		                            : tr("it is no copy of the device that is connected");
	}
	if (list()->loading())
		return tr("the list of files is being read");
	const auto listed = list_->fileAt(list_->indexOfPath(path));
	if (listed.isEmpty())
		return tr("the device does not list it now");
	const auto refused = listed.value(QStringLiteral("writable")).toBool() ? QString{} : tr("the device does not let it be written");
	if (putBack)
		return onTheWay_.contains(path) ? tr("it is being written") : refused;
	if (file.isEmpty() || !QFileInfo::exists(file))
		return tr("there is no copy of it on this computer yet: open it first");
	if (transfers_->uploading(file))
		return tr("it is being written");
	if (!refused.isEmpty())
		return refused;
	const auto* content = opened_ ? opened_->contentFor(file) : nullptr;
	const bool edited = content && content->modified();
	const auto size = edited ? qint64(content->size()) : QFileInfo(file).size(), theirs = listed.value(QStringLiteral("size")).toLongLong();
	if (listed.value(QStringLiteral("sizeKnown")).toBool() && size != theirs)
		return tr("your copy is %1 and the device's file %2, and the device cannot change the size of a file")
		    .arg(DeviceFilesModel::sizeText(quint64(size)), DeviceFilesModel::sizeText(quint64(theirs)));
	const auto state = DeviceFileTransfers::copyState(file, path);
	if (edited || !state.value(QStringLiteral("known")).toBool() || state.value(QStringLiteral("differs")).toLongLong() > 0)
		return {};
	// The device has it, and could not keep it: once more is another try.
	for (auto each = writing_.cbegin(); each != writing_.cend(); ++each)
		if (each->path == path && raised_.contains(keyOf(each.key())) && (!each->unkept.isEmpty() || each->found == Found::SentUnkept) && sameDevice(each->device, here(), each->connection == number_) != SameDevice::No)
			return {};
	return tr("your copy is the same as the device's file");
}

void TelemetryFiles::decideWrite(Wanted wanted)
{
	const QPointer<TelemetryFiles> alive(this);
	const auto path = wanted.path();
	const auto last = writing_.value(wanted.after);
	DeviceBytes::changed();
	// What went there and was not heard of may be the same as the copy: to write it again is a person's to say. What had been there before goes back whatever the copy is.
	const bool can = goesBack(last), back = can && (wanted.putBack || last.putBack);
	const auto why = whyNotWrite(path, false, wanted.copy);
	const auto whyBack = can ? whyNotWrite(path, true) : wanted.putBack && last.settled ? tr("it is settled by now") : wanted.putBack && !last.before.isEmpty() ? tr("what the device had before is no longer on this computer: %1").arg(nativeOf(last.before)) : why;
	// Asked where either of the two can go; the window has the other one grey.
	if (const bool goes = wanted.putBack ? can && whyBack.isEmpty() : why.isEmpty() || (!wanted.answered && can && whyBack.isEmpty()); !goes)
		return giveUp(wanted, wanted.putBack ? whyBack : back && !whyBack.isEmpty() ? whyBack : why);
	if (!alive)
		return;
	const auto folder = deviceFolder();
	const auto file = !alive || folder.isEmpty() ? QString{} : DeviceFileTransfers::localPathFor(folder, path);
	if (!alive)
		return;
	if (file.isEmpty())
		return giveUp(wanted, tr("no folder for its copy can be made in %1").arg(nativeOf(this->folder())));
	const auto stand = standOf(file, path);
	if (wanted.answered && (wanted.putBack || *wanted.answered == stand))
		return begin(wanted, folder, stand);
	const auto nobody = tr("each write to the device is asked about, and nothing in this program asks");
	if (!asksHere())
		return giveUp(wanted, nobody);
	// The one that was meant is another than the one of this folder: it does not go, and whyNotWrite() says why.
	const auto meant = wanted.copy.isEmpty() ? file : placeNow(here(), wanted.copy);
	const bool apart = !samePlace(meant, file);
	const auto* content = stand.edited ? opened()->contentFor(file) : nullptr;
	auto facts = apart ? DeviceFileTransfers::copyState(meant, path) : stand.state;
	const auto said = here();
	facts.insert(QVariantMap{{QStringLiteral("what"), QStringLiteral("write")},
	                         {QStringLiteral("path"), path},
	                         {QStringLiteral("name"), called(path)},
	                         {QStringLiteral("file"), apart ? meant : file},
	                         {QStringLiteral("size"), apart ? QFileInfo(meant).size() : stand.edited ? stand.bytes.size() : stand.place.size},
	                         {QStringLiteral("edited"), stand.edited && !apart},
	                         {QStringLiteral("changed"), !apart && content && content->hasReference() ? QVariant(content->referenceDiffers()) : facts.value(QStringLiteral("differs"))},
	                         {QStringLiteral("device"), told(said, folder)},
	                         {QStringLiteral("place"), place()},
	                         {QStringLiteral("since"), wanted.answered.has_value()}});
	facts.insert(QStringLiteral("kept"), keptFiles());
	// By its values where that is to be seen at once: a limit is more to a person than two bytes.
	if (!apart && stand.place.size <= fileDifferenceMost)
		if (const auto had = DeviceBytes::reference(file, path)) {
			QFile now(file);
			facts.insert(QStringLiteral("difference"), fileDifference(nameOf(path), had->bytes, stand.edited ? stand.bytes : now.open(QIODevice::ReadOnly) ? now.readAll() : QByteArray{}));
		}
	if (unsaid())
		facts.insert(QStringLiteral("unsure"), last.path.isEmpty() || last.place == place() || last.place.isEmpty()
		                                                ? unsureOf(meant, path)
		                                                : tr("This device does not say which one it is, and the last write of this file was on its way to what was on %1 then.").arg(last.place));
	if (!last.path.isEmpty() && last.outcome != DeviceFileTransfers::Outcome::None) {
		using Outcome = DeviceFileTransfers::Outcome;
		const auto outcome = last.outcome;
		facts.insert(QStringLiteral("after"), last.found == Found::Other       ? QStringLiteral("changed")
		                                      : last.found == Found::Part      ? QStringLiteral("partial")
		                                      : last.found == Found::Old       ? QStringLiteral("failed")
		                                      : last.found == Found::SentUnkept ? QStringLiteral("unkept")
		                                      : outcome == Outcome::Changed    ? QStringLiteral("changed")
		                                      : outcome == Outcome::NotKnown   ? QStringLiteral("unknown")
		                                      : outcome == Outcome::Partial    ? QStringLiteral("partial")
		                                      : outcome == Outcome::NotChecked ? QStringLiteral("unchecked")
		                                      : outcome == Outcome::ReadBackDiffers ? QStringLiteral("differs")
		                                      : !last.unkept.isEmpty()         ? QStringLiteral("unkept")
		                                                                       : QStringLiteral("failed"));
		facts.insert(QStringLiteral("why"), last.found == Found::Nothing ? last.result : troubleAt(wanted.after).words);
		facts.insert(QStringLiteral("before"), can ? beforeNow(last) : QString{});
		facts.insert(QStringLiteral("back"), back);
		facts.insert(QStringLiteral("other"), !last.putBack && last.touched && !apart && (stand.edited || !stand.sum.isEmpty()) && (stand.edited ? QCryptographicHash::hash(stand.bytes, QCryptographicHash::Sha256) : stand.sum) != QCryptographicHash::hash(last.sent.bytes, QCryptographicHash::Sha256));
	}
	wanted.answered.reset();
	ask(std::move(wanted), stand, std::move(facts), nobody);
}

// It was ordered, of these very bytes.
void TelemetryFiles::begin(const Wanted& wanted, const QString& folder, const Stand& stand)
{
	const QPointer<TelemetryFiles> alive(this);
	const auto path = wanted.path();
	const auto last = writing_.value(wanted.after);
	if (stand.edited && !wanted.putBack) {
		auto* content = opened()->contentFor(stand.file);
		const auto why = content ? content->save() : QString{};
		if (!alive)
			return;
		if (!why.isEmpty())
			return giveUp(wanted, tr("your copy could not be saved: %1").arg(why.endsWith(QLatin1Char('.')) ? why.chopped(1) : why));
	}
	Writing writing;
	writing.path = path;
	writing.twin = called(path) == path;
	writing.folder = folder;
	writing.file = wanted.putBack ? beforeNow(last) : stand.file;
	writing.device = here();
	writing.place = place();
	writing.at = QDateTime::currentDateTime();
	writing.connection = number_;
	writing.putBack = wanted.putBack;
	writing.after = wanted.after;
	// Read once: these are the bytes that the answer was given for, and they go, or none.
	QFile source(writing.file);
	if (!source.open(QIODevice::ReadOnly))
		return giveUp(wanted, tr("%1 cannot be read: %2").arg(nativeOf(writing.file), source.errorString()));
	writing.sent = {source.readAll(), transfers()->pieceSize()};
	const auto sum = QCryptographicHash::hash(writing.sent.bytes, QCryptographicHash::Sha256);
	if (wanted.putBack && sum != last.beforeSum)
		return giveUp(wanted, tr("what the device had before was changed on this computer since, and does not go back: %1").arg(nativeOf(writing.file)));
	if (!wanted.putBack && (stand.edited ? writing.sent.bytes != stand.bytes : sum != stand.sum))
		// Another program was at it in this very moment: asked anew.
		return decideWrite(wanted);
	// The device's file has to be the one that the copy was read from; where that was asked about, or cannot be known, it goes, and is kept here first.
	writing.agreed = last.outcome == DeviceFileTransfers::Outcome::Changed;
	const bool over = wanted.putBack || writing.agreed || !stand.state.value(QStringLiteral("known")).toBool();
	// What had been there before the first one is what goes back, however often it is tried, also by a new write(); and what it is made of since then is known. Of a device without
	// an ID, on another connection, a person has answered for that by Write again.
	const auto open = unsettled(path, writing.device, number_);
	const auto from = open.isEmpty() ? last : writing_.value(open);
	if (!from.path.isEmpty() && sameDevice(from.device, writing.device, from.connection == number_) != SameDevice::No) {
		writing.before = from.before;
		writing.home = from.home;
		writing.earlier = from.earlier;
		writing.beforeSum = from.beforeSum;
		writing.base = from.base;
		writing.left = from.left;
		if (from.touched)
			writing.left.append(from.sent);
	}
	if (wanted.putBack) {
		writing.before = writing.file;
		writing.home = homeNow(last);
		writing.beforeSum = last.beforeSum;
	}
	// What goes is what stands there now: nobody types on over it without meaning to, and nothing else reads the device's file meanwhile.
	const QPointer<FileContent> shown(opened()->contentFor(stand.file));
	if (shown && !wanted.putBack)
		shown->setEditing(false);
	if (alive && shown)
		shown->stopLive();
	if (!alive)
		return;
	begun_ = writing;
	const int row = transfers()->uploadBytes(path, find(path).index, writing.file, writing.sent.bytes, wanted.putBack ? writing.home : folder, over, opened());
	if (!alive)
		return;
	if (row < 0) {
		begun_.reset();
		return giveUp(wanted, tr("it could not be begun"));
	}
	belongs(transfers_->idAt(row));
	// Never a step: the first Undo in the file says so.
	if (shown)
		shown->history()->noteIrreversible(tr("Writing %1 to the device is not undone; Undo changes only the copy on this computer.").arg(called(writing)));
	if (alive)
		Q_EMIT writingChanged();
}

void TelemetryFiles::belongs(const QString& id)
{
	if (begun_ && !id.isEmpty())
		writing_.insert(id, *std::exchange(begun_, std::nullopt));
}

QVariantMap TelemetryFiles::keptFiles() const
{
	const auto root = folder();
	const auto found = root.isEmpty() || !known() || !transfers_ ? QString{} : transfers_->deviceFolderFound(root, QLatin1Char('/') + deviceLabel());
	int count = 0;
	qint64 size = 0;
	if (!found.isEmpty())
		for (const auto& among : {versions, written})
			for (QDirIterator each(found + among, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories); each.hasNext();) {
				each.next();
				// The latest is read anew each time, and no earlier one.
				if (each.filePath().startsWith(found + versions + QStringLiteral("latest/")))
					continue;
				++count;
				size += each.fileInfo().size();
			}
	return {{QStringLiteral("folder"), found.isEmpty() ? QString{} : (found + versions).chopped(1)}, {QStringLiteral("count"), count}, {QStringLiteral("size"), size}};
}

// Each piece of it is whole from before them, or from one of them: one was cut here, and the next one there. By its pieces and not by its bytes: a number that a colleague has made of
// the figures of two of ours is his.
bool TelemetryFiles::leftSo(const QByteArray& device, const QByteArray& base, const QList<Sent>& left)
{
	if (base.size() != device.size() || !std::all_of(left.cbegin(), left.cend(), [&](const Sent& each) { return each.bytes.size() == device.size() && each.piece > 0; }))
		return false;
	for (qsizetype at = 0; at < device.size();) {
		auto end = device.size();
		for (const auto& each : left)
			end = std::min(end, (at / each.piece + 1) * qsizetype(each.piece));
		const auto here = [&, from = at](const QByteArray& each) { return QByteArrayView(each).sliced(from, end - from) == QByteArrayView(device).sliced(from, end - from); };
		if (!here(base) && std::none_of(left.cbegin(), left.cend(), [&](const Sent& each) { return here(each.bytes); }))
			return false;
		at = end;
	}
	return true;
}

DeviceFileTransfers::Stop TelemetryFiles::keepBefore(const QString& id, const QString& file, const QString& path, const QByteArray& device)
{
	belongs(id);
	const auto writing = writing_.find(id);
	const bool ours = writing != writing_.end();
	// The last moment before the first byte: the program's own reason may have come since it was answered. And it is the device that it was ordered for.
	if (ours && !writeBlocked_.isEmpty())
		return {writeBlocked_};
	if (ours && (writing->connection != number_ || writing->device.id != connection_.deviceId()))
		return {tr("it was ordered for %1, and this is another device").arg(nameAndId(writing->device))};
	// In the folder that it was ordered in: `folder` may be another one by now, or none.
	const auto root = folder();
	const auto parts = ours || root.isEmpty() ? QStringList{} : QDir(root).relativeFilePath(file).split(QLatin1Char('/'));
	if (!ours && (parts.size() < 2 || !isInside(root, file)))
		return {};
	const auto into = ours ? placeNow(writing->device, writing->folder) : root + QLatin1Char('/') + parts[0], copy = DeviceFileTransfers::localPathFor(into, path);
	const auto has = [&](const QString& each) {
		QFile there(each);
		return !each.isEmpty() && there.size() == device.size() && there.open(QIODevice::ReadOnly) && there.readAll() == device;
	};
	// What was read back after the last one is known of the copy that went then.
	const auto last = ours ? writing_.value(writing->after) : Writing{};
	const auto known = [&] { return DeviceBytes::matches(copy, path, device) || (!last.path.isEmpty() && DeviceBytes::matches(copyNow(last), path, device)); };
	const bool made = ours && !writing->base.isEmpty() && leftSo(device, writing->base, writing->left);
	// It was left part old, part new, and stands there otherwise now; or what goes there is not the copy, and something else stands there than a person knows of. But what was read back is
	// known, whatever the device had made of it.
	if (ours && !made && !writing->agreed && (writing->putBack || !writing->left.isEmpty()) && !known())
		return {tr("the device's file is not the one that the last try left there: changed there since, or another device"), true};
	// A whole file of ours, which came there though nobody heard of it: that is what stood there, and no part of anything. Only a mixture is nobody's file, and what was there before
	// it is what goes back.
	const bool whole = made && std::any_of(writing->left.cbegin(), writing->left.cend(), [&](const Sent& each) { return each.bytes == device; });
	if (ours && (!made || whole)) {
		writing->base = device;
		writing->left.clear();
		if (!writing->putBack) {
			if (whole && !writing->before.isEmpty())
				writing->earlier = writing->before;
			writing->before.clear();
		}
	}
	// It is here already: as what had been there before, as the copy, or as what goes there now.
	if (has(copy) || has(file) || (ours && has(beforeNow(*writing))))
		return {};
	// The disk has its time for it: the write waits, and everything here is looked at once more.
	if (!keeping_.contains(id)) {
		const auto version = versionFile(into, path, QDateTime::currentDateTime(), false);
		keeping_.insert(id, {version, std::nullopt});
		saveLater(version, device, {}, [this, id](const QString& why) {
			if (const auto at = keeping_.find(id); at != keeping_.end())
				at->second = why;
			transfers_->goOnWriting(id);
		});
		return {.waits = true};
	}
	const auto [version, kept] = keeping_.value(id);
	if (!kept)
		return {.waits = true};
	if (!kept->isEmpty())
		return {tr("what the device has could not be kept on this computer first: %1").arg(*kept)};
	// What stood there before the first one; and where somebody has taken that away on this computer, it is here once more.
	if (ours && (writing->before.isEmpty() || (!writing->putBack && device == writing->base))) {
		writing->before = version;
		writing->home = into;
		writing->beforeSum = QCryptographicHash::hash(device, QCryptographicHash::Sha256);
	}
	return {};
}

void TelemetryFiles::ran(const QString& id, int row, State state, const QString& result)
{
	using Outcome = DeviceFileTransfers::Outcome;
	const QPointer<TelemetryFiles> alive(this);
	const auto outcome = Outcome(transfers_->outcomeAt(row));
	const bool whole = state == State::Written && outcome == Outcome::Checked && transfers_->unkeptAt(row).isEmpty();
	const auto writing = writing_.value(id);
	const bool touched = writing.touched;
	if (writing.putBack) {
		// It is no copy that anybody goes on with; the copy is told what the device has now, or that nobody knows it.
		DeviceBytes::forget(writing.file);
		QFile back(writing.file);
		const auto had = whole && back.open(QIODevice::ReadOnly) ? std::optional(back.readAll()) : std::nullopt;
		// In the folder of now, and in the one that it came from.
		auto folders = QStringList{writing.folder, writing.home};
		folders.removeDuplicates();
		for (const auto& folder : std::as_const(folders)) {
			const auto copy = DeviceFileTransfers::localPathFor(folder, writing.path);
			if (folder != writing.folder && !QFileInfo::exists(copy))
				continue;
			if (touched && !whole)
				DeviceBytes::forget(copy);
			if (had)
				(void)DeviceBytes::keepLater(folder, copy, writing.path, *had, QDateTime::currentDateTime());
			if (auto* content = opened()->contentFor(copy))
				content->refreshReference();
			if (!alive)
				return;
		}
		if (list_)
			list_->refreshCopies();
	}
	// What was said of this file of this device before is past: settled, once it is whole; and else what is said now is the later word. But where nothing was
	// written now, one that was left part old, part new is so still.
	QStringList past;
	for (auto each = writing_.cbegin(); each != writing_.cend(); ++each) {
		if (each.key() != id && each->path == writing.path && (touched || !each->touched) &&
		    (each.key() == writing.after || sameDevice(each->device, writing.device, each->connection == writing.connection) == SameDevice::Yes))
			past.append(keyOf(each.key()));
	}
	for (const auto& key : std::as_const(past)) {
		if (!alive || !raised_.remove(key))
			continue;
		mixed_.remove(key);
		if (whole)
			log_.problems()->resolve(key);
		else
			log_.problems()->withdraw(key);
	}
	// Nor does a row of Transfers go on saying it: this one has taken its place. Not in this turn, for its end is being told.
	QStringList rows;
	for (const auto& key : std::as_const(past))
		if (const int row = alive ? transfers_->rowOfId(idOf(key)) : -1; row >= 0 && transfers_->stateAt(row) != int(State::Written))
			rows.append(idOf(key));
	if (!rows.isEmpty())
		QMetaObject::invokeMethod(this, [this, rows] { transfers_->forget(rows); }, Qt::QueuedConnection);
	if (whole) {
		settleAll(writing);
		const auto line = (writing.putBack ? tr("%1 on %2 has again what it had before: %3") : tr("%1 written to %2: %3")).arg(writing.path, whose(writing), result);
		const auto kept = keptWords(writing);
		if (alive && says_)
			log_.add(kept.isEmpty() ? line : tr("%1. %2").arg(line, kept), tr("Files"));
	}
	if (alive)
		Q_EMIT copiesChanged();
	if (alive)
		Q_EMIT writingChanged();
	if (alive)
		Q_EMIT troubleChanged();
	if (alive)
		Q_EMIT finished(writing.path, whole ? QString{} : result);
	// What a person has to say yet, he is asked at once, while the device is there.
	if (alive && there() && writing.connection == number_ && (outcome == Outcome::Changed || outcome == Outcome::NotKnown || outcome == Outcome::Partial) && asksHere()) {
		Wanted next;
		next.how = How::Write;
		next.paths = QStringList{writing.path};
		next.after = id;
		waiting_.prepend(std::move(next));
		this->next();
	}
}

// One line for all that were asked for together, when the last of them has ended.
void TelemetryFiles::saySaved(const QString& id, const QString& path, const QString& file, bool saved)
{
	auto together = together_.take(id);
	if (!together) {
		together = std::make_shared<Together>();
		together->left = 1;
		together->folder = QFileInfo(file).absolutePath();
	}
	if (saved) {
		++together->saved;
		together->path = path;
		together->file = file;
	}
	if (--together->left > 0 || together->saved == 0)
		return;
	const auto folder = nativeOf(together->folder);
	log_.add(together->saved > 1                              ? tr("%L1 files saved to %2").arg(together->saved).arg(folder)
	         : nameOf(together->path) == nameOf(together->file) ? tr("%1 saved to %2").arg(together->path, folder)
	                                                            : tr("%1 saved as %2").arg(together->path, nativeOf(together->file)),
	         tr("Files"));
}

void TelemetryFiles::sayTroubles()
{
	const QPointer<TelemetryFiles> alive(this);
	const auto keys = raised_;
	for (const auto& key : keys)
		if (alive && writing_.contains(idOf(key)))
			sayTrouble(idOf(key));
}

void TelemetryFiles::sayTrouble(const QString& id)
{
	const auto trouble = troubleAt(id);
	if (trouble.words.isEmpty())
		return;
	const QPointer<TelemetryFiles> alive(this);
	const auto it = writing_.value(id);
	raise(keyOf(id), trouble.words, !trouble.error);
	// Its row says the same; and how it ended where nothing more is known of it.
	if (alive && transfers_)
		transfers_->judge(id, false, trouble.brief.isEmpty() ? it.result : trouble.brief);
	if (alive)
		Q_EMIT troubleChanged();
}

void TelemetryFiles::sayFound(const QString& id)
{
	const QPointer<TelemetryFiles> alive(this);
	const auto trouble = troubleAt(id);
	if (says_)
		trouble.error ? log_.error(trouble.words, tr("Files")) : log_.warning(trouble.words, tr("Files"));
	if (alive)
		sayTrouble(id);
}

TelemetryFiles::Trouble TelemetryFiles::troubleAt(const QString& id) const
{
	using Outcome = DeviceFileTransfers::Outcome;
	const auto at = writing_.constFind(id);
	if (at == writing_.cend() || at->settled || at->outcome == Outcome::None)
		return {};
	const auto& it = *at;
	const auto name = called(it), who = whose(it), sentAt = timeOf(it.at);
	const bool back = it.putBack;
	const auto sentence = [](const QString& words) { return words.endsWith(QLatin1Char('.')) ? words : words + QLatin1Char('.'); };
	const std::pair again(QStringLiteral("write"), back ? tr("Put it back again\u2026") : tr("Write again\u2026")), away(QStringLiteral("putAway"), tr("Put away"));
	const int seconds = int((it.pace.took + 999) / 1000);
	const std::pair look(QStringLiteral("check"), it.found != Found::Nothing ? tr("Check again") : seconds < 1 ? tr("Check it") : seconds < 100 ? tr("Check it (about %1 s)").arg(seconds) : tr("Check it (about %1 min)").arg((seconds + 59) / 60));
	Trouble out;
	out.error = !it.warns;
	// It is being read now, and takes long enough to be told of.
	if (checking_ == id && checkTime_.elapsed() >= checkQuietMs) {
		const int percent = int(100 * std::max(0.0, transfers_->lookProgress()));
		out.words = tr("Checking %1, %2 %").arg(name, QString::number(percent));
		out.brief = tr("Checking, %1 %").arg(percent);
		out.ways = {{QStringLiteral("cancel"), tr("Cancel")}};
		return out;
	}
	if (it.found != Found::Nothing) {
		// Somebody may have gone on with the copy since.
		if (const auto place = copyNow(it); DeviceFileTransfers::Place::of(place) != it.copyWas) {
			QFile copy(place);
			it.copyWas = DeviceFileTransfers::Place::of(place);
			it.copySame = copy.size() == it.sent.bytes.size() && copy.open(QIODevice::ReadOnly) && copy.readAll() == it.sent.bytes;
		}
		const auto mine = it.copySame ? tr("your copy") : tr("what you sent at %1").arg(sentAt);
		const auto checked = [&](const QString& words) { return tr("%1 %2, checked at %3.").arg(words, who, timeOf(it.foundAt)); };
		const auto brief = [&](const QString& words) { return tr("%1 \u00b7 checked at %2").arg(words, timeOf(it.foundAt)); };
		switch (it.found) {
			case Found::Sent:
				return {};
			case Found::SentUnkept:
				out.words = checked(back ? tr("%1 has again what it had before, but may lose it when the device restarts.").arg(name) : tr("%1 has %2, but may lose it when the device restarts.").arg(name, mine));
				out.brief = brief(back ? tr("Put back, and may be lost when the device restarts") : tr("Written, and may be lost when the device restarts"));
				out.error = false;
				out.ways = {again, away};
				break;
			case Found::Old:
				out.words = checked(back ? tr("%1 was not put back: it is as it was.").arg(name) : tr("%1 is as it was before: nothing of %2 is there.").arg(name, mine));
				out.brief = brief(back ? tr("Not put back: the device's file is as it was") : tr("Not written: the device's file is as it was before"));
				out.error = false;
				out.ways = {again, away};
				break;
			case Found::Part:
				out.words = checked(tr("%1 is part old, part new.").arg(name));
				out.brief = brief(tr("Part old, part new"));
				out.error = true;
				out.ways = {again};
				if (!back && goesBack(it))
					out.ways.append({QStringLiteral("putBack"), tr("Put back what it had\u2026")});
				break;
			case Found::Unlisted:
				out.words = checked(tr("%1 is not on the device now.").arg(name));
				out.brief = brief(tr("Not on the device now"));
				out.error = true;
				out.ways = {look};
				break;
			case Found::Unread:
				out.words = checked(tr("%1 cannot be read now: %2.").arg(name, it.foundWhy));
				out.brief = brief(tr("Cannot be read now: %1").arg(it.foundWhy));
				out.error = true;
				out.ways = {look};
				break;
			default:
				out.words = checked(back ? tr("%1 is not what it had before, nor what stood there then.").arg(name) : tr("%1 is neither %2 nor what it had before.").arg(name, mine));
				out.brief = brief(back ? tr("Neither what it had before, nor what stood there then") : tr("Neither %1 nor what it had before").arg(mine));
				out.error = true;
				out.ways = {{QStringLiteral("open"), tr("Open the device's file")}, again};
		}
	} else {
		const bool still = !it.warns && it.outcome == Outcome::ReadBackDiffers;
		out.words = tr("%1: %2 %3, %4.").arg(name, still ? sentence(it.result) + QLatin1Char(' ') + tr("The device's file may be part old, part new still.") : sentence(it.result), who, sentAt);
		out.ways = {again};
		// The same device is there again, and it is not looked at by itself: why, and the way to it.
		const auto same = it.touched && it.connection != number_ && there() && known() ? sameDevice(it.device, here()) : SameDevice::No;
		const auto why = same == SameDevice::NotSaid ? tr(" This device does not say which one it is, so it was not checked.")
		                 : it.tries >= 2             ? tr(" The connection went twice while it was checked.")
		                                             : QString{};
		if (same != SameDevice::No && (!why.isEmpty() || it.byHand || it.pace.took > checkMostMs)) {
			out.words = tr("%1%2 %3, %4.").arg(it.outcome == Outcome::Partial || still ? tr("%1 may be part old, part new.").arg(name)
			                                   : back                              ? tr("%1 was put back and not checked.").arg(name)
			                                                                       : tr("%1 was written and not checked.").arg(name),
			                                   why, who, sentAt);
			out.ways.append(look);
		}
	}
	// Nothing is offered that this program does not do. Where changes are locked for a while a press says so.
	if (!session_.allowChanges())
		out.ways.removeIf([](const std::pair<QString, QString>& way) { return way.first == QStringLiteral("write") || way.first == QStringLiteral("putBack"); });
	return out;
}

QVariantMap TelemetryFiles::troubleOf(const QString& copy) const
{
	// The later word of two; but one that was refused at once does not hide what the one before it has left there.
	qulonglong last = 0;
	bool touched = false;
	for (auto each = writing_.cbegin(); each != writing_.cend(); ++each)
		if (!each->settled && raised_.contains(keyOf(each.key())) && each->touched >= touched && samePlace(copyNow(*each), copy)) {
			last = each->touched == touched ? std::max(last, each.key().toULongLong()) : each.key().toULongLong();
			touched = each->touched;
		}
	const auto id = QString::number(last);
	const auto trouble = last == 0 ? Trouble{} : troubleAt(id);
	if (trouble.words.isEmpty())
		return {};
	QVariantList ways;
	for (const auto& [way, text] : trouble.ways)
		ways.append(QVariantMap{{QStringLiteral("way"), way}, {QStringLiteral("text"), text}});
	return {{QStringLiteral("id"), id}, {QStringLiteral("words"), trouble.words}, {QStringLiteral("error"), trouble.error}, {QStringLiteral("checking"), checking_ == id}, {QStringLiteral("ways"), ways}};
}

bool TelemetryFiles::goOn(const QString& id, const QString& way)
{
	const auto at = writing_.find(id);
	if (at == writing_.end())
		return false;
	const QPointer<TelemetryFiles> alive(this);
	if (way == QStringLiteral("write") || way == QStringLiteral("putBack"))
		return writeAgain(id);
	if (way == QStringLiteral("check"))
		return check(id, true);
	if (way == QStringLiteral("open")) {
		if (there() && known() && sameDevice(at->device, here(), at->connection == number_) == SameDevice::No)
			return refuse(tr("%1 was not opened: it is of %2, and this is another device").arg(called(*at), nameAndId(at->device)));
		return openBeside(at->path);
	}
	if (way == QStringLiteral("cancel") && checking_ == id) {
		at->byHand = true;
		transfers_->stopLook();
		return true;
	}
	if (way != QStringLiteral("putAway"))
		return false;
	// A person knows it, and wants no more of it.
	const auto writing = *at;
	settleAll(writing);
	mixed_.remove(keyOf(id));
	if (raised_.remove(keyOf(id)))
		log_.problems()->withdraw(keyOf(id));
	if (alive)
		Q_EMIT troubleChanged();
	return true;
}

void TelemetryFiles::settleAll(const Writing& writing)
{
	for (auto each = writing_.begin(); each != writing_.end(); ++each)
		if (each->path == writing.path && sameDevice(each->device, writing.device, each->connection == writing.connection) == SameDevice::Yes) {
			each->sent = {};
			each->base.clear();
			each->left.clear();
			each->touched = false;
			each->settled = true;
		}
}

QString TelemetryFiles::touchedLast(const QString& path, const DeviceSaid& device, int connection) const
{
	qulonglong last = 0;
	for (auto each = writing_.cbegin(); each != writing_.cend(); ++each)
		if (each->path == path && each->touched && !each->settled && sameDevice(each->device, device, each->connection == connection) == SameDevice::Yes)
			last = std::max(last, each.key().toULongLong());
	return last == 0 ? QString{} : QString::number(last);
}

bool TelemetryFiles::othersAsk()
{
	if (std::exchange(othersOn_, number_) != number_)
		others_ = false;
	const auto storage = connection_.storage();
	if (LineReaders::any(storage.get()))
		return true;
	if (!others_ && there()) {
		// As the connection is set up there are several of its own on their way at once, and nobody can tell whose they are. Then each of ours has one.
		const bool setUp = (list_ && list_->loading()) || connection_.identityState() == ConnectionSession::IdentityState::Reading || connection_.modbusMapState() == ConnectionSession::ModbusMapState::Reading;
		const std::size_t ours = transfers_ ? std::size_t(transfers_->lookPending()) + (transfers_->activeCount() > 0 ? 1U : 0U) : 0U;
		const std::size_t pending = setUp ? 0U : storage ? storage->inspector.pending() : connection_.busy() ? 1U : 0U;
		using Watch = ConnectionSession::WatchState;
		others_ = connection_.watchState() == Watch::Starting || connection_.watchState() == Watch::Running || connection_.unsolicitedPushes() > 0 || pending > ours;
	}
	return others_;
}

void TelemetryFiles::lookAgain()
{
	if (writing_.isEmpty() || !checking_.isEmpty() || !there() || !known() || !list_ || list_->loading() || !list_->available() || !transfers_ || transfers_->activeCount() > 0 || !question_.isEmpty())
		return;
	QList<qulonglong> ids;
	for (auto each = writing_.cbegin(); each != writing_.cend(); ++each)
		// By its ID it is that very device, on another connection than the one that was cut. Not where it takes long, nor for ever.
		if (each->touched && !each->settled && each->found == Found::Nothing && !each->byHand && each->tries < 2 && each->connection != number_ && !each->device.id.isEmpty() &&
		    sameDevice(each->device, here()) == SameDevice::Yes && each->pace.took > 0 && each->pace.took <= checkMostMs && raised_.contains(keyOf(each.key())) &&
		    each.key() == touchedLast(each->path, each->device, each->connection))
			ids.append(each.key().toULongLong());
	std::sort(ids.begin(), ids.end());
	const QPointer<TelemetryFiles> alive(this);
	for (const auto id : std::as_const(ids))
		if (alive && check(QString::number(id), false))
			return;
}

bool TelemetryFiles::check(const QString& id, bool pressed)
{
	const auto at = writing_.find(id);
	if (at == writing_.end() || at->settled || at->sent.bytes.isEmpty() || !checking_.isEmpty())
		return false;
	const auto no = [&](const QString& why) { return pressed && refuse(tr("%1 was not checked: %2").arg(called(*at), why)); };
	if (const auto why = absence(); !why.isEmpty())
		return no(why);
	if (!known() || !list_ || list_->loading())
		return no(tr("the list of files is being read"));
	if (!question_.isEmpty())
		return no(tr("a question waits for its answer"));
	if (sameDevice(at->device, here(), at->connection == number_) == SameDevice::No)
		return no(tr("it was written to %1, and this is another device").arg(nameAndId(at->device)));
	const auto listed = find(at->path);
	if (listed.index < 0) {
		at->foundAt = QDateTime::currentDateTime();
		at->found = Found::Unlisted;
		sayFound(id);
		return pressed;
	}
	const QPointer<TelemetryFiles> alive(this);
	if (!transfers()->look(at->path, listed.index, qulonglong(at->sent.bytes.size()), at->pace, pressed ? std::function<bool()>{} : [this] { return !othersAsk(); }, [this, id, pressed](const DeviceFileTransfers::Look& look) { checked(id, pressed, look); }))
		return alive && no(tr("another file is on its way"));
	checking_ = id;
	checkTime_.start();
	checkSaid_.invalidate();
	QTimer::singleShot(checkQuietMs + 20, this, [this, id] {
		if (checking_ == id && checkTime_.elapsed() >= checkQuietMs)
			sayTrouble(id);
	});
	return true;
}

void TelemetryFiles::checked(const QString& id, bool pressed, const DeviceFileTransfers::Look& look)
{
	checking_.clear();
	const auto at = writing_.find(id);
	if (at == writing_.end() || at->settled)
		return;
	const QPointer<TelemetryFiles> alive(this);
	const auto copy = copyNow(*at);
	if (look.stopped) {
		// Whatever somebody wanted went before it; it has its turn after that.
		checkSoon_.start();
	} else if (look.lost) {
		at->tries += pressed ? 0 : 1;
	} else if (look.late) {
		// The button says it as this line is now, or no time where nobody knows it.
		at->pace.took = look.takesMs;
		at->byHand = true;
	} else if (!look.why.isEmpty()) {
		++at->tries;
		at->foundAt = QDateTime::currentDateTime();
		at->found = Found::Unread;
		at->foundWhy = look.why;
	} else {
		// By what was sent, and not by the copy, which may be another by now. That it stands there says nothing of a restart: that takes the device's own word, and it had given it only where it
		// was whole and kept before the line went.
		at->foundAt = QDateTime::currentDateTime();
		auto left = at->left;
		left.append(at->sent);
		const bool kept = at->outcome != DeviceFileTransfers::Outcome::Partial && at->unkept.isEmpty() && !at->untilRestart;
		at->found = !look.whole                       ? Found::Other
		            : look.bytes == at->sent.bytes    ? (kept ? Found::Sent : Found::SentUnkept)
		            : look.bytes == at->base          ? Found::Old
		            : leftSo(look.bytes, at->base, left) ? Found::Part
		                                              : Found::Other;
		// The next write has something to compare with. The copy, its tab and its edits stay as they are.
		if (look.whole && QFileInfo::exists(copy)) {
			(void)DeviceBytes::keepLater(copy.chopped(DeviceFileTransfers::localPathFor(at->folder, at->path).size() - at->folder.size()), copy, at->path, look.bytes, QDateTime::currentDateTime(), !at->putBack && look.bytes == at->sent.bytes);
			if (auto* content = opened()->contentFor(copy))
				content->refreshReference();
			if (alive && list_)
				list_->refreshCopies();
			if (alive)
				Q_EMIT copiesChanged();
		}
	}
	if (!alive)
		return;
	const auto it = writing_.value(id);
	const auto key = keyOf(id), name = called(it);
	if (it.found == Found::Sent) {
		const auto words = tr("%1 %2, checked at %3.").arg(it.putBack ? tr("%1 has again what it had before.").arg(name) : tr("%1 has what you sent at %2.").arg(name, timeOf(it.at)), whose(it), timeOf(it.foundAt));
		const auto kept = keptWords(it);
		settleAll(it);
		mixed_.remove(key);
		if (raised_.remove(key))
			log_.problems()->resolveWith(key, kept.isEmpty() ? words : tr("%1 %2").arg(words, kept));
		if (alive)
			transfers_->judge(id, true, tr("Written \u00b7 checked at %1").arg(timeOf(it.foundAt)));
	} else {
		if (it.found == Found::Part)
			mixed_.insert(key);
		else if (it.found == Found::Old || it.found == Found::Other || it.found == Found::SentUnkept)
			mixed_.remove(key);
		look.stopped || look.lost || look.late ? sayTrouble(id) : sayFound(id);
	}
	if (alive)
		Q_EMIT writingChanged();
	if (alive)
		Q_EMIT troubleChanged();
	if (alive && !look.stopped)
		checkSoon_.start();
}

void TelemetryFiles::raise(const QString& key, const QString& words, bool warning)
{
	raised_.insert(key);
	const QPointer<TelemetryFiles> alive(this);
	log_.problems()->raise(key, warning ? Severity::Warning : Severity::Error, says_ ? tr("Files") : tr("Transfers"), words);
	if (alive)
		offer(key);
}

// The link on a problem: there while a press can do something.
void TelemetryFiles::offer(const QString& key)
{
	const int row = transfers_->rowOfId(idOf(key));
	const bool writes = row >= 0 && transfers_->outcomeAt(row) != int(DeviceFileTransfers::Outcome::None), ours = writing_.contains(idOf(key));
	// A write that was ordered here is asked about anew, on another connection too.
	const bool can = (row >= 0 || ours) && (ours || (transfers_->stateAt(row) == int(State::Failed) && !left_.contains(key))) && (transfers_->allowChanges() || !(writes || ours));
	if (!ours)
		return log_.problems()->offer(key, can ? tr("Try again") : QString{});
	const auto ways = troubleAt(idOf(key)).ways;
	const QPointer<TelemetryFiles> alive(this);
	log_.problems()->offer(key, ways.isEmpty() ? QString{} : ways[0].second);
	if (alive)
		log_.problems()->offerAlso(key, ways.size() > 1 ? ways[1].second : QString{});
}

void TelemetryFiles::offerAll()
{
	const QPointer<TelemetryFiles> alive(this);
	const auto keys = raised_;
	for (const auto& key : keys)
		if (alive)
			offer(key);
}

// Rows of Transfers were cleared: their problems go with them.
void TelemetryFiles::cleared()
{
	const QPointer<TelemetryFiles> alive(this);
	const auto keys = raised_;
	for (const auto& key : keys) {
		if (!alive)
			return;
		if (transfers_->rowOfId(idOf(key)) >= 0)
			continue;
		// The list is tidied, and the device's file is what it is.
		if (const auto each = writing_.constFind(idOf(key)); each != writing_.cend() && each->touched && !each->settled)
			continue;
		raised_.remove(key);
		log_.problems()->resolve(key);
	}
	if (!alive)
		return;
	// What is not settled is known as long as this session is; and what somebody is asked about, or will be, until he has answered.
	const auto asks = [this](const QString& id) { return (!question_.isEmpty() && asked_.after == id) || std::any_of(waiting_.cbegin(), waiting_.cend(), [&](const Wanted& each) { return each.after == id; }); };
	writing_.removeIf([&](const auto& each) { return transfers_->rowOfId(each.key()) < 0 && !asks(each.key()) && (each->settled || (!each->touched && each->left.isEmpty())); });
	const auto gone = [this](const QString& key) { return transfers_->rowOfId(idOf(key)) < 0 && !writing_.contains(idOf(key)); };
	mixed_.removeIf(gone);
	left_.removeIf(gone);
	reading_.removeIf([this](const auto& each) { return transfers_->rowOfId(each.key()) < 0; });
	together_.removeIf([this](const auto& each) { return transfers_->rowOfId(each.key()) < 0; });
	// Nor over the open file.
	Q_EMIT troubleChanged();
}

void TelemetryFiles::tryAgain(const QString& key)
{
	if (!raised_.contains(key))
		return;
	if (writing_.contains(idOf(key))) {
		if (const auto ways = troubleAt(idOf(key)).ways; !ways.isEmpty())
			(void)pressed(idOf(key), [this, id = idOf(key), way = ways[0].first] { return goOn(id, way); });
		return;
	}
	const int row = transfers_->rowOfId(idOf(key));
	if (row < 0 || transfers_->stateAt(row) != int(State::Failed) ||
	    (!transfers_->allowChanges() && transfers_->outcomeAt(row) != int(DeviceFileTransfers::Outcome::None)))
		return;
	const auto name = calledAt(row);
	const QPointer<TelemetryFiles> alive(this);
	// Read to be opened, and its copy is a changed one by now: that needs more than another try.
	if (const auto reading = reading_.constFind(idOf(key)); reading != reading_.cend() && !reading->beside) {
		const auto path = reading->path, file = transfers_->localFileAt(row);
		DeviceBytes::changed();
		// Of the device that is there, wherever its copies are kept by now: the same path of another one is another file.
		if (there() && known() && sameDevice(reading->device, here(), reading->connection == number_) != SameDevice::No && (!mayOpen(file).isEmpty() || diskStand(file, path).asks())) {
			if (open(path) && alive) {
				raised_.remove(key);
				log_.problems()->resolve(key);
			}
			return;
		}
	}
	if (transfers_->retry(row) || !alive)
		return;
	// It began on a connection that has ended, and only its row would say so.
	left_.insert(key);
	raise(key, there() ? tr("%1: not tried again, the connection is another one now. Choose the file again.").arg(name)
	                   : tr("%1: not tried again, its connection has ended. Connect and choose the file again.").arg(name));
}

} // namespace telemetry::ux
