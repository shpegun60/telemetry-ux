/*
 * @file FileContent.hpp
 * @brief One file's bytes for the viewers: text when it is text, a table when it is CSV, always hex.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * Reads a local file - a device file's downloaded copy, or one from disk - and
 * offers it the ways the viewers show it:
 * - Hex, always: offset, 16 bytes and their ASCII, one row per 16 bytes, made
 *   on demand from the bytes.
 * - Text, when the bytes are valid UTF-8 with few control characters.
 * - Table, when the file is text named ".csv" (by the device or on disk) and
 *   parses as CSV: the first row names the columns.
 * Qt only; no device, no SDK. Formats with a codec of their own (the
 * descriptor, values.bin) come with their codecs.
 */
#ifndef TELEMETRY_UX_FILE_CONTENT_HPP
#define TELEMETRY_UX_FILE_CONTENT_HPP
#pragma once

#include <QtCore/QAbstractListModel>
#include <QtCore/QAbstractTableModel>
#include <QtCore/QByteArray>
#include <QtCore/QDateTime>
#include <QtCore/QHash>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QStringList>
#include <QtCore/QUrl>
#include <QtCore/QVariantList>
#include <Telemetry/UX/FileTextModels.hpp>
#include <Telemetry/UX/UndoHistory.hpp>
#include <functional>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace telemetry::ux {
// The bytes as rows of 16, for the hex viewer.
class FileHexModel final : public QAbstractListModel {
	Q_OBJECT
public:
	enum Role { OffsetRole = Qt::UserRole + 1, BytesRole, AsciiRole };
	using QAbstractListModel::QAbstractListModel;
	void setBytes(const QByteArray* bytes);
	int rowCount(const QModelIndex& parent = {}) const override;
	QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
	QHash<int, QByteArray> roleNames() const override;

private:
	const QByteArray* bytes_ = nullptr;
};

// A CSV file as a table: the first row names the columns.
class FileTableModel final : public QAbstractTableModel {
	Q_OBJECT
public:
	using QAbstractTableModel::QAbstractTableModel;
	// Parses RFC 4180 CSV: quoted fields, "" inside quotes, CRLF or LF; short
	// rows are padded. False when there is no header row or a quote is left
	// open, and the table is then empty.
	bool setText(const QString& text);
	void clear();
	// Rows that are not a CSV (a codec's table): every row as wide as the
	// headings. A column's kind says how it is sorted and drawn: "number",
	// "hex" (sorted as a number, fixed font), "code" (fixed font) or "" (text).
	// A choice group narrows the rows by one value of each row (the table's
	// funnel): groups[g] is its entries [{word, tip}] and facets[row][g] the
	// row's entry.
	void setRows(const QStringList& headings, std::vector<QStringList> rows, const QStringList& kinds,
	             std::vector<QVariantList> groups = {}, std::vector<std::vector<int>> facets = {});
	// The shown column's kind.
	QString kind(int column) const;
	const std::vector<QVariantList>& choiceGroups() const noexcept { return groups_; }
	// The row's entry in the group, or -1.
	int facet(int row, int group) const noexcept;
	int rowCount(const QModelIndex& parent = {}) const override;
	int columnCount(const QModelIndex& parent = {}) const override;
	QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
	QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;
	// Every filled cell of the column reads as a number: shown right-aligned.
	Q_INVOKABLE bool numeric(int column) const;
	// A cell's text without a QVariant, for sorting and filtering many rows;
	// empty outside the table.
	const QString& cell(int row, int column) const noexcept;
	// The same by the file's column, shown or not.
	const QString& fileCell(int row, int fileColumn) const noexcept;

	// The columns shown, as the file's columns in their order (CO-1c): the
	// model's columns are these, the rest are not shown. Empty shows every
	// column in the file's order. A column outside the file or given twice
	// refuses the order and changes nothing; a new text shows every column.
	bool setColumnOrder(std::vector<int> order);
	const std::vector<int>& columnOrder() const noexcept { return order_; }
	// The file's column shown at column, or -1.
	int fileColumn(int column) const noexcept;
	// The file's own columns, whatever is shown.
	int fileColumnCount() const noexcept { return static_cast<int>(header_.size()); }
	const QStringList& fileHeadings() const noexcept { return header_; }
	bool fileNumeric(int fileColumn) const noexcept;

private:
	QStringList header_;
	std::vector<QStringList> rows_;
	QStringList kinds_;
	std::vector<int> order_;
	std::vector<QVariantList> groups_;
	std::vector<std::vector<int>> facets_;
};

// What a codec knows of a file before it parses it.
struct FileIdentity {
	QString devicePath; // empty for a file from disk
	QString localFile;
	QByteArray head;    // the first bytes, for a signature
};

// How surely a codec takes a file for its own, weakest first: a guess from
// its first bytes when nothing else says ("{" for JSON in a file without an
// extension), by its place and name ("/telemetry/descriptor.bin", "*.csv"),
// by a signature in its first bytes ("TDS3"), by a format a device declared.
// The surest codec is tried first, then the order of registration; a path
// with the wrong signature is tried and its failed parse says why. A codec
// that only guessed gives no reason when its parse fails: the file was never
// said to be its own.
enum class FileMatch : int { No = 0, Guess = 1, Path = 2, Signature = 3, Format = 4 };

// What a codec may ask for beyond the file's bytes.
struct FileCodecContext {
	// The bytes of a descriptor with this fingerprint - the connected
	// device's, or one in a device's folder - or empty: values.bin needs it.
	std::function<QByteArray(quint64 fingerprint)> descriptor;
	// The connected device's descriptor fingerprint; false when no device
	// with a descriptor is connected. For a view that asks for a descriptor.
	std::function<bool(quint64& fingerprint)> connectedFingerprint;
	// The file being read: its local copy and the device's path (empty for a
	// file from disk). Filled for each read; a host sets only the above.
	QString localFile, devicePath;
};

// A format's codec: its name ("Descriptor"), how surely it takes a file, the
// parse - the proof - that makes the view model, and the QML component that
// shows it (given the model as its required property "decoded", and the
// FileContent as "content"). Tied to a format, not to a file. The model may
// also offer `regions` (the parts of the file, which the hex view tints and
// names) and `findings`, and `needsDescriptor` while it waits for something
// the context did not have yet - OpenFiles::contextChanged() reads it again.
// A parse that fails leaves the file to Text or Hex, with the codec's reason.
// Qt only here; the parser can be anything.
struct FileCodec {
	QString name;
	std::function<FileMatch(const FileIdentity&)> match;
	std::function<std::unique_ptr<QObject>(const QByteArray& bytes, const FileCodecContext& context, QString& error)>
	    decode;
	QUrl view;
};

// Made by the host, usually through OpenFiles: the library is a static QML
// module without a plugin, so it registers no C++ type for QML to create.
class FileContent final : public QObject {
	Q_OBJECT
	Q_PROPERTY(QString localFile READ localFile WRITE setLocalFile NOTIFY changed)
	// The device's own path, for the footer; empty for a file from disk.
	Q_PROPERTY(QString devicePath READ devicePath WRITE setDevicePath NOTIFY changed)
	Q_PROPERTY(bool loaded READ loaded NOTIFY changed)
	// The device's file is being read into localFile; the viewer shows progress.
	Q_PROPERTY(bool loading READ loading NOTIFY changed)
	// 0..1, or negative while the size is not known.
	Q_PROPERTY(qreal progress READ progress NOTIFY changed)
	// "96 / 128 KiB · 42 KiB/s", from the read.
	Q_PROPERTY(QString figures READ figures NOTIFY changed)
	Q_PROPERTY(QString problem READ problem NOTIFY changed)
	Q_PROPERTY(qulonglong size READ size NOTIFY changed)
	// The size as the panels write it: exact bytes below 1 KiB, else IEC units.
	Q_PROPERTY(QString sizeText READ sizeText NOTIFY changed)
	Q_PROPERTY(QDateTime readAt READ readAt NOTIFY changed)
	Q_PROPERTY(bool textual READ textual NOTIFY changed)
	Q_PROPERTY(bool tabular READ tabular NOTIFY changed)
	// What the viewer opens first: a codec's name, "Table", "Text" or "Binary".
	Q_PROPERTY(QString format READ format NOTIFY changed)
	// The codec that read the file, its view model and the component showing
	// it; empty and null when no codec read it.
	Q_PROPERTY(QString codecName READ codecName NOTIFY changed)
	Q_PROPERTY(QObject* decoded READ decoded NOTIFY changed)
	Q_PROPERTY(QUrl codecView READ codecView NOTIFY changed)
	// Why a codec that took the file for its own could not read it.
	Q_PROPERTY(QString codecProblem READ codecProblem NOTIFY changed)
	Q_PROPERTY(QString text READ text NOTIFY changed)
	Q_PROPERTY(QAbstractItemModel* table READ table CONSTANT)
	// The text as numbered lines with Find, and the table sorted and filtered.
	Q_PROPERTY(QAbstractItemModel* lines READ lines CONSTANT)
	Q_PROPERTY(QAbstractItemModel* rows READ rows CONSTANT)
	Q_PROPERTY(QAbstractItemModel* hex READ hex CONSTANT)
	// Reads the device's file again and again for a live view; see live().
	Q_PROPERTY(QObject* live READ live NOTIFY changed)
	Q_PROPERTY(QString liveRefusal READ liveRefusal NOTIFY changed)
	// Logical close precedes model removal and QML context retirement.
	Q_PROPERTY(bool retiring READ retiring NOTIFY retiringChanged)
	// Editing, in Hex only: bytes overwritten in memory - a device file has a
	// fixed size, so nothing is inserted or taken out - undone and redone,
	// and written to localFile by Save. Off until the view turns it on.
	Q_PROPERTY(bool editing READ editing WRITE setEditing NOTIFY editChanged)
	// The bytes that differ from the copy on disk, and whether there are any.
	Q_PROPERTY(qint64 editedBytes READ editedBytes NOTIFY editChanged)
	Q_PROPERTY(bool modified READ modified NOTIFY editChanged)
	// This file's own history of edits (UR-1): every overwrite, Replace all
	// and Restore is a step of the kind "file.bytes", named with the file
	// ("Overwrite 4 bytes in values.bin"); typing on where it stopped, within
	// two seconds, is one step. 1000 steps; emptied by a read, Reload and
	// Discard. Undo and redo change only the bytes in memory, editing on or off.
	Q_PROPERTY(telemetry::ux::UndoHistory* history READ history CONSTANT)
	// The host is writing this copy to the device: its Undo and Redo wait
	// ("Wait for values.bin to finish writing to the device.") until it ends.
	Q_PROPERTY(bool writing READ writing WRITE setWriting NOTIFY editChanged)
	// The device's layer: whether the device's bytes as read are known for
	// this copy, what to call them in a sentence, and how many bytes of the
	// working copy differ from them, edits not saved included. Without them
	// the layer is not known - never taken to be the same.
	Q_PROPERTY(bool hasReference READ hasReference NOTIFY editChanged)
	Q_PROPERTY(QString referenceLabel READ referenceLabel NOTIFY editChanged)
	Q_PROPERTY(qint64 referenceDiffers READ referenceDiffers NOTIFY editChanged)
	Q_PROPERTY(bool referenceWritten READ referenceWritten NOTIFY editChanged)
	// The state line's facts (FL-1e): when the device's bytes were read (or
	// read back after a write), invalid when not known; when the copy in the
	// project was last written - read from the device, or saved; and how many
	// bytes of the copy as saved differ from the device's, edits not saved
	// left out.
	Q_PROPERTY(QDateTime referenceAt READ referenceAt NOTIFY editChanged)
	Q_PROPERTY(QDateTime savedAt READ savedAt NOTIFY editChanged)
	Q_PROPERTY(qint64 savedDiffers READ savedDiffers NOTIFY editChanged)
	// The device's file is known to have changed after its bytes here were
	// read - a write found it so - until it is read again. A host may say so
	// too (setDeviceChanged).
	Q_PROPERTY(bool deviceChanged READ deviceChanged WRITE setDeviceChanged NOTIFY editChanged)
	// The descriptor fingerprint in the header of this copy and of the
	// device's bytes as read, as DescriptorContent writes it ("0x3F2A…"), or
	// empty when they are not a descriptor's; and the connected device's,
	// from the codecs' context, empty while no device with a descriptor is
	// connected (FL-1f: a descriptor that is not the connected device's).
	Q_PROPERTY(QString fingerprint READ fingerprint NOTIFY changed)
	Q_PROPERTY(QString referenceFingerprint READ referenceFingerprint NOTIFY editChanged)
	Q_PROPERTY(QString connectedFingerprint READ connectedFingerprint NOTIFY contextChanged)
	// The last save() was refused: what is on the disk is neither what was read here nor what is shown, so another program, or a
	// download, wrote it. A host asks, and then saveOver(). May still change.
	Q_PROPERTY(bool otherOnDisk READ otherOnDisk NOTIFY editChanged)
	// Why this copy's bytes are not edited here, in a sentence, or empty:
	// what the host's lookup says of the device's path - a file the
	// connection itself makes or uses, such as the descriptor. A file from
	// disk is never read-only here. While it is set Edit, Paste and Replace
	// are off; Restore the device's version, Save, Undo and a saved copy
	// elsewhere are not.
	Q_PROPERTY(QString readOnlyReason READ readOnlyReason NOTIFY changed)
	// What it is called in a sentence: "plan.csv", or "/cfg/plan.csv" where the host's lookup says that the device has two of that name. May still change.
	Q_PROPERTY(QString called READ called NOTIFY changed)
public:
	// Larger files are not read whole; their first bytes are not a substitute.
	static constexpr qint64 maxBytes = 64 * 1024 * 1024;
	// Above this, text is not offered. The text view makes only the lines on
	// screen, so a log of 10 MB reads as easily as a short one.
	static constexpr qint64 maxTextBytes = 16 * 1024 * 1024;

	explicit FileContent(QObject* parent = nullptr);

	QString localFile() const { return localFile_; }
	void setLocalFile(const QString& path);
	QString devicePath() const { return devicePath_; }
	void setDevicePath(const QString& path);
	bool loaded() const noexcept { return loaded_; }
	bool loading() const noexcept { return loading_; }
	qreal progress() const noexcept { return progress_; }
	QString figures() const { return figures_; }
	QString problem() const { return problem_; }

	// The reading of a device's file, told by whoever reads it (a transfer):
	// begun, progressing, then finished - read from localFile when it worked,
	// else the reason, which the viewer shows with Read again.
	void beginReading(const QString& localFile, const QString& devicePath);
	void setReading(qreal progress, const QString& figures);
	void finishReading(bool read, const QString& reason);
	qulonglong size() const noexcept { return static_cast<qulonglong>(bytes_.size()); }
	QString sizeText() const;
	QDateTime readAt() const { return readAt_; }
	bool textual() const noexcept { return textual_; }
	bool tabular() const noexcept { return tabular_; }
	QString format() const;
	QString text() const { return text_; }
	QAbstractItemModel* table() { return &table_; }
	QAbstractItemModel* lines() { return &lines_; }
	QAbstractItemModel* rows() { return &rows_; }
	QAbstractItemModel* hex() { return &hex_; }
	// The bytes as read: shared, so a viewer's copy costs nothing.
	const QByteArray& bytes() const noexcept { return bytes_; }
	QString codecName() const { return codecName_; }
	QObject* decoded() const noexcept { return decoded_; }
	QUrl codecView() const { return codecView_; }
	QString codecProblem() const { return codecProblem_; }
	// The codecs tried on every read, and what they may ask; borrowed from
	// OpenFiles, with the sentences some codecs say their failure in.
	void setCodecs(const std::vector<FileCodec>* codecs, const FileCodecContext* context,
	               const QHash<QString, QString>* problems = nullptr) noexcept
	{
		codecs_ = codecs;
		context_ = context;
		problems_ = problems;
	}
	// A codec's parts of the file, for the hex view: the decoded model's
	// `regions`, or empty.
	Q_INVOKABLE QVariantList regions() const;
	// Makes a reader that reads a device file again and again into memory
	// (Live), parented to the content it is for; null when it cannot.
	using LiveFactory = std::function<QObject*(const QString& devicePath, QObject* parent)>;
	void setLiveFactory(const LiveFactory* factory) noexcept { liveFactory_ = factory; }
	// What a copy is compared against - for a device file, the device's bytes
	// as read (DeviceBytes) - and its name in a sentence ("the device's bytes
	// as read at 14:02"). Looked up after each read of the copy, with the
	// device's path it was read from (empty for a file from disk).
	struct Reference {
		QByteArray bytes;
		QString label;
		// Read back after this copy was written to the device.
		bool written = false;
		// When they were read, or read back.
		QDateTime at;
	};
	using ReferenceLookup =
	    std::function<std::optional<Reference>(const QString& localFile, const QString& devicePath)>;
	void setReferenceLookup(const ReferenceLookup* lookup) noexcept { referenceLookup_ = lookup; }
	// Says, for a device's path, why its copy is not edited here; empty when it may be.
	using ReadOnlyLookup = std::function<QString(const QString& devicePath)>;
	void setReadOnlyLookup(const ReadOnlyLookup* lookup) noexcept { readOnlyLookup_ = lookup; }
	// The same by the file on this computer: one that is only looked at, whatever the device allows. May still change.
	using ShownOnlyLookup = std::function<QString(const QString& localFile)>;
	void setShownOnlyLookup(const ShownOnlyLookup* lookup) noexcept { shownOnlyLookup_ = lookup; }
	// What a file of the device is called in a sentence; without it that is its name. May still change.
	using CalledLookup = std::function<QString(const QString& devicePath)>;
	void setCalledLookup(const CalledLookup* lookup) noexcept { calledLookup_ = lookup; }
	QString called() const;
	QString readOnlyReason() const;
	// The device file's live reader, made on first use and kept with this
	// content: null for a file from disk, or when the host reads no device.
	// It offers `running`, `interval`, `problem` and the signal
	// `snapshot(bytes)`; a codec view shows its snapshots.
	QObject* live();
	// Why this content has no Live, in words, when it is a copy opened from
	// disk (OpenFiles::open with a device path): Live reads the connected
	// device's file, and a copy may be of another device's, so it is never
	// bound to whichever is connected. Empty when there is a Live to show, or
	// no device file at all. A file just read from the device has Live.
	QString liveRefusal() const;
	bool retiring() const noexcept { return retiring_; }
	// Stops only the existing reader; never creates one while closing a view.
	// An already accepted read may finish; none follows it.
	Q_INVOKABLE void stopLive();

	// Reads localFile again: after a new download, or Reload. Unsaved edits
	// go with it: a host asks first (modified).
	Q_INVOKABLE bool reload();

	bool editing() const noexcept { return editing_; }
	void setEditing(bool editing);
	qint64 editedBytes() const noexcept { return edited_; }
	bool modified() const noexcept { return edited_ > 0; }
	UndoHistory* history() noexcept { return &history_; }
	bool writing() const noexcept { return writing_; }
	void setWriting(bool writing);
	// The file's name in a step's words: called().
	QString stepName() const { return called(); }
	// Overwrites bytes at offset, cut at the file's end: one step to undo,
	// joined to the one before when typing goes on where it stopped (or writes
	// a byte's second digit) within two seconds. False when nothing was
	// written: not editing, not loaded, or the offset outside the file.
	Q_INVOKABLE bool overwrite(qint64 offset, const QByteArray& bytes, bool typing = false);
	// Overwrites several places as one step to undo (Replace all), each as
	// overwrite() does; the view hears of it once. `text` names the step, the
	// file's name added ("Replace 3 places in values.bin"). False when nothing
	// was written: not editing, not loaded, or no place inside the file.
	using Run = std::pair<qint64, QByteArray>;
	bool overwriteRuns(const std::vector<Run>& runs, const QString& text);
	// Writes the bytes as edited to localFile, through a temporary file so a
	// failure leaves the old copy whole; the text, table and codec are read
	// again from them. Empty when written, else why not. What another program
	// wrote there since is not replaced: otherOnDisk then.
	Q_INVOKABLE QString save();
	// The same after the answer to that: over what the last save() found there,
	// and nothing newer. May still change.
	Q_INVOKABLE QString saveOver();
	bool otherOnDisk() const noexcept { return !other_.isEmpty(); }
	// Writes the bytes as edited to another file; this copy keeps its edits.
	Q_INVOKABLE QString saveCopyAs(const QUrl& file);
	// localFile as a URL, for a file dialog's first choice.
	Q_INVOKABLE QUrl localUrl() const { return localFile_.isEmpty() ? QUrl{} : QUrl::fromLocalFile(localFile_); }
	// Drops the edits not saved: the bytes on disk again, nothing to undo.
	Q_INVOKABLE void discard();
	bool hasReference() const noexcept { return hasReference_; }
	QString referenceLabel() const { return referenceLabel_; }
	qint64 referenceDiffers() const noexcept { return referenceDiffers_; }
	bool referenceWritten() const noexcept { return referenceWritten_; }
	QDateTime referenceAt() const { return referenceAt_; }
	QDateTime savedAt() const { return savedAt_; }
	qint64 savedDiffers() const noexcept { return savedDiffers_; }
	bool deviceChanged() const noexcept { return deviceChanged_; }
	void setDeviceChanged(bool changed);
	QString fingerprint() const;
	QString referenceFingerprint() const;
	QString connectedFingerprint() const;
	// The fingerprint a descriptor's header gives - "TDS3", then the u64 at
	// byte 16, little-endian - as "0x" and 16 upper-case hex digits; empty
	// for bytes that do not begin as a descriptor.
	static QString descriptorFingerprint(const QByteArray& bytes);
	// Whether a byte of the working copy differs from the device's as read.
	bool differsFromReference(qint64 offset) const noexcept
	{
		return hasReference_ && offset >= 0 && offset < bytes_.size() &&
		       (offset >= reference_.size() || bytes_[offset] != reference_[offset]);
	}
	// The device's byte at offset as read, or -1 when it is not known.
	int referenceByte(qint64 offset) const noexcept
	{
		return hasReference_ && offset >= 0 && offset < reference_.size()
		           ? static_cast<unsigned char>(reference_[offset])
		           : -1;
	}
	// Restore the device's version: every byte the device's as read, as one
	// step to undo ("Restore the device's version in values.bin"), editing on
	// or off; saved like any edit. Empty when done; otherwise why not (not
	// known, another size, nothing differs).
	Q_INVOKABLE QString restoreReference();
	// Other bytes in the place of all of them, as one step to undo that text names; saved like any edit. For a host that has an earlier version of this
	// file. Empty when done; otherwise why not, the end of a sentence. May still change.
	QString takeBytes(const QByteArray& bytes, const QString& text);
	// Looks for the reference again - the device's bytes kept anew after this
	// copy was written to the device - without reading the copy again.
	Q_INVOKABLE void refreshReference();
	// Whether a byte differs from the copy on disk, for the hex view.
	bool isEdited(qint64 offset) const noexcept
	{
		return offset >= 0 && offset < bytes_.size() && offset < saved_.size() && bytes_[offset] != saved_[offset];
	}
	// Offers the bytes to the codecs again when the model waits for the
	// context (`needsDescriptor`), and takes the new model only when it no
	// longer waits or says something else (`connectedFingerprintGroups`) -
	// an open dialog in the view stays open otherwise. True when it took it.
	bool decodeAgainIfWaiting();
	// Valid UTF-8 with few control characters (tab, CR and LF excepted).
	static bool looksLikeText(const QByteArray& bytes);

Q_SIGNALS:
	void changed();
	void retiringChanged();
	void editChanged();
	// What the codecs' context offers has changed: the connected device.
	void contextChanged();
	// The bytes as edited were written to localFile.
	void saved();
	// Bytes are about to change in place: a view holding a copy lets it go,
	// so an edit does not copy the whole file.
	void aboutToEdit();
	void bytesEdited(qint64 offset, qint64 length);

private:
	friend class OpenFiles;
	bool retire();
	// The working copy replaced whole (Restore), its counts made again.
	void putWhole(const QByteArray& bytes);
	// A step of the history: the bytes as keyed parts ("*" the whole copy,
	// else an offset), put back by applyBytes.
	int recordBytes(const QString& text, QVariantMap before, QVariantMap after, const QString& mergeKey = {});
	UndoOutcome applyBytes(const QVariantMap& state, const QStringList& keys);
	// The reference for localFile, from the lookup, after a read.
	void findReference();
	void clearReference();
	// Bytes that differ between two copies, and their lengths' difference.
	static qint64 differing(const QByteArray& a, const QByteArray& b) noexcept;
	// Writes bytes at offset, the edited count kept: what an undo step does.
	void put(qint64 offset, const QByteArray& bytes);
	// The same for several places, announced once over the span they cover.
	void putRuns(const std::vector<Run>& runs);
	// The text, the table and the codec, from bytes_.
	void interpret();
	// No edits, nothing to undo: after a read.
	void resetEdits();
	// Offers the bytes to the codecs; the first that reads them wins.
	void decode();
	// The same, made and returned, nothing of this content changed.
	struct Decoded {
		std::unique_ptr<QObject> model;
		QString name, error;
		QUrl view;
	};
	Decoded decodeBytes() const;
	// Drops the decoded model later than the views that still show it.
	void forgetDecoded();

	QString localFile_, devicePath_, problem_, text_, figures_, codecName_, codecProblem_;
	const std::vector<FileCodec>* codecs_ = nullptr;
	const FileCodecContext* context_ = nullptr;
	const QHash<QString, QString>* problems_ = nullptr;
	const LiveFactory* liveFactory_ = nullptr;
	const ReferenceLookup* referenceLookup_ = nullptr;
	const ReadOnlyLookup* readOnlyLookup_ = nullptr;
	const ShownOnlyLookup* shownOnlyLookup_ = nullptr;
	const CalledLookup* calledLookup_ = nullptr;
	QByteArray reference_;
	QString referenceLabel_;
	bool hasReference_ = false, referenceWritten_ = false, deviceChanged_ = false;
	qint64 referenceDiffers_ = 0, savedDiffers_ = 0;
	QDateTime referenceAt_, savedAt_;
	QObject* decoded_ = nullptr; // a child of this
	QPointer<QObject> live_;    // a child of this, for devicePath_
	// Opened from disk as a copy of devicePath_, not read from the connected device.
	bool copyFromDisk_ = false;
	// Only OpenFiles::open sets it: a tab read from the device is never a copy.
	void setCopyFromDisk(bool copy) noexcept { copyFromDisk_ = copy; }
	bool retiring_ = false, retirementReady_ = false;
	QUrl codecView_;
	QByteArray bytes_;
	// The bytes as on disk: what an edit is told from, and Discard goes back to.
	QByteArray saved_;
	// The sum of what save() found there instead.
	QByteArray other_;
	QString write(bool over);
	qint64 edited_ = 0;
	bool editing_ = false;
	bool writing_ = false;
	UndoHistory history_;
	UndoFunctions target_;
	// The typing step on top of the history: its serial, the bytes it covers
	// [start, end), when it was last typed and the key it merges by.
	struct Typing {
		int serial = 0;
		qint64 start = 0, end = 0, at = 0;
		QString key;
	} typing_;
	quint64 typingRuns_ = 0;
	QDateTime readAt_;
	qreal progress_ = -1;
	bool loaded_ = false, loading_ = false, textual_ = false, tabular_ = false;
	FileHexModel hex_;
	FileTableModel table_;
	TextLinesModel lines_;
	TableRowsModel rows_;
};

// The files open in a viewer, one row each, for a host's tabs: name, device
// path, local file and the FileContent a FileViewer shows (role "content").
class OpenFiles final : public QAbstractListModel {
	Q_OBJECT
	Q_PROPERTY(int count READ count NOTIFY countChanged)
public:
	enum Role { NameRole = Qt::UserRole + 1, DevicePathRole, LocalFileRole, ContentRole, LoadingRole };
	using QAbstractListModel::QAbstractListModel;

	int count() const noexcept { return static_cast<int>(files_.size()); }
	// A codec every file opened from now on is offered to, after those before it.
	void addCodec(FileCodec codec);
	// What the codecs may ask for (a descriptor by fingerprint).
	void setContext(FileCodecContext context) { context_ = std::move(context); }
	// How the codec of that name says it could not read a file it took for
	// its own: a sentence with %1 for its reason and %2 for the view the file
	// is shown in instead ("Table", "Text", "Hex") - "This descriptor cannot be
	// read: %1. It is shown as %2." Without one: "Not a valid <name> file: <reason>".
	void setCodecProblem(const QString& codec, const QString& sentence) { problems_.insert(codec, sentence); }
	// How a device file is read live, for the views that show it so.
	void setLiveFactory(FileContent::LiveFactory factory) { liveFactory_ = std::move(factory); }
	// How a copy finds what it is compared against (DeviceBytes::lookup()).
	void setReferenceLookup(FileContent::ReferenceLookup lookup) { referenceLookup_ = std::move(lookup); }
	// Which device files are not edited here, and why (FileContent::readOnlyReason).
	void setReadOnlyLookup(FileContent::ReadOnlyLookup lookup) { readOnlyLookup_ = std::move(lookup); }
	// Which files of this computer are only looked at, and why. May still change.
	void setShownOnlyLookup(FileContent::ShownOnlyLookup lookup) { shownOnlyLookup_ = std::move(lookup); }
	// What a device's file is called in a sentence (FileContent::called). May still change.
	void setCalledLookup(FileContent::CalledLookup lookup) { calledLookup_ = std::move(lookup); }
	// Opens a local copy of devicePath (empty for a file from disk), or reads
	// it again when that copy is already open - not one with edits not saved;
	// returns its row, -1 where somebody closed it as he heard of it. One file has one row, however its place is written.
	Q_INVOKABLE int open(const QString& localFile, const QString& devicePath = {});
	// A tab for a device file whose copy is still being read into localFile:
	// made at once (or reused), in its reading state; returns its row. One
	// with edits not saved is left as it is: the host asks before reading it again.
	Q_INVOKABLE int reading(const QString& localFile, const QString& devicePath);
	// The content that shows localFile, or null.
	FileContent* contentFor(const QString& localFile) const;
	// What the context offers has changed (a device was admitted): every file
	// whose codec waited for it is read again.
	Q_INVOKABLE void contextChanged();
	Q_INVOKABLE void close(int row);
	// The row showing localFile, or -1.
	Q_INVOKABLE int rowOf(const QString& localFile) const;
	// The name of the codec that takes a device path by its place and name
	// alone - before any byte is read - the surest first; empty when none
	// does. For a file list's icons (DeviceFilesModel::setCodecLookup).
	Q_INVOKABLE QString codecForPath(const QString& devicePath) const;
	// The files with edits not saved, by name: a host asks before it quits.
	Q_INVOKABLE QStringList modifiedNames() const;
	// The same by their places, in the same order; and those alone saved or discarded, for a question that named them: others may
	// have edits by the time it is answered. UnsavedChangesDialog.askAll() does it. May still change.
	Q_INVOKABLE QStringList modifiedFiles() const;
	Q_INVOKABLE QString saveFiles(const QStringList& files);
	Q_INVOKABLE void discardFiles(const QStringList& files);
	// Saves every file with edits; empty when all were written, else the first reason.
	Q_INVOKABLE QString saveAll();
	Q_INVOKABLE void discardAll();

	int rowCount(const QModelIndex& parent = {}) const override;
	QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
	QHash<int, QByteArray> roleNames() const override;

Q_SIGNALS:
	void countChanged();
	// A file's edits were saved to its copy: the trees mark it again.
	void fileSaved(const QString& localFile);

private:
	// A new row with a new content that knows the codecs; returns the row.
	int append();

	std::vector<FileCodec> codecs_;
	FileCodecContext context_;
	QHash<QString, QString> problems_;
	FileContent::LiveFactory liveFactory_;
	FileContent::ReferenceLookup referenceLookup_;
	FileContent::ReadOnlyLookup readOnlyLookup_;
	FileContent::ShownOnlyLookup shownOnlyLookup_;
	FileContent::CalledLookup calledLookup_;
	std::vector<std::unique_ptr<FileContent>> files_;
};
} // namespace telemetry::ux
#endif
