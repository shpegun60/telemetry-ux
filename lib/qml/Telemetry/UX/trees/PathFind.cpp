/*
 * @file PathFind.cpp
 * @brief Finding in a plain list of paths as the Device tree and the "+ Add" rows find.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "PathFind.hpp"
#include "TreeFilter.hpp"
#include <QtCore/QVariantMap>
#include <algorithm>
#include <array>
#include <limits>
#include <numeric>
#include <vector>

namespace telemetry::ux {
namespace {
constexpr QChar separator = u'/';
constexpr int perLetter = 16, newSegment = 12, newWord = 9, besideLast = 8, inName = 2, perGap = 1;
constexpr int none = std::numeric_limits<int>::min() / 2;
constexpr qsizetype longest = 256; // of a name; what is beyond is not looked at

bool separates(QChar letter) { return letter == u'/' || letter == u'.'; }

// What was typed, to compare: small letters, one sign for a separator, and none at the ends or twice.
QString typedLetters(const QString& text)
{
	QString out;
	for (const auto letter : text) {
		if (separates(letter)) {
			if (!out.isEmpty() && out.back() != separator)
				out += separator;
		} else if (!letter.isSpace()) {
			out += letter.toCaseFolded();
		}
	}
	while (out.endsWith(separator))
		out.chop(1);
	return out.left(64);
}

// A name once, ready for any number of letters: what each letter is, and what it is worth to meet it.
class Name {
public:
	void set(const QString& name)
	{
		const auto size = std::min(name.size(), longest);
		letters_.resize(std::size_t(size));
		worth_.resize(std::size_t(size));
		qsizetype leaf = 0;
		for (qsizetype i = 0; i < size; ++i) {
			const auto letter = name[i];
			letters_[std::size_t(i)] = separates(letter) ? separator : letter.toCaseFolded();
			if (letters_[std::size_t(i)] == separator)
				leaf = i + 1;
		}
		for (qsizetype i = 0; i < size; ++i) {
			const auto letter = name[i], before = i ? name[i - 1] : separator;
			const bool segment = !i || separates(before) || before == u'[';
			const bool word = !letter.isLetterOrNumber() ? false : !before.isLetterOrNumber() || (letter.isUpper() && !before.isUpper()) || (letter.isDigit() && !before.isDigit());
			worth_[std::size_t(i)] = perLetter + (segment ? newSegment : word ? newWord : 0) + (i >= leaf ? inName : 0);
		}
	}
	// Whether the letters are in it at all, in their order.
	bool has(const QString& typed) const
	{
		qsizetype next = 0;
		for (std::size_t i = 0; next < typed.size() && i < letters_.size(); ++i)
			next += letters_[i] == typed[next];
		return next == typed.size();
	}
	// How near they are; with the places of the letters, where somebody wants to know them.
	int near(const QString& typed, std::vector<int>* places = nullptr)
	{
		const auto size = letters_.size();
		const auto rows = std::size_t(typed.size());
		// met_: the best with this letter at this place; best_: the best so far to here, less the gap since.
		met_.assign(rows * size, none);
		best_.assign(rows * size, none);
		for (std::size_t row = 0; row < rows; ++row) {
			const auto letter = typed[qsizetype(row)];
			for (std::size_t i = row; i < size; ++i) {
				auto& met = met_[row * size + i];
				if (letters_[i] == letter) {
					const int own = letter == separator ? 0 : worth_[i];
					if (!row)
						met = own;
					else if (i) {
						const auto above = (row - 1) * size + i - 1;
						met = own + std::max(met_[above] + (letter == separator || typed[qsizetype(row) - 1] == separator ? 0 : besideLast), best_[above]);
					}
				}
				best_[row * size + i] = std::max(met, i ? best_[row * size + i - 1] - perGap : none);
			}
		}
		if (!rows || !size)
			return none;
		const auto last = met_.begin() + qsizetype((rows - 1) * size);
		const auto end = std::max_element(last, last + qsizetype(size));
		if (places) {
			places->assign(rows, 0);
			auto at = std::size_t(end - last);
			for (auto row = rows; row-- > 0;) {
				(*places)[row] = int(at);
				if (!row)
					break;
				// The place of the letter before: beside this one, or the one the best so far came from.
				const auto above = (row - 1) * size;
				const bool sep = typed[qsizetype(row)] == separator || typed[qsizetype(row) - 1] == separator;
				auto from = at - 1;
				if (met_[above + from] + (sep ? 0 : besideLast) < best_[above + from])
					while (from > 0 && best_[above + from] != met_[above + from])
						--from;
				at = from;
			}
		}
		return *end;
	}

private:
	std::vector<QChar> letters_;
	std::vector<int> worth_, met_, best_;
};
} // namespace

QList<int> PathFind::rows(const QStringList& paths, const QString& text)
{
	const auto query = TreeFilter::findSegments(text);
	QList<int> out;
	if (query.isEmpty()) {
		out.resize(paths.size());
		std::iota(out.begin(), out.end(), 0);
		return out;
	}
	enum Place { Whole, Begins, Within, InGroup, Places };
	std::array<QList<int>, Places> found;
	for (qsizetype at = 0; at < paths.size(); ++at) {
		auto path = TreeFilter::findSegments(paths[at]);
		const auto start = TreeFilter::findIn(query, path);
		int place = path == query ? Whole : start == 0 ? Begins : start > 0 ? Within : Places;
		// Nothing in its name: in one of the groups it is in, from the nearest one up.
		while (place == Places && path.size() > 1) {
			path.removeLast();
			if (TreeFilter::findIn(query, path) >= 0)
				place = InGroup;
		}
		if (place != Places)
			found[std::size_t(place)].append(int(at));
	}
	for (const auto& each : found)
		out += each;
	return out;
}

QList<PathFind::Near> PathFind::nearestOf(const QStringList& names, const QString& text, int most)
{
	const auto typed = typedLetters(text);
	// One letter is near to everything.
	if (typed.size() - typed.count(separator) < 2 || most < 1)
		return {};
	struct Found {
		int score, at;
		qsizetype size;
	};
	std::vector<Found> found;
	Name name;
	for (qsizetype at = 0; at < names.size(); ++at) {
		name.set(names[at]);
		if (name.has(typed))
			found.push_back({name.near(typed), int(at), names[at].size()});
	}
	const auto nearer = [](const Found& a, const Found& b) { return a.score != b.score ? a.score > b.score : a.size != b.size ? a.size < b.size : a.at < b.at; };
	const auto count = std::min(found.size(), std::size_t(most));
	std::partial_sort(found.begin(), found.begin() + qsizetype(count), found.end(), nearer);
	QList<Near> out;
	std::vector<int> places;
	for (std::size_t i = 0; i < count; ++i) {
		if (found[i].score * 4 < found.front().score * 3)
			break;
		Near near{found[i].at, {}};
		name.set(names[near.at]);
		(void)name.near(typed, &places);
		for (std::size_t from = 0; from < places.size();) {
			auto to = from + 1;
			while (to < places.size() && places[to] == places[to - 1] + 1)
				++to;
			near.runs.append(QVariantMap{{QStringLiteral("start"), places[from]}, {QStringLiteral("length"), int(to - from)}});
			from = to;
		}
		out.append(std::move(near));
	}
	return out;
}

QVariantList PathFind::nearest(const QStringList& names, const QString& text, int most)
{
	QVariantList out;
	for (auto& near : nearestOf(names, text, most))
		out.append(QVariantMap{{QStringLiteral("at"), near.at}, {QStringLiteral("runs"), std::move(near.runs)}});
	return out;
}
} // namespace telemetry::ux
