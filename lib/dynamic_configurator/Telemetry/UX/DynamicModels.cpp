/*
 * @file DynamicModels.cpp
 * @brief Materialize Qt-owned metadata and bounded pages of Inspector nodes.
 * @author Ruslan Kovtun (shpegun60), codexAi
 * SPDX-License-Identifier: MIT
 */
#include <QtCore/QRegularExpression>
#include "DynamicModels.hpp"
#include "EndpointPreviews.hpp"
#include <Telemetry/UX/QmlTypes.hpp>
#include <Telemetry/UX/SchemaText.hpp>
#include <Telemetry/UX/ScalarEditor.hpp>
#include <Telemetry/UX/ScalarEditorMetadata.hpp>
#include <Telemetry/UX/ValueLimitsWords.hpp>
#include <Telemetry/UX/ValueWords.hpp>
#include <Telemetry/UX/WatchLeaves.hpp>
#include <Telemetry/UX/PathGrammar.hpp>

#include <QtCore/QCoreApplication>
#include <QtCore/QHash>
#include <QtCore/QLocale>
#include <QtCore/QPointer>
#include <QtCore/QString>

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <cstdint>
#include <limits>
#include <type_traits>
#include <utility>
#include <vector>

namespace telemetry::ux {
namespace {
namespace ins = telemetry::integration::inspector;
using Category = telemetry::descriptor::Category;
using Kind = telemetry::TypeKind;
using Code = telemetry::ScalarCode;

QString text(std::string_view value)
{
	return QString::fromUtf8(value.data(), static_cast<qsizetype>(value.size()));
}

template<class T>
QString integerText(T value)
{
	std::array<char, 32> buffer{};
	const auto result = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value);
	return result.ec == std::errc{} ? QString::fromLatin1(buffer.data(), result.ptr - buffer.data())
	                                : QString{};
}

QString scalarNumberText(const ins::ScalarValue& scalar)
{
	return std::visit([](const auto& number) { return detail::scalarEditorText(number); },
	                  scalar.value);
}

QString scalarText(const ins::ScalarValue& scalar)
{
	auto value = scalarNumberText(scalar);
	if (scalar.enumValue)
		value = scalar.enumKnown
		            ? text(scalar.enumName) + QStringLiteral(" (") + value + QLatin1Char(')')
		            : value + QStringLiteral(" (unknown)");
	return value;
}

QString scalarType(Code code)
{
	switch (code) {
		case Code::Bool:
			return QStringLiteral("bool");
		case Code::U8:
			return QStringLiteral("u8");
		case Code::S8:
			return QStringLiteral("i8");
		case Code::U16:
			return QStringLiteral("u16");
		case Code::S16:
			return QStringLiteral("i16");
		case Code::U32:
			return QStringLiteral("u32");
		case Code::S32:
			return QStringLiteral("i32");
		case Code::U64:
			return QStringLiteral("u64");
		case Code::S64:
			return QStringLiteral("i64");
		case Code::F32:
			return QStringLiteral("f32");
		case Code::F64:
			return QStringLiteral("f64");
	}
	return {};
}

struct Row {
	quintptr token = 0;
	Row* parent = nullptr;
	int row = 0;
	QString name, detail, value, type, path, editorText, accessText, responseTypeText;
	// What the device holds of it, as it was read last; "" where it is no Field's.
	QString deviceText;
	// A Command's arguments or a Service's signature: "(bool)", "(f32, f32) -> f32".
	QString signature;
	QString canonicalText;
	QString editorKind = QStringLiteral("text");
	QVariantList valuePath;
	std::uint32_t endpointId = 0, totalChildren = 0;
	// A value array's element count (its children are ranges of 128 when it
	// is longer); and a range row, whose children are the elements
	// [rangeFirst, rangeFirst + rangeCount) of its array.
	std::uint32_t elements = 0;
	bool valueRange = false;
	// DT-1: an array or a range of one whose elements are scalars or enums
	// (its children are grid rows, or ranges of 1024 of them), and a grid
	// row: a range of up to eight of those elements, shown as one row.
	bool scalars = false, grid = false;
	TypeId typeId = 0, responseTypeId = 0;
	std::uint32_t wireBytes = 0, responseWireBytes = 0;
	std::uint32_t previewFieldId = 0, previewOffset = 0, previewFieldBytes = 0;
	std::uint32_t rangeFirst = 0, rangeCount = 0;
	// The row's values as leaf ordinals of its Field: [leafFirst, leafFirst + leafCount).
	std::uint32_t leafFirst = 0, leafCount = 0;
	// A group's endpoints, everything under it, and of each family, and its
	// groups under it.
	std::uint32_t count = 0, fields = 0, commands = 0, services = 0, groups = 0;
	int category = 0;
	bool readable = false, writable = false, endpoint = false, aggregate = false;
	bool previewOwner = false, previewReadable = false, previewChild = false, previewRange = false;
	// A value row's scalar: its code, and whether it is an enum's.
	Code code = Code::Bool;
	bool scalar = false, enumeration = false;
	// A structure-only row's type in words ("struct (3)", "u16[300]"), made
	// from the schema when the rows were; empty on other rows.
	QString label;
	// The Device tree's kind of row (KindRole) and an enum's names (TypeNamesRole).
	QString kind, typeNames;
	// A named type ("adc::Config"); empty until a descriptor names its types.
	// The type with its kind and size ("struct adc::Config · 3 members") and
	// as a screen reader says it ("struct Config in adc, 3 members").
	QString typeName, typeWords, typeSpoken;
	ins::NodeHandle handle{};
	std::vector<std::unique_ptr<Row>> children;
};

struct TypeMetadata {
	QString label;
	std::uint32_t wireBytes = 0;
	// The type's own name, or its array's element's ("adc::Config" for
	// "adc::Config[4]"); its words and how a screen reader says it.
	QString name, words, spoken;
};

// The named type a type text shows: its own, or the innermost element's of
// an array; empty when unnamed.
QString shownTypeName(const telemetry::runtime::RuntimeSchema& schema, TypeId id)
{
	for (int guard = 0; guard < 64; ++guard) {
		const auto* type = schema.type(id);
		if (!type)
			return {};
		if (type->kind != Kind::Array)
			return schema_text::typeName(schema, id);
		id = type->relatedTypeId;
	}
	return {};
}

constexpr std::uint32_t previewRangeSize = 256;
constexpr std::size_t previewNodeLimit = 4096;

void previewShape(Row& row, const telemetry::runtime::RuntimeSchema& schema)
{
	const auto* type = schema.type(row.typeId);
	row.aggregate = row.previewOwner && type &&
	                (type->kind == Kind::Struct || type->kind == Kind::Array);
	row.totalChildren = !row.aggregate ? 0
	                    : row.previewRange ? row.rangeCount
	                    : type->kind == Kind::Struct ? type->memberCount
	                    : type->elementCount <= previewRangeSize ? type->elementCount
	                    : (type->elementCount - 1) / previewRangeSize + 1;
}

// A Field's or a value's kind by its type: "struct", "array" or "value".
QString valueKind(const telemetry::runtime::RuntimeSchema& schema, TypeId id)
{
	const auto* type = schema.type(id);
	return !type                        ? QStringLiteral("value")
	       : type->kind == Kind::Struct ? QStringLiteral("struct")
	       : type->kind == Kind::Array  ? QStringLiteral("array")
	                                    : QStringLiteral("value");
}

bool previewEligible(const Row& row)
{
	return row.previewOwner && row.previewReadable && !row.type.isEmpty() &&
	       row.previewFieldBytes <= EndpointPreviews::fieldBytesLimit;
}

using schema_text::idText;
using schema_text::idWire;

// The row in words, for its tooltip and a screen reader - never internal ids:
// "Field · f32 · 4 bytes · read only", "Command · (bool) · 1-byte argument",
// "Service · (f32, f32) -> f32 · 8-byte request".
// brief: what the endpoint is, without the type its table shows (DE-3).
QString endpointDetail(const Row& row, bool brief = false)
{
	const auto bytes = [](std::uint64_t count, const char* one, const char* many) {
		return count == 1 ? QCoreApplication::translate("EndpointModel", one)
		                  : QCoreApplication::translate("EndpointModel", many).arg(count);
	};
	QStringList parts;
	if (row.category == static_cast<int>(Category::Field)) {
		parts << QCoreApplication::translate("EndpointModel", "Field");
		// A named type with its kind and size: "struct adc::Config · 3 members".
		if (!row.type.isEmpty()) {
			if (!brief)
				parts << (row.typeWords.isEmpty() ? row.type : row.typeWords);
			parts << bytes(row.wireBytes, "1 byte", "%1 bytes");
		}
		parts << (row.readable && row.writable ? QCoreApplication::translate("EndpointModel", "read and write")
		          : row.readable               ? QCoreApplication::translate("EndpointModel", "read only")
		          : row.writable               ? QCoreApplication::translate("EndpointModel", "write only")
		                                       : QCoreApplication::translate("EndpointModel", "no access"));
	} else {
		const bool service = row.category == static_cast<int>(Category::Service);
		parts << (service ? QCoreApplication::translate("EndpointModel", "Service")
		                  : QCoreApplication::translate("EndpointModel", "Command"));
		// Until its types are known a Command says nothing of its arguments.
		// With none, "Command · ()": the section under it says "No arguments."
		if (!row.signature.isEmpty()) {
			parts << row.signature;
			if (row.wireBytes != 0)
				parts << (service ? bytes(row.wireBytes, "1-byte request", "%1-byte request")
				                  : bytes(row.wireBytes, "1-byte argument", "%1-byte argument"));
		}
	}
	return parts.join(QStringLiteral(" \u00b7 "));
}

// "Field, read and write", "Command", "Service": the Kind among the facts
// beside a table (DE-3).
QString kindText(const Row& row)
{
	if (row.category == static_cast<int>(Category::Command))
		return QCoreApplication::translate("EndpointModel", "Command");
	if (row.category == static_cast<int>(Category::Service))
		return QCoreApplication::translate("EndpointModel", "Service");
	return row.readable && row.writable ? QCoreApplication::translate("EndpointModel", "Field, read and write")
	       : row.readable               ? QCoreApplication::translate("EndpointModel", "Field, read only")
	       : row.writable               ? QCoreApplication::translate("EndpointModel", "Field, write only")
	                                    : QCoreApplication::translate("EndpointModel", "Field, no access");
}

// A group's count in words, Fields first because the box acts on them, the
// families it has none of left out: "7 Fields · 1 Command"; with groups
// under it, "in 4 groups" after them (the designer's review, 14.1).
QString countWords(const Row& row, bool withGroups)
{
	const auto words = [](std::uint32_t count, const char* one, const char* many) {
		return count == 1 ? QCoreApplication::translate("EndpointModel", one)
		                  : QCoreApplication::translate("EndpointModel", many).arg(QLocale().toString(count));
	};
	QStringList parts;
	if (row.fields > 0)
		parts << words(row.fields, "1 Field", "%1 Fields");
	if (row.commands > 0)
		parts << words(row.commands, "1 Command", "%1 Commands");
	if (row.services > 0)
		parts << words(row.services, "1 Service", "%1 Services");
	auto text = parts.join(QStringLiteral(" · "));
	if (withGroups && row.groups > 0)
		text = QCoreApplication::translate("EndpointModel", "%1 in %2").arg(text,
		           words(row.groups, "1 group", "%1 groups"));
	return text;
}

// A QModelIndex stores only an integer token. Clear never reuses a token, so an
// index retained across reset cannot dereference a deleted or replacement row.
struct Tree {
	std::vector<std::unique_ptr<Row>> roots;
	QHash<quintptr, Row*> rows;
	quintptr nextToken = 1;
	bool changing = false;

	void clear()
	{
		rows.clear();
		roots.clear();
	}

	Row* append(std::unique_ptr<Row> row, Row* parent = nullptr)
	{
		if (nextToken == 0)
			return nullptr;
		auto& siblings = parent ? parent->children : roots;
		if (siblings.size() >= static_cast<std::size_t>(std::numeric_limits<int>::max()))
			return nullptr;
		row->token = nextToken++;
		row->parent = parent;
		row->row = static_cast<int>(siblings.size());
		auto* result = row.get();
		rows.insert(row->token, result);
		siblings.push_back(std::move(row));
		return result;
	}

	Row* at(const QAbstractItemModel* model, const QModelIndex& index) const
	{
		if (!index.isValid() || index.model() != model || index.column() != 0)
			return nullptr;
		auto* row = rows.value(index.internalId(), nullptr);
		return row && row->row == index.row() ? row : nullptr;
	}

	const std::vector<std::unique_ptr<Row>>* children(const QAbstractItemModel* model,
	                                                  const QModelIndex& parent) const
	{
		if (!parent.isValid())
			return &roots;
		const auto* row = at(model, parent);
		return row ? &row->children : nullptr;
	}
};

// Signals from begin/end model changes run synchronously. Keep the owner gate
// active through their complete delivery, and do not nest model mutations.
struct ChangeGuard {
	bool& flag;
	const bool previous;

	explicit ChangeGuard(bool& value) noexcept : flag(value), previous(value)
	{
		flag = true;
	}

	~ChangeGuard()
	{
		flag = previous;
	}

	ChangeGuard(const ChangeGuard&) = delete;
	ChangeGuard& operator=(const ChangeGuard&) = delete;
};

// The two portable owners expose the same read navigation. This Qt-local
// borrower keeps the old read-only fixture usable without another client/FIFO.
struct Reader {
	const Inspector* inspector = nullptr;
	const Workbench* workbench = nullptr;
	bool editor = false;
	bool response = false;
	const WorkbenchView* view = nullptr;
	const ins::SnapshotStore* snapshot = nullptr;
	// A request editor's draft, read and written by its owner.
	const telemetry::integration::workbench::RequestEditor* draft = nullptr;

	template<class F>
	decltype(auto) edit(F&& read) const
	{
		if (view)
			return read(*view);
		return read(*workbench);
	}

	bool requestEditor() const
	{
		if (draft)
			return true;
		return editor && (workbench || view) && edit([](const auto& model) {
			       return model.commandSelected() || model.serviceSelected();
		       });
	}

	explicit operator bool() const noexcept
	{
		return inspector || workbench || view || snapshot || draft;
	}

	template<class F>
	decltype(auto) visit(F&& read) const
	{
		if (view)
			return read(*view);
		if (workbench)
			return read(*workbench);
		return read(*inspector);
	}

	bool isCurrent() const
	{
		if (draft)
			return draft->current();
		if (snapshot)
			return snapshot->isCurrent();
		return *this && visit([](const auto& model) {
			return model.isCurrent();
		});
	}

	auto snapshotInfo() const
	{
		if (draft)
			return draft->snapshotInfo();
		if (snapshot)
			return snapshot->snapshotInfo();
		if (response && (workbench || view))
			return edit([](const auto& model) {
				return model.serviceSnapshotInfo();
			});
		if (requestEditor())
			return edit([](const auto& model) {
				return model.editorSnapshotInfo();
			});
		return visit([](const auto& model) {
			return model.snapshotInfo();
		});
	}

	auto info(const ins::NodeHandle& node) const
	{
		if (draft)
			return draft->info(node);
		if (snapshot)
			return snapshot->info(node);
		if (response && (workbench || view))
			return edit([&](const auto& model) {
				return model.serviceInfo(node);
			});
		if (requestEditor())
			return edit([&](const auto& model) {
				return model.editorInfo(node);
			});
		return visit([&](const auto& model) {
			return model.info(node);
		});
	}

	auto child(const ins::NodeHandle& node, std::uint32_t index) const
	{
		if (draft)
			return draft->child(node, index);
		if (snapshot)
			return snapshot->child(node, index);
		if (response && (workbench || view))
			return edit([&](const auto& model) {
				return model.serviceChild(node, index);
			});
		if (requestEditor())
			return edit([&](const auto& model) {
				return model.editorChild(node, index);
			});
		return visit([&](const auto& model) {
			return model.child(node, index);
		});
	}

	auto root() const
	{
		if (draft)
			return draft->root();
		if (snapshot)
			return snapshot->root();
		if (response && (workbench || view))
			return edit([](const auto& model) {
				return model.serviceRoot();
			});
		if (requestEditor())
			return edit([](const auto& model) {
				return model.editorRoot();
			});
		return visit([](const auto& model) {
			return model.root();
		});
	}

	auto catalogs(Category category) const
	{
		return visit([&](const auto& model) {
			return model.catalogs(category);
		});
	}

	auto endpoints(Category category) const
	{
		return visit([&](const auto& model) {
			return model.endpoints(category);
		});
	}

	bool editing() const
	{
		if (draft)
			return true;
		return !response && (workbench || view) && edit([](const auto& model) {
			return model.editing() &&
			       model.phase() != telemetry::integration::workbench::Phase::Executing;
		});
	}

	// The value read, under a Field's draft.
	ins::Result<ins::ScalarValue> readScalar(const ins::NodeHandle& node) const
	{
		if (snapshot || response || !(workbench || view))
			return {ins::ModelStatus::NoSnapshot, {}};
		return visit([&](const auto& model) {
			return model.scalar(node);
		});
	}

	ins::Result<ins::ScalarValue> scalar(const ins::NodeHandle& node) const
	{
		if (draft)
			return draft->scalar(node);
		if (snapshot)
			return snapshot->scalar(node);
		if (response && (workbench || view))
			return edit([&](const auto& model) {
				return model.serviceScalar(node);
			});
		return editing() ? edit([&](const auto& model) {
			return model.editScalar(node);
		})
		                 : visit([&](const auto& model) {
			                   return model.scalar(node);
		                   });
	}
};


// DT-1: an array of scalars shows its elements eight to a grid row, in
// ranges of 1024 when it is longer; any other array one element a row, in
// ranges of 128 past that.
constexpr std::uint32_t gridSpan = 8, gridRangeSpan = 1024, rangeSpan = 128;

// The rows an array, a range or a grid row shows its elements as.
std::uint32_t childRows(std::uint32_t elements, bool scalars, bool ranged, bool grid)
{
	if (grid)
		return elements;
	if (scalars)
		return !ranged && elements > gridRangeSpan ? (elements + gridRangeSpan - 1) / gridRangeSpan
		                                           : (elements + gridSpan - 1) / gridSpan;
	return !ranged && elements > rangeSpan ? (elements + rangeSpan - 1) / rangeSpan : elements;
}

// "[16…23]", or "[1000]" for a grid row of one element.
QString gridName(std::uint32_t first, std::uint32_t count)
{
	return count <= 1 ? QStringLiteral("[%1]").arg(first) : QStringLiteral("[%1…%2]").arg(first).arg(first + count - 1);
}

std::unique_ptr<Row> valueRow(const Reader& inspector, const ins::NodeHandle& handle)
{
	const auto info = inspector.info(handle);
	if (!info)
		return {};
	auto row = std::make_unique<Row>();
	row->handle = handle;
	row->typeId = info.value.type;
	row->editorKind = info.value.kind == Kind::Enum ? QStringLiteral("enum")
	                  : info.value.kind == Kind::Scalar && info.value.code == Code::Bool
	                      ? QStringLiteral("bool") : QStringLiteral("text");
	row->name = info.value.arrayElement
	                ? QLatin1Char('[') + integerText(info.value.index) + QLatin1Char(']')
	                : text(info.value.name);
	row->totalChildren = info.value.children;
	row->elements = info.value.children;
	row->aggregate = info.value.kind == Kind::Struct || info.value.kind == Kind::Array;
	// An array's elements as rows (DT-1): scalars eight to a grid row, in
	// ranges of 1024 past that; anything else one a row, in ranges of 128
	// past that, each fetched when opened, as a debugger's variables view does.
	if (info.value.kind == Kind::Array && info.value.children > 0) {
		if (const auto first = inspector.child(handle, 0)) {
			const auto element = inspector.info(first.value);
			row->scalars = element && (element.value.kind == Kind::Scalar || element.value.kind == Kind::Enum);
		}
		row->totalChildren = childRows(info.value.children, row->scalars, false, false);
	}
	if (row->aggregate) {
		row->type =
		    info.value.kind == Kind::Struct ? QStringLiteral("struct") : QStringLiteral("array");
		row->value = integerText(info.value.children) +
		             (info.value.children == 1 ? QStringLiteral(" child") : QStringLiteral(" children"));
	} else if (info.value.kind == Kind::Void) {
		row->type = QStringLiteral("void");
	} else {
		row->scalar = true;
		row->code = info.value.code;
		row->enumeration = info.value.kind == Kind::Enum;
		row->type = info.value.kind == Kind::Enum
		                ? QStringLiteral("enum (") + scalarType(info.value.code) + QLatin1Char(')')
		                : scalarType(info.value.code);
		const auto scalar = inspector.scalar(handle);
		if (!scalar)
			return {};
		row->value = scalarText(scalar.value);
		row->editorText = scalarNumberText(scalar.value);
		row->canonicalText = row->editorText;
		if (!inspector.requestEditor())
			if (const auto read = inspector.readScalar(handle))
				row->deviceText = scalarNumberText(read.value);
	}
	// The type in words; an internal type id says nothing to a person.
	row->detail = row->type;
	return row;
}
} // namespace

struct EndpointModel::Impl {
	Tree tree;
	Reader inspector;
	// The device's declarations (setLimits), by row path.
	std::function<telemetry::runtime::RuntimeSchema()> limitsSchema;
	mutable QHash<QString, value_limits::Facts> limitsCache;
	const value_limits::Facts& limitsOf(const QString& path) const
	{
		static const value_limits::Facts none;
		if (!limitsSchema || path.isEmpty())
			return none;
		if (const auto found = limitsCache.constFind(path); found != limitsCache.cend())
			return *found;
		const auto schema = limitsSchema();
		if (!schema.valid())
			return none;
		const auto utf8 = path.toUtf8();
		return *limitsCache.insert(path, value_limits::facts(schema, std::string_view(utf8.constData(), std::size_t(utf8.size()))));
	}
	std::uint64_t admission = 0;
	PresentationOverlay presentation;
	QString fingerprint;
	QPointer<EndpointPreviews> previews;
	QMetaObject::Connection previewChanged, previewSource, previewDestroyed;
	QHash<TypeId, TypeMetadata> types;
	WatchLeaves leaves;
	std::size_t previewNodes = 0;
	QString widestFieldType, widestShortFieldType;
	// The descriptor's endpoints of each family, and its deepest group.
	int fieldTotal = 0, commandTotal = 0, serviceTotal = 0, deepestGroup = -1;
	// A host's schema where no previews give one (setSchemaSource).
	std::function<telemetry::runtime::RuntimeSchema()> schemaSource;

	bool current() const
	{
		return inspector.isCurrent() && inspector.snapshotInfo().admission == admission;
	}

	// The schema the rows under a Field are made from: the previews', else
	// the host's.
	telemetry::runtime::RuntimeSchema typeSchema() const
	{
		if (previews)
			return previews->schema();
		return schemaSource ? schemaSource() : telemetry::runtime::RuntimeSchema{};
	}

	bool matchesSchema(const telemetry::runtime::RuntimeSchema& schema) const
	{
		if (!current() || !schema.valid())
			return false;
		for (const auto category : {Category::Field, Category::Command, Category::Service}) {
			const auto admitted = inspector.endpoints(category);
			const auto supplied = schema.endpoints(category);
			if (admitted.size() != supplied.size() ||
			    (!admitted.empty() && admitted.data() != supplied.data()))
				return false;
		}
		return true;
	}

	bool previewCurrent() const
	{
		return previews && matchesSchema(previews->schema());
	}

	TypeMetadata metadata(const telemetry::runtime::RuntimeSchema& schema, TypeId id)
	{
		const auto found = types.constFind(id);
		if (found != types.cend())
			return found.value();
		const auto* type = schema.type(id);
		const TypeMetadata value{schema_text::typeText(schema, id), type ? type->wireBytes : 0,
		                         shownTypeName(schema, id), schema_text::typeWords(schema, id),
		                         schema_text::typeSpoken(schema, id)};
		types.insert(id, value);
		return value;
	}

	bool expansionLimited(const Row& row) const
	{
		return row.aggregate && row.children.size() < row.totalChildren &&
		       previewNodes >= previewNodeLimit;
	}
};

EndpointModel::EndpointModel(QObject* parent)
    : QAbstractItemModel(parent), impl_(std::make_unique<Impl>())
{
	// The Device tree shows this model through the module's C++ types (its
	// filter, its glyphs): a host that makes one has them registered.
	registerQmlTypes();
}

EndpointModel::~EndpointModel() = default;

void EndpointModel::clear()
{
	if (changing())
		return;
	impl_->tree.changing = true;
	const QPointer<EndpointModel> alive(this);
	beginResetModel();
	if (!alive)
		return;
	impl_->tree.clear();
	impl_->types.clear();
	impl_->leaves.clear();
	impl_->previewNodes = 0;
	impl_->inspector = {};
	const bool totals = impl_->fieldTotal || impl_->commandTotal || impl_->serviceTotal || impl_->deepestGroup >= 0;
	impl_->fieldTotal = impl_->commandTotal = impl_->serviceTotal = 0;
	impl_->deepestGroup = -1;
	endResetModel();
	if (!alive)
		return;
	impl_->tree.changing = false;
	if (totals)
		Q_EMIT totalsChanged();
	if (!alive)
		return;
	setWidestFieldType({});
}

QString EndpointModel::widestFieldType() const
{
	return impl_->widestFieldType;
}

QString EndpointModel::widestShortFieldType() const
{
	return impl_->widestShortFieldType;
}

int EndpointModel::fieldTotal() const noexcept
{
	return impl_->fieldTotal;
}

int EndpointModel::commandTotal() const noexcept
{
	return impl_->commandTotal;
}

int EndpointModel::serviceTotal() const noexcept
{
	return impl_->serviceTotal;
}

int EndpointModel::deepestGroup() const noexcept
{
	return impl_->deepestGroup;
}

void EndpointModel::setTotals(int fields, int commands, int services, int deepest)
{
	impl_->fieldTotal = fields;
	impl_->commandTotal = commands;
	impl_->serviceTotal = services;
	impl_->deepestGroup = deepest;
}

QSet<QString> EndpointModel::groupNames() const
{
	QSet<QString> names;
	if (!impl_->current() || impl_->tree.changing)
		return names;
	std::vector<const Row*> stack;
	for (const auto& root : impl_->tree.roots)
		stack.push_back(root.get());
	while (!stack.empty()) {
		const auto* row = stack.back();
		stack.pop_back();
		if (row->kind != QLatin1String("group"))
			continue;
		names.insert(path_grammar::unescaped(row->path));
		for (const auto& child : row->children)
			stack.push_back(child.get());
	}
	return names;
}

void EndpointModel::setWidestFieldType(const QString& type, const QString& shortType)
{
	if (impl_->widestFieldType == type && impl_->widestShortFieldType == shortType)
		return;
	impl_->widestFieldType = type;
	impl_->widestShortFieldType = shortType;
	Q_EMIT widestFieldTypeChanged();
}

bool EndpointModel::changing() const noexcept
{
	return impl_->tree.changing;
}

QString EndpointModel::fingerprint() const
{
	return impl_->fingerprint;
}

void EndpointModel::setPresentation(const PresentationOverlay& overlay, const QString& fingerprint,
                                    bool notify)
{
	impl_->presentation = overlay;
	const bool changed = impl_->fingerprint != fingerprint;
	impl_->fingerprint = fingerprint;
	if (changed)
		Q_EMIT fingerprintChanged();
	if (!notify)
		return;
	QVector<QModelIndex> indices;
	for (const auto* row : std::as_const(impl_->tree.rows))
		indices.append(createIndex(row->row, 0, row->token));
	const QPointer<EndpointModel> alive(this);
	for (const auto& index : indices) {
		Q_EMIT dataChanged(index, index, {Qt::DisplayRole, NameRole, DetailRole, UnitRole});
		if (!alive)
			return;
	}
}

void EndpointModel::setLimits(std::function<telemetry::runtime::RuntimeSchema()> schema)
{
	// The provider sets it with every presentation: the first source tells
	// the rows, a later one only replaces it. What was read goes with a new
	// schema or new rows (setSchemaMetadata, rebuild), never on a click.
	const bool first = !impl_->limitsSchema;
	impl_->limitsSchema = std::move(schema);
	if (!first || changing())
		return;
	impl_->limitsCache.clear();
	QVector<QModelIndex> indices;
	for (auto* row : std::as_const(impl_->tree.rows))
		indices.append(createIndex(row->row, 0, row->token));
	const QPointer<EndpointModel> alive(this);
	for (const auto& index : indices) {
		if (!alive)
			return;
		if (impl_->tree.at(this, index))
			Q_EMIT dataChanged(index, index, {UnitRole, LimitsHintRole, RangeBeyondRole, RangeWordsRole, PreviewRoundedRole});
	}
}

void EndpointModel::setSchemaMetadata(const telemetry::runtime::RuntimeSchema& schema)
{
	if (changing() || !impl_->matchesSchema(schema))
		return;
	impl_->limitsCache.clear();
	impl_->leaves.reset(schema);
	QVector<QModelIndex> indices;
	QString widest, widestShort;
	for (auto* row : std::as_const(impl_->tree.rows)) {
		if (!row->endpoint)
			continue;
		const auto value = impl_->metadata(schema, row->typeId);
		row->type = value.label;
		if (row->category == static_cast<int>(Category::Field)) {
			row->kind = valueKind(schema, row->typeId);
			row->typeNames = schema_text::enumNames(schema, row->typeId);
			row->typeName = value.name;
			row->typeWords = value.words;
			row->typeSpoken = value.spoken;
			// A fixed face: the most characters is the widest, in either
			// form (the column switches to "…::" as a whole, 14.2).
			if (row->type.size() > widest.size())
				widest = row->type;
			const auto cut = schema_text::shortScopes(row->type);
			if (cut.size() > widestShort.size())
				widestShort = cut;
		}
		row->wireBytes = value.wireBytes;
		if (row->category == static_cast<int>(Category::Service)) {
			const auto response = impl_->metadata(schema, row->responseTypeId);
			row->responseTypeText = response.label;
			row->responseWireBytes = response.wireBytes;
		}
		if (row->category != static_cast<int>(Category::Field)) {
			row->signature = schema_text::signatureText(schema, row->typeId, row->responseTypeId,
			                                            row->category == static_cast<int>(Category::Service));
			// A signature that names a type is found by it: "(adc::Reference) -> adc::Offset".
			const bool named = !value.name.isEmpty() ||
			                   (row->category == static_cast<int>(Category::Service) &&
			                    !impl_->metadata(schema, row->responseTypeId).name.isEmpty());
			row->typeName = named ? row->signature : QString{};
		}
		if (row->category == static_cast<int>(Category::Field)) {
			row->previewOwner = true;
			row->previewFieldId = row->endpointId;
			row->previewReadable = row->readable;
			row->previewFieldBytes = row->wireBytes;
			row->leafFirst = 0;
			row->leafCount = impl_->leaves.count(row->typeId);
			previewShape(*row, schema);
		}
		row->detail = endpointDetail(*row);
		indices.append(createIndex(row->row, 0, row->token));
	}
	const auto admission = impl_->admission;
	const QPointer<EndpointModel> alive(this);
	for (const auto& index : indices) {
		if (!alive || !impl_->current() || impl_->admission != admission)
			return;
		if (!impl_->tree.at(this, index))
			continue;
		Q_EMIT dataChanged(index, index, {DetailRole, TypeTextRole, WireBytesRole,
		                                 ResponseTypeTextRole, PreviewEligibleRole,
		                                 PreviewFieldIdRole, PreviewAggregateRole,
		                                 WatchLeafCountRole, KindRole, TypeNamesRole,
		                                 TypeNameRole, TypeSpokenRole});
	}
	if (alive && impl_->current() && impl_->admission == admission)
		setWidestFieldType(widest, widestShort);
}

void EndpointModel::setPreviews(EndpointPreviews* previews)
{
	if (impl_->previews == previews)
		return;
	QObject::disconnect(impl_->previewChanged);
	QObject::disconnect(impl_->previewSource);
	QObject::disconnect(impl_->previewDestroyed);
	impl_->previews = previews;
	if (previews) {
		impl_->previewChanged = connect(previews, &EndpointPreviews::changed,
		                                this, &EndpointModel::previewValuesChanged);
		impl_->previewSource = connect(previews, &EndpointPreviews::sourceChanged,
		                               this, &EndpointModel::previewSourceChanged);
		impl_->previewDestroyed = connect(previews, &QObject::destroyed,
		                                  this, &EndpointModel::previewValuesChanged);
	}
	previewSourceChanged();
}

void EndpointModel::previewSourceChanged()
{
	const QPointer<EndpointModel> alive(this);
	if (impl_->previews)
		setSchemaMetadata(impl_->previews->schema());
	if (alive)
		previewValuesChanged();
}

void EndpointModel::previewValuesChanged()
{
	if (changing())
		return;
	QVector<QModelIndex> indices;
	for (const auto* row : std::as_const(impl_->tree.rows))
		if (row->previewOwner)
			indices.append(createIndex(row->row, 0, row->token));
	const QPointer<EndpointModel> alive(this);
	for (const auto& index : indices) {
		if (!alive)
			return;
		if (impl_->tree.at(this, index))
			Q_EMIT dataChanged(index, index, {PreviewValueRole, PreviewRoundedRole, PreviewStateRole,
			                                 PreviewAgeMsRole, PreviewReasonRole});
	}
}

QVariant EndpointModel::previewDemandField(const QModelIndex& index) const
{
	const auto* row = impl_->tree.at(this, index);
	return row && impl_->previewCurrent() && previewEligible(*row)
	           ? QVariant::fromValue(row->previewFieldId) : QVariant{};
}

bool EndpointModel::previewOnlyChange(const QList<int>& roles) const
{
	return !roles.isEmpty() && std::all_of(roles.cbegin(), roles.cend(), [](int role) {
		return role == PreviewValueRole || role == PreviewRoundedRole || role == PreviewStateRole ||
		       role == PreviewAgeMsRole || role == PreviewReasonRole;
	});
}

void EndpointModel::rebuild(const Inspector& inspector)
{
	rebuildSource(&inspector, nullptr);
}

void EndpointModel::rebuild(const Workbench& workbench)
{
	rebuildSource(nullptr, &workbench);
}

void EndpointModel::rebuild(const WorkbenchView& view)
{
	rebuildSource(nullptr, nullptr, &view);
}

void EndpointModel::rebuildSource(const Inspector* inspector, const Workbench* workbench,
                                  const WorkbenchView* view)
{
	impl_->limitsCache.clear();
	if (changing())
		return;
	impl_->tree.changing = true;
	const QPointer<EndpointModel> alive(this);
	beginResetModel();
	if (!alive)
		return;
	impl_->tree.clear();
	impl_->types.clear();
	impl_->leaves.clear();
	impl_->previewNodes = 0;
	impl_->inspector = {inspector, workbench, false, false, view};
	impl_->admission = impl_->inspector.snapshotInfo().admission;
	impl_->fieldTotal = impl_->commandTotal = impl_->serviceTotal = 0;
	impl_->deepestGroup = -1;
	if (impl_->current()) {
		constexpr std::array<Category, 3> families{Category::Field, Category::Command, Category::Service};
		const std::array<decltype(impl_->inspector.endpoints(Category::Field)), 3> endpoints{
		    impl_->inspector.endpoints(Category::Field), impl_->inspector.endpoints(Category::Command),
		    impl_->inspector.endpoints(Category::Service)};
		impl_->fieldTotal = static_cast<int>(endpoints[0].size());
		impl_->commandTotal = static_cast<int>(endpoints[1].size());
		impl_->serviceTotal = static_cast<int>(endpoints[2].size());
		const auto outline = groupOutline(impl_->inspector);
		// An endpoint's row under its group: its family's kind, its path in
		// the one grammar (group/endpoint).
		const auto endpointRow = [&](Row* group, std::size_t family, std::size_t at) {
			const auto category = families[family];
			const auto& endpoint = endpoints[family][at];
			auto row = std::make_unique<Row>();
			row->category = static_cast<int>(category);
			row->endpoint = true;
			// A Field's kind follows its type once the schema gives it.
			row->kind = category == Category::Command   ? QStringLiteral("command")
			            : category == Category::Service ? QStringLiteral("service")
			                                            : QStringLiteral("value");
			row->endpointId = endpoint.id;
			row->typeId = endpoint.typeId;
			row->responseTypeId = endpoint.responseTypeId;
			row->name = text(endpoint.name);
			row->path = path_grammar::endpoint(group->path, row->name);
			row->readable =
			    category == Category::Field &&
			    (endpoint.capabilities & static_cast<std::uint8_t>(telemetry::descriptor::Capability::Readable)) != 0;
			row->writable =
			    category == Category::Field &&
			    (endpoint.capabilities & static_cast<std::uint8_t>(telemetry::descriptor::Capability::Writable)) != 0;
			row->accessText = category == Category::Command   ? QStringLiteral("Execute")
			                  : category == Category::Service ? QStringLiteral("Call")
			                  : row->readable && row->writable ? QStringLiteral("Read / Write")
			                  : row->readable                  ? QStringLiteral("Read-only")
			                  : row->writable                  ? QStringLiteral("Write-only")
			                                                   : QStringLiteral("Unavailable");
			row->detail = endpointDetail(*row);
			return impl_->tree.append(std::move(row), group) != nullptr;
		};
		// Pre-order: a group, its subgroups (each with all of its own), then
		// its Fields, Commands and Services in declaration order.
		std::vector<Row*> made(outline.groups.size(), nullptr);
		std::vector<int> depth(outline.groups.size(), 0);
		std::vector<std::vector<std::size_t>> children(outline.groups.size());
		std::vector<std::size_t> tops;
		for (std::size_t g = 0; g < outline.groups.size(); ++g) {
			const auto parent = outline.groups[g].parent;
			if (parent >= 0 && static_cast<std::size_t>(parent) < g)
				children[static_cast<std::size_t>(parent)].push_back(g);
			else
				tops.push_back(g);
		}
		const std::function<bool(std::size_t, Row*, int)> place = [&](std::size_t g, Row* parent, int level) {
			const auto& spec = outline.groups[g];
			auto groupRow = std::make_unique<Row>();
			groupRow->kind = QStringLiteral("group");
			groupRow->name = spec.name;
			groupRow->path = parent ? parent->path + QLatin1Char('/') + path_grammar::escaped(spec.name)
			                        : path_grammar::escaped(spec.name);
			auto* group = impl_->tree.append(std::move(groupRow), parent);
			if (!group)
				return false;
			made[g] = group;
			depth[g] = level;
			impl_->deepestGroup = std::max(impl_->deepestGroup, level);
			for (const auto child : children[g])
				if (!place(child, group, level + 1))
					return false;
			for (std::size_t family = 0; family < families.size(); ++family)
				for (const auto at : spec.endpoints[family])
					if (at < endpoints[family].size() && !endpointRow(group, family, at))
						return false;
			return true;
		};
		for (const auto g : tops)
			if (!place(g, nullptr, 0))
				break;
		// Everything under a group counted, deepest first: one pass back over
		// the pre-order list (15.2).
		for (auto g = outline.groups.size(); g-- > 0;) {
			auto* group = made[g];
			if (!group)
				continue;
			for (const auto& child : group->children) {
				if (child->kind == QLatin1String("group")) {
					group->fields += child->fields;
					group->commands += child->commands;
					group->services += child->services;
					group->groups += child->groups + 1;
				} else if (child->category == static_cast<int>(Category::Field)) {
					++group->fields;
				} else if (child->category == static_cast<int>(Category::Command)) {
					++group->commands;
				} else if (child->category == static_cast<int>(Category::Service)) {
					++group->services;
				}
			}
			group->count = group->fields + group->commands + group->services;
			group->detail = countWords(*group, true);
		}
	}
	endResetModel();
	if (!alive)
		return;
	impl_->tree.changing = false;
	Q_EMIT totalsChanged();
	if (!alive)
		return;
	setWidestFieldType({});
	if (!alive)
		return;
	// The registry can publish its source before the provider rebuilds rows;
	// a host's own schema stands in for it.
	if (impl_->previews || impl_->schemaSource)
		setSchemaMetadata(impl_->typeSchema());
}

void EndpointModel::setSchemaSource(std::function<telemetry::runtime::RuntimeSchema()> source)
{
	impl_->schemaSource = std::move(source);
	if (!impl_->previews && impl_->schemaSource)
		setSchemaMetadata(impl_->typeSchema());
}

QVariantMap EndpointModel::endpoint(const QModelIndex& index) const
{
	const auto* row = impl_->tree.at(this, index);
	if (!row || !row->endpoint || !impl_->current())
		return {};
	const auto unit = row->category == static_cast<int>(Category::Field)
	                      ? impl_->presentation.hints(impl_->fingerprint, row->category,
	                                                  row->endpointId, QStringLiteral("value")).unit
	                      : QString{};
	return {
	    {QStringLiteral("id"), row->endpointId},     {QStringLiteral("category"), row->category},
	    {QStringLiteral("idText"), idText(row->endpointId)}, {QStringLiteral("idWire"), idWire(row->endpointId)},
	    {QStringLiteral("fingerprint"), impl_->fingerprint},
	    {QStringLiteral("readable"), row->readable}, {QStringLiteral("writable"), row->writable},
	    {QStringLiteral("name"), row->name},         {QStringLiteral("path"), row->path},
	    {QStringLiteral("typeId"), row->typeId},     {QStringLiteral("typeText"), row->type},
	    {QStringLiteral("wireBytes"), row->wireBytes},
	    // Details' line 2: "Field · f32 · 4 bytes · read only".
	    {QStringLiteral("detail"), endpointDetail(*row)},
	    // The same where the table shows the type, and the Kind of the facts beside it.
	    {QStringLiteral("detailBrief"), endpointDetail(*row, true)},
	    {QStringLiteral("kindText"), kindText(*row)},
	    {QStringLiteral("accessText"), row->accessText}, {QStringLiteral("unit"), unit},
	    {QStringLiteral("responseTypeId"), row->responseTypeId},
	    {QStringLiteral("responseTypeText"), row->responseTypeText},
	    {QStringLiteral("responseWireBytes"), row->responseWireBytes}};
}

QString EndpointModel::requestHex(const QModelIndex& index) const
{
	const auto* row = impl_->tree.at(this, index);
	if (!row || !row->endpoint || !impl_->current())
		return {};
	// The Encoded v1 request header (the SDK's wire/EncodedWire.hpp, which this
	// library does not link; device-tree-kinds parses these bytes with it):
	// 32 bytes, little-endian - "TEQ1", version 1, not a reply, operation,
	// dispatch 0, session, request number, endpoint, payload bytes, response
	// bytes expected, endpoint status 0, three zero bytes - then the payload.
	std::uint8_t operation = 4; // FieldRead
	std::uint32_t payload = 0, expected = 0;
	if (row->category == static_cast<int>(Category::Field)) {
		const bool read = row->readable || !row->writable;
		operation = read ? 4 : 1; // FieldRead : FieldWrite
		expected = read ? row->wireBytes : 0;
		payload = read ? 0 : row->wireBytes;
	} else if (row->category == static_cast<int>(Category::Command)) {
		operation = 2;
		payload = row->wireBytes;
	} else {
		operation = 3; // Service
		expected = row->responseWireBytes;
		payload = row->wireBytes;
	}
	std::vector<std::uint8_t> bytes(32 + std::size_t(payload), 0);
	const auto store = [&bytes](std::size_t at, std::uint32_t value) {
		for (unsigned i = 0; i < 4; ++i)
			bytes[at + i] = std::uint8_t((value >> (8 * i)) & 0xffu);
	};
	store(0, 0x31514554u); // "TEQ1"
	bytes[4] = 1;
	bytes[6] = operation;
	store(8, 1);  // session
	store(12, 1); // request number
	store(16, row->endpointId);
	store(20, payload);
	store(24, expected);
	QString text;
	text.reserve(int(bytes.size()) * 3);
	for (const auto byte : bytes) {
		if (!text.isEmpty())
			text += QLatin1Char(' ');
		text += QStringLiteral("%1").arg(unsigned(byte), 2, 16, QLatin1Char('0'));
	}
	return text;
}

bool EndpointModel::isGroup(const QModelIndex& index) const
{
	const auto* row = impl_->tree.at(this, index);
	return row && impl_->current() && !row->endpoint && !row->previewOwner &&
	       !row->children.empty();
}

bool EndpointModel::fieldWritable(std::uint32_t id) const
{
	if (!impl_->current() || impl_->tree.changing)
		return false;
	for (const auto* row : std::as_const(impl_->tree.rows))
		if (row && row->endpoint && row->category == 1 && row->endpointId == id)
			return row->writable;
	return false;
}

std::uint32_t EndpointModel::fieldWireBytes(std::uint32_t id) const
{
	if (!impl_->current() || impl_->tree.changing)
		return 0;
	for (const auto* row : std::as_const(impl_->tree.rows))
		if (row && row->endpoint && row->category == 1 && row->endpointId == id)
			return row->wireBytes;
	return 0;
}

QString EndpointModel::fieldPath(std::uint32_t id) const
{
	if (!impl_->current() || impl_->tree.changing)
		return {};
	for (const auto* row : std::as_const(impl_->tree.rows))
		if (row && row->endpoint && row->category == 1 && row->endpointId == id)
			return row->path;
	return {};
}

QVector<EndpointEntry> EndpointModel::endpointList() const
{
	QVector<EndpointEntry> list;
	if (!impl_->current() || impl_->tree.changing)
		return list;
	// Depth first from the roots: the tree's own order. Endpoints sit under
	// their group; a value row below one is not an endpoint and is skipped.
	std::vector<const Row*> stack;
	for (auto at = impl_->tree.roots.crbegin(); at != impl_->tree.roots.crend(); ++at)
		stack.push_back(at->get());
	while (!stack.empty()) {
		const auto* row = stack.back();
		stack.pop_back();
		if (!row)
			continue;
		if (!row->endpoint) {
			for (auto at = row->children.crbegin(); at != row->children.crend(); ++at)
				stack.push_back(at->get());
			continue;
		}
		EndpointEntry entry;
		entry.category = row->category;
		entry.id = row->endpointId;
		// The group's key: a flat catalog's name, a tree's groups by "/".
		entry.group = row->parent ? path_grammar::unescaped(row->parent->path) : QString{};
		entry.name = row->name;
		entry.path = row->path;
		entry.typeText = row->category == static_cast<int>(Category::Field) || row->signature.isEmpty()
		                     ? row->type : row->signature;
		entry.requestBytes = row->category == static_cast<int>(Category::Field) ? 0 : row->wireBytes;
		entry.readable = row->readable;
		entry.writable = row->writable;
		entry.aggregate = row->aggregate;
		list.push_back(std::move(entry));
	}
	return list;
}

QModelIndex EndpointModel::endpointIndex(int category, std::uint32_t id) const
{
	if (!impl_->current() || impl_->tree.changing)
		return {};
	for (const auto* row : std::as_const(impl_->tree.rows))
		if (row && row->endpoint && row->category == category && row->endpointId == id)
			return createIndex(row->row, 0, row->token);
	return {};
}

bool EndpointModel::matchesEndpoint(const QModelIndex& index, int category, std::uint32_t id) const
{
	if (!impl_->current() || impl_->tree.changing)
		return false;
	const auto* row = impl_->tree.at(this, index);
	return row && row->endpoint && row->category == category && row->endpointId == id;
}

QModelIndex EndpointModel::index(int row, int column, const QModelIndex& parent) const
{
	const auto* children = impl_->tree.children(this, parent);
	if (row < 0 || column != 0 || !children || static_cast<std::size_t>(row) >= children->size())
		return {};
	return createIndex(row, column, (*children)[static_cast<std::size_t>(row)]->token);
}

QModelIndex EndpointModel::parent(const QModelIndex& index) const
{
	const auto* row = impl_->tree.at(this, index);
	return row && row->parent ? createIndex(row->parent->row, 0, row->parent->token)
	                          : QModelIndex{};
}

int EndpointModel::rowCount(const QModelIndex& parent) const
{
	const auto* children = impl_->tree.children(this, parent);
	return children ? static_cast<int>(children->size()) : 0;
}

int EndpointModel::columnCount(const QModelIndex& parent) const
{
	return !parent.isValid() || impl_->tree.at(this, parent) ? 1 : 0;
}

QVariant EndpointModel::data(const QModelIndex& index, int role) const
{
	const auto* row = impl_->tree.at(this, index);
	if (!row || !impl_->current())
		return {};
	const auto hints =
	    row->previewChild
	        ? impl_->presentation.hints(impl_->fingerprint, static_cast<int>(Category::Field),
	                                    row->previewFieldId, QStringLiteral("value"), row->valuePath)
	    : row->endpoint
	        ? impl_->presentation.hints(impl_->fingerprint, row->category, row->endpointId,
	                                    row->category == 1 ? QStringLiteral("value")
	                                                       : QStringLiteral("request"))
	        : PresentationHints{};
	const auto previewInfo = [&]() {
		return row->previewOwner && impl_->previewCurrent()
		           ? impl_->previews->info(row->previewFieldId) : QVariantMap{};
	};
	switch (role) {
		case Qt::DisplayRole:
		case NameRole:
			return hints.displayName(row->name);
		case DetailRole:
			return hints.displayDetail(row->name, row->detail);
		case ValueRole:
			return row->value;
		case EndpointIdRole:
			return row->endpointId;
		case CategoryRole:
			return row->category;
		case CountRole:
			return row->count;
		case PathRole:
			// A range row folds part of its array: data.Samples[0 … 255].
			return row->path.isEmpty() ? row->name : row->previewRange ? row->path + row->name : row->path;
		case WatchLeafFirstRole:
			return row->leafFirst;
		case WatchLeafCountRole:
			return row->leafCount;
		case WatchLeafKindRole: {
			const bool values = row->previewOwner && row->aggregate;
			if (!values)
				return QString{};
			switch (impl_->leaves.kind(row->typeId)) {
				case WatchLeaves::Kind::Members:
					return QStringLiteral("members");
				case WatchLeaves::Kind::Elements:
					return QStringLiteral("elements");
				case WatchLeaves::Kind::Values:
					break;
			}
			return QStringLiteral("values");
		}
		case ReadableRole:
			return row->readable;
		case IsEndpointRole:
			return row->endpoint;
		case WritableRole:
			return row->writable;
		case TypeTextRole:
			return row->endpoint && row->category != static_cast<int>(Category::Field) && !row->signature.isEmpty()
			           ? row->signature : row->type;
		case AccessTextRole:
			return row->accessText;
		case UnitRole: {
			// The device's unit first; a presentation file's where it declares none.
			if (!(row->previewOwner || (row->endpoint && row->category == static_cast<int>(Category::Field))))
				return QString{};
			const auto& facts = impl_->limitsOf(row->previewRange ? QString{} : row->path.isEmpty() ? row->name : row->path);
			return facts.unit.isEmpty() ? hints.unit : facts.unit;
		}
		case LimitsHintRole:
		case RangeBeyondRole:
		case RangeWordsRole: {
			const bool value = row->previewOwner || row->previewChild ||
			                   (row->endpoint && row->category == static_cast<int>(Category::Field));
			if (!value || row->previewRange)
				return role == RangeBeyondRole ? QVariant(0) : QVariant(QString{});
			const auto& facts = impl_->limitsOf(row->path.isEmpty() ? row->name : row->path);
			if (role == LimitsHintRole) {
				const auto hint = value_limits::hint(facts);
				return hint.isEmpty() && !facts.unit.isEmpty() ? tr("Unit %1").arg(facts.unit) : hint;
			}
			auto where = value_limits::Beyond::Within;
			if (facts.range && row->previewOwner && impl_->previewCurrent() && !row->aggregate) {
				const auto shown = impl_->previews->value(row->previewFieldId, row->typeId, row->previewOffset);
				if (const auto bits = value_limits::bitsOf(shown, facts.number))
					where = value_limits::beyond(facts, *bits);
			}
			return role == RangeBeyondRole ? QVariant(int(where)) : QVariant(value_limits::beyondWords(facts, where));
		}
		case WireBytesRole:
			return row->wireBytes;
		case TypeIdRole:
			return row->typeId;
		case ResponseTypeTextRole:
			return row->responseTypeText;
		case PreviewEligibleRole:
			return previewEligible(*row);
		case PreviewFieldIdRole:
			return row->previewFieldId;
		case PreviewAggregateRole:
			return row->previewOwner && row->aggregate;
		case PreviewChildRole:
			return row->previewChild;
		case PreviewValueRole: {
			if (!row->previewOwner || !impl_->previewCurrent())
				return QString{};
			if (row->previewRange)
				return previewInfo().value(QStringLiteral("hasValue")).toBool()
				           ? tr("%1 elements").arg(row->rangeCount) : QString{};
			const auto value = impl_->previews->value(row->previewFieldId, row->typeId,
			                                           row->previewOffset);
			return value; // UnitRole is separate; never append it twice in a row.
		}
		case PreviewRoundedRole: {
			if (!row->previewOwner || row->previewRange || !impl_->previewCurrent())
				return QString{};
			const auto value = impl_->previews->value(row->previewFieldId, row->typeId, row->previewOffset);
			if (row->aggregate) {
				const auto drawn = impl_->previews->value(row->previewFieldId, row->typeId, row->previewOffset, true);
				return drawn == value ? QString{} : drawn;
			}
			const auto& facts = impl_->limitsOf(row->path.isEmpty() ? row->name : row->path);
			if (facts.decimals < 0 || value.isEmpty())
				return QString{};
			const auto schema = impl_->previews->schema();
			const auto* type = schema.type(row->typeId);
			const auto bits = type && type->kind == TypeKind::Scalar ? value_limits::bitsOf(value, type->scalarCode) : std::nullopt;
			return bits ? value_limits::rounded(facts, *bits, type->scalarCode) : QString{};
		}
		case PreviewStateRole:
			return !row->previewOwner ? QString{}
			       : impl_->expansionLimited(*row) ? QStringLiteral("Open Details")
			       : !impl_->previews ? QStringLiteral("Not read")
			       : !impl_->previewCurrent() ? QStringLiteral("Stale")
			       : previewInfo().value(QStringLiteral("state")).toString();
		case PreviewAgeMsRole:
			return previewInfo().value(QStringLiteral("ageMs"), qint64{-1});
		case KindRole:
			return row->kind;
		case TypeNamesRole:
			return row->typeNames;
		case FieldCountRole:
			return row->fields;
		case CommandCountRole:
			return row->commands;
		case ServiceCountRole:
			return row->services;
		case GroupCountRole:
			return row->groups;
		case TypeNameRole:
			return row->typeName;
		case TypeSpokenRole:
			return row->typeSpoken;
		case IdTextRole:
			return row->endpoint ? idText(row->endpointId) : QString{};
		case IdWireRole:
			return row->endpoint ? idWire(row->endpointId) : QString{};
		case ColumnIdRole: {
			if (row->endpoint)
				return idText(row->endpointId);
			if (row->previewOwner || row->previewChild || row->valueRange)
				return QString{};
			for (const auto& child : row->children)
				if (child->endpoint)
					return QString::number(child->endpointId >> 16);
			return QString{};
		}
		case PreviewReasonRole:
			return impl_->expansionLimited(*row)
			           ? tr("Tree preview expansion is limited to 4096 rows. Open Details to inspect this value.")
			           : previewInfo().value(QStringLiteral("reason"), QString{});
		default:
			return {};
	}
}

QHash<int, QByteArray> EndpointModel::roleNames() const
{
	return {{Qt::DisplayRole, "display"},   {NameRole, "name"},
	        {DetailRole, "detail"},         {ValueRole, "value"},
	        {EndpointIdRole, "endpointId"}, {CategoryRole, "category"},
	        {ReadableRole, "readable"},     {IsEndpointRole, "isEndpoint"},
	        {WritableRole, "writable"},     {TypeTextRole, "typeText"},
	        {AccessTextRole, "accessText"}, {UnitRole, "unit"},
	        {WireBytesRole, "wireBytes"},   {TypeIdRole, "typeId"},
	        {ResponseTypeTextRole, "responseTypeText"},
	        {PreviewEligibleRole, "previewEligible"}, {PreviewFieldIdRole, "previewFieldId"},
	        {PreviewAggregateRole, "previewAggregate"}, {PreviewChildRole, "previewChild"},
	        {PreviewValueRole, "previewValue"}, {PreviewStateRole, "previewState"},
	        {PreviewAgeMsRole, "previewAgeMs"}, {PreviewReasonRole, "previewReason"},
	        {CountRole, "count"},           {PathRole, "path"},
	        {WatchLeafFirstRole, "watchLeafFirst"}, {WatchLeafCountRole, "watchLeafCount"},
	        {WatchLeafKindRole, "watchLeafKind"}, {KindRole, "kind"},
	        {TypeNamesRole, "typeNames"},   {FieldCountRole, "fieldCount"},
	        {CommandCountRole, "commandCount"}, {ServiceCountRole, "serviceCount"},
	        {GroupCountRole, "groupCount"}, {TypeNameRole, "typeName"},
	        {TypeSpokenRole, "typeSpoken"}, {IdTextRole, "idText"}, {IdWireRole, "idWire"},
	        {ColumnIdRole, "columnId"}, {LimitsHintRole, "limitsHint"},
	        {RangeBeyondRole, "rangeBeyond"}, {RangeWordsRole, "rangeWords"}, {PreviewRoundedRole, "previewRounded"}};
}

QString EndpointModel::pathOf(const QModelIndex& index) const
{
	return data(index, PathRole).toString();
}

QModelIndex EndpointModel::indexOfPath(const QString& path)
{
	if (path.isEmpty() || changing() || !impl_->current())
		return {};
	// The names, split at every "/" a backslash does not escape.
	QStringList names;
	qsizetype from = 0;
	for (const auto at : path_grammar::separators(path, u"/")) {
		names.append(path_grammar::unescaped(QStringView(path).mid(from, at - from)));
		from = at + 1;
	}
	names.append(path_grammar::unescaped(QStringView(path).mid(from)));
	QModelIndex at;
	for (const auto& name : std::as_const(names)) {
		QModelIndex next;
		for (int row = 0;; ++row) {
			// A Field's values come in batches: fetch while the name is not among them.
			if (row >= rowCount(at)) {
				if (!canFetchMore(at))
					break;
				fetchMore(at);
				if (row >= rowCount(at))
					break;
			}
			const auto child = index(row, 0, at);
			if (data(child, NameRole).toString() == name) {
				next = child;
				break;
			}
		}
		if (!next.isValid())
			return {};
		at = next;
	}
	return at;
}

QModelIndex EndpointModel::indexOfGroupPath(const QString& path) const
{
	if (path.isEmpty() || changing() || !impl_->current())
		return {};
	for (const auto* row : std::as_const(impl_->tree.rows))
		if (row && row->kind == QLatin1String("group") && row->path == path)
			return createIndex(row->row, 0, row->token);
	return {};
}

bool EndpointModel::canFetchMore(const QModelIndex& parent) const
{
	const auto* row = impl_->tree.at(this, parent);
	return row && impl_->current() && (impl_->previews || impl_->schemaSource) && row->previewOwner &&
	       row->aggregate && row->children.size() < row->totalChildren &&
	       impl_->previewNodes < previewNodeLimit &&
	       impl_->matchesSchema(impl_->typeSchema());
}

void EndpointModel::fetchMore(const QModelIndex& parent)
{
	if (changing() || !canFetchMore(parent))
		return;
	auto* row = impl_->tree.at(this, parent);
	const auto schema = impl_->typeSchema();
	const auto* type = schema.type(row->typeId);
	if (!type)
		return;
	if (!impl_->leaves.matches(schema))
		impl_->leaves.reset(schema);
	const auto& leaves = impl_->leaves;
	const auto first = row->children.size();
	// Leaves before the first new member: the struct's earlier members.
	std::uint64_t memberLeaf = row->leafFirst;
	if (type->kind == Kind::Struct) {
		const auto members = schema.members(row->typeId);
		for (std::size_t at = 0; at < first && at < members.size(); ++at)
			memberLeaf += leaves.count(members[at].typeId);
	}
	const auto count = (std::min)({std::size_t{128}, std::size_t{row->totalChildren} - first,
	                             previewNodeLimit - impl_->previewNodes});
	std::vector<std::unique_ptr<Row>> pending;
	pending.reserve(count);
	for (std::size_t at = first; at < first + count; ++at) {
		auto child = std::make_unique<Row>();
		child->category = static_cast<int>(Category::Field);
		child->previewOwner = true;
		child->previewReadable = row->previewReadable;
		// A value inside a Field reads and writes as its Field: the tree marks its
		// access on every row of the Field (the owner, 20 November 2026).
		child->readable = row->readable;
		child->writable = row->writable;
		child->previewChild = true;
		child->previewFieldId = row->previewFieldId;
		child->previewFieldBytes = row->previewFieldBytes;
		child->valuePath = row->valuePath;
		std::uint64_t offset = row->previewOffset;
		if (type->kind == Kind::Struct) {
			const auto members = schema.members(row->typeId);
			if (at >= members.size())
				return;
			const auto& member = members[at];
			child->name = text(member.name);
			child->typeId = member.typeId;
			child->valuePath.append(child->name);
			offset += member.wireOffset;
			child->leafFirst = static_cast<std::uint32_t>(memberLeaf);
			child->leafCount = leaves.count(member.typeId);
			memberLeaf += child->leafCount;
		} else if (type->kind == Kind::Array) {
			if (!row->previewRange && type->elementCount > previewRangeSize) {
				const auto rangeFirst = static_cast<std::uint32_t>(at * previewRangeSize);
				child->previewRange = true;
				child->rangeFirst = rangeFirst;
				child->rangeCount = (std::min)(previewRangeSize, type->elementCount - rangeFirst);
				child->typeId = row->typeId;
				child->name = QStringLiteral("[%1 … %2]").arg(rangeFirst)
				                  .arg(rangeFirst + child->rangeCount - 1);
				const auto each = std::uint64_t{leaves.count(type->relatedTypeId)};
				child->leafFirst = static_cast<std::uint32_t>(row->leafFirst + rangeFirst * each);
				child->leafCount = static_cast<std::uint32_t>(child->rangeCount * each);
			} else {
				const auto elementIndex = static_cast<std::uint32_t>(at) +
				                          (row->previewRange ? row->rangeFirst : 0);
				const auto* element = schema.type(type->relatedTypeId);
				if (!element || elementIndex >= type->elementCount)
					return;
				child->name = QStringLiteral("[%1]").arg(elementIndex);
				child->typeId = type->relatedTypeId;
				child->valuePath.append(elementIndex);
				offset += std::uint64_t{elementIndex} * element->wireBytes;
				const auto each = std::uint64_t{leaves.count(type->relatedTypeId)};
				const auto within = elementIndex - (row->previewRange ? row->rangeFirst : 0);
				child->leafFirst = static_cast<std::uint32_t>(row->leafFirst + within * each);
				child->leafCount = static_cast<std::uint32_t>(each);
			}
		} else {
			return;
		}
		if (offset > (std::numeric_limits<std::uint32_t>::max)())
			return;
		child->previewOffset = static_cast<std::uint32_t>(offset);
		const auto metadata = impl_->metadata(schema, child->typeId);
		child->type = metadata.label;
		child->wireBytes = metadata.wireBytes;
		child->typeSpoken = child->previewRange ? QString{} : metadata.spoken;
		// A range row only folds its elements: it has its array's path, and
		// an element under it reads data.Samples[300].
		child->path = child->previewRange ? row->path
		              : row->path + (type->kind == Kind::Struct ? QStringLiteral(".") : QString{}) +
		                    child->name;
		child->kind = child->previewRange ? QStringLiteral("array") : valueKind(schema, child->typeId);
		child->typeNames = child->previewRange ? QString{} : schema_text::enumNames(schema, child->typeId);
		// In words, as a Field's: its type, then its bytes; never an internal type id.
		child->detail = (child->previewRange || metadata.words.isEmpty() ? child->type : metadata.words) +
		                QStringLiteral(" \u00b7 ") +
		                (child->wireBytes == 1 ? QCoreApplication::translate("EndpointModel", "1 byte")
		                                       : QCoreApplication::translate("EndpointModel", "%1 bytes")
		                                             .arg(child->wireBytes));
		previewShape(*child, schema);
		pending.push_back(std::move(child));
	}
	if (pending.empty() || impl_->tree.nextToken == 0 ||
	    pending.size() - 1 > (std::numeric_limits<quintptr>::max)() - impl_->tree.nextToken)
		return;
	impl_->tree.changing = true;
	const QPointer<EndpointModel> alive(this);
	beginInsertRows(parent, static_cast<int>(first), static_cast<int>(first + pending.size() - 1));
	if (!alive)
		return;
	for (auto& child : pending) {
		impl_->tree.append(std::move(child), row);
		++impl_->previewNodes;
	}
	endInsertRows();
	if (!alive)
		return;
	impl_->tree.changing = false;
	if (impl_->previewNodes == previewNodeLimit)
		previewValuesChanged();
}

bool EndpointModel::hasChildren(const QModelIndex& parent) const
{
	if (!parent.isValid())
		return !impl_->tree.roots.empty();
	const auto* row = impl_->tree.at(this, parent);
	return row && (!row->children.empty() || canFetchMore(parent));
}

struct ValueModel::Impl {
	Tree tree;
	Reader inspector;
	std::uint64_t admission = 0, revision = 0;
	PresentationOverlay presentation;
	QString fingerprint, role;
	int category = 0;
	quint32 endpointId = 0;
	detail::ScalarEditorMetadata metadata;
	bool offer = false, stale = false;
	QString staleNote;
	int deepestDepth = 0;
	// The values sent last, by path ("" for a scalar root, "factor", "a.b[2]").
	QHash<QString, QString> baseline;
	// A quiet line under a closed cell, by path (NoteRole, WL-9 C4).
	QHash<QString, QString> notes;
	// Typed and not on the device, by path (setWaiting, DE-5).
	QSet<QString> waiting;
	// The Field is read again under an open cell (setRereading).
	bool rereading = false;
	// A structure-only state (resetShape): Qt-owned rows, always current,
	// nothing to fetch; and which table it is shown in.
	bool shape = false;
	ValueModel::Section shapeSection = ValueModel::Section::Value;
	// The table the rows are shown in when their source does not say (setSection).
	std::optional<ValueModel::Section> sectionOverride;
	// They are what a person puts together (setTyped).
	bool typed = false;
	// The values shown before the action that just finished (noteUpdate),
	// by path, for UpdatedRole; empty when the rows compare nothing.
	QHash<QString, QString> previous;
	bool updatePending = false;
	// The device's declarations (setLimits): where the schema comes from, the
	// endpoint the rows belong to, and what each row's path read, kept until
	// the rows or the source change.
	std::function<telemetry::runtime::RuntimeSchema()> limitsSchema;
	QString limitsEndpoint;
	// The rows are a Service's reply (setReplyLimits): no path names them,
	// so they read by the type of the value shown.
	bool limitsOfReply = false;
	mutable QHash<QString, value_limits::Facts> limitsCache;
	// The values that declare a default, by path in UTF-8, and it: kept as
	// limitsCache is, for a value is typed far more often than another shows.
	struct Declared {
		QString path;
		QByteArray key;
		QString text, words, unit;
	};
	mutable std::optional<std::vector<Declared>> declaredDefaults;
	const std::vector<Declared>& defaultsDeclared() const
	{
		static const std::vector<Declared> none;
		if (declaredDefaults)
			return *declaredDefaults;
		if (!limitsSchema || limitsOfReply || limitsEndpoint.isEmpty() || tree.roots.size() != 1)
			return none;
		const auto schema = limitsSchema();
		if (!schema.valid())
			return none;
		auto& all = declaredDefaults.emplace();
		value_limits::forEachDefault(schema, limitsEndpoint, tree.roots.front()->typeId,
		                             [&all](const QString& path, const value_limits::Facts& found, std::uint32_t, TypeId) {
			                             all.push_back({path, path.toUtf8(), found.defaultText, found.defaultWords, found.unit});
		                             });
		return all;
	}

	// The value at a path of the value shown, with no row made for it.
	std::optional<ins::ScalarValue> scalarAt(std::string_view path) const
	{
		if (tree.roots.size() != 1)
			return std::nullopt;
		auto handle = tree.roots.front()->handle;
		while (!path.empty()) {
			const bool element = path.front() == '[';
			const auto end = element ? path.find(']') : path.find_first_of(".[");
			const auto step = path.substr(element ? 1 : 0, element ? end - 1 : end);
			path.remove_prefix(end == std::string_view::npos ? path.size() : element ? end + 1 : end);
			if (!path.empty() && path.front() == '.')
				path.remove_prefix(1);
			std::optional<ins::NodeHandle> next;
			if (element) {
				std::uint32_t at = 0;
				if (std::from_chars(step.data(), step.data() + step.size(), at).ec == std::errc{})
					if (const auto child = inspector.child(handle, at))
						next = child.value;
			} else {
				const auto info = inspector.info(handle);
				for (std::uint32_t at = 0; info && at < info.value.children && !next; ++at) {
					const auto child = inspector.child(handle, at);
					if (!child)
						break;
					if (const auto of = inspector.info(child.value); of && of.value.name == step)
						next = child.value;
				}
			}
			if (!next)
				return std::nullopt;
			handle = *next;
		}
		const auto scalar = inspector.scalar(handle);
		return scalar ? std::optional(scalar.value) : std::nullopt;
	}

	// Takes the values noted by noteUpdate() for the rows about to be made;
	// any other reset compares nothing.
	void beginRows()
	{
		if (!std::exchange(updatePending, false))
			previous.clear();
		limitsCache.clear();
		declaredDefaults.reset();
	}

	// What the device declares for a row's value; empty facts for a range
	// row or without a source.
	const value_limits::Facts& limitsOf(const Row& row) const
	{
		static const value_limits::Facts none;
		if (row.valueRange)
			return none;
		return limitsOfKey(pathKey(row.valuePath));
	}

	// The declarations of the value at key below the endpoint ("Gain",
	// "inner.trim", "[2]"; "" the endpoint itself).
	const value_limits::Facts& limitsOfKey(const QString& key) const
	{
		static const value_limits::Facts none;
		if (!limitsSchema || (limitsOfReply ? tree.roots.size() != 1 : limitsEndpoint.isEmpty()))
			return none;
		if (const auto found = limitsCache.constFind(key); found != limitsCache.cend())
			return *found;
		const auto schema = limitsSchema();
		if (!schema.valid())
			return none;
		if (limitsOfReply) {
			const auto member = key.toUtf8();
			return *limitsCache.insert(
			    key, value_limits::replyFacts(schema, tree.roots.front()->typeId,
			                                  std::string_view(member.constData(), std::size_t(member.size()))));
		}
		const QString path = key.isEmpty() ? limitsEndpoint
		                     : key.startsWith(QLatin1Char('[')) ? limitsEndpoint + key
		                                                        : limitsEndpoint + QLatin1Char('.') + key;
		const auto utf8 = path.toUtf8();
		return *limitsCache.insert(key, value_limits::facts(schema, std::string_view(utf8.constData(), std::size_t(utf8.size()))));
	}

	// What a person puts together, a request or a write, is drawn as it was typed.
	bool typedHere() const
	{
		return typed || inspector.draft || inspector.requestEditor() || sectionOverride == ValueModel::Section::Request ||
		       (shape && shapeSection == ValueModel::Section::Request);
	}

	// A number as it is drawn where the device says how many digits after the point are enough; "" where it is drawn whole.
	QString rounded(const QString& value, ScalarCode code, const value_limits::Facts& facts) const
	{
		if (facts.decimals < 0 || !value_limits::floating(code) || typedHere())
			return {};
		const auto bits = value_limits::bitsOf(value, code);
		return bits ? value_limits::rounded(facts, *bits, code) : QString{};
	}
	QString rounded(const Row& row) const
	{
		return !row.scalar || row.enumeration || unsent(row) || notes.contains(pathKey(row.valuePath)) ? QString{} : rounded(row.value, row.code, limitsOf(row));
	}

	// Where a scalar row's value falls against its range.
	value_limits::Beyond beyondOf(const Row& row) const
	{
		const auto& facts = limitsOf(row);
		if (!row.scalar || !facts.range)
			return value_limits::Beyond::Within;
		const auto bits = value_limits::bitsOf(row.canonicalText, row.code);
		return bits ? value_limits::beyond(facts, *bits) : value_limits::Beyond::Within;
	}

	bool updated(const Row& row) const
	{
		if (!row.scalar || previous.isEmpty())
			return false;
		const auto found = previous.constFind(pathKey(row.valuePath));
		return found != previous.cend() && *found != row.value;
	}

	static QString dash()
	{
		return QString(QChar(0x2013));
	}

	// A loaded row read again from a newer snapshot (refreshSnapshot): its
	// node there and, for a row with a value of its own, the row as made from
	// it now. A range row folds its array's elements and has no node of its
	// own: it keeps its array's.
	struct Reread {
		Row* row = nullptr;
		ins::NodeHandle handle{};
		std::unique_ptr<Row> fresh;
	};

	// The loaded rows from row down, found again in next at handle; false
	// when a place now holds another kind of value, another name or another
	// number of children - the caller resets instead.
	bool reread(const Reader& next, Row& row, const ins::NodeHandle& handle, std::vector<Reread>& out) const
	{
		if (row.valueRange) {
			out.push_back({&row, handle, nullptr});
			for (std::size_t at = 0; at < row.children.size(); ++at) {
				auto& child = *row.children[at];
				// A range of grid rows (DT-1): each folds its array's elements too.
				if (child.valueRange) {
					if (!reread(next, child, handle, out))
						return false;
					continue;
				}
				const auto element = next.child(handle, static_cast<std::uint32_t>(row.rangeFirst + at));
				if (!element || !reread(next, child, element.value, out))
					return false;
			}
			return true;
		}
		auto fresh = valueRow(next, handle);
		if (!fresh || fresh->typeId != row.typeId || fresh->name != row.name || fresh->type != row.type ||
		    fresh->aggregate != row.aggregate || fresh->scalar != row.scalar || fresh->elements != row.elements ||
		    fresh->totalChildren != row.totalChildren || row.children.size() > fresh->totalChildren)
			return false;
		out.push_back({&row, handle, std::move(fresh)});
		for (std::size_t at = 0; at < row.children.size(); ++at) {
			auto& child = *row.children[at];
			if (child.valueRange) {
				if (!reread(next, child, handle, out))
					return false;
				continue;
			}
			const auto node = next.child(handle, static_cast<std::uint32_t>(at));
			if (!node || !reread(next, child, node.value, out))
				return false;
		}
		return true;
	}

	// The scalars under a node of the value shown, by path, without rows.
	void collectTexts(const ins::NodeHandle& handle, const QVariantList& path, QHash<QString, QString>& out,
	                  std::size_t& budget) const
	{
		const auto info = inspector.info(handle);
		if (!info || budget == 0)
			return;
		if (info.value.kind != Kind::Struct && info.value.kind != Kind::Array) {
			if (info.value.kind == Kind::Void)
				return;
			if (const auto scalar = inspector.scalar(handle)) {
				--budget;
				out.insert(pathKey(path), scalarText(scalar.value));
			}
			return;
		}
		for (std::uint32_t at = 0; at < info.value.children && budget > 0; ++at) {
			const auto child = inspector.child(handle, at);
			if (!child)
				return;
			const auto of = inspector.info(child.value);
			if (!of)
				return;
			auto steps = path;
			steps.append(of.value.arrayElement ? QVariant::fromValue(at) : QVariant(text(of.value.name)));
			collectTexts(child.value, steps, out, budget);
		}
	}

	// One row of a type and everything under it, from the schema alone,
	// appended under parent; budget counts the rows still allowed.
	void shapeRows(const telemetry::runtime::RuntimeSchema& schema, TypeId id, QString name, QVariantList path,
	               Row* parent, const QHash<QString, QString>& shown, std::size_t& budget, int depth)
	{
		const auto* type = schema.type(id);
		if (!type || budget == 0)
			return;
		--budget;
		auto made = std::make_unique<Row>();
		made->typeId = id;
		made->name = std::move(name);
		made->valuePath = std::move(path);
		made->label = schema_text::typeText(schema, id);
		made->detail = made->label;
		deepestDepth = (std::max)(deepestDepth, depth);
		if (type->kind == Kind::Struct || type->kind == Kind::Array) {
			made->aggregate = true;
			made->type = type->kind == Kind::Struct ? QStringLiteral("struct") : QStringLiteral("array");
			made->elements = type->kind == Kind::Struct ? type->memberCount : type->elementCount;
		} else if (type->kind == Kind::Void) {
			made->type = QStringLiteral("void");
		} else {
			const auto* underlying = type->kind == Kind::Enum ? schema.type(type->relatedTypeId) : type;
			made->scalar = true;
			made->enumeration = type->kind == Kind::Enum;
			made->code = underlying ? underlying->scalarCode : Code::Bool;
			made->type = made->enumeration ? QStringLiteral("enum (") + scalarType(made->code) + QLatin1Char(')')
			                               : scalarType(made->code);
			made->editorKind = made->enumeration ? QStringLiteral("enum")
			                   : made->code == Code::Bool ? QStringLiteral("bool") : QStringLiteral("text");
			const auto found = shown.constFind(pathKey(made->valuePath));
			made->value = found != shown.cend() ? *found : dash();
		}
		auto* row = tree.append(std::move(made), parent);
		if (!row || !row->aggregate)
			return;
		if (type->kind == Kind::Struct) {
			for (const auto& member : schema.members(id)) {
				auto steps = row->valuePath;
				steps.append(text(member.name));
				shapeRows(schema, member.typeId, text(member.name), std::move(steps), row, shown, budget, depth + 1);
			}
		} else if (const auto* element = schema.type(type->relatedTypeId);
		           element && (element->kind == Kind::Scalar || element->kind == Kind::Enum)) {
			// As the values show an array of scalars (DT-1): grid rows of eight,
			// in ranges of 1024 past that.
			row->scalars = true;
			if (row->elements > gridRangeSpan) {
				for (std::uint32_t first = 0; first < row->elements && budget > 0; first += gridRangeSpan) {
					--budget;
					auto range = std::make_unique<Row>();
					range->typeId = id;
					range->aggregate = true;
					range->valueRange = true;
					range->scalars = true;
					range->type = QStringLiteral("array");
					range->rangeFirst = first;
					range->rangeCount = (std::min)(gridRangeSpan, row->elements - first);
					range->elements = range->rangeCount;
					range->name = QStringLiteral("[%1…%2]").arg(first).arg(first + range->rangeCount - 1);
					range->valuePath = row->valuePath;
					range->detail = range->name;
					auto* held = tree.append(std::move(range), row);
					if (!held)
						break;
					shapeGrids(schema, type->relatedTypeId, held, first, held->rangeCount, shown, budget, depth + 2);
					held->totalChildren = std::uint32_t(held->children.size());
				}
			} else {
				shapeGrids(schema, type->relatedTypeId, row, 0, row->elements, shown, budget, depth + 1);
			}
		} else if (row->elements > 128) {
			// As the values show a long array: ranges of 128, then their elements.
			for (std::uint32_t first = 0; first < row->elements && budget > 0; first += 128) {
				--budget;
				auto range = std::make_unique<Row>();
				range->typeId = id;
				range->aggregate = true;
				range->valueRange = true;
				range->type = QStringLiteral("array");
				range->rangeFirst = first;
				range->rangeCount = (std::min)(std::uint32_t{128}, row->elements - first);
				range->elements = range->rangeCount;
				range->name = QStringLiteral("[%1…%2]").arg(first).arg(first + range->rangeCount - 1);
				range->valuePath = row->valuePath;
				range->detail = range->name;
				auto* held = tree.append(std::move(range), row);
				if (!held)
					break;
				for (std::uint32_t at = 0; at < held->rangeCount; ++at) {
					auto steps = row->valuePath;
					steps.append(QVariant::fromValue(first + at));
					shapeRows(schema, type->relatedTypeId, QStringLiteral("[%1]").arg(first + at), std::move(steps),
					          held, shown, budget, depth + 2);
				}
				held->totalChildren = std::uint32_t(held->children.size());
			}
		} else {
			for (std::uint32_t at = 0; at < row->elements; ++at) {
				auto steps = row->valuePath;
				steps.append(QVariant::fromValue(at));
				shapeRows(schema, type->relatedTypeId, QStringLiteral("[%1]").arg(at), std::move(steps), row, shown,
				          budget, depth + 1);
			}
		}
		row->totalChildren = std::uint32_t(row->children.size());
	}

	// Grid rows of the elements [first, first + count) of an array of scalars
	// under parent, each with its elements' rows at its own depth: the grid
	// row stands where they would (DT-1).
	void shapeGrids(const telemetry::runtime::RuntimeSchema& schema, TypeId element, Row* parent, std::uint32_t first,
	                std::uint32_t count, const QHash<QString, QString>& shown, std::size_t& budget, int depth)
	{
		for (std::uint32_t at = first; at < first + count && budget > 0; at += gridSpan) {
			--budget;
			const auto span = (std::min)(gridSpan, first + count - at);
			auto grid = std::make_unique<Row>();
			grid->typeId = parent->typeId;
			grid->aggregate = true;
			grid->valueRange = true;
			grid->grid = true;
			grid->type = QStringLiteral("array");
			grid->rangeFirst = at;
			grid->rangeCount = span;
			grid->elements = span;
			grid->name = gridName(at, span);
			grid->valuePath = parent->valuePath;
			grid->detail = grid->name;
			auto* held = tree.append(std::move(grid), parent);
			if (!held)
				return;
			for (std::uint32_t k = 0; k < span; ++k) {
				auto steps = parent->valuePath;
				steps.append(QVariant::fromValue(at + k));
				shapeRows(schema, element, QStringLiteral("[%1]").arg(at + k), std::move(steps), held, shown, budget,
				          depth);
			}
			held->totalChildren = std::uint32_t(held->children.size());
		}
	}

	static QString pathKey(const QVariantList& path)
	{
		QStringList parts;
		for (const auto& step : path)
			parts << (step.typeId() == QMetaType::QString ? step.toString()
			                                              : QLatin1Char('[') + step.toString() + QLatin1Char(']'));
		return parts.join(QLatin1Char('.')).replace(QStringLiteral(".["), QStringLiteral("["));
	}

	// A draft's value against the value read, or a value against the one sent;
	// a branch is unsent when any loaded value under it is.
	bool unsent(const Row& row) const
	{
		return unsentCount(row) > 0;
	}

	int unsentCount(const Row& row) const
	{
		if (row.aggregate) {
			int count = 0;
			for (const auto& child : row.children)
				count += unsentCount(*child);
			return count;
		}
		return unsentLeaf(row) ? 1 : 0;
	}

	bool unsentLeaf(const Row& row) const
	{
		if (!row.scalar)
			return false;
		if (shape)
			return !waiting.isEmpty() && waiting.contains(pathKey(row.valuePath));
		if (rereading)
			return row.editorText != row.deviceText;
		if (!baseline.isEmpty()) {
			const auto found = baseline.constFind(pathKey(row.valuePath));
			return found != baseline.cend() && *found != row.editorText;
		}
		if (!inspector.editing() || inspector.requestEditor())
			return false;
		const auto read = inspector.readScalar(row.handle);
		return read && scalarNumberText(read.value) != row.editorText;
	}

	bool staleRow(const Row& row) const
	{
		return stale && !(row.scalar && !waiting.isEmpty() && waiting.contains(pathKey(row.valuePath)));
	}

	// A row takes text: in a draft or a request editor, or a Field's value
	// while its owner offers an edit.
	bool editable(const Row& row) const
	{
		if (shape || row.aggregate || row.type.isEmpty() || row.type == QStringLiteral("void"))
			return false;
		return inspector.editing() ||
		       (offer && !inspector.response && !inspector.snapshot && !inspector.requestEditor());
	}

	bool current() const
	{
		// A structure-only state owns its rows: nothing to go stale under them. So do
		// those of a Field that is read again under an open cell.
		if (shape || rereading)
			return true;
		if (!inspector.isCurrent())
			return false;
		const auto snapshot = inspector.snapshotInfo();
		return snapshot.ready && snapshot.admission == admission && snapshot.revision == revision;
	}

	// How far below a node the deepest value lies: every member of a struct,
	// the first element of an array (the rest have its shape).
	int depthBelow(const ins::NodeHandle& handle, int guard) const
	{
		if (guard <= 0)
			return 0;
		const auto info = inspector.info(handle);
		if (!info || info.value.children == 0 ||
		    (info.value.kind != Kind::Struct && info.value.kind != Kind::Array))
			return 0;
		const std::uint32_t count = info.value.kind == Kind::Array ? 1 : info.value.children;
		int deepest = 0;
		if (info.value.kind == Kind::Array) {
			// Scalars' grid rows stand where their elements would (DT-1).
			bool scalars = false;
			if (const auto first = inspector.child(handle, 0)) {
				const auto element = inspector.info(first.value);
				scalars = element && (element.value.kind == Kind::Scalar || element.value.kind == Kind::Enum);
			}
			deepest = info.value.children > (scalars ? gridRangeSpan : rangeSpan) ? 1 : 0;
		}
		for (std::uint32_t at = 0; at < count; ++at) {
			const auto child = inspector.child(handle, at);
			if (child)
				deepest = (std::max)(deepest, depthBelow(child.value, guard - 1) + 1);
		}
		return deepest;
	}

	// A scalar as a summary shows it: an enum by its name only.
	QString leafSummary(const ins::NodeHandle& handle, const ins::NodeInfo& info) const
	{
		const auto scalar = inspector.scalar(handle);
		if (!scalar)
			return QStringLiteral("?");
		if (info.kind == Kind::Enum)
			return scalar.value.enumKnown && !scalar.value.enumName.empty() ? text(scalar.value.enumName)
			                                                              : scalarNumberText(scalar.value);
		return scalarText(scalar.value);
	}

	// A structure-only row's summary: from the rows themselves; none while
	// no value under it is known, so a folded branch reads "–".
	bool shapeKnown(const Row& row) const
	{
		if (!row.aggregate)
			return row.scalar && row.value != dash();
		return std::any_of(row.children.cbegin(), row.children.cend(),
		                   [this](const auto& child) { return shapeKnown(*child); });
	}

	QString summaryKind(const Row& row) const
	{
		if (!row.aggregate)
			return {};
		if (shape && !shapeKnown(row))
			return {};
		if (row.type == QStringLiteral("struct"))
			return QStringLiteral("struct");
		if (row.elements == 0)
			return QStringLiteral("array");
		if (shape) {
			const auto* first = row.children.empty() ? nullptr : row.children.front().get();
			return first && first->aggregate && !first->valueRange ? QStringLiteral("arrayOfAggregates")
			                                                       : QStringLiteral("array");
		}
		const auto first = inspector.child(row.handle, row.valueRange ? row.rangeFirst : 0);
		if (!first)
			return QStringLiteral("array");
		const auto info = inspector.info(first.value);
		return info && (info.value.kind == Kind::Struct || info.value.kind == Kind::Array)
		           ? QStringLiteral("arrayOfAggregates") : QStringLiteral("array");
	}

	// asDrawn: with as many digits after the point as the device says.
	QStringList summaryParts(const Row& row, bool asDrawn = false) const
	{
		QStringList parts;
		const auto kind = summaryKind(row);
		if (kind.isEmpty() || kind == QStringLiteral("arrayOfAggregates"))
			return parts;
		if (shape) {
			// A long array's elements lie under its first range, and an array of
			// scalars' under its first grid row (DT-1).
			const auto* held = &row;
			while (!held->children.empty() && held->children.front()->valueRange)
				held = held->children.front().get();
			for (const auto& child : held->children) {
				if (parts.size() == 8)
					break;
				auto shown = child->aggregate ? (child->type == QStringLiteral("struct") ? QStringLiteral("{…}")
				                                                                          : QStringLiteral("[…]"))
				                              : child->value;
				if (asDrawn)
					if (const auto drawn = rounded(*child); !drawn.isEmpty())
						shown = drawn;
				// A member's number with the unit its device declares (VL-3 U4).
				if (kind == QStringLiteral("struct") && !child->aggregate && shown != dash())
					if (const auto& unit = limitsOf(*child).unit; !unit.isEmpty())
						shown += QLatin1Char(' ') + unit;
				parts << (kind == QStringLiteral("struct") ? child->name + QLatin1Char(' ') + shown : shown);
			}
			return parts;
		}
		const auto count = (std::min)(row.elements, std::uint32_t{8});
		const auto base = row.valueRange ? row.rangeFirst : 0;
		for (std::uint32_t at = 0; at < count; ++at) {
			const auto child = inspector.child(row.handle, base + at);
			if (!child)
				break;
			const auto info = inspector.info(child.value);
			if (!info)
				break;
			auto shown = info.value.kind == Kind::Struct ? QStringLiteral("{…}")
			             : info.value.kind == Kind::Array ? QStringLiteral("[…]")
			                                              : leafSummary(child.value, info.value);
			if (asDrawn && info.value.kind == Kind::Scalar) {
				const auto base = pathKey(row.valuePath);
				const auto key = kind == QStringLiteral("struct") ? (base.isEmpty() ? text(info.value.name) : base + QLatin1Char('.') + text(info.value.name))
				                                                  : base + QStringLiteral("[%1]").arg((row.valueRange ? row.rangeFirst : 0) + at);
				if (const auto scalar = inspector.scalar(child.value))
					if (const auto drawn = rounded(shown, scalar.value.code, limitsOfKey(key)); !drawn.isEmpty())
						shown = drawn;
			}
			// A member's number with the unit its device declares (VL-3 U4).
			if (kind == QStringLiteral("struct") && info.value.kind == Kind::Scalar && shown != QStringLiteral("?")) {
				const auto base = row.valueRange ? QString{} : pathKey(row.valuePath);
				const auto name = text(info.value.name);
				if (const auto& unit = limitsOfKey(base.isEmpty() ? name : base + QLatin1Char('.') + name).unit;
				    !unit.isEmpty() && shown != QStringLiteral("true") && shown != QStringLiteral("false"))
					shown += QLatin1Char(' ') + unit;
			}
			parts << (kind == QStringLiteral("struct") ? text(info.value.name) + QLatin1Char(' ') + shown : shown);
		}
		return parts;
	}

	bool metadataCurrent() const
	{
		// The owner of a draft or of a bare snapshot sets the schema's metadata
		// before each one it shows.
		if (inspector.draft || inspector.snapshot)
			return inspector.isCurrent();
		if (!inspector || !inspector.isCurrent())
			return false;
		detail::ScalarEditorMetadata::EndpointIdentity identity{};
		std::size_t n = 0;
		for (const auto category : {Category::Field, Category::Command, Category::Service}) {
			const auto endpoints = inspector.endpoints(category);
			identity[n++] = {reinterpret_cast<quintptr>(endpoints.data()), endpoints.size()};
		}
		return metadata.matches(identity);
	}
};

ValueModel::ValueModel(QObject* parent)
    : QAbstractItemModel(parent), impl_(std::make_unique<Impl>())
{}

ValueModel::~ValueModel() = default;

void ValueModel::clear()
{
	if (changing())
		return;
	const ChangeGuard guard{impl_->tree.changing};
	const bool wasStale = impl_->stale;
	const bool wasShape = impl_->shape;
	beginResetModel();
	impl_->tree.clear();
	impl_->inspector = {};
	impl_->baseline.clear();
	impl_->notes.clear();
	impl_->waiting.clear();
	impl_->rereading = false;
	impl_->stale = false;
	impl_->staleNote.clear();
	impl_->shape = false;
	// What noteUpdate() kept waits for the rows it was noted for.
	if (!impl_->updatePending)
		impl_->previous.clear();
	endResetModel();
	if (wasStale)
		Q_EMIT staleChanged();
	if (wasShape)
		Q_EMIT shapeChanged();
	if (impl_->deepestDepth != 0) {
		impl_->deepestDepth = 0;
		Q_EMIT deepestChanged();
	}
}

bool ValueModel::changing() const noexcept
{
	return impl_->tree.changing;
}

void ValueModel::setPresentation(const PresentationOverlay& overlay, const QString& fingerprint,
                                 int category, quint32 id, const QString& role, bool notify)
{
	impl_->presentation = overlay;
	impl_->fingerprint = fingerprint;
	impl_->category = category;
	impl_->endpointId = id;
	impl_->role = role;
	if (!notify)
		return;
	QVector<QModelIndex> indices;
	for (const auto* row : std::as_const(impl_->tree.rows))
		indices.append(createIndex(row->row, 0, row->token));
	const QPointer<ValueModel> alive(this);
	for (const auto& index : indices) {
		Q_EMIT dataChanged(index, index, {Qt::DisplayRole, NameRole, DetailRole, ValueRole, RoundedRole, SummaryRoundedRole});
		if (!alive)
			return;
	}
	announceGrids();
}

void ValueModel::setLimits(std::function<telemetry::runtime::RuntimeSchema()> schema, const QString& endpoint,
                           bool notify)
{
	takeLimits(std::move(schema), endpoint, false, notify);
}

void ValueModel::setReplyLimits(std::function<telemetry::runtime::RuntimeSchema()> schema, bool notify)
{
	takeLimits(std::move(schema), QString{}, true, notify);
}

void ValueModel::takeLimits(std::function<telemetry::runtime::RuntimeSchema()> schema, const QString& endpoint,
                            bool reply, bool notify)
{
	if (!schema && !impl_->limitsSchema && impl_->limitsEndpoint == endpoint && impl_->limitsOfReply == reply)
		return;
	impl_->limitsSchema = std::move(schema);
	impl_->limitsEndpoint = endpoint;
	impl_->limitsOfReply = reply;
	impl_->limitsCache.clear();
	impl_->declaredDefaults.reset();
	if (!notify || changing())
		return;
	QVector<QModelIndex> indices;
	for (const auto* row : std::as_const(impl_->tree.rows))
		indices.append(createIndex(row->row, 0, row->token));
	const QPointer<ValueModel> alive(this);
	for (const auto& index : indices) {
		if (!alive)
			return;
		if (impl_->tree.at(this, index))
			Q_EMIT dataChanged(index, index,
			                   {ValueRole, RoundedRole, SummaryRoundedRole, UnitRole, LimitsHintRole, DefaultWordsRole, BeyondRole,
			                    BeyondWordsRole, RangeTextRole});
	}
	if (alive)
		announceGrids();
}

QString ValueModel::limitsRefusal(const QModelIndex& index, const QString& text) const
{
	const auto* row = impl_->tree.at(this, index);
	if (!row || !row->scalar || !impl_->current())
		return {};
	return value_limits::checkText(impl_->limitsOf(*row), text, row->code);
}

QString ValueModel::limitsStepped(const QModelIndex& index, const QString& text, int direction) const
{
	const auto* row = impl_->tree.at(this, index);
	if (!row || !row->scalar || !impl_->current())
		return {};
	return value_limits::stepped(impl_->limitsOf(*row), text, row->code, direction);
}

void ValueModel::setSchemaMetadata(const telemetry::runtime::RuntimeSchema& schema)
{
	if (changing())
		return;
	impl_->metadata.reset(schema);
	QVector<QModelIndex> indices;
	for (const auto* row : std::as_const(impl_->tree.rows))
		indices.append(createIndex(row->row, 0, row->token));
	const QPointer<ValueModel> alive(this);
	for (const auto& index : indices) {
		if (!alive)
			return;
		if (impl_->tree.at(this, index))
			Q_EMIT dataChanged(index, index, {TypeRole, TypeTextRole, EditorKindRole,
			                                 EditorChoicesRole, EditorChoicesTruncatedRole});
	}
	if (alive)
		announceGrids();
}

void ValueModel::resetSnapshot(const Inspector& inspector)
{
	resetSource(&inspector, nullptr);
}

void ValueModel::resetSnapshot(const Workbench& workbench)
{
	resetSource(nullptr, &workbench);
}

void ValueModel::resetServiceResponse(const Workbench& workbench)
{
	resetSource(nullptr, &workbench, true);
}

void ValueModel::resetSnapshot(const WorkbenchView& view)
{
	resetSource(nullptr, nullptr, false, &view);
}

void ValueModel::resetSnapshot(const ins::SnapshotStore& snapshot)
{
	resetSource(nullptr, nullptr, false, nullptr, &snapshot);
}

void ValueModel::resetDraft(const telemetry::integration::workbench::RequestEditor& editor)
{
	resetSource(nullptr, nullptr, false, nullptr, nullptr, &editor);
}

void ValueModel::resetServiceResponse(const WorkbenchView& view)
{
	resetSource(nullptr, nullptr, true, &view);
}

void ValueModel::resetSource(const Inspector* inspector, const Workbench* workbench, bool response,
                             const WorkbenchView* view, const ins::SnapshotStore* snapshotSource,
                             const telemetry::integration::workbench::RequestEditor* draft)
{
	if (changing())
		return;
	const ChangeGuard guard{impl_->tree.changing};
	const bool wasStale = impl_->stale;
	const bool wasShape = impl_->shape;
	beginResetModel();
	impl_->tree.clear();
	impl_->baseline.clear();
	impl_->notes.clear();
	impl_->waiting.clear();
	impl_->rereading = false;
	impl_->stale = false;
	impl_->staleNote.clear();
	impl_->shape = false;
	impl_->beginRows();
	impl_->inspector = {inspector, workbench, !response, response, view, snapshotSource, draft};
	const auto snapshot = impl_->inspector.snapshotInfo();
	impl_->admission = snapshot.admission;
	impl_->revision = snapshot.revision;
	if (impl_->current()) {
		const auto root = impl_->inspector.root();
		if (root) {
			auto row = valueRow(impl_->inspector, root.value);
			if (row) {
				const auto section = impl_->sectionOverride ? *impl_->sectionOverride
				                     : response                        ? Section::Response
				                     : impl_->inspector.requestEditor() ? Section::Request
				                                                       : Section::Value;
				if (section == Section::Response)
					row->name = QStringLiteral("Response");
				else if (section == Section::Request)
					row->name = QStringLiteral("Request");
				impl_->tree.append(std::move(row));
			}
		}
	}
	endResetModel();
	if (wasStale)
		Q_EMIT staleChanged();
	if (wasShape)
		Q_EMIT shapeChanged();
	int deepest = 0;
	if (!impl_->tree.roots.empty() && impl_->current())
		deepest = impl_->depthBelow(impl_->tree.roots.front()->handle, 32);
	if (deepest != impl_->deepestDepth) {
		impl_->deepestDepth = deepest;
		Q_EMIT deepestChanged();
	}
}

void ValueModel::resetShape(const telemetry::runtime::RuntimeSchema& schema, TypeId type, Section section,
                            const QHash<QString, QString>& shown)
{
	if (changing())
		return;
	const ChangeGuard guard{impl_->tree.changing};
	const bool wasStale = impl_->stale;
	const bool wasShape = impl_->shape;
	const int deepestBefore = impl_->deepestDepth;
	beginResetModel();
	impl_->tree.clear();
	impl_->baseline.clear();
	impl_->notes.clear();
	impl_->waiting.clear();
	impl_->rereading = false;
	impl_->stale = false;
	impl_->staleNote.clear();
	impl_->beginRows();
	impl_->inspector = {};
	impl_->shape = true;
	impl_->shapeSection = section;
	impl_->deepestDepth = 0;
	if (const auto* root = schema.type(type); root && root->kind != Kind::Void) {
		std::size_t budget = shapeRowLimit;
		// The root row is named as the live rows name it.
		const auto name = section == Section::Response  ? QStringLiteral("Response")
		                  : section == Section::Request ? QStringLiteral("Request")
		                                                : QString{};
		impl_->shapeRows(schema, type, name, {}, nullptr, shown, budget, 0);
	}
	endResetModel();
	if (wasStale)
		Q_EMIT staleChanged();
	if (!wasShape)
		Q_EMIT shapeChanged();
	if (deepestBefore != impl_->deepestDepth)
		Q_EMIT deepestChanged();
}

bool ValueModel::refreshSnapshot(const WorkbenchView& view)
{
	auto& d = *impl_;
	// Only a Field's values from this very view, outside a draft: a request,
	// a response, a snapshot, a draft and a structure-only state reset.
	if (changing() || d.shape || d.tree.roots.size() != 1 || d.inspector.view != &view || d.inspector.inspector ||
	    d.inspector.workbench || d.inspector.response || d.inspector.snapshot || d.inspector.draft ||
	    d.sectionOverride.value_or(Section::Value) != Section::Value)
		return false;
	const Reader next{nullptr, nullptr, true, false, &view, nullptr, nullptr};
	if (next.requestEditor() || next.editing() || !next.isCurrent())
		return false;
	const auto snapshot = next.snapshotInfo();
	const auto root = next.root();
	if (!snapshot.ready || snapshot.admission != d.admission || !root)
		return false;
	// Every loaded row is found again before anything changes.
	std::vector<Impl::Reread> reread;
	reread.reserve(static_cast<std::size_t>(d.tree.rows.size()));
	if (!d.reread(next, *d.tree.roots.front(), root.value, reread))
		return false;
	const ChangeGuard guard{d.tree.changing};
	d.inspector = next;
	d.revision = snapshot.revision;
	for (auto& item : reread) {
		item.row->handle = item.handle;
		if (!item.fresh)
			continue;
		item.row->value = std::move(item.fresh->value);
		item.row->editorText = std::move(item.fresh->editorText);
		item.row->canonicalText = std::move(item.fresh->canonicalText);
		item.row->deviceText = std::move(item.fresh->deviceText);
	}
	// Every loaded branch's rows, announced for roles (all of them when empty).
	const auto announce = [this](const QList<int>& roles) {
		// A grid row's cells are its elements' (DT-1): told with them.
		const auto told = roles.isEmpty() || roles.contains(GridCellsRole) ? roles : roles + QList<int>{GridCellsRole};
		const auto range = [&](const QModelIndex& parent, const std::vector<std::unique_ptr<Row>>& rows) {
			if (!rows.empty())
				Q_EMIT dataChanged(index(0, 0, parent), index(static_cast<int>(rows.size()) - 1, 0, parent), told);
		};
		range({}, impl_->tree.roots);
		for (const auto* row : std::as_const(impl_->tree.rows))
			range(createIndex(row->row, 0, row->token), row->children);
	};
	// What noteUpdate() kept is what the values are compared with. The cells
	// first stop saying they changed, the host times the flash from here,
	// then the rows that changed say so (UpdatedRole): each flashes once.
	auto previous = std::exchange(d.updatePending, false) ? std::move(d.previous) : QHash<QString, QString>{};
	d.previous.clear();
	announce({UpdatedRole});
	Q_EMIT refreshing();
	d.previous = std::move(previous);
	// As a reset: the values sent last, the notes and the stale mark go.
	const bool wasStale = d.stale;
	d.baseline.clear();
	d.notes.clear();
	d.rereading = false;
	d.stale = false;
	d.staleNote.clear();
	announce({});
	if (wasStale)
		Q_EMIT staleChanged();
	return true;
}

bool ValueModel::shape() const noexcept
{
	return impl_->shape;
}

QHash<QString, QString> ValueModel::shownTexts()
{
	// What a table shows at once: the root's own rows.
	if (impl_->tree.roots.size() == 1 && !changing()) {
		const auto top = createIndex(0, 0, impl_->tree.roots.front()->token);
		if (canFetchMore(top))
			fetchMore(top);
	}
	// The rows hold their texts: what showed stays readable after the
	// snapshot under them was replaced.
	QHash<QString, QString> out;
	for (const auto* row : std::as_const(impl_->tree.rows))
		if (row->scalar && row->value != Impl::dash())
			out.insert(Impl::pathKey(row->valuePath), row->value);
	return out;
}

QHash<QString, QString> ValueModel::allTexts() const
{
	QHash<QString, QString> out;
	if (impl_->shape || impl_->rereading || impl_->tree.roots.size() != 1 || !impl_->current())
		return out;
	std::size_t budget = shapeRowLimit;
	impl_->collectTexts(impl_->tree.roots.front()->handle, {}, out, budget);
	return out;
}

QVariantMap ValueModel::Defaults::map(int replaced) const
{
	QVariantList list;
	for (const auto& value : away)
		list.append(QVariantMap{{QStringLiteral("path"), value.path}, {QStringLiteral("value"), value.value},
		                        {QStringLiteral("unit"), value.unit}, {QStringLiteral("defaultWords"), value.defaultWords}});
	return {{QStringLiteral("declared"), declared}, {QStringLiteral("differing"), int(away.size())},
	        {QStringLiteral("known"), known}, {QStringLiteral("away"), list}, {QStringLiteral("replaced"), replaced}};
}

ValueModel::Defaults ValueModel::defaultsUnder(const QString& row) const
{
	Defaults out;
	out.known = !impl_->shape && !impl_->rereading && impl_->tree.roots.size() == 1 && impl_->current();
	for (const auto& value : impl_->defaultsDeclared()) {
		if (!row.isEmpty() && value.path != row && !value.path.startsWith(row + QLatin1Char('.')) &&
		    !value.path.startsWith(row + QLatin1Char('[')))
			continue;
		++out.declared;
		if (!out.known)
			continue;
		const auto held = impl_->scalarAt(std::string_view(value.key.constData(), std::size_t(value.key.size())));
		if (held && scalarNumberText(*held) != value.text)
			out.away.append({value.path, scalarNumberText(*held), value.text, scalarText(*held), value.unit, value.words});
	}
	return out;
}

void ValueModel::noteUpdate()
{
	impl_->previous = shownTexts();
	impl_->updatePending = true;
}

void ValueModel::dropUpdate()
{
	if (std::exchange(impl_->updatePending, false))
		impl_->previous.clear();
}

QModelIndex ValueModel::index(int row, int column, const QModelIndex& parent) const
{
	const auto* children = impl_->tree.children(this, parent);
	if (row < 0 || column != 0 || !children || static_cast<std::size_t>(row) >= children->size())
		return {};
	return createIndex(row, column, (*children)[static_cast<std::size_t>(row)]->token);
}

QModelIndex ValueModel::parent(const QModelIndex& index) const
{
	const auto* row = impl_->tree.at(this, index);
	return row && row->parent ? createIndex(row->parent->row, 0, row->parent->token)
	                          : QModelIndex{};
}

int ValueModel::rowCount(const QModelIndex& parent) const
{
	const auto* children = impl_->tree.children(this, parent);
	return children ? static_cast<int>(children->size()) : 0;
}

int ValueModel::columnCount(const QModelIndex& parent) const
{
	return !parent.isValid() || impl_->tree.at(this, parent) ? 1 : 0;
}

QVariant ValueModel::data(const QModelIndex& index, int role) const
{
	const auto* row = impl_->tree.at(this, index);
	if (!row || !impl_->current())
		return {};
	const auto hints = impl_->presentation.hints(impl_->fingerprint, impl_->category,
	                                             impl_->endpointId, impl_->role, row->valuePath);
	switch (role) {
		case Qt::DisplayRole:
		case NameRole:
			return hints.displayName(row->name);
		case DetailRole:
			return hints.displayDetail(row->name, row->detail);
		case ValueRole:
			// "–" stands for no value, never with a unit after it; a unit the
			// device declares stands in its own slot (UnitRole), so the
			// value is bare and a presentation file's unit gives way to it.
			return row->aggregate || (impl_->shape && row->value == Impl::dash()) || !impl_->limitsOf(*row).unit.isEmpty()
			           ? row->value
			           : hints.displayValue(row->value);
		case UnitRole:
			return row->aggregate && row->type == QStringLiteral("struct") ? QString{} : impl_->limitsOf(*row).unit;
		case LimitsHintRole:
			return value_limits::hint(impl_->limitsOf(*row));
		case RangeTextRole:
			return row->aggregate && row->type == QStringLiteral("struct")
			           ? QString{}
					   : value_limits::rangeShort(impl_->limitsOf(*row));
		case DefaultWordsRole:
			return impl_->limitsOf(*row).defaultWords;
		case BeyondRole:
			return int(impl_->beyondOf(*row));
		case BeyondWordsRole:
			return value_limits::beyondWords(impl_->limitsOf(*row), impl_->beyondOf(*row));
		case DefaultTextRole:
			return row->scalar ? impl_->limitsOf(*row).defaultText : QString{};
		case UpdatedRole:
			return impl_->updated(*row);
		case TypeRole:
		case TypeTextRole:
			// A grid row's type is its elements' (DT-1).
			if (row->grid && !row->children.empty())
				return data(createIndex(0, 0, row->children.front()->token), role);
			if (row->valueRange)
				return QString{};
			if (const auto* type = impl_->metadataCurrent() ? impl_->metadata.type(row->typeId) : nullptr)
				return type->label;
			return row->label.isEmpty() ? row->type : row->label;
		case AggregateRole:
			return row->aggregate;
		case ChildCountRole:
			return row->totalChildren;
		case ItemCountRole:
			return row->elements;
		case LoadedCountRole:
			return static_cast<int>(row->children.size());
		case EditableRole:
			return impl_->editable(*row);
		case UnsentRole:
			return impl_->unsent(*row);
		case UnsentCountRole:
			return impl_->unsentCount(*row);
		case PathRole:
			return Impl::pathKey(row->valuePath) + (row->valueRange ? row->name : QString{});
		case SummaryKindRole:
			return impl_->summaryKind(*row);
		case SummaryPartsRole:
			return impl_->summaryParts(*row);
		case RoundedRole: {
			const auto drawn = row->aggregate ? QString{} : impl_->rounded(*row);
			return drawn.isEmpty() || !impl_->limitsOf(*row).unit.isEmpty() ? drawn : hints.displayValue(drawn);
		}
		case SummaryRoundedRole: {
			// Of a branch with something typed in it the whole is shown.
			if (!row->aggregate || impl_->typedHere() || impl_->unsent(*row))
				return QStringList{};
			const auto drawn = impl_->summaryParts(*row, true);
			return drawn == impl_->summaryParts(*row) ? QStringList{} : drawn;
		}
		case StaleRole:
			return impl_->staleRow(*row);
		case StaleNoteRole:
			return impl_->staleRow(*row) ? impl_->staleNote : QString{};
		case GridRole:
			return row->grid;
		case GridParentRole:
			return row->aggregate && row->scalars && !row->grid && (row->valueRange || row->elements <= gridRangeSpan);
		case GridCellsRole: {
			QVariantList cells;
			if (!row->grid)
				return cells;
			cells.reserve(static_cast<qsizetype>(row->children.size()));
			for (const auto& child : row->children) {
				const auto at = createIndex(child->row, 0, child->token);
				cells.append(QVariantMap{{QStringLiteral("name"), child->name},
				                         {QStringLiteral("value"), data(at, ValueRole)},
				                         {QStringLiteral("rounded"), data(at, RoundedRole)},
				                         {QStringLiteral("editorText"), data(at, EditorTextRole)},
				                         {QStringLiteral("canonicalText"), data(at, CanonicalTextRole)},
				                         {QStringLiteral("editable"), data(at, EditableRole)},
				                         {QStringLiteral("unsent"), data(at, UnsentRole)},
				                         {QStringLiteral("stale"), data(at, StaleRole)},
				                         {QStringLiteral("updated"), data(at, UpdatedRole)},
				                         {QStringLiteral("beyond"), data(at, BeyondRole)},
				                         {QStringLiteral("beyondWords"), data(at, BeyondWordsRole)},
				                         {QStringLiteral("unit"), data(at, UnitRole)},
				                         {QStringLiteral("limitsHint"), data(at, LimitsHintRole)},
				                         {QStringLiteral("defaultText"), data(at, DefaultTextRole)},
				                         {QStringLiteral("editorKind"), data(at, EditorKindRole)},
				                         {QStringLiteral("editorChoices"), data(at, EditorChoicesRole)},
				                         {QStringLiteral("typeText"), data(at, TypeTextRole)},
				                         {QStringLiteral("takes"), data(at, TakesRole)},
				                         {QStringLiteral("note"), data(at, NoteRole)},
				                         {QStringLiteral("deviceText"), data(at, DeviceTextRole)},
				                         {QStringLiteral("path"), data(at, PathRole)}});
			}
			return cells;
		}
		case KindRole:
			// The kind's glyph (the Device tree design): a struct, an array (a
			// range of one too), or a value.
			return row->aggregate ? (row->type == QStringLiteral("struct") ? QStringLiteral("struct") : QStringLiteral("array"))
			                      : QStringLiteral("value");
		case NoteRole:
			return row->scalar ? impl_->notes.value(Impl::pathKey(row->valuePath)) : QString{};
		case TakesRole: {
			if (!row->scalar)
				return QString{};
			QStringList names;
			if (const auto* type = row->enumeration && impl_->metadataCurrent() ? impl_->metadata.type(row->typeId) : nullptr)
				for (const auto& choice : type->choices) {
					const auto label = choice.toMap().value(QStringLiteral("label")).toString();
					const auto open = label.lastIndexOf(QStringLiteral(" ("));
					names << (open > 0 ? label.left(open) : label);
				}
			return value_words::takes(int(row->code), row->enumeration, names);
		}
		case EditorTextRole:
			return row->editorText;
		case CanonicalTextRole:
			return row->canonicalText;
		case DeviceTextRole:
			return row->deviceText;
		case EditorKindRole:
			return row->editorKind == QStringLiteral("enum") &&
			               (!impl_->metadataCurrent() || !impl_->metadata.type(row->typeId))
			           ? QStringLiteral("text") : row->editorKind;
		case EditorChoicesRole:
			if (row->editorKind == QStringLiteral("bool")) return detail::booleanEditorChoices();
			if (const auto* type = impl_->metadataCurrent() ? impl_->metadata.type(row->typeId) : nullptr)
				return type->choices;
			return QVariantList{};
		case EditorChoicesTruncatedRole:
			if (const auto* type = impl_->metadataCurrent() ? impl_->metadata.type(row->typeId) : nullptr)
				return type->truncated;
			return false;
		default:
			return {};
	}
}

QHash<int, QByteArray> ValueModel::roleNames() const
{
	return {{Qt::DisplayRole, "display"},
	        {NameRole, "name"},
	        {DetailRole, "detail"},
	        {ValueRole, "value"},
	        {TypeRole, "type"},
	        {AggregateRole, "isAggregate"},
	        {ChildCountRole, "childCount"},
	        {ItemCountRole, "itemCount"},
	        {UnsentCountRole, "unsentCount"},
	        {LoadedCountRole, "loadedCount"},
	        {EditableRole, "editable"},
	        {EditorTextRole, "editorText"},
	        {EditorKindRole, "editorKind"},
	        {EditorChoicesRole, "editorChoices"},
	        {EditorChoicesTruncatedRole, "editorChoicesTruncated"},
	        {CanonicalTextRole, "canonicalText"},
	        {TypeTextRole, "typeText"},
	        {TakesRole, "takes"},
	        {UnsentRole, "unsent"},
	        {StaleRole, "stale"},
	        {StaleNoteRole, "staleNote"},
	        {PathRole, "path"},
	        {SummaryPartsRole, "summaryParts"},
	        {SummaryKindRole, "summaryKind"},
	        {RoundedRole, "rounded"},
	        {SummaryRoundedRole, "summaryRounded"},
	        {UpdatedRole, "updated"},
	        {KindRole, "kind"},
	        {NoteRole, "note"},
	        {UnitRole, "unit"},
	        {LimitsHintRole, "limitsHint"},
	        {DefaultWordsRole, "defaultWords"},
	        {BeyondRole, "beyond"},
	        {BeyondWordsRole, "beyondWords"},
	        {DefaultTextRole, "defaultText"},
	        {GridRole, "grid"},
	        {GridCellsRole, "gridCells"},
	        {GridParentRole, "gridParent"},
	        {RangeTextRole, "rangeText"},
	        {DeviceTextRole, "deviceText"}};
}

void ValueModel::announceGrids()
{
	if (changing())
		return;
	QVector<QModelIndex> grids;
	for (const auto* row : std::as_const(impl_->tree.rows))
		if (row->grid)
			grids.append(createIndex(row->row, 0, row->token));
	const QPointer<ValueModel> alive(this);
	for (const auto& index : grids) {
		if (!alive)
			return;
		if (impl_->tree.at(this, index))
			Q_EMIT dataChanged(index, index, {GridCellsRole});
	}
}

QHash<QString, QString> ValueModel::unsentTexts() const
{
	QHash<QString, QString> out;
	if (!impl_->current() || impl_->shape)
		return out;
	for (const auto* row : std::as_const(impl_->tree.rows))
		if (row->scalar && impl_->unsentLeaf(*row))
			out.insert(Impl::pathKey(row->valuePath), row->editorText);
	return out;
}

void ValueModel::setNotes(const QHash<QString, QString>& notes)
{
	impl_->notes = notes;
	if (changing())
		return;
	QVector<QModelIndex> indices;
	for (const auto* row : std::as_const(impl_->tree.rows))
		if (row->scalar)
			indices.append(createIndex(row->row, 0, row->token));
	const QPointer<ValueModel> alive(this);
	for (const auto& index : indices) {
		if (!alive)
			return;
		if (impl_->tree.at(this, index))
			Q_EMIT dataChanged(index, index, {NoteRole});
	}
	if (alive)
		announceGrids();
}

void ValueModel::clearNote(const QModelIndex& index)
{
	const auto* row = impl_->tree.at(this, index);
	if (!row || !impl_->notes.remove(Impl::pathKey(row->valuePath)) || changing())
		return;
	Q_EMIT dataChanged(index, index, {NoteRole});
	if (row->parent && row->parent->grid) {
		const auto grid = createIndex(row->parent->row, 0, row->parent->token);
		Q_EMIT dataChanged(grid, grid, {GridCellsRole});
	}
}

bool ValueModel::hasNotes() const noexcept
{
	return !impl_->notes.isEmpty();
}

void ValueModel::setWaiting(const QSet<QString>& paths)
{
	if (impl_->waiting == paths)
		return;
	impl_->waiting = paths;
	if (changing())
		return;
	QVector<QModelIndex> indices;
	for (const auto* row : std::as_const(impl_->tree.rows))
		indices.append(createIndex(row->row, 0, row->token));
	const QPointer<ValueModel> alive(this);
	for (const auto& index : indices) {
		if (!alive)
			return;
		if (impl_->tree.at(this, index))
			Q_EMIT dataChanged(index, index, {UnsentRole, UnsentCountRole, StaleRole, StaleNoteRole});
	}
	if (alive)
		announceGrids();
}

void ValueModel::setRereading()
{
	impl_->rereading = !impl_->shape && !impl_->tree.roots.empty();
}

bool ValueModel::putText(const QModelIndex& index, const QString& text)
{
	auto* row = impl_->tree.at(this, index);
	if (!impl_->rereading || changing() || !row || !row->scalar)
		return false;
	const auto number = detail::canonicalText(row->code, text);
	if (!number)
		return false;
	if (*number == row->editorText)
		return true;
	row->editorText = row->canonicalText = row->value = *number;
	// An enum's with its name, as it will be read.
	if (row->enumeration) {
		row->value += QStringLiteral(" (unknown)");
		if (const auto* type = impl_->metadataCurrent() ? impl_->metadata.type(row->typeId) : nullptr)
			for (const auto& choice : type->choices)
				if (const auto one = choice.toMap(); one.value(QStringLiteral("text")).toString() == *number)
					row->value = one.value(QStringLiteral("label")).toString();
	}
	tellText(index);
	return true;
}

QHash<QString, QString> ValueModel::texts() const
{
	QHash<QString, QString> out;
	// A structure-only state holds no editor's texts.
	if (!impl_->current() || impl_->shape)
		return out;
	for (const auto* row : std::as_const(impl_->tree.rows))
		if (row->scalar)
			out.insert(Impl::pathKey(row->valuePath), row->editorText);
	return out;
}

void ValueModel::setBaseline(const QHash<QString, QString>& sent)
{
	impl_->baseline = sent;
	if (changing())
		return;
	QVector<QModelIndex> indices;
	for (const auto* row : std::as_const(impl_->tree.rows))
		if (row->scalar || row->aggregate)
			indices.append(createIndex(row->row, 0, row->token));
	const QPointer<ValueModel> alive(this);
	for (const auto& index : indices) {
		if (!alive)
			return;
		if (impl_->tree.at(this, index))
			Q_EMIT dataChanged(index, index, {UnsentRole, UnsentCountRole, SummaryPartsRole});
	}
	if (alive)
		announceGrids();
}

void ValueModel::clearBaseline()
{
	impl_->baseline.clear();
}

bool ValueModel::hasBaseline() const noexcept
{
	return !impl_->baseline.isEmpty();
}

QString ValueModel::baselineLine() const
{
	QStringList parts;
	const auto* roots = impl_->tree.children(this, {});
	const std::vector<std::unique_ptr<Row>>* top = roots;
	// A struct's members, not its root row.
	if (roots && roots->size() == 1 && (*roots)[0]->aggregate)
		top = &(*roots)[0]->children;
	if (!top)
		return {};
	for (const auto& row : *top) {
		const auto found = impl_->baseline.constFind(Impl::pathKey(row->valuePath));
		if (found == impl_->baseline.cend())
			continue;
		parts << (row->valuePath.isEmpty() ? *found : row->name + QLatin1Char('=') + *found);
		if (parts.size() == 4)
			break;
	}
	return parts.join(QLatin1Char(' '));
}

QString ValueModel::callLine(const QHash<QString, QString>& texts, bool bare)
{
	// The root's own rows, loaded as a table shows them at once.
	if (impl_->tree.roots.size() == 1 && !changing()) {
		const auto root = createIndex(0, 0, impl_->tree.roots.front()->token);
		if (canFetchMore(root))
			fetchMore(root);
	}
	const auto* roots = impl_->tree.children(this, {});
	const std::vector<std::unique_ptr<Row>>* top = roots;
	// A struct's members, not its root row.
	if (roots && roots->size() == 1 && (*roots)[0]->aggregate && (*roots)[0]->type == QStringLiteral("struct"))
		top = &(*roots)[0]->children;
	if (!top || top->empty())
		return {};
	QStringList parts;
	for (const auto& row : *top) {
		if (row->aggregate) {
			parts << (row->type == QStringLiteral("struct") ? QStringLiteral("{…}") : QStringLiteral("[…]"));
			continue;
		}
		const auto found = texts.constFind(Impl::pathKey(row->valuePath));
		parts << (found == texts.cend() || found->isEmpty() ? QStringLiteral("–") : *found);
	}
	if (bare && parts.size() == 1)
		return parts.front();
	return QLatin1Char('(') + parts.join(QStringLiteral(", ")) + QLatin1Char(')');
}

int ValueModel::unsentCount() const
{
	if (!impl_->current())
		return 0;
	// Values, never the branches that hold them: one edit of an array's
	// element is one change, not one for each row above it.
	int count = 0;
	for (const auto* row : std::as_const(impl_->tree.rows))
		count += impl_->unsentLeaf(*row) ? 1 : 0;
	return count;
}

void ValueModel::setStale(bool stale, const QString& note)
{
	if (impl_->stale == stale && impl_->staleNote == note)
		return;
	impl_->stale = stale;
	impl_->staleNote = note;
	Q_EMIT staleChanged();
	if (changing())
		return;
	QVector<QModelIndex> indices;
	for (const auto* row : std::as_const(impl_->tree.rows))
		indices.append(createIndex(row->row, 0, row->token));
	const QPointer<ValueModel> alive(this);
	for (const auto& index : indices) {
		if (!alive)
			return;
		if (impl_->tree.at(this, index))
			Q_EMIT dataChanged(index, index, {StaleRole, StaleNoteRole});
	}
	if (alive)
		announceGrids();
}

bool ValueModel::stale() const noexcept
{
	return impl_->stale;
}

QString ValueModel::staleNote() const
{
	return impl_->staleNote;
}

QModelIndex ValueModel::contentRoot() const
{
	if (impl_->tree.roots.size() != 1 || !impl_->tree.roots.front()->aggregate || !impl_->current())
		return {};
	return createIndex(0, 0, impl_->tree.roots.front()->token);
}

QString ValueModel::pathOf(const QModelIndex& index) const
{
	const auto* row = impl_->tree.at(this, index);
	return row ? Impl::pathKey(row->valuePath) + (row->valueRange ? row->name : QString{}) : QString{};
}

bool ValueModel::sectioned() const
{
	if (impl_->shape)
		return impl_->shapeSection != Section::Value;
	if (impl_->sectionOverride)
		return *impl_->sectionOverride != Section::Value;
	return impl_->inspector.requestEditor() || impl_->inspector.response;
}

void ValueModel::setSection(std::optional<Section> section)
{
	impl_->sectionOverride = section;
}

void ValueModel::setTyped(bool typed) noexcept
{
	impl_->typed = typed;
}

int ValueModel::deepest() const noexcept
{
	return impl_->deepestDepth;
}

QModelIndex ValueModel::indexOfPath(const QString& path)
{
	if (impl_->tree.roots.empty() || !impl_->current())
		return {};
	auto* row = impl_->tree.roots.front().get();
	static const QRegularExpression step(QStringLiteral("([^.\\[\\]]+)|(\\[[^\\]]+\\])"));
	auto steps = step.globalMatch(path);
	while (steps.hasNext()) {
		const auto found = steps.next();
		const auto name = found.captured(found.capturedLength(1) > 0 ? 1 : 2);
		Row* match = nullptr;
		// An element lies under its ranges and its grid row (DT-1): each
		// range, or grid row, that holds its index, fetched on the way.
		const auto holdsRanges = [](const Row& at) {
			return at.aggregate && at.type == QStringLiteral("array") && !at.grid &&
			       (at.valueRange ? at.scalars : (at.scalars || at.elements > rangeSpan));
		};
		if (name.startsWith(QLatin1Char('[')) && !name.contains(QChar(0x2026)) && holdsRanges(*row)) {
			bool whole = false;
			const auto index = name.mid(1, name.size() - 2).toUInt(&whole);
			const auto base = row->valueRange ? row->rangeFirst : 0u;
			if (!whole || index < base || index >= base + row->elements)
				return {};
			while (holdsRanges(*row)) {
				Row* holder = nullptr;
				for (;;) {
					for (const auto& child : row->children)
						if (child->valueRange && index >= child->rangeFirst && index < child->rangeFirst + child->rangeCount) {
							holder = child.get();
							break;
						}
					if (holder)
						break;
					const auto here = createIndex(row->row, 0, row->token);
					const auto before = row->children.size();
					if (!canFetchMore(here))
						return {};
					fetchMore(here);
					if (row->children.size() == before)
						return {};
				}
				row = holder;
			}
		}
		for (;;) {
			for (const auto& child : row->children)
				if (child->name == name) {
					match = child.get();
					break;
				}
			if (match)
				break;
			const auto here = createIndex(row->row, 0, row->token);
			const auto before = row->children.size();
			if (!canFetchMore(here))
				break;
			fetchMore(here);
			if (row->children.size() == before)
				break;
		}
		if (!match)
			return {};
		row = match;
	}
	return createIndex(row->row, 0, row->token);
}

bool ValueModel::isGrid(const QModelIndex& index) const
{
	const auto* row = impl_->tree.at(this, index);
	return row && row->grid;
}

void ValueModel::setEditOffer(bool offered)
{
	if (impl_->offer == offered)
		return;
	impl_->offer = offered;
	// While the rows change a reset follows, and data() reads the offer then.
	if (changing())
		return;
	QVector<QModelIndex> indices;
	for (const auto* row : std::as_const(impl_->tree.rows))
		if (!row->aggregate)
			indices.append(createIndex(row->row, 0, row->token));
	const QPointer<ValueModel> alive(this);
	for (const auto& index : indices) {
		if (!alive)
			return;
		if (impl_->tree.at(this, index))
			Q_EMIT dataChanged(index, index, {EditableRole});
	}
	if (alive)
		announceGrids();
}

bool ValueModel::editOffer() const noexcept
{
	return impl_->offer;
}

ins::NodeResult ValueModel::node(const QModelIndex& index) const
{
	const auto* row = impl_->tree.at(this, index);
	if (!row || !impl_->current() || impl_->shape)
		return {ins::ModelStatus::Stale, {}};
	const auto checked = impl_->inspector.info(row->handle);
	return checked ? ins::NodeResult{ins::ModelStatus::Ok, row->handle}
	               : ins::NodeResult{checked.status, {}};
}

void ValueModel::updateScalar(const QModelIndex& index)
{
	if (changing() || !impl_->current() || impl_->shape)
		return;
	const ChangeGuard guard{impl_->tree.changing};
	auto* row = impl_->tree.at(this, index);
	if (!row || row->aggregate)
		return;
	const auto scalar = impl_->inspector.scalar(row->handle);
	if (!scalar)
		return;
	row->value = scalarText(scalar.value);
	row->editorText = scalarNumberText(scalar.value);
	row->canonicalText = row->editorText;
	tellText(index);
}

void ValueModel::tellText(const QModelIndex& index)
{
	const auto* row = impl_->tree.at(this, index);
	// The range is the new value's too: "Below the device's range" is not said
	// under a value that no longer is.
	Q_EMIT dataChanged(index, index, {ValueRole, RoundedRole, EditorTextRole, CanonicalTextRole, UnsentRole, BeyondRole, BeyondWordsRole});
	// A folded branch shows what is under it: its summary and its mark.
	const QPointer<ValueModel> alive(this);
	for (const auto* up = row->parent; up && alive; up = up->parent) {
		const auto ancestor = createIndex(up->row, 0, up->token);
		Q_EMIT dataChanged(ancestor, ancestor, up->grid ? QList<int>{UnsentRole, UnsentCountRole, SummaryPartsRole, GridCellsRole}
		                                                : QList<int>{UnsentRole, UnsentCountRole, SummaryPartsRole});
	}
}

bool ValueModel::canFetchMore(const QModelIndex& parent) const
{
	const auto* row = impl_->tree.at(this, parent);
	return row && impl_->current() && !impl_->rereading && row->aggregate && row->children.size() < row->totalChildren;
}

void ValueModel::fetchMore(const QModelIndex& parent)
{
	if (changing())
		return;
	const ChangeGuard guard{impl_->tree.changing};
	auto* row = impl_->tree.at(this, parent);
	if (!row || !canFetchMore(parent))
		return;
	const auto first = row->children.size();
	const auto last = std::min<std::size_t>(row->totalChildren, first + fetchBatch);
	std::vector<std::unique_ptr<Row>> pending;
	pending.reserve(last - first);
	// An array of scalars (DT-1): ranges of 1024 when it is longer, grid rows
	// of eight elements with their elements' rows otherwise and in each range.
	if (row->aggregate && row->scalars && !row->grid && row->type == QStringLiteral("array")) {
		const bool ranges = !row->valueRange && row->elements > gridRangeSpan;
		const auto base = row->valueRange ? row->rangeFirst : 0u;
		for (auto at = first; at < last; ++at) {
			auto made = std::make_unique<Row>();
			made->handle = row->handle;
			made->typeId = row->typeId;
			made->aggregate = true;
			made->valueRange = true;
			made->type = QStringLiteral("array");
			made->valuePath = row->valuePath;
			if (ranges) {
				made->scalars = true;
				made->rangeFirst = static_cast<std::uint32_t>(at * gridRangeSpan);
				made->rangeCount = (std::min)(gridRangeSpan, row->elements - made->rangeFirst);
				made->elements = made->rangeCount;
				made->totalChildren = childRows(made->rangeCount, true, true, false);
				made->name = QStringLiteral("[%1…%2]").arg(made->rangeFirst).arg(made->rangeFirst + made->rangeCount - 1);
			} else {
				made->grid = true;
				made->rangeFirst = base + static_cast<std::uint32_t>(at * gridSpan);
				made->rangeCount = (std::min)(gridSpan, base + row->elements - made->rangeFirst);
				made->elements = made->totalChildren = made->rangeCount;
				made->name = gridName(made->rangeFirst, made->rangeCount);
			}
			made->detail = made->name;
			pending.push_back(std::move(made));
		}
		if (pending.empty() || impl_->tree.nextToken == 0)
			return;
		beginInsertRows(parent, static_cast<int>(first), static_cast<int>(last - 1));
		for (auto& child : pending) {
			auto* held = impl_->tree.append(std::move(child), row);
			// A grid row comes with its elements' rows: its cells are theirs.
			for (std::uint32_t k = 0; held && held->grid && k < held->rangeCount; ++k) {
				const auto handle = impl_->inspector.child(held->handle, held->rangeFirst + k);
				if (!handle)
					break;
				auto element = valueRow(impl_->inspector, handle.value);
				if (!element)
					break;
				element->valuePath = held->valuePath;
				element->valuePath.append(QVariant::fromValue(held->rangeFirst + k));
				impl_->tree.append(std::move(element), held);
			}
		}
		endInsertRows();
		Q_EMIT dataChanged(parent, parent, {LoadedCountRole});
		return;
	}
	// A long array's children are its ranges; nothing is read from the
	// device's values until a range is opened.
	if (row->aggregate && !row->valueRange && row->type == QStringLiteral("array") && row->elements > 128) {
		for (auto at = first; at < last; ++at) {
			auto range = std::make_unique<Row>();
			range->handle = row->handle;
			range->typeId = row->typeId;
			range->aggregate = true;
			range->valueRange = true;
			range->type = QStringLiteral("array");
			range->rangeFirst = static_cast<std::uint32_t>(at * 128);
			range->rangeCount = (std::min)(std::uint32_t{128}, row->elements - range->rangeFirst);
			range->totalChildren = range->elements = range->rangeCount;
			range->name = QStringLiteral("[%1…%2]").arg(range->rangeFirst).arg(range->rangeFirst + range->rangeCount - 1);
			range->valuePath = row->valuePath;
			range->detail = range->name;
			pending.push_back(std::move(range));
		}
		if (pending.empty() || impl_->tree.nextToken == 0)
			return;
		beginInsertRows(parent, static_cast<int>(first), static_cast<int>(last - 1));
		for (auto& child : pending)
			impl_->tree.append(std::move(child), row);
		endInsertRows();
		Q_EMIT dataChanged(parent, parent, {LoadedCountRole});
		return;
	}
	for (auto at = first; at < last; ++at) {
		const auto handle = impl_->inspector.child(row->handle, static_cast<std::uint32_t>(at + (row->valueRange ? row->rangeFirst : 0)));
		if (!handle)
			return;
		auto child = valueRow(impl_->inspector, handle.value);
		if (!child)
			return;
		child->valuePath = row->valuePath;
		const auto info = impl_->inspector.info(handle.value);
		if (!info)
			return;
		child->valuePath.append(info.value.arrayElement ? QVariant::fromValue(info.value.index)
		                                                : QVariant(text(info.value.name)));
		pending.push_back(std::move(child));
	}
	if (pending.empty() || impl_->tree.nextToken == 0 ||
	    pending.size() - 1 > std::numeric_limits<quintptr>::max() - impl_->tree.nextToken)
		return;
	beginInsertRows(parent, static_cast<int>(first), static_cast<int>(last - 1));
	for (auto& child : pending)
		impl_->tree.append(std::move(child), row);
	endInsertRows();
	Q_EMIT dataChanged(parent, parent, {LoadedCountRole});
}

bool ValueModel::hasChildren(const QModelIndex& parent) const
{
	if (!parent.isValid())
		return !impl_->tree.roots.empty();
	const auto* row = impl_->tree.at(this, parent);
	return row && (!row->children.empty() ||
	               (row->aggregate && row->totalChildren != 0 && impl_->current()));
}

} // namespace telemetry::ux
