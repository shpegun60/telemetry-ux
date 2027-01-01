/*
 * @file PathCompletion.hpp
 * @brief One completion of a typed path for every "+" row (WL-10b).
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * The Watchlist's "+ Add a path", the Batch's "+ Add a Field, Command or
 * Service" and the Plot's "+ Value" are one row (PathAddRow) over one model:
 * this. A target differs only by its mask (what it lists), its add and its
 * words. The QML only draws.
 *
 * Browsing - the text empty, or ending at a separator ("power/",
 * "device/Config.", "signals/Samples[") - lists that level's children:
 * groups, then Fields (or a Field's members and elements), then Commands,
 * then Services, each in tree order. Finding - anything else - is the Device
 * tree's find (TreeFilter::findIn): the text's segments match a path's in
 * order, with gaps, the last in the row's own name; the exact path first,
 * then groups, Fields, Commands, Services, and inside a kind a name that
 * starts with the last term before one that only contains it, then tree
 * order. At most `limit` rows are made; `total` counts them all.
 *
 * Where a find finds nothing its rows are the nearest ones, a few, and
 * `similar` says so: "mtrspd" lists motor/Speed (PathFind::nearestOf). They
 * are never mixed with found ones, and neither Enter nor Tab takes one that
 * nobody has gone to: a mistyped name adds no wrong value.
 *
 * `exact` is what the text names whole - a group, an endpoint, a value
 * inside a Field - or empty; `best` is the row the keys start on: the first,
 * only while the text names nothing whole, so a typed "control/" adds all
 * of control on Enter and never its first child.
 *
 * A source (the provider) implements PathCompletionSource: its endpoints in
 * tree order, the values inside a Field, each row's note ("watched", "in
 * Batch", "on Plot" with the curve's colour place) and what Enter would do
 * for a text, in words, with counts by kind.
 */
#ifndef TELEMETRY_UX_PATH_COMPLETION_HPP
#define TELEMETRY_UX_PATH_COMPLETION_HPP
#pragma once

#include <QtCore/QAbstractListModel>
#include <QtCore/QPointer>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QVariantMap>
#include <QtCore/QVector>
#include <QtQml/qqmlregistration.h>

namespace telemetry::ux {

class PathCompletionSource {
public:
	// The targets, as PathCompletion::Target numbers them.
	enum Target { Watchlist = 0, Batch = 1, Plot = 2 };
	struct Endpoint {
		int category = 0;  // 1 Field, 2 Command, 3 Service
		QString path;      // canonical: "power/meter/V01"
		QString typeText;  // a Field's type; a Command's or Service's signature
		bool readable = false, writable = false, aggregate = false;
	};
	// A value inside a Field, as its completion lists it: "device/Config.Gain",
	// "signals/Samples[0 … 7]" (a range: the index is typed).
	struct Member {
		QString path, typeText;
		QString next;  // "." into a struct, "[" into an array, else empty
		bool container = false;
	};
	struct Note {
		QString words;
		int colorIndex = -1;  // the Plot's curve colour place, or -1
	};
	virtual ~PathCompletionSource() = default;
	// Every endpoint in the tree's order; empty without a device.
	[[nodiscard]] virtual QVector<Endpoint> completionEndpoints() const = 0;
	// The next step inside a Field below what is typed ("device/Config.",
	// "device/Config.Ga", "signals/Samples["), at most limit.
	[[nodiscard]] virtual QVector<Member> completionMembers(const QString& typed, int limit) const = 0;
	// A row's note for a target; empty words for none.
	[[nodiscard]] virtual Note completionNote(int target, const QString& path, int category) const = 0;
	// What Enter would do with text for a target: {status ("adds",
	// "watched", "missing", "refused", "busy" or "empty"), words, adds
	// {reads, writes, commands, services, values}, allow (changes are off
	// and "Allow changes" would lift it), colorIndex (the Plot's next curve),
	// newPlot (another Plot is the place for them), known (text names values of
	// this device, also where they are refused)}.
	[[nodiscard]] virtual QVariantMap completionCheck(int target, const QString& text) const = 0;
};

class PathCompletion : public QAbstractListModel {
	Q_OBJECT
	QML_ELEMENT
	// The provider: a PathCompletionSource, or null (no rows, no words).
	Q_PROPERTY(QObject* source READ source WRITE setSource NOTIFY sourceChanged)
	Q_PROPERTY(Target target READ target WRITE setTarget NOTIFY targetChanged)
	Q_PROPERTY(QString text READ text WRITE setText NOTIFY textChanged)
	Q_PROPERTY(int limit READ limit WRITE setLimit NOTIFY limitChanged)
	Q_PROPERTY(int total READ total NOTIFY listed)
	Q_PROPERTY(QString exact READ exact NOTIFY listed)
	// What exact is: "group", "field", "member", "command", "service" or "".
	Q_PROPERTY(QString exactKind READ exactKind NOTIFY listed)
	Q_PROPERTY(int best READ best NOTIFY listed)
	// The text ends at a separator: the rows are that level's children.
	Q_PROPERTY(bool browsing READ browsing NOTIFY listed)
	// Nothing is found: the rows are the nearest ones. May still change.
	Q_PROPERTY(bool similar READ similar NOTIFY listed)
public:
	enum class Target { Watchlist = PathCompletionSource::Watchlist, Batch = PathCompletionSource::Batch,
		                Plot = PathCompletionSource::Plot };
	Q_ENUM(Target)
	enum Role {
		KindRole = Qt::UserRole + 1,  // KindIcon's: group, struct, array, value, command, service
		CategoryRole,                 // 0 group, 1 Field or value, 2 Command, 3 Service
		PathRole,                     // canonical; a group without its "/"
		CompletionRole,               // what Tab and a click write: the path and its next
		NextRole,                     // "/", ".", "[" or ""
		TypeTextRole,                 // a type, a signature, or a group's count words
		TypeScopeRole,                // "adc::" of "adc::Config"
		TypeNameRole,                 // "Config"
		CountsRole,                   // {fields, commands, services} of a group
		AccessRole,                   // "rw", "r-", "-w"; empty for groups, Commands, Services
		NoteRole,
		ColorIndexRole,
		RunsRole,                     // [{start, length}] of the match in the path
		KindRunStartRole,             // the first row of a kind run after the first
		SpokenRole                    // the accessible name, leaf first
	};
	Q_ENUM(Role)
	explicit PathCompletion(QObject* parent = nullptr);

	int rowCount(const QModelIndex& parent = {}) const override;
	QVariant data(const QModelIndex& index, int role) const override;
	QHash<int, QByteArray> roleNames() const override;

	QObject* source() const { return source_; }
	void setSource(QObject* source);
	Target target() const { return target_; }
	void setTarget(Target target);
	QString text() const { return text_; }
	void setText(const QString& text);
	int limit() const { return limit_; }
	void setLimit(int limit);
	int total() const { return total_; }
	QString exact() const { return exact_; }
	QString exactKind() const { return exactKind_; }
	int best() const { return best_; }
	bool browsing() const { return browsing_; }
	bool similar() const { return similar_; }

	// A row's roles as a map ({} past the end).
	Q_INVOKABLE QVariantMap get(int row) const;
	// The rows' paths, in order.
	Q_INVOKABLE QStringList paths() const;
	// What Enter would do with text, the source's words with the way on:
	// {status, words, way ("Tab opens it", "Tab lists its members", "Down
	// picks one", "Down picks a similar one"), adds, allow, colorIndex}.
	Q_INVOKABLE QVariantMap check(const QString& text) const;
	// Tab: the text completed one segment - the best row's path with its
	// next ("power/", "device/Config.", "signals/Samples["), or the rows'
	// common start up to the next separator; the text itself when nothing
	// completes it.
	Q_INVOKABLE QString complete(const QString& text) const;
	// Ctrl+Backspace: up one segment ("power/metrology/" -> "power/").
	Q_INVOKABLE QString up(const QString& text) const;
	// Lists again from the source (it changed under the text).
	Q_INVOKABLE void refresh();

Q_SIGNALS:
	void sourceChanged();
	void targetChanged();
	void textChanged();
	void limitChanged();
	void listed();

private:
	struct Row {
		QString kind, path, completion, next, typeText, typeScope, typeName, access, note, spoken;
		int category = 0, colorIndex = -1;
		int fields = 0, commands = 0, services = 0;
		QVariantList runs;
		bool runStart = false;
	};
	struct Listing {
		QVector<Row> rows;
		int total = 0;
		QString exact, exactKind, prefix;
		bool browsing = false, similar = false;
	};
	PathCompletionSource* sourceOf() const;
	Listing list(const QString& text) const;
	void rebuild();

	QPointer<QObject> source_;
	Target target_ = Target::Watchlist;
	QString text_;
	int limit_ = 50;
	QVector<Row> rows_;
	int total_ = 0, best_ = -1;
	QString exact_, exactKind_;
	bool browsing_ = false, similar_ = false;
};
} // namespace telemetry::ux

Q_DECLARE_INTERFACE(telemetry::ux::PathCompletionSource, "telemetry.ux.PathCompletionSource/1")
#endif
