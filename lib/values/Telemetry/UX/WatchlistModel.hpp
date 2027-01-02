/*
 * @file WatchlistModel.hpp
 * @brief Qt-owned, bounded scalar watch rows.
 * @author Ruslan Kovtun (shpegun60), codexAi
 * SPDX-License-Identifier: MIT
 */
#ifndef TELEMETRY_UX_WATCHLIST_MODEL_HPP
#define TELEMETRY_UX_WATCHLIST_MODEL_HPP
#pragma once

#include "WorkbenchTypes.hpp"
#include <Telemetry/UX/SameDevice.hpp>
#include <Telemetry/UX/Status.hpp>
#include <Telemetry/UX/WatchSample.hpp>
#include <Telemetry/UX/WatchFrame.hpp>
#include <Telemetry/UX/WatchKey.hpp>
#include "WatchFormat.hpp"
#include <telemetry/runtime/DynamicValueView.hpp>
#include <QtCore/QAbstractListModel>
#include <QtCore/QSet>
#include <QtCore/QVector>
#include <limits>
#include <functional>
#include <utility>

namespace telemetry::ux {
namespace detail { class ScalarEditorMetadata; }

// What a Watchlist row watches and how it reads. A whole Field leaves member
// empty and type 0 (its Field's type is used); a value inside a struct or
// array Field names itself by member ("Gain", "[3]", "Phase[2].Offset") and
// carries the value's own type.
struct WatchEntry {
	WatchKey key = 0;
	QString name;   // the row's path: "device.Config.Gain"
	QString member;
	TypeId type = 0;
	// A value's write covers its whole Field: the Field's own name
	// ("Config"), how many other values it holds, and what they are.
	QString scope;
	quint32 others = 0;
	enum class Kind : quint8 { Members, Elements, Values } kind = Kind::Members;
	// The type each step inside the Field leads to, the value's own last;
	// empty for a whole Field. The tree's nodes take their types from it.
	QVector<TypeId> steps;

	// An entry for key; its write scope is the Watchlist's to fill in.
	static WatchEntry of(WatchKey key, QString name, QString member = {}, TypeId type = 0)
	{
		WatchEntry entry;
		entry.key = key;
		entry.name = std::move(name);
		entry.member = std::move(member);
		entry.type = type;
		return entry;
	}
};

class WatchlistModel final : public QAbstractListModel {
	Q_OBJECT
public:
	enum Role {
		EndpointIdRole = Qt::UserRole + 1,
		NameRole,
		StatusRole,
		TextRole,
		SampleValueRole, // double of the last Ok reading when exact, else no value
		SampleExactRole, // whether that reading is a finite number a double holds exactly
		WritableRole,    // the Field can be written from its row
		EditorTextRole,  // canonical typed value; never reconstructed from a double/display text
		EditorKindRole,
		EditorChoicesRole,
		EditorChoicesTruncatedRole,
		TypeTextRole,
		CategoricalRole, // Boolean/enum observations use step presentation
		WatchKeyRole,    // qulonglong WatchKey: the Field id, or a value inside it
		MemberRole,      // the value's member text; empty for a whole Field
		// A value's write: {field: "Config", others: 20, kind: "members" |
		// "elements" | "values"}; empty for a whole Field, and for a value
		// that is its Field's only one.
		WriteScopeRole,
		// Why the row is not written from the Watchlist, in words; empty when
		// it is writable or there is nothing to say.
		WriteRefusalRole,
		// Where the name's last segment starts: "device.Config." is drawn
		// muted before "Gain", "data.Samples" before "[3]".
		LeafStartRole,
		// The row's access as the row family marks it: "rw" or "r-".
		AccessRole,
		// The type of each step of the path below its group, as words: the
		// Field's first, the value's last ({"struct (3)", "u16[64]", "u16"}).
		PathTypesRole,
		// The value in the row's format (its own, else the Watchlist's):
		// "High", "2" or "0x02". text keeps its fixed form for recording.
		ShownTextRole,
		// The row's own format, "original", "dec" or "hex"; "" when it
		// follows the Watchlist's.
		FormatRole,
		// A bool's or an enum's word and its code in the row's format
		// ("Idle", "2" or "0x02", WL-9 B2); a number's word and code are "".
		ValueWordRole,
		ValueCodeRole,
		// A text kept in the row (WL-9 C4): one the device refused, or one
		// that is no value left by Tab or a click; its reason in words
		// ("Refused: the device does not take this value"); and its kind,
		// "refused" or "invalid". "" for a row holding none.
		HeldTextRole,
		HeldReasonRole,
		HeldKindRole,
		// The row's last write (WL-9 C5): writing while it runs; then its
		// writeOutcome, a Telemetry.Outcome: Done (read back as written),
		// Differs (read back otherwise) or Unknown (not read back, or the
		// reply lost); None for no write, or one still running or refused
		// (the row's held text says so). writtenText is what was written, in
		// the row's format; writtenAt when (ms since the epoch).
		WriteOutcomeRole,
		WritingRole,
		WrittenTextRole,
		WrittenAtRole,
		// When the row's bits last changed between two readings, in ms since
		// the epoch (WL-9 E5); 0 when they have not. Never for the first
		// reading after forgetChanges() or for the change a write caused.
		ChangedAtRole,
		// How the row's value comes (SUB-1): 0 polled, 1 pushed by the device,
		// 2 pushed but no push has come for three periods (stale), 3 polled
		// and also sent by the device without a subscription (SUB-2).
		PushedRole,
		// The device's declarations for the row's value (VL-1, setLimits):
		// its unit, the hint "Range 0 to 10 V/V · default 1", where the value
		// read falls against the range (-1 below, 0 within, 1 above, 2
		// outside: NaN), the Status word for it ("Above range") and the
		// sentence ("Above the device's range, 0 to 10 V/V").
		UnitRole,
		LimitsHintRole,
		RangeBeyondRole,
		RangeStatusRole,
		RangeWordsRole,
		// The Range and Default columns: "0 to 10" and the default's words
		// without the unit beside the value; the default in words with its
		// unit for a menu ("1 V/V"), and as an editor takes it ("1").
		RangeTextRole,
		DefaultShortRole,
		DefaultWordsRole,
		DefaultTextRole,
		// shownText as it is drawn, with as many digits after the point as the
		// device says: "230.1" of 230.1234. "" where shownText is: the device
		// says nothing of it, a number format was chosen for the row or for all,
		// the rounding would hide that the value is outside its range, or the
		// device reads back otherwise than was written. May still change.
		RoundedTextRole
	};
	Q_ENUM(Role)
	static constexpr int maxRows = watchlistRowLimit;
	explicit WatchlistModel(QObject* parent = nullptr);
	~WatchlistModel() override;
	// Metadata is copied before the first reading. No descriptor borrow remains.
	void setSchemaMetadata(const telemetry::runtime::RuntimeSchema& schema);
	// Where the rows' range, unit and default come from (VL-1): the current
	// schema when asked; an invalid one gives none. Each row's name is its
	// path ("device/Config.Gain").
	void setLimits(std::function<telemetry::runtime::RuntimeSchema()> schema);
	// A value about to be written to a row, as decimal text, held to the
	// device's range: the refusal, or empty when the device takes it.
	[[nodiscard]] QString limitsRefusal(int row, const QString& text) const;
	// A row's decimal text moved by the step the device declares (VL-2), held
	// to its range; empty where it declares none.
	[[nodiscard]] QString limitsStepped(int row, const QString& text, int direction) const;
	// The device's default of a row's value as an editor takes it; empty
	// where none is declared.
	[[nodiscard]] QString defaultText(int row) const;
	void bind(const Workbench& owner) noexcept;
	void bind(std::function<bool()> current);
	// Asked once per row as it is added: whether the row accepts writes, and
	// why not in words.
	void setWritable(std::function<bool(WatchKey)> writable);
	void setWriteRefusal(std::function<QString(WatchKey)> refusal);
	bool add(quint32 id, QString name);
	bool add(const WatchEntry& entry);
	bool addMany(const QVector<QPair<quint32, QString>>& entries);
	// All or nothing: false, and nothing added, on an empty name, a key held
	// or repeated, or too little room.
	bool addMany(const QVector<WatchEntry>& entries);
	bool remove(int row);
	void clear();
	// A row taken out by removeIds, to be put back by restore.
	struct Removed {
		int row = 0;
		WatchEntry entry;
	};
	// Removes every row whose key is in keys, one removal per run of
	// neighbouring rows so persistent indexes follow; the rows in their order.
	QVector<Removed> removeIds(const QSet<WatchKey>& keys);
	// Puts rows back where removeIds took them from, in its order; false, and
	// nothing changed, when that no longer fits (a key already held, no room).
	bool restore(const QVector<Removed>& rows);
	// The Watchlist's number format, and a row's own (none follows it).
	void setFormat(WatchNumberFormat format);
	[[nodiscard]] WatchNumberFormat format() const noexcept { return format_; }
	bool setRowFormat(int row, std::optional<WatchNumberFormat> format);
	// The formats rows have of their own, by path. Kept for a path while it is
	// not watched, so a value added again (or after a reconnect, or from a
	// saved project) comes back in its format.
	[[nodiscard]] QHash<QString, WatchNumberFormat> pathFormats() const { return pathFormats_; }
	// false, and nothing changed, for more than formatLimit paths.
	bool setPathFormats(QHash<QString, WatchNumberFormat> formats);
	static constexpr int formatLimit = 4 * maxRows;
	static_assert(formatLimit > maxRows, "the watched rows' own formats always fit");
	[[nodiscard]] std::optional<WatchNumberFormat> rowFormat(int row) const;
	// The type of the row's last reading; invalid before its first.
	[[nodiscard]] WatchValueType valueType(int row) const;
	// The row's last reading as it is shown, in its format: "Idle (2)".
	[[nodiscard]] QString shownText(int row) const;
	// The row's last reading as a write takes it, in no number format:
	// "1.5", "-2", "true"; "" when it has no value read (S6-A).
	[[nodiscard]] QString writableText(int row) const;
	// What a typed text writes, in the row's format: "2" for "2.0" in an f32
	// row, "Idle (0x02)" for "2" in an enum row shown in hex; text itself when
	// it is no value of the row's type.
	[[nodiscard]] QString shownFor(int row, const QString& text) const;
	// A text kept in its row (WL-9 C4): the device refused it ("refused"), or
	// it is no value ("invalid"). It outlives the row's delegates, a fold, a
	// view or format switch and a reconnect to the same device (whose: the one it
	// was typed for). A new one replaces it.
	bool setHeld(int row, const QString& text, const QString& reason, const QString& kind,
	             const DeviceSaid& whose = {});
	// As before 1.10: device, the binding's fingerprint alone.
	bool setHeld(int row, const QString& text, const QString& reason, const QString& kind,
	             const QString& device);
	bool dropHeld(int row);
	// Drops what is held for another device than now, and tells what that was.
	struct Left {
		QString path, text;
		DeviceSaid whose;
	};
	QVector<Left> dropHeldExcept(const DeviceSaid& now);
	// As before 1.10: what is held for another description than device goes.
	void dropHeldExcept(const QString& device);
	// Whose a text is that was typed before its device had said which one it is.
	void nameHeld(const DeviceSaid& whose);
	// Another reason under everything held.
	void doubtHeld(const QString& reason);
	[[nodiscard]] QString heldText(int row) const;
	// The row's write (WL-9 C5): writing with the text written, then its
	// outcome (None with writing false clears it). A running write's change is
	// the user's, never marked as the device's.
	bool setWriteOutcome(int row, Outcome outcome, bool writing = false, const QString& written = {});
	// The next reading of every row is compared with none (a Start): it marks
	// no change.
	void forgetChanges();
	// The rows whose whole Field the device pushes (SUB-1): marked 1, or 2
	// while its pushes have stopped coming; every other row 0.
	void setPushed(const QSet<quint32>& fields, bool stale);
	// The rows whose whole Field the device sends without a subscription
	// (SUB-2): marked 3 while setPushed leaves them 0; every other row loses
	// that mark.
	void setUnsolicited(const QSet<quint32>& fields);
	// Rows for paths a device does not have, or not yet (WL-4c). A row whose
	// key is watch_key::unresolved keeps its path and its last value; it is
	// never read, written or recorded.
	// Every row loses its device (a disconnect, another device): unresolved
	// keys from next on, values kept and stale. Returns the next number.
	quint64 unbindAll(quint64 next);
	// row's path found on this device: the values it names, in place (several
	// for a struct typed whole); none removes the row (watched already).
	// path guards against a row that moved meanwhile: the row must still be it.
	bool rebindRow(int row, const QString& path, const QVector<WatchEntry>& entries);
	// row's path is not on this device: it says so ("Missing"); with a reason,
	// the path is on it but names nothing to watch ("Unwatchable", the reason
	// its refusal).
	bool markMissing(int row, const QString& path, const QString& reason = {});
	// No device holds the row: a disconnect's kept row or a path it lacks.
	[[nodiscard]] bool isUnbound(int row) const;
	// Some row is bound to the device attached.
	[[nodiscard]] bool hasBound() const;
	// Moves whenever the set of Fields held changes.
	[[nodiscard]] quint64 membership() const noexcept;
	// Marks the rows that show a value stale: all of them, or only those of the
	// Fields in only. A row that was never read has no value to go stale.
	// With failed set (a read that failed as a whole), a row that never showed a
	// value says so as a read error instead of looking unpolled.
	void invalidateValues(const QSet<quint32>* only = nullptr, bool failed = false);
	// The sample is required: a reading published without its typed number would
	// be shown but never plotted. Pass sampleOf() of the value formatted as text.
	bool setResult(int row, QString status, QString text, WatchSample sample,
	               WatchValueBits value = {});
	// The row's Field id; 0 past the end.
	[[nodiscard]] quint32 id(int row) const noexcept;
	[[nodiscard]] WatchKey key(int row) const noexcept;
	[[nodiscard]] QString member(int row) const;
	// The row holding key, or -1.
	[[nodiscard]] int rowOf(WatchKey key) const;
	// The row named path, or -1: Problems' Go to (VL-3 V1).
	[[nodiscard]] int rowOfName(const QString& path) const;
	// The rows whose reading is outside its device's own range, by name,
	// in row order (VL-3 V1).
	[[nodiscard]] QStringList rangeBeyondNames() const;
	[[nodiscard]] int count() const noexcept;
	[[nodiscard]] bool changing() const noexcept;
	QModelIndex index(int row, int column, const QModelIndex& parent = {}) const override;
	int rowCount(const QModelIndex& parent = {}) const override;
	QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
	QHash<int, QByteArray> roleNames() const override;
	// Convert while the borrowed view is current; the returned text owns all
	// digits. NaN payloads and signed zero retain their exact hexadecimal bits.
	[[nodiscard]] static QString formatValue(const telemetry::runtime::DynamicValueView& value);
	// The same value as a number for plotting, from the typed view, never from text.
	[[nodiscard]] static WatchSample sampleOf(const telemetry::runtime::DynamicValueView& value);

Q_SIGNALS:
	// A row kept its place but took another key: unbindAll gave it an unresolved one when its
	// device went. Whoever holds a row by its key (a write in flight) follows it with this.
	void rowKeyChanged(WatchKey from, WatchKey to);

private:
	struct Row {
		WatchKey key = 0;
		quintptr token = 0;
		QString name, member, status, text, scope, refusal;
		// The Type column as the device last gave it (an enum's name, which the
		// descriptor gave): what an unbound row keeps, since nothing of the
		// descriptor stays.
		QString typeLabel;
		// And its last value as it was drawn.
		QString rounded;
		TypeId type = 0;
		quint32 others = 0;
		WatchEntry::Kind kind = WatchEntry::Kind::Members;
		QVector<TypeId> steps;
		std::optional<WatchNumberFormat> format;
		WatchSample sample;
		bool writable = false;
		WatchValueBits value{};
		// WL-9: a held text, the row's write and its change mark.
		QString heldText, heldReason, heldKind;
		DeviceSaid heldFor;
		QString writtenText;
		Outcome writeOutcome = Outcome::None;
		bool writing = false;
		qint64 writtenAt = 0, changedAt = 0;
		quint8 pushed = 0;      // PushedRole
		bool unsolicited = false; // PushedRole 3 while pushed is 0
		bool compared = false;  // a reading before the next to compare it with
		bool ownChange = false; // the next change is the user's write
	};
	// The row's value in its format, word and code apart.
	watch_format::Parts partsOf(const Row& row) const;
	[[nodiscard]] QString roundedOf(const Row& row) const;
	Row makeRow(const WatchEntry& entry);
	bool insertable(const QVector<WatchEntry>& entries) const;

	std::unique_ptr<detail::ScalarEditorMetadata> metadata_;
	// The device's limits by row name, read from the schema when first asked.
	struct Limits;
	std::unique_ptr<Limits> limits_;
	QVector<Row> rows_;
	int count_ = 0;
	quintptr nextToken_ = 1;
	bool changing_ = false;
	const Workbench* owner_ = nullptr;
	std::function<bool()> current_;
	std::function<bool(WatchKey)> writable_;
	std::function<QString(WatchKey)> refusal_;
	mutable QHash<WatchKey, int> rowOf_;
	mutable quint64 rowOfMembership_ = ~quint64{0};
	std::uint32_t session_ = 0;
	std::uint64_t admission_ = 0;
	WatchNumberFormat format_ = WatchNumberFormat::Original;
	QHash<QString, WatchNumberFormat> pathFormats_;
	// When each path's format was last set: past formatLimit, the paths not
	// watched now give way, the longest unset first.
	QHash<QString, quint64> pathStamps_;
	quint64 stamp_ = 0;
	quint64 membership_ = 0;
};
} // namespace telemetry::ux
#endif
