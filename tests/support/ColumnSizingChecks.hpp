// Sizing columns (CO-2): the same demands on every header row. A line stands
// between two titles before the pointer comes near; dragged with the mouse it
// stays within a pixel of the pointer until a limit holds it, and picks the
// pointer up again; where the columns fill the panel nothing moves but the two
// neighbours of the line, where the table scrolls only the column on its left
// changes and the ones after it move; no column goes under its title; Esc puts
// the widths back and a double-click fits. Qt test events only. MIT.
#pragma once

#include <QtCore/QDir>
#include <QtCore/QMetaObject>
#include <QtCore/QScopeGuard>
#include <QtCore/QVariant>
#include <QtGui/QFontMetricsF>
#include <QtGui/QGuiApplication>
#include <QtGui/QStyleHints>
#include <QtQml/QQmlContext>
#include <QtQml/QQmlEngine>
#include <QtQml/QQmlExpression>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtTest/QTest>
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace column_sizing {
struct Cell {
	QString id;
	double x = 0, width = 0;
	QString title;
	bool resizable = false, fixed = false;
	double least = 0;
	bool flex = false;
};

inline QList<Cell> cellsOf(QQuickItem* header)
{
	QVariant value = header->property("cells");
	if (value.canConvert<QJSValue>())
		value = value.value<QJSValue>().toVariant();
	QList<Cell> out;
	for (const auto& entry : value.toList()) {
		const auto map = entry.toMap();
		out.append({map.value(QStringLiteral("id")).toString(), map.value(QStringLiteral("x")).toDouble(),
		            map.value(QStringLiteral("width")).toDouble(), map.value(QStringLiteral("label"), map.value(QStringLiteral("title"))).toString(),
		            map.value(QStringLiteral("resizable")).toBool(), map.value(QStringLiteral("fixed")).toBool(),
		            map.value(QStringLiteral("min")).toDouble(), map.value(QStringLiteral("flex")).toBool()});
	}
	return out;
}

// Where the line between cell k and the next stands; after the last cell of a
// scrolling table, its right edge.
inline double lineOf(const QList<Cell>& cells, int k)
{
	const double end = cells[k].x + cells[k].width;
	return k + 1 < cells.size() ? (end + cells[k + 1].x) / 2 : end;
}

inline QQuickItem* findItem(QQuickItem* from, const QString& name)
{
	if (from->objectName() == name)
		return from;
	for (auto* child : from->childItems())
		if (auto* found = findItem(child, name))
			return found;
	return nullptr;
}

inline double typeValue(QQuickItem* header, const char* expression)
{
	QQmlExpression read(qmlContext(header), header, QString::fromLatin1(expression));
	return read.evaluate().toDouble();
}

// Every fault found, one line each; empty when the header passes.
// scrolls: the table is wider than its view and keeps the columns after a
// line; pictures: a directory for rest, hover and drag, empty for none.
inline QStringList check(QQuickWindow* window, QQuickItem* header, const QString& panel, bool scrolls = false,
                         const QString& pictures = qEnvironmentVariable("COLUMN_PICTURES"))
{
	// The window the header is in, not the program's first.
	window = header->window() ? header->window() : window;
	// A panel a program keeps beneath another is brought up while it is tried.
	QList<std::pair<QQuickItem*, double>> raised;
	for (auto* item = header->parentItem(); item; item = item->parentItem())
		if (item->z() < 0) {
			raised.append({item, item->z()});
			item->setZ(1000);
		}
	const auto lower = qScopeGuard([&raised] {
		for (const auto& [item, z] : raised)
			item->setZ(z);
	});
	QStringList faults;
	auto fault = [&](const QString& words) { faults << panel + QStringLiteral(": ") + words; };
	auto wait = [] { QTest::qWait(30); };
	auto* layout = header->property("layout").value<QObject*>();
	if (!layout)
		return {panel + QStringLiteral(": no layout")};
	QVariantMap saved;
	QMetaObject::invokeMethod(layout, "state", Q_RETURN_ARG(QVariantMap, saved));
	auto restore = [&] {
		bool done = false;
		QMetaObject::invokeMethod(layout, "restore", Q_RETURN_ARG(bool, done), Q_ARG(QVariantMap, saved));
		wait();
	};
	const double middle = std::floor(header->height() / 2);
	auto inWindow = [window](QPoint point) {
		point.setX(std::clamp(point.x(), 0, window->width() - 1));
		return point;
	};
	auto at = [&](double x) { return inWindow(header->mapToScene(QPointF(x, middle)).toPoint()); };
	auto picture = [&](const QString& name) {
		if (pictures.isEmpty())
			return;
		QDir().mkpath(pictures);
		const QRectF strip(header->mapToScene(QPointF(0, 0)), QSizeF(header->width(), header->height() + 90));
		window->grabWindow()
		    .copy(strip.toAlignedRect().intersected(QRect(0, 0, window->width(), window->height())))
		    .save(pictures + QLatin1Char('/') + panel + QLatin1Char('-') + name + QStringLiteral(".png"));
	};
	QTest::mouseMove(window, QPoint(1, window->height() - 2));
	wait();
	const auto first = cellsOf(header);
	const int lines = int(first.size()) - (scrolls ? 0 : 1);
	if (lines < 1)
		return {panel + QStringLiteral(": fewer than two columns")};
	picture(QStringLiteral("rest"));
	// What of the header is in view: a scrolling table clips it.
	auto* parent = header->parentItem();
	const double reach = parent && parent->clip() ? std::min(header->width(), parent->width() - header->x()) : header->width();
	QFont font = QGuiApplication::font();
	font.setPointSizeF(typeValue(header, "Type.caption"));
	const QFontMetricsF metrics(font);

	// The lines are drawn before the pointer comes near.
	for (int k = 0; k < lines; ++k) {
		const double x = lineOf(first, k);
		if (x < 1 || x > reach - 1)
			continue;
		auto* line = findItem(header, QStringLiteral("columnLine_%1").arg(k));
		if (!line || !line->isVisible() || line->width() != 1 || std::abs(line->height() - header->height()) > 0.5 ||
		    std::abs(line->x() - x) > 1)
			fault(QStringLiteral("no line drawn after %1").arg(first[k].id));
	}

	for (int k = 0; k < lines; ++k) {
		const auto before = cellsOf(header);
		const double spare = header->property("spare").toDouble();
		if (k + (scrolls ? 0 : 1) >= before.size())
			break;
		const double start = lineOf(before, k);
		if (start < 1 || start > reach - 1)
			continue;
		const auto name = QStringLiteral("%1|%2").arg(before[k].id, k + 1 < before.size() ? before[k + 1].id : QString());
		const QPoint press = at(start);
		QTest::mouseMove(window, press + QPoint(0, 1));
		QTest::mouseMove(window, press);
		wait();
		if (window->cursor().shape() != Qt::SizeHorCursor)
			fault(name + QStringLiteral(": no resize cursor on the line"));
		if (k == 0)
			picture(QStringLiteral("hover"));
		// The zone: 5 px off the line still takes it, the middle of a title never.
		if (before[k].width >= 30) {
			QTest::mouseMove(window, at(start - 5));
			wait();
			if (window->cursor().shape() != Qt::SizeHorCursor)
				fault(name + QStringLiteral(": the zone is under 5 px on the left"));
			QTest::mouseMove(window, at(before[k].x + before[k].width / 2));
			wait();
			if (window->cursor().shape() == Qt::SizeHorCursor)
				fault(name + QStringLiteral(": the zone covers the title's middle"));
		}
		QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, press);
		auto to = [&](int dx) {
			QTest::mouseMove(window, inWindow(press + QPoint(dx, 0)));
			wait();
			const auto now = cellsOf(header);
			return k < now.size() && now.size() == before.size() ? lineOf(now, k) : -1e9;
		};
		// The first pixels move it already: no threshold.
		const double near3 = to(3), back3 = to(-3);
		if (std::abs(near3 - start - 3) > 1 && std::abs(back3 - start + 3) > 1)
			fault(name + QStringLiteral(": 3 px of the pointer move the line by %1 / %2").arg(near3 - start).arg(back3 - start));
		const double high = to(900), low = to(-900);
		// What the line can be given: on each side the nearest column with
		// room gives, and with wide figures that may be less than 8 px.
		auto gives = [&](int from, int step) {
			for (int i = from; i >= 0 && i < before.size(); i += step) {
				const auto& cell = before[i];
				const double room = cell.width - std::max(cell.least, std::ceil(metrics.horizontalAdvance(cell.title)));
				if ((cell.resizable || cell.flex) && !cell.fixed && room > 0.5)
					return room;
			}
			return 0.0;
		};
		const double room = scrolls ? 9 : gives(k, -1) + gives(k + 1, 1) + std::max(0.0, spare);
		if (high - low < std::min(8.0, room - 1))
			fault(name + QStringLiteral(": the line does not move (%1..%2)").arg(low - start).arg(high - start));
		double worst = 0;
		for (int dx : {2, 7, 19, 41, 0, -4, -11, -23, -57, -5, 13}) {
			const double want = std::clamp(start + dx, std::min(low, high), std::max(low, high));
			worst = std::max(worst, std::abs(to(dx) - want));
		}
		if (worst > 1)
			fault(name + QStringLiteral(": the line leaves the pointer by %1 px").arg(worst));
		// What moved, at both ends of the drag.
		for (int dx : {900, -900, -17, 17}) {
			to(dx);
			const auto now = cellsOf(header);
			if (now.size() != before.size()) {
				fault(name + QStringLiteral(": a column came or went during the drag (dx %1)").arg(dx));
				continue;
			}
			const double delta = lineOf(now, k) - start;
			for (int i = 0; i < now.size(); ++i) {
				if (now[i].title.size() && now[i].width + 0.5 < std::min(before[i].width, metrics.horizontalAdvance(now[i].title)))
					fault(name + QStringLiteral(": %1 goes under its title (%2 px, dx %3)").arg(now[i].id).arg(now[i].width).arg(dx));
			}
			for (int j = 0; j < lines; ++j) {
				if (j == k)
					continue;
				const double moved = lineOf(now, j) - lineOf(before, j);
				if (scrolls) {
					if (std::abs(moved - (j < k ? 0 : delta)) > 1)
						fault(name + QStringLiteral(": line %1 moved by %2, not %3").arg(j).arg(moved).arg(j < k ? 0 : delta));
					continue;
				}
				// A column that could not give - at its least, or a fixed
				// glyph - rides with the line while the next one gives; and past
				// the last column's least the free room after it is taken.
				bool rides = true;
				for (int c = std::min(j, k) + 1; c <= std::max(j, k); ++c)
					rides = rides && (before[c].fixed || !before[c].resizable ||
					                  before[c].width - std::max(before[c].least, metrics.horizontalAdvance(before[c].title)) <= 1.5);
				const bool intoSpare = j > k && spare > 0 && moved > 0 && moved <= delta + 1;
				if (std::abs(moved) > 1 && !(rides && std::abs(moved - delta) <= 1) && !intoSpare)
					fault(name + QStringLiteral(": line %1 (%2) moved by %3").arg(j).arg(before[j].id).arg(moved));
			}
		}
		// Esc during the drag puts the widths back.
		to(-31);
		// The guide lies over the rows from the header down, unbroken.
		if (auto* guide = findItem(header, QStringLiteral("columnResizeGuide"))) {
			const auto shot = window->grabWindow();
			const QPoint top = guide->mapToScene(QPointF(0, header->height() / 2)).toPoint();
			const int end = std::min({shot.height(), int(guide->mapToScene(QPointF(0, guide->height())).y()), top.y() + 200});
			int broken = 0;
			for (int y = top.y(); y < end - 1 && shot.rect().contains(top.x(), y); ++y)
				broken += shot.pixel(top.x(), y) != shot.pixel(top);
			if (!guide->isVisible() || broken > 0)
				fault(name + QStringLiteral(": the guide is hidden over %1 px of the rows").arg(broken));
		}
		if (k == 0)
			picture(QStringLiteral("drag"));
		QTest::keyClick(window, Qt::Key_Escape);
		wait();
		auto same = [&](const QList<Cell>& now) {
			if (now.size() != before.size())
				return false;
			for (int i = 0; i < now.size(); ++i)
				if (std::abs(now[i].x - before[i].x) > 1 || std::abs(now[i].width - before[i].width) > 1)
					return false;
			return true;
		};
		if (!same(cellsOf(header)))
			fault(name + QStringLiteral(": Esc does not put the width back"));
		QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, inWindow(press + QPoint(-31, 0)));
		wait();
		if (!same(cellsOf(header)))
			fault(name + QStringLiteral(": the release after Esc changes the widths"));
		restore();
		// A click on a line changes nothing.
		QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 20);
		QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, press);
		wait();
		if (!same(cellsOf(header)))
			fault(name + QStringLiteral(": a click changes the widths"));
		// Dragged, then double-clicked: a column of the line fits again.
		auto widths = [&] {
			QVariantMap state;
			QMetaObject::invokeMethod(layout, "state", Q_RETURN_ARG(QVariantMap, state));
			return state.value(QStringLiteral("widths")).toMap();
		};
		QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 20);
		QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, press);
		const double low2 = to(-13);
		const int dx = std::abs(low2 - start) > 4 ? -13 : 13;
		const double landed = to(dx);
		QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, inWindow(press + QPoint(dx, 0)));
		wait();
		const auto sized = widths();
		QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 20);
		QTest::mouseDClick(window, Qt::LeftButton, Qt::NoModifier, at(landed));
		wait();
		if (std::abs(landed - start) > 4 && widths().size() >= sized.size())
			fault(name + QStringLiteral(": a double-click fits nothing (%1 widths kept)").arg(widths().size()));
		restore();
		QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 20);
	}
	QTest::mouseMove(window, QPoint(1, window->height() - 2));
	wait();
	return faults;
}

// Prints what was found and says whether the header passed.
inline bool passes(QQuickWindow* window, QQuickItem* header, const QString& panel, bool scrolls = false)
{
	const auto faults = check(window, header, panel, scrolls);
	for (const auto& fault : faults)
		std::fprintf(stderr, "column sizing: %s\n", qPrintable(fault));
	std::fprintf(stderr, "column sizing: %s %s\n", qPrintable(panel), faults.isEmpty() ? "ok" : "FAILS");
	return faults.isEmpty() || qEnvironmentVariableIsSet("COLUMN_REPORT_ONLY");
}
} // namespace column_sizing
