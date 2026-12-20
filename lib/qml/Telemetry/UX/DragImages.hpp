/*
 * @file DragImages.hpp
 * @brief Where the drag badge's images are written: a private folder of the process.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * The badge is grabbed to a file for the platform drag. A fixed or guessable
 * name in the shared temporary folder lets another local user put a link there
 * and have the grab overwrite its target, so the files live in one folder made
 * for this process (QTemporaryDir: created readable and writable by its owner
 * only, never an existing one) and the folder goes with the process. Eight
 * names rotate in it.
 *
 * An internal helper of DragBadge, not API: it is a QML singleton only because
 * the module registers its C++ types that way (there is no internal URI), and
 * it may change or go without notice.
 */
#ifndef TELEMETRY_UX_DRAGIMAGES_HPP
#define TELEMETRY_UX_DRAGIMAGES_HPP
#pragma once

#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtQml/qqmlregistration.h>

namespace telemetry::ux {
class DragImages : public QObject {
	Q_OBJECT
	QML_ELEMENT
	QML_SINGLETON
public:
	using QObject::QObject;
	// The private folder's path; empty when it could not be made.
	Q_INVOKABLE QString directory() const;
	// The next of eight file paths in it (a name is not reused while the last
	// drag may still hold it); empty when there is no folder.
	Q_INVOKABLE QString nextPath();

private:
	int slot_ = 0;
};
} // namespace telemetry::ux
#endif
