/*
 * @file ModbusMapRows.cpp
 * @brief A device's Modbus map joined to its descriptor: the rows and their words.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "ModbusMapRows.hpp"
#include "PathGrammar.hpp"
#include "SchemaText.hpp"
#include "ValueLimitsWords.hpp"
#include <QtCore/QCoreApplication>
#include <QtCore/QHash>
#include <QtCore/QLocale>
#include <algorithm>
#include <memory>
#include <string>
#include <vector>

namespace telemetry::ux::modbus_rows {
namespace wire = protocol::modbus_map;
namespace rt = telemetry::runtime;

namespace {
QString tr(const char* source, int n = -1)
{
	return QCoreApplication::translate("ModbusMap", source, nullptr, n);
}

// The most one Modbus request reads: 125 registers (FC 03/04), 2000 bits (FC 01/02).
constexpr std::uint32_t requestRegisters = 125;
constexpr std::uint32_t requestBits = 2000;

QString endpointPath(const rt::RuntimeSchema& schema, const rt::RuntimeEndpoint& endpoint)
{
	std::string out(256, '\0');
	auto size = schema.endpointPath(endpoint, out);
	if (size > out.size()) {
		out.resize(size);
		size = schema.endpointPath(endpoint, out);
	}
	out.resize(size);
	return QString::fromStdString(out);
}

QString scaleText(double scale)
{
	return QString::number(scale, 'g', QLocale::FloatingPointShortest);
}

// The value an entry serves inside its Field: the member path below the
// Field, its last segment and its type, found by the entry's byte offset in
// the Field's canonical wire value.
struct Leaf {
	QString suffix, name;
	const rt::RuntimeType* type = nullptr;
};

Leaf leafAt(const rt::RuntimeSchema& schema, const rt::RuntimeEndpoint& endpoint, std::uint32_t offset)
{
	Leaf leaf;
	leaf.type = schema.type(endpoint.typeId);
	leaf.name = schema_text::text(endpoint.name);
	for (int depth = 0; leaf.type && depth < 64; ++depth) {
		if (leaf.type->kind == TypeKind::Struct) {
			const rt::RuntimeType* inside = nullptr;
			for (const auto& member : schema.members(leaf.type->id)) {
				const auto* type = schema.type(member.typeId);
				if (type && offset >= member.wireOffset && offset - member.wireOffset < type->wireBytes) {
					const auto name = schema_text::text(member.name);
					leaf.suffix += QLatin1Char('.') + path_grammar::escaped(name);
					leaf.name = name;
					offset -= member.wireOffset;
					inside = type;
					break;
				}
			}
			if (!inside)
				break;
			leaf.type = inside;
		} else if (leaf.type->kind == TypeKind::Array) {
			const auto* element = schema.type(leaf.type->relatedTypeId);
			if (!element || element->wireBytes == 0)
				break;
			const auto index = offset / element->wireBytes;
			leaf.name = QStringLiteral("[%1]").arg(index);
			leaf.suffix += leaf.name;
			offset -= index * element->wireBytes;
			leaf.type = element;
		} else {
			break;
		}
	}
	return leaf;
}

QString codesOf(wire::Table table, bool writable, std::uint8_t registers)
{
	switch (table) {
		case wire::Table::Coil:
			return writable ? QStringLiteral("01/05/15") : QStringLiteral("01");
		case wire::Table::DiscreteInput:
			return QStringLiteral("02");
		case wire::Table::Input:
			return QStringLiteral("04");
		case wire::Table::Holding:
			if (!writable)
				return QStringLiteral("03");
			return registers == 1 ? QStringLiteral("03/06/16") : QStringLiteral("03/16");
	}
	return {};
}

bool bitTable(wire::Table table)
{
	return table == wire::Table::Coil || table == wire::Table::DiscreteInput;
}
} // namespace

Map read(const rt::RuntimeSchema& schema, std::span<const std::byte> bytes)
{
	Map map;
	if (const auto problem = wire::parse(bytes, map.header); problem != wire::Problem::None) {
		const auto words = wire::words(problem);
		map.problem = QString::fromLatin1(words.data(), qsizetype(words.size()));
		return map;
	}
	if (!schema.valid()) {
		map.problem = tr("there is no descriptor to read it with");
		return map;
	}
	if (map.header.fingerprint != schema.fingerprint()) {
		map.problem = tr("it was made for another descriptor");
		return map;
	}
	QHash<std::uint32_t, const rt::RuntimeEndpoint*> fields;
	for (const auto& endpoint : schema.endpoints(descriptor::Category::Field))
		fields.insert(endpoint.id, &endpoint);
	QHash<std::uint32_t, QString> paths;
	// Every table a Field takes, with its span there: a Field past one request
	// is marked on each of its rows.
	QHash<quint64, std::uint32_t> spans;
	map.rows.reserve(qsizetype(map.header.entryCount));
	for (std::uint32_t i = 0; i < map.header.entryCount; ++i) {
		const auto entry = wire::entryAt(bytes, i);
		const auto found = fields.constFind(entry.packedId);
		if (found == fields.constEnd()) {
			map.problem = tr("it names Field 0x%1, which the descriptor lacks")
			                  .arg(entry.packedId, 8, 16, QLatin1Char('0'));
			map.rows.clear();
			return map;
		}
		const auto& endpoint = **found;
		auto path = paths.value(entry.packedId);
		if (path.isEmpty()) {
			path = endpointPath(schema, endpoint);
			paths.insert(entry.packedId, path);
		}
		Row row;
		row.table = entry.table;
		row.address = entry.address;
		row.modicon = entry.modicon();
		row.registers = entry.registers;
		row.writable = entry.writable();
		row.scale = entry.scale;
		row.scaled = !entry.bit() && (entry.scale != 1.0 || entry.servedCode != entry.scalarCode);
		row.origin = entry.origin;
		row.packedId = entry.packedId;
		row.byteOffset = entry.byteOffset;
		row.fieldPath = path;
		const auto leaf = leafAt(schema, endpoint, entry.byteOffset);
		row.path = path + leaf.suffix;
		row.name = leaf.name;
		row.type = leaf.type ? schema_text::typeText(schema, leaf.type->id) : QString{};
		if (entry.bit())
			row.served = tr("bit");
		else if (row.scaled)
			row.served = QStringLiteral("%1 × %2")
			                 .arg(schema_text::scalarText(static_cast<ScalarCode>(entry.servedCode)),
			                      scaleText(entry.scale));
		else
			row.served = schema_text::scalarText(static_cast<ScalarCode>(entry.scalarCode));
		const auto utf8 = row.path.toUtf8();
		const auto facts = value_limits::facts(schema, std::string_view(utf8.constData(), std::size_t(utf8.size())));
		row.unit = facts.unit;
		row.range = value_limits::rangeWords(facts);
		row.defaultWords = facts.defaultWords;
		spans[(quint64(entry.packedId) << 8) | quint64(entry.table)] += entry.span();
		map.rows.append(std::move(row));
	}
	for (auto& row : map.rows) {
		const auto span = spans.value((quint64(row.packedId) << 8) | quint64(row.table));
		row.wide = span > (bitTable(row.table) ? requestBits : requestRegisters);
	}
	return map;
}

Map read(const QByteArray& descriptor, std::span<const std::byte> bytes)
{
	const std::span<const std::byte> descriptorBytes{reinterpret_cast<const std::byte*>(descriptor.constData()),
	                                                 std::size_t(descriptor.size())};
	rt::RuntimeSchemaWorkspace sizing{{}, {}, {}, {}, {}};
	const auto required = rt::RuntimeSchema::parse(descriptorBytes, sizing);
	Map refused;
	if (!required && required.status != rt::Status::Capacity) {
		refused.problem = tr("its descriptor is not one this program reads");
		return refused;
	}
	std::vector<rt::RuntimeType> types(required.requirements.types);
	std::vector<rt::RuntimeMember> members(required.requirements.members);
	std::vector<rt::RuntimeEnumEntry> enums(required.requirements.enumEntries);
	std::vector<rt::RuntimeCatalog> catalogs(required.requirements.catalogs);
	std::vector<rt::RuntimeEndpoint> endpoints(required.requirements.endpoints);
	rt::RuntimeSchemaWorkspace workspace{types, members, enums, catalogs, endpoints};
	const auto parsed = rt::RuntimeSchema::parse(descriptorBytes, workspace);
	if (!parsed) {
		refused.problem = tr("its descriptor is not one this program reads");
		return refused;
	}
	// The rows copy what they need: nothing borrows the schema past here.
	return read(parsed.schema, bytes);
}

QVector<Row> under(const QVector<Row>& rows, const QString& scope)
{
	if (scope.isEmpty())
		return rows;
	QVector<Row> out;
	for (const auto& row : rows) {
		const bool inside = row.path == scope ||
		                    (row.path.startsWith(scope) &&
		                     (row.path.at(scope.size()) == QLatin1Char('.') ||
		                      row.path.at(scope.size()) == QLatin1Char('['))) ||
		                    (row.fieldPath.startsWith(scope) && row.fieldPath.size() > scope.size() &&
		                     row.fieldPath.at(scope.size()) == QLatin1Char('/'));
		if (inside)
			out.append(row);
	}
	return out;
}

QString tableWords(wire::Table table)
{
	switch (table) {
		case wire::Table::Coil:
			return tr("Coil");
		case wire::Table::DiscreteInput:
			return tr("Discrete input");
		case wire::Table::Input:
			return tr("Input register");
		case wire::Table::Holding:
			return tr("Holding register");
	}
	return {};
}

QString tableShort(wire::Table table)
{
	switch (table) {
		case wire::Table::Coil:
			return tr("Coil");
		case wire::Table::DiscreteInput:
			return tr("Discrete input");
		case wire::Table::Input:
			return tr("Input");
		case wire::Table::Holding:
			return tr("Holding");
	}
	return {};
}

QString functionCodes(const Row& row)
{
	return codesOf(row.table, row.writable, row.registers);
}

QString accessWords(const Row& row)
{
	return row.writable ? tr("read and write") : tr("read only");
}

QString originWords(std::uint8_t origin)
{
	switch (origin) {
		case 1:
			return tr("lock");
		case 2:
			return tr("pin");
		default:
			return tr("automatic");
	}
}

QString hexAddress(std::uint16_t address)
{
	return QStringLiteral("0x%1").arg(address, 4, 16, QLatin1Char('0'));
}

QString wordOrderWords(std::uint8_t wordOrder)
{
	return wordOrder == 1 ? tr("low word first") : tr("high word first");
}

QString line(const QVector<Row>& rows)
{
	if (rows.isEmpty())
		return {};
	if (rows.size() == 1) {
		const auto& row = rows.front();
		QStringList parts{tableShort(row.table) + QLatin1Char(' ') + hexAddress(row.address),
		                  QString::number(row.modicon), QStringLiteral("FC ") + functionCodes(row)};
		if (row.scaled && !row.unit.isEmpty())
			parts << row.served + QLatin1Char(' ') + row.unit;
		else
			parts << row.served;
		if (!row.range.isEmpty())
			parts << tr("range %1").arg(row.range);
		else if (!row.scaled && !row.unit.isEmpty())
			parts << row.unit;
		return parts.join(QStringLiteral(" · "));
	}
	// One summary per table, in the map's order.
	QStringList tables;
	for (const auto table : {wire::Table::Coil, wire::Table::DiscreteInput, wire::Table::Input, wire::Table::Holding}) {
		std::uint32_t first = 0x10000, last = 0, count = 0;
		QStringList codes;
		for (const auto& row : rows) {
			if (row.table != table)
				continue;
			const auto span = bitTable(table) ? 1u : std::uint32_t(row.registers);
			first = std::min<std::uint32_t>(first, row.address);
			last = std::max<std::uint32_t>(last, row.address + span - 1);
			count += span;
			for (const auto& code : functionCodes(row).split(QLatin1Char('/')))
				if (!codes.contains(code))
					codes << code;
		}
		if (count == 0)
			continue;
		std::sort(codes.begin(), codes.end());
		const std::uint32_t modiconBase = table == wire::Table::Coil            ? 1u
		                                  : table == wire::Table::DiscreteInput ? 10001u
		                                  : table == wire::Table::Input         ? 30001u
		                                                                        : 40001u;
		const auto counted = bitTable(table) ? tr("%n bits", int(count))
		                                     : tr("%n registers", int(count));
		tables << QStringList{tableShort(table) + QLatin1Char(' ') + hexAddress(std::uint16_t(first)) +
		                          QStringLiteral("–") + hexAddress(std::uint16_t(last)),
		                      QStringLiteral("%1–%2").arg(modiconBase + first).arg(modiconBase + last), counted,
		                      QStringLiteral("FC ") + codes.join(QLatin1Char('/'))}
		              .join(QStringLiteral(" · "));
	}
	return tables.join(QStringLiteral("; "));
}
} // namespace telemetry::ux::modbus_rows
