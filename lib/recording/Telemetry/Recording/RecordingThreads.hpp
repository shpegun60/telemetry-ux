// The threads that write recordings and read them: how they begin and end. Not installed. MIT.
#ifndef TELEMETRY_RECORDING_THREADS_HPP
#define TELEMETRY_RECORDING_THREADS_HPP
#pragma once
#include <functional>
class QThread;

namespace telemetry::recording::detail {
// Starts it. A program that calls exit() deletes none of its objects, and Windows takes its threads away wherever they are; one
// that had a lock in its hand, of Qt's as it loads SQLite's driver or of the C++ runtime's as a thread begins, left the end of
// the program waiting for that without end. So the driver is loaded before, in the thread of the caller, once; and as the
// statics go each thread that is left is told to end and waited for, ten seconds at the most. tell: what ends it, without waiting.
void begin(QThread* thread, std::function<void()> tell);
// Waits for it and deletes it, where there is one.
void end(QThread*& thread);
} // namespace telemetry::recording::detail
#endif
