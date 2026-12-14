/*
 * @file TelemetryArrayView.hpp
 * @brief Draws an array against its index: a line, or a bar for each number.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * The graph of a TelemetryArrayPlot, which gives it its colours and says what
 * stands at the cursor. Each column of pixels is drawn from the least to the
 * greatest of its numbers, so a peak one sample wide is never lost. The value
 * axis widens at once and narrows only when the numbers have been small for a
 * while, so a live signal does not shake it.
 */
#ifndef TELEMETRY_UX_TELEMETRY_ARRAY_VIEW_HPP
#define TELEMETRY_UX_TELEMETRY_ARRAY_VIEW_HPP
#pragma once
#include "TelemetryArray.hpp"
#include <QtGui/QColor>
#include <QtGui/QFont>
#include <QtQuick/QQuickPaintedItem>

namespace telemetry::ux {

class TelemetryArrayView : public QQuickPaintedItem {
	Q_OBJECT
	QML_ELEMENT
	Q_PROPERTY(telemetry::ux::TelemetryArray* array READ array WRITE setArray NOTIFY arrayChanged)
	// Where each number stands: first + index * step, in stepUnit.
	Q_PROPERTY(double first READ first WRITE setFirst NOTIFY placesChanged)
	Q_PROPERTY(double step READ step WRITE setStep NOTIFY placesChanged)
	Q_PROPERTY(QString stepUnit READ stepUnit WRITE setStepUnit NOTIFY placesChanged)
	Q_PROPERTY(Form form READ form WRITE setForm NOTIFY formChanged)
	// The value axis: fitted to the numbers where undefined.
	Q_PROPERTY(QVariant from READ from WRITE setFrom NOTIFY spanChanged)
	Q_PROPERTY(QVariant to READ to WRITE setTo NOTIFY spanChanged)
	Q_PROPERTY(QColor curveColor MEMBER curveColor_ NOTIFY styleChanged)
	Q_PROPERTY(QColor gridColor MEMBER gridColor_ NOTIFY styleChanged)
	Q_PROPERTY(QColor labelColor MEMBER labelColor_ NOTIFY styleChanged)
	Q_PROPERTY(QColor cursorColor MEMBER cursorColor_ NOTIFY styleChanged)
	Q_PROPERTY(QFont font MEMBER font_ NOTIFY styleChanged)
	// The number the cursor stands at, -1 for none, and what it says there:
	// "12.5 ms · 3.21 V".
	Q_PROPERTY(int cursor READ cursor WRITE setCursor NOTIFY cursorChanged)
	Q_PROPERTY(QString cursorText READ cursorText NOTIFY cursorTextChanged)
public:
	enum Form { Line, Bars };
	Q_ENUM(Form)
	explicit TelemetryArrayView(QQuickItem* parent = nullptr);
	TelemetryArray* array() const;
	void setArray(TelemetryArray* array);
	double first() const;
	void setFirst(double first);
	double step() const;
	void setStep(double step);
	QString stepUnit() const;
	void setStepUnit(const QString& unit);
	Form form() const;
	void setForm(Form form);
	QVariant from() const;
	void setFrom(const QVariant& from);
	QVariant to() const;
	void setTo(const QVariant& to);
	int cursor() const;
	void setCursor(int index);
	QString cursorText() const;
	// The number nearest to a place on the item, -1 with none.
	Q_INVOKABLE int indexAt(double x) const;
	// The value axis as it is drawn.
	Q_INVOKABLE double axisLow() const;
	Q_INVOKABLE double axisHigh() const;
	void paint(QPainter* painter) override;

Q_SIGNALS:
	void arrayChanged();
	void placesChanged();
	void formChanged();
	void spanChanged();
	void styleChanged();
	void cursorChanged();
	void cursorTextChanged();

private:
	struct Scale {
		double unit = 1; // what a shown place is multiplied by
		QString name;    // "ms"
	};
	void fit();
	void sayCursor();
	[[nodiscard]] QRectF area() const;
	[[nodiscard]] Scale scale() const;
	[[nodiscard]] double placeOf(const QRectF& plot, double index) const;

	QPointer<TelemetryArray> array_;
	QString stepUnit_, cursorText_;
	QVariant from_, to_;
	QColor curveColor_{Qt::cyan}, gridColor_{Qt::darkGray}, labelColor_{Qt::gray}, cursorColor_{Qt::white};
	QFont font_;
	double first_ = 0, step_ = 1, low_ = 0, high_ = 1;
	int cursor_ = -1, small_ = 0;
	Form form_ = Line;
	bool fitted_ = false;
};

} // namespace telemetry::ux
#endif
