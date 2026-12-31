/*
 * @file FileDifference.hpp
 * @brief Of two small files with values in them the first value that is another, by its name.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#ifndef TELEMETRY_UX_FILE_DIFFERENCE_HPP
#define TELEMETRY_UX_FILE_DIFFERENCE_HPP
#pragma once
#include <QtCore/QByteArray>
#include <QtCore/QString>
#include <QtCore/QVariantMap>

namespace telemetry::ux {
// { what, device, yours, more }: "limit", "21.5", "23", and how many others there are. `device` or `yours` is not there where
// the value is only in the other one. { same } for the same bytes. Empty where they are no JSON and no table, too large to be
// looked through at once, or the values are the same and only the bytes are not. By the name of the file: .json, .csv.
constexpr qsizetype fileDifferenceMost = 1024 * 1024; // larger ones are not looked through; best not read for it at all
QVariantMap fileDifference(const QString& name, const QByteArray& device, const QByteArray& yours);
} // namespace telemetry::ux
#endif
