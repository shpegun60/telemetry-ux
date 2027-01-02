/*
 * @file RunQuestion.cpp
 * @brief Whose Command it is, what the device says of it, and why it may have run.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "RunQuestion.hpp"
#include "SchemaText.hpp"
#include <Telemetry/UX/DeviceNames.hpp>
#include <QtCore/QCoreApplication>
#include <QtCore/QCryptographicHash>
#include <QtCore/QLocale>
#include <algorithm>

namespace telemetry::ux {
namespace {
using descriptor::Category;

QString said(const char* text)
{
	return QCoreApplication::translate("RunQuestion", text);
}

// Its name alone, as a person looks for it, and its path where that does not tell which one it is:
// the wrong one of two is the slip that the question is there for.
QString calledIn(const runtime::RuntimeSchema& schema, const runtime::RuntimeEndpoint& endpoint, const QString& path)
{
	for (const auto category : {Category::Command, Category::Service}) {
		const auto all = schema.endpoints(category);
		if (std::any_of(all.begin(), all.end(), [&](const auto& each) { return &each != &endpoint && each.name == endpoint.name; }))
			return path;
	}
	return schema_text::text(endpoint.name);
}

const runtime::RuntimeEndpoint* at(const runtime::RuntimeSchema& schema, const QString& path)
{
	const auto utf8 = path.toUtf8();
	return schema.valid() ? schema.findEndpoint(std::string_view(utf8.constData(), std::size_t(utf8.size()))) : nullptr;
}

QString sentenceOf(const runtime::AskBefore& ask)
{
	return DeviceNames::straight(schema_text::text(ask.text));
}

// So many are named one by one, as of those that may have run.
constexpr qsizetype named = 5;
} // namespace

QString askText(const runtime::RuntimeSchema& schema, const QString& path)
{
	const auto* endpoint = at(schema, path);
	const auto ask = endpoint ? schema.askBefore(*endpoint) : runtime::AskBefore{};
	return !ask ? QString{} : ask.text.empty() ? said("The device wants this confirmed first.") : sentenceOf(ask);
}

QVariantMap runQuestion(const runtime::RuntimeSchema& schema, const QString& path, const DeviceSaid& who, const QString& reason)
{
	const auto text = askText(schema, path);
	if (text.isEmpty() && reason.isEmpty())
		return {};
	const auto* endpoint = at(schema, path);
	const auto name = endpoint ? calledIn(schema, *endpoint, path) : path;
	const auto device = who.told();
	return {{QStringLiteral("device"), device},
	        {QStringLiteral("title"), device.isEmpty() ? said("Run %1?").arg(name) : said("Run %1 on %2?").arg(name, device)},
	        {QStringLiteral("text"), text},
	        {QStringLiteral("reason"), reason}};
}

QVariantMap batchQuestion(const runtime::RuntimeSchema& schema, const QStringList& paths, int from, const DeviceSaid& who, const QString& reason)
{
	// Each once, however often it is in the Batch.
	QStringList seen, lines;
	QString only;
	for (const auto& path : paths) {
		if (seen.contains(path))
			continue;
		seen << path;
		const auto* endpoint = at(schema, path);
		const auto ask = endpoint ? schema.askBefore(*endpoint) : runtime::AskBefore{};
		if (!ask)
			continue;
		only = ask.text.empty() ? said("%1: the device wants this confirmed first.").arg(path) : path + QStringLiteral(": ") + sentenceOf(ask);
		lines << (ask.text.empty() ? path : only);
	}
	if (lines.isEmpty() && reason.isEmpty())
		return {};
	const bool several = lines.size() > 1;
	if (const auto more = lines.size() - named; more > 0) {
		lines.resize(named);
		lines << said("and %L1 more").arg(more);
	}
	if (several)
		lines.prepend(said("The device wants these confirmed first:"));
	const auto device = who.told();
	return {{QStringLiteral("device"), device},
	        {QStringLiteral("title"), from > 0 ? (device.isEmpty() ? said("Run the Batch from item %L1?").arg(from) : said("Run the Batch from item %1 on %2?").arg(QLocale().toString(from), device))
	                                           : (device.isEmpty() ? said("Run the Batch?") : said("Run the Batch on %1?").arg(device))},
	        {QStringLiteral("text"), several ? lines.join(QLatin1Char('\n')) : only},
	        {QStringLiteral("reason"), reason}};
}

QVariantMap heldTo(QVariantMap question, const QString& on, const QList<Going>& goes)
{
	if (question.isEmpty())
		return question;
	QCryptographicHash all(QCryptographicHash::Sha256);
	// Each with its length before it, so that no two lists of them read alike.
	const auto take = [&all](const QByteArray& bytes) {
		all.addData(QByteArray::number(bytes.size()) + ':');
		all.addData(bytes);
	};
	for (const auto& each : goes) {
		take(QByteArray::number(each.operation));
		take(each.path.toUtf8());
		take(each.request);
	}
	question.insert(QStringLiteral("on"), on);
	question.insert(QStringLiteral("goes"), QString::fromLatin1(all.result().toHex()));
	return question;
}
} // namespace telemetry::ux
