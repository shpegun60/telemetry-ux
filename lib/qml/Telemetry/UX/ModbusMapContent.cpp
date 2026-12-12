/*
 * @file ModbusMapContent.cpp
 * @brief A device's Modbus map read for the viewer.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "ModbusMapContent.hpp"
#include "ModbusExport.hpp"
#include "ModbusMapRows.hpp"
#include "SchemaText.hpp"
#include <telemetry/runtime/RuntimeSchema.hpp>
#include <wire/ModbusMapWire.hpp>
#include <QtCore/QLocale>
#include <QtCore/QVariantMap>
#include <memory>
#include <span>
#include <vector>

namespace telemetry::ux {
namespace wire = telemetry::protocol::modbus_map;
namespace rt = telemetry::runtime;

namespace {
std::span<const std::byte> bytesOf(const QByteArray& bytes)
{
	return {reinterpret_cast<const std::byte*>(bytes.constData()), std::size_t(bytes.size())};
}

QString groupsOf(quint64 fingerprint)
{
	const auto digits = QStringLiteral("%1").arg(fingerprint, 16, 16, QLatin1Char('0')).toUpper();
	QStringList groups;
	for (qsizetype i = 0; i < digits.size(); i += 4)
		groups << digits.mid(i, 4);
	return groups.join(QLatin1Char(' '));
}

QVariantMap region(qint64 offset, qint64 length, const QString& name, int depth)
{
	return {{QStringLiteral("offset"), offset},
	        {QStringLiteral("length"), length},
	        {QStringLiteral("name"), name},
	        {QStringLiteral("depth"), depth}};
}

// A schema over its own copy of the descriptor's bytes, parsed in two passes.
struct Parsed {
	std::vector<rt::RuntimeType> types;
	std::vector<rt::RuntimeMember> members;
	std::vector<rt::RuntimeEnumEntry> enums;
	std::vector<rt::RuntimeCatalog> catalogs;
	std::vector<rt::RuntimeEndpoint> endpoints;
	std::unique_ptr<rt::RuntimeSchemaWorkspace> workspace;
	QByteArray bytes;
	rt::RuntimeSchema schema;
};

std::unique_ptr<Parsed> parseDescriptor(const QByteArray& descriptor)
{
	auto parsed = std::make_unique<Parsed>();
	parsed->bytes = descriptor;
	rt::RuntimeSchemaWorkspace sizing{{}, {}, {}, {}, {}};
	const auto required = rt::RuntimeSchema::parse(bytesOf(parsed->bytes), sizing);
	if (!required && required.status != rt::Status::Capacity)
		return nullptr;
	parsed->types.resize(required.requirements.types);
	parsed->members.resize(required.requirements.members);
	parsed->enums.resize(required.requirements.enumEntries);
	parsed->catalogs.resize(required.requirements.catalogs);
	parsed->endpoints.resize(required.requirements.endpoints);
	parsed->workspace = std::make_unique<rt::RuntimeSchemaWorkspace>(parsed->types, parsed->members, parsed->enums,
	                                                                 parsed->catalogs, parsed->endpoints);
	const auto result = rt::RuntimeSchema::parse(bytesOf(parsed->bytes), *parsed->workspace);
	if (!result)
		return nullptr;
	parsed->schema = result.schema;
	return parsed;
}
} // namespace

ModbusMapContent::ModbusMapContent(const QByteArray& bytes, const QByteArray& descriptor, bool hasConnected,
                                   quint64 connected, QObject* parent)
    : QObject(parent)
{
	const auto input = bytesOf(bytes);
	wire::Header header;
	if (const auto problem = wire::parse(input, header); problem != wire::Problem::None) {
		const auto words = wire::words(problem);
		error_ = QString::fromLatin1(words.data(), qsizetype(words.size()));
		return;
	}
	valid_ = true;
	fingerprintGroups_ = groupsOf(header.fingerprint);
	binding_ = !hasConnected ? QString{} : connected == header.fingerprint ? QStringLiteral("connected") : QStringLiteral("other");
	QStringList summary{header.entryCount == 1 ? tr("1 value") : tr("%1 values").arg(QLocale().toString(header.entryCount)),
	                    header.unitId == 0 ? tr("unit any") : tr("unit %1").arg(header.unitId)};
	if (header.tcpPort != 0)
		summary << tr("port %1").arg(header.tcpPort);
	summary << modbus_rows::wordOrderWords(header.wordOrder);
	summary_ = summary.join(QStringLiteral(" · "));

	regions_.push_back(region(0, qint64(wire::headerBytes), tr("header"), 0));
	for (std::uint32_t i = 0; i < header.entryCount && i < 4096; ++i)
		regions_.push_back(region(qint64(wire::headerBytes + wire::entryBytes * i), qint64(wire::entryBytes),
		                          tr("entry %1").arg(i + 1), 0));

	// Joined to its descriptor when one of its fingerprint is at hand.
	if (!descriptor.isEmpty()) {
		if (const auto parsed = parseDescriptor(descriptor)) {
			const auto map = modbus_rows::read(parsed->schema, input);
			if (map.problem.isEmpty()) {
				joined_ = true;
				columns_ = modbus_export::columns();
				for (const auto& row : map.rows)
					rows_.push_back(modbus_export::cells(row));
				return;
			}
			joinProblem_ = tr("The entries cannot be named: %1.").arg(map.problem);
		} else {
			joinProblem_ = tr("The entries cannot be named: the descriptor found for them is not one this program reads.");
		}
	} else {
		joinProblem_ = tr("The entries are shown by their Field's ID: no descriptor %1 is at hand to name them.")
		                   .arg(fingerprintGroups_);
	}
	columns_ = QStringList{tr("Address"), tr("Modicon"),  tr("Table"),     tr("Function codes"), tr("Field ID"),
	                       tr("Byte"),    tr("Served"),   tr("Scale"),     tr("Registers"),      tr("Access"),
	                       tr("Origin")};
	for (std::uint32_t i = 0; i < header.entryCount; ++i) {
		const auto entry = wire::entryAt(input, i);
		modbus_rows::Row row;
		row.table = entry.table;
		row.registers = entry.registers;
		row.writable = entry.writable();
		rows_.push_back(QStringList{modbus_rows::hexAddress(entry.address), QString::number(entry.modicon()),
		                            modbus_rows::tableWords(entry.table), modbus_rows::functionCodes(row),
		                            QStringLiteral("0x%1").arg(entry.packedId, 8, 16, QLatin1Char('0')),
		                            QString::number(entry.byteOffset),
		                            entry.bit() ? tr("bit")
		                                        : schema_text::scalarText(static_cast<ScalarCode>(entry.servedCode)),
		                            QString::number(entry.scale, 'g', QLocale::FloatingPointShortest),
		                            QString::number(entry.registers), modbus_rows::accessWords(row),
		                            modbus_rows::originWords(entry.origin)});
	}
}

QString ModbusMapContent::text() const
{
	QStringList lines{columns_.join(QLatin1Char('\t'))};
	for (const auto& row : rows_)
		lines << row.toStringList().join(QLatin1Char('\t'));
	return lines.join(QLatin1Char('\n'));
}

bool ModbusMapContent::names(const QString& devicePath)
{
	return devicePath == QLatin1String("/telemetry/modbus.bin");
}

bool ModbusMapContent::signature(const QByteArray& head)
{
	return head.startsWith("TMB1");
}

bool ModbusMapContent::fingerprintOf(const QByteArray& bytes, quint64& fingerprint)
{
	if (bytes.size() < qsizetype(wire::headerBytes) || !signature(bytes))
		return false;
	fingerprint = 0;
	for (int i = 0; i < 8; ++i)
		fingerprint |= quint64(quint8(bytes[16 + i])) << (8 * i);
	return true;
}
} // namespace telemetry::ux
