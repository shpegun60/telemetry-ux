// Test backends for the typed panel contracts (doc/AC1H_API_DESIGN.md, 3.8):
// each derives from its facet alone - no provider, no session, no protocol -
// so a check proves a panel needs nothing else. One header the checks share;
// a facet's fake is added here with its PR. MIT.
#ifndef TELEMETRY_TESTS_PANEL_FAKES_HPP
#define TELEMETRY_TESTS_PANEL_FAKES_HPP
#pragma once
#include <Telemetry/UX/ModbusMap.hpp>
#include <QtCore/QStringList>

namespace telemetry::ux::fakes {

// A Modbus map of a program's own: a few values by path, a state a check moves,
// and an export that only records what it was asked.
class FakeModbusMap final : public ModbusMap {
	Q_OBJECT
public:
	explicit FakeModbusMap(QStringList paths = {}) : paths_(std::move(paths)) {}

	QString state() const override { return state_; }
	QString problem() const override { return problem_; }
	QString summary() const override { return state_ == QLatin1String("known") ? QStringLiteral("fake map") : QString{}; }
	QString line(const QString& path) const override
	{
		return paths_.contains(path) ? QStringLiteral("Holding ") + path : QString{};
	}
	int values(const QString& scope) const override
	{
		if (state_ != QLatin1String("known"))
			return 0;
		int count = 0;
		for (const auto& path : paths_)
			count += scope.isEmpty() || path == scope || path.startsWith(scope + QLatin1Char('/'));
		return count;
	}
	QString exportName(const QString& format) const override { return QStringLiteral("fake-modbus.") + format; }
	QVariantMap exportTo(const QString& scope, const QUrl& file, const QString& format) const override
	{
		asked_ = {scope, file.toString(), format};
		return {{QStringLiteral("saved"), true}, {QStringLiteral("values"), values(scope)},
		        {QStringLiteral("path"), file.toLocalFile()}};
	}

	void set(const QString& state, const QString& problem = {})
	{
		state_ = state;
		problem_ = problem;
		Q_EMIT changed();
	}
	// scope, file and format of the last exportTo().
	QStringList asked() const { return asked_; }

private:
	QStringList paths_;
	QString state_ = QStringLiteral("known"), problem_;
	mutable QStringList asked_;
};

} // namespace telemetry::ux::fakes
#endif
