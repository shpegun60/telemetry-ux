// One frame of the Plot as QPainter calls, recorded where it is composed and replayed where it is drawn. MIT.
#ifndef TELEMETRY_UX_TRACE_FRAME_HPP
#define TELEMETRY_UX_TRACE_FRAME_HPP
#pragma once

#include <QtCore/QPointF>
#include <QtCore/QRectF>
#include <QtCore/QString>
#include <QtCore/QVector>
#include <QtGui/QBrush>
#include <QtGui/QColor>
#include <QtGui/QFont>
#include <QtGui/QPainter>
#include <QtGui/QPen>
#include <functional>
#include <optional>
#include <vector>

namespace telemetry::ux {
// TraceView composes its frame on the GUI thread, in updatePolish(), and paint()
// only replays it (PL-2): composing reads the rings, fits the axes and lays out
// every lane, and none of that has to happen while the scene graph holds the
// GUI thread for its sync. Only the calls TraceView makes are here, each taking
// its arguments by value.
class TraceFrame {
public:
	void clear()
	{
		ops_.clear();
		blank_ = true;
	}
	[[nodiscard]] bool empty() const noexcept { return ops_.empty(); }
	// Nothing drawn: only the pens and clips to draw with.
	[[nodiscard]] bool blank() const noexcept { return blank_; }
	[[nodiscard]] std::size_t size() const noexcept { return ops_.size(); }
	void replay(QPainter* painter) const
	{
		for (const auto& op : ops_)
			op(painter);
	}

	void save() { record([](QPainter* p) { p->save(); }); }
	void restore() { record([](QPainter* p) { p->restore(); }); }
	void setPen(const QPen& pen) { record([pen](QPainter* p) { p->setPen(pen); }); }
	void setPen(const QColor& color) { record([color](QPainter* p) { p->setPen(color); }); }
	void setPen(Qt::PenStyle style) { record([style](QPainter* p) { p->setPen(style); }); }
	void setBrush(const QBrush& brush) { record([brush](QPainter* p) { p->setBrush(brush); }); }
	void setFont(const QFont& font) { record([font](QPainter* p) { p->setFont(font); }); }
	void setRenderHint(QPainter::RenderHint hint, bool on = true)
	{
		record([hint, on](QPainter* p) { p->setRenderHint(hint, on); });
	}
	void setClipRect(const QRectF& rect) { record([rect](QPainter* p) { p->setClipRect(rect); }); }
	void setClipping(bool on) { record([on](QPainter* p) { p->setClipping(on); }); }

	void drawLine(const QPointF& from, const QPointF& to) { mark([from, to](QPainter* p) { p->drawLine(from, to); }); }
	void drawRect(const QRectF& rect) { mark([rect](QPainter* p) { p->drawRect(rect); }); }
	void fillRect(const QRectF& rect, const QColor& color)
	{
		mark([rect, color](QPainter* p) { p->fillRect(rect, color); });
	}
	void drawRects(const QRectF* rects, int count)
	{
		QVector<QRectF> all(rects, rects + count);
		mark([all = std::move(all)](QPainter* p) { p->drawRects(all.constData(), int(all.size())); });
	}
	void drawRoundedRect(const QRectF& rect, qreal x, qreal y)
	{
		mark([rect, x, y](QPainter* p) { p->drawRoundedRect(rect, x, y); });
	}
	void drawText(const QRectF& rect, int flags, const QString& text)
	{
		mark([rect, flags, text](QPainter* p) { p->drawText(rect, flags, text); });
	}
	void drawText(const QPointF& at, const QString& text) { mark([at, text](QPainter* p) { p->drawText(at, text); }); }
	void drawEllipse(const QPointF& centre, qreal rx, qreal ry)
	{
		mark([centre, rx, ry](QPainter* p) { p->drawEllipse(centre, rx, ry); });
	}
	void drawPoint(const QPointF& at) { mark([at](QPainter* p) { p->drawPoint(at); }); }
	void drawPolyline(const QPointF* points, int count)
	{
		QVector<QPointF> all(points, points + count);
		mark([all = std::move(all)](QPainter* p) { p->drawPolyline(all.constData(), int(all.size())); });
	}

private:
	void record(std::function<void(QPainter*)> op) { ops_.push_back(std::move(op)); }
	void mark(std::function<void(QPainter*)> op)
	{
		blank_ = false;
		record(std::move(op));
	}
	std::vector<std::function<void(QPainter*)>> ops_;
	bool blank_ = true;
};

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

// The curves with QPainter, where no GPU strokes them: on the software scene graph, which the checks
// run on, and in a UX built without Qt Canvas Painter (TELEMETRY_UX_BUILD_CANVAS_PAINTER).
void paintCurves(QPainter* painter, const TraceCurveList& curves);
} // namespace telemetry::ux

#endif
