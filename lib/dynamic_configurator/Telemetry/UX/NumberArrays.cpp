/*
 * @file NumberArrays.cpp
 * @brief Which arrays of a device are numbers a picture can show.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "NumberArrays.hpp"
#include "DynamicModels.hpp"
#include <Telemetry/UX/PathGrammar.hpp>
#include <QtCore/QHash>

namespace telemetry::ux::number_arrays {
namespace {
bool readable(const runtime::RuntimeEndpoint& endpoint)
{
	return endpoint.category == descriptor::Category::Field &&
	       (endpoint.capabilities & static_cast<std::uint8_t>(descriptor::Capability::Readable));
}

// The arrays inside one value, in the order of its members.
class Walk {
public:
	Walk(const runtime::RuntimeSchema& schema, int most) : schema_(schema), most_(most)
	{}

	void value(TypeId id, const QString& path)
	{
		if (found.size() >= most_ || !holds(id))
			return;
		const auto* type = schema_.type(id);
		if (elementOf(schema_, type)) {
			found.append(path);
		} else if (type->kind == TypeKind::Array) {
			for (std::uint32_t at = 0; at < type->elementCount && found.size() < most_; ++at)
				value(type->relatedTypeId, path + QLatin1Char('[') + QString::number(at) + QLatin1Char(']'));
		} else {
			for (const auto& member : schema_.members(id))
				value(member.typeId, path + QLatin1Char('.') +
				                         path_grammar::escaped(QString::fromUtf8(member.name.data(), qsizetype(member.name.size()))));
		}
	}

	QStringList found;

private:
	// Whether there is one inside a type at all: a thousand structs without
	// any are not walked. A type refers only to lower ids, so this ends.
	bool holds(TypeId id)
	{
		if (const auto known = holds_.constFind(id); known != holds_.cend())
			return *known;
		const auto* type = schema_.type(id);
		bool any = elementOf(schema_, type) != nullptr;
		if (type && !any && type->kind == TypeKind::Array)
			any = holds(type->relatedTypeId);
		if (type && type->kind == TypeKind::Struct)
			for (const auto& member : schema_.members(id))
				any = holds(member.typeId) || any;
		holds_.insert(id, any);
		return any;
	}

	const runtime::RuntimeSchema& schema_;
	const int most_;
	QHash<TypeId, bool> holds_;
};
} // namespace

const runtime::RuntimeType* elementOf(const runtime::RuntimeSchema& schema, const runtime::RuntimeType* type)
{
	const auto* element = type && type->kind == TypeKind::Array ? schema.type(type->relatedTypeId) : nullptr;
	if (element && element->kind == TypeKind::Enum)
		element = schema.type(element->relatedTypeId);
	return element && element->kind == TypeKind::Scalar && element->wireBytes ? element : nullptr;
}

QString arrayAt(const runtime::RuntimeSchema& schema, const QString& path)
{
	if (!schema.valid())
		return {};
	const auto numbers = [&schema](const QString& at) {
		const auto utf8 = at.toUtf8();
		const auto target = schema.resolvePath({utf8.constData(), std::size_t(utf8.size())});
		return target && target.value.endpoint && readable(*target.value.endpoint) &&
		       elementOf(schema, schema.type(target.value.handle.leafType()));
	};
	if (numbers(path))
		return path;
	if (!path.endsWith(QLatin1Char(']')))
		return {};
	const auto array = path.left(path.lastIndexOf(QLatin1Char('[')));
	return numbers(array) ? array : QString{};
}

QStringList paths(const runtime::RuntimeSchema& schema, int most)
{
	if (!schema.valid())
		return {};
	Walk walk(schema, most);
	const auto outline = groupOutline(schema);
	const auto fields = schema.endpoints(descriptor::Category::Field);
	// As the tree has them: a group's subgroups first, then its Fields.
	std::vector<std::vector<std::size_t>> below(outline.groups.size());
	std::vector<std::size_t> top;
	for (std::size_t at = 0; at < outline.groups.size(); ++at) {
		const int parent = outline.groups[at].parent;
		(parent < 0 ? top : below[std::size_t(parent)]).push_back(at);
	}
	std::vector<QStringList> names(outline.groups.size());
	const auto group = [&](const auto& self, std::size_t at) -> void {
		for (const auto inner : below[at]) {
			names[inner] = names[at];
			names[inner].append(outline.groups[inner].name);
			self(self, inner);
		}
		for (const auto field : outline.groups[at].endpoints[0]) {
			const auto& endpoint = fields[field];
			if (readable(endpoint))
				walk.value(endpoint.typeId, path_grammar::endpoint(path_grammar::groupPath(names[at]),
				                                                   outlineText(endpoint.name)));
		}
	};
	for (const auto at : top) {
		names[at] = {outline.groups[at].name};
		group(group, at);
	}
	return walk.found;
}

} // namespace telemetry::ux::number_arrays
