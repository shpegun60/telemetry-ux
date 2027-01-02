// The Watchlist's source (UX-4d; doc/AC1H_API_DESIGN.md of the client, section
// 3): the watched values, their readings, polling, and writing a row. The
// Watchlist panel and its "+ Add a path" row read the device through this
// facet alone; a backend of anyone's own (a poller of a program's own, with no
// provider, session or protocol) derives from it and hands the panel
// `watch: myWatch`. Its optional abilities are sub-facets - `formats`,
// `limits`, `sets` - null where the backend offers none; the Device tree's
// watch boxes are members here that default to "no box". MIT.
//
// THE MINIMUM. A backend implements five members - rows, active, interval,
// setInterval, start, stop - and gets a list of its values with Start, Stop and
// the interval; no write box, no format, limits or sets menus, no boxes in the
// tree, no "+" row (canAdd false and addPaths refuse). The rest default to
// "not offered".
//
// THE CONTRACT OF `rows`
//
// `rows` is any QAbstractItemModel with one row per watched value: a
// QStandardItemModel with setItemRoleNames, a QML ListModel or a class of your
// own. The panel never reads it itself: it reads `shown` (below), which finds
// the roles by the names roleNames() gives, so a role a model does not name
// reads as its default. The model's own signals are the standard ones: a
// poll that reads a value is dataChanged on its roles; rows added or removed are
// rowsInserted / rowsRemoved; a replaced list is modelReset. A reading moves no
// row. A "source row" in this facet - write(row), hold(row), editPreview(row),
// removeRows(rows), the sub-facets' rows - is a row of this model.
//
// Required roles (the delegate declares them required):
//   name    QString  the value's path in the one grammar ("device/Config.Gain",
//                    "data/Samples[3]"; segments escaped with "\"). It names the
//                    row, groups the tree view and keys the Plot and the limits.
//   status  QString  "Ok" for a reading; "Pending", "Not read" or "NotRead" (not
//                    read yet), "Stale", "ReadError", or "Failed: <why>"; any other
//                    word is shown as it is, as a problem. "" reads as not read.
//   text    QString  the value as text; "" until read.
//
// Optional roles, with the default a missing one takes. Everything the panel can
// show or do beyond a list of values hangs on these:
//   writable            bool    false   the row takes a write (the editor, F2); with
//                                       WatchValues.canWrite
//   writeRefusal        QString ""      why this row cannot be written, in words
//   editorKind          QString "text"  "text", "bool" or "enum": how the cell edits
//   editorText          QString ""      the value as it is typed into the editor
//   editorChoices       list    []      an enum's or bool's choices, [{label, text}]
//   editorChoicesTruncated bool false   more choices than listed
//   writeScope          map     none    {field, others, kind} a member written by
//                                       writing its whole Field ("members", "elements", "values")
//   typeText            QString ""      the value's type ("f32", "enum Mode")
//   access              QString ""      "rw" or "r-": the Field's access, as a mark
//   unit                QString ""      the unit, after the value
//   sampleValue         number  NaN     the reading as a number, for limits, Min, Max, Mean
//   sampleExact         bool    false   sampleValue holds the value exactly
//   shownText           QString text    the value in the row's number format (formats)
//   roundedText         QString ""      shownText as it is drawn, with as many digits after the point
//                                       as the device says ("230.1" of 230.1234); "" where shownText
//                                       is. The tooltip has shownText, and so have Copy and every
//                                       sentence. May still change.
//   format              QString ""      the row's own format; "" follows the list's
//   valueWord, valueCode QString ""     a bool's or enum's word and its code, two tones
//   heldText, heldReason, heldKind QString ""  a text left in the row (a refused write, an
//                                       invalid text) with why and its kind
//   writeOutcome        int     0       how the row's last write ended, a Telemetry.Outcome number
//                                       (None 0, Done 1, Refused 3, Unknown 4, Differs 5); a Done
//                                       flashes the cell, a Differs marks the row, an Unknown with
//                                       writtenText shows it as not read back
//   writing             bool    false   a write of this row is on its way
//   writtenText         QString ""      the text the last write sent
//   writtenAt           double  0       when, ms since the epoch
//   changedAt           double  0       when the value last changed, ms since the epoch
//   pushed              int     0       0 polled, 1 pushed, 2 pushed but none for a while,
//                                       3 polled and also sent without a subscription
//   limitsHint, rangeBeyond (int), rangeStatus, rangeWords, rangeText   the device's declared
//                                       range, and a reading outside it ("" / 0 when none)
//   defaultShort, defaultWords, defaultText  QString ""  the device's default for the value
//   watchKey            quint64 row     the tree's order: rows sort by it (a Field's
//                                       order, then the value's place inside it); without it
//                                       the tree keeps the rows' order. Bit 52 marks a row
//                                       the device lacks.
//   leafStart           int     computed where the row's own step begins in `name`
//   member              QString ""      a value inside a Field: its place
//   pathTypes           list    []      the type of each step of the path, for the tree's
//                                       group, Field and member labels
//
// THE CONTRACT OF `shown`
//
// `shown` is what the panel's list or tree draws and what it asks to select,
// fold and sort: a QObject that is also a list model (the ListView's `model`) with
// the roles above plus its own - sourceRow, depth, branch, expanded, node
// ("value", "group", "struct", "array", "element"), leaves, nested, selected,
// parentLabel, heldBelow, changedBelow. The default is a WatchRows over `rows`,
// made by the base, and it is what a backend should use: it supplies all of this.
// A backend that returns its own object takes on the members of WatchRows the
// panel calls; each is probed, so one that is absent switches off only what it
// serves:
//   properties  tree (bool, writable: List | Tree), sorted (bool, writable), columns
//               (list of "minimum", "maximum", "mean", "age", writable), selectedCount,
//               count
//   invokables  select(row, toggle), selectRange(row, add), selectAll(), clearSelection(),
//               isSelected(row), anchorRow(), selectedRows(), selectedSourceRows(),
//               selectedLines(paths), allSourceRows(), sourceRows(row), lines(row, paths),
//               cells(sources), plotValues(row), reveal(sourceRow), revealPath(path),
//               setExpanded(row, open), setExpandedUnder(row, open), expandAll(),
//               collapseAll(), parentRow(row), branchSpan(row)
//   A `shown` without `select` has no selection, without `sorted` no sort, without
//   `tree` only the list.
#ifndef TELEMETRY_UX_WATCH_VALUES_HPP
#define TELEMETRY_UX_WATCH_VALUES_HPP
#pragma once
#include <Telemetry/UX/PanelFacet.hpp>
#include <Telemetry/UX/PathCompletion.hpp>
#include <Telemetry/UX/WatchFormats.hpp>
#include <Telemetry/UX/WatchLimits.hpp>
#include <Telemetry/UX/WatchSets.hpp>
#include <Telemetry/UX/Status.hpp>
#include <QtCore/QAbstractItemModel>
#include <QtCore/QModelIndex>
#include <QtCore/QPointer>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QVariantList>
#include <QtCore/QVariantMap>
#include <climits>

namespace telemetry::ux {

class WatchRows;

// The "+ Add a path" row completes paths through PathCompletionSource: the
// facet implements it with "nothing listed", so a backend that only adds paths
// gets a row that checks and adds what is typed, and one that knows its tree
// overrides the four members for a list.
class WatchValues : public PanelFacet, public PathCompletionSource {
	Q_OBJECT
	Q_INTERFACES(telemetry::ux::PathCompletionSource)
	QML_ELEMENT
	QML_UNCREATABLE("A backend provides it.")
	// The watched values; the contract is in this file's header.
	Q_PROPERTY(QAbstractItemModel* rows READ rows NOTIFY changed)
	// What the panel draws: a list or a tree over `rows`.
	Q_PROPERTY(QObject* shown READ shown NOTIFY changed)
	// Polling is on.
	Q_PROPERTY(bool active READ active NOTIFY changed)
	// How often a poll reads, in milliseconds; 0 reads continuously at low
	// priority where intervalMinimum is 0.
	Q_PROPERTY(int interval READ interval WRITE setInterval NOTIFY changed)
	// The smallest interval accepted.
	Q_PROPERTY(int intervalMinimum READ intervalMinimum NOTIFY changed)
	// The values watched; default: rows' count.
	Q_PROPERTY(int count READ count NOTIFY changed)
	// The most the list holds.
	Q_PROPERTY(int limit READ limit NOTIFY changed)
	// Some row is on this device; false when every row's path is one it lacks.
	Q_PROPERTY(bool readable READ readable NOTIFY changed)
	// A read is under way.
	Q_PROPERTY(bool pending READ pending NOTIFY changed)
	// One line for the polling's state ("Reading…" and the like); empty when none.
	Q_PROPERTY(QString status READ status NOTIFY changed)
	// How polling keeps pace with its interval: {cycles, polling, routine,
	// values, readMany, batch, fieldRead, again, lastCycleMs, medianCycleMs,
	// medianPeriodMs, achievedPeriodMs, intervalMs, skippedTicks, behind,
	// pushed, pushPeriodMs, sincePushMs, pushStale, pushRefused, unsolicited}.
	// Empty: no pace line.
	Q_PROPERTY(QVariantMap pace READ pace NOTIFY changed)
	// Values are read one by one; the choice between this and reading many at
	// once, where the backend offers both.
	Q_PROPERTY(bool individual READ individual WRITE setIndividual NOTIFY changed)
	Q_PROPERTY(bool requiresExplicitIndividual READ requiresExplicitIndividual NOTIFY changed)
	Q_PROPERTY(bool readManySupported READ readManySupported NOTIFY changed)
	// Device-pushed values: whether polling lets the device push what it can,
	// and whether the device attached pushes at all.
	Q_PROPERTY(bool pushAllowed READ pushAllowed WRITE setPushAllowed NOTIFY changed)
	Q_PROPERTY(bool pushOffered READ pushOffered NOTIFY changed)
	// Rows are added, removed and cleared between two reads while polling;
	// false: the list is locked while polling.
	Q_PROPERTY(bool changesWhilePolling READ changesWhilePolling NOTIFY changed)
	// A number that moves whenever a tree's box may show something else.
	Q_PROPERTY(int revision READ revision NOTIFY changed)
	// "Watch the selected Field" can be done now.
	Q_PROPERTY(bool canAdd READ canAdd NOTIFY changed)
	// The "+ Add a path" row is shown: checkPath() and addPaths() do something.
	// An addition to the design's signature (3.3), replacing the panel's probe of
	// the two functions: a default that refuses cannot say "not offered".
	Q_PROPERTY(bool canAddPaths READ canAddPaths NOTIFY changed)
	// The Device tree shows this backend's watch boxes (treeState() and the other
	// tree members answer); false: it shows none and the Watchlist's empty state
	// says "Select a Field in the Device tree, then choose Watch the selected
	// Field". Also an addition to 3.3, for the same reason.
	Q_PROPERTY(bool treeBoxes READ treeBoxes NOTIFY changed)
	// A row can be written now (the connection, the permission and no other
	// write on its way). False: no write box.
	Q_PROPERTY(bool canWrite READ canWrite NOTIFY changed)
	// A row's write is on its way.
	Q_PROPERTY(bool writing READ writing NOTIFY changed)
	// How the last row write ended: None before any and while it is on its way
	// (then `writing`), Done (read back as written), Differs (the device reads
	// back another value), Unknown (written, not read back or its reply lost),
	// Refused (not made, or refused by the device).
	Q_PROPERTY(telemetry::ux::states::Outcome writeOutcome READ writeOutcome NOTIFY changed)
	// The words for it, one line; empty before any.
	Q_PROPERTY(QString writeOutcomeText READ writeOutcomeText NOTIFY changed)
	// When the outcome came, ms since the epoch; 0 while a write runs and before
	// any. The panel flashes the time once per outcome.
	Q_PROPERTY(double writeOutcomeAt READ writeOutcomeAt NOTIFY changed)
	// Number formats; null: no formats.
	Q_PROPERTY(telemetry::ux::WatchFormats* formats READ formats CONSTANT)
	// Limits and ranges; null: none.
	Q_PROPERTY(telemetry::ux::WatchLimits* limits READ limits CONSTANT)
	// Parameter sets; null: none.
	Q_PROPERTY(telemetry::ux::WatchSets* sets READ sets CONSTANT)
public:
	explicit WatchValues(QObject* parent = nullptr) : PanelFacet(parent) {}

	// ---- the minimum ----
	virtual QAbstractItemModel* rows() const = 0;
	virtual bool active() const = 0;
	virtual int interval() const = 0;
	virtual void setInterval(int milliseconds) = 0;
	Q_INVOKABLE virtual void start() = 0;
	Q_INVOKABLE virtual void stop() = 0;

	// ---- defaults ----
	// A WatchRows over rows(), made once and kept; rebuilt over another rows().
	virtual QObject* shown() const;
	// Follows rows(): its rows coming, going or all replaced tell changed(), so a
	// model filled after the panel is open is seen (the count and readable below
	// depend on it). The connection is made the first time either is asked.
	virtual int count() const
	{
		follow();
		return rows() ? rows()->rowCount() : 0;
	}
	virtual int limit() const { return INT_MAX; }
	virtual bool readable() const { return count() > 0; }
	virtual bool pending() const { return false; }
	virtual QString status() const { return {}; }
	virtual QVariantMap pace() const { return {}; }
	virtual int intervalMinimum() const { return 1; }
	virtual bool individual() const { return false; }
	virtual void setIndividual(bool individual) { Q_UNUSED(individual) }
	virtual bool requiresExplicitIndividual() const { return false; }
	virtual bool readManySupported() const { return false; }
	virtual bool pushAllowed() const { return false; }
	virtual void setPushAllowed(bool allowed) { Q_UNUSED(allowed) }
	virtual bool pushOffered() const { return false; }
	virtual bool changesWhilePolling() const { return true; }
	virtual int revision() const { return 0; }

	// Reads every value once now, without polling; nothing by default.
	Q_INVOKABLE virtual void refresh() {}
	// Watches the selected Field of the Device tree; false by default.
	virtual bool canAdd() const { return false; }
	Q_INVOKABLE virtual bool addSelection() { return false; }
	virtual bool canAddPaths() const { return false; }
	virtual bool treeBoxes() const { return false; }
	// What a typed path would add, in words for the line under the "+" row:
	// {status: "adds", "watched", "missing", "error" or "empty", message,
	// adds, already, row (a watched value's row, or -1)}. A group adds every
	// value under it. Default: refused.
	Q_INVOKABLE virtual QVariantMap checkPath(const QString& text) const;
	// Adds what each line names - a path, or a line copied from the Watchlist
	// ("path = value") - as one step: {status: "ok", "capacity" or "refused",
	// added, already, missing: [paths], refused: [{path, reason}], message,
	// serial (the step, 0 when none)}. Default: refused.
	Q_INVOKABLE virtual QVariantMap addPaths(const QStringList& lines);
	// Stops watching the rows (source rows) as one step: {status: "ok" |
	// "refused", changed, message, serial}. Default: refused.
	Q_INVOKABLE virtual QVariantMap removeRows(const QVariantList& rows);
	// Every row out, as one step; nothing by default.
	Q_INVOKABLE virtual void clear() {}
	// The `name` of every row, in row order.
	Q_INVOKABLE virtual QStringList paths() const;
	// The row whose `name` is path, else -1.
	Q_INVOKABLE virtual int rowOf(const QString& path) const;

	// ---- writing a row ----
	virtual bool canWrite() const { return false; }
	virtual bool writing() const { return false; }
	virtual states::Outcome writeOutcome() const { return states::Outcome::None; }
	virtual QString writeOutcomeText() const { return {}; }
	virtual double writeOutcomeAt() const { return 0; }
	// Writes text to the row; true when it was sent. The outcome comes as
	// writeOutcome and writeFinished().
	Q_INVOKABLE virtual bool write(int row, const QString& text)
	{
		Q_UNUSED(row)
		Q_UNUSED(text)
		return false;
	}
	// Keeps a text that is no value in its row, with the reason, until a write of
	// the row succeeds or dropHeld(); false: the panel keeps it itself.
	Q_INVOKABLE virtual bool hold(int row, const QString& text, const QString& reason)
	{
		Q_UNUSED(row)
		Q_UNUSED(text)
		Q_UNUSED(reason)
		return false;
	}
	// Lets go of what the row holds - a text, or a doubtful write's mark; true
	// when there was one.
	Q_INVOKABLE virtual bool dropHeld(int row)
	{
		Q_UNUSED(row)
		return false;
	}
	// While a row's value is typed: {preview: "= 0x40000000", error: why it
	// can't be}; both empty when there is nothing to say. Default: {}.
	Q_INVOKABLE virtual QVariantMap editPreview(int row, const QString& text) const
	{
		Q_UNUSED(row)
		Q_UNUSED(text)
		return {};
	}
	// The text moved by the step the row's device declares, direction +1 or -1;
	// "" where it declares none.
	Q_INVOKABLE virtual QString editStep(int row, const QString& text, int direction) const
	{
		Q_UNUSED(row)
		Q_UNUSED(text)
		Q_UNUSED(direction)
		return {};
	}
	// A text about to be written, held to the device's range: the refusal in
	// words, or "" when the device takes it or declares none.
	Q_INVOKABLE virtual QString rangeRefusal(int row, const QString& text) const
	{
		Q_UNUSED(row)
		Q_UNUSED(text)
		return {};
	}

	// ---- the Device tree's watch boxes, over indexes of DeviceTree.endpoints ----
	// A row's box: -1 when nothing at or below it can be watched (no box),
	// else Qt::Unchecked, Qt::PartiallyChecked or Qt::Checked as an int.
	Q_INVOKABLE virtual int treeState(const QModelIndex& index) const
	{
		Q_UNUSED(index)
		return -1;
	}
	// Why a Field row's box is off while treeState is -1, in words; "" where
	// the box is on.
	Q_INVOKABLE virtual QString treeRefusal(const QModelIndex& index) const
	{
		Q_UNUSED(index)
		return {};
	}
	// What a row's box counts, for its words: {watched, total, kind}, kind
	// "members", "elements", "values" or "fields"; empty where there is no box.
	Q_INVOKABLE virtual QVariantMap treeTally(const QModelIndex& index) const
	{
		Q_UNUSED(index)
		return {};
	}
	// Whether "Add to Watchlist" applies to the row.
	Q_INVOKABLE virtual bool treeCandidate(const QModelIndex& index) const
	{
		Q_UNUSED(index)
		return false;
	}
	// Watches, or stops watching, every Field at or under each index, as one
	// step: {status: "ok", "refused", "invalid", "stale" or "capacity",
	// changed, unchanged, fields, room, adding, values, serial}. Default: refused.
	Q_INVOKABLE virtual QVariantMap setTreeWatched(const QVariantList& indexes, bool watched);
	// Adds every value at or under the indexes, as one step; {status, added,
	// already, message, serial}. Default: refused.
	Q_INVOKABLE virtual QVariantMap addTreeRows(const QVariantList& indexes);

	// ---- optional abilities ----
	virtual WatchFormats* formats() const { return nullptr; }
	virtual WatchLimits* limits() const { return nullptr; }
	virtual WatchSets* sets() const { return nullptr; }

	// ---- PathCompletionSource: nothing listed ----
	[[nodiscard]] QVector<Endpoint> completionEndpoints() const override { return {}; }
	[[nodiscard]] QVector<Member> completionMembers(const QString& typed, int limit) const override
	{
		Q_UNUSED(typed)
		Q_UNUSED(limit)
		return {};
	}
	[[nodiscard]] Note completionNote(int target, const QString& path, int category) const override
	{
		Q_UNUSED(target)
		Q_UNUSED(path)
		Q_UNUSED(category)
		return {};
	}
	// The Watchlist's target is checkPath(); others are refused.
	[[nodiscard]] QVariantMap completionCheck(int target, const QString& text) const override;

Q_SIGNALS:
	// A row write finished; confirmed when the device read it back as written.
	void writeFinished(bool confirmed);

protected:
	// {status: "refused", message: ""}.
	static QVariantMap refused();

private:
	void follow() const;
	mutable QPointer<WatchRows> shown_;
	mutable QPointer<QAbstractItemModel> followed_;
};

} // namespace telemetry::ux
#endif
