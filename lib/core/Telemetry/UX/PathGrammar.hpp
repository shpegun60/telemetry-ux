/*
 * @file PathGrammar.hpp
 * @brief One path for an endpoint and the values inside it, the same in every panel.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * The grammar of the designer's review of 20 November 2026 (14.3, 15.1):
 * groups and the endpoint join with "/", members with ".", elements as
 * "[i]" - "metrology/harmonics/phaseA/Spectrum.Window", "data/Samples[3]".
 * The "/" part is what device code reads (`model.read<"adc/Config">()`), so a
 * copied path pastes into it. A group tree's names never hold a path
 * character. A flat descriptor (v3.1 without the group tree, which the SDK
 * still decodes) may name a group or an endpoint with any of "/", ".", "[",
 * "]" or "\"; in a path such a character is escaped with "\"
 * ("power\.meter/Voltage"), as the SDK's own paths write it. Member names
 * are identifiers and never need it.
 *
 * This is the only grammar: a key of the older dotted form
 * ("device.Config.Gain") names nothing and is not converted.
 */
#ifndef TELEMETRY_UX_PATH_GRAMMAR_HPP
#define TELEMETRY_UX_PATH_GRAMMAR_HPP
#pragma once

#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QStringView>

#include <QtCore/QVector>

#include <optional>

namespace telemetry::ux::path_grammar {

// The characters a name escapes in a path.
[[nodiscard]] bool special(QChar c) noexcept;
// A name as one segment of a path: "power.meter" -> "power\.meter".
[[nodiscard]] QString escaped(QStringView name);
// A segment's name: every "\x" read as "x".
[[nodiscard]] QString unescaped(QStringView segment);
// The groups' segments joined: {"metrology", "harmonics"} -> "metrology/harmonics".
[[nodiscard]] QString groupPath(const QStringList& groups);
// An endpoint's path: its group's path (already escaped) and its own name.
// A flat descriptor's group is one name: groupPath({name}).
[[nodiscard]] QString endpoint(const QString& groupPath, QStringView name);

// A path's parts. group: the group as a flat descriptor names it - the group
// part unescaped, so "power\.meter" is "power.meter" and a nested
// "metrology/harmonics" keeps its "/"; segments: the group part's segments,
// each unescaped (part B's nested groups); name: the endpoint's name,
// unescaped; member: what follows it as written, with its leading "." or "["
// (".Gain", "[3]", ".Calib.Phase[2]"), empty for a whole endpoint.
struct Parts {
	QString group;
	QStringList segments;
	QString name;
	QString member;
};
// The index of every unescaped separator of this kind; backslashes skip the
// character after them.
[[nodiscard]] qsizetype lastSeparator(QStringView path, QChar separator);
// Whether a typed text is in the "/" form: an unescaped "/" before any
// unescaped "." or "[".
[[nodiscard]] bool slashed(QStringView path);
// A "/" path: the group's segments before the last "/" of the group part,
// then the name up to its first unescaped "." or "[". nullopt for a text
// with no "/" or with an empty segment.
[[nodiscard]] std::optional<Parts> parse(QStringView path);
// The index of every unescaped character of set ("/.[" says which), in
// order; a backslash skips the character after it. For a caller that wants
// them all; the three below stop early and allocate nothing.
[[nodiscard]] QVector<qsizetype> separators(QStringView path, QStringView set);
// The first unescaped character of set at or after from, or -1. The scan
// begins at from, so from must not be inside an escape.
[[nodiscard]] qsizetype firstSeparator(QStringView path, QStringView set, qsizetype from = 0);
// The last unescaped character of set, or -1.
[[nodiscard]] qsizetype lastSeparator(QStringView path, QStringView set);
// Whether the path's last character is an unescaped "/", "." or "[": it looks
// only at the end.
[[nodiscard]] bool endsAtSeparator(QStringView path);
// A path's steps as the tree shows them: "metrology/harmonics/Calib.Phase[2].Offset"
// is metrology, harmonics, Calib, Phase, [2], Offset, the first two groups (a
// "/" follows them); a backslash keeps the character after it in its step.
// Each step is its [start, end).
struct Step {
	qsizetype start = 0;
	qsizetype end = 0;
	bool group = false;
};
[[nodiscard]] QVector<Step> steps(QStringView path);
// A kind word ("read", "Fields", "command", "services") as a category: 1 a
// Field, 2 a Command, 3 a Service, 0 none. Case is not told.
[[nodiscard]] int kindCategory(QStringView word);
// A line as typed or pasted: its path, without a copied value (" = ...",
// a tab) after it, trimmed.
[[nodiscard]] QString pathOfLine(const QString& line);
// Where a path's last step starts: after its last unescaped "/" or ".", or
// at its last "[" - "device/Config.Gain" -> 14, "data/Samples[3]" -> 12.
[[nodiscard]] qsizetype leafStart(QStringView path);

} // namespace telemetry::ux::path_grammar
#endif
