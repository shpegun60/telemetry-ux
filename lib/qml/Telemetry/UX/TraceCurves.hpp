// The Plot's curves drawn by the GPU on the render thread (PL-2). Qt-only. MIT.
#ifndef TELEMETRY_UX_TRACE_CURVES_HPP
#define TELEMETRY_UX_TRACE_CURVES_HPP
#pragma once

#include <QtCanvasPainter/QCanvasPainterItem>
#include <QtCore/QPointF>
#include <QtCore/QRectF>
#include <QtCore/QVector>
#include <QtGui/QColor>
#include <memory>
#include <optional>
#include <vector>

class QPainter;

namespace telemetry::ux {
// One curve as the Plot draws it, in item coordinates: raw polylines, or a bar
// per pixel column once there are more readings than pixels; its measurement
// dots; the open circle that ends a value no longer watched.
struct TraceCurve {
	QColor color;
	qreal width = 1.8;
	// The numbers' area, or the curve's lane while stacked.
	QRectF clip;
	// Each run between gaps; a run of one reading is a dot the pen's width.
	std::vector<QVector<QPointF>> lines;
	QVector<QRectF> bars;
	QVector<QPointF> dots;
	QColor dotRing;
	std::optional<QPointF> end;
};
using TraceCurveList = std::vector<TraceCurve>;

// The curves with QPainter, as TraceView drew them before PL-2: the software
// scene graph has no GPU, and the checks run on it.
void paintCurves(QPainter* painter, const TraceCurveList& curves);

// A child of TraceView over its grid and under its overlay, the same size: the
// GUI thread hands it the composed curves and the render thread strokes them,
// so a frame of many readings no longer holds the GUI thread while it is drawn.
class TraceCurves : public QCanvasPainterItem {
	Q_OBJECT
public:
	explicit TraceCurves(QQuickItem* parent = nullptr);
	// Shared, never copied: the renderer takes the pointer in its sync.
	void setCurves(std::shared_ptr<const TraceCurveList> curves);
	[[nodiscard]] std::shared_ptr<const TraceCurveList> curves() const { return curves_; }

protected:
	QCanvasPainterItemRenderer* createItemRenderer() const override;

private:
	std::shared_ptr<const TraceCurveList> curves_;
};
} // namespace telemetry::ux

#endif
