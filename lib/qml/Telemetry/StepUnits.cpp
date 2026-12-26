/*
 * @file StepUnits.cpp
 * @brief Which units take a prefix (ms, kHz), and how one is written and read.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "StepUnits.hpp"
#include <algorithm>
#include <array>

namespace telemetry::ux::step_units {
namespace {
struct Prefix {
	double of;
	char16_t name;
};
constexpr std::array<Prefix, 7> prefixes{
    {{1e9, u'G'}, {1e6, u'M'}, {1e3, u'k'}, {1, 0}, {1e-3, u'm'}, {1e-6, u'\u00b5'}, {1e-9, u'n'}}};

// What a prefix is written before. Nothing else is: a unit of a program's own,
// or one that has its prefix, stays as it was written.
bool plain(QStringView unit)
{
	static constexpr std::array<QStringView, 27> units{
	    u"s", u"Hz", u"m", u"g", u"V", u"A", u"W", u"VA", u"var", u"J", u"N", u"Pa", u"bar", u"K", u"rad", u"\u03a9", u"F",
	    u"H", u"T", u"Wb", u"S", u"B", u"bit", u"m/s", u"rad/s", u"Sa", u"S/s"};
	return std::find(units.begin(), units.end(), unit) != units.end();
}
} // namespace

Shown shown(double most, const QString& unit)
{
	if (!(most > 0) || !plain(unit))
		return {1, unit};
	for (const auto& prefix : prefixes)
		// A thousandth of a thousandth short of it is it: 1000 * 0.001.
		if (most >= prefix.of * (1 - 1e-12))
			return {1 / prefix.of, prefix.name ? QChar(prefix.name) + unit : unit};
	return {1e9, u'n' + unit};
}

Read read(const QString& written)
{
	auto unit = written;
	unit.replace(QChar(0x2126), QChar(0x03a9)); // the ohm sign, a letter of its own
	if (unit.compare(u"sec", Qt::CaseInsensitive) == 0)
		unit = QStringLiteral("s");
	// Hertz in any letters; "mhz" alone could be either, and stays as written.
	if (unit.endsWith(u"hz", Qt::CaseInsensitive) && unit != QStringLiteral("mhz")) {
		unit = unit.chopped(2) + QStringLiteral("Hz");
		if (unit.startsWith(u'K') || unit.startsWith(u'g'))
			unit[0] = unit[0] == u'K' ? u'k' : u'G';
	}
	if (plain(unit))
		return {1, unit};
	if (unit.size() > 1 && plain(QStringView(unit).mid(1))) {
		auto name = unit[0];
		if (name == u'u' || name == QChar(0x03bc)) // the Greek letter, as most keyboards have it
			name = QChar(0x00b5);
		for (const auto& prefix : prefixes)
			if (prefix.name && name == QChar(prefix.name))
				return {prefix.of, unit.mid(1)};
	}
	return {1, unit};
}

} // namespace telemetry::ux::step_units
