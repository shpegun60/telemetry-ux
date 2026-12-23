/*
 * @file ModbusMapContent.hpp
 * @brief A device's Modbus map (modbus.bin, TMB1) read for the viewer: its header in words and one row per served value.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * The Modbus map codec of the Device files viewer (MB-1c). The SDK's parser
 * (wire/ModbusMapWire.hpp) checks the bytes; with the descriptor it was made
 * for - the connected device's, or one downloaded beside it - each entry is
 * joined to its value's path, type, unit and range (modbus_rows), the rows the
 * export writes. Without one the entries still show, by their Field's ID and
 * byte offset. The file's header and entries are its regions for the hex
 * view. Nothing here talks to a device.
 */
#ifndef TELEMETRY_UX_MODBUS_MAP_CONTENT_HPP
#define TELEMETRY_UX_MODBUS_MAP_CONTENT_HPP
#pragma once

#include <Telemetry/UX/FileContent.hpp>
#include <QtCore/QByteArray>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QVariantMap>
#include <QtCore/QVariantList>
#include <cstdint>
#include <vector>

namespace telemetry::ux {
class ModbusMapContent final : public QObject {
	Q_OBJECT
	Q_PROPERTY(bool valid READ valid CONSTANT)
	Q_PROPERTY(QString problem READ problem CONSTANT)
	// An empty file: the device publishes no map. A state, not a problem - the
	// SDK's "an empty file is no map" - so `valid` is false and `problem` empty.
	Q_PROPERTY(bool absent READ absent CONSTANT)
	// "31 values · unit any · port 502 · high word first".
	Q_PROPERTY(QString summary READ summary CONSTANT)
	// Whether the rows carry paths: a descriptor of the map's fingerprint was found.
	Q_PROPERTY(bool joined READ joined CONSTANT)
	// Why the rows carry no paths, one sentence; empty when joined.
	Q_PROPERTY(QString joinProblem READ joinProblem CONSTANT)
	// The descriptor it was made for, in groups of four, and whether that is
	// the connected device's: "connected", "other", or "" when none is.
	Q_PROPERTY(QString fingerprintGroups READ fingerprintGroups CONSTANT)
	Q_PROPERTY(QString binding READ binding CONSTANT)
	// The column titles, and one list of cells per row in their order.
	Q_PROPERTY(QStringList columns READ columns CONSTANT)
	Q_PROPERTY(QVariantList rows READ rows CONSTANT)
	// The same rows as the view's table: its columns in the order it shows
	// them first (Path by the address), sorted, filtered and selected there.
	Q_PROPERTY(telemetry::ux::TableRowsModel* table READ table CONSTANT)
	// The columns the view hides at first, and the column with a value's path
	// (empty when the entries are not named).
	Q_PROPERTY(QStringList hiddenColumns READ hiddenColumns CONSTANT)
	Q_PROPERTY(QString pathColumn READ pathColumn CONSTANT)
	// The header and every entry, for the hex view.
	Q_PROPERTY(QVariantList regions READ regions CONSTANT)
public:
	// Reads bytes as a TMB1 map; descriptor is the one it was made for when
	// found (may be empty); connected is the connected device's descriptor
	// fingerprint, when hasConnected.
	ModbusMapContent(const QByteArray& bytes, const QByteArray& descriptor, bool hasConnected, quint64 connected,
	                 QObject* parent = nullptr);

	bool valid() const noexcept { return valid_; }
	bool absent() const noexcept { return absent_; }
	QString problem() const { return problem_; }
	QString summary() const { return summary_; }
	bool joined() const noexcept { return joined_; }
	QString joinProblem() const { return joinProblem_; }
	QString fingerprintGroups() const { return fingerprintGroups_; }
	QString binding() const { return binding_; }
	QStringList columns() const { return columns_; }
	QVariantList rows() const { return rows_; }
	QVariantList regions() const { return regions_; }
	TableRowsModel* table() const { return table_; }
	QStringList hiddenColumns() const { return hidden_; }
	QString pathColumn() const { return pathColumn_; }
	// The rows as tab-separated lines under their titles, for Copy.
	Q_INVOKABLE QString text() const;
	// Go to address: what `text` names ("12" and "0x0c" from 0, "40013" also
	// as Modicon, "h12", "i12", "d12", "c12" in one table). The answers are
	// {row, words, hex}, rows of the map, the current row's table first;
	// "understood" says them; without one "none" and the next served row
	// "next"; "problem" for a text that is no address.
	Q_INVOKABLE QVariantMap lookup(const QString& text, int currentRow = -1) const;
	// What reading the table's selected rows costs: "24 registers · 1 read request".
	Q_INVOKABLE QString selectionWords() const;
	// A row's address in every numbering, over all it spans.
	Q_INVOKABLE QString addressWords(int row) const;
	// What a row names on the device: "endpoint", its endpoint's path, and for
	// a Field's row "value", the row's own path, member or element included.
	// Empty when the entries are not named.
	Q_INVOKABLE QVariantMap endpointOf(int row) const;

	// Whether a device path names the map: the protocol's own file.
	static bool names(const QString& devicePath);
	// Whether the bytes begin as one: TMB1.
	static bool signature(const QByteArray& head);
	// The fingerprint in a map's header, for finding its descriptor; false
	// when the bytes are too short or not a map.
	static bool fingerprintOf(const QByteArray& bytes, quint64& fingerprint);

private:
	// Where a row is served, beside its words; the rows are in address order.
	struct Place {
		std::uint8_t table = 4; // modbus_map::Table
		std::uint16_t address = 0;
		std::uint8_t span = 1; // registers, or one bit
		bool writable = false;
		std::uint32_t modicon = 0;
		QString endpoint; // the endpoint's path, empty when not named
		QString value;    // a Field's row: its own value's path
	};
	void makeTable();

	std::vector<Place> places_;
	TableRowsModel* table_ = nullptr;
	QStringList hidden_;
	QString pathColumn_;
	bool valid_ = false, absent_ = false, joined_ = false;
	QString problem_, summary_, joinProblem_, fingerprintGroups_, binding_;
	QStringList columns_;
	QVariantList rows_, regions_;
};
} // namespace telemetry::ux
#endif
