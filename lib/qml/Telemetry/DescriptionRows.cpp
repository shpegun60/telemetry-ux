/*
 * @file DescriptionRows.cpp
 * @brief The order, the weight and the advice of each change in a description.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "DescriptionRows.hpp"
#include <QtCore/QCoreApplication>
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
		case What::Unit: return {QStringLiteral("unit"), 3};
		case What::Range: return {QStringLiteral("range"), 4};
		case What::Default: return {QStringLiteral("default"), 5};
		case What::Step: return {QStringLiteral("step"), 6};
		case What::Order: return {QStringLiteral("order"), 7};
		case What::Added: return {QStringLiteral("added"), 8};
		case What::Other: break;
	}
	return {QStringLiteral("other"), 9};
}

enum Weight { Breaks, Misleads, Minor };

Weight weightOf(const DescriptionChange& change)
{
	switch (change.what) {
		case What::Gone:
		case What::Type:
		case What::Access: return Breaks;
		case What::Unit:
		case What::Range: return Misleads;
		// Of a struct's members: {2, 0.5F, 0} in C++ still compiles and puts its numbers into others. The device's own values, one
		// after another, are found by their names.
		case What::Order: return change.path.isEmpty() ? Minor : Misleads;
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
	// "room/Zones[].limit" is a member of the struct that "room/Zones" has many of.
	const auto isMember = [&change](const QString& path) {
		auto rest = path.startsWith(change.path) ? path.mid(change.path.size()) : QString{};
		while (rest.startsWith(QLatin1String("[]")))
			rest.remove(0, 2);
		return rest.startsWith(QLatin1Char('.')) && !rest.mid(1).contains(QLatin1Char('.'));
	};
	if (std::any_of(all.rows.cbegin(), all.rows.cend(), [&](const auto& each) { return (each.what == What::Added || each.what == What::Gone) && isMember(each.path); }))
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
QString adviceOf(const DescriptionChange& change)
{
	switch (change.what) {
		case What::Gone: return said("Remove or replace it; the build shows where");
		case What::Type:
		case What::Access: return said("Change your code; the build shows where");
		case What::Unit:
		case What::Range: return said("Check your numbers; the build shows where");
		// A member of a struct moves those after it: {1, 2, 3} in C++ still compiles.
		case What::Added:
			return change.path.contains(QLatin1Char('.')) ? said("Nothing to do; if C++ writes it whole, the build shows where") : said("Nothing to do");
		// Of the device's own values it is nothing.
		case What::Order: return change.path.isEmpty() ? said("Nothing to do") : said("Check your numbers; the build shows where");
		default: break;
	}
	return said("Check your numbers; the build does not show where");
}
} // namespace

QVariantList descriptionRows(const integration::qt::DescriptionChanges& changes)
{
	std::vector<const DescriptionChange*> order;
	order.reserve(std::size_t(changes.rows.size()));
	for (const auto& each : changes.rows)
		order.push_back(&each);
	std::stable_sort(order.begin(), order.end(), [](const DescriptionChange* a, const DescriptionChange* b) {
		return std::tuple(weightOf(*a), a->path, kindOf(a->what).place) < std::tuple(weightOf(*b), b->path, kindOf(b->what).place);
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
		                        {QStringLiteral("answer"), each->answer},
		                        {QStringLiteral("text"), each->text()},
		                        {QStringLiteral("weight"), nameOf(weightOf(*each))},
		                        {QStringLiteral("advice"), adviceOf(*each)}});
	}
	return rows;
}
} // namespace telemetry::ux
