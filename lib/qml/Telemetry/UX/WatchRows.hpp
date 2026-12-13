/*
 * @file WatchRows.hpp
 * @brief The Watchlist's rows as they are shown: whole paths, or a tree grouped by path.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * A list model over any Watchlist model, for the ListView that draws it. In
 * the list a row is a source row, in the source's order or by path A-Z. In the
 * tree the rows are the nodes of the paths: a group, the Field, its struct
 * members and array elements, each value under the node it belongs to, in
 * descriptor order (by watch key) and only above something watched. The
 * tree's nodes fold by path, so a fold outlives the rows under it.
 *
 * A change of the source's rows changes only the rows it touches: the rows
 * shown before and after are compared by identity, the ones that went are
 * removed, the ones that stay and changed places are moved (the longest run
 * already in order stays put) and the new ones inserted, so a row being
 * edited keeps its delegate while the Watchlist changes around it. Only a
 * switch of view or a reset of the source resets the rows; a sort moves them. Reading
 * a value moves no row; the nodes it shows in are told once per event-loop
 * turn.
 *
 * The source's roles are found by name, so a QML ListModel works as the
 * Dynamic provider's model does; a role a source does not have reads as
 * nothing. Qt only.
 */
#ifndef TELEMETRY_UX_WATCH_ROWS_HPP
#define TELEMETRY_UX_WATCH_ROWS_HPP
#pragma once

#include <QtCore/QAbstractListModel>
#include <QtCore/QHash>
#include <QtCore/QPointer>
#include <QtCore/QSet>
#include <QtCore/QStringList>
#include <QtCore/QTimer>
#include <QtCore/QVector>
#include <QtQml/qqmlregistration.h>

namespace telemetry::ux {

// Not final: QML derives its own element from a creatable type.
class WatchRows : public QAbstractListModel {
	Q_OBJECT
	QML_ELEMENT
	// The Watchlist model it shows. A provider sets it once: the panel calls
	// the provider with sourceRow, which another source would not match.
	Q_PROPERTY(QAbstractItemModel* source READ source WRITE setSource NOTIFY sourceChanged)
	// false: one row per value, its whole path; true: grouped by path.
	Q_PROPERTY(bool tree READ tree WRITE setTree NOTIFY treeChanged)
	// The list by path A-Z (numbers in order: [9] before [10]); else as added.
	Q_PROPERTY(bool sorted READ sorted WRITE setSorted NOTIFY sortedChanged)
	// The paths of the tree's folded nodes.
	Q_PROPERTY(QStringList folded READ folded WRITE setFolded NOTIFY foldedChanged)
	// The optional columns shown after Value (S4-H), in their order:
	// "minimum", "maximum", "mean", "age"; any other name is dropped. How
	// the Watchlist is shown, as tree and sorted are: a host keeps it.
	Q_PROPERTY(QStringList columns READ columns WRITE setColumns NOTIFY columnsChanged)
	Q_PROPERTY(int count READ count NOTIFY countChanged)
	// The rows selected (WL-2c), nodes and values alike.
	Q_PROPERTY(int selectedCount READ selectedCount NOTIFY selectionChanged)

public:
	enum Role {
		// The source's roles, read by name.
		NameRole = Qt::UserRole + 1,
		StatusRole,
		TextRole,
		WritableRole,
		SampleValueRole,
		SampleExactRole,
		EditorTextRole,
		EditorKindRole,
		EditorChoicesRole,
		EditorChoicesTruncatedRole,
		TypeTextRole,
		AccessRole,
		LeafStartRole,
		WriteScopeRole,
		WriteRefusalRole,
		WatchKeyRole,
		MemberRole,
		ShownTextRole,  // the value in its row's format
		FormatRole,     // the row's own format, "" when it follows the Watchlist's
		// WL-9: a bool's or enum's word and code; a held text, its reason and
		// kind; the row's write and when; when its value last changed.
		ValueWordRole,
		ValueCodeRole,
		HeldTextRole,
		HeldReasonRole,
		HeldKindRole,
		WriteStateRole,
		WrittenTextRole,
		WrittenAtRole,
		ChangedAtRole,
		PushedRole,
		// VL-1: the device's unit, range and default (WatchlistModel's).
		UnitRole,
		LimitsHintRole,
		RangeBeyondRole,
		RangeStatusRole,
		RangeWordsRole,
		RangeTextRole,
		DefaultShortRole,
		DefaultWordsRole,
		DefaultTextRole,
		// This model's own.
		SourceRowRole,  // the source row, -1 for a node above values
		DepthRole,      // 0 in the list; the tree's depth
		BranchRole,     // a node with rows under it
		ExpandedRole,   // a branch shown open
		NodeRole,       // "value", "group", "struct", "array", "element"
		LeavesRole,     // the values at and under the row
		NestedRole,     // in the tree, a row inside a Field (its member or element)
		SelectedRole,   // the row is in the selection
		ParentLabelRole, // in the tree, what a nested row belongs to: "Config",
		                 // "Phase[2]" (an element by its array), "" elsewhere
		// On a folded node (WL-9 C4, E5): the held texts under it in words
		// ("Gain: the device refused 345"), and when each value under it last
		// changed (its changedAt, the ones not 0).
		HeldBelowRole,
		ChangedBelowRole
	};
	Q_ENUM(Role)

	explicit WatchRows(QObject* parent = nullptr);
	~WatchRows() override;

	QAbstractItemModel* source() const { return source_; }
	void setSource(QAbstractItemModel* source);
	bool tree() const noexcept { return tree_; }
	void setTree(bool tree);
	bool sorted() const noexcept { return sorted_; }
	void setSorted(bool sorted);
	QStringList folded() const;
	void setFolded(const QStringList& paths);
	QStringList columns() const { return columns_; }
	void setColumns(const QStringList& columns);
	// Every optional column, in its order.
	static QStringList knownColumns();
	int count() const noexcept { return static_cast<int>(shape_.rows.size()); }

	// Folds or opens the branch at row; false when row is not a branch.
	Q_INVOKABLE bool setExpanded(int row, bool expanded);
	Q_INVOKABLE void expandAll();
	Q_INVOKABLE void collapseAll();
	// Opens or folds the branch at row and every branch under it - the
	// keys "*" and "-" (NT-1); false when row is not a branch.
	Q_INVOKABLE bool setExpandedUnder(int row, bool expanded);
	// The row of the node above row, or -1 at the top.
	Q_INVOKABLE int parentRow(int row) const;
	// The current branch of the tree for its indent guide (the kinds design,
	// E): row itself when it is an open branch, else its parent; {level: its
	// depth, from: the first row under it, to: the last}. level -1: none.
	Q_INVOKABLE QVariantMap branchSpan(int row) const;
	// The row showing source row sourceRow, opening the nodes above it; -1
	// when the source has no such row.
	Q_INVOKABLE int reveal(int sourceRow);
	// The row of path ("device.Config" names a node, "device.Config.Gain" a
	// value), opening the nodes above it; -1 when nothing has that path.
	Q_INVOKABLE int revealPath(const QString& path);
	// The source rows at and under row, in the order shown.
	Q_INVOKABLE QVariantList sourceRows(int row) const;
	// What a copy of row takes, one line per value at and under it in the
	// order shown: "path = value" as the row shows it (a value not read yet
	// gives its path alone), or with paths only the paths.
	Q_INVOKABLE QString lines(int row, bool paths) const;

	// The selection (WL-2c): rows kept by path, so it outlives readings, rows
	// added or removed around it, a switch of view or sort and a reconnect. A
	// row that goes - removed, or hidden by a fold - leaves it; a fold that
	// would leave nothing selected selects the folded node. In the list a
	// node of the tree is its values; going to the tree opens the nodes above
	// what is selected. The anchor is where a range starts.
	int selectedCount() const noexcept { return static_cast<int>(selected_.size()); }
	Q_INVOKABLE bool isSelected(int row) const;
	// row alone, or (toggle) row in or out; either way the anchor.
	Q_INVOKABLE void select(int row, bool toggle = false);
	// The rows from the anchor to row in the order shown, alone or (add)
	// with what is selected; the anchor stays. Without an anchor shown, row
	// becomes it.
	Q_INVOKABLE void selectRange(int row, bool add = false);
	Q_INVOKABLE void selectAll();
	Q_INVOKABLE void clearSelection();
	// The row of the anchor, -1 when it is not shown.
	Q_INVOKABLE int anchorRow() const;
	// The selected rows, in the order shown.
	Q_INVOKABLE QVariantList selectedRows() const;
	// The source rows at and under the selected rows, each once, in the order
	// shown: what Delete, Copy and a format act on.
	Q_INVOKABLE QVariantList selectedSourceRows() const;
	// lines() over the selection, each value once.
	Q_INVOKABLE QString selectedLines(bool paths) const;
	// Every source row in the order shown, those under a folded node too.
	Q_INVOKABLE QVariantList allSourceRows() const;
	// What a table takes of source rows (S3-D), in the order given: {path,
	// value (as the row shows it), type, access, status (the source's
	// word), sampleValue}.
	Q_INVOKABLE QVariantList cells(const QVariantList& sources) const;
	// What the Plot (LP-1) is given for row: the values at and under it, or
	// the selection's when row is in it, each once and in the order shown,
	// as {path, number}. number is false for a value of no number type read as
	// something the Plot cannot draw (text, bytes), and true for a bool, an
	// enum, a number type or a value not read yet.
	Q_INVOKABLE QVariantList plotValues(int row) const;

	// Holds the rows back while one call changes many source rows - a
	// scattered removal comes as a signal for every run of rows - and brings
	// them up to date once, at the last end, then tells every role of every
	// row. In between the rows tell nothing and answer nothing (no source
	// rows, no selection, -1), whatever a provider says meanwhile. Nested
	// pairs count. (WL-2c)
	void beginChanges() noexcept { ++held_; }
	void endChanges();
	// One pair around a scope.
	class Changes {
	public:
		explicit Changes(WatchRows& rows) : rows_(rows) { rows_.beginChanges(); }
		~Changes() { rows_.endChanges(); }
		Changes(const Changes&) = delete;
		Changes& operator=(const Changes&) = delete;

	private:
		WatchRows& rows_;
	};

	int rowCount(const QModelIndex& parent = {}) const override;
	QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
	QHash<int, QByteArray> roleNames() const override;

	// A path's steps as the tree shows them (PathGrammar.hpp):
	// "metrology/harmonics/Calib.Phase[2].Offset" is metrology, harmonics,
	// Calib, Phase, [2], Offset, the first two groups (a "/" follows them); a
	// backslash keeps the character after it in its step. Each step is its
	// [start, end).
	struct Step {
		int start = 0;
		int end = 0;
		bool group = false;
	};
	static QVector<Step> steps(const QString& path);
	// Path order for people: case-insensitive, numbers by value.
	static bool pathLess(const QString& a, const QString& b);

Q_SIGNALS:
	void sourceChanged();
	void treeChanged();
	void sortedChanged();
	void foldedChanged();
	void columnsChanged();
	void countChanged();
	void selectionChanged();

private:
	struct Node {
		QString path;
		int labelStart = 0;  // where the node's own step starts in path
		int parent = -1;     // node
		int depth = 0;
		int source = -1;     // the source row of a value; -1 above values
		int leaves = 0;      // values at and under the node
		quint64 order = 0;   // the smallest order at and under the node
		// A group, not a Field or a value inside one; and the node's place
		// among its path's steps below the groups (the Field 0), for its type.
		bool group = false;
		int typeLevel = 0;
		QVector<int> children;
		QString identity;
	};
	struct Shape {
		QVector<Node> nodes;
		QVector<int> rows;        // nodes, in the order shown
		QVector<int> nodeOfSource;
	};
	Shape build() const;
	// A group whose only child is a group shares one row with it, as a file
	// browser's compact folders do (the review's 14.3); split again when a
	// second child comes.
	static void joinChains(Shape& shape);
	void walk(const Shape& shape, int node, QVector<int>& rows) const;
	// Brings the shown rows to the source's present shape, row by row. A
	// change asked for while it is under way is made right after it.
	void refresh();
	void apply(Shape next);
	// Puts the rows that stay (their new places in `to`) in order with the
	// fewest moves.
	void place(QVector<int>& to);
	void reset();
	void findRoles();
	void sourceDataChanged(const QModelIndex& topLeft, const QModelIndex& bottomRight, const QList<int>& roles);
	void sourceRowsInserted(const QModelIndex& parent, int first, int last);
	void tellParents();
	QVariant sourceData(int sourceRow, Role role) const;
	QVariant nodeData(const Node& node, Role role) const;
	QString summary(const Node& node) const;
	QString heldBelow(const Node& node) const;
	QVariantList changedBelow(const Node& node) const;
	int firstLeaf(const Node& node) const;
	void unfoldAbove(const QString& path);
	void setCount(int before);
	void dropSource();
	// The selection made next: the rows whose state flips are told, in runs.
	void setSelection(QSet<QString> next, const QString& anchor);
	// What is selected and no longer shown leaves the selection.
	void pruneSelection();
	// The selected values as identities, a node by the values under it: what
	// a switch of view keeps.
	QSet<QString> selectedValues() const;
	// The identities of the values at and under node.
	void valuesUnder(const Shape& shape, int node, QSet<QString>& out) const;
	// "path = value" lines, or the paths, of the source rows given.
	QString linesOf(const QVariantList& sources, bool paths) const;
	// Whether the node's own step is an element, "[3]".
	static bool element(const Node& node);
	// What a nested row belongs to, for a screen reader: its parent's own
	// step, an element with the array's name before it.
	QString parentLabel(const Node& node) const;

	QPointer<QAbstractItemModel> source_;
	QVector<QMetaObject::Connection> connections_;
	QHash<int, int> sourceRole_;  // this model's role -> the source's
	QHash<int, int> ownRole_;     // the source's role -> this model's
	int pathTypesRole_ = -1;
	// The last roles a reading came with, translated: a poll repeats them.
	QList<int> lastSource_, lastOwn_;
	bool lastTexts_ = false, lastOutcome_ = false, lastFormat_ = false, lastMarks_ = false;
	bool refreshing_ = false, again_ = false;
	int held_ = 0;                          // beginChanges without their end
	bool heldRows_ = false, heldData_ = false, heldFolds_ = false;  // what came while held
	bool selectionMoved_ = false;  // pruned in a refresh, told after it
	// Neither refreshing nor held: the rows are what the source holds.
	bool settled() const noexcept { return !refreshing_ && held_ == 0; }
	// Going to the tree opens the nodes above at most this many selected
	// values; a selection of more (Ctrl+A) keeps the folds.
	static constexpr int unfoldForSelection = 64;
	bool tree_ = false;
	bool sorted_ = false;
	QStringList columns_;
	QSet<QString> folded_;
	Shape shape_;
	QVector<int> rowOfNode_;
	QVector<QString> identities_;  // of the rows shown
	QSet<QString> selected_;       // identities of the selected rows, all shown
	QString anchor_;               // identity where a range starts
	QSet<int> dirtyParents_;       // nodes whose summary or status moved
	QTimer tell_;
};

} // namespace telemetry::ux
#endif
