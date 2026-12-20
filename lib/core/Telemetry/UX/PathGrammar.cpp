/*
 * @file PathGrammar.cpp
 * @brief One path for an endpoint and the values inside it, the same in every panel.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "PathGrammar.hpp"

#include <algorithm>

namespace telemetry::ux::path_grammar {

bool special(QChar c) noexcept
{
	return c == QLatin1Char('/') || c == QLatin1Char('.') || c == QLatin1Char('[') || c == QLatin1Char(']') ||
	       c == QLatin1Char('\\');
}

QString escaped(QStringView name)
{
	QString out;
	out.reserve(name.size());
	for (const QChar c : name) {
		if (special(c))
			out.append(QLatin1Char('\\'));
		out.append(c);
	}
	return out;
}

QString unescaped(QStringView segment)
{
	QString out;
	out.reserve(segment.size());
	for (qsizetype i = 0; i < segment.size(); ++i) {
		if (segment.at(i) == QLatin1Char('\\') && i + 1 < segment.size())
			++i;
		out.append(segment.at(i));
	}
	return out;
}

QString groupPath(const QStringList& groups)
{
	QStringList out;
	out.reserve(groups.size());
	for (const auto& group : groups)
		out.append(escaped(group));
	return out.join(QLatin1Char('/'));
}

QString endpoint(const QString& groupPath, QStringView name)
{
	return groupPath.isEmpty() ? escaped(name) : groupPath + QLatin1Char('/') + escaped(name);
}

qsizetype lastSeparator(QStringView path, QChar separator)
{
	qsizetype found = -1;
	for (qsizetype i = 0; i < path.size(); ++i) {
		if (path.at(i) == QLatin1Char('\\')) {
			++i;
			continue;
		}
		if (path.at(i) == separator)
			found = i;
	}
	return found;
}

bool slashed(QStringView path)
{
	return lastSeparator(path, QLatin1Char('/')) >= 0;
}

namespace {
// The endpoint's name and its member part from the text after the group:
// the name up to its first unescaped "." or "[".
bool split(QStringView rest, Parts& parts)
{
	qsizetype end = 0;
	while (end < rest.size()) {
		const auto c = rest.at(end);
		if (c == QLatin1Char('\\')) {
			end += 2;
			continue;
		}
		if (c == QLatin1Char('.') || c == QLatin1Char('['))
			break;
		++end;
	}
	end = std::min(end, rest.size());
	parts.name = unescaped(rest.left(end));
	parts.member = rest.mid(end).toString();
	if (parts.name.isEmpty())
		return false;
	// "Config." is no member yet; "Config[" neither.
	return parts.member != QLatin1String(".") && parts.member != QLatin1String("[");
}
} // namespace

std::optional<Parts> parse(QStringView path)
{
	const auto slash = lastSeparator(path, QLatin1Char('/'));
	if (slash <= 0)
		return std::nullopt;
	Parts parts;
	// The group's segments, each unescaped; none may be empty.
	qsizetype start = 0;
	for (qsizetype i = 0; i <= slash; ++i) {
		if (i < slash && path.at(i) == QLatin1Char('\\')) {
			++i;
			continue;
		}
		if (i == slash || path.at(i) == QLatin1Char('/')) {
			if (i == start)
				return std::nullopt;
			parts.segments.append(unescaped(path.mid(start, i - start)));
			start = i + 1;
		}
	}
	parts.group = unescaped(path.left(slash));
	if (!split(path.mid(slash + 1), parts))
		return std::nullopt;
	return parts;
}

namespace {
// One of a set of one to three characters: a plain comparison, as fast as the
// hand-written scans were (QStringView::contains is a general search).
bool inSet(QStringView set, QChar c) noexcept
{
	for (const auto s : set)
		if (s == c)
			return true;
	return false;
}
} // namespace

QVector<qsizetype> separators(QStringView path, QStringView set)
{
	QVector<qsizetype> out;
	for (qsizetype i = 0; i < path.size(); ++i) {
		if (path.at(i) == QLatin1Char('\\'))
			++i;
		else if (inSet(set, path.at(i)))
			out.push_back(i);
	}
	return out;
}

qsizetype firstSeparator(QStringView path, QStringView set, qsizetype from)
{
	for (auto i = std::max<qsizetype>(from, 0); i < path.size(); ++i) {
		if (path.at(i) == QLatin1Char('\\'))
			++i;
		else if (inSet(set, path.at(i)))
			return i;
	}
	return -1;
}

qsizetype lastSeparator(QStringView path, QStringView set)
{
	qsizetype last = -1;
	for (qsizetype i = 0; i < path.size(); ++i) {
		if (path.at(i) == QLatin1Char('\\'))
			++i;
		else if (inSet(set, path.at(i)))
			last = i;
	}
	return last;
}

bool endsAtSeparator(QStringView path)
{
	if (path.isEmpty() || !inSet(u"/.[", path.back()))
		return false;
	// Escaped by the backslash before it when an odd number of them stand there.
	qsizetype backslashes = 0;
	for (auto i = path.size() - 2; i >= 0 && path.at(i) == QLatin1Char('\\'); --i)
		++backslashes;
	return backslashes % 2 == 0;
}

QVector<Step> steps(QStringView path)
{
	QVector<Step> out;
	const auto n = path.size();
	qsizetype start = 0;
	qsizetype i = 0;
	while (i < n) {
		const QChar c = path.at(i);
		if (c == QLatin1Char('\\')) {
			i += 2;
		} else if (c == QLatin1Char('/')) {
			if (i > start)
				out.append({start, i, true});
			start = ++i;
		} else if (c == QLatin1Char('.')) {
			if (i > start)
				out.append({start, i, false});
			start = ++i;
		} else if (c == QLatin1Char('[')) {
			if (i > start)
				out.append({start, i, false});
			auto close = path.indexOf(QLatin1Char(']'), i);
			if (close < 0)
				close = n - 1;
			out.append({i, close + 1, false});
			start = i = close + 1;
		} else {
			++i;
		}
	}
	if (start < n)
		out.append({start, n, false});
	return out;
}

int kindCategory(QStringView word)
{
	const auto w = word.toString().toCaseFolded();
	if (w == QLatin1String("field") || w == QLatin1String("fields") || w == QLatin1String("read"))
		return 1;
	if (w == QLatin1String("command") || w == QLatin1String("commands"))
		return 2;
	if (w == QLatin1String("service") || w == QLatin1String("services"))
		return 3;
	return 0;
}

QString pathOfLine(const QString& line)
{
	auto path = line;
	if (const auto equals = path.indexOf(QStringLiteral(" = ")); equals >= 0)
		path = path.left(equals);
	if (const auto tab = path.indexOf(QLatin1Char('\t')); tab >= 0)
		path = path.left(tab);
	return path.trimmed();
}

qsizetype leafStart(QStringView path)
{
	qsizetype start = 0;
	for (qsizetype i = 0; i < path.size(); ++i) {
		const auto c = path.at(i);
		if (c == QLatin1Char('\\')) {
			++i;
			continue;
		}
		if (c == QLatin1Char('/') || c == QLatin1Char('.'))
			start = i + 1;
		else if (c == QLatin1Char('['))
			start = i;
	}
	return start;
}

} // namespace telemetry::ux::path_grammar
