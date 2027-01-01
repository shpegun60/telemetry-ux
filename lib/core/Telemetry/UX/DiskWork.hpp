/*
 * @file DiskWork.hpp
 * @brief Writes to the disk in a thread of their own, one after the other; not installed.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * To put a file on the disk for good takes some ten milliseconds, and half a second where the disk has other work. In the thread of a window everything stands still meanwhile, and a
 * recording leaves out what was due.
 */
#ifndef TELEMETRY_UX_DISK_WORK_HPP
#define TELEMETRY_UX_DISK_WORK_HPP
#pragma once
#include <QtCore/QObject>
#include <QtCore/QString>
#include <functional>

namespace telemetry::ux::disk {

// Does this after all that was given before it: "" when it went well, else why not. `done` hears that in the thread of `to`, and not once that is gone. `file` is what it is of.
void later(std::function<QString()> work, QObject* to = nullptr, std::function<void(const QString& why)> done = {}, const QString& file = {});
// Waits for what is of that file, and for nothing where nothing is: a file is not changed before its way back is on the disk. Why that was refused, once; else "".
[[nodiscard]] QString finish(const QString& file);
// Waits until all of it is done. So does the end of the program, by itself: what was given is written, unless somebody kills it. Without an application object it is written here and now.
// With exit() it waits for ten seconds at the most, and what a static object gives away as it goes is lost then, where that one does not wait for it. In a DLL on Windows exit() writes nothing of
// it, for the thread has been taken away by then; the library is linked into the program itself. A return from main() and Qt.quit() have none of this.
void finish();

} // namespace telemetry::ux::disk
#endif
