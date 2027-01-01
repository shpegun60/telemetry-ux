/*
 * @file TelemetryFiles.hpp
 * @brief The files of a session's device: seen, opened on this computer and saved where a program says.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 *   TelemetrySession { files.folder: "D:/bench/devices" }     // not said: the program's own data folder
 *   Button { text: "Save the events"; onClicked: Device.files.download("/logs/events.csv", "D:/bench/today.csv") }
 *   TelemetryFilesPanel { files: Device.files }               // the list, and what is downloaded
 *   TelemetryFilesTabs { files: Device.files }                 // what is opened from it
 *
 *   session->files()->download("/logs/events.csv", file);     // C++
 *
 * Every TelemetrySession has it, asleep: nothing is asked of the device and no folder is made until a panel is
 * given one of its models, or something here is called.
 *
 * A file that is opened is read into a copy on this computer, in a folder of its device's own inside `folder`, and shown
 * from there (`opened`). A copy that was changed here is never read over by itself: the device's file opens beside it, as
 * "device versions/latest", and an earlier version that was another one is kept under the time it was read. A copy that was
 * changed and written to the device goes to "your versions" once the device has another one: it may have forgotten that at its restart.
 *
 * What would be lost is asked about first: replaceCopy(), and files that are there already where downloadInto() is to put
 * them. One question at a time is the `question`, what is asked for after it and needs an answer waits behind it, and whoever handles asked() shows it and answers. Where nobody does, the call is false and
 * `problem` says why. An answer holds for what it was asked about, as it was then: what is another file by the time its
 * bytes are there stays, minutes later and when it is tried again too. A copy is known again by its bytes, a file in a
 * folder that downloadInto() was given by its size and its time.
 *
 * May still change.
 */
#ifndef TELEMETRY_UX_TELEMETRY_FILES_HPP
#define TELEMETRY_UX_TELEMETRY_FILES_HPP
#pragma once
#include <Telemetry/UX/DeviceFileTransfers.hpp>
#include <Telemetry/UX/DeviceFilesModel.hpp>
#include <Telemetry/UX/FileContent.hpp>
#include <Telemetry/UX/SameDevice.hpp>
#include <QtCore/QByteArray>
#include <QtCore/QDateTime>
#include <QtCore/QElapsedTimer>
#include <QtCore/QHash>
#include <QtCore/QList>
#include <QtCore/QObject>
#include <QtCore/QSet>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QTimer>
#include <QtCore/QUrl>
#include <QtCore/QVariantList>
#include <QtCore/QVariantMap>
#include <QtQml/qqmlregistration.h>
#include <memory>
#include <functional>
#include <optional>

namespace telemetry::ux {
class TelemetryLog;
class TelemetrySession;

class TelemetryFiles final : public QObject {
	Q_OBJECT
	QML_ELEMENT
	QML_UNCREATABLE("A TelemetrySession has its device's files: Device.files")
	// Where the copies of opened files are kept, each device's in a folder of its own, "Pump 2 [L-0001]":
	// "devices" in the program's own data folder until it is said. A path that is not whole is inside that data folder.
	// "" keeps nothing: no file is opened and nothing is written, but for a download, where it is told to.
	Q_PROPERTY(QString folder READ folder WRITE setFolder NOTIFY folderChanged)
	// There are files to be had now. problem: why not, in words, why their list could not be read, or why the last file
	// that was asked for was not begun; "" while there is nothing to say. How one that was begun ended is in the
	// session's log.
	Q_PROPERTY(bool available READ available NOTIFY stateChanged)
	Q_PROPERTY(QString problem READ problem NOTIFY stateChanged)
	// For DeviceFilesPanel, DeviceTransfersPanel and a row of FileViewers. The first use of `list` or
	// `opened` has the device's list read, now and at every connection.
	Q_PROPERTY(telemetry::ux::DeviceFilesModel* list READ list CONSTANT)
	Q_PROPERTY(telemetry::ux::DeviceFileTransfers* transfers READ transfers CONSTANT)
	Q_PROPERTY(telemetry::ux::OpenFiles* opened READ opened CONSTANT)
	// `list` or `opened` was asked for already, so the device is asked at every connection. A panel out of sight has
	// nothing to wait for then.
	Q_PROPERTY(bool used READ used NOTIFY usedChanged)
	// What waits for an answer, { number, what, ... }; empty while nothing does. `what` is
	// - "copy": the device's file `path`, called `name`, would take the place of its copy `file`, { exists, known, differs, savedAt,
	//   readAt, written } as DeviceFileTransfers::copyState() has them; `edited`, it is open with edits not saved; `changed`, the bytes that
	//   were changed, those counted in;
	// - "files": some of the `total` files asked for are in `folder` already, `files`, a list of { path, file, size, savedAt }.
	//   `since`, that an answer was given before: these came there, or were changed, after it, and only they are asked about;
	// - "write": the copy `file` of the device's file `path`, called `name`, is to go to the `device`, its name or its id, "" where it has none, on `place`. `size`, and as of a "copy"
	//   `known`, `changed`, `edited`, `readAt` and `written`; `unsure`, as factsOf() has it. `since`, that the copy was changed after an answer. Of one that follows a write that did not
	//   end well `after` says how that ended, "changed", "unknown", "partial", "unchecked", "differs", for it read back different, "unkept", for the device could not keep it, or "failed", and `why` in words; `before`, where what the device had is kept.
	//   `back`, that not the copy was on its way then but `before`: PutBack goes on with that, Write writes the copy. `other`, that the copy is not what was sent then.
	//   `kept`, keptFiles() as they are before it; `difference`, as difference() has it, from the device's file as it was read.
	Q_PROPERTY(QVariantMap question READ question NOTIFY questionChanged)
	// The device's files that are to be opened once it has said who it is, by their paths; empty as soon as it has.
	Q_PROPERTY(QStringList awaiting READ awaiting NOTIFY awaitingChanged)
	// Which connection this is, 1 and up; 0 while there are no files to be had. What was chosen from the list of one is not for
	// another, which may be another device: a program that asks for a place meanwhile compares it.
	Q_PROPERTY(int connectionNumber READ connectionNumber NOTIFY stateChanged)
	// A file can be written to the device at all: the session allows changes. Where not, nothing here speaks of it.
	Q_PROPERTY(bool writes READ writes NOTIFY writingChanged)
	// Who is connected, as a question names it: "Pump 3", with its ID where another one of that name has its copies here, "Pump 3, ID L-0002"; where it is, for one that says
	// neither. "" without one.
	Q_PROPERTY(QString device READ device NOTIFY stateChanged)
	// The device's files that are on their way to it now, or wait their turn, by their paths. One that is cut, for the program ends, is part old, part new.
	Q_PROPERTY(QStringList writing READ writing NOTIFY writingChanged)
	// Why this program does not write a file to the device just now, in a few words of its own, "the pump is running": the end of
	// "settings.csv was not written: ...". "" by default. It stands beside the gate, the session's allowChanges.
	Q_PROPERTY(QString writeBlocked READ writeBlocked WRITE setWriteBlocked NOTIFY writingChanged)
	// Where the window that asks for a place to save begins: the documents, then where the last file went, until the
	// program ends. The panels keep it.
	Q_PROPERTY(QUrl saveFolder READ saveFolder WRITE setSaveFolder NOTIFY saveFolderChanged)
	// What the folder of a device is called that does not say who it is: where it is connected, until it is said.
	Q_PROPERTY(QString deviceLabel READ deviceLabel WRITE setDeviceLabel NOTIFY deviceLabelChanged)
public:
	enum Answer {
		// What is there stays, and nothing is read.
		Cancel,
		// The device's file takes its place, edits not saved go with it; the device's files take theirs.
		Replace,
		// Of files: those that are there stay, the others are saved.
		Skip,
		// Of a file that is to be written to the device: it is.
		Write,
		// What the device had before a write that stopped part way, in its place again.
		PutBack
	};
	Q_ENUM(Answer)

	~TelemetryFiles() override;

	QString folder() const;
	void setFolder(const QString& folder);
	bool available() const;
	QString problem() const;
	DeviceFilesModel* list();
	DeviceFileTransfers* transfers();
	OpenFiles* opened();
	bool used() const { return !!list_; }
	QVariantMap question() const { return question_; }
	QString deviceLabel() const;
	void setDeviceLabel(const QString& label);
	QStringList awaiting() const;
	int connectionNumber() const { return there_ ? number_ : 0; }
	QUrl saveFolder() const;
	void setSaveFolder(const QUrl& folder);
	bool writes() const;
	QStringList writing() const { return onTheWay_; }
	QString device() const;
	QString writeBlocked() const { return writeBlocked_; }
	void setWriteBlocked(const QString& why);

	// Reads the device's file `path` into its copy and shows it in `opened`; where that copy was changed, beside it. True when
	// it has begun or waits its turn: for the device to say who it is, or behind a question. `view` is the caller's own word for how
	// it is to be shown; opening() gives it back.
	Q_INVOKABLE bool open(const QString& path, const QString& view = {});
	// Beside the copy, however that stands.
	Q_INVOKABLE bool openBeside(const QString& path);
	// The device's file in the place of its copy; a changed one is asked about.
	Q_INVOKABLE bool replaceCopy(const QString& path);
	// Saves the device's file `path` as `file`, a whole path on this computer or a file dialog's URL; what is there
	// is replaced. Not among the copies of opened files, where it would take the place of a changed one.
	Q_INVOKABLE bool download(const QString& path, const QString& file);
	// Several into a folder, a whole path or a folder dialog's URL, with the device's own folders in it. Those that are
	// there already are asked about, all in one question.
	Q_INVOKABLE bool downloadInto(const QStringList& paths, const QString& folder);
	// Writes the copy of the device's file `path` to the device that is connected, whole: only once a person has answered Write to the question that this
	// asks, every time, and only while the session allows changes. The copy is the one in this device's own folder, with the edits of its tab, which are saved first. What
	// the device has by then is looked at first, and is kept on this computer. True when it is asked or waits its turn. How it ended says
	// finished(); one that stopped part way, and one that found another file there, are asked about next. `copy`, the copy that is meant, by its place on this computer: a window that has
	// one in front says so, and where that is another device's nothing is asked and nothing goes. Without it the one of the device that is connected.
	Q_INVOKABLE bool write(const QString& path, const QString& copy = {});
	// Why that is not to be had now, the end of the same sentence: "the device does not let it be written"; "" where it is. writingChanged() says when to
	// ask again. With putBack: why nothing can go there at all, whatever the copy is. `copy` as of write().
	Q_INVOKABLE QString whyNotWrite(const QString& path, bool putBack = false, const QString& copy = {});
	// A write in `transfers` that did not end well, once more, by the id of its row: asked about like the first one.
	Q_INVOKABLE bool writeAgain(const QString& id);
	// What is kept on this computer of the earlier files of the device that is connected: `folder`, the `count` of the files and their `size` together. Each write keeps one, and
	// nobody but a person takes them away.
	Q_INVOKABLE QVariantMap keptFiles() const;
	// What is kept of one file, by its copy or by one of these: { file, at, size, yours, wasCopy }, the newest first. `at` is when the device had it; `yours`, that a person
	// wrote it there, and the device had another one afterwards; `wasCopy`, that the copy was this until `at`, when takeBack() made another one of it. Of whichever device the copy is.
	Q_INVOKABLE QVariantList versionsOf(const QString& file) const;
	// Makes one of them the copy again: as an edit in the tab of the copy, which is opened for it, not saved, and Undo takes it back. Its bytes are those that its own tab shows,
	// where it has one. What the copy was before is kept among them, where the device never had it. Nothing goes to a device by it. False where that is not to be had, and `problem` says why.
	Q_INVOKABLE bool takeBack(const QString& file);
	// What stands of the copy `copy` that is not settled, a file on this computer: { id, words, error, ways }, empty where nothing does. `error`, that the device's file is part old, part
	// new, or has to be taken for it; `ways`, what a person can do, each { way, text }, what ends the matter first. When a write was cut and the same device is there again, known by its
	// ID, its file is read by itself only when nothing is polled or recorded over the connection, and the words say what it has: at most twice, and only where that takes ten seconds or less. Nothing is written by that.
	Q_INVOKABLE QVariantMap troubleOf(const QString& copy) const;
	// One of these ways: "write" asks as ever, "check" reads the file, "open" opens it beside the copy, "putAway" takes the words out, "cancel" ends the reading.
	Q_INVOKABLE bool goOn(const QString& id, const QString& way);
	// The answer to the question of that number; false when it is no longer the one that waits. Where what it was asked about is
	// another by now, Replace replaces nothing and the question is asked anew. One that is none of its answers is Cancel.
	Q_INVOKABLE bool answer(int number, telemetry::ux::TelemetryFiles::Answer how);
	// The connected device's folder in `folder`, made when it is missing; "" without a device that has said who it is, and
	// where nothing is kept.
	Q_INVOKABLE QString deviceFolder();
	// Files that wait for the device to say who it is, or for a folder to be named, are not to be opened after all.
	Q_INVOKABLE void cancelAwaiting();
	// What a file in `opened` is beside the others: `here`, that it is of the device that is connected; `beside`, that it is the device's own next to a copy that stays, with
	// that copy's place `copy`, `latest`, that it is not an earlier one, and `changed`, how many bytes of it were changed here, edits not saved counted in, -1 where
	// what the device had is not known, 0 where it is as it was read or is no more; `outside`, that the file on the disk is another by
	// now, and what is shown is from before, for it has edits not saved, or some that were taken back and can be done again; `downloaded`, that
	// this is the device's, saved over it, and not another program's; `unsure`, where the connected device does not say which one it is: a sentence that
	// says so of the copy, when it was read, and where; `yours`, that a person wrote it to the device, which has another one since: `path`, `name`, and `now`, the copy
	// that took its place; `wasCopy`, that it was never sent, and the copy was this until takeBack() made another one of it. copiesChanged() says when to ask again.
	Q_INVOKABLE QVariantMap factsOf(const QString& file);
	// What is another in the copy than in the device's own file `file` beside it, or in one that is kept, by its values where it is JSON or a table:
	// { what, device, yours, more }, "limit", "21.5", "23", and how many others; without `device` or `yours` where only the other
	// has it. { same } where they are the same by now. Empty where that cannot be said at once.
	Q_INVOKABLE QVariantMap difference(const QString& file);
	// Whether a file of this computer is one of those copies, of this device or any other.
	Q_INVOKABLE bool amongCopies(const QString& file) const;
	// What a file of the device is called in a sentence: "plan.csv", or "/cfg/plan.csv" where the device has another of that name. Every sentence here has it so.
	Q_INVOKABLE QString called(const QString& path) const;

Q_SIGNALS:
	void usedChanged();
	void folderChanged();
	void stateChanged();
	void questionChanged();
	void deviceLabelChanged();
	void awaitingChanged();
	void saveFolderChanged();
	void copiesChanged();
	void writingChanged();
	// troubleOf() is another by now.
	void troubleChanged();
	// A file is to be opened and `folder` is "": whoever handles this names one, and the file is opened then, or says
	// cancelAwaiting(). Without a handler open() is false.
	void folderWanted();
	// The question is to be shown. Whoever handles this is the one who asks: without a handler there is nobody. It comes in a
	// turn of its own, so also the next question after an answer finds a dialog that has closed.
	void asked(const QVariantMap& question);
	// A file that was asked for is in `opened` now, as `file`, and is being read: bring it to the front. beside: it is the
	// device's, next to a copy that stays.
	void opening(const QString& path, const QString& file, const QString& view, bool beside);
	// A file that a call here took has come to its end; problem is "" when it went well.
	void finished(const QString& path, const QString& problem);
	// A way on that was pressed among the problems, or in a list of transfers, or a write(path) of a button that names no copy, came to nothing: why, a sentence; and the place
	// of the copy that it was about, where that is known. So is what was taken while another was asked about, when its turn comes and nobody here asks its kind. The panels say it.
	void refused(const QString& why, const QString& copy);
	// The device has another firmware than the one its copied descriptor is from; or it is another device, where it does not say which one it is. That copy is kept as a device version:
	// DeviceFileTransfers::keepOtherDescriptor() has the facts, { copy, connected, version, kept, problem }.
	void otherFirmware(const QVariantMap& facts);
	// The device's file `path` was read again beside its copy, and what was read before was another one, or somebody has
	// changed it since: it is kept as `file`. Or it took the place of a copy that had been written to the device, which has
	// another one by now: that copy is `file`.
	void versionKept(const QString& path, const QString& file);

protected:
	void disconnectNotify(const QMetaMethod& signal) override;

private:
	friend class TelemetrySession;
	// says: the log is the session's own, and what becomes of every file is said in it. Of a program's log only the
	// problems are ours.
	TelemetryFiles(TelemetrySession& session, TelemetryLog& log, bool says);

	enum class How { Open, Beside, Replace, Into, Write };
	// How a copy stands, or files in a folder: what a question is about, and what its answer holds for.
	struct Stand {
		QString file;
		QVariantMap state;
		DeviceFileTransfers::Place place;
		// Of its bytes: a tool may keep the time of what it changes.
		QByteArray sum;
		// Of its tab, with edits not saved.
		bool edited = false;
		QByteArray bytes;
		QVariantList files;
		QHash<QString, DeviceFileTransfers::Place> places;

		bool asks() const;
		bool operator==(const Stand& other) const = default;
	};
	struct Wanted {
		int number = 0;
		How how = How::Open;
		QStringList paths;
		// Into which; or how it is to be shown.
		QString folder, view;
		// Told to replace it as it stood then; of files, each of those that may go, as it was.
		std::optional<Stand> answered;
		QHash<QString, DeviceFileTransfers::Place> agreed;
		bool asked = false;
		// Of a write: whose copy it is. And that a button of the program's own has asked for it.
		QString copy;
		bool button = false;
		// Of a write that follows another one: the row of that, and how it ended. And that not the copy goes there, but what was there before.
		QString after;
		bool putBack = false;

		QString path() const { return paths.value(0); }
	};
	// One that is being read to be shown, by its row in Transfers.
	struct Reading {
		// It is the device's own, next to a copy that stays.
		bool beside = false;
		QString path, folder;
		// Whose it is.
		DeviceSaid device;
		int connection = 0;
		// Where the version went that had its place.
		QString older;
		// A person has said that the copy goes.
		bool agreed = false;
		// Of the copy that gives way; and the edits of its tab that were given up with it.
		QByteArray sum;
		std::optional<QByteArray> edits;
	};
	// Files that were asked for together, said in one line when the last has ended.
	struct Together {
		int left = 0, saved = 0;
		QString folder;
		// The last that was saved.
		QString path, file;
	};
	// What a write has left there, read again: what was sent; that, and nobody knows whether it outlives a restart; what it had before; some of each; something else; it is not listed; it
	// cannot be read.
	enum class Found { Nothing, Sent, SentUnkept, Old, Part, Other, Unlisted, Unread };
	// What one has sent, and in what pieces: each of them is there whole or not at all.
	struct Sent {
		QByteArray bytes;
		int piece = 0;
	};
	// A copy on its way to the device, by its row, and afterwards until it is settled: its row may have been cleared by then.
	struct Writing {
		QString path, folder, file;
		// The device had another file of this name when it was ordered: it is called by its path from then on, also while another device is there.
		bool twin = false;
		// To whom, and when it was ordered; and what the device had then, kept as this file.
		DeviceSaid device;
		QString place, before;
		// The folder of the device that `before` is in: `folder` may be another by the time it goes back. And what the device had before the first one, where a write of ours came there whole
		// since then and nobody had heard of it: it does not go back, and is told of.
		QString home, earlier;
		QDateTime at;
		int connection = 0;
		bool putBack = false;
		// The row of the one that it followed.
		QString after;
		// A person knows that it is another file there, and has said that it goes all the same.
		bool agreed = false;
		// The sum of `before`, as it was kept; and what this one sends.
		QByteArray beforeSum;
		Sent sent;
		// What the device's file is made of until it is whole again: what stood there before the first of ours, `base`, and what each has sent that has touched it.
		QByteArray base;
		QList<Sent> left;
		bool touched = false;
		// How it ended, and in words; and why the device could not keep it.
		DeviceFileTransfers::Outcome outcome = DeviceFileTransfers::Outcome::None;
		QString result, unkept;
		// The device never keeps this file.
		bool untilRestart = false;
		// Written whole, and something is not known of it: a warning, and no error.
		bool warns = false;
		// The device's file was written whole since: what this one says of it is past.
		bool settled = false;
		// How the device's file was read before this one; what was found there afterwards, when, and why not; how often it was tried by itself in vain; and that a person, or a busy line, was
		// against it.
		DeviceFileTransfers::Pace pace;
		Found found = Found::Nothing;
		QString foundWhy;
		QDateTime foundAt;
		int tries = 0;
		bool byHand = false;
		// Whether the copy is what was sent, as of when it was looked into.
		mutable DeviceFileTransfers::Place copyWas;
		mutable bool copySame = false;
	};
	struct Trouble {
		QString words;
		// On its row in Transfers, which has the file's name already; "" where that says how the write ended.
		QString brief;
		bool error = true;
		QList<std::pair<QString, QString>> ways;
	};
	class Deciding;

	bool there() const;
	bool hears(const char* signal) const { return receivers(signal) > 0; }
	// It can be decided now: the device has said who it is, and there is a folder where one is needed.
	bool due(const Wanted& wanted) const;
	void sayAwaiting();
	// Copies that another program changed while the window did not have the keys: their tabs show what is there now.
	void follow();
	// Looked into, it is another one too where the time of the two is the same: a disk counts in steps.
	void follow(FileContent* content, bool looksInto = false);
	// It has said who it is, or that it says nothing.
	bool known() const;
	// It says nothing: its files are kept under where it is connected, and that is no name of a device.
	bool unsaid() const;
	QString unsureOf(const QString& copy, const QString& path) const;
	bool want(Wanted wanted);
	// Those that wait, in their order, up to one that needs an answer.
	void next();
	void decide(Wanted wanted);
	void decideInto(Wanted wanted);
	void decideWrite(Wanted wanted);
	void begin(const Wanted& wanted, const QString& folder, const Stand& stand);
	// What the device has is about to go: kept first, or why not.
	DeviceFileTransfers::Stop keepBefore(const QString& id, const QString& file, const QString& path, const QByteArray& device);
	void ran(const QString& id, int row, DeviceFileTransfers::State state, const QString& result);
	// The row of the last one for this file of that device that is not settled; "" without one.
	QString unsettled(const QString& path, const DeviceSaid& device, int connection) const;
	// Something of ours may be there, or what was there before was on its way back; and that is here.
	bool goesBack(const Writing& writing) const;
	QString placeNow(const DeviceSaid& device, const QString& place) const;
	// Where that lies by now, and the folder of the device that it is in; empty where it is no more.
	QString beforeNow(const Writing& writing) const;
	QString homeNow(const Writing& writing) const;
	// And its copy.
	QString copyNow(const Writing& writing) const;
	// "What it had is kept as ...", and among how many; "" where nothing is.
	QString keptWords(const Writing& writing) const;
	// The device's file is what those that did not end well have left there.
	static bool leftSo(const QByteArray& device, const QByteArray& base, const QList<Sent>& left);
	// "Pump 3", with its ID where another one of that name has its copies here.
	QString named(const DeviceSaid& device, const QString& folder) const;
	// "Pump 3 (COM6)", or what is known of the two.
	QString whose(const Writing& writing) const;
	static QString nameAndId(const DeviceSaid& device);
	QString told(const DeviceSaid& device, const QString& folder) const;
	DeviceSaid here() const;
	// A device is called otherwise on this computer since.
	void calledOtherwise();
	QString place() const;
	void read(const Wanted& wanted, const QString& folder, const Stand& stand, bool beside);
	void save(const Wanted& wanted);
	void ask(Wanted wanted, const Stand& stand, QVariantMap facts, const QString& nobody);
	// Whoever asks is gone, and those behind the question would wait for ever.
	void leftAlone();
	// On the disk; and with the edits of its tab.
	static Stand diskStand(const QString& file, const QString& path);
	Stand standOf(const QString& file, const QString& path);
	// It is not to be: said, and finished, but for the one its caller is told of by false.
	void giveUp(const Wanted& wanted, const QString& why);
	QString notBegun(const Wanted& wanted, const QString& why) const;
	QString absence() const;
	// All that waits.
	void drop(const QString& why);
	bool refuse(const QString& why);
	bool pressed(const QString& id, const std::function<bool()>& way);
	void tell();
	Wanted takeQuestion();
	void connectionChanged();
	// The folder, or the name of the device, is another: what waits is looked at again.
	void moved();
	void look();
	void checkDescriptor(const QString& folder);
	// Its place in the device's list, and its size where that is known.
	struct Listed {
		int index = -1;
		qulonglong size = 0;
	};
	Listed find(const QString& path) const;
	// The device's file beside its copy: the latest, and an earlier one by the time it was read.
	QString latestFile(const QString& folder, const QString& path);
	static QString versionFile(const QString& folder, const QString& path, const QDateTime& readAt, bool yours, bool copy = false);
	void keepCopy(const QString& folder, const QString& path, const QByteArray& bytes);
	// In another thread, after all that was to be written before it.
	void saveLater(const QString& file, const QByteArray& bytes, const QString& copy, std::function<void(const QString& why)> done);
	// Why a file is not to be read into that copy: the folder is another by now, or none.
	QString mayOpen(const QString& file) const;
	// Before a file that was read takes its place: what was there out of the way, or why it stays.
	QString keepEarlier(const QString& id, const QString& file);
	// It has its place, or has it not: one version of the two is enough where they are the same. The one before, where it is kept.
	QString settle(const QString& id, const QString& file, bool saved);
	bool asksHere() const;

	QString called(const Writing& it) const { return it.twin ? it.path : called(it.path); }
	QString calledAt(int row) const;
	void ended(int row, DeviceFileTransfers::State state, const QString& result);
	void saySaved(const QString& id, const QString& path, const QString& file, bool saved);
	// An error, or a warning where the file is whole and nobody knows more.
	void raise(const QString& key, const QString& words, bool warning = false);
	// Each says how it stands by now: whose it is, for another device of the same name may be there; whether it was looked at, and what was found.
	void sayTroubles();
	void sayTrouble(const QString& id);
	// And in the log: it was looked at, and this is what it has.
	void sayFound(const QString& id);
	Trouble troubleAt(const QString& id) const;
	// The last one for each file that has touched it, and is not settled.
	QString touchedLast(const QString& path, const DeviceSaid& device, int connection) const;
	// The files that a cut has left, of the device that is there: the next one that is to be read by itself.
	void lookAgain();
	bool check(const QString& id, bool pressed);
	void checked(const QString& id, bool pressed, const DeviceFileTransfers::Look& look);
	// The device's file is whole and stands there: nothing is left of what is open.
	void settleAll(const Writing& writing);
	void offer(const QString& key);
	void offerAll();
	void cleared();
	void tryAgain(const QString& key);

	TelemetrySession& session_;
	integration::qt::ConnectionSession& connection_;
	TelemetryLog& log_;
	const bool says_;
	std::unique_ptr<DeviceFilesModel> list_;
	std::unique_ptr<DeviceFileTransfers> transfers_;
	std::unique_ptr<OpenFiles> opened_;

	std::optional<QString> folder_;
	std::optional<QUrl> saveFolder_;
	QString label_, refusal_;
	QStringList saidAwaiting_;
	// By the ids of their rows.
	QHash<QString, Reading> reading_;
	QHash<QString, std::shared_ptr<Together>> together_;
	// Files that were saved over one that is open with edits, by the time they have on the disk.
	QHash<QString, QDateTime> over_;
	QHash<QString, Writing> writing_;
	// Begun just now, and its row not known yet: it may end in the very call that begins it.
	std::optional<Writing> begun_;
	void belongs(const QString& id);
	QString writeBlocked_;
	QStringList onTheWay_;
	void lookOnTheWay();
	QList<Wanted> waiting_;
	// The one the question is about, and how its copy stood when it was asked.
	Wanted asked_;
	Stand standing_;
	QVariantMap question_;
	int numbers_ = 0, number_ = 0;
	// The request whose caller still waits for true or false, and whether it was given up meanwhile.
	int calling_ = 0;
	bool refused_ = false, deciding_ = false;
	// ended_: there was a connection before.
	bool there_ = false, ended_ = false;
	// What stateChanged() was told for last.
	bool saidAvailable_ = false;
	QString said_;
	// Where the copies of the connected device were found last.
	QString looked_;
	// The copies' folder whose descriptor was looked at on this connection.
	QString checkedIn_;
	// The one that is being read again, since when, and what of it was said last.
	QString checking_;
	QElapsedTimer checkTime_, checkSaid_;
	// By itself no longer than this, by the time that the same file took on the same line before it was written.
	static constexpr qint64 checkMostMs = DeviceFileTransfers::lookMostMs;
	// And nobody is told of it for as long.
	static constexpr int checkQuietMs = 1000;
	// Somebody reads values over this connection, or has asked for something on it that is none of this library's, once since it was made: its own file is not read by itself then.
	bool othersAsk();
	int othersOn_ = -1;
	bool others_ = false;
	// What the device had before a write, on its way to the disk or there: the version, and why it could not be kept. The write waits for it.
	QHash<QString, std::pair<QString, std::optional<QString>>> keeping_;
	QTimer checkSoon_;
	// The problems that are ours, by their keys; those of a write that stopped part way, which stay whoever gives up; and
	// those tried again in vain.
	QSet<QString> raised_, mixed_, left_;
};

} // namespace telemetry::ux
#endif
