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
} // namespace

QVariantMap runQuestion(const runtime::RuntimeSchema& schema, const QString& path, const DeviceSaid& who, const QString& reason)
{
	const auto utf8 = path.toUtf8();
	const auto* endpoint = schema.valid() ? schema.findEndpoint(std::string_view(utf8.constData(), std::size_t(utf8.size()))) : nullptr;
	const auto ask = endpoint ? schema.askBefore(*endpoint) : runtime::AskBefore{};
	if (!ask && reason.isEmpty())
		return {};
	const auto name = endpoint ? calledIn(schema, *endpoint, path) : path;
	const auto device = who.told();
	return {{QStringLiteral("title"), device.isEmpty() ? said("Run %1?").arg(name) : said("Run %1 on %2?").arg(name, device)},
	        {QStringLiteral("text"), !ask               ? QString{}
	                                 : ask.text.empty() ? said("The device wants this confirmed first.")
	                                                    : DeviceNames::straight(schema_text::text(ask.text))},
	        {QStringLiteral("reason"), reason}};
}
} // namespace telemetry::ux
