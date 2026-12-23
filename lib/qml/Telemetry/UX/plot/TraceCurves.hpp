// The Plot's curves drawn by the GPU on the render thread (PL-2). Qt-only. MIT.
#ifndef TELEMETRY_UX_TRACE_CURVES_HPP
#define TELEMETRY_UX_TRACE_CURVES_HPP
#pragma once

#include <Telemetry/UX/TraceFrame.hpp>
#include <QtCanvasPainter/QCanvasPainterItem>
#include <memory>

namespace telemetry::ux {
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
