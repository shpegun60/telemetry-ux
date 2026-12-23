// The Plot's curves drawn by the GPU on the render thread (PL-2). Qt-only. MIT.
#include "TraceCurves.hpp"

#include <QtCanvasPainter/QCanvasPainter>
#include <QtCanvasPainter/QCanvasPainterItemRenderer>
#include <QtGui/QPainter>
#include <QtGui/QPen>

namespace telemetry::ux {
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
				painter->drawPolyline(line.constData(), int(line.size()));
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

namespace {
class Renderer final : public QCanvasPainterItemRenderer {
protected:
	void synchronizeData(QCanvasPainterItem* item) override
	{
		curves_ = static_cast<TraceCurves*>(item)->curves();
	}

	void paint(QCanvasPainter* p) override
	{
		if (!curves_)
			return;
		for (const auto& curve : *curves_) {
			p->save();
			p->setClipRect(curve.clip);
			p->setStrokeStyle(curve.color);
			p->setFillStyle(curve.color);
			p->setLineWidth(curve.width);
			p->setLineCap(QCanvasPainter::LineCap::Round);
			p->setLineJoin(QCanvasPainter::LineJoin::Round);
			for (const auto& line : curve.lines) {
				if (line.isEmpty())
					continue;
				p->beginPath();
				if (line.size() == 1) {
					p->circle(line.front(), curve.width / 2);
					p->fill();
					continue;
				}
				p->moveTo(line.front());
				for (qsizetype i = 1; i < line.size(); ++i)
					p->lineTo(line[i]);
				p->stroke();
			}
			if (!curve.bars.isEmpty()) {
				p->beginPath();
				for (const auto& bar : curve.bars)
					p->rect(bar);
				p->fill();
			}
			if (!curve.dots.isEmpty()) {
				p->setStrokeStyle(curve.dotRing);
				p->setLineWidth(1);
				for (const auto& dot : curve.dots) {
					p->beginPath();
					p->circle(dot, 2.5);
					p->fill();
					p->stroke();
				}
			}
			if (curve.end) {
				p->beginPath();
				p->circle(*curve.end, 2.5);
				p->setStrokeStyle(curve.color);
				p->setLineWidth(1.5);
				p->stroke();
			}
			p->restore();
		}
	}

private:
	std::shared_ptr<const TraceCurveList> curves_;
};
} // namespace

TraceCurves::TraceCurves(QQuickItem* parent)
    : QCanvasPainterItem(parent)
{
	// Over the grid: a clear background, blended (the default is opaque black).
	setFillColor(Qt::transparent);
	setAlphaBlending(true);
}

void TraceCurves::setCurves(std::shared_ptr<const TraceCurveList> curves)
{
	curves_ = std::move(curves);
	update();
}

QCanvasPainterItemRenderer* TraceCurves::createItemRenderer() const
{
	return new Renderer;
}
} // namespace telemetry::ux
