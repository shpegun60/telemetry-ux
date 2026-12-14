/*
 * @file Telling.hpp
 * @brief Tells an object's signals one after another while it lives; not installed.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * What hears a signal may destroy the object that told it: whoever tells more
 * than one, or does anything after one, does it through this.
 */
#ifndef TELEMETRY_UX_TELLING_HPP
#define TELEMETRY_UX_TELLING_HPP
#pragma once
#include <QtCore/QPointer>

namespace telemetry::ux {

template<class Object>
class Telling {
public:
	explicit Telling(Object& object) : alive_(&object)
	{}

	template<class Signal>
	void operator()(Signal signal, bool differs = true) const
	{
		if (differs && alive_)
			Q_EMIT(alive_.data()->*signal)();
	}

	explicit operator bool() const
	{
		return !alive_.isNull();
	}

private:
	QPointer<Object> alive_;
};

} // namespace telemetry::ux
#endif
