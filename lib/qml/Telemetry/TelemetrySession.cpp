/*
 * @file TelemetrySession.cpp
 * @brief The QML-owned connection over the SDK's session and the panels' binding.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "TelemetrySession.hpp"
#include "ArrayReader.hpp"
#include "DescriptionRows.hpp"
#include "SessionLog.hpp"
#include "TelemetryFiles.hpp"
#include "TelemetryLink.hpp"
#include "Telling.hpp"
#include <Telemetry/UX/DeviceHere.hpp>
#include <Telemetry/UX/DeviceNames.hpp>
#include <Telemetry/UX/NumberArrays.hpp>
#include <Telemetry/UX/SessionProblems.hpp>
#include <Telemetry/UX/ValueReader.hpp>
#include <Telemetry/UX/WatchSource.hpp>
#include <integration/qt/DescriptionChanges.hpp>
#include <integration/qt/DeviceTypes.hpp>
#include <telemetry/runtime/OwnedSchema.hpp>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QSaveFile>
#include <QtCore/QTimer>
#include <algorithm>
#include <utility>

namespace telemetry::ux {
using integration::qt::ConnectionSession;

namespace {
// This program's set of that name; nothing when it has none.
integration::qt::DeviceTypes typesCalled(const QString& name)
{
	const auto sets = integration::qt::deviceTypes();
	const auto at = std::find_if(sets.cbegin(), sets.cend(), [&name](const auto& each) { return each.name == name; });
	return at == sets.cend() ? integration::qt::DeviceTypes{} : *at;
}

// In groups of four, as the views of a descriptor write it: "3F2A 91C0 7BE4 0D11".
QString groupsOf(quint64 fingerprint)
{
	const auto digits = QStringLiteral("%1").arg(fingerprint, 16, 16, QLatin1Char('0')).toUpper();
	return QStringList{digits.mid(0, 4), digits.mid(4, 4), digits.mid(8, 4), digits.mid(12, 4)}.join(QLatin1Char(' '));
}

QString fingerprintOf(const QByteArray& descriptor)
{
	if (descriptor.isEmpty())
		return {};
	const runtime::OwnedSchema read({reinterpret_cast<const std::byte*>(descriptor.constData()), std::size_t(descriptor.size())});
	return read ? groupsOf(read.schema().fingerprint()) : QString{};
}

bool holds(const QString& path, const QByteArray& bytes)
{
	QFile file(path);
	return !path.isEmpty() && file.size() == bytes.size() && file.open(QIODevice::ReadOnly) && file.readAll() == bytes;
}
} // namespace

struct TelemetrySession::Refusal {
	ConnectionSession::RefusedDevice device;
	// Those it was held against (heldTo_), and whether that is certain: only then is
	// anything written.
	integration::qt::DeviceTypes types;
	bool certain = false;
	// The project has its description.
	bool saved = false;
	// Asked for the first time, they are made: a program may show none.
	std::optional<QVariantList> changes;
};

TelemetrySession::TelemetrySession(QObject* parent) : TelemetrySession(std::make_unique<Own>(), parent)
{}

TelemetrySession::TelemetrySession(std::unique_ptr<Own> own, QObject* parent)
    : QObject(parent), own_(std::move(own)), session_(own_->session), binding_(own_->binding), provider_(binding_.createProvider())
{
	prepare(nullptr);
	connect(&again_, &LookAgain::due, this, &TelemetrySession::tryAgain);
	connect(&own_->quiet, &QuietClose::closingChanged, this, [this] { refuse({}); });
	// The panels' words name the device once it has said its name.
	connect(this, &TelemetrySession::deviceChanged, this, [this] { provider_->setDeviceName(shownName()); });
}

TelemetrySession::TelemetrySession(ConnectionSession& connection, QtConnectionBinding& binding, DynamicConfiguratorProvider& provider,
                                   QObject* parent)
    : QObject(parent), session_(connection), binding_(binding), provider_(&provider), allowChanges_(binding.programAllows())
{
	prepareOver(nullptr);
}

TelemetrySession::TelemetrySession(ConnectionSession& connection, QtConnectionBinding& binding, DynamicConfiguratorProvider& provider,
                                   TelemetryLog& log, QObject* parent)
    : QObject(parent), session_(connection), binding_(binding), provider_(&provider), allowChanges_(binding.programAllows())
{
	prepareOver(&log);
}

void TelemetrySession::prepareOver(TelemetryLog* log)
{
	// An open() that was refused here says nothing of a connection the program has made since.
	connect(&session_, &ConnectionSession::stateChanged, this, [this] { refusal_.clear(); });
	connect(&binding_, &QtConnectionBinding::stateChanged, this, &TelemetrySession::followChanges);
	prepare(log);
	findArrays();
	// The program's connection may be further than its beginning: a device in use, or one refused.
	connecting_ = session_.connecting();
	lookAtRefusal();
	deviceRefused_ = refused();
	deviceReady_ = session_.ready();
}

void TelemetrySession::prepare(TelemetryLog* log)
{
	// One that keeps no name is called as a person has called it on this computer, in whichever program
	// that was: known before anybody here hears who it is.
	connect(&session_, &ConnectionSession::identityChanged, this, [this] {
		if (session_.identityState() == ConnectionSession::IdentityState::Known && !session_.keepsName())
			DeviceNames::instance().reload();
	});
	// The name of another one counts too: two that are called the same have their sign. And one that is
	// looked for is called as it is called now.
	connect(&DeviceNames::instance(), &DeviceNames::changed, this, [this] {
		const QPointer<TelemetrySession> alive(this);
		if (!lookingFor().isEmpty())
			Q_EMIT stateChanged();
		if (alive && !session_.deviceId().isEmpty())
			Q_EMIT deviceChanged();
	});
	// Before whoever hears of the state: with a device its arrays are there.
	connect(&session_, &ConnectionSession::stateChanged, this, &TelemetrySession::findArrays);
	connect(&session_, &ConnectionSession::stateChanged, this, &TelemetrySession::remember);
	connect(&session_, &ConnectionSession::stateChanged, this, &TelemetrySession::note);
	connect(&session_, &ConnectionSession::stateChanged, this, &TelemetrySession::ended);
	connect(&session_, &ConnectionSession::identityChanged, this, &TelemetrySession::note);
	connect(&session_, &ConnectionSession::stateChanged, this, &TelemetrySession::keep);
	connect(&session_, &ConnectionSession::stateChanged, this, &TelemetrySession::stateChanged);
	connect(&session_, &ConnectionSession::stateChanged, this, &TelemetrySession::tellDevice);
	connect(&session_, &ConnectionSession::admissionChanged, this, &TelemetrySession::findArrays);
	connect(&session_, &ConnectionSession::identityChanged, this, &TelemetrySession::deviceChanged);
	connect(provider_, &DynamicConfiguratorProvider::stateChanged, this, &TelemetrySession::putWatchPaths);
	// Last but for the files: it writes down what all of the above has made of a change.
	sessionLog_ = std::make_unique<SessionLog>(*this, bool(own_), log);
	files_ = new TelemetryFiles(*this, sessionLog_->log(), !log);
}

// The device of `device` is known by its description before it says who it is, and one that
// was refused is not the session's to tell of.
void TelemetrySession::tellDevice()
{
	const bool was = std::exchange(deviceRefused_, refused()), wasReady = std::exchange(deviceReady_, session_.ready());
	if (was != deviceRefused_ || wasReady != deviceReady_)
		Q_EMIT deviceChanged();
}

TelemetrySession::~TelemetrySession()
{
	// Its provider is the binding's, which goes with the members.
	delete files_;
	delete reader_;
	delete arrays_;
	// Nothing is told to an object that is going.
	disconnect(&session_, nullptr, this, nullptr);
}

QString TelemetrySession::host() const
{
	return host_;
}

void TelemetrySession::setHost(const QString& host)
{
	if (host_ == host)
		return;
	host_ = host;
	readdressed();
}

int TelemetrySession::port() const
{
	return port_;
}

void TelemetrySession::setPort(int port)
{
	if (port_ == port)
		return;
	port_ = port;
	readdressed();
}

bool TelemetrySession::autoConnect() const
{
	return autoConnect_;
}

void TelemetrySession::setAutoConnect(bool automatic)
{
	if (autoConnect_ == automatic)
		return;
	autoConnect_ = automatic;
	Q_EMIT autoConnectChanged();
}

bool TelemetrySession::allowChanges() const
{
	return allowChanges_;
}

void TelemetrySession::setAllowChanges(bool allowed)
{
	if (allowChanges_ == allowed)
		return;
	allowChanges_ = allowed;
	if (reader_)
		reader_->allow(allowed);
	const Telling tell(*this);
	binding_.setMutationsAllowed(allowed);
	tell(&TelemetrySession::allowChangesChanged);
}

// The program gave its word to the binding: it is this session's too.
void TelemetrySession::followChanges()
{
	const bool allowed = binding_.programAllows();
	if (allowChanges_ == allowed)
		return;
	allowChanges_ = allowed;
	if (reader_)
		reader_->allow(allowed);
	Q_EMIT allowChangesChanged();
}

QStringList TelemetrySession::watchPaths() const
{
	return watchPaths_;
}

void TelemetrySession::setWatchPaths(const QStringList& paths)
{
	if (watchPaths_ == paths)
		return;
	watchPaths_ = paths;
	watchPathsPut_ = paths.isEmpty();
	putWatchPaths();
	Q_EMIT watchPathsChanged();
}

// Once the first device is there: what a group's path holds is the device's to
// say. From a turn of the event loop of its own: the provider says it is
// connected before its Watchlist is.
void TelemetrySession::putWatchPaths()
{
	if (watchPathsPut_ || !provider_->connected())
		return;
	QTimer::singleShot(0, this, [this] {
		if (!provider_->connected() || std::exchange(watchPathsPut_, true))
			return;
		// Refused in the middle of a change: its stateChanged comes back here.
		const QPointer<TelemetrySession> alive(this);
		const auto put = provider_->addWatchPaths(watchPaths_).value(QStringLiteral("status")).toString();
		if (alive)
			watchPathsPut_ = put != QStringLiteral("refused");
	});
}

int TelemetrySession::fieldInterval() const
{
	return fieldInterval_;
}

void TelemetrySession::setFieldInterval(int milliseconds)
{
	milliseconds = std::max(1, milliseconds);
	if (fieldInterval_ == milliseconds)
		return;
	fieldInterval_ = milliseconds;
	if (reader_)
		reader_->setInterval(milliseconds);
	Q_EMIT fieldIntervalChanged();
}

ValueReader* TelemetrySession::reader()
{
	if (reader_)
		return reader_;
	reader_ = new ValueReader(binding_);
	reader_->allow(allowChanges_);
	reader_->setInterval(fieldInterval_);
	reader_->setAbsence(absence());
	// What the panels' Watchlist reads often enough is not asked for again.
	reader_->share([panels = provider_](WatchKey key) { return panels->polls(key) ? panels->watchIntervalMs() : -1; });
	reader_->tellWrites([this](const WriteNews& news) { sessionLog_->wrote(news); });
	connect(provider_, &DynamicConfiguratorProvider::watchCompleted, reader_, &ValueReader::arrived);
	connect(provider_, &DynamicConfiguratorProvider::stateChanged, reader_, &ValueReader::later);
	return reader_;
}

QStringList TelemetrySession::arrayPaths() const
{
	return arrayPaths_;
}

void TelemetrySession::findArrays()
{
	const auto storage = session_.ready() ? session_.storage() : nullptr;
	if (storage && storage == arraysOf_.lock())
		return;
	arraysOf_ = storage;
	auto found = storage ? number_arrays::paths(storage->schema, 1024) : QStringList{};
	if (arrayPaths_ == found)
		return;
	arrayPaths_ = std::move(found);
	Q_EMIT arrayPathsChanged();
}

ArrayReader* TelemetrySession::arrays()
{
	if (!arrays_)
		arrays_ = new ArrayReader(*this);
	return arrays_;
}

bool TelemetrySession::connected() const
{
	return session_.ready();
}

bool TelemetrySession::connecting() const
{
	return session_.connecting();
}

QString TelemetrySession::problem() const
{
	if (!refusal_.isEmpty())
		return refusal_;
	// Of a refusal that is past the session goes on saying, until it is asked for a connection.
	if (const auto now = SessionProblems::reason(session_); !refusalPast_ && (!now.isEmpty() || session_.ready()))
		return now;
	// A device that gives its files and no values is no error of the session's.
	return session_.filesOnly() ? session_.limitationText() : lastProblem_;
}

// The session clears its error at each attempt: tried again every few seconds,
// the reason would come and go.
void TelemetrySession::remember()
{
	heard_ = true;
	if (std::exchange(refusalPasses_, false))
		refusal_.clear();
	// A connection that was asked for elsewhere, in C++ or by the program's own hand, begins.
	const bool began = session_.connecting() && !connecting_ && !asking_;
	connecting_ = session_.connecting();
	if (began) {
		heldTo_ = session_.types();
		place_.clear(); // nobody has said where to
		askedAt_ = {};
		alone_ = false;
	}
	lookAtRefusal();
	// Asked for in a way that never reached the session, it tells of the one before.
	if (refusalPast_)
		return;
	// In open() the session still tells the reason of before, for the last time. And a
	// connection the program opens is not tried again from here: each attempt is a new one.
	if (openedAnew_ || !own_)
		return;
	if (session_.ready() || session_.filesOnly())
		lastProblem_.clear();
	else if (const auto now = SessionProblems::reason(session_); !now.isEmpty())
		lastProblem_ = now;
}

// Kept here from the turn the session tells of it: the types it was held to may be said
// anew, and the program may ask for the next connection in a way that never reaches the session.
void TelemetrySession::lookAtRefusal()
{
	auto device = session_.refusedDevice();
	if (!device) {
		refusalPast_ = false;
		refused_.reset();
	} else if (!refused_ && !refusalPast_) {
		refused_ = std::make_unique<Refusal>();
		refused_->device = std::move(*device);
		refused_->certain = heldTo_ || integration::qt::deviceTypes().size() < 2;
		refused_->types = typesCalled(heldTo_.value_or(session_.types()));
		refused_->saved = !refused_->device.descriptor.isEmpty() && holds(refused_->types.source, refused_->device.descriptor);
	}
	if (reader_)
		reader_->setAbsence(absence());
}

QString TelemetrySession::absence() const
{
	return refused_ ? tr("This program refuses the device.") : tr("No device is connected.");
}

QString TelemetrySession::types() const
{
	return session_.types();
}

void TelemetrySession::setTypes(const QString& name)
{
	const auto was = session_.types(), file = descriptionFile();
	// The same again too: "" said is not the same as nothing said.
	session_.setTypes(name);
	const Telling tell(*this);
	const bool moved = file != descriptionFile();
	tell(&TelemetrySession::typesChanged, was != name);
	tell(&TelemetrySession::stateChanged, moved);
}

bool TelemetrySession::refused() const
{
	return bool(refused_);
}

bool TelemetrySession::otherDevice() const
{
	return refused_ && refused_->device.otherDevice;
}

QVariantList TelemetrySession::changes() const
{
	if (!refused_ || refused_->device.descriptor.isEmpty())
		return {};
	if (!refused_->changes) {
		refused_->changes = descriptionRows(integration::qt::descriptionChanges(refused_->types.descriptor, refused_->device.descriptor));
	}
	return *refused_->changes;
}

QString TelemetrySession::descriptionFile() const
{
	return QDir::toNativeSeparators(refused_ ? refused_->types.source : typesCalled(types()).source);
}

bool TelemetrySession::savable() const
{
	return refused_ && refused_->certain && !refused_->saved && !refused_->device.otherDevice && !refused_->device.descriptor.isEmpty() &&
	       !refused_->types.source.isEmpty();
}

bool TelemetrySession::saved() const
{
	return refused_ && refused_->saved;
}

QVariantMap TelemetrySession::device() const
{
	const auto described = [](const QString& name, const QString& model, const QString& firmware, const QString& fingerprint) {
		return QVariantMap{{QStringLiteral("name"), name},
		                   {QStringLiteral("model"), model},
		                   {QStringLiteral("firmware"), firmware},
		                   {QStringLiteral("fingerprint"), fingerprint}};
	};
	if (!refused_) {
		const auto storage = session_.ready() ? session_.storage() : nullptr;
		auto here = described(session_.deviceName(), session_.deviceModel(), session_.deviceFirmware(),
		                      storage ? groupsOf(storage->schema.fingerprint()) : QString{});
		here.insert(QStringLiteral("sign"), deviceHere(session_).sign());
		return here;
	}
	const auto& device = refused_->device;
	auto known = described(device.name, device.model, device.firmware, fingerprintOf(device.descriptor));
	known.insert(QStringLiteral("builtFor"), fingerprintOf(refused_->types.descriptor));
	return known;
}

QString TelemetrySession::saveDescription()
{
	if (saved())
		return {};
	if (!refused_)
		return tr("There is nothing to save: this program refused no device.");
	const auto& bytes = refused_->device.descriptor;
	if (refused_->device.otherDevice)
		return tr("This is another device: its description is not for this program.");
	if (bytes.isEmpty())
		return tr("This device has no description to save.");
	if (!refused_->certain)
		return tr("This program has several descriptions, and which of them the device was compared with is not known. Connect "
		          "again, then save.");
	if (refused_->types.source.isEmpty())
		return tr("Only a Debug build of this program knows where its project is.");
	const auto path = QDir::toNativeSeparators(refused_->types.source);
	const QFileInfo place(refused_->types.source);
	// Written beside it and then put in its place: whatever stops it, the old one is whole.
	QSaveFile file(refused_->types.source);
	if (!place.dir().exists())
		return tr("%1 could not be replaced. Its folder is not there: it was moved or renamed, or it is on a drive that is not "
		          "connected. Build the program where its project is now, then save.").arg(path);
	if (place.exists() && !place.isWritable())
		return tr("%1 could not be replaced. It is read-only. Clear that in its Properties, then try again. Nothing was "
		          "changed.").arg(path);
	if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
		// The system's words, which end with a full stop or do not.
		auto why = file.errorString();
		while (why.endsWith(QLatin1Char('.')))
			why.chop(1);
		return tr("%1 could not be replaced. %2. Nothing was changed.").arg(path, why);
	}
	refused_->saved = true;
	Q_EMIT stateChanged();
	return {};
}

QStringList TelemetrySession::missing() const
{
	return missing_;
}

void TelemetrySession::lacks(const QObject* element, const QStringList& paths)
{
	if (paths.isEmpty())
		lacking_.remove(element);
	else
		lacking_.insert(element, paths);
	if (std::exchange(missingQueued_, true))
		return;
	// From a turn of its own and once for all: a device that comes or goes is
	// told by every element.
	QTimer::singleShot(0, this, [this] {
		missingQueued_ = false;
		QStringList all;
		for (const auto& each : std::as_const(lacking_))
			all += each;
		all.sort();
		all.removeDuplicates();
		if (missing_ == all)
			return;
		missing_ = all;
		Q_EMIT missingChanged();
	});
}

bool TelemetrySession::trying() const
{
	return session_.connecting() || (!session_.ready() && again_.looking());
}

QString TelemetrySession::lookingFor() const
{
	return again_.looking() && isHere() ? went() : QString{};
}

TelemetrySession::Where TelemetrySession::where() const
{
	return {link_, link_ ? link_->label() : QStringLiteral("%1:%2").arg(host_.trimmed()).arg(port_)};
}

void TelemetrySession::lookOrNot()
{
	// Which one was looked for is another thing by now, where the address is another.
	const bool was = trying(), looked = again_.looking();
	const QPointer<TelemetrySession> alive(this);
	keep();
	// With an interval alone a try goes on to its end, as ever.
	const bool ends = alone_ && reconnect_ != ByInterval && !triesAgain() && session_.connecting();
	if (ends)
		own_->quiet.close();
	if (alive && (looked || was != trying()))
		Q_EMIT stateChanged();
}

void TelemetrySession::wants(const QObject* element, bool wanted)
{
	if (wanted)
		wanting_.insert(element);
	else if (!wanting_.remove(element))
		return;
	// From a turn of its own: this may be the end of the element, and whoever hears of it may be, too.
	if (!std::exchange(wantsQueued_, true))
		QTimer::singleShot(0, this, [this] {
			wantsQueued_ = false;
			lookOrNot();
		});
}

Status TelemetrySession::status() const
{
	return connected() ? Status::Ok : connecting() ? Status::Waiting : problem().isEmpty() ? Status::Idle : Status::Failed;
}

QString TelemetrySession::deviceName() const
{
	return session_.deviceName();
}

QString TelemetrySession::shownName() const
{
	return deviceHere(session_).shown();
}

QStringList TelemetrySession::calledAll(const QVariantList& devices)
{
	return DeviceNames::instance().calledAll(devices);
}

DynamicConfiguratorProvider* TelemetrySession::provider() const
{
	return provider_;
}

TelemetryLog* TelemetrySession::log() const
{
	return &sessionLog_->log();
}

TelemetryFiles* TelemetrySession::files() const
{
	return files_;
}

QString TelemetrySession::place() const
{
	return place_;
}

ConnectionSession* TelemetrySession::connection()
{
	return &session_;
}

void TelemetrySession::refuse(const QString& why)
{
	refusalPasses_ = false;
	if (refusal_ == why)
		return;
	refusal_ = why;
	if (!why.isEmpty())
		sessionLog_->refused(why);
	Q_EMIT stateChanged();
}

void TelemetrySession::readdressed()
{
	const Telling tell(*this);
	tell(&TelemetrySession::addressChanged);
	if (tell)
		refuseNoMore();
}

TelemetryLink* TelemetrySession::link() const
{
	return link_;
}

void TelemetrySession::setLink(TelemetryLink* link)
{
	if (link_ == link)
		return;
	if (link_)
		disconnect(link_, nullptr, this, nullptr);
	link_ = link;
	if (link_)
		connect(link_, &TelemetryLink::changed, this, &TelemetrySession::refuseNoMore);
	const Telling tell(*this);
	tell(&TelemetrySession::linkChanged);
	if (tell)
		refuseNoMore();
}

// What was refused, or is looked for, was the place of then.
void TelemetrySession::refuseNoMore()
{
	const QPointer<TelemetrySession> alive(this);
	refuse({});
	if (alive)
		lookOrNot();
}

bool TelemetrySession::open()
{
	if (!own_) {
		refuse(tr("The program opens this connection itself."));
		return false;
	}
	const QPointer<TelemetrySession> alive(this);
	// The looking's own try gives way to another place, and at the same one it is what is asked for.
	if (session_.connecting() && alone_ && askedAt_ != where()) {
		session_.disconnect();
		if (!alive)
			return false;
	}
	if (session_.connecting() && !own_->quiet.closing()) {
		// No error of the program's, so not in the log: it is said for as long as it is so.
		const auto why = tr("A connection is being made already.");
		refusalPasses_ = true;
		if (std::exchange(refusal_, why) != why)
			Q_EMIT stateChanged();
		return false;
	}
	if (own_->quiet.closing() || session_.ready())
		return begin();
	alone_ = false;
	if (!isHere())
		forgetWent();
	// Asked for anew, for another device perhaps: the reason of before is past.
	lastProblem_.clear();
	// And stays so while the SDK's session, not asked again yet, still has it.
	refusalPast_ = refusalPast_ || refused_;
	refused_.reset();
	if (reader_)
		reader_->setAbsence(absence());
	openedAnew_ = true;
	// A person connects, or the program for him: to whatever device is there now. What tries again by
	// itself does not come this way, and looks for the one that went.
	session_.giveUpRecovery();
	if (!alive)
		return false;
	const bool begun = begin();
	if (!alive)
		return begun;
	openedAnew_ = false;
	// Not even asked for, it is past all the same.
	const Telling tell(*this);
	tell(&TelemetrySession::stateChanged, deviceRefused_ != refused());
	if (tell)
		tellDevice();
	if (alive && refusal_.isEmpty())
		sessionLog_->opened();
	return begun;
}

void TelemetrySession::tryAgain()
{
	if (session_.ready() || session_.connecting())
		return;
	alone_ = true;
	begin();
}

bool TelemetrySession::begin()
{
	if (own_->quiet.closing()) {
		refuse(tr("The connection is closing: the requests on the wire are being answered first."));
		return false;
	}
	if (session_.ready() || session_.connecting())
		return false;
	if (link_) {
		auto transport = link_->transport();
		if (!transport) {
			refuse(link_->problem());
			return false;
		}
		const QPointer<TelemetrySession> alive(this);
		refuse({});
		if (!alive)
			return false;
		wanted_ = true;
		place_ = link_->label();
		ask();
		if (openedAnew_)
			sessionLog_->opening(place_);
		const bool begun = session_.connectTransport(std::move(transport));
		if (alive)
			asked(begun);
		return begun;
	}
	const auto host = host_.trimmed();
	if (host.isEmpty()) {
		refuse(tr("No device address is given."));
		return false;
	}
	if (port_ < 1 || port_ > 65535) {
		refuse(tr("%1 is no port: a port is 1 to 65535.").arg(port_));
		return false;
	}
	const QPointer<TelemetrySession> alive(this);
	refuse({});
	if (!alive)
		return false;
	wanted_ = true;
	place_ = QStringLiteral("%1:%2").arg(host).arg(port_);
	ask();
	if (openedAnew_)
		sessionLog_->opening(place_);
	const bool begun = session_.connectTcpReference(host, static_cast<quint16>(port_));
	if (alive)
		asked(begun);
	return begun;
}

// What the connection that is asked for in the next line is held to is what `types` says now.
void TelemetrySession::ask()
{
	heard_ = false;
	asking_ = true;
	askedAt_ = where();
	heldTo_ = session_.types();
}

// The session says why it does not even begin: types this program has not, or several of which none was
// said. That is the program's to mend, and no later attempt can. One that has to recover a lost
// request first is another matter: the same device may be back.
void TelemetrySession::asked(bool begun)
{
	asking_ = false;
	if (!begun && heard_ && !session_.recoveryRequired())
		wanted_ = false;
	const bool was = trying();
	keep();
	if (was != trying())
		Q_EMIT stateChanged();
}

bool TelemetrySession::triesAgain() const
{
	// Of a recording only one that broke off, and where it was.
	return reconnect_ == Always || (reconnect_ == WhileRecording ? !wanting_.isEmpty() && isHere() : reconnectInterval_ > 0);
}

// Wanted and not there: made again after a while, where the program asked for it.
// A device that serves its files only is there, and one that was refused would be again.
void TelemetrySession::keep()
{
	if (!wanted_ || refused_ || !triesAgain())
		again_.stop();
	else if (!session_.ready() && !session_.filesOnly() && !session_.connecting())
		again_.start();
}

// It says its name a moment after it is there, and has none any more once it is gone.
void TelemetrySession::note()
{
	if (!session_.ready() && !session_.filesOnly())
		return;
	wentFrom_ = askedAt_;
	// "serial:COM6" is COM6 to a person, "tcp:10.0.0.5:5577" is 10.0.0.5:5577.
	const auto target = session_.target();
	went_ = deviceHere(session_);
	wentPlace_ = target.mid(target.indexOf(QLatin1Char(':')) + 1);
}

QString TelemetrySession::went() const
{
	return went_.shown().isEmpty() ? wentPlace_ : tr("%1 on %2").arg(went_.told(), wentPlace_);
}

void TelemetrySession::forgetWent()
{
	went_ = {};
	wentPlace_.clear();
}

// Whoever breaks off says why. The program itself does not, disconnect() or close() of `connection`:
// then no device went, and what it ended it does not want made again.
void TelemetrySession::ended()
{
	const bool was = std::exchange(there_, session_.ready() || session_.filesOnly());
	if (there_ || !was || !session_.lastError().isEmpty())
		return;
	forgetWent();
	if (reconnect_ != ByInterval)
		wanted_ = false;
}

int TelemetrySession::reconnectInterval() const
{
	return reconnectInterval_;
}

void TelemetrySession::setReconnectInterval(int milliseconds)
{
	milliseconds = std::max(0, milliseconds);
	if (reconnectInterval_ == milliseconds)
		return;
	reconnectInterval_ = milliseconds;
	const bool was = trying();
	again_.setEvery(milliseconds);
	keep();
	const Telling tell(*this);
	tell(&TelemetrySession::stateChanged, was != trying());
	tell(&TelemetrySession::reconnectIntervalChanged);
}

TelemetrySession::Reconnect TelemetrySession::reconnect() const
{
	return reconnect_;
}

void TelemetrySession::setReconnect(Reconnect which)
{
	if (reconnect_ == which)
		return;
	reconnect_ = which;
	const Telling tell(*this);
	lookOrNot();
	tell(&TelemetrySession::reconnectChanged);
}

void TelemetrySession::close()
{
	if (!own_)
		return;
	sessionLog_->cancelled();
	wanted_ = false;
	forgetWent();
	again_.stop();
	const QPointer<TelemetrySession> alive(this);
	refuse({});
	if (!alive || own_->quiet.closing())
		return;
	// A request on the wire cut off by the disconnect leaves the session to be recovered
	// from the same peer: the shared quiet close answers what is out first.
	own_->quiet.close();
}

DynamicConfiguratorProvider* TelemetrySession::newProvider()
{
	auto* provider = binding_.createProvider();
	provider->setDeviceName(shownName());
	log()->follow(provider);
	sessionLog_->follow(provider);
	connect(this, &TelemetrySession::deviceChanged, provider,
	        [this, provider] { provider->setDeviceName(shownName()); });
	return provider;
}

void TelemetrySession::classBegin()
{}

void TelemetrySession::componentComplete()
{
	if (autoConnect_)
		open();
}

} // namespace telemetry::ux
