/*
 * @file TelemetryTraces.cpp
 * @brief A plot's readings, taken from the session's one reader into the Plot's own traces.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "TelemetryTraces.hpp"
#include "Telling.hpp"
#include <Telemetry/UX/TraceDescription.hpp>
#include <Telemetry/UX/ValueReader.hpp>
#include <QtCore/QTimer>
#include <algorithm>
#include <cmath>
#include <utility>

namespace telemetry::ux {

class TelemetryTraces::Client final : public ReadingClient {
public:
	explicit Client(TelemetryTraces& owner) : owner_(owner)
	{}

	QStringList wantedPaths() const override
	{
		return owner_.drawn_;
	}

	int wantedInterval() const override
	{
		return owner_.interval_;
	}

	void placed(const QList<PathValue>& values) override
	{
		QHash<quint64, QString> paths;
		QHash<QString, bool> states;
		for (const auto& value : values) {
			paths.insert(value.key(), value.path);
			states.insert(value.path, describeTrace(owner_.traces_, value));
		}
		// The time nobody was there to ask is not drawn as if it were read.
		if (values.isEmpty())
			owner_.traces_.breakAll(WatchTraces::PauseReason::Disconnected);
		owner_.traces_.setPaths(++membership_, std::move(paths), std::move(states));
		owner_.later();
	}

	void arrived(const WatchFrame& frame) override
	{
		owner_.traces_.append(frame);
	}

private:
	TelemetryTraces& owner_;
	quint64 membership_ = 0;
};

TelemetryTraces::TelemetryTraces(QObject* parent) : SessionElement(parent), client_(std::make_unique<Client>(*this))
{}

TelemetryTraces::~TelemetryTraces()
{
	if (reader_)
		reader_->remove(*client_);
}

void TelemetryTraces::moved()
{
	if (reader_)
		reader_->remove(*client_);
	// Another device's readings are not these curves'.
	traces_.clear();
	reader_ = session() ? session()->reader() : nullptr;
	if (reader_) {
		reader_->add(*client_);
		connect(session(), &TelemetrySession::stateChanged, this, &TelemetryTraces::later);
		connect(session(), &TelemetrySession::deviceChanged, this, &TelemetryTraces::named);
		named();
	}
	say();
}

// Which device its curves go on with.
void TelemetryTraces::named()
{
	using Identity = integration::qt::ConnectionSession::IdentityState;
	const auto* connection = session() ? session()->connection() : nullptr;
	if (!connection || !connection->ready())
		return;
	const auto state = connection->identityState();
	// One that cannot be read has not said which one it is either.
	traces_.setDevice({connection->deviceId(), connection->deviceName(), {}, state == Identity::Reading || state == Identity::Unreadable},
	                  connection->storage()->inspector.session());
}

void TelemetryTraces::lost()
{
	traces_.breakAll(WatchTraces::PauseReason::Disconnected);
	later();
}

QStringList TelemetryTraces::paths() const
{
	return paths_;
}

void TelemetryTraces::setPaths(const QStringList& paths)
{
	if (paths_ == paths)
		return;
	paths_ = paths;
	const Telling tell(*this);
	draw();
	tell(&TelemetryTraces::pathsChanged);
}

int TelemetryTraces::interval() const
{
	return interval_;
}

void TelemetryTraces::setInterval(int milliseconds)
{
	milliseconds = std::max(1, milliseconds);
	if (interval_ == milliseconds)
		return;
	interval_ = milliseconds;
	if (reader_)
		reader_->later();
	Q_EMIT intervalChanged();
}

WatchTraces* TelemetryTraces::traces()
{
	return &traces_;
}

QString TelemetryTraces::problem() const
{
	return problem_;
}

Status TelemetryTraces::status() const
{
	return status_;
}

QQmlListProperty<TelemetryCurve> TelemetryTraces::curves()
{
	return {this, nullptr, &TelemetryTraces::append, &TelemetryTraces::count, &TelemetryTraces::at, &TelemetryTraces::clear};
}

void TelemetryTraces::append(QQmlListProperty<TelemetryCurve>* list, TelemetryCurve* curve)
{
	auto* self = static_cast<TelemetryTraces*>(list->object);
	if (!curve)
		return;
	self->curves_.append(curve);
	connect(curve, &TelemetryCurve::pathChanged, self, &TelemetryTraces::draw);
	connect(curve, &TelemetryCurve::lookChanged, self, [self, curve] { self->dress(*curve); });
	// After it is gone, not from inside its destructor.
	connect(curve, &QObject::destroyed, self, &TelemetryTraces::draw, Qt::QueuedConnection);
	self->plot();
	self->dress(*curve);
	self->say();
}

qsizetype TelemetryTraces::count(QQmlListProperty<TelemetryCurve>* list)
{
	return static_cast<TelemetryTraces*>(list->object)->curves_.size();
}

TelemetryCurve* TelemetryTraces::at(QQmlListProperty<TelemetryCurve>* list, qsizetype index)
{
	return static_cast<TelemetryTraces*>(list->object)->curves_.value(index);
}

void TelemetryTraces::clear(QQmlListProperty<TelemetryCurve>* list)
{
	auto* self = static_cast<TelemetryTraces*>(list->object);
	const auto gone = std::exchange(self->curves_, {});
	for (const auto& curve : gone)
		if (curve)
			disconnect(curve, nullptr, self, nullptr);
	self->draw();
}

// Every path once, in the order declared.
QStringList TelemetryTraces::wanted() const
{
	auto all = paths_;
	for (const auto& curve : curves_)
		if (curve && !curve->path().isEmpty())
			all.append(curve->path());
	all.removeDuplicates();
	all.removeAll(QString{});
	return all;
}

void TelemetryTraces::draw()
{
	plot();
	say();
}

// The plot's curves are the declared ones: those gone are taken off, the new
// put on in their order, with their look. A look a person gave a curve stays
// until the program gives it another.
void TelemetryTraces::plot()
{
	const auto drawn = wanted().mid(0, WatchTraces::limit);
	if (drawn != drawn_) {
		drawn_ = drawn;
		const auto plotted = traces_.plotted();
		for (const auto& path : plotted)
			if (!drawn.contains(path))
				traces_.unplot(path);
		for (const auto& path : drawn) {
			if (traces_.isPlotted(path))
				continue;
			(void)traces_.plot(path);
			for (const auto& curve : std::as_const(curves_))
				if (curve && curve->path() == path)
					dress(*curve);
		}
		if (reader_)
			reader_->later();
	}
}

void TelemetryTraces::dress(const TelemetryCurve& curve)
{
	if (drawn_.contains(curve.path()))
		(void)traces_.setAppearance(curve.path(), curve.color(), curve.multiplier(), curve.offset());
}

// What a device brings, from a turn of its own.
void TelemetryTraces::later()
{
	if (std::exchange(queued_, true))
		return;
	QTimer::singleShot(0, this, [this] {
		queued_ = false;
		say();
	});
}

void TelemetryTraces::say()
{
	const auto all = wanted();
	QString problem;
	QStringList refused;
	if (all.size() > WatchTraces::limit) {
		problem = tr("%L1 curves are declared; a plot draws %L2.").arg(all.size()).arg(int(WatchTraces::limit));
	} else if (reader_) {
		for (const auto& path : all)
			if (const auto why = reader_->refusal(path); !why.isEmpty()) {
				if (problem.isEmpty())
					problem = why;
				refused.append(path);
			}
	}
	lacks(refused);
	const auto status = !session() || all.isEmpty()      ? Status::Idle
	                    : all.size() > WatchTraces::limit ? Status::Failed
	                    : !session()->connected()         ? Status::NoDevice
	                    : !problem.isEmpty()              ? Status::NoSuchPath
	                                                      : Status::Ok;
	const bool other = std::exchange(problem_, problem) != problem, moved = std::exchange(status_, status) != status;
	const Telling tell(*this);
	tell(&TelemetryTraces::problemChanged, other);
	tell(&TelemetryTraces::statusChanged, moved);
}

TelemetryCurve::TelemetryCurve(QObject* parent) : QObject(parent)
{}

QString TelemetryCurve::path() const
{
	return path_;
}

void TelemetryCurve::setPath(const QString& path)
{
	if (path_ == path)
		return;
	path_ = path;
	Q_EMIT pathChanged();
}

QString TelemetryCurve::color() const
{
	return color_;
}

void TelemetryCurve::setColor(const QString& color)
{
	if (color_ == color)
		return;
	color_ = color;
	Q_EMIT lookChanged();
}

double TelemetryCurve::multiplier() const
{
	return multiplier_;
}

void TelemetryCurve::setMultiplier(double multiplier)
{
	if (multiplier_ == multiplier || !std::isfinite(multiplier))
		return;
	multiplier_ = multiplier;
	Q_EMIT lookChanged();
}

double TelemetryCurve::offset() const
{
	return offset_;
}

void TelemetryCurve::setOffset(double offset)
{
	if (offset_ == offset || !std::isfinite(offset))
		return;
	offset_ = offset;
	Q_EMIT lookChanged();
}

} // namespace telemetry::ux
