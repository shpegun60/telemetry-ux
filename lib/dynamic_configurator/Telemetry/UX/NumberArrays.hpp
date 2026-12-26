/*
 * @file NumberArrays.hpp
 * @brief Which arrays of a device are numbers a picture can show; not installed.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * Numbers, booleans (0 and 1) and enums (their codes) in one array of a Field
 * that can be read: the Field itself, or an array inside it. A matrix is none,
 * each of its rows is one.
 */
#ifndef TELEMETRY_UX_NUMBER_ARRAYS_HPP
#define TELEMETRY_UX_NUMBER_ARRAYS_HPP
#pragma once
#include <telemetry/runtime/RuntimeSchema.hpp>
#include <QtCore/QString>
#include <QtCore/QStringList>

namespace telemetry::ux::number_arrays {

// The numbers' own type when type is an array of them; null when it is not.
[[nodiscard]] const runtime::RuntimeType* elementOf(const runtime::RuntimeSchema& schema, const runtime::RuntimeType* type);

// The array that path names, or that the element at path is in; "" with none.
[[nodiscard]] QString arrayAt(const runtime::RuntimeSchema& schema, const QString& path);

// Their paths in the Device tree's order, as many as `most`: an array of a
// thousand structs with an array in each has a thousand.
[[nodiscard]] QStringList paths(const runtime::RuntimeSchema& schema, int most);

} // namespace telemetry::ux::number_arrays
#endif
