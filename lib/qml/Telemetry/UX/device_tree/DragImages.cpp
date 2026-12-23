/*
 * @file DragImages.cpp
 * @brief The drag badge's private image folder.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "DragImages.hpp"
#include <QtCore/QDir>
#include <QtCore/QTemporaryDir>

namespace telemetry::ux {
namespace {
// One per process, removed with it.
QTemporaryDir& folder()
{
	static QTemporaryDir dir(QDir::tempPath() + QStringLiteral("/telemetry-ux-drag-XXXXXX"));
	return dir;
}
} // namespace

QString DragImages::directory() const
{
	return folder().isValid() ? folder().path() : QString{};
}

QString DragImages::nextPath()
{
	if (!folder().isValid())
		return {};
	slot_ = (slot_ + 1) % 8;
	return folder().filePath(QString::number(slot_) + QStringLiteral(".png"));
}
} // namespace telemetry::ux
