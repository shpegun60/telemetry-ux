// A Watchlist facet over a model of the host's own, for a consumer that has
// only the installed headers (UX-4d): rows, a status line and a count; every
// other member is the facet's default. Creatable from QML for the check. MIT.
#ifndef TELEMETRY_UX_PACKAGE_WATCH_FAKE_HPP
#define TELEMETRY_UX_PACKAGE_WATCH_FAKE_HPP
#pragma once
#include <Telemetry/UX/WatchValues.hpp>
#include <QtQml/qqml.h>

class WatchFake : public telemetry::ux::WatchValues {
	Q_OBJECT
	Q_PROPERTY(QAbstractItemModel* model READ rows WRITE setModel NOTIFY changed)
	Q_PROPERTY(QString line READ status WRITE setLine NOTIFY changed)
	Q_PROPERTY(int total READ count WRITE setTotal NOTIFY changed)
	// true: the rows are shown as a plain list (shown() is null); false: the facet's default, a WatchRows.
	Q_PROPERTY(bool plain READ plain WRITE setPlain NOTIFY changed)
public:
	explicit WatchFake(QObject* parent = nullptr) : WatchValues(parent) {}
	QAbstractItemModel* rows() const override { return model_; }
	QObject* shown() const override { return plain_ ? nullptr : WatchValues::shown(); }
	bool plain() const { return plain_; }
	void setPlain(bool plain)
	{
		plain_ = plain;
		Q_EMIT changed();
	}
	bool active() const override { return false; }
	int interval() const override { return interval_; }
	void setInterval(int milliseconds) override
	{
		interval_ = milliseconds;
		Q_EMIT changed();
	}
	void start() override {}
	void stop() override {}
	QString status() const override { return line_; }
	int count() const override { return total_; }
	void setModel(QAbstractItemModel* model)
	{
		model_ = model;
		Q_EMIT changed();
	}
	void setLine(const QString& line)
	{
		line_ = line;
		Q_EMIT changed();
	}
	void setTotal(int total)
	{
		total_ = total;
		Q_EMIT changed();
	}
	static void registerQml() { qmlRegisterType<WatchFake>("Telemetry.Fakes", 1, 0, "FakeWatch"); }

private:
	QAbstractItemModel* model_ = nullptr;
	QString line_;
	int total_ = 0, interval_ = 1000;
	bool plain_ = false;
};
#endif
