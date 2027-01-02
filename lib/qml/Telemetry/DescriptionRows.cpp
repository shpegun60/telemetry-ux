/*
 * @file DescriptionRows.cpp
 * @brief The order, the weight and the advice of each change in a description.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "DescriptionRows.hpp"
#include <QtCore/QCoreApplication>
#include <QtCore/QHash>
#include <QtCore/QVariantMap>
#include <algorithm>
#include <tuple>
#include <vector>

namespace telemetry::ux {
namespace {
using integration::qt::DescriptionChange;
using What = DescriptionChange::What;

QString said(const char* text)
{
	return QCoreApplication::translate("DescriptionRows", text);
}

struct Kind {
	QString name;
	// Where it stands among those of one path.
	int place;
};

Kind kindOf(What what)
{
	switch (what) {
		case What::Gone: return {QStringLiteral("gone"), 0};
		case What::Type: return {QStringLiteral("type"), 1};
		case What::Access: return {QStringLiteral("access"), 2};
		case What::Ask: return {QStringLiteral("ask"), 3};
		case What::Unit: return {QStringLiteral("unit"), 4};
		case What::Range: return {QStringLiteral("range"), 5};
		case What::Default: return {QStringLiteral("default"), 6};
		case What::Step: return {QStringLiteral("step"), 7};
		case What::Decimals: return {QStringLiteral("decimals"), 8};
		case What::Order: return {QStringLiteral("order"), 9};
		case What::Added: return {QStringLiteral("added"), 10};
		case What::Other: break;
		// Of an SDK that came after this library: it stands with its own words.
		default: break;
	}
	return {QStringLiteral("other"), 11};
}

// "room/Zones" of "room/Zones[].limit", the struct that a member is of, or that there are many of. Empty for what is no member.
QString structOf(const QString& path)
{
	auto of = path.left(std::max<qsizetype>(path.lastIndexOf(QLatin1Char('.')), 0));
	while (of.endsWith(QLatin1String("[]")))
		of.chop(2);
	return of;
}

// Which members stand in another place since some are new or gone. C++ that writes the struct in braces still compiles then, with its numbers in others.
class Moves {
public:
	explicit Moves(const integration::qt::DescriptionChanges& changes)
	{
		for (const auto& each : changes.rows) {
			if (each.what == What::Order)
				of_[{each.path, each.answer}].turned = true;
			else if (!each.standsBefore.isEmpty())
				of_[{structOf(each.path), each.answer}].more[each.standsBefore] += each.what == What::Added ? 1 : -1;
		}
	}
	// What it stands before has moved by it, or others with it. Not with one that only has another name; and members in another order have a row of their own, which says it.
	bool by(const DescriptionChange& change) const
	{
		const auto there = of_.value({structOf(change.path), change.answer});
		return !there.turned && there.more.value(change.standsBefore) != 0;
	}

private:
	struct Members {
		// Before which: how many more are there now.
		QHash<QString, int> more;
		bool turned = false;
	};
	QHash<std::pair<QString, bool>, Members> of_;
};

enum Weight { Breaks, Misleads, Minor };

Weight weightOf(const DescriptionChange& change, const Moves& moves)
{
	switch (change.what) {
		case What::Gone:
		case What::Type:
		case What::Access: return Breaks;
		case What::Unit:
		case What::Range: return Misleads;
		// A button that runs it asks nobody, and nothing tells. One that is not asked about any more, or with other words, runs as it did.
		case What::Ask: return change.was.isEmpty() ? Misleads : Minor;
		// Of a struct's members: {2, 0.5F, 0} in C++ still compiles and puts its numbers into others. The device's own values, one
		// after another, are found by their names.
		case What::Order: return change.path.isEmpty() ? Minor : Misleads;
		case What::Added: return moves.by(change) ? Misleads : Minor;
		default: return Minor;
	}
}

QString ordinal(qsizetype number)
{
	const auto last = number % 10, tens = number % 100 / 10;
	return tens == 1 || last == 0 || last > 3 ? said("%1th").arg(number) : (last == 1 ? said("%1st") : last == 2 ? said("%1nd") : said("%1rd")).arg(number);
}

// The members that have another place, each with its own: "Ki 2nd, Kd 3rd" was, "Ki 3rd, Kd 2nd" is. Told are those that both have,
// so with another that is new or gone, or with so many that only some are named, nobody can tell the places: the names as they are.
void place(const DescriptionChange& change, const integration::qt::DescriptionChanges& all, QString& was, QString& is)
{
	if (std::any_of(all.rows.cbegin(), all.rows.cend(), [&](const auto& each) { return (each.what == What::Added || each.what == What::Gone) && structOf(each.path) == change.path; }))
		return;
	const auto before = change.was.split(QStringLiteral(", ")), now = change.is.split(QStringLiteral(", "));
	if (change.path.isEmpty() || before.size() != now.size() || before.contains(QStringLiteral("...")) || now.contains(QStringLiteral("...")) || before.last().endsWith(QLatin1Char(')')))
		return;
	QStringList from, to;
	for (qsizetype at = 0; at < before.size(); ++at) {
		const auto there = now.indexOf(before[at]);
		if (there < 0)
			return;
		if (there == at)
			continue;
		from << said("%1 %2").arg(before[at], ordinal(at + 1));
		to << said("%1 %2").arg(before[at], ordinal(there + 1));
	}
	if (from.isEmpty())
		return;
	was = from.join(QStringLiteral(", "));
	is = to.join(QStringLiteral(", "));
}

QString nameOf(Weight weight)
{
	return weight == Breaks ? QStringLiteral("breaks") : weight == Misleads ? QStringLiteral("misleads") : QStringLiteral("minor");
}

// The build names each place that uses a value of the first two weights, with file and line: as a
// warning, or in C++ with types as an error where it is gone. Of the rest it names those that use a
// struct whole whose members stand in another order, or that has a new one: written in braces it
// still compiles.
QString adviceOf(const DescriptionChange& change, const Moves& moves)
{
	switch (change.what) {
		case What::Gone:
			return moves.by(change) ? said("Remove or replace it. Where C++ writes the struct in braces, take its number out; the build shows where")
			                        : said("Remove or replace it; the build shows where");
		case What::Type:
		case What::Access: return said("Change your code; the build shows where");
		case What::Unit:
		case What::Range: return said("Check your numbers; the build shows where");
		case What::Ask:
			return change.was.isEmpty()  ? said("Ask the person before you call it; the build shows where")
			       : change.is.isEmpty() ? said("A question of your own before it can go; the build shows where")
			                             : said("Look at the question you ask before it; the build shows where");
		// What is read, written and compared is the whole number, as before.
		case What::Decimals: return said("Nothing to do");
		// A member of a struct moves those after it: {1, 2, 3} in C++ still compiles.
		case What::Added:
			return moves.by(change)                          ? said("Where C++ writes the struct in braces, add a number for it before that of \"%1\"; the build shows where").arg(change.standsBefore)
			       : change.path.contains(QLatin1Char('.')) ? said("Nothing to do; if C++ writes it whole, the build shows where")
			                                                : said("Nothing to do");
		// Of the device's own values it is nothing.
		case What::Order: return change.path.isEmpty() ? said("Nothing to do") : said("Check your numbers; the build shows where");
		case What::Default:
		case What::Step:
		case What::Other: return said("Check your numbers; the build does not show where");
		// What the build says of a kind that this library does not know it does not know either.
		default: return {};
	}
}
} // namespace

QVariantList descriptionRows(const integration::qt::DescriptionChanges& changes)
{
	std::vector<const DescriptionChange*> order;
	order.reserve(std::size_t(changes.rows.size()));
	for (const auto& each : changes.rows)
		order.push_back(&each);
	const Moves moves(changes);
	std::stable_sort(order.begin(), order.end(), [&moves](const DescriptionChange* a, const DescriptionChange* b) {
		return std::tuple(weightOf(*a, moves), a->path, kindOf(a->what).place) < std::tuple(weightOf(*b, moves), b->path, kindOf(b->what).place);
	});
	QVariantList rows;
	rows.reserve(changes.rows.size());
	for (const auto* each : order) {
		auto was = each->was, is = each->is;
		if (each->what == What::Order)
			place(*each, changes, was, is);
		rows.append(QVariantMap{{QStringLiteral("what"), kindOf(each->what).name},
		                        {QStringLiteral("path"), each->path},
		                        {QStringLiteral("was"), was},
		                        {QStringLiteral("is"), is},
		                        {QStringLiteral("standsBefore"), each->standsBefore},
		                        {QStringLiteral("answer"), each->answer},
		                        {QStringLiteral("text"), each->text()},
		                        {QStringLiteral("weight"), nameOf(weightOf(*each, moves))},
		                        {QStringLiteral("advice"), adviceOf(*each, moves)}});
	}
	return rows;
}
} // namespace telemetry::ux
