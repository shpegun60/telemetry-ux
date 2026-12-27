// Who writes a plot's readings into a file where the plot has not every one of them
// itself: a recording's own (RecordedTraces). MIT.
#ifndef TELEMETRY_UX_VALUES_SAVER_HPP
#define TELEMETRY_UX_VALUES_SAVER_HPP
#pragma once
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtQml/qqmlregistration.h>

namespace telemetry::ux {

// One file at a time, in the background; it is there whole when finished() says so, and
// not at all otherwise. All of it may still change.
class ValuesSaver : public QObject {
	Q_OBJECT
	QML_ELEMENT
	QML_UNCREATABLE("A recording's traces have it.")
	// How much of the file is written, 0 to 1; -1 while none is.
	Q_PROPERTY(double saving READ saving NOTIFY changed)
	// The file being written, or the last one, by its whole path; its rows and its size in bytes.
	Q_PROPERTY(QString file READ file NOTIFY changed)
	Q_PROPERTY(double rows READ rows NOTIFY changed)
	Q_PROPERTY(double bytes READ bytes NOTIFY changed)
	// About so many seconds are left; -1 while that is not known.
	Q_PROPERTY(double secondsLeft READ secondsLeft NOTIFY changed)
public:
	using QObject::QObject;
	[[nodiscard]] virtual double saving() const = 0;
	[[nodiscard]] virtual QString file() const = 0;
	[[nodiscard]] virtual double rows() const = 0;
	[[nodiscard]] virtual double bytes() const = 0;
	[[nodiscard]] virtual double secondsLeft() const = 0;
	// Every reading of the plotted values between two times of the traces' own axis, both of
	// them included. Few of them (brief) are waited for a moment, so that the file is there when
	// this returns. Empty when it has begun, else why not.
	virtual QString save(const QString& file, qint64 fromNs, qint64 throughNs, bool brief) = 0;
	// Nothing of it is left; finished() says so.
	Q_INVOKABLE virtual void cancel() = 0;

Q_SIGNALS:
	void changed();
	// The file is there, or problem says in words why it is not.
	void finished(const QString& file, const QString& problem);
};

} // namespace telemetry::ux
#endif
