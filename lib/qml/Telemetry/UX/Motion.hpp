/*
 * @file Motion.hpp
 * @brief Whether the interface moves, and how long each movement takes (DD-1).
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * One place for the library's motion: `reduced` follows Windows' "Animation
 * effects" (SPI_GETCLIENTAREAANIMATION), read at start and again when the
 * system says a setting changed; a host may set it to override the system
 * and reset it to follow the system again. Every panel's `reducedMotion`
 * defaults to it. With it on nothing moves: every state appears at once.
 *
 * The durations are the design's (qt-ui-design: small 100-150 ms, medium
 * 200-300 ms, never past 500): a drag's lift, a target's landing slot
 * entering and leaving, the rows a drop adds settling in, the source's fill
 * going, a refused drop's ghost travelling back, a ghost vanishing where it
 * was released, and the one-time flash of a time that changed. Motion never
 * carries information alone. A host calls registerQmlTypes() first.
 */
#ifndef TELEMETRY_UX_MOTION_HPP
#define TELEMETRY_UX_MOTION_HPP
#pragma once

#include <QtCore/QObject>
#include <QtCore/QPointF>
#include <QtCore/QPointer>
#include <QtCore/QUrl>
#include <QtQml/qqmlregistration.h>
#include <memory>

namespace telemetry::ux {
class Motion : public QObject {
	Q_OBJECT
	QML_ELEMENT
	QML_SINGLETON
	// Nothing moves: the system's setting, or the host's while it sets one.
	Q_PROPERTY(bool reduced READ reduced WRITE setReduced RESET resetReduced NOTIFY reducedChanged)
	// What the system says, whatever the host set.
	Q_PROPERTY(bool systemReduced READ systemReduced NOTIFY reducedChanged)
	// Whether the host overrides the system.
	Q_PROPERTY(bool overridden READ overridden NOTIFY reducedChanged)
	Q_PROPERTY(int lift READ lift CONSTANT)
	Q_PROPERTY(int enter READ enter CONSTANT)
	Q_PROPERTY(int leave READ leave CONSTANT)
	Q_PROPERTY(int settle READ settle CONSTANT)
	Q_PROPERTY(int fade READ fade CONSTANT)
	Q_PROPERTY(int travel READ travel CONSTANT)
	Q_PROPERTY(int vanish READ vanish CONSTANT)
	Q_PROPERTY(int flash READ flash CONSTANT)
	// The last drop a target refused (DD-1), for the drag's source: where it
	// was released, in screen pixels, in which window, and the badge's
	// picture; serial moves with each.
	Q_PROPERTY(int refusalSerial READ refusalSerial NOTIFY refusalChanged)
	Q_PROPERTY(QPointF refusalPoint READ refusalPoint NOTIFY refusalChanged)
	Q_PROPERTY(QObject* refusalWindow READ refusalWindow NOTIFY refusalChanged)
	// The window a drag of rows started from, while it lasts; null otherwise.
	Q_PROPERTY(QObject* dragWindow READ dragWindow WRITE setDragWindow NOTIFY dragChanged)

public:
	explicit Motion(QObject* parent = nullptr);
	~Motion() override;

	bool reduced() const noexcept;
	void setReduced(bool reduced);
	void resetReduced();
	bool systemReduced() const noexcept;
	bool overridden() const noexcept;
	static constexpr int lift() noexcept { return 100; }
	static constexpr int enter() noexcept { return 120; }
	static constexpr int leave() noexcept { return 100; }
	static constexpr int settle() noexcept { return 200; }
	static constexpr int fade() noexcept { return 150; }
	static constexpr int travel() noexcept { return 250; }
	static constexpr int vanish() noexcept { return 150; }
	static constexpr int flash() noexcept { return 400; }
	int refusalSerial() const noexcept;
	QPointF refusalPoint() const noexcept;
	QObject* refusalWindow() const noexcept;
	QObject* dragWindow() const noexcept;
	void setDragWindow(QObject* window);
	// A target refused a drop released at point (screen pixels) in window.
	Q_INVOKABLE void noteRefusal(QPointF point, QObject* window);
	// Reads the system's setting again (the filter does it on a change).
	Q_INVOKABLE void refresh();

Q_SIGNALS:
	void reducedChanged();
	void refusalChanged();
	void dragChanged();

private:
	struct Filter;
	bool system_ = false;
	int override_ = -1;
	int refusalSerial_ = 0;
	QPointF refusalPoint_;
	QPointer<QObject> refusalWindow_, dragWindow_;
	std::unique_ptr<Filter> filter_;
};
} // namespace telemetry::ux
#endif
