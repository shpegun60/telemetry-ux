/*
 * @file TelemetrySession.hpp
 * @brief A connection to a device, made and owned in QML: the panels need no C++ of the host's.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 *   import Telemetry
 *
 *   TelemetrySession { id: dev; host: "127.0.0.1"; port: 5577; autoConnect: true }
 *   EndpointTreePanel { provider: dev.provider }
 *   WatchlistPanel { provider: dev.provider }
 *   TracePlot { traces: dev.provider.watchTraces; provider: dev.provider }
 *
 * It owns what a host wrote by hand before: the SDK's ConnectionSession, the
 * QtConnectionBinding over it, one provider for the panels that belong
 * together. Nothing is hidden: each stays reachable, and
 * a host in C++ still makes its own the old way.
 */
#ifndef TELEMETRY_UX_TELEMETRY_SESSION_HPP
#define TELEMETRY_UX_TELEMETRY_SESSION_HPP
#pragma once
#include <Telemetry/TelemetryFiles.hpp>
#include <Telemetry/TelemetryLog.hpp>
#include <Telemetry/UX/QtConnectionBinding.hpp>
#include <Telemetry/UX/LookAgain.hpp>
#include <Telemetry/UX/SameDevice.hpp>
#include <Telemetry/UX/QuietClose.hpp>
#include <Telemetry/UX/Status.hpp>
#include <integration/qt/ConnectionSession.hpp>
#include <QtCore/QHash>
#include <QtCore/QPointer>
#include <QtCore/QSet>
#include <QtCore/QStringList>
#include <QtCore/QTimer>
#include <QtCore/QVariantList>
#include <QtCore/QVariantMap>
#include <QtQml/qqmlparserstatus.h>
#include <QtQml/qqmlregistration.h>
#include <concepts>
#include <memory>
#include <optional>

namespace telemetry::ux {
class ArrayReader;
class SessionLog;
class TelemetryArray;
class TelemetryField;
class TelemetryLink;
class TelemetryTraces;
class ValueReader;

class TelemetrySession : public QObject, public QQmlParserStatus {
	Q_OBJECT
	Q_INTERFACES(QQmlParserStatus)
	QML_ELEMENT
	// Where the device answers. A change is for the next open(): a text being
	// typed never moves a connection.
	Q_PROPERTY(QString host READ host WRITE setHost NOTIFY addressChanged)
	Q_PROPERTY(int port READ port WRITE setPort NOTIFY addressChanged)
	// Another way to the device than TCP at host and port, a SerialLink of
	// Telemetry.Serial; null, as it is by default, for TCP. A change is for the
	// next open(), as an address' is.
	Q_PROPERTY(telemetry::ux::TelemetryLink* link READ link WRITE setLink NOTIFY linkChanged)
	// open() once the component is complete.
	Q_PROPERTY(bool autoConnect READ autoConnect WRITE setAutoConnect NOTIFY autoConnectChanged)
	// How long after a connection ended, or could not be made, it is made again,
	// in milliseconds; 0, the default: never, open() is the program's or the
	// person's. From open() until close(). No write or call is ever repeated.
	Q_PROPERTY(int reconnectInterval READ reconnectInterval WRITE setReconnectInterval NOTIFY reconnectIntervalChanged)
	// Which connections are made again by themselves. ByInterval, the default: as reconnectInterval
	// says, and none without one. WhileRecording: one that broke off while a TelemetryRecorder of
	// this session recorded, until the recording goes on, so that a night with a loose cable is
	// recorded; not one that nobody records, nor one that could not be made, and only where it was: an
	// address or a link that is another by now ends it. Always: every one, from open() on. Without a
	// reconnectInterval these two pause 1, 2, 5 and 10 seconds before the next try, and 10 from then
	// on; where nobody answers a try takes some ten seconds itself. close() ends it, and a connection
	// that the program disconnected or closed itself, by `connection`, is not made again by these two.
	// No write, Command or Service is ever repeated. May still change.
	Q_PROPERTY(Reconnect reconnect READ reconnect WRITE setReconnect NOTIFY reconnectChanged)
	// Whether this application may change a device at all; off by default.
	// On, a person still allows changes in a panel, for each connection.
	Q_PROPERTY(bool allowChanges READ allowChanges WRITE setAllowChanges NOTIFY allowChangesChanged)
	// connected: the device is known and answers. problem: why it is not, in
	// words; empty while there is nothing to say. While reconnectInterval tries
	// again the last reason stays, until there is a device or another reason.
	Q_PROPERTY(bool connected READ connected NOTIFY stateChanged)
	Q_PROPERTY(bool connecting READ connecting NOTIFY stateChanged)
	Q_PROPERTY(QString problem READ problem NOTIFY stateChanged)
	// No device, and it is being looked for: an attempt runs, or reconnectInterval
	// will make the next. Unlike connecting it does not come and go with each
	// attempt: what a Cancel button is there for. May still change.
	Q_PROPERTY(bool trying READ trying NOTIFY stateChanged)
	// While that is a device that was connected and went: which one and where, "Pump 3 on COM6", or
	// where alone when it had no name; "" else. May still change.
	Q_PROPERTY(QString lookingFor READ lookingFor NOTIFY stateChanged)
	// The same for a program: Telemetry.Idle, Waiting, Ok, Failed.
	Q_PROPERTY(telemetry::ux::states::Status status READ status NOTIFY stateChanged)
	// The name the device says it has; empty when it says none.
	Q_PROPERTY(QString deviceName READ deviceName NOTIFY deviceChanged)
	// What it is called, for people: for a window's title or a line. By itself where it keeps a
	// name; else as a person has called it on this computer, in any program of the library
	// (<Telemetry/UX/DeviceNames.hpp>); else as its firmware says, which is the same in every
	// board of it: then `device.sign` tells them apart. Every panel and the log call it so. ""
	// where it has no name. It never stands for the device: that is its ID. May still change.
	Q_PROPERTY(QString shownName READ shownName NOTIFY deviceChanged)
	// The paths that elements of this session name - fields, arrays, Commands,
	// Services, a plot's curves, a recorder's values - and the device connected
	// now does not have, or has as something else (the element's own problem
	// says which). Sorted, each once; empty while no device is connected. A
	// program that says it is connected says this beside it: with another
	// firmware a renamed value is no error of the connection. May still change.
	Q_PROPERTY(QStringList missing READ missing NOTIFY missingChanged)
	// For a program that has types of its device (telemetry_program(), from the project's
	// device/descriptor.bin): which of its sets this connection is for, by name. The only set need
	// not be said. Of several each session says its own, or it does not connect; "" is none, for a
	// device used by its names. A change is for the next open(). May still change.
	Q_PROPERTY(QString types READ types WRITE setTypes NOTIFY typesChanged)
	// The device of the last connection describes itself otherwise than those types, and this
	// program refuses it: no value of it was read, nothing in it changed, and problem says so. Until
	// the next open(), which reconnectInterval does not make: it would be refused again. May still
	// change.
	Q_PROPERTY(bool refused READ refused NOTIFY stateChanged)
	// The refused device is another product, not another firmware of the same one. May still change.
	Q_PROPERTY(bool otherDevice READ otherDevice NOTIFY stateChanged)
	// What is otherwise in the refused device than in the types, as descriptionRows() has it
	// (DescriptionRows.hpp), first what weighs most: { what, path, was, is, answer, text, weight, advice }
	// each. what is one of added, gone, type, access, unit, range, step, default, order, other; was and is
	// are words, "°C" and "K"; answer: a part of what a Service answers; text is all of it as a line of
	// English; weight is breaks, misleads or minor. Empty when the device has no description, as problem
	// then says. May still change.
	Q_PROPERTY(QVariantList changes READ changes NOTIFY stateChanged)
	// The project's file the types were made from, its whole path, where saveDescription() writes. Known in
	// a Debug build alone, "" in any other: a program that was given away has no project. While a device is
	// refused, of the types it was refused for, whatever `types` says by then. May still change.
	Q_PROPERTY(QString descriptionFile READ descriptionFile NOTIFY stateChanged)
	// Whether saveDescription() can put the refused device's description there; not of another
	// product, not while it is not known which of several it was refused for, and not when it is there already: then it is saved, and the program that runs
	// wants to be closed and built again. May still change.
	Q_PROPERTY(bool savable READ savable NOTIFY stateChanged)
	Q_PROPERTY(bool saved READ saved NOTIFY stateChanged)
	// Who the device is that is connected or was refused: { name, model, firmware, fingerprint },
	// each "" where it is not known, and of a refused one builtFor too, the fingerprint of the
	// description the types were made from. A fingerprint is short for a whole description. Of
	// a connected one `sign` is its ID for the eye, "1D003F0012…3333", to stand beside
	// shownName where that does not tell which one it is; "" where it does. May still change.
	Q_PROPERTY(QVariantMap device READ device NOTIFY deviceChanged)
	// What the panels take. The panels of one provider share its selection,
	// Watchlist, Plot and Batch; newProvider() gives one with its own.
	Q_PROPERTY(telemetry::ux::DynamicConfiguratorProvider* provider READ provider CONSTANT)
	// What happened and what is wrong now, from the session's first moment: the connection, every write and
	// call of the elements and of the panels, and what the program adds itself. Shown by a
	// TelemetryLogPanel { log: dev.log }. May still change.
	Q_PROPERTY(telemetry::ux::TelemetryLog* log READ log CONSTANT)
	// The device's files: opened here, saved where the program says. It asks nothing of the device and makes no folder
	// until something of it is used. May still change.
	Q_PROPERTY(telemetry::ux::TelemetryFiles* files READ files CONSTANT)
	// Put into the Watchlist as typed in its "+" row, once the first device is
	// there: a struct's or a group's path gives all its values, one this device
	// has not a row that says so. What the person does with the list after
	// that stays.
	Q_PROPERTY(QStringList watchPaths READ watchPaths WRITE setWatchPaths NOTIFY watchPathsChanged)
	// How often the TelemetryFields of this session are read, in milliseconds,
	// unless one says its own interval.
	Q_PROPERTY(int fieldInterval READ fieldInterval WRITE setFieldInterval NOTIFY fieldIntervalChanged)
	// The device's arrays of numbers that a TelemetryArray can read and a
	// picture can show, by their paths, as they stand in the Device tree; an
	// array inside a struct too, and each row of a matrix. Empty with no device,
	// the first 1,024 of a device that has more. May still change.
	Q_PROPERTY(QStringList arrayPaths READ arrayPaths NOTIFY arrayPathsChanged)
	// The SDK's session, for everything this does not repeat: files, the
	// device's identity, what it supports. It knows nothing of allowChanges: C++
	// that writes or calls through it asks that first.
	Q_PROPERTY(telemetry::integration::qt::ConnectionSession* connection READ connection CONSTANT)
public:
	enum Reconnect { ByInterval, WhileRecording, Always };
	Q_ENUM(Reconnect)

	explicit TelemetrySession(QObject* parent = nullptr);
	// For a program in C++ that has its connection, its binding and a provider
	// already: the same elements and panels over them (a TelemetryArrayPanel, a
	// TelemetryField). The program opens and closes that connection, so open()
	// here is refused and close() does nothing; allowChanges and the binding's
	// mutationsAllowed are one; all three outlive this object.
	// May still change.
	TelemetrySession(integration::qt::ConnectionSession& connection, QtConnectionBinding& binding,
	                 DynamicConfiguratorProvider& provider, QObject* parent = nullptr);
	// The same where the program has its log too: the writes and the calls of this session's elements go into
	// it, and nothing else, for the program follows its connection and its provider there itself
	// (TelemetryLog::follow). It outlives this object as the others do. May still change.
	TelemetrySession(integration::qt::ConnectionSession& connection, QtConnectionBinding& binding,
	                 DynamicConfiguratorProvider& provider, TelemetryLog& log, QObject* parent = nullptr);
	// The log by its address would be the parent of the one above.
	template<class Log>
	    requires std::same_as<Log, TelemetryLog>
	TelemetrySession(integration::qt::ConnectionSession& connection, QtConnectionBinding& binding,
	                 DynamicConfiguratorProvider& provider, Log* log, QObject* parent = nullptr) = delete;
	~TelemetrySession() override;

	QString host() const;
	void setHost(const QString& host);
	int port() const;
	void setPort(int port);
	TelemetryLink* link() const;
	void setLink(TelemetryLink* link);
	bool autoConnect() const;
	void setAutoConnect(bool automatic);
	int reconnectInterval() const;
	void setReconnectInterval(int milliseconds);
	Reconnect reconnect() const;
	void setReconnect(Reconnect which);
	bool allowChanges() const;
	void setAllowChanges(bool allowed);
	QStringList watchPaths() const;
	void setWatchPaths(const QStringList& paths);
	int fieldInterval() const;
	void setFieldInterval(int milliseconds);
	QStringList arrayPaths() const;
	bool connected() const;
	bool connecting() const;
	QString problem() const;
	bool trying() const;
	QString lookingFor() const;
	Status status() const;
	QString deviceName() const;
	QString shownName() const;
	// What each of these devices is called now, for a list of a program's own, of the last ones for
	// example: [{ id, name, keeps }], as `connection.deviceId`, `connection.deviceName` and
	// `connection.keepsName` were. A name that does not tell which one it is has its sign beside it:
	// "NUCLEO-H7S3L8 1D003F0012…3333". May still change.
	Q_INVOKABLE static QStringList calledAll(const QVariantList& devices);
	QStringList missing() const;
	QString types() const;
	void setTypes(const QString& name);
	bool refused() const;
	bool otherDevice() const;
	QVariantList changes() const;
	QString descriptionFile() const;
	bool savable() const;
	bool saved() const;
	QVariantMap device() const;
	DynamicConfiguratorProvider* provider() const;
	TelemetryLog* log() const;
	TelemetryFiles* files() const;
	integration::qt::ConnectionSession* connection();

	// Connects to host and port; false, with problem saying why, when they name
	// no device or a connection is being made, and when there is one. A try that
	// nobody asked for gives way to another address.
	Q_INVOKABLE bool open();
	Q_INVOKABLE void close();
	// Puts the refused device's description into the project, in the place of descriptionFile and of
	// nothing else: the next build of the program makes its types for that device. "" once the project
	// has it; otherwise why not, in words, and the file is as it was. May still change.
	Q_INVOKABLE QString saveDescription();
	// Another set of panels over the same connection: a selection, Watchlist
	// and Plot of its own. It lives as long as this session.
	Q_INVOKABLE telemetry::ux::DynamicConfiguratorProvider* newProvider();

	void classBegin() override;
	void componentComplete() override;

Q_SIGNALS:
	void addressChanged();
	void linkChanged();
	void autoConnectChanged();
	void reconnectIntervalChanged();
	// May still change.
	void reconnectChanged();
	void allowChangesChanged();
	void watchPathsChanged();
	void fieldIntervalChanged();
	// May still change.
	void arrayPathsChanged();
	void stateChanged();
	void deviceChanged();
	void missingChanged();
	void typesChanged();

private:
	friend class ArrayReader;
	friend class SessionElement;
	friend class SessionLog;
	friend class TelemetryFiles;
	friend class TelemetryField;
	friend class TelemetryArray;
	friend class TelemetryCall;
	friend class TelemetryTraces;
	friend class TelemetryRecorder;
	// The device refused last, and what this program has for it.
	struct Refusal;
	void lookAtRefusal();
	// Why no value of a device can be had while none is connected.
	QString absence() const;
	void refuse(const QString& why);
	// Where open() would go now: the link, and its label or the address.
	struct Where {
		const TelemetryLink* link = nullptr;
		QString label;
		bool operator==(const Where&) const = default;
	};
	Where where() const;
	// A device that went is there no more: the place that is named is another one.
	bool isHere() const { return !went().isEmpty() && wentFrom_ == where(); }
	// "Pump 3 on COM6", as it is called now: it may be called otherwise since it went.
	QString went() const;
	void forgetWent();
	// Where the device is that was connected to last; "" where the program connects.
	QString place() const;
	// What open() refused was the address, or the link, of then.
	void readdressed();
	void refuseNoMore();
	bool begin();
	// Asked for by nobody but the looking.
	void tryAgain();
	// Nobody wants it any more: the looking ends, and a try of its own that is under way.
	void lookOrNot();
	void remember();
	// Whether a connection that is not there is asked for again, as `reconnect` says.
	bool triesAgain() const;
	void keep();
	void note();
	void ended();
	void ask();
	void asked(bool begun);
	void tellDevice();
	// What one element names and this device does not have; none once it goes.
	void lacks(const QObject* element, const QStringList& paths);
	// What this element does goes on over a break when the device is back (WhileRecording): from its
	// first reading on until nobody wants it any more.
	void wants(const QObject* element, bool wanted);
	void putWatchPaths();
	void findArrays();
	void followChanges();
	// The reader behind this session's elements, made with the first.
	ValueReader* reader();
	ArrayReader* arrays();

	// Before the rest, so it goes last: an element may end with any of them.
	QHash<const QObject*, QStringList> lacking_;
	QSet<const QObject*> wanting_;
	QStringList missing_;
	bool missingQueued_ = false;
	std::unique_ptr<Refusal> refused_;
	// Of the device refused before, the next connection is asked for already.
	bool refusalPast_ = false;
	// What deviceChanged() was told for last.
	bool deviceRefused_ = false, deviceReady_ = false;
	// The session told of a change since this was set to false.
	bool heard_ = false;
	// The types that the connection asked for last is held to: said before it began, for `types` may be
	// another by the time the device is refused. Not known of one that this session did not see begin.
	std::optional<QString> heldTo_;
	// In the call that asks for a connection; and whether one was being made when the session told last.
	bool asking_ = false, connecting_ = false;
	// In the order they are made: each is over the one before, and goes first.
	struct Own {
		integration::qt::ConnectionSession session;
		QtConnectionBinding binding{&session};
		// A close waits for the line to go quiet (the shared piece the client uses too).
		QuietClose quiet{&session};
	};
	TelemetrySession(std::unique_ptr<Own> own, QObject* parent);
	void prepareOver(TelemetryLog* log);
	void prepare(TelemetryLog* log);

	// Null when the connection is the program's.
	const std::unique_ptr<Own> own_;
	integration::qt::ConnectionSession& session_;
	QtConnectionBinding& binding_;
	DynamicConfiguratorProvider* provider_ = nullptr;
	ValueReader* reader_ = nullptr;
	ArrayReader* arrays_ = nullptr;
	std::unique_ptr<SessionLog> sessionLog_;
	TelemetryFiles* files_ = nullptr;
	QString place_;
	QString host_ = QStringLiteral("127.0.0.1");
	QString refusal_;
	// Why the last attempt ended, while it is made again (problem).
	QString lastProblem_;
	bool openedAnew_ = false;
	QStringList watchPaths_, arrayPaths_;
	// The device they were found on.
	std::weak_ptr<integration::qt::ConnectionStorage> arraysOf_;
	QPointer<TelemetryLink> link_;
	int port_ = 5577, fieldInterval_ = 500;
	LookAgain again_{&session_};
	int reconnectInterval_ = 0;
	Reconnect reconnect_ = ByInterval;
	// What the last device was called and where, until it is there again, close() or another place;
	// and where the connection was asked for, that one's and the one that is asked for last.
	DeviceSaid went_;
	QString wentPlace_;
	Where wentFrom_, askedAt_;
	// There was a device a moment ago; the try under way is the looking's own; what open() was refused
	// for passes with the next change; the elements' wishes are looked at in a turn of their own.
	bool there_ = false, alone_ = false, refusalPasses_ = false, wantsQueued_ = false;
	// wanted_: from open() until close().
	bool autoConnect_ = false, watchPathsPut_ = true, wanted_ = false;
	// The program's word; whether a device can be changed now is the binding's.
	bool allowChanges_ = false;
};

} // namespace telemetry::ux
#endif
