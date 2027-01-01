/*
 * @file PathCompletion.cpp
 * @brief One completion of a typed path for every "+" row (WL-10b).
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "PathCompletion.hpp"
#include "PathFind.hpp"

#include <Telemetry/UX/PathGrammar.hpp>
#include "TreeFilter.hpp"

#include <QtCore/QCoreApplication>
#include <QtCore/QHash>
#include <QtCore/QLocale>
#include <QtCore/QRegularExpression>

#include <algorithm>
#include <array>

namespace telemetry::ux {
namespace {
using Source = PathCompletionSource;

// The text as a path: a Batch's kind word before it, and a value or
// arguments after it ("device/Config = 3", "control/Scale value=2"), set
// aside. prefix is what Tab keeps before the path.
struct Typed {
	QString prefix, path;
	int category = 0;
};

Typed typedOf(const QString& text, bool batch)
{
	Typed out;
	auto t = text;
	// Leading spaces are not the path's; trailing ones end it.
	qsizetype lead = 0;
	while (lead < t.size() && t.at(lead).isSpace())
		++lead;
	out.prefix = t.left(lead);
	t = t.mid(lead);
	if (batch) {
		const auto space = t.indexOf(QLatin1Char(' '));
		if (space > 0 && path_grammar::kindCategory(t.left(space))) {
			out.category = path_grammar::kindCategory(t.left(space));
			auto rest = space + 1;
			while (rest < t.size() && t.at(rest).isSpace())
				++rest;
			out.prefix += t.left(rest);
			t = t.mid(rest);
		}
	}
	if (const auto equals = t.indexOf(QLatin1Char('=')); equals >= 0)
		t = t.left(equals);
	static const QRegularExpression space(QStringLiteral("\\s"));
	if (const auto gap = t.indexOf(space); gap >= 0)
		t = t.left(gap);
	out.path = t;
	return out;
}

// The group a path is in ("" at the top).
QString parentOf(const QString& path)
{
	const auto at = path_grammar::lastSeparator(path, QLatin1Char('/'));
	return at < 0 ? QString{} : path.left(at);
}

// Where a value's step begins inside a Field: the first unescaped "." or
// "[" after the last "/", or -1.
qsizetype stepInto(const QString& path)
{
	return path_grammar::firstSeparator(path, u".[", path_grammar::lastSeparator(path, QLatin1Char('/')) + 1);
}

QString words(const char* text)
{
	return QCoreApplication::translate("PathCompletion", text);
}

// "23 Fields · 3 Commands · 1 Service": a group by what it holds.
QString countWords(int fields, int commands, int services)
{
	QStringList parts;
	const QLocale locale;
	if (fields)
		parts << (fields == 1 ? words("1 Field") : words("%1 Fields").arg(locale.toString(fields)));
	if (commands)
		parts << (commands == 1 ? words("1 Command") : words("%1 Commands").arg(locale.toString(commands)));
	if (services)
		parts << (services == 1 ? words("1 Service") : words("%1 Services").arg(locale.toString(services)));
	return parts.join(QStringLiteral(" · "));
}

bool arrayType(const QString& typeText)
{
	return typeText.endsWith(QLatin1Char(']'));
}

QString accessOf(bool readable, bool writable)
{
	return readable && writable ? QStringLiteral("rw") : readable ? QStringLiteral("r-") : writable ? QStringLiteral("-w")
	                                                                                                : QString{};
}

// "takes f32 and f32, returns f32" from "(f32, f32) -> f32"; "takes nothing".
QString signatureWords(const QString& signature)
{
	const auto arrow = signature.indexOf(QStringLiteral(" -> "));
	auto input = (arrow < 0 ? signature : signature.left(arrow)).trimmed();
	if (input.startsWith(QLatin1Char('(')) && input.endsWith(QLatin1Char(')')))
		input = input.mid(1, input.size() - 2);
	const auto parts = input.split(QStringLiteral(", "), Qt::SkipEmptyParts);
	QString out = parts.isEmpty() ? words("takes nothing")
	              : parts.size() == 1 ? words("takes %1").arg(parts.first())
	                                  : words("takes %1 and %2").arg(parts.mid(0, parts.size() - 1).join(QStringLiteral(", ")),
	                                                                 parts.last());
	if (arrow >= 0)
		out += words(", returns %1").arg(signature.mid(arrow + 4).trimmed());
	return out;
}
} // namespace

PathCompletion::PathCompletion(QObject* parent) : QAbstractListModel(parent) {}

int PathCompletion::rowCount(const QModelIndex& parent) const
{
	return parent.isValid() ? 0 : int(rows_.size());
}

QVariant PathCompletion::data(const QModelIndex& index, int role) const
{
	if (!index.isValid() || index.row() < 0 || index.row() >= rows_.size())
		return {};
	const auto& row = rows_[index.row()];
	switch (role) {
		case Qt::DisplayRole:
		case PathRole: return row.path;
		case KindRole: return row.kind;
		case CategoryRole: return row.category;
		case CompletionRole: return row.completion;
		case NextRole: return row.next;
		case TypeTextRole: return row.typeText;
		case TypeScopeRole: return row.typeScope;
		case TypeNameRole: return row.typeName;
		case CountsRole:
			return QVariantMap{{QStringLiteral("fields"), row.fields}, {QStringLiteral("commands"), row.commands},
			                   {QStringLiteral("services"), row.services}};
		case AccessRole: return row.access;
		case NoteRole: return row.note;
		case ColorIndexRole: return row.colorIndex;
		case RunsRole: return row.runs;
		case KindRunStartRole: return row.runStart;
		case SpokenRole: return row.spoken;
		default: return {};
	}
}

QHash<int, QByteArray> PathCompletion::roleNames() const
{
	return {{KindRole, "kind"},           {CategoryRole, "category"},     {PathRole, "path"},
	        {CompletionRole, "completion"}, {NextRole, "next"},            {TypeTextRole, "typeText"},
	        {TypeScopeRole, "typeScope"},  {TypeNameRole, "typeName"},    {CountsRole, "counts"},
	        {AccessRole, "access"},        {NoteRole, "note"},            {ColorIndexRole, "colorIndex"},
	        {RunsRole, "runs"},            {KindRunStartRole, "kindRunStart"}, {SpokenRole, "spoken"}};
}

void PathCompletion::setSource(QObject* source)
{
	if (source_ == source)
		return;
	source_ = source;
	Q_EMIT sourceChanged();
	rebuild();
}

void PathCompletion::setTarget(Target target)
{
	if (target_ == target)
		return;
	target_ = target;
	Q_EMIT targetChanged();
	rebuild();
}

void PathCompletion::setText(const QString& text)
{
	if (text_ == text)
		return;
	text_ = text;
	Q_EMIT textChanged();
	rebuild();
}

void PathCompletion::setLimit(int limit)
{
	limit = std::max(1, limit);
	if (limit_ == limit)
		return;
	limit_ = limit;
	Q_EMIT limitChanged();
	rebuild();
}

PathCompletionSource* PathCompletion::sourceOf() const
{
	return source_ ? qobject_cast<PathCompletionSource*>(source_.data()) : nullptr;
}

void PathCompletion::refresh()
{
	rebuild();
}

void PathCompletion::rebuild()
{
	auto listing = list(text_);
	beginResetModel();
	rows_ = std::move(listing.rows);
	endResetModel();
	total_ = listing.total;
	exact_ = listing.exact;
	exactKind_ = listing.exactKind;
	browsing_ = listing.browsing;
	similar_ = listing.similar;
	const auto typed = typedOf(text_, target_ == Target::Batch);
	best_ = exact_.isEmpty() && !browsing_ && !similar_ && !rows_.isEmpty() && !typed.path.isEmpty() ? 0 : -1;
	Q_EMIT listed();
}

PathCompletion::Listing PathCompletion::list(const QString& text) const
{
	Listing out;
	const auto* source = sourceOf();
	if (!source)
		return out;
	const bool batch = target_ == Target::Batch;
	const auto typed = typedOf(text, batch);
	out.prefix = typed.prefix;
	const auto endpoints = source->completionEndpoints();
	if (endpoints.isEmpty())
		return out;
	const int target = int(target_);
	// What a target lists: the Watchlist and the Plot values to read, the
	// Batch every kind (a kind word narrows it to that kind).
	const auto listed = [&](const Source::Endpoint& e) {
		if (typed.category && e.category != typed.category)
			return false;
		return batch ? e.category >= 1 && e.category <= 3 : e.category == 1 && e.readable;
	};
	// Every group, in tree order, with what it holds at any depth.
	struct Group {
		QString path;
		int fields = 0, commands = 0, services = 0, listed = 0;
	};
	QVector<Group> groups;
	QHash<QString, int> groupAt;
	for (const auto& e : endpoints) {
		const auto ends = path_grammar::separators(e.path, u"/");
		for (const auto at : ends) {
			const auto g = e.path.left(at);
			auto found = groupAt.constFind(g);
			int index = found == groupAt.cend() ? -1 : found.value();
			if (index < 0) {
				index = int(groups.size());
				groupAt.insert(g, index);
				groups.push_back({g});
			}
			auto& group = groups[index];
			group.fields += e.category == 1;
			group.commands += e.category == 2;
			group.services += e.category == 3;
			group.listed += listed(e);
		}
	}
	const auto groupRow = [&](const Group& g) {
		Row row;
		row.kind = QStringLiteral("group");
		row.category = 0;
		row.path = g.path;
		row.next = QStringLiteral("/");
		row.completion = typed.prefix + g.path + row.next;
		row.fields = g.fields;
		row.commands = g.commands;
		row.services = g.services;
		row.typeText = countWords(g.fields, g.commands, g.services);
		return row;
	};
	const auto endpointRow = [&](const Source::Endpoint& e) {
		Row row;
		row.category = e.category;
		row.path = e.path;
		row.typeText = e.typeText;
		if (e.category == 1) {
			row.kind = !e.aggregate ? QStringLiteral("value") : arrayType(e.typeText) ? QStringLiteral("array")
			                                                                         : QStringLiteral("struct");
			row.next = !e.aggregate ? QString{} : arrayType(e.typeText) ? QStringLiteral("[") : QStringLiteral(".");
			row.access = accessOf(e.readable, e.writable);
			// A named type in two tones: "adc::" and "Config".
			static const QRegularExpression named(QStringLiteral("^((?:[^\\s(),\\[\\]>:]+::)+)([^\\s(),\\[\\]>:]+.*)$"));
			if (const auto m = named.match(e.typeText); m.hasMatch()) {
				row.typeScope = m.captured(1);
				row.typeName = m.captured(2);
			} else {
				row.typeName = e.typeText;
			}
		} else {
			row.kind = e.category == 2 ? QStringLiteral("command") : QStringLiteral("service");
		}
		row.completion = typed.prefix + e.path + row.next;
		return row;
	};
	const auto exactIn = [](const QString& wanted, const QStringList& paths) {
		for (const auto& path : paths)
			if (path == wanted)
				return path;
		QString found;
		for (const auto& path : paths)
			if (path.compare(wanted, Qt::CaseInsensitive) == 0) {
				if (!found.isEmpty())
					return QString{};
				found = path;
			}
		return found;
	};
	QStringList groupPaths, endpointPaths;
	for (const auto& g : std::as_const(groups))
		groupPaths << g.path;
	for (const auto& e : endpoints)
		endpointPaths << e.path;
	const auto kindOf = [&](const QString& path) -> QString {
		if (groupAt.contains(path))
			return QStringLiteral("group");
		for (const auto& e : endpoints)
			if (e.path == path)
				return e.category == 1 ? QStringLiteral("field") : e.category == 2 ? QStringLiteral("command")
				                                                                   : QStringLiteral("service");
		return {};
	};
	const auto path = typed.path;
	// Where nothing is found, the nearest of these names, each as its own row.
	const auto offer = [&out](const QStringList& names, const QString& text, const auto& rowOf) {
		constexpr int most = 8;
		const auto near = PathFind::nearestOf(names, text, most);
		for (const auto& each : near) {
			out.rows.push_back(rowOf(each.at));
			out.rows.back().runs = each.runs;
		}
		out.total = int(out.rows.size());
		out.similar = !out.rows.isEmpty();
	};

	// ---- Inside a Field: its members and elements ----
	if (const auto step = stepInto(path); step > 0 && (!batch || typed.category == 0 || typed.category == 1)) {
		const auto fieldPath = exactIn(path.left(step), endpointPaths);
		const Source::Endpoint* field = nullptr;
		for (const auto& e : endpoints)
			if (e.category == 1 && e.aggregate && e.path == fieldPath)
				field = &e;
		if (field) {
			out.browsing = path_grammar::endsAtSeparator(path);
			if (out.browsing) {
				out.exact = path.chopped(1);
				out.exactKind = out.exact == field->path ? QStringLiteral("field") : QStringLiteral("member");
			}
			const auto members = source->completionMembers(path, std::max(limit_, 50));
			for (const auto& m : members) {
				if (m.path.size() <= field->path.size() || !m.path.startsWith(field->path) ||
				    (m.path.at(field->path.size()) != QLatin1Char('.') && m.path.at(field->path.size()) != QLatin1Char('[')))
					continue;
				if (!batch && !field->readable)
					continue;
				++out.total;
				if (!out.browsing && out.exact.isEmpty() && m.path.compare(path, Qt::CaseInsensitive) == 0) {
					out.exact = m.path;
					out.exactKind = QStringLiteral("member");
				}
				if (out.rows.size() >= limit_)
					continue;
				Row row;
				row.category = 1;
				row.path = m.path;
				row.typeText = m.typeText;
				row.typeName = m.typeText;
				row.next = m.next;
				row.kind = !m.container ? QStringLiteral("value") : m.next == QLatin1String("[") ? QStringLiteral("array")
				                                                                                  : QStringLiteral("struct");
				row.access = accessOf(field->readable, field->writable);
				// A range of elements writes its "[" and waits for the index.
				const auto range = m.path.indexOf(QStringLiteral(" … "));
				row.completion = typed.prefix + (range >= 0 ? m.path.left(m.path.lastIndexOf(QLatin1Char('[')) + 1)
				                                            : m.path + m.next);
				out.rows.push_back(row);
			}
			if (!out.browsing && out.exact.isEmpty()) {
				// A value named whole that the list does not show (an element by its index).
				const auto check = source->completionCheck(target, typed.prefix + path);
				// "known": there, though it cannot be added - it is on the Plot already, or the Plot is full.
				if (check.value(QStringLiteral("status")).toString() == QLatin1String("adds") ||
				    check.value(QStringLiteral("status")).toString() == QLatin1String("watched") ||
				    check.value(QStringLiteral("known")).toBool()) {
					out.exact = path;
					out.exactKind = QStringLiteral("member");
				}
			}
			if (!out.browsing && out.exact.isEmpty() && out.rows.isEmpty() && (batch || field->readable)) {
				// The members of the last struct that is there, by what stands after its ".".
				const auto at = path_grammar::lastSeparator(path, QLatin1Char('.'));
				QVector<Source::Member> members;
				QStringList names;
				if (at > 0)
					for (auto& m : source->completionMembers(path.left(at + 1), 256))
						if (m.path.startsWith(field->path)) {
							names << m.path.mid(at + 1);
							members.push_back(m);
						}
				offer(names, path.mid(at + 1), [&](int which) {
					const auto& m = members[which];
					Row row;
					row.category = 1;
					row.path = m.path;
					row.typeText = row.typeName = m.typeText;
					row.next = m.next;
					row.kind = !m.container ? QStringLiteral("value") : m.next == QLatin1String("[") ? QStringLiteral("array") : QStringLiteral("struct");
					row.access = accessOf(field->readable, field->writable);
					row.completion = typed.prefix + m.path + m.next;
					return row;
				});
				// Their marks are in the whole path.
				for (auto& row : out.rows)
					for (auto& run : row.runs) {
						auto moved = run.toMap();
						moved[QStringLiteral("start")] = moved.value(QStringLiteral("start")).toInt() + int(at + 1);
						run = moved;
					}
			}
			goto finish;
		}
	}

	// ---- Browsing a level: the top, or a group named whole with its "/" ----
	if (path.isEmpty() || (path.endsWith(QLatin1Char('/')) && path_grammar::endsAtSeparator(path))) {
		const auto level = path.isEmpty() ? QString{} : exactIn(path.chopped(1), groupPaths);
		if (path.isEmpty() || !level.isEmpty()) {
			out.browsing = !path.isEmpty();
			out.exact = level;
			out.exactKind = level.isEmpty() ? QString{} : QStringLiteral("group");
			QVector<Row> found;
			for (const auto& g : std::as_const(groups))
				if (parentOf(g.path) == level && g.listed > 0 && (typed.category == 0 || !batch))
					found.push_back(groupRow(g));
			for (int category = 1; category <= 3; ++category)
				for (const auto& e : endpoints)
					if (e.category == category && parentOf(e.path) == level && listed(e))
						found.push_back(endpointRow(e));
			out.total = int(found.size());
			out.rows = found.mid(0, limit_);
			goto finish;
		}
	}

	// ---- Finding, as the Device tree finds ----
	{
		auto wanted = path;
		if (path_grammar::endsAtSeparator(wanted))
			wanted.chop(1);
		const auto query = TreeFilter::findSegments(wanted);
		if (query.isEmpty())
			goto finish;
		out.exact = exactIn(wanted, groupPaths + endpointPaths);
		if (!out.exact.isEmpty())
			out.exactKind = kindOf(out.exact);
		struct Hit {
			Row row;
			int exact, category, starts, order;
		};
		QVector<Hit> hits;
		const auto run = [&](Row& row, qsizetype at) {
			const auto leaf = path_grammar::leafStart(row.path);
			row.runs = QVariantList{QVariantMap{{QStringLiteral("start"), int(leaf + at)},
			                                    {QStringLiteral("length"), int(query.last().size())}}};
		};
		for (int i = 0; i < groups.size(); ++i) {
			const auto& g = groups[i];
			if (g.listed == 0 || (batch && typed.category))
				continue;
			const auto at = TreeFilter::findIn(query, TreeFilter::findSegments(g.path));
			if (at < 0)
				continue;
			Hit hit{groupRow(g), g.path == out.exact ? 0 : 1, 0, at == 0 ? 0 : 1, i};
			run(hit.row, at);
			hits.push_back(hit);
		}
		for (int i = 0; i < endpoints.size(); ++i) {
			const auto& e = endpoints[i];
			if (!listed(e))
				continue;
			const auto at = TreeFilter::findIn(query, TreeFilter::findSegments(e.path));
			if (at < 0)
				continue;
			Hit hit{endpointRow(e), e.path == out.exact ? 0 : 1, e.category, at == 0 ? 0 : 1, i};
			run(hit.row, at);
			hits.push_back(hit);
		}
		std::stable_sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b) {
			return std::tie(a.exact, a.category, a.starts, a.order) < std::tie(b.exact, b.category, b.starts, b.order);
		});
		out.total = int(hits.size());
		for (int i = 0; i < hits.size() && i < limit_; ++i)
			out.rows.push_back(hits[i].row);
		if (hits.isEmpty() && out.exact.isEmpty()) {
			QStringList names;
			QVector<int> places; // a group's as it is, an endpoint's after them
			for (int i = 0; i < groups.size(); ++i)
				if (groups[i].listed > 0 && !(batch && typed.category)) {
					names << groups[i].path;
					places.push_back(i);
				}
			for (int i = 0; i < endpoints.size(); ++i)
				if (listed(endpoints[i])) {
					names << endpoints[i].path;
					places.push_back(int(groups.size()) + i);
				}
			offer(names, wanted, [&](int which) {
				const int place = places[which];
				return place < groups.size() ? groupRow(groups[place]) : endpointRow(endpoints[place - int(groups.size())]);
			});
		}
	}

finish:
	for (int i = 0; i < out.rows.size(); ++i) {
		auto& row = out.rows[i];
		// The nearest first, whatever it is: no blocks by kind.
		row.runStart = !out.similar && i > 0 && row.category != out.rows[i - 1].category;
		if (row.category != 0) {
			const auto note = source->completionNote(target, row.path, row.category);
			row.note = note.words;
			row.colorIndex = note.colorIndex;
		}
		// Leaf first: "Scale, Service, takes f32 and f32, returns f32, in control".
		const auto leafAt = row.category == 0 ? path_grammar::lastSeparator(row.path, QLatin1Char('/')) + 1
		                                      : path_grammar::leafStart(row.path);
		auto leaf = path_grammar::unescaped(QStringView(row.path).mid(leafAt));
		if (leaf.startsWith(QLatin1Char('.')))
			leaf.remove(0, 1);
		const auto above = row.path.left(leafAt);
		QStringList parents;
		const auto parts = TreeFilter::findSegments(above);
		for (const auto& part : parts)
			parents << part;
		const auto kindWord = row.category == 0 ? words("group") : row.category == 2 ? words("Command")
		                      : row.category == 3 ? words("Service") : stepInto(row.path) > 0 ? words("value") : words("Field");
		QStringList said{leaf, kindWord};
		if (row.category == 2 || row.category == 3)
			said << signatureWords(row.typeText);
		else if (!row.typeText.isEmpty())
			said << row.typeText;
		if (!row.note.isEmpty())
			said << row.note;
		if (!parents.isEmpty())
			said << words("in %1").arg(parents.join(QStringLiteral(", ")));
		if (out.similar)
			said << words("similar to what was typed");
		row.spoken = said.join(QStringLiteral(", "));
	}
	return out;
}

QVariantMap PathCompletion::get(int row) const
{
	if (row < 0 || row >= rows_.size())
		return {};
	QVariantMap out;
	const auto names = roleNames();
	for (auto it = names.cbegin(); it != names.cend(); ++it)
		out.insert(QString::fromUtf8(it.value()), data(index(row, 0), it.key()));
	return out;
}

QStringList PathCompletion::paths() const
{
	QStringList out;
	for (const auto& row : rows_)
		out << row.path;
	return out;
}

QVariantMap PathCompletion::check(const QString& text) const
{
	auto* source = sourceOf();
	if (!source || text.trimmed().isEmpty())
		return {{QStringLiteral("status"), QStringLiteral("empty")}, {QStringLiteral("words"), QString{}}};
	auto out = source->completionCheck(int(target_), text);
	const auto status = out.value(QStringLiteral("status")).toString();
	const auto listing = text == text_ ? Listing{rows_, total_, exact_, exactKind_, {}, browsing_, similar_} : list(text);
	if (listing.similar)
		out.insert(QStringLiteral("way"), words("Down picks a similar one"));
	if (listing.similar || (status != QLatin1String("adds") && status != QLatin1String("watched")))
		return out;
	QString way;
	if (listing.browsing && !listing.rows.isEmpty())
		way = words("Down picks one");
	else if (listing.exactKind == QLatin1String("group"))
		way = words("Tab opens it");
	else if (!listing.exact.isEmpty()) {
		for (const auto& row : listing.rows)
			if (row.path == listing.exact && !row.next.isEmpty())
				way = row.next == QLatin1String("[") ? words("Tab lists its elements") : words("Tab lists its members");
	}
	out.insert(QStringLiteral("way"), way);
	return out;
}

QString PathCompletion::complete(const QString& text) const
{
	const auto listing = text == text_ ? Listing{rows_, total_, exact_, exactKind_, {}, browsing_, similar_} : list(text);
	// What is only near is for a person to choose.
	if (listing.similar)
		return text;
	const auto typed = typedOf(text, target_ == Target::Batch);
	// Arguments or a value after the path: nothing to complete.
	if (typed.prefix.size() + typed.path.size() < text.size())
		return text;
	if (!listing.browsing && !listing.exact.isEmpty()) {
		for (const auto& row : listing.rows)
			if (row.path == listing.exact)
				return row.next.isEmpty() ? text : row.completion;
		return text;
	}
	if (!listing.browsing && !listing.rows.isEmpty() && !typed.path.isEmpty())
		return listing.rows.first().completion;
	if (listing.rows.isEmpty())
		return text;
	// Browsing: what every row starts with, up to the next separator.
	auto common = listing.rows.first().completion;
	for (const auto& row : listing.rows) {
		qsizetype n = 0;
		while (n < common.size() && n < row.completion.size() && common.at(n) == row.completion.at(n))
			++n;
		common.truncate(n);
	}
	if (common.size() <= text.size() || !common.startsWith(text))
		return text;
	// The scan starts at the typed text's end, as it always did: a backslash
	// typed last does not escape the first character after it.
	const auto next = path_grammar::firstSeparator(common, u"/.[", text.size());
	return next < 0 ? common : common.left(next + 1);
}

QString PathCompletion::up(const QString& text) const
{
	const auto typed = typedOf(text, target_ == Target::Batch);
	auto path = typed.path;
	if (path_grammar::endsAtSeparator(path))
		path.chop(1);
	const auto cut = path_grammar::lastSeparator(path, u"/.[");
	return typed.prefix + (cut < 0 ? QString{} : path.left(cut + 1));
}
} // namespace telemetry::ux
