/*
 * @file ModbusMapRows.cpp
 * @brief A device's Modbus map joined to its descriptor: the rows and their words.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "ModbusMapRows.hpp"
#include <Telemetry/UX/PathGrammar.hpp>
#include <Telemetry/UX/SchemaText.hpp>
#include <Telemetry/UX/ValueLimitsWords.hpp>
#include <QtCore/QCoreApplication>
#include <QtCore/QHash>
#include <QtCore/QLocale>
#include <QtCore/QSet>
#include <algorithm>
#include <array>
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

Leaf leafAt(const rt::RuntimeSchema& schema, const rt::RuntimeEndpoint& endpoint, std::uint32_t offset,
            TypeId root)
{
	Leaf leaf;
	leaf.type = schema.type(root);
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

QString codesOf(wire::Table table, bool writable, std::uint8_t registers, wire::Part part, bool withRequest)
{
	// A call's request is written only with its number, in one FC 16; its
	// number alone (FC 06) only when it has no request.
	if (part == wire::Part::Request)
		return QStringLiteral("03/16");
	if (part == wire::Part::Call)
		return withRequest ? QStringLiteral("03/16") : QStringLiteral("03/06/16");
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
	// Endpoints by category and packed id: a Command and a Field may share an id.
	const auto keyOf = [](wire::Category category, std::uint32_t id) {
		return (quint64(category) << 32) | quint64(id);
	};
	QHash<quint64, const rt::RuntimeEndpoint*> endpoints;
	for (const auto category : {descriptor::Category::Field, descriptor::Category::Command,
	                            descriptor::Category::Service})
		for (const auto& endpoint : schema.endpoints(category))
			endpoints.insert(keyOf(static_cast<wire::Category>(category), endpoint.id), &endpoint);
	QHash<quint64, QString> paths;
	// The calls that have a request: their numbers are written with it.
	QSet<quint64> requests;
	for (std::uint32_t i = 0; i < map.header.entryCount; ++i)
		if (const auto entry = wire::entryAt(bytes, i); entry.part == wire::Part::Request)
			requests.insert(keyOf(entry.category, entry.packedId));
	// Every table an endpoint takes, with its span there: a Field past one
	// request is marked on each of its rows.
	QHash<quint64, std::uint32_t> spans;
	map.rows.reserve(qsizetype(map.header.entryCount));
	for (std::uint32_t i = 0; i < map.header.entryCount; ++i) {
		const auto entry = wire::entryAt(bytes, i);
		const auto key = keyOf(entry.category, entry.packedId);
		const auto found = endpoints.constFind(key);
		if (found == endpoints.constEnd()) {
			const auto kind = entry.category == wire::Category::Command   ? tr("Command")
			                  : entry.category == wire::Category::Service ? tr("Service")
			                                                              : tr("Field");
			map.problem = tr("it names %1 0x%2, which the descriptor lacks")
			                  .arg(kind)
			                  .arg(entry.packedId, 8, 16, QLatin1Char('0'));
			map.rows.clear();
			return map;
		}
		const auto& endpoint = **found;
		auto path = paths.value(key);
		if (path.isEmpty()) {
			path = endpointPath(schema, endpoint);
			paths.insert(key, path);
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
		row.category = entry.category;
		row.part = entry.part;
		row.withRequest = requests.contains(key);
		row.fieldPath = path;
		value_limits::Facts limits;
		switch (entry.part) {
			case wire::Part::Value:
			case wire::Part::Request: {
				// A request's members are the call's own path's: "control/Move.speed".
				const auto leaf = leafAt(schema, endpoint, entry.byteOffset, endpoint.typeId);
				row.path = path + (entry.part == wire::Part::Request ? QStringLiteral("#request") : QString{}) +
				           leaf.suffix;
				row.name = leaf.name;
				row.type = leaf.type ? schema_text::typeText(schema, leaf.type->id) : QString{};
				const auto utf8 = (path + leaf.suffix).toUtf8();
				limits = value_limits::facts(schema, std::string_view(utf8.constData(), std::size_t(utf8.size())));
				if (entry.part == wire::Part::Request)
					row.note = tr("written with a new call number in one FC 16, neither alone");
				break;
			}
			case wire::Part::Response: {
				const auto leaf = leafAt(schema, endpoint, entry.byteOffset, endpoint.responseTypeId);
				row.path = path + QStringLiteral("#response") + leaf.suffix;
				row.name = leaf.name;
				row.type = leaf.type ? schema_text::typeText(schema, leaf.type->id) : QString{};
				row.note = tr("the answer to the last call");
				// No path names an answer: its unit and range, by its type.
				const auto utf8 = leaf.suffix.toUtf8();
				limits = value_limits::replyFacts(schema, endpoint.responseTypeId,
				                                  std::string_view(utf8.constData(), std::size_t(utf8.size())));
				break;
			}
			case wire::Part::Call:
				row.path = path + QStringLiteral("#call");
				row.name = tr("call number");
				row.type = QStringLiteral("u16");
				row.note = row.withRequest
				               ? tr("a new number calls it, written with its request in one FC 16, neither alone")
				               : tr("a new number calls it");
				break;
			case wire::Part::Status:
				row.path = path + (entry.byteOffset == 0 ? QStringLiteral("#status.number")
				                                         : QStringLiteral("#status.code"));
				row.name = entry.byteOffset == 0 ? tr("last call number") : tr("result code");
				row.type = QStringLiteral("u16");
				row.note = entry.byteOffset == 0
				               ? tr("the last call served, the one the status belongs to")
				               : tr("how the last call ended: 0 none, 1 done, 2 accepted, 3 busy, 4 failed, 5 invalid argument");
				break;
		}
		if (entry.bit())
			row.served = tr("bit");
		else if (row.scaled)
			row.served = QStringLiteral("%1 × %2")
			                 .arg(schema_text::scalarText(static_cast<ScalarCode>(entry.servedCode)),
			                      scaleText(entry.scale));
		else
			row.served = schema_text::scalarText(static_cast<ScalarCode>(entry.scalarCode));
		row.unit = limits.unit;
		row.range = value_limits::rangeWords(limits);
		row.defaultWords = limits.defaultWords;
		spans[(key << 8) | quint64(entry.table)] += entry.span();
		map.rows.append(std::move(row));
	}
	for (auto& row : map.rows) {
		const auto span = spans.value((keyOf(row.category, row.packedId) << 8) | quint64(row.table));
		row.wide = row.part == wire::Part::Value && span > (bitTable(row.table) ? requestBits : requestRegisters);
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
		                      row.path.at(scope.size()) == QLatin1Char('[') ||
		                      row.path.at(scope.size()) == QLatin1Char('#'))) ||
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
	return codesOf(row.table, row.writable, row.registers, row.part, row.withRequest);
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

QString summary(const Map& map)
{
	const auto& header = map.header;
	QStringList parts{header.unitId == 0 ? tr("unit any") : tr("unit %1").arg(header.unitId)};
	if (header.tcpPort != 0)
		parts << tr("port %1").arg(header.tcpPort);
	parts << wordOrderWords(header.wordOrder)
	      << (map.rows.size() == 1 ? tr("1 value") : tr("%1 values").arg(map.rows.size()));
	return parts.join(QStringLiteral(" · "));
}

namespace {
// Where one table serves some rows: "Holding 0x0005-0x0007", "40006-40008",
// "3 registers", its function codes, and what else is said of it.
struct Place {
	QString table, modicon, count;
	QStringList codes, marks;
	bool plain = false; // its one mark is the served type and nothing more
};
QVector<Place> places(const QVector<Row>& rows)
{
	if (rows.isEmpty())
		return {};
	if (rows.size() == 1) {
		const auto& row = rows.front();
		Place place{tableShort(row.table) + QLatin1Char(' ') + hexAddress(row.address), QString::number(row.modicon), {},
		            functionCodes(row).split(QLatin1Char('/')), {}};
		place.marks << (row.scaled && !row.unit.isEmpty() ? row.served + QLatin1Char(' ') + row.unit : row.served);
		place.plain = !row.scaled;
		return {place};
	}
	// One summary per table, in the map's order; a call's holding registers
	// first, where a master writes it, then the input registers it reads.
	const bool call = std::any_of(rows.cbegin(), rows.cend(),
	                              [](const Row& row) { return row.part != wire::Part::Value; });
	const auto order = call ? std::array{wire::Table::Holding, wire::Table::Input, wire::Table::Coil,
	                                     wire::Table::DiscreteInput}
	                        : std::array{wire::Table::Coil, wire::Table::DiscreteInput, wire::Table::Input,
	                                     wire::Table::Holding};
	QVector<Place> tables;
	for (const auto table : order) {
		std::uint32_t first = 0x10000, last = 0, count = 0;
		QStringList codes;
		for (const auto& row : rows) {
			if (row.table != table)
				continue;
			const auto span = bitTable(table) ? 1u : std::uint32_t(row.registers);
			first = std::min<std::uint32_t>(first, row.address);
			last = std::max<std::uint32_t>(last, row.address + span - 1);
			count += span;
			const auto parts = functionCodes(row).split(QLatin1Char('/'));
			for (const auto& code : parts)
				if (!codes.contains(code))
					codes << code;
		}
		if (count == 0)
			continue;
		std::sort(codes.begin(), codes.end());
		// A call's number and its status, where a master writes and reads
		// them; the address only when the table holds more than that part.
		QStringList marks;
		for (const auto& row : rows)
			if (row.table == table && row.part == wire::Part::Call)
				marks << (first == last ? tr("call number") : tr("call number %1").arg(hexAddress(row.address)));
		for (const auto& row : rows)
			if (row.table == table && row.part == wire::Part::Status && row.byteOffset == 0)
				marks << (first == row.address && last == std::uint32_t(row.address) + 1u
				              ? tr("status")
				              : tr("status %1").arg(hexAddress(row.address)));
		const std::uint32_t modiconBase = table == wire::Table::Coil            ? 1u
		                                  : table == wire::Table::DiscreteInput ? 10001u
		                                  : table == wire::Table::Input         ? 30001u
		                                                                        : 40001u;
		Place place;
		if (first == last) {
			place.table = tableShort(table) + QLatin1Char(' ') + hexAddress(std::uint16_t(first));
			place.modicon = QString::number(modiconBase + first);
		} else {
			place.table = tableShort(table) + QLatin1Char(' ') + hexAddress(std::uint16_t(first)) + QStringLiteral("–") +
			              hexAddress(std::uint16_t(last));
			place.modicon = QStringLiteral("%1–%2").arg(modiconBase + first).arg(modiconBase + last);
			place.count = bitTable(table) ? tr("%n bits", int(count)) : tr("%n registers", int(count));
		}
		place.codes = codes;
		place.marks = marks;
		tables << place;
	}
	return tables;
}
} // namespace

QString line(const QVector<Row>& rows)
{
	QStringList tables;
	for (const auto& place : places(rows)) {
		QStringList parts{place.table, place.modicon};
		if (!place.count.isEmpty())
			parts << place.count;
		parts << QStringLiteral("FC ") + place.codes.join(QLatin1Char('/')) << place.marks;
		tables << parts.join(QStringLiteral(" · "));
	}
	// One value says the range it is served in, or its unit.
	if (rows.size() == 1) {
		const auto& row = rows.front();
		if (!row.range.isEmpty())
			tables.front() += QStringLiteral(" · ") + tr("range %1").arg(row.range);
		else if (!row.scaled && !row.unit.isEmpty())
			tables.front() += QStringLiteral(" · ") + row.unit;
	}
	return tables.join(QStringLiteral("; "));
}

QStringList facts(const QVector<Row>& rows)
{
	QStringList out;
	for (const auto& place : places(rows)) {
		const auto count = !place.count.isEmpty() ? place.count
		                   : rows.size() == 1 && !bitTable(rows.front().table) && rows.front().registers > 1
		                       ? tr("%n registers", int(rows.front().registers))
		                       : QString{};
		out << place.table << (count.isEmpty() ? place.modicon : place.modicon + QStringLiteral(", ") + count)
		    << QStringLiteral("FC ") + place.codes.join(QStringLiteral(", "));
		if (!place.plain)
			out << place.marks;
	}
	return out;
}
} // namespace telemetry::ux::modbus_rows
