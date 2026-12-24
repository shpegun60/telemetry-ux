/*
 * @file ModbusMapRows.hpp
 * @brief A device's Modbus map (modbus.bin) joined to its descriptor: one row per served value, in words.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * The SDK's parser (wire/ModbusMapWire.hpp) checks the bytes; this joins each
 * entry to the descriptor it was made for, so a row carries everything a SCADA
 * configurer needs and the map itself never repeats: the value's path down to
 * the member or element the entry serves, its type, unit, range and default
 * (VL-1), beside the table, the address in both numberings, the function
 * codes, the served type and scale, the access and the origin. Details, the
 * Viewer and the export read the same rows (doc/ModbusMap.md, "The telemetry
 * client"). A Command's or a Service's parts (MB-1d) are rows too, the part
 * after the endpoint's path: "control/Scale#request.value", "#call",
 * "#response.result", "#status.number", "#status.code". Internal to the
 * module; not installed.
 */
#ifndef TELEMETRY_UX_MODBUS_MAP_ROWS_HPP
#define TELEMETRY_UX_MODBUS_MAP_ROWS_HPP
#pragma once

#include <telemetry/runtime/RuntimeSchema.hpp>
#include <wire/ModbusMapWire.hpp>
#include <QtCore/QByteArray>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QVector>
#include <cstddef>
#include <span>

namespace telemetry::ux::modbus_rows {
// One served value: a scalar, or one bit, at its address.
struct Row {
	protocol::modbus_map::Table table = protocol::modbus_map::Table::Holding;
	std::uint16_t address = 0;  // 0-based, as on the wire
	std::uint32_t modicon = 0;  // 40001.. as a SCADA numbers it
	std::uint8_t registers = 1; // 1 for a bit
	bool writable = false;
	bool scaled = false;
	double scale = 1.0;
	std::uint8_t origin = 0;     // 0 automatic, 1 lock, 2 pin
	bool wide = false;           // its Field takes more than one request reads
	std::uint32_t packedId = 0;  // the endpoint's
	std::uint32_t byteOffset = 0;
	// A Field's value, or a part of a Command or a Service (MB-1d); a call's
	// number is written alone (FC 06) only when the call has no request.
	protocol::modbus_map::Category category = protocol::modbus_map::Category::Field;
	protocol::modbus_map::Part part = protocol::modbus_map::Part::Value;
	bool withRequest = false;
	QString fieldPath;           // the endpoint's: "power/metrology/Voltage", "control/Scale"
	QString path;                // the value's: "adc/Config.gain", "adc/Taps[2]", "control/Scale#call"
	QString name;                // the last segment: "gain", "[2]", "Voltage", "call number"
	QString type;                // the value's own type: "f32", "adc::Mode", "bool"
	QString served;              // what the registers carry: "f32", "u16 × 0.01"
	QString unit, range, defaultWords;
	QString note;                // a call part's use: "a new number calls it"
};

// The map's header in words beside its rows.
struct Map {
	protocol::modbus_map::Header header;
	QVector<Row> rows;
	// Empty when read; otherwise why not, in English, as one clause.
	QString problem;
};

// Reads bytes as a modbus.bin made for schema's descriptor. A map refused by
// the parser, made for another descriptor, or naming a Field the descriptor
// lacks gives no rows and says why.
Map read(const runtime::RuntimeSchema& schema, std::span<const std::byte> bytes);
// The same with the descriptor's bytes, parsed here: what a host reads from
// files - the Viewer, a project's copy - rather than from a connection.
Map read(const QByteArray& descriptor, std::span<const std::byte> bytes);

// The rows under scope, a path in the one grammar: the Field or member it
// names and everything inside it, a Command's or a Service's parts, or every
// endpoint of a group; "" is all.
QVector<Row> under(const QVector<Row>& rows, const QString& scope);

// Words for the columns.
QString tableWords(protocol::modbus_map::Table table); // "Holding register"
QString tableShort(protocol::modbus_map::Table table); // "Holding"
QString functionCodes(const Row& row);                 // "03/06/16"
QString accessWords(const Row& row);                   // "read and write"
QString originWords(std::uint8_t origin);              // "automatic", "lock", "pin"
QString hexAddress(std::uint16_t address);             // "0x3000"
QString wordOrderWords(std::uint8_t wordOrder);        // "high word first"
// A map read without a problem, in one line: "unit any · port 502 · high word first · 3 values".
QString summary(const Map& map);

// Details' Modbus line for the rows of one value or one Field:
// "Holding 0x3000 · 43001 · FC 03/06/16 · i16 × 0.1 V · range 0 to 500 V";
// a Field of several values by its first and last address and its count:
// "Holding 0x0002-0x0009 · 40003-40010 · 8 registers · FC 03/16"; a call per
// table with its call number and its status: "Holding 0x000a-0x000e · ... ·
// FC 03/16 · call number 0x000e; Input 0x0010-0x0013 · ... · FC 04 · status
// 0x0012". Empty for no rows.
QString line(const QVector<Row>& rows);
// The same as the facts beside a table say it (DE-3), one a line: "Holding
// 0x0005-0x0007", "40006-40008, 3 registers", "FC 03, 06, 16", then a call's
// number, answer and status. A range and a type served as it is are left out:
// the table's own columns say them.
QStringList facts(const QVector<Row>& rows);
} // namespace telemetry::ux::modbus_rows
#endif
