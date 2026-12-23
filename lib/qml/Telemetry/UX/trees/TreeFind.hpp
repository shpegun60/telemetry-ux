/*
 * @file TreeFind.hpp
 * @brief What the JSON, Descriptor and Values viewers do the same way around Find.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * Each viewer keeps its tree (a LazyTreeModel) under a TreeFilter, finds in its
 * own way (what it walks, which bounds) and opens the way to what it finds;
 * what comes after is the same for all three and is here: setting the text
 * (the same text again redoes nothing), the shown row's node, a row made
 * through the ranges of a long container, the ranges themselves, and the
 * bounds in words.
 */
#ifndef TELEMETRY_UX_TREE_FIND_HPP
#define TELEMETRY_UX_TREE_FIND_HPP
#pragma once

#include <Telemetry/UX/TreeFilter.hpp>
#include <QtCore/QCoreApplication>
#include <QtCore/QString>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace telemetry::ux::tree_find {
// An array or an object of more than rangeSize members opens as ranges of
// that many, [0 … 255], [256 … 511], …, and ranges of ranges past 65 536 -
// as Eclipse shows a long array: any member is a few levels down.
inline constexpr std::uint32_t rangeSize = 256;

// Find: sets the text of `shown`. `open` makes the rows the text matches and
// the way to them (it sets `limited` when it stops at a bound); the text is
// set after, so a proxy that filters is not asked about every row made.
// Returns the matches. The same text again filters nothing anew.
template<class Open>
int setFilter(TreeFilter& shown, bool& limited, const QString& text, Open&& open)
{
	const auto trimmed = text.trimmed();
	if (trimmed == shown.text())
		return shown.setText(trimmed);
	limited = false;
	if (!trimmed.isEmpty()) {
		shown.setText({});
		open(trimmed);
	}
	return shown.setText(trimmed);
}

// The node a shown index stands for, or null for any other index.
template<class Tree>
const typename Tree::NodeType* nodeOf(const TreeFilter& shown, const Tree& tree, const QModelIndex& index)
{
	if (!index.isValid() || index.model() != &shown)
		return nullptr;
	return tree.nodeAt(shown.mapToSource(index));
}

// The span of one range below `count` members: 256, or 256 squared and so on.
inline std::uint64_t rangeSpan(std::uint32_t count)
{
	std::uint64_t span = rangeSize;
	while ((count + span - 1) / span > rangeSize)
		span *= rangeSize;
	return span;
}

// The ranges over members first .. first + count: make(start, size) builds
// the row of one.
template<class Node, class Make>
std::vector<std::unique_ptr<Node>> ranges(std::uint32_t first, std::uint32_t count, Make&& make)
{
	std::vector<std::unique_ptr<Node>> rows;
	const auto span = rangeSpan(count);
	for (std::uint64_t start = first; start < std::uint64_t{first} + count; start += span) {
		const auto size = static_cast<std::uint32_t>(std::min<std::uint64_t>(span, std::uint64_t{first} + count - start));
		rows.push_back(make(static_cast<std::uint32_t>(start), size));
	}
	return rows;
}

// The row for a member index below parent, made on the way through any
// ranges (`populate(node)` makes a row's children); rows made are added to made.
template<class Node, class Populate>
Node* childAt(Node& parent, std::uint32_t slot, std::size_t& made, Populate&& populate)
{
	Node* at = &parent;
	for (;;) {
		const auto before = at->children.size();
		populate(*at);
		made += at->children.size() - before;
		if (at->children.empty())
			return nullptr;
		const auto base = at->kind == QStringLiteral("range") ? at->first : 0u;
		if (slot < base)
			return nullptr;
		const auto offset = slot - base;
		// Ranges first: every one but the last holds the same number of members.
		if (at->children.front()->kind == QStringLiteral("range")) {
			const auto index = offset / at->children.front()->total;
			if (index >= at->children.size())
				return nullptr;
			at = at->children[index].get();
			continue;
		}
		return offset < at->children.size() ? at->children[offset].get() : nullptr;
	}
}

// The bounds of a Find that looks through values, in words, for the view to say why.
inline QString limitWords(std::size_t visits, std::size_t matches, std::size_t rows)
{
	return QCoreApplication::translate("TreeFind",
	                                   "Find looks through %L1 values, opens %L2 matches and makes %L3 rows at most. "
	                                   "Narrow the search to find the rest.")
	    .arg(visits)
	    .arg(matches)
	    .arg(rows);
}
} // namespace telemetry::ux::tree_find
#endif
