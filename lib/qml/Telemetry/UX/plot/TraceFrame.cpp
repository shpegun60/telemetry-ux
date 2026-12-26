// The Plot's curves drawn by the processor. MIT.
#include <Telemetry/UX/TraceFrame.hpp>
#include <algorithm>
#include <cmath>

namespace telemetry::ux {
namespace {
// QPainter takes many times longer for one line with soft edges than for its
// parts, up to ten for a lively one, so a line is drawn a strip of the picture
// at a time. A strip is whole pixels and the clip gives each pixel to one of
// them: the picture is the whole line's, where parts that only met end to end
// would paint their soft edges twice and show a dot at every meeting.
void paintLine(QPainter* painter, const QVector<QPointF>& line, qreal width, const QRectF& clip)
{
	const QTransform device = painter->deviceTransform();
	const qreal scale = device.m11();
	// A line of one pixel is quick whole; strips need the readings in the order
	// of time, and a picture that is not turned.
	if (width * scale <= 1 || device.type() > QTransform::TxScale ||
	    !std::is_sorted(line.begin(), line.end(), [](const QPointF& a, const QPointF& b) { return a.x() < b.x(); })) {
		painter->drawPolyline(line.constData(), int(line.size()));
		return;
	}
	// 32 pixels: the quickest of 16 to 256, for flat and lively lines.
	const qreal strip = 32 / scale, reach = width / 2 + 2 / scale;
	const qreal first = std::max(clip.left(), line.first().x() - reach), end = std::min(clip.right(), line.last().x() + reach);
	for (qreal left = (std::floor(first * scale + device.dx()) - device.dx()) / scale; left < end; left += strip) {
		auto from = std::lower_bound(line.begin(), line.end(), left - reach, [](const QPointF& point, qreal x) { return point.x() < x; });
		auto to = std::upper_bound(from, line.end(), left + strip + reach, [](qreal x, const QPointF& point) { return x < point.x(); });
		if (from != line.begin())
			--from;
		if (to != line.end())
			++to;
		painter->setClipRect(QRectF(left, clip.top(), strip, clip.height()).intersected(clip));
		painter->drawPolyline(&*from, int(to - from));
	}
	painter->setClipRect(clip);
}
} // namespace

void paintCurves(QPainter* painter, const TraceCurveList& curves)
{
	for (const auto& curve : curves) {
		painter->save();
		painter->setClipRect(curve.clip);
		QPen pen(curve.color, curve.width);
		pen.setCapStyle(Qt::RoundCap);
		pen.setJoinStyle(Qt::RoundJoin);
		painter->setPen(pen);
		for (const auto& line : curve.lines) {
			if (line.size() == 1)
				painter->drawPoint(line.front());
			else if (line.size() > 1)
				paintLine(painter, line, curve.width, curve.clip);
		}
		if (!curve.bars.isEmpty()) {
			painter->save();
			painter->setRenderHint(QPainter::Antialiasing, false);
			painter->setPen(Qt::NoPen);
			painter->setBrush(curve.color);
			painter->drawRects(curve.bars.constData(), int(curve.bars.size()));
			painter->restore();
		}
		if (!curve.dots.isEmpty()) {
			painter->save();
			painter->setPen(QPen(curve.dotRing, 1));
			painter->setBrush(curve.color);
			for (const auto& dot : curve.dots)
				painter->drawEllipse(dot, 2.5, 2.5);
			painter->restore();
		}
		if (curve.end) {
			painter->save();
			painter->setPen(QPen(curve.color, 1.5));
			painter->setBrush(Qt::NoBrush);
			painter->drawEllipse(*curve.end, 2.5, 2.5);
			painter->restore();
		}
		painter->restore();
	}
}
} // namespace telemetry::ux
