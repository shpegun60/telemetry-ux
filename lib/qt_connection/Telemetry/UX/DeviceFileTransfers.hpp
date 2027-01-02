/*
 * @file DeviceFileTransfers.hpp
 * @brief The device's files read and written back: one at a time, with progress, never waiting on the device.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * Each download reads one file through the session's queue with a FileReader
 * and writes it with QSaveFile, so a cancelled or failed download never leaves
 * a truncated file under the real name. The bytes are the device's exactly.
 *
 * An upload writes a saved copy back to the device's file of the same size:
 * the device's file read first and compared with its record (DeviceBytes) -
 * a device changed since it was read stops it unless overwrite says so - then
 * written with a FileWriter, saved when the device keeps files (Savable), and
 * read back; the bytes read back become the record. The check and the write
 * are not one step on the device: the protocol has no lock, so a change in
 * between is not seen.
 *
 * This model owns its readers and writers: one with a request in flight is never
 * destroyed; when the model goes first, the session keeps it until it ends.
 * That relies on the session draining in its own destructor; destroying the
 * session from inside one of its own callbacks is outside its lifecycle
 * contract (the SDK's AsyncClient.md) and is not supported here either.
 *
 * The session may be destroyed before this model: it drains its requests in
 * flight, and every transfer left ends at the model's next poll as "not
 * connected" without anything submitted through the session - a download Failed
 * with its temporary file removed, an upload Failed (nothing written) or, once
 * the write was whole, Written and not checked.
 *
 * openIn does not ask about edits: when the tab for localFile has edits not
 * saved, OpenFiles::reading leaves the tab as it is, but the transfer still
 * replaces the copy on disk (and its record) with the device's bytes. The host
 * asks before it calls openIn on a modified tab (FileContent::modified).
 */
#ifndef TELEMETRY_UX_DEVICE_FILE_TRANSFERS_HPP
#define TELEMETRY_UX_DEVICE_FILE_TRANSFERS_HPP
#pragma once

#include <integration/qt/ConnectionSession.hpp>
#include <QtCore/QVariantMap>
#include <QtCore/QAbstractListModel>
#include <QtCore/QDateTime>
#include <QtCore/QElapsedTimer>
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtCore/QUrl>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

namespace telemetry::ux {
class OpenFiles;

class DeviceFileTransfers final : public QAbstractListModel {
	Q_OBJECT
	Q_PROPERTY(int activeCount READ activeCount NOTIFY summaryChanged)
	Q_PROPERTY(QString summary READ summary NOTIFY summaryChanged)
	// Of the task the summary names: 0..1, or -1 while it is indeterminate.
	Q_PROPERTY(qreal summaryProgress READ summaryProgress NOTIFY summaryChanged)
	// Whether the program may write to the device now, as its own lock says it; on by default. Off,
	// no upload begins: one that waits, or still compares, ends Cancelled and says why, one asked for
	// ends so at once, and retry() of one is refused. One whose bytes are on their way goes on to its
	// end, for a file part old, part new helps nobody. Downloads change nothing there and go on.
	// May still change.
	Q_PROPERTY(bool allowChanges READ allowChanges WRITE setAllowChanges NOTIFY allowChangesChanged)
	// retry() of an upload asks a person before anything is written, setWriteAgain(): a button for it ends in "…". May still change.
	Q_PROPERTY(bool asksFirst READ asksFirst CONSTANT)
public:
	enum class State {
		Waiting,
		Reading,
		Saved,
		Cancelled,
		Failed,
		// An upload running: checking, writing, saving or reading it back.
		Writing,
		// An upload ended with the copy written; ResultRole says how it was
		// checked and kept.
		Written
	};
	Q_ENUM(State)

	// How an upload ended (OutcomeRole), for the buttons and colour a row
	// offers; None for downloads. Cancelled or Failed is the State.
	enum class Outcome {
		None,
		// Written, read back as the copy.
		Checked,
		// Written, read back with bytes the device keeps its own way.
		ReadBackDiffers,
		// Written, not read back.
		NotChecked,
		// Nothing written: the device's file changed since it was read.
		Changed,
		// Nothing written: no record here of what the device's file was.
		NotKnown,
		// Nothing written: the device's file has another size.
		SizeDiffers,
		// Nothing written: the device does not allow writing it, or refused
		// the content.
		NotWritable,
		// Stopped part way: the device's file may be part old, part new.
		Partial,
		// Nothing written: anything else - the connection, a read, a cancel
		// before writing.
		Failed
	};
	Q_ENUM(Outcome)

	// An upload's steps, in order (StepRole).
	enum class Step {
		Check,
		Write,
		Save,
		Verify
	};
	Q_ENUM(Step)

	enum Role {
		// What a sentence calls the file: its name, or the whole path, "/cfg/plan.csv", where the device has another of that name. For a place on this computer take
		// the last part of PathRole.
		NameRole = Qt::UserRole + 1,
		PathRole,
		LocalPathRole,
		StateRole,
		ReceivedRole,
		SizeRole,
		ProgressRole, // 0..1, or -1 while indeterminate
		FiguresRole,  // "96 / 128 KiB · 42 KiB/s · about 1 s left"
		ResultRole,   // the line that replaces the bar when it ends
		ActiveRole,
		OpeningRole,  // read to be shown in a viewer, not saved for the user
		UploadRole,   // a copy written to the device
		OutcomeRole,  // Outcome
		StepRole,     // Step, while an upload runs
		IdRole,       // stable decimal string, never reused (safe in QML)
		// How often the row was begun: 1, and one more for each retry(). While it waits, the file
		// that runs and how far that is, "capture.bin, 30 %"; "" otherwise. Two parts of FiguresRole of a
		// file that is read, for a row without room for all of it: "96 / 128 KiB", and "about 1 s left",
		// "" while that is not known. The four may still change.
		TriesRole,
		WaitingForRole,
		AmountRole,
		TimeLeftRole
	};
	Q_ENUM(Role)

	explicit DeviceFileTransfers(integration::qt::ConnectionSession* session,
	                             QObject* parent = nullptr);
	~DeviceFileTransfers() override;

	int activeCount() const noexcept;
	QString summary() const;
	qreal summaryProgress() const;
	bool allowChanges() const noexcept { return allowChanges_; }
	void setAllowChanges(bool allowed);

	// Queues one file: the device's path and index, its size from Stat, and
	// the file to write. Returns the row, or -1 when it cannot be queued.
	// It replaces what stands at localFile now. A file that comes there or is
	// changed before the last byte is read stays, and the row ends Failed and
	// says so; retry() then replaces that one.
	Q_INVOKABLE int download(const QString& path, int fileIndex, qulonglong size,
	                         const QString& localFile);
	// What stands at a place on this computer: nothing, or a file of that size and time. What a person was asked about,
	// and with that what a download may replace: anything else that stands there by the end stays.
	struct Place {
		bool there = false;
		qint64 size = 0;
		QDateTime changed;
		static Place of(const QString& path);
		friend bool operator==(const Place&, const Place&) = default;
	};
	// The same for a place that somebody was asked about, or that was looked at before: `was` is what stood there then,
	// however long ago, and nothing that came since is replaced. openIn() has it too. May still change.
	int download(const QString& path, int fileIndex, qulonglong size, const QString& localFile, const Place& was);
	// The same, read to be shown: viewer gets a tab for it at once
	// (OpenFiles::reading), which follows the read's progress and then shows the
	// file, or says why it could not be read. The row reads "Opening", and
	// leaves by itself once the file is shown - right after finished() - unless
	// it ends with a note (the device's bytes not kept) or not at all.
	// deviceFolder, the device's folder localFile is in, is where the device's
	// bytes as read are kept (setKeepDeviceBytes); without it none are.
	Q_INVOKABLE int openIn(QObject* viewer, const QString& path, int fileIndex, qulonglong size,
	                       const QString& localFile, const QString& deviceFolder = {});
	int openIn(QObject* viewer, const QString& path, int fileIndex, qulonglong size, const QString& localFile,
	           const QString& deviceFolder, const Place& was);
	// Writes localFile, a saved copy inside deviceFolder (the connected
	// device's folder), to the device's file path at fileIndex, whole: the
	// device's file is read first and, unless overwrite, must still be what
	// localFile's record says it was, or nothing is written; then written,
	// saved when the device keeps files, and read back. The bytes read back
	// become the record (setKeepDeviceBytes); the copy is never changed.
	// viewer (an OpenFiles) has the copy's reference refreshed. Returns the
	// row, or -1 when it cannot be queued (no folder, the copy not in it, or
	// path one of the protocol's own files - ConnectionSession::protocolFile).
	Q_INVOKABLE int upload(const QString& path, int fileIndex, const QString& localFile,
	                       const QString& deviceFolder = {}, bool overwrite = false,
	                       QObject* viewer = nullptr);
	// Of a copy that was written whole: why the device may not have it any more after a restart, in words; "" where it was kept, or
	// where the file is one that the device never keeps. May still change.
	QString unkeptAt(int row) const;
	// The device never keeps this file over a restart, as it has said of the copy that was written. May still change.
	bool untilRestartAt(int row) const;
	// SHA-256 of what the device sent for that row, once it was read whole and has its place; empty before. What stands
	// there may be somebody's by then. May still change.
	QByteArray sumOf(const QString& id) const;
	// Whether an upload of localFile is running or waiting; summaryChanged
	// says when it may have changed.
	Q_INVOKABLE bool uploading(const QString& localFile) const;
	// What the read or the write of localFile waits for, as WaitingForRole says it; "" when it
	// waits for nothing. summaryChanged says when it may have changed. May still change.
	Q_INVOKABLE QString waitingFor(const QString& localFile) const;
	// Cancels the read that writes localFile, if one is running or waiting;
	// never an upload of it, which a closed tab must not cut part way.
	Q_INVOKABLE void cancelFor(const QString& localFile);
	// The local file for a device path inside folder, keeping the device's own
	// folders below it. Each segment becomes a plain local name (no drive, no
	// "..", no reserved or forbidden characters); empty when the result would
	// still leave the folder. The device's names never choose where files land.
	// Downloads refuse different discovered paths that map to the same local
	// name, including case-only differences, rather than replacing one another.
	Q_INVOKABLE static QString localPathFor(const QString& folder, const QString& devicePath);
	// For hosts that pick places with QML file dialogs: a dialog's URL as the
	// local path download() takes, and a local path as a URL to open.
	Q_INVOKABLE static QString localFileOf(const QUrl& url);
	Q_INVOKABLE static QUrl urlOfLocalFile(const QString& path);
	// Makes a local folder and its parents, for a host that offers or shows a
	// place before anything is written there; true when it exists.
	Q_INVOKABLE static bool makeFolder(const QString& path);
	// A folder that exists and holds something, without making it: whether a
	// host's "show the files" has anything to show.
	Q_INVOKABLE static bool folderHasFiles(const QString& path);
	// Save as: copies a local file to another place, replacing what is there,
	// written whole or not at all. Empty when done; otherwise why not, in words.
	Q_INVOKABLE static QString copyFile(const QString& from, const QString& to);
	// The project's copy of devicePath at localFile against the device's bytes
	// as read (DeviceBytes), for the question a host asks before reading the
	// device's file over it: `exists`; `known`, whether the device's bytes as
	// read are kept and check; `differs`, the bytes of the copy that are not
	// those (a difference in length counted too; 0 when not known);
	// `savedAt`, when the copy was last written; `readAt`, when the device's
	// bytes were read; `written`, whether they were read back after a write.
	// A host asks when the copy exists and differs, or its device's bytes are
	// not known; a copy the same as the device's bytes is replaced quietly.
	Q_INVOKABLE static QVariantMap copyState(const QString& localFile, const QString& devicePath);
	// The device's path the project's copy at localFile was read from, as its
	// record says (DeviceBytes), or empty: a host opens a copy from its
	// project tree as that device's file, the same document as from the device.
	Q_INVOKABLE static QString devicePathOf(const QString& localFile);
	// The connected device's folder under root, made when missing; empty when
	// it cannot be. "<name> [<id>]" from the device's identity file, or the id
	// alone for a device without a name; a folder of the same id under an
	// earlier name is renamed to it, unless a transfer or a file open in viewer
	// (an OpenFiles) is inside it - then that folder is used as it is. Without
	// an identity, fallbackLabel names it, as a device path would.
	// The name the connected device's folder takes from its identity file, as
	// deviceFolder() makes it: "<name> [<id>]", or the id alone; empty without
	// an identity. A host compares a folder with it to say whether the folder
	// follows a new name.
	Q_INVOKABLE QString deviceFolderName() const;
	Q_INVOKABLE QString deviceFolder(const QString& root, const QString& fallbackLabel,
	                                 QObject* viewer = nullptr) const;
	// The connected device's folder under root as deviceFolder() would give
	// it - its name now, or an earlier name of the same id - when it exists;
	// empty otherwise. Nothing is made or renamed: for marks and checks that
	// must not leave a folder behind.
	Q_INVOKABLE QString deviceFolderFound(const QString& root, const QString& fallbackLabel) const;
	// FL-1f: the project's copy of the descriptor in deviceFolder against the
	// descriptor the connected device gave at connect. When their
	// fingerprints differ - the device's firmware changed - the copy is kept
	// as a device version: copied with its record to the same path under
	// versionFolder (a folder of deviceFolder, such as "device versions/<time>"),
	// unless one with that fingerprint is already kept in a folder beside
	// versionFolder. The copy itself is left as it is: reading the device's
	// file replaces it, as ever. Returns {copy, connected} - the two
	// fingerprints ("0x3F2A…") - with `version`, the kept copy's path, and
	// `kept`, true when it was copied now; empty when they agree, or there
	// is no copy, no connected descriptor or no folder.
	Q_INVOKABLE QVariantMap keepOtherDescriptor(const QString& deviceFolder, const QString& versionFolder) const;
	// The destination a row writes, as download() was given it. Different
	// jobs may share it; use idAt() for stable job identity when rows move.
	Q_INVOKABLE QString localFileAt(int row) const;
	// Stable identity for host records: rows move and local paths may repeat.
	// An empty id / -1 means that the job no longer exists.
	Q_INVOKABLE QString idAt(int row) const;
	Q_INVOKABLE int rowOfId(const QString& id) const;
	// How a row's upload ended (Outcome, as a number), for a host's finished().
	Q_INVOKABLE int outcomeAt(int row) const;
	// Where a row is (State, as a number): a host's Retry looks for Failed.
	Q_INVOKABLE int stateAt(int row) const;
	Q_INVOKABLE void cancel(int row);
	// Starts a failed or cancelled download or upload again on the same
	// connection, in its own row,
	// from the first byte; an upload with overwrite as given ("Write anyway") -
	// kept when it was already - also one written but not read back, whose
	// record is gone (pass overwrite then). The copy is read again. False when the row is still
	// running, has ended well, or not connected, and for an upload without allowChanges.
	Q_INVOKABLE bool retry(int row, bool overwrite = false);
	Q_INVOKABLE void cancelAll();
	// Forgets the rows that have ended. Inside a publication callback, the
	// clear waits until its whole outcome has been delivered.
	Q_INVOKABLE void clearFinished();
	// Takes these rows away, by their ids, those that have ended: a later one has taken their place. It waits as clearFinished() does. May still change.
	void forget(const QStringList& ids);
	// Whether a file read for the viewer (openIn, given its device's folder),
	// and a copy written to the device and read back, leave the device's
	// bytes there (DeviceBytes), for the device's layer and Restore; off by
	// default. Any other download that writes a copy with a record removes
	// it: it would no longer be true.
	void setKeepDeviceBytes(bool keep) noexcept { keepDeviceBytes_ = keep; }

	// What stands at localFile is about to give way to a file that was read to be shown (openIn), by the
	// row's id: a host that wants it moves it out of the way. A reason in words keeps it there, and the row ends
	// Failed with that. Only what was there when the file was asked for comes here: what somebody wrote
	// since is kept without asking. It destroys nothing of this model. May still change.
	using BeforeReplace = std::function<QString(const QString& id, const QString& localFile)>;
	void setBeforeReplace(BeforeReplace before) { beforeReplace_ = std::move(before); }
	// A copy is about to be written to the device, by the row's id: nothing has left yet, and `device` is what stands there now, which is
	// gone with the first piece. A host that wants to keep it does so here. A reason in words, `why`, ends the row Failed with that, and nothing is
	// written; `changed`, that it is another file there than the host reckoned with, ends it as Outcome::Changed. It destroys nothing of this model. May still change.
	struct Stop {
		QString why{};
		bool changed = false;
		// Not yet: it is asked again after goOnWriting(), and nothing goes before that.
		bool waits = false;
	};
	using BeforeWrite = std::function<Stop(const QString& id, const QString& localFile, const QString& path, const QByteArray& device)>;
	void setBeforeWrite(BeforeWrite before) { beforeWrite_ = std::move(before); }
	void goOnWriting(const QString& id);
	// A host that asks a person before each write has retry() of its uploads, by the row's id, from whatever panel that comes: what it answers is retry()'s answer, and nothing is
	// written here. Without a value it is no upload of the host's, and is tried again as any. May still change.
	using WriteAgain = std::function<std::optional<bool>(const QString& id)>;
	void setWriteAgain(WriteAgain again) { writeAgain_ = std::move(again); }
	bool asksFirst() const { return !!writeAgain_; }
	// upload() of bytes that the caller has read: they go, whatever stands in localFile by then. May still change.
	int uploadBytes(const QString& path, int fileIndex, const QString& localFile, const QByteArray& bytes, const QString& deviceFolder, bool overwrite, QObject* viewer);
	// The largest piece that a file is written in to the device that is connected, 0 without one: each is there whole or not at all. May still change.
	int pieceSize() const;
	// How long a reading of a file took, in milliseconds, and its largest piece; how large they are says the device. May still change.
	struct Pace {
		qint64 took = 0, piece = 0;
	};
	// Reads the device's file `path` into memory, beside the rows, for a host that has to know what stands there. `free` is for one that nobody waits for: it is asked before each piece, and
	// the first `false` ends it as `late`, for somebody else has the line now. So does lookMostMs, and a piece that would take longer than lookPieceMs, by the pace of the last one, `before`
	// being the pace of the same file before: whoever begins meanwhile waits for the piece that is on its way. How large that is says the device. Without `free` a person waits for it: as
	// a download then. `size` is how much it reckons with, and no more is read. A row that begins stops it. `done` hears once how it ended, and destroys nothing of this model. False where
	// there is no such file now, or a row runs, or another is read so. A device that says not now is asked again twice a second while nobody waits, and ends it as `late` when the time is over.
	// May still change.
	static constexpr qint64 lookPieceMs = 300;
	static constexpr qint64 lookMostMs = 10000;
	struct Look {
		// `whole`: `bytes` is all of it. Else one of these: there is more than was reckoned with; its connection ended; a row, or stopLook(), was before it; it was not
		// free, or its time is over; or `why` it could not be read, in words.
		bool whole = false, longer = false, lost = false, stopped = false, late = false;
		// Of one that was `late`: how long all of it would take on this line, in milliseconds, by the answers that came, or by `before` where those say nothing else. 0: nobody knows.
		qint64 takesMs = 0;
		QByteArray bytes{};
		QString why{};
	};
	bool look(const QString& path, int fileIndex, qulonglong size, Pace before, std::function<bool()> free, std::function<void(const Look&)> done);
	// The takesMs of a file of so many bytes: by the shortest and the longest answer that came, as they are on the line, 0 bytes for none. May still change.
	struct Answer {
		double bytes = 0, ms = 0;
	};
	static qint64 lookTakes(qint64 bytes, Pace before, Answer least, Answer most);
	// How many requests of it are on their way: one or none.
	int lookPending() const;
	void stopLook();
	// How far it is, 0 to 1; negative while there is none.
	double lookProgress() const;
	// How this row read the device's file before it wrote; none where it did not.
	Pace readFirst(const QString& id) const;
	// What became of a row is known better by now: its words are these from then on. `well`: it was written whole and stands there.
	void judge(const QString& id, bool well, const QString& result);
	// Whether a file may still be read to be shown at localFile, by the row's id: asked as its read begins, and again before
	// it takes its place, which may be minutes later, or a retry() of an old row. A reason in words ends the row Failed with
	// that, and nothing is written there. It destroys nothing of this model. May still change.
	using MayOpen = std::function<QString(const QString& id, const QString& localFile)>;
	void setMayOpen(MayOpen may) { mayOpen_ = std::move(may); }

	int rowCount(const QModelIndex& parent = {}) const override;
	QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
	QHash<int, QByteArray> roleNames() const override;

	// A descriptor downloaded to localFile from path against the bytes of the
	// descriptor read at connect: empty when their fingerprints agree, or for
	// another file; otherwise the note the row ends with. Public for the tests.
	static QString descriptorNote(const QString& path, const QString& localFile, const QByteArray& connected);
	// Figures in the designer's words; public for the tests.
	static QString figures(quint64 received, quint64 size, double rate, double secondsLeft,
	                       bool rateTrusted);

Q_SIGNALS:
	void summaryChanged();
	void allowChangesChanged();
	// Another piece of what look() reads has come. May still change.
	void lookProgressed();
	// One row ended; state is Saved, Written, Cancelled or Failed.
	void finished(int row, telemetry::ux::DeviceFileTransfers::State state, const QString& result);

private:
	bool keepDeviceBytes_ = false, allowChanges_ = true;
	BeforeReplace beforeReplace_;
	BeforeWrite beforeWrite_;
	WriteAgain writeAgain_;
	MayOpen mayOpen_;
	// Of every model of the program: two sessions may say of their files in one log.
	static inline quint64 lastJobId_ = 0;
	struct Job;
	class Notification;
	bool inUse(const QString& folder, QObject* viewer) const;
	int queue(const QString& path, int fileIndex, qulonglong size, const QString& localFile, const Place& was,
	          OpenFiles* viewer, const QString& deviceFolder = {});
	void schedulePoll();
	void poll();
	// Its next piece, where it is its turn; and its end.
	void lookStep();
	void looked(Look look);
	// Starts live_ for the transfer that has just begun.
	void keepLive();
	void startNext();
	// The row to begin next, -1 for none: the first that waits, but a file to be shown goes before
	// the downloads that wait. Never before a write: that may be of the same copy.
	int nextWaiting() const;
	QString called(const Job& job) const;
	QString runningText() const;
	// What a read says of itself while it runs.
	bool stalled(const Job& job) const;
	bool rateTrusted(const Job& job) const;
	double secondsLeft(Job& job) const;
	// Ends every upload that has not begun to write.
	void stopUploads();
	bool beginUpload(Job& job);
	// An upload's next step after its reader or writer ended; true once it
	// has ended.
	bool advanceUpload(Job& job);
	void end(Job& job, State state, QString result);
	// Removes an Open's row that ended with nothing to add, if it is still there.
	void leave(quint64 ended);
	bool publish(int row);
	bool complete(int row);
	QString readProblem(const Job& job) const;
	// The same against the connected session's descriptor.
	QString descriptorNote(const QString& path, const QString& localFile) const;

	QPointer<integration::qt::ConnectionSession> session_;
	std::vector<std::unique_ptr<Job>> jobs_;
	QElapsedTimer clock_;
	// While a transfer runs: the session's progress comes only when a piece
	// moves, so the rate, the time left and "waiting for the device" are
	// published on this clock too. It stops on its first tick with none.
	QTimer live_;
	bool pollQueued_ = false;
	quint64 sessionGeneration_ = 0;
	unsigned notificationDepth_ = 0;
	struct Looking;
	std::unique_ptr<Looking> looking_;
	QTimer lookTimer_;
	bool clearQueued_ = false;
	QStringList forgetQueued_;
};
} // namespace telemetry::ux
#endif
