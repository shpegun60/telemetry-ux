/*
 * @file PathFind.cpp
 * @brief Finding in a plain list of paths as the Device tree and the "+ Add" rows find.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "PathFind.hpp"
#include "TreeFilter.hpp"
#include <algorithm>
#include <array>
#include <numeric>

namespace telemetry::ux {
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
} // namespace telemetry::ux
