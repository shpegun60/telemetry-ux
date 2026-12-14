/*
 * @file DescriptorContent.cpp
 * @brief A descriptor.bin parsed for the viewer: its identity, its counts and its endpoint tree.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "DescriptorContent.hpp"
#include "DynamicModels.hpp"
#include <Telemetry/UX/PathGrammar.hpp>
#include <Telemetry/UX/SchemaText.hpp>
#include <telemetry/descriptor/Format.hpp>
#include <telemetry/runtime/RuntimeSchema.hpp>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <cstdint>
#include <functional>
#include <span>

namespace telemetry::ux {
namespace rt = telemetry::runtime;

DescriptorTreeModel::DescriptorTreeModel(QObject* parent)
    : QAbstractItemModel(parent), root_(std::make_unique<Node>())
{}

DescriptorTreeModel::~DescriptorTreeModel() = default;

void DescriptorTreeModel::setRoot(std::unique_ptr<Node> root)
{
	beginResetModel();
	root_ = std::move(root);
	endResetModel();
}

void DescriptorTreeModel::append(Node& under, std::vector<std::unique_ptr<Node>> rows)
{
	if (rows.empty())
		return;
	const auto first = static_cast<int>(under.children.size());
	const auto at = &under == root_.get() ? QModelIndex{} : createIndex(under.row, 0, &under);
	beginInsertRows(at, first, first + static_cast<int>(rows.size()) - 1);
	for (auto& row : rows) {
		row->parent = &under;
		row->row = static_cast<int>(under.children.size());
		under.children.push_back(std::move(row));
	}
	under.expandable = false;
	endInsertRows();
}

bool DescriptorTreeModel::hasChildren(const QModelIndex& parentIndex) const
{
	const auto* owner = node(parentIndex);
	return owner && (!owner->children.empty() || owner->expandable);
}

bool DescriptorTreeModel::canFetchMore(const QModelIndex& parentIndex) const
{
	const auto* owner = node(parentIndex);
	return owner && owner->expandable && owner->children.empty();
}

void DescriptorTreeModel::fetchMore(const QModelIndex& parentIndex)
{
	if (auto* owner = node(parentIndex); owner && canFetchMore(parentIndex) && populate)
		populate(*owner);
}

DescriptorTreeModel::Node* DescriptorTreeModel::node(const QModelIndex& index) const noexcept
{
	return index.isValid() ? static_cast<Node*>(index.internalPointer()) : root_.get();
}

QModelIndex DescriptorTreeModel::index(int row, int column, const QModelIndex& parentIndex) const
{
	const auto* owner = node(parentIndex);
	if (!owner || column != 0 || row < 0 || row >= static_cast<int>(owner->children.size()))
		return {};
	return createIndex(row, 0, owner->children[static_cast<std::size_t>(row)].get());
}

QModelIndex DescriptorTreeModel::parent(const QModelIndex& child) const
{
	const auto* at = node(child);
	if (!child.isValid() || !at || !at->parent || at->parent == root_.get())
		return {};
	return createIndex(at->parent->row, 0, at->parent);
}

int DescriptorTreeModel::rowCount(const QModelIndex& parentIndex) const
{
	const auto* owner = node(parentIndex);
	return owner ? static_cast<int>(owner->children.size()) : 0;
}

int DescriptorTreeModel::columnCount(const QModelIndex&) const
{
	return 1;
}

QVariant DescriptorTreeModel::data(const QModelIndex& index, int role) const
{
	const auto* at = node(index);
	if (!index.isValid() || !at)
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
		default:
			return {};
	}
}

QHash<int, QByteArray> DescriptorTreeModel::roleNames() const
{
	return {{NameRole, "name"},   {KindRole, "kind"},         {TypeRole, "typeText"}, {AccessRole, "access"},
	        {CountRole, "count"}, {CategoryRole, "category"}, {PathRole, "path"},
	        {AccessMarkRole, "accessMark"}, {ShownKindRole, "shownKind"}, {CountTextRole, "countText"}};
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

bool hasMembers(const rt::RuntimeSchema& schema, TypeId id)
{
	return !schema.members(membersOf(schema, id)).empty();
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
	// The reason in words first; the parse below then only builds.
	if (const auto problem = check(bytes); problem.kind != Problem::None) {
		error_ = phrase(problem);
		return;
	}
	auto parsedSchema = std::make_unique<Schema>();
	parsedSchema->bytes = bytes;
	const std::span<const std::byte> input{reinterpret_cast<const std::byte*>(parsedSchema->bytes.constData()),
	                                       static_cast<std::size_t>(parsedSchema->bytes.size())};
	rt::RuntimeSchemaWorkspace sizing{{}, {}, {}, {}, {}};
	const auto required = rt::RuntimeSchema::parse(input, sizing);
	if (!required && required.status != rt::Status::Capacity) {
		error_ = phrase({Problem::Layout});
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
		error_ = phrase({Problem::Layout});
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

void DescriptorContent::populate(Node& node)
{
	if (!schema_ || !node.expandable || !node.children.empty())
		return;
	const auto& schema = schema_->schema;
	std::vector<std::unique_ptr<Node>> rows;
	for (const auto& member : schema.members(membersOf(schema, node.typeId))) {
		auto child = std::make_unique<Node>();
		child->name = text(member.name);
		child->path = node.path + QLatin1Char('.') + child->name;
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
	// The way to every match not inside another: member indexes from its endpoint.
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
	std::function<void(Node*, TypeId, const QString&)> walk = [&](Node* endpoint, TypeId id, const QString& path) {
		const auto members = schema.members(membersOf(schema, id));
		for (std::uint32_t i = 0; i < members.size(); ++i) {
			if (routes.size() >= maxFindMatches)
				budget.cut = true;
			if (budget.cut || !budget.take())
				return;
			const auto name = text(members[i].name);
			const auto childPath = path + QLatin1Char('.') + name;
			steps.push_back(i);
			if (hit(name, childPath))
				routes.push_back({endpoint, steps});
			else
				walk(endpoint, members[i].typeId, childPath);
			steps.pop_back();
		}
	};
	std::function<void(Node&)> endpoints = [&](Node& node) {
		for (auto& child : node.children) {
			if (child->kind == QStringLiteral("endpoint")) {
				// A match shows everything below it: nothing to open.
				if (!hit(child->name, child->path))
					walk(child.get(), child->typeId, child->path);
			} else {
				endpoints(*child);
			}
		}
	};
	const auto* root = tree_.nodeAt({});
	if (!root)
		return;
	endpoints(const_cast<Node&>(*root));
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
			out += QLatin1Char('\n');
		}
		const auto below = withSelf ? depth + 1 : depth;
		if (unmade(at))
			return out + memberLines(at->typeId, below);
		for (int row = 0; row < model.rowCount(index); ++row)
			out += lines(model.index(row, 0, index), below, true);
		return out;
	}

	QString memberLines(TypeId id, int depth) const
	{
		QString out;
		for (const auto& member : schema.members(membersOf(schema, id))) {
			if (!take())
				break;
			out += QString(depth * 2, QLatin1Char(' ')) + cell(text(member.name)) + QStringLiteral(": ") +
			       cell(typeText(schema, member.typeId)) + QLatin1Char('\n');
			out += memberLines(member.typeId, depth + 1);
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
			children = memberJson(at->typeId);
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
		if (!children.isEmpty())
			object.insert(QStringLiteral("members"), children);
		return object;
	}

	QJsonObject memberJson(TypeId id) const
	{
		QJsonObject out;
		for (const auto& member : schema.members(membersOf(schema, id))) {
			if (!take())
				break;
			QJsonObject object{{QStringLiteral("type"), typeText(schema, member.typeId)}};
			if (const auto name = schema_text::typeName(schema, member.typeId); !name.isEmpty())
				object.insert(QStringLiteral("typeName"), name);
			if (const auto members = memberJson(member.typeId); !members.isEmpty())
				object.insert(QStringLiteral("members"), members);
			out.insert(text(member.name), object);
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
			       QLatin1Char('\n');
		}
		if (unmade(at))
			return out + memberTsv(at->typeId, at->path);
		for (int row = 0; row < model.rowCount(index); ++row)
			out += tsv(model.index(row, 0, index), true);
		return out;
	}

	QString memberTsv(TypeId id, const QString& path) const
	{
		QString out;
		for (const auto& member : schema.members(membersOf(schema, id))) {
			if (!take())
				break;
			const auto childPath = path + QLatin1Char('.') + text(member.name);
			out += cell(childPath) + QStringLiteral("\tmember\t") + cell(typeText(schema, member.typeId)) +
			       QStringLiteral("\t\t") + cell(schema_text::typeName(schema, member.typeId)) + QLatin1Char('\n');
			out += memberTsv(member.typeId, childPath);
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
	if (!valid_)
		return 0;
	const auto trimmed = text.trimmed();
	// The same find again (Enter after the typing paused): nothing to redo.
	if (trimmed == shown_.text())
		return shown_.setText(trimmed);
	findLimited_ = false;
	if (!trimmed.isEmpty()) {
		// Rows are made with no find shown: a proxy that filters looks through
		// every made row below a parent for each row added there.
		shown_.setText({});
		openMatches(trimmed);
	}
	return shown_.setText(trimmed);
}

bool DescriptorContent::matches(const QModelIndex& index) const
{
	return shown_.matches(index);
}

const DescriptorTreeModel::Node* DescriptorContent::nodeOf(const QModelIndex& index) const
{
	// Only a shown row: an index of another model, or none, names nothing.
	if (!index.isValid() || index.model() != &shown_)
		return nullptr;
	return tree_.nodeAt(shown_.mapToSource(index));
}

QString DescriptorContent::pathOf(const QModelIndex& index) const
{
	const auto* at = nodeOf(index);
	return at ? at->path : QString{};
}

QString DescriptorContent::rowOf(const QModelIndex& index) const
{
	const auto* at = nodeOf(index);
	return at ? cell(at->name) + QLatin1Char('\t') + cell(at->type) + QLatin1Char('\t') + cell(at->access)
	          : QString{};
}

QString DescriptorContent::textOf(const QModelIndex& index, const QString& format) const
{
	const auto* at = nodeOf(index);
	if (!at || !schema_)
		return {};
	schema_text::RowBudget budget{maxCopiedRows};
	const Walk walk{shown_, schema_->schema, [this](const QModelIndex& shown) { return nodeOf(shown); }, budget};
	if (format == QStringLiteral("json")) {
		QJsonObject object{{at->name, walk.json(index)}};
		if ((copyCut_ = budget.cut))
			object.insert(QStringLiteral("…"), cutShort());
		return QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Indented));
	}
	// The note is added after the walk: the walk is what tells whether the bound was reached.
	auto out = format == QStringLiteral("tsv") ? QStringLiteral("path\tkind\ttype\taccess\ttypeName\n") + walk.tsv(index, true)
	                                           : walk.lines(index, 0, true);
	if ((copyCut_ = budget.cut))
		out += cutShort() + QLatin1Char('\n');
	return out;
}

QString DescriptorContent::textOfAll(const QString& format) const
{
	if (!schema_)
		return {};
	schema_text::RowBudget budget{maxCopiedRows};
	const Walk walk{shown_, schema_->schema, [this](const QModelIndex& shown) { return nodeOf(shown); }, budget};
	if (format == QStringLiteral("json")) {
		QJsonObject object;
		for (int row = 0; row < shown_.rowCount(); ++row) {
			const auto child = shown_.index(row, 0);
			object.insert(nodeOf(child)->name, walk.json(child));
		}
		if ((copyCut_ = budget.cut))
			object.insert(QStringLiteral("…"), cutShort());
		return QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Indented));
	}
	auto out = format == QStringLiteral("tsv") ? QStringLiteral("path\tkind\ttype\taccess\ttypeName\n") + walk.tsv({}, false)
	                                           : walk.lines({}, 0, false);
	if ((copyCut_ = budget.cut))
		out += cutShort() + QLatin1Char('\n');
	return out;
}

QString DescriptorContent::findLimitText() const
{
	return tr("Find looks through %L1 members and opens %L2 matches at most. Narrow the search to find the rest.")
	    .arg(maxFindVisits)
	    .arg(maxFindMatches);
}

QString DescriptorContent::copyNote() const
{
	return copyCut_ ? tr("Copied the first %L1 rows; the rest was not copied.").arg(maxCopiedRows) : QString{};
}

QString DescriptorContent::cutShort()
{
	return tr("… copied the first %L1 rows; the rest was not copied").arg(maxCopiedRows);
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
