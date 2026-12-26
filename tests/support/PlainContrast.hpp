// Whether every text of a panel can be read in a window that is not TelemetryWindow: each
// against the pixels it stands on, by WCAG 2.2's contrast, 4.5:1. A plain ApplicationWindow
// gives its controls the desktop's palette, dark letters as a rule, and the panels' ground
// is dark. A control that is off is not counted, as WCAG does not, nor a mark without a
// letter or a digit, the "-" where there is nothing to say. MIT.
#ifndef TELEMETRY_TESTS_PLAIN_CONTRAST_HPP
#define TELEMETRY_TESTS_PLAIN_CONTRAST_HPP
#pragma once
#include <QtCore/QHash>
#include <QtCore/QStringList>
#include <QtGui/QColor>
#include <QtGui/QImage>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtTest/QTest>
#include <algorithm>
#include <cmath>
#include <functional>

namespace plain_contrast {
inline double luminance(const QColor& color)
{
	const auto part = [](double value) { return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4); };
	return 0.2126 * part(color.redF()) + 0.7152 * part(color.greenF()) + 0.0722 * part(color.blueF());
}

inline double ratio(const QColor& one, const QColor& other)
{
	const double first = luminance(one), second = luminance(other);
	return (std::max(first, second) + 0.05) / (std::min(first, second) + 0.05);
}

// How many texts were looked at, and those under 4.5:1 with their colours.
struct Found {
	int looked = 0;
	QStringList unreadable;
};

inline Found look(QQuickWindow* window, QQuickItem* root)
{
	Found found;
	const auto picture = window->grabWindow().convertToFormat(QImage::Format_RGB32);
	const double scale = double(picture.width()) / window->width();
	const std::function<void(QQuickItem*, QRectF, double)> walk = [&](QQuickItem* item, QRectF seen, double opacity) {
		if (!item->isVisible() || !item->isEnabled())
			return;
		opacity *= item->opacity();
		// Faded away: nobody is meant to read it.
		if (opacity < 0.05)
			return;
		const QRectF place = item->mapRectToScene(QRectF(0, 0, item->width(), item->height()));
		if (item->clip())
			seen &= place;
		const auto text = item->property("text").toString();
		const auto color = item->property("color").value<QColor>();
		const auto part = place & seen;
		const bool words = std::any_of(text.cbegin(), text.cend(), [](QChar each) { return each.isLetterOrNumber(); });
		if (words && color.isValid() && item->property("contentWidth").toDouble() > 0 && part.width() >= 4 && part.height() >= 6) {
			// The colour most of its place has is what it stands on.
			const auto pixels = QRectF(part.topLeft() * scale, part.size() * scale).toRect() & picture.rect();
			QHash<QRgb, int> counts;
			for (int y = pixels.top(); y <= pixels.bottom(); ++y)
				for (int x = pixels.left(); x <= pixels.right(); ++x)
					++counts[picture.pixel(x, y) | 0xff000000];
			const auto most = std::max_element(counts.cbegin(), counts.cend());
			if (most != counts.cend()) {
				const QColor ground(most.key());
				const double alpha = color.alphaF() * opacity;
				const auto over = [alpha](double letter, double under) { return letter * alpha + under * (1 - alpha); };
				const auto letter = QColor::fromRgbF(float(over(color.redF(), ground.redF())), float(over(color.greenF(), ground.greenF())),
				                                     float(over(color.blueF(), ground.blueF())));
				++found.looked;
				if (const auto value = ratio(letter, ground); value < 4.5)
					found.unreadable << QStringLiteral("%1: '%2' %3 on %4, %5:1")
					                        .arg(item->objectName().isEmpty() ? QString::fromLatin1(item->metaObject()->className()) : item->objectName(),
					                             text.left(40), letter.name(), ground.name())
					                        .arg(value, 0, 'f', 1);
			}
		}
		for (auto* child : item->childItems())
			walk(child, seen, opacity);
	};
	walk(root, QRectF(0, 0, window->width(), window->height()), 1);
	return found;
}

// The same once nothing fades in or out any more: an accent over a new time does, for a moment.
inline Found settled(QQuickWindow* window, QQuickItem* root)
{
	auto found = look(window, root);
	for (int again = 0; again < 10 && !found.unreadable.isEmpty(); ++again) {
		QTest::qWait(300);
		found = look(window, root);
	}
	return found;
}
} // namespace plain_contrast
#endif
