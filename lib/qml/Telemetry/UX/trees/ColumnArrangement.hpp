/*
 * @file ColumnArrangement.hpp
 * @brief A panel's columns as its user arranged them (CO-1): order, widths, shown and hidden.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * The client's design, doc/COLUMNS_IN_EVERY_VIEW.md. A panel declares its
 * columns once - id, title, kind, anchor, whether the user may hide it - and
 * keeps its own automatic width rules; the layout only holds what the user
 * changed: the order, the width of each column the user sized (in body ems,
 * so zoom keeps the proportion), the columns the user showed and hid. A
 * column nobody touched stays automatic, so a panel nobody touched looks as
 * it did. ColumnHeader.qml draws the header row from it and takes the
 * gestures.
 *
 * Kept by key in ColumnStore, which the host saves in its workspace and
 * gives back at start; Reset is a step of the store's undo history (the
 * workspace's), when the host gives one. Anchored columns ("start": a tree's
 * Name, a swatch; "end": a row's remove) keep their place and cannot be
 * hidden.
 */
#ifndef TELEMETRY_UX_COLUMN_ARRANGEMENT_HPP
#define TELEMETRY_UX_COLUMN_ARRANGEMENT_HPP
#pragma once

#include <Telemetry/UX/UndoHistory.hpp>
#include <Telemetry/UX/UndoStep.hpp>
#include <QtCore/QHash>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QSet>
#include <QtCore/QStringList>
#include <QtCore/QVariant>
#include <QtQml/qqmlregistration.h>

QT_BEGIN_NAMESPACE
class QQmlEngine;
class QJSEngine;
QT_END_NAMESPACE

namespace telemetry::ux {
// Every panel's column layout by key, for the host to keep in its workspace
// (CO-1). It holds a map and nothing else: the host reads `layouts` when it
// saves and sets it at start, before the panels are made. One instance for
// C++ and QML.
// Public methods:
// - instance(): The store every layout and the host share.
// - layout(): One key's state; empty for none.
// - setLayout(): Keep one key's state; an empty one forgets the key.
class ColumnStore : public QObject {
	Q_OBJECT
	QML_ELEMENT
	QML_SINGLETON
	Q_PROPERTY(QVariantMap layouts READ layouts WRITE setLayouts NOTIFY layoutsChanged)
	// The workspace's history, where Reset Columns is a step; none records nothing.
	Q_PROPERTY(telemetry::ux::UndoHistory* history READ history WRITE setHistory NOTIFY historyChanged)
public:
	static ColumnStore* instance();
	static ColumnStore* create(QQmlEngine* engine, QJSEngine* script);

	[[nodiscard]] QVariantMap layouts() const { return layouts_; }
	void setLayouts(const QVariantMap& layouts);
	[[nodiscard]] QVariantMap layout(const QString& key) const;
	void setLayout(const QString& key, const QVariantMap& state);
	[[nodiscard]] UndoHistory* history() const { return history_; }
	void setHistory(UndoHistory* history);

Q_SIGNALS:
	void layoutsChanged();
	// Set from outside (setLayouts): every layout reads its key again.
	void replaced();
	void historyChanged();

private:
	explicit ColumnStore(QObject* parent = nullptr);
	QVariantMap layouts_;
	QPointer<UndoHistory> history_;
};

// Public methods:
// - widthEms(): The width the user gave a column, in body ems; -1 automatic.
// - visibility(): "auto", "shown" or "hidden", as the user left it.
// - shownWhen(): Whether a column shows, given what the panel would do.
// - indexOf(), canMove(), column(): Where a column is and what it is.
// - move(), moveBy(): A column to another place, past no anchor.
// - setWidthEms(), fit(): Size a column, or give it back to the panel.
// - setShown(): Show or hide an optional column.
// - reset(): Everything back to the panel's; one undo step.
// - state(), restore(): The layout as a map with a version, and back.
class ColumnArrangement : public QObject, public UndoTarget {
	Q_OBJECT
	QML_ELEMENT
	Q_INTERFACES(telemetry::ux::UndoTarget)
	// Where the store keeps it: "watchlist.list"; empty keeps nothing.
	Q_PROPERTY(QString key READ key WRITE setKey NOTIFY keyChanged)
	// The panel's columns in their default order: [{id, title, kind ("name",
	// "text", "number", "glyph", "action"), anchor ("start", "end" or ""),
	// optional, shown (shown by default)}].
	Q_PROPERTY(QVariantList columns READ columns WRITE setColumns NOTIFY columnsChanged)
	// Every column's id in the order the panel lays them out, anchors included.
	Q_PROPERTY(QStringList order READ order NOTIFY changed)
	// Bumped by every change, for a binding to depend on.
	Q_PROPERTY(int revision READ revision NOTIFY changed)
	// Whether the user changed anything.
	Q_PROPERTY(bool touched READ touched NOTIFY changed)
public:
	explicit ColumnArrangement(QObject* parent = nullptr);

	[[nodiscard]] QString key() const { return key_; }
	void setKey(const QString& key);
	[[nodiscard]] QVariantList columns() const { return columns_; }
	void setColumns(const QVariantList& columns);
	[[nodiscard]] QStringList order() const { return order_; }
	[[nodiscard]] int revision() const noexcept { return revision_; }
	[[nodiscard]] bool touched() const;

	Q_INVOKABLE double widthEms(const QString& id) const;
	Q_INVOKABLE QString visibility(const QString& id) const;
	Q_INVOKABLE bool shownWhen(const QString& id, bool automatic) const;
	Q_INVOKABLE int indexOf(const QString& id) const { return int(order_.indexOf(id)); }
	Q_INVOKABLE bool canMove(const QString& id) const;
	Q_INVOKABLE QVariantMap column(const QString& id) const;
	// The optional columns, in their default order: [{id, title, shown}],
	// shown as the user left it or the panel's default, for the header's menu.
	Q_INVOKABLE QVariantList optionalColumns(const QVariantMap& automatic = {}) const;

	Q_INVOKABLE bool move(const QString& id, int index);
	Q_INVOKABLE bool moveBy(const QString& id, int step);
	Q_INVOKABLE bool setWidthEms(const QString& id, double ems);
	Q_INVOKABLE bool fit(const QString& id);
	Q_INVOKABLE bool setShown(const QString& id, bool shown);
	Q_INVOKABLE bool reset();

	Q_INVOKABLE QVariantMap state() const;
	Q_INVOKABLE bool restore(const QVariantMap& state);

	UndoOutcome applyUndoState(const QString& kind, const QVariantMap& state, const QStringList& keys) override;
	[[nodiscard]] QString undoBlocked() const override { return {}; }

Q_SIGNALS:
	void keyChanged();
	void columnsChanged();
	void changed();

private:
	struct Spec {
		QString id, title, kind, anchor;
		bool optional = false, shown = true;
	};
	[[nodiscard]] const Spec* spec(const QString& id) const;
	[[nodiscard]] QStringList normalized(const QStringList& wanted) const;
	void apply(const QVariantMap& state);
	void load();
	void save();
	void bump();

	QString key_;
	QVariantList columns_;
	QVector<Spec> specs_;
	QStringList order_;
	QHash<QString, double> widths_;
	QSet<QString> shown_, hidden_;
	int revision_ = 0;
	bool loading_ = false;
};
} // namespace telemetry::ux

#endif
