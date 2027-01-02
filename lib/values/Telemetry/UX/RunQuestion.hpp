/*
 * @file RunQuestion.hpp
 * @brief The one question before a Command, a Service or a Batch is sent; not installed.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * Two reasons make it: the device says in its description that a person is to be asked
 * (ask() of the SDK), or the same was sent before and may have run. One question has both. It
 * guards against a slip of the hand and is no lock: whoever calls executeCommand(), execute() or
 * call() sends, and the device carries out what comes.
 */
#ifndef TELEMETRY_UX_RUN_QUESTION_HPP
#define TELEMETRY_UX_RUN_QUESTION_HPP
#pragma once
#include <Telemetry/UX/SameDevice.hpp>
#include <telemetry/runtime/RuntimeSchema.hpp>
#include <QtCore/QByteArray>
#include <QtCore/QList>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QVariantMap>

namespace telemetry::ux {

// What is asked before the Command or the Service at path goes to this device now, for a dialog:
//   title   "Run Reset on Pump 3?": its name, its whole path where another one is called so too, and
//           the device as it is called now
//   device  that alone
//   text    the device's own sentence, or that it wants to be asked where it has none; "" when only the reason asks
//   reason  why it may have run already, in sentences; "" for none
// Empty when nothing is to be asked.
QVariantMap runQuestion(const runtime::RuntimeSchema& schema, const QString& path, const DeviceSaid& who, const QString& reason);

// The text of it: the device's own sentence, or that it wants this confirmed; "" when the device wants nobody asked.
QString askText(const runtime::RuntimeSchema& schema, const QString& path);

// The same before a Batch, or its part from an item on (1 is the first; 0 for all of it), with one question for all that
// it sends: text has the device's sentence for each Command and Service of it that asks, by its path, the first five
// by name. paths: those of its Commands and Services, in its order.
QVariantMap batchQuestion(const runtime::RuntimeSchema& schema, const QStringList& paths, int from, const DeviceSaid& who, const QString& reason);

// What is asked is held to what would go: after Run exactly that goes out, over that connection, or nothing. So a
// question has, beside its words,
//   on    the connection, another text for each;
//   goes  every request that would go, in its order, whole: two questions with the same one ask about the same.
// Without words it asks nothing, and is left as it is.
struct Going {
	int operation = 0;
	QString path;
	QByteArray request;
};
QVariantMap heldTo(QVariantMap question, const QString& on, const QList<Going>& goes);

} // namespace telemetry::ux
#endif
