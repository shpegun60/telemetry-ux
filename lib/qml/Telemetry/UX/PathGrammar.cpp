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
