/*
 * @file DescriptorContent.cpp
 * @brief A descriptor.bin parsed for the viewer: its identity, its counts and its endpoint tree.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "DescriptorContent.hpp"
#include <Telemetry/UX/DynamicModels.hpp>
#include "TreeCopy.hpp"
#include <Telemetry/UX/TreeFind.hpp>
#include <Telemetry/UX/PathGrammar.hpp>
#include <Telemetry/UX/SchemaText.hpp>
#include <Telemetry/UX/ValueLimitsWords.hpp>
#include <telemetry/descriptor/Format.hpp>
#include <telemetry/runtime/RuntimeSchema.hpp>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <cstdint>
#include <functional>
#include <span>
#include <string_view>

namespace telemetry::ux {
namespace rt = telemetry::runtime;

QVariant DescriptorTreeModel::data(const QModelIndex& index, int role) const
{
	const auto* at = rowAt(index);
	if (!at)
		return {};
	switch (role) {
		case Qt::DisplayRole:
		case NameRole:
			return at->name;
		case KindRole:
			return at->kind;
		case TypeRole:
			return at->type;
		case AccessRole:
			return at->access;
		case CountRole:
			return at->count;
		case CategoryRole:
			return at->category;
		case PathRole:
			return at->path;
		case AccessMarkRole:
			return at->mark;
		case ShownKindRole:
			return at->shownKind;
		case CountTextRole: {
			QStringList parts;
			if (at->counts[0] > 0)
				parts << (at->counts[0] == 1 ? tr("1 Field") : tr("%L1 Fields").arg(at->counts[0]));
			if (at->counts[1] > 0)
				parts << (at->counts[1] == 1 ? tr("1 Command") : tr("%L1 Commands").arg(at->counts[1]));
			if (at->counts[2] > 0)
				parts << (at->counts[2] == 1 ? tr("1 Service") : tr("%L1 Services").arg(at->counts[2]));
			const auto words = parts.join(QStringLiteral(" · "));
			// With the groups under it, as the Device tree words it: "23 Fields · 1 Command in 6 groups".
			if (words.isEmpty() || at->groups <= 0)
				return words;
			return tr("%1 in %2").arg(words, at->groups == 1 ? tr("1 group") : tr("%L1 groups").arg(at->groups));
		}
		case UnitRole:
		case RangeRole:
		case StepRole:
		case DefaultRole:
		case FactsRole: {
			if (!at->facts)
				at->facts = std::make_unique<DescriptorFacts>(declared ? declared(*at) : DescriptorFacts{});
			const auto& facts = *at->facts;
			return role == UnitRole    ? facts.unit
			     : role == RangeRole   ? facts.range
			     : role == StepRole    ? facts.step
			     : role == DefaultRole ? facts.defaultText
			                           : facts.words;
		}
		case IdTextRole:
			return at->kind == QStringLiteral("endpoint") ? schema_text::idText(at->id) : QString{};
		case IdWireRole:
			return at->kind == QStringLiteral("endpoint") ? schema_text::idWire(at->id) : QString{};
		default:
			return {};
	}
}

QHash<int, QByteArray> DescriptorTreeModel::roleNames() const
{
	return {{NameRole, "name"},   {KindRole, "kind"},         {TypeRole, "typeText"}, {AccessRole, "access"},
	        {CountRole, "count"}, {CategoryRole, "category"}, {PathRole, "path"},
	        {AccessMarkRole, "accessMark"}, {ShownKindRole, "shownKind"}, {CountTextRole, "countText"},
	        {UnitRole, "unit"},   {RangeRole, "range"},       {StepRole, "step"},     {DefaultRole, "defaultText"},
	        {FactsRole, "facts"}, {IdTextRole, "idText"},     {IdWireRole, "idWire"}};
}

namespace {
using Node = DescriptorTreeModel::Node;

using schema_text::text;
using schema_text::typeText;

// The type whose members a row shows: a struct's own, an array's element's.
TypeId membersOf(const rt::RuntimeSchema& schema, TypeId id)
{
	const auto* type = schema.type(id);
	return type && type->kind == TypeKind::Array ? type->relatedTypeId : id;
}

// Whether a value of this type holds a number the Plot draws.
bool hasNumbers(const rt::RuntimeSchema& schema, TypeId id, int depth = 0)
{
	const auto* type = schema.type(id);
	if (!type || depth > 64)
		return false;
	if (type->kind == TypeKind::Scalar || type->kind == TypeKind::Enum)
		return true;
	if (type->kind == TypeKind::Array)
		return hasNumbers(schema, type->relatedTypeId, depth + 1);
	for (const auto& member : schema.members(id))
		if (hasNumbers(schema, member.typeId, depth + 1))
			return true;
	return false;
}

bool hasMembers(const rt::RuntimeSchema& schema, TypeId id)
{
	return !schema.members(membersOf(schema, id)).empty();
}

// The place of a member of the type at `place`.
DescriptorPlace memberPlace(const rt::RuntimeSchema& schema, const DescriptorPlace& place, TypeId id, const QString& member)
{
	auto below = place;
	if (const auto* type = schema.type(id); type && type->kind == TypeKind::Array) {
		below.path += QStringLiteral("[0]");
		below.repeated = true;
	}
	if (!below.path.isEmpty())
		below.path += QLatin1Char('.');
	below.path += member;
	return below;
}

// A member's path below a row: a reply's own members, which no path names,
// after an arrow, as the Service's type is written.
QString memberPath(const QString& path, bool ofReply, const QString& member)
{
	return path + (ofReply ? QStringLiteral(" -> ") : QStringLiteral(".")) + member;
}

// An enum's values with their codes, "Idle (0), Run (1)", as a value of it is
// written; an array's, its element's. The first 64, then "…".
QString enumValues(const rt::RuntimeSchema& schema, TypeId id)
{
	const auto* type = schema.type(id);
	for (int guard = 0; type && type->kind == TypeKind::Array && guard < 64; ++guard)
		type = schema.type(id = type->relatedTypeId);
	const auto* underlying = type && type->kind == TypeKind::Enum ? schema.type(type->relatedTypeId) : nullptr;
	if (!underlying)
		return {};
	constexpr std::size_t most = 64;
	QStringList values;
	const auto entries = schema.enumEntries(id);
	for (const auto& entry : entries.first(std::min(entries.size(), most)))
		values << QStringLiteral("%1 (%2)").arg(text(entry.name),
		                                        value_limits::numberText(entry.codeBits, underlying->scalarCode));
	if (entries.size() > most)
		values << QStringLiteral("…");
	return values.join(QStringLiteral(", "));
}

// What the descriptor declares for the value at `place`, of type `id`.
DescriptorFacts factsAt(const rt::RuntimeSchema& schema, const DescriptorPlace& place, TypeId id)
{
	const auto utf8 = place.path.toUtf8();
	const std::string_view path{utf8.constData(), static_cast<std::size_t>(utf8.size())};
	value_limits::Facts found;
	if (!place.inReply)
		found = value_limits::facts(schema, path);
	else if (!path.empty())
		found = value_limits::replyFacts(schema, place.replyType, path);
	if (place.repeated)
		found.hasDefault = false;
	DescriptorFacts facts;
	facts.unit = found.unit;
	facts.range = value_limits::rangeWords(found, false);
	facts.step = found.stepText();
	if (found.hasDefault)
		facts.defaultText = found.defaultBare;
	auto segments = value_limits::headerSegments(found);
	if (facts.range.isEmpty()) {
		facts.range = enumValues(schema, id);
		if (!facts.range.isEmpty())
			segments.prepend(DescriptorContent::tr("values %1").arg(facts.range));
	}
	facts.words = segments.join(QStringLiteral(" · "));
	return facts;
}

// A Field's access in words, as copies and JSON carry it; the view draws it
// as the Device tree's marks. Commands and Services have none: every one can
// be run or called.
QString accessText(descriptor::Category category, const rt::RuntimeEndpoint& endpoint)
{
	if (category != descriptor::Category::Field)
		return {};
	const bool read = endpoint.capabilities & static_cast<std::uint8_t>(descriptor::Capability::Readable);
	const bool write = endpoint.capabilities & static_cast<std::uint8_t>(descriptor::Capability::Writable);
	return read && write ? DescriptorContent::tr("read, write")
	     : read          ? DescriptorContent::tr("read")
	     : write         ? DescriptorContent::tr("write")
	                     : DescriptorContent::tr("no access");
}

// The same access as the Device tree's marks; empty for a call.
QString accessMark(descriptor::Category category, const rt::RuntimeEndpoint& endpoint)
{
	if (category != descriptor::Category::Field)
		return {};
	const bool read = endpoint.capabilities & static_cast<std::uint8_t>(descriptor::Capability::Readable);
	const bool write = endpoint.capabilities & static_cast<std::uint8_t>(descriptor::Capability::Writable);
	return QString(read ? QLatin1Char('r') : QLatin1Char('-')) + (write ? QLatin1Char('w') : QLatin1Char('-'));
}

// The named type a row shows, for copies and exports: a Field's own or its
// array's element's ("adc::Config"); a Command's or a Service's request's,
// and a Service's response after " -> " when it is named; empty otherwise.
QString typeNameOf(descriptor::Category category, const rt::RuntimeSchema& schema, const rt::RuntimeEndpoint& endpoint)
{
	const auto named = [&](TypeId id) {
		for (int guard = 0; guard < 64; ++guard) {
			const auto* type = schema.type(id);
			if (!type || type->kind != TypeKind::Array)
				return schema_text::typeName(schema, id);
			id = type->relatedTypeId;
		}
		return QString{};
	};
	if (category != descriptor::Category::Service)
		return named(endpoint.typeId);
	const auto request = named(endpoint.typeId), response = named(endpoint.responseTypeId);
	return response.isEmpty() ? request : request + QStringLiteral(" -> ") + response;
}

// A Field's type; a Command's arguments, a Service's whole signature, as the
// Device tree writes them: "(bool)", "(f32, f32) -> f32".
QString typeOf(descriptor::Category category, const rt::RuntimeSchema& schema, const rt::RuntimeEndpoint& endpoint)
{
	if (category == descriptor::Category::Field)
		return typeText(schema, endpoint.typeId);
	return schema_text::signatureText(schema, endpoint.typeId, endpoint.responseTypeId,
	                                  category == descriptor::Category::Service);
}
} // namespace

bool DescriptorContent::names(const QString& devicePath)
{
	return devicePath == QStringLiteral("/telemetry/descriptor.bin");
}

struct DescriptorContent::Schema {
	std::vector<rt::RuntimeType> types;
	std::vector<rt::RuntimeMember> members;
	std::vector<rt::RuntimeEnumEntry> enums;
	std::vector<rt::RuntimeCatalog> catalogs;
	std::vector<rt::RuntimeEndpoint> endpoints;
	std::unique_ptr<rt::RuntimeSchemaWorkspace> workspace;
	// The schema borrows these bytes: they are kept with it.
	QByteArray bytes;
	rt::RuntimeSchema schema;
};

DescriptorContent::Problem DescriptorContent::check(const QByteArray& bytes)
{
	using Kind = Problem::Kind;
	const auto size = static_cast<qint64>(bytes.size());
	const auto u16 = [&](qsizetype at) {
		return static_cast<quint16>(static_cast<quint8>(bytes[at]) | static_cast<quint8>(bytes[at + 1]) << 8);
	};
	const auto u32 = [&](qsizetype at) {
		quint32 value = 0;
		for (int i = 0; i < 4; ++i)
			value |= static_cast<quint32>(static_cast<quint8>(bytes[at + i])) << (8 * i);
		return value;
	};
	// The header as the SDK's parser lays it out: "TDS3", version 3, minor 1
	// (v3.1; minor 0, v3.0, is refused as the SDK refuses it), a header of 64
	// bytes, flags (bit 0 the group tree), then the whole file's size.
	constexpr quint16 version = 3;
	constexpr qsizetype headerBytes = 64;
	if (size == 0)
		return {Kind::Empty};
	if (size > static_cast<qint64>(telemetry::Limits::maxDescriptorBytes))
		return {Kind::TooLarge, -1, size};
	const QByteArray magic = QByteArrayLiteral("TDS3");
	if (!(size < magic.size() ? magic.startsWith(bytes) : bytes.startsWith(magic)))
		return {Kind::Layout, 0};
	if (size < 6)
		return {Kind::EndsEarly, size};
	if (u16(4) != version)
		return {Kind::Version, -1, u16(4)};
	if (size < headerBytes)
		return {Kind::EndsEarly, size};
	if (u16(6) == 0)
		return {Kind::OldMinor, 6};
	if (u16(6) > 1)
		return {Kind::Layout, 6};
	if (u16(8) != headerBytes)
		return {Kind::Layout, 8};
	if (u16(10) > 1)
		return {Kind::Layout, 10};
	const qint64 declared = u32(12);
	if (declared > size)
		return {Kind::EndsEarly, size};
	if (declared < size)
		return {Kind::Layout, declared};
	// The rest is the SDK's: the fingerprint over every byte, then every record.
	const std::span<const std::byte> input{reinterpret_cast<const std::byte*>(bytes.constData()),
	                                       static_cast<std::size_t>(bytes.size())};
	rt::RuntimeSchemaWorkspace sizing{{}, {}, {}, {}, {}};
	const auto required = rt::RuntimeSchema::parse(input, sizing);
	if (!required && required.status != rt::Status::Capacity)
		return {required.error == rt::ParseError::Fingerprint ? Kind::Fingerprint
		        : required.error == rt::ParseError::Limit     ? Kind::Limit
		        : required.error == rt::ParseError::Version   ? Kind::OldMinor
		                                                      : Kind::Layout};
	std::vector<rt::RuntimeType> types(required.requirements.types);
	std::vector<rt::RuntimeMember> members(required.requirements.members);
	std::vector<rt::RuntimeEnumEntry> enums(required.requirements.enumEntries);
	std::vector<rt::RuntimeCatalog> catalogs(required.requirements.catalogs);
	std::vector<rt::RuntimeEndpoint> endpoints(required.requirements.endpoints);
	rt::RuntimeSchemaWorkspace workspace(types, members, enums, catalogs, endpoints);
	const auto parsed = rt::RuntimeSchema::parse(input, workspace);
	if (!parsed)
		return {parsed.error == rt::ParseError::Fingerprint ? Kind::Fingerprint
		        : parsed.error == rt::ParseError::Limit     ? Kind::Limit
		                                                    : Kind::Layout};
	return {};
}

QString DescriptorContent::phrase(const Problem& problem)
{
	switch (problem.kind) {
		case Problem::Empty:
			return tr("it is empty");
		case Problem::TooLarge:
			return tr("it is %L1 bytes, more than the %L2 bytes this program accepts")
			    .arg(problem.value)
			    .arg(telemetry::Limits::maxDescriptorBytes);
		case Problem::Version:
			return tr("it is version %1; this program reads version %2").arg(problem.value).arg(3);
		case Problem::EndsEarly:
			return tr("it ends early, at byte %L1").arg(problem.at);
		case Problem::Fingerprint:
			return tr("its fingerprint does not match its content");
		case Problem::Limit: {
			// The host's ceilings (13.4): lenient, so every device reads;
			// past them only a descriptor built for it on purpose.
			const rt::ParseLimits limits;
			return tr("it goes past what this program reads: groups nested at most %L1 levels deep, names and "
			          "paths of at most %L2 bytes, and the format's own counts")
			    .arg(limits.groupDepth)
			    .arg(limits.pathBytes);
		}
		case Problem::Layout:
			return problem.at >= 0 ? tr("its bytes are not laid out as a descriptor (at byte %L1)").arg(problem.at)
			                       : tr("its bytes are not laid out as a descriptor");
		case Problem::OldMinor:
			// The SDK's own words, as its C++, JavaScript and Python decoders say them.
			return QString::fromUtf8(rt::versionRefusal.data(), static_cast<qsizetype>(rt::versionRefusal.size()));
		case Problem::None:
			break;
	}
	return {};
}

DescriptorContent::DescriptorContent(const QByteArray& bytes, QObject* parent)
    : QObject(parent), tree_(this), shown_(DescriptorTreeModel::NameRole, DescriptorTreeModel::PathRole, this)
{
	shown_.setSourceModel(&tree_);
	tree_.populate = [this](Node& node) { populate(node); };
	tree_.declared = [this](const Node& node) {
		return schema_ && node.kind != QStringLiteral("group") ? factsAt(schema_->schema, node.place, node.typeId)
		                                                       : DescriptorFacts{};
	};
	// The reason in words first; the parse below then only builds.
	if (const auto problem = check(bytes); problem.kind != Problem::None) {
		problem_ = phrase(problem);
		return;
	}
	auto parsedSchema = std::make_unique<Schema>();
	parsedSchema->bytes = bytes;
	const std::span<const std::byte> input{reinterpret_cast<const std::byte*>(parsedSchema->bytes.constData()),
	                                       static_cast<std::size_t>(parsedSchema->bytes.size())};
	rt::RuntimeSchemaWorkspace sizing{{}, {}, {}, {}, {}};
	const auto required = rt::RuntimeSchema::parse(input, sizing);
	if (!required && required.status != rt::Status::Capacity) {
		problem_ = phrase({Problem::Layout});
		return;
	}
	parsedSchema->types.resize(required.requirements.types);
	parsedSchema->members.resize(required.requirements.members);
	parsedSchema->enums.resize(required.requirements.enumEntries);
	parsedSchema->catalogs.resize(required.requirements.catalogs);
	parsedSchema->endpoints.resize(required.requirements.endpoints);
	parsedSchema->workspace = std::make_unique<rt::RuntimeSchemaWorkspace>(
	    parsedSchema->types, parsedSchema->members, parsedSchema->enums, parsedSchema->catalogs,
	    parsedSchema->endpoints);
	const auto parsed = rt::RuntimeSchema::parse(input, *parsedSchema->workspace);
	if (!parsed) {
		problem_ = phrase({Problem::Layout});
		return;
	}
	parsedSchema->schema = parsed.schema;
	schema_ = std::move(parsedSchema);
	const auto& schema = schema_->schema;
	valid_ = true;
	fingerprint_ = QStringLiteral("0x") +
	               QStringLiteral("%1").arg(schema.fingerprint(), 16, 16, QLatin1Char('0')).toUpper();
	types_ = static_cast<int>(required.requirements.types);
	// One tree of groups for every family, as the Device tree draws it (DV-1):
	// the same outline, a group's subgroups first, then its Fields, Commands
	// and Services; a group holding nothing at any depth left out. Members are
	// made when a row is opened.
	const auto outline = groupOutline(schema);
	constexpr std::array<descriptor::Category, 3> families{descriptor::Category::Field, descriptor::Category::Command,
	                                                       descriptor::Category::Service};
	const std::array<decltype(schema.endpoints(descriptor::Category::Field)), 3> all{
	    schema.endpoints(families[0]), schema.endpoints(families[1]), schema.endpoints(families[2])};
	for (std::size_t c = 0; c < families.size(); ++c)
		counts_[c] = static_cast<int>(all[c].size());
	auto root = std::make_unique<Node>();
	std::vector<std::unique_ptr<Node>> made(outline.groups.size());
	for (std::size_t g = 0; g < outline.groups.size(); ++g) {
		const auto& group = outline.groups[g];
		auto node = std::make_unique<Node>();
		node->name = group.name;
		const auto* above = group.parent >= 0 && static_cast<std::size_t>(group.parent) < g
		                        ? made[static_cast<std::size_t>(group.parent)].get()
		                        : nullptr;
		node->path = above ? above->path + QLatin1Char('/') + path_grammar::escaped(node->name)
		                   : path_grammar::escaped(node->name);
		node->kind = QStringLiteral("group");
		node->shownKind = QStringLiteral("group");
		for (std::size_t c = 0; c < families.size(); ++c) {
			const auto category = families[c];
			for (const auto at : group.endpoints[c]) {
				if (at >= all[c].size())
					continue;
				const auto& endpoint = all[c][at];
				auto item = std::make_unique<Node>();
				item->name = text(endpoint.name);
				item->path = path_grammar::endpoint(node->path, item->name);
				item->kind = QStringLiteral("endpoint");
				item->shownKind = category == descriptor::Category::Command   ? QStringLiteral("command")
				                  : category == descriptor::Category::Service ? QStringLiteral("service")
				                                                              : schema_text::valueKind(schema, endpoint.typeId);
				item->type = typeOf(category, schema, endpoint);
				item->typeName = typeNameOf(category, schema, endpoint);
				item->access = accessText(category, endpoint);
				item->mark = accessMark(category, endpoint);
				item->category = static_cast<int>(c);
				item->typeId = endpoint.typeId;
				item->id = endpoint.id;
				item->place.path = item->path;
				if (category == descriptor::Category::Service)
					addSections(*item, endpoint.responseTypeId);
				else
					item->expandable = hasMembers(schema, endpoint.typeId);
				item->parent = node.get();
				item->row = static_cast<int>(node->children.size());
				node->children.push_back(std::move(item));
				++node->counts[c];
			}
		}
		made[g] = std::move(node);
	}
	// Everything a group holds counted, deepest first.
	for (auto g = made.size(); g-- > 0;) {
		const auto parent = outline.groups[g].parent;
		if (parent >= 0 && static_cast<std::size_t>(parent) < g)
			for (std::size_t c = 0; c < families.size(); ++c)
				made[static_cast<std::size_t>(parent)]->counts[c] += made[g]->counts[c];
	}
	// The groups shown: those that hold something.
	groups_ = 0;
	std::vector<Node*> placed(made.size(), nullptr);
	for (std::size_t g = 0; g < made.size(); ++g) {
		auto& group = made[g];
		group->count = group->counts[0] + group->counts[1] + group->counts[2];
		if (group->count == 0)
			continue;
		const auto parent = outline.groups[g].parent;
		Node* under = parent >= 0 && static_cast<std::size_t>(parent) < g && placed[static_cast<std::size_t>(parent)]
		                  ? placed[static_cast<std::size_t>(parent)]
		                  : root.get();
		// Subgroups first: before the endpoints the group already holds.
		auto at = under->children.begin();
		while (at != under->children.end() && (*at)->kind == QStringLiteral("group"))
			++at;
		group->parent = under;
		placed[g] = group.get();
		++groups_;
		for (Node* up = under; up && up != root.get(); up = up->parent)
			++up->groups;
		under->children.insert(at, std::move(group));
		for (int row = 0; row < static_cast<int>(under->children.size()); ++row)
			under->children[static_cast<std::size_t>(row)]->row = row;
	}
	tree_.setRoot(std::move(root));
	regions_ = headerRegions(input);
}

DescriptorContent::~DescriptorContent() = default;

void DescriptorContent::addSections(Node& service, std::uint32_t responseType)
{
	const auto& schema = schema_->schema;
	const auto add = [&](const QString& name, const QString& kind, TypeId type, bool reply) {
		if (!hasMembers(schema, type))
			return;
		auto row = std::make_unique<Node>();
		row->name = name;
		row->kind = kind;
		row->path = service.path;
		row->type = typeText(schema, type);
		row->typeName = schema_text::typeName(schema, type);
		row->shownKind = schema_text::valueKind(schema, type);
		row->category = service.category;
		row->typeId = type;
		row->expandable = true;
		if (reply) {
			row->place.inReply = true;
			row->place.replyType = type;
		} else {
			row->place = service.place;
		}
		row->parent = &service;
		row->row = static_cast<int>(service.children.size());
		service.children.push_back(std::move(row));
	};
	add(tr("Request"), QStringLiteral("request"), service.typeId, false);
	add(tr("Response"), QStringLiteral("response"), responseType, true);
}

void DescriptorContent::populate(Node& node)
{
	if (!schema_ || !node.expandable || !node.children.empty())
		return;
	const auto& schema = schema_->schema;
	const bool ofReply = node.kind == QStringLiteral("response");
	std::vector<std::unique_ptr<Node>> rows;
	for (const auto& member : schema.members(membersOf(schema, node.typeId))) {
		auto child = std::make_unique<Node>();
		child->name = text(member.name);
		child->path = memberPath(node.path, ofReply, child->name);
		child->place = memberPlace(schema, node.place, node.typeId, child->name);
		child->kind = QStringLiteral("member");
		child->type = typeText(schema, member.typeId);
		child->typeName = schema_text::typeName(schema, member.typeId);
		child->category = node.category;
		child->shownKind = schema_text::valueKind(schema, member.typeId);
		child->typeId = member.typeId;
		child->expandable = hasMembers(schema, member.typeId);
		rows.push_back(std::move(child));
	}
	tree_.append(node, std::move(rows));
}

void DescriptorContent::openMatches(const QString& filter)
{
	if (!schema_)
		return;
	const auto& schema = schema_->schema;
	const auto hit = [&](const QString& name, const QString& path) {
		return name.contains(filter, Qt::CaseInsensitive) || path.contains(filter, Qt::CaseInsensitive);
	};
	// The way to every match not inside another: member indexes from its
	// endpoint, or from its Service's Request or Response.
	struct Route {
		Node* endpoint;
		std::vector<std::uint32_t> steps;
	};
	std::vector<Route> routes;
	// A bound on the search, so a find in a large descriptor - or one whose
	// types nest and repeat - stays quick; and on the matches it opens.
	schema_text::RowBudget budget{maxFindVisits};
	std::vector<std::uint32_t> steps;
	// The schema bounds the depth: a type nests at most Limits::maxTypeDepth.
	std::function<void(Node*, TypeId, const QString&, bool)> walk = [&](Node* endpoint, TypeId id, const QString& path,
	                                                                    bool ofReply) {
		const auto members = schema.members(membersOf(schema, id));
		for (std::uint32_t i = 0; i < members.size(); ++i) {
			if (routes.size() >= maxFindMatches)
				budget.cut = true;
			if (budget.cut || !budget.take())
				return;
			const auto name = text(members[i].name);
			const auto childPath = memberPath(path, ofReply, name);
			steps.push_back(i);
			if (hit(name, childPath))
				routes.push_back({endpoint, steps});
			else
				walk(endpoint, members[i].typeId, childPath, false);
			steps.pop_back();
		}
	};
	std::function<void(Node&)> endpoints = [&](Node& node) {
		for (auto& child : node.children) {
			if (child->kind == QStringLiteral("endpoint")) {
				// A match shows everything below it: nothing to open.
				if (hit(child->name, child->path))
					continue;
				if (child->category != 2) {
					walk(child.get(), child->typeId, child->path, false);
					continue;
				}
				for (auto& section : child->children)
					if (!hit(section->name, section->path))
						walk(section.get(), section->typeId, section->path, section->place.inReply);
			} else {
				endpoints(*child);
			}
		}
	};
	endpoints(tree_.root());
	findLimited_ = budget.cut;
	// Rows made stay, so their number is bounded too.
	std::size_t made = 0;
	for (const auto& route : routes) {
		if (made >= maxFindRows) {
			findLimited_ = true;
			break;
		}
		Node* at = route.endpoint;
		for (const auto slot : route.steps) {
			const auto before = at->children.size();
			populate(*at);
			made += at->children.size() - before;
			if (slot >= at->children.size())
				break;
			at = at->children[slot].get();
		}
	}
}

QString DescriptorContent::fingerprintGroups() const
{
	auto digits = fingerprint_.mid(2);
	QStringList groups;
	for (qsizetype i = 0; i < digits.size(); i += 4)
		groups << digits.mid(i, 4);
	return groups.join(QLatin1Char(' '));
}

namespace {
// A name or type as one cell: a tab or line break in it cannot split a row.
QString cell(QString text)
{
	text.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
	text.replace(QLatin1Char('\t'), QStringLiteral("\\t"));
	text.replace(QLatin1Char('\n'), QStringLiteral("\\n"));
	text.replace(QLatin1Char('\r'), QStringLiteral("\\r"));
	return text;
}

// The shown rows below an index, with the node each stands for. Members not
// made into rows yet are read from the schema: a row shown but never opened
// shows all its members, so they are copied whole.
struct Walk {
	const QAbstractItemModel& model;
	const rt::RuntimeSchema& schema;
	std::function<const Node*(const QModelIndex&)> node;
	// Rows a copy writes at most: types that nest and repeat can expand past
	// anything worth copying.
	schema_text::RowBudget& budget;

	bool take() const { return budget.take(); }

	static bool unmade(const Node* at) { return at && at->expandable && at->children.empty(); }

	// What the descriptor declares for a row, ending a line of text.
	static QString said(const DescriptorFacts& facts)
	{
		return facts.words.isEmpty() ? QString{} : QStringLiteral(" · ") + cell(facts.words);
	}
	// The same as JSON's keys and as TSV's last cells.
	static void insert(QJsonObject& object, const DescriptorFacts& facts)
	{
		if (!facts.unit.isEmpty())
			object.insert(QStringLiteral("unit"), facts.unit);
		if (!facts.range.isEmpty())
			object.insert(QStringLiteral("range"), facts.range);
		if (!facts.step.isEmpty())
			object.insert(QStringLiteral("step"), facts.step);
		if (!facts.defaultText.isEmpty())
			object.insert(QStringLiteral("default"), facts.defaultText);
	}
	static QString cells(const DescriptorFacts& facts)
	{
		return cell(facts.unit) + QLatin1Char('\t') + cell(facts.range) + QLatin1Char('\t') + cell(facts.step) +
		       QLatin1Char('\t') + cell(facts.defaultText);
	}
	static bool isGroup(const Node* at) { return at->kind == QStringLiteral("group"); }
	static QString idOf(const Node* at)
	{
		return at->kind == QStringLiteral("endpoint") ? schema_text::idText(at->id) : QString{};
	}
	DescriptorFacts factsOf(const Node* at) const
	{
		return isGroup(at) ? DescriptorFacts{} : factsAt(schema, at->place, at->typeId);
	}

	QString lines(const QModelIndex& index, int depth, bool withSelf) const
	{
		QString out;
		const auto* at = node(index);
		if (withSelf) {
			if (!take())
				return out;
			out += QString(depth * 2, QLatin1Char(' ')) + cell(at->name);
			if (!at->type.isEmpty())
				out += QStringLiteral(": ") + cell(at->type);
			if (!at->access.isEmpty())
				out += QStringLiteral(" (") + cell(at->access) + QLatin1Char(')');
			out += said(factsOf(at)) + QLatin1Char('\n');
		}
		const auto below = withSelf ? depth + 1 : depth;
		if (unmade(at))
			return out + memberLines(at->typeId, at->place, below);
		for (int row = 0; row < model.rowCount(index); ++row)
			out += lines(model.index(row, 0, index), below, true);
		return out;
	}

	QString memberLines(TypeId id, const DescriptorPlace& place, int depth) const
	{
		QString out;
		for (const auto& member : schema.members(membersOf(schema, id))) {
			if (!take())
				break;
			const auto name = text(member.name);
			const auto at = memberPlace(schema, place, id, name);
			out += QString(depth * 2, QLatin1Char(' ')) + cell(name) + QStringLiteral(": ") +
			       cell(typeText(schema, member.typeId)) + said(factsAt(schema, at, member.typeId)) + QLatin1Char('\n');
			out += memberLines(member.typeId, at, depth + 1);
		}
		return out;
	}

	// A category or group: its children by name. An endpoint or member: its
	// type and access, and its members under "members" - no name can collide.
	QJsonValue json(const QModelIndex& index) const
	{
		const auto* at = node(index);
		QJsonObject children;
		if (unmade(at)) {
			children = memberJson(at->typeId, at->place);
		} else {
			for (int row = 0; row < model.rowCount(index); ++row) {
				const auto child = model.index(row, 0, index);
				if (!take())
					break;
				children.insert(node(child)->name, json(child));
			}
		}
		if (at->type.isEmpty())
			return children;
		QJsonObject object{{QStringLiteral("type"), at->type}};
		// A named type also by its name alone (v3.1): "adc::Config".
		if (!at->typeName.isEmpty())
			object.insert(QStringLiteral("typeName"), at->typeName);
		if (!at->access.isEmpty())
			object.insert(QStringLiteral("access"), at->access);
		insert(object, factsOf(at));
		if (const auto id = idOf(at); !id.isEmpty())
			object.insert(QStringLiteral("id"), id);
		if (!children.isEmpty())
			object.insert(QStringLiteral("members"), children);
		return object;
	}

	QJsonObject memberJson(TypeId id, const DescriptorPlace& place) const
	{
		QJsonObject out;
		for (const auto& member : schema.members(membersOf(schema, id))) {
			if (!take())
				break;
			QJsonObject object{{QStringLiteral("type"), typeText(schema, member.typeId)}};
			if (const auto name = schema_text::typeName(schema, member.typeId); !name.isEmpty())
				object.insert(QStringLiteral("typeName"), name);
			const auto memberName = text(member.name);
			const auto at = memberPlace(schema, place, id, memberName);
			insert(object, factsAt(schema, at, member.typeId));
			if (const auto members = memberJson(member.typeId, at); !members.isEmpty())
				object.insert(QStringLiteral("members"), members);
			out.insert(memberName, object);
		}
		return out;
	}

	QString tsv(const QModelIndex& index, bool withSelf) const
	{
		QString out;
		const auto* at = node(index);
		if (withSelf) {
			if (!take())
				return out;
			out += cell(at->path) + QLatin1Char('\t') + at->kind + QLatin1Char('\t') + cell(at->type) +
			       QLatin1Char('\t') + cell(at->access) + QLatin1Char('\t') + cell(at->typeName) +
			       QLatin1Char('\t') + cells(factsOf(at)) + QLatin1Char('\t') + idOf(at) + QLatin1Char('\n');
		}
		if (unmade(at))
			return out + memberTsv(at->typeId, at->place, at->path, at->kind == QStringLiteral("response"));
		for (int row = 0; row < model.rowCount(index); ++row)
			out += tsv(model.index(row, 0, index), true);
		return out;
	}

	QString memberTsv(TypeId id, const DescriptorPlace& place, const QString& path, bool ofReply) const
	{
		QString out;
		for (const auto& member : schema.members(membersOf(schema, id))) {
			if (!take())
				break;
			const auto name = text(member.name);
			const auto childPath = memberPath(path, ofReply, name);
			const auto at = memberPlace(schema, place, id, name);
			out += cell(childPath) + QStringLiteral("\tmember\t") + cell(typeText(schema, member.typeId)) +
			       QStringLiteral("\t\t") + cell(schema_text::typeName(schema, member.typeId)) + QLatin1Char('\t') +
			       cells(factsAt(schema, at, member.typeId)) + QStringLiteral("\t\n");
			out += memberTsv(member.typeId, at, childPath, false);
		}
		return out;
	}
};

quint32 readU32(std::span<const std::byte> bytes, std::size_t at)
{
	quint32 value = 0;
	for (std::size_t i = 0; i < 4 && at + i < bytes.size(); ++i)
		value |= static_cast<quint32>(bytes[at + i]) << (8 * i);
	return value;
}
} // namespace

// The 64-byte header's fields (doc/WireV3.md) and the sections that follow.
QVariantList DescriptorContent::headerRegions(std::span<const std::byte> bytes)
{
	QVariantList regions;
	if (bytes.size() < 64)
		return regions;
	const auto region = [&](qint64 offset, qint64 length, const QString& name, const QString& kind, int depth) {
		regions.push_back(QVariantMap{{QStringLiteral("offset"), offset},
		                              {QStringLiteral("length"), length},
		                              {QStringLiteral("name"), name},
		                              {QStringLiteral("path"), depth == 0 ? name : tr("header › %1").arg(name)},
		                              {QStringLiteral("kind"), kind},
		                              {QStringLiteral("depth"), depth}});
	};
	region(0, 64, tr("header"), QStringLiteral("header"), 0);
	const struct {
		int offset, length;
		const char* name;
	} fields[] = {{0, 4, "magic"},
	              {4, 2, "major"},
	              {6, 2, "minor"},
	              {8, 2, "headerBytes"},
	              {10, 2, "flags"},
	              {12, 4, "totalBytes"},
	              {16, 8, "fingerprint"},
	              {24, 4, "typeCount"},
	              {28, 4, "fieldCatalogCount"},
	              {32, 4, "fieldCount"},
	              {36, 4, "commandCatalogCount"},
	              {40, 4, "commandCount"},
	              {44, 4, "serviceCatalogCount"},
	              {48, 4, "serviceCount"},
	              {52, 4, "typesOffset"},
	              {56, 4, "catalogsOffset"},
	              {60, 4, "endpointsOffset"}};
	for (const auto& field : fields)
		region(field.offset, field.length, QString::fromLatin1(field.name), QStringLiteral("field"), 1);
	const qint64 total = std::min<qint64>(readU32(bytes, 12), static_cast<qint64>(bytes.size()));
	const qint64 types = readU32(bytes, 52), catalogs = readU32(bytes, 56), endpoints = readU32(bytes, 60);
	if (types >= 64 && types <= catalogs && catalogs <= endpoints && endpoints <= total) {
		if (catalogs > types)
			region(types, catalogs - types, tr("types"), QStringLiteral("section"), 0);
		if (endpoints > catalogs)
			region(catalogs, endpoints - catalogs, tr("catalogs"), QStringLiteral("section"), 0);
		if (total > endpoints)
			region(endpoints, total - endpoints, tr("endpoints"), QStringLiteral("section"), 0);
	}
	return regions;
}

int DescriptorContent::setFilter(const QString& text)
{
	return valid_ ? tree_find::setFilter(shown_, findLimited_, text, [this](const QString& filter) { openMatches(filter); }) : 0;
}

bool DescriptorContent::matches(const QModelIndex& index) const
{
	return shown_.matches(index);
}

const DescriptorTreeModel::Node* DescriptorContent::nodeOf(const QModelIndex& index) const
{
	// Only a shown row: an index of another model, or none, names nothing.
	return tree_find::nodeOf(shown_, tree_, index);
}

QString DescriptorContent::pathOf(const QModelIndex& index) const
{
	const auto* at = nodeOf(index);
	return at ? at->path : QString{};
}

QVariantMap DescriptorContent::about(const QModelIndex& index) const
{
	const auto* at = nodeOf(index);
	if (!at)
		return {};
	// A member belongs to its endpoint, whose path no member's name is part of.
	const auto* owner = at;
	while (owner && owner->kind != QStringLiteral("endpoint"))
		owner = owner->parent;
	QVariantMap out{{QStringLiteral("path"), at->path},
	                {QStringLiteral("endpoint"), owner ? owner->path : at->path},
	                {QStringLiteral("name"), at->name},
	                {QStringLiteral("kind"), at->kind},
	                {QStringLiteral("shownKind"), at->shownKind},
	                {QStringLiteral("type"), at->type},
	                {QStringLiteral("mark"), at->mark}};
	// A Command has no mark and a Service none: only a Field is read. A row
	// below an array stands for every element: it has no path of one value.
	const bool watchable = owner && owner->mark.startsWith(QLatin1Char('r')) && !at->place.repeated;
	out.insert(QStringLiteral("watchable"), watchable);
	out.insert(QStringLiteral("plottable"), watchable && schema_ && hasNumbers(schema_->schema, at->typeId));
	using Tree = DescriptorTreeModel;
	out.insert(QStringLiteral("idText"), index.data(Tree::IdTextRole));
	out.insert(QStringLiteral("idWire"), index.data(Tree::IdWireRole));
	out.insert(QStringLiteral("facts"), index.data(Tree::FactsRole));
	out.insert(QStringLiteral("countText"), index.data(Tree::CountTextRole));
	return out;
}

QString DescriptorContent::rowOf(const QModelIndex& index) const
{
	const auto* at = nodeOf(index);
	if (!at || !schema_)
		return {};
	const auto facts = at->kind == QStringLiteral("group") ? DescriptorFacts{}
	                                                       : factsAt(schema_->schema, at->place, at->typeId);
	return cell(at->name) + QLatin1Char('\t') + cell(at->type) + QLatin1Char('\t') + cell(at->access) +
	       QLatin1Char('\t') + Walk::cells(facts) + QLatin1Char('\t') + Walk::idOf(at);
}

QString DescriptorContent::textOf(const QModelIndex& index, const QString& format) const
{
	const auto* at = nodeOf(index);
	if (!at || !schema_)
		return {};
	schema_text::RowBudget budget{maxCopiedRows};
	const Walk walk{shown_, schema_->schema, [this](const QModelIndex& shown) { return nodeOf(shown); }, budget};
	return tree_copy::text(
	    format, budget, copyCut_, maxCopiedRows, [&](QJsonObject& object) { object.insert(at->name, walk.json(index)); },
	    [&] { return tsvHeader() + walk.tsv(index, true); }, [&] { return walk.lines(index, 0, true); });
}

QString DescriptorContent::textOfAll(const QString& format) const
{
	if (!schema_)
		return {};
	schema_text::RowBudget budget{maxCopiedRows};
	const Walk walk{shown_, schema_->schema, [this](const QModelIndex& shown) { return nodeOf(shown); }, budget};
	return tree_copy::text(
	    format, budget, copyCut_, maxCopiedRows,
	    [&](QJsonObject& object) {
		    for (int row = 0; row < shown_.rowCount(); ++row) {
			    const auto child = shown_.index(row, 0);
			    object.insert(nodeOf(child)->name, walk.json(child));
		    }
	    },
	    [&] { return tsvHeader() + walk.tsv({}, false); }, [&] { return walk.lines({}, 0, false); });
}

QString DescriptorContent::findLimitText() const
{
	return tr("Find looks through %L1 members and opens %L2 matches at most. Narrow the search to find the rest.")
	    .arg(maxFindVisits)
	    .arg(maxFindMatches);
}

QString DescriptorContent::copyNote() const
{
	return tree_copy::note(copyCut_, maxCopiedRows);
}

QString DescriptorContent::tsvHeader()
{
	return QStringLiteral("path\tkind\ttype\taccess\ttypeName\tunit\trange\tstep\tdefault\tid\n");
}

QString DescriptorContent::summary() const
{
	if (!valid_)
		return {};
	const auto count = [](int n, const QString& one, const QString& many) {
		return n == 1 ? one : many.arg(n);
	};
	return tr("%1 · %2 · %3 · %4")
	    .arg(count(counts_[0], tr("1 Field"), tr("%1 Fields")), count(counts_[1], tr("1 Command"), tr("%1 Commands")),
	         count(counts_[2], tr("1 Service"), tr("%1 Services")), count(types_, tr("1 type"), tr("%1 types")));
}
} // namespace telemetry::ux
