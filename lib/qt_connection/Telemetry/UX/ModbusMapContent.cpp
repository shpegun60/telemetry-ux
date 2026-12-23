/*
 * @file ModbusMapContent.cpp
 * @brief A device's Modbus map read for the viewer.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "ModbusMapContent.hpp"
#include <Telemetry/UX/ModbusExport.hpp>
#include <Telemetry/UX/ModbusMapRows.hpp>
#include <Telemetry/UX/SchemaText.hpp>
#include <wire/ModbusMapWire.hpp>
#include <QtCore/QSet>
#include <QtCore/QLocale>
#include <QtCore/QVariantMap>
#include <algorithm>
#include <span>

namespace telemetry::ux {
namespace wire = telemetry::protocol::modbus_map;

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

} // namespace

ModbusMapContent::ModbusMapContent(const QByteArray& bytes, const QByteArray& descriptor, bool hasConnected,
                                   quint64 connected, QObject* parent)
    : QObject(parent)
{
	const auto input = bytesOf(bytes);
	wire::Header header;
	if (const auto problem = wire::parse(input, header); problem != wire::Problem::None) {
		// An empty file is the device saying it publishes no map (ModbusMap.md): a state.
		if (problem == wire::Problem::Empty) {
			absent_ = true;
			return;
		}
		const auto words = wire::words(problem);
		problem_ = QString::fromLatin1(words.data(), qsizetype(words.size()));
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
		const auto map = modbus_rows::read(descriptor, input);
		if (map.problem.isEmpty()) {
			joined_ = true;
			columns_ = modbus_export::columns();
			for (const auto& row : map.rows) {
				rows_.push_back(modbus_export::cells(row));
				places_.push_back({static_cast<std::uint8_t>(row.table), row.address, row.registers, row.writable,
				                   row.modicon, row.fieldPath,
				                   row.category == wire::Category::Field ? row.path : QString()});
			}
			makeTable();
			return;
		}
		joinProblem_ = tr("The entries cannot be named: %1.").arg(map.problem);
	} else {
		joinProblem_ = tr("The entries are shown by their endpoint's ID: no descriptor %1 is at hand to name them.")
		                   .arg(fingerprintGroups_);
	}
	columns_ = QStringList{tr("Address"),  tr("Modicon"), tr("Table"), tr("Function codes"), tr("Endpoint ID"),
	                       tr("Part"),     tr("Byte"),    tr("Served"), tr("Scale"),         tr("Registers"),
	                       tr("Access"),   tr("Origin")};
	// The calls that have a request: their numbers are written with it (MB-1d).
	QSet<quint64> requests;
	const auto keyOf = [](const wire::Entry& entry) {
		return (quint64(entry.category) << 32) | quint64(entry.packedId);
	};
	for (std::uint32_t i = 0; i < header.entryCount; ++i)
		if (const auto entry = wire::entryAt(input, i); entry.part == wire::Part::Request)
			requests.insert(keyOf(entry));
	const auto partWords = [](const wire::Entry& entry) {
		const auto kind = entry.category == wire::Category::Command ? tr("Command") : tr("Service");
		switch (entry.part) {
			case wire::Part::Request:
				return tr("%1 request").arg(kind);
			case wire::Part::Call:
				return tr("%1 call number").arg(kind);
			case wire::Part::Response:
				return tr("%1 response").arg(kind);
			case wire::Part::Status:
				return tr("%1 status").arg(kind);
			default:
				return tr("Field value");
		}
	};
	for (std::uint32_t i = 0; i < header.entryCount; ++i) {
		const auto entry = wire::entryAt(input, i);
		modbus_rows::Row row;
		row.table = entry.table;
		row.registers = entry.registers;
		row.writable = entry.writable();
		row.category = entry.category;
		row.part = entry.part;
		row.withRequest = requests.contains(keyOf(entry));
		places_.push_back({static_cast<std::uint8_t>(entry.table), entry.address, static_cast<std::uint8_t>(entry.span()),
		                   entry.writable(), entry.modicon(), QString(), QString()});
		rows_.push_back(QStringList{modbus_rows::hexAddress(entry.address), QString::number(entry.modicon()),
		                            modbus_rows::tableWords(entry.table), modbus_rows::functionCodes(row),
		                            QStringLiteral("0x%1").arg(entry.packedId, 8, 16, QLatin1Char('0')),
		                            partWords(entry), QString::number(entry.byteOffset),
		                            entry.bit() ? tr("bit")
		                                        : schema_text::scalarText(static_cast<ScalarCode>(entry.servedCode)),
		                            QString::number(entry.scale, 'g', QLocale::FloatingPointShortest),
		                            QString::number(entry.registers), modbus_rows::accessWords(row),
		                            modbus_rows::originWords(entry.origin)});
	}
	makeTable();
}

void ModbusMapContent::makeTable()
{
	// The columns by their place in columns_: the address pair and what it is
	// first, the columns the view hides at first last. After them one of the
	// view's own, which the whole map's copy does not carry: the address from
	// 0 as a decimal number.
	const int decimal = static_cast<int>(columns_.size());
	const std::vector<int> order =
	    joined_ ? std::vector<int>{0, 1, 4, 2, 3, 10, 6, 7, 9, 8, 11, 12, 15, 5, 13, 14, decimal}
	            : std::vector<int>{0, 1, 4, 5, 6, 2, 3, 10, 7, 9, 8, 11, decimal};
	const int hidden = joined_ ? 4 : 2;
	if (static_cast<int>(order.size()) != decimal + 1)
		return;
	// Sorted as numbers or drawn in the fixed font, by columns_.
	const auto kindOf = [this, decimal](int column) {
		if (column == 0 || (!joined_ && column == 4))
			return QStringLiteral("hex");
		if (column == 1 || (joined_ && column == 4))
			return QStringLiteral("code");
		if (column == decimal || (joined_ && (column == 8 || column == 9)) ||
		    (!joined_ && (column == 6 || column == 8 || column == 9)))
			return QStringLiteral("number");
		return QString();
	};
	QStringList headings, kinds;
	for (const int column : order) {
		headings << (column == decimal ? tr("Decimal") : columns_.at(column));
		kinds << kindOf(column);
	}
	for (std::size_t i = order.size() - static_cast<std::size_t>(hidden); i < order.size(); ++i)
		hidden_ << headings.at(static_cast<qsizetype>(i));
	if (joined_)
		pathColumn_ = columns_.at(4);
	std::vector<QStringList> rows;
	std::vector<std::vector<int>> facets;
	for (qsizetype i = 0; i < rows_.size(); ++i) {
		const auto cells = rows_.at(i).toStringList();
		const auto& place = places_[static_cast<std::size_t>(i)];
		QStringList row;
		for (const int column : order)
			row << (column == decimal ? QString::number(place.address) : cells.value(column));
		rows.push_back(std::move(row));
		facets.push_back({place.table - 1, place.writable ? 1 : 0});
	}
	const auto choice = [](const QString& word, const QString& tip) {
		return QVariantMap{{QStringLiteral("word"), word}, {QStringLiteral("tip"), tip}};
	};
	std::vector<QVariantList> groups{
	    {choice(tr("Coils"), tr("Coils")), choice(tr("Discrete inputs"), tr("Discrete inputs")),
	     choice(tr("Input registers"), tr("Input registers")), choice(tr("Holding registers"), tr("Holding registers"))},
	    {choice(tr("Read only"), tr("read only")), choice(tr("Read and write"), tr("read and write"))}};
	auto* source = new FileTableModel(this);
	source->setRows(headings, std::move(rows), kinds, std::move(groups), std::move(facets));
	table_ = new TableRowsModel(source, this);
}

QString ModbusMapContent::text() const
{
	QStringList lines{columns_.join(QLatin1Char('\t'))};
	for (const auto& row : rows_)
		lines << row.toStringList().join(QLatin1Char('\t'));
	return lines.join(QLatin1Char('\n'));
}

QVariantMap ModbusMapContent::lookup(const QString& text, int currentRow) const
{
	QString word = text.trimmed();
	if (word.isEmpty())
		return {};
	const auto problem = [&] {
		return QVariantMap{{QStringLiteral("problem"),
		                    tr("\"%1\" is no address. Try 12, 0x0c, 40013 or h12.").arg(text.trimmed())}};
	};
	// modbus_map::Table: coils 1, discrete inputs 2, input 3, holding 4.
	int table = 0;
	switch (word.at(0).toLower().unicode()) {
		case u'c': table = 1; break;
		case u'd': table = 2; break;
		case u'i': table = 3; break;
		case u'h': table = 4; break;
		default: break;
	}
	if (table != 0)
		word = word.mid(1).trimmed();
	const bool hex = word.startsWith(QLatin1String("0x"), Qt::CaseInsensitive);
	const QString digits = hex ? word.mid(2) : word;
	bool ok = false;
	const quint32 value = digits.toUInt(&ok, hex ? 16 : 10);
	if (!ok || digits.startsWith(QLatin1Char('+')))
		return problem();
	// 40013 and 400013: a table's digit and the number counted from 1.
	int modiconTable = 0;
	quint32 modiconAddress = 0;
	if (table == 0 && !hex && (digits.size() == 5 || digits.size() == 6)) {
		const int lead = digits.at(0).digitValue();
		const quint32 number = digits.mid(1).toUInt();
		const int named = lead == 0 ? 1 : lead == 1 ? 2 : lead == 3 ? 3 : lead == 4 ? 4 : 0;
		if (named != 0 && number >= 1 && number <= 65536) {
			modiconTable = named;
			modiconAddress = number - 1;
		}
	}
	const auto rowsAt = [this](int wanted, quint32 address) {
		std::vector<int> rows;
		for (std::size_t i = 0; i < places_.size(); ++i) {
			const auto& place = places_[i];
			if ((wanted == 0 || place.table == wanted) && address >= place.address &&
			    address < quint32(place.address) + place.span)
				rows.push_back(static_cast<int>(i));
		}
		return rows;
	};
	const auto hexWords = [](quint32 address) {
		return address <= 0xffffU ? modbus_rows::hexAddress(static_cast<std::uint16_t>(address))
		                          : QStringLiteral("0x%1").arg(address, 0, 16);
	};
	const auto shortWords = [](int of) {
		return of == 1 ? tr("coil") : of == 2 ? tr("discrete input") : of == 3 ? tr("input") : tr("holding");
	};
	std::vector<int> modicon = modiconTable != 0 ? rowsAt(modiconTable, modiconAddress) : std::vector<int>{};
	std::vector<int> plain = rowsAt(table, value);
	if (currentRow >= 0 && currentRow < static_cast<int>(places_.size())) {
		const auto first = places_[static_cast<std::size_t>(currentRow)].table;
		std::stable_partition(plain.begin(), plain.end(),
		                      [&](int row) { return places_[static_cast<std::size_t>(row)].table == first; });
	}
	QVariantList answers;
	QStringList modiconWords, plainWords;
	const auto add = [&](int row, quint32 address, QStringList& said) {
		const QString words = tr("%1 %2").arg(shortWords(places_[static_cast<std::size_t>(row)].table), hexWords(address));
		answers << QVariantMap{{QStringLiteral("row"), row},
		                       {QStringLiteral("words"), words},
		                       {QStringLiteral("hex"), hexWords(address)}};
		said << words;
	};
	for (const int row : modicon)
		add(row, modiconAddress, modiconWords);
	for (const int row : plain)
		if (std::find(modicon.begin(), modicon.end(), row) == modicon.end())
			add(row, value, plainWords);
	QVariantMap result{{QStringLiteral("answers"), answers}};
	if (answers.isEmpty()) {
		const quint32 address = modiconTable != 0 ? modiconAddress : value;
		const int wanted = modiconTable != 0 ? modiconTable : table;
		int next = -1;
		for (std::size_t i = 0; i < places_.size(); ++i) {
			const auto& place = places_[i];
			if ((wanted == 0 || place.table == wanted) && place.address > address &&
			    (next < 0 || place.address < places_[static_cast<std::size_t>(next)].address))
				next = static_cast<int>(i);
		}
		result.insert(QStringLiteral("next"), next);
		result.insert(QStringLiteral("none"),
		              next < 0 ? tr("Nothing is served at %1.").arg(hexWords(address))
		                       : tr("Nothing is served at %1. The next value is at %2.")
		                             .arg(hexWords(address), hexWords(places_[static_cast<std::size_t>(next)].address)));
		return result;
	}
	// A number with two meanings is said with both.
	QString understood;
	if (!modiconWords.isEmpty() && !plainWords.isEmpty())
		understood = tr("Modicon %1: %2 · from 0: %3")
		                 .arg(digits, modiconWords.join(QStringLiteral(" · ")), plainWords.join(QStringLiteral(" · ")));
	else if (answers.size() == 1) {
		const auto& place = places_[static_cast<std::size_t>(answers.at(0).toMap().value(QStringLiteral("row")).toInt())];
		const quint32 address = modiconWords.isEmpty() ? value : modiconAddress;
		const QString kind = place.table == 1   ? tr("Coil")
		                     : place.table == 2 ? tr("Discrete input")
		                     : place.table == 3 ? tr("Input register")
		                                        : tr("Holding register");
		understood = modiconWords.isEmpty()
		                 ? tr("%1 %2").arg(kind, hexWords(address))
		                 : tr("%1 %2, Modicon %3").arg(kind, hexWords(address), digits);
	} else {
		understood = (modiconWords + plainWords).join(QStringLiteral(" · "));
	}
	result.insert(QStringLiteral("understood"), understood);
	return result;
}

QString ModbusMapContent::selectionWords() const
{
	if (table_ == nullptr)
		return {};
	std::vector<const Place*> picked;
	for (const auto& row : table_->pickedRows())
		if (const int source = table_->sourceRow(row.toInt()); source >= 0 && source < static_cast<int>(places_.size()))
			picked.push_back(&places_[static_cast<std::size_t>(source)]);
	if (picked.empty())
		return {};
	std::stable_sort(picked.begin(), picked.end(), [](const Place* a, const Place* b) {
		return a->table != b->table ? a->table < b->table : a->address < b->address;
	});
	// One table, no gap, at most 125 registers or 2000 bits, no value cut.
	quint64 registers = 0, bits = 0, requests = 0;
	int table = 0;
	quint32 end = 0, used = 0;
	for (const auto* place : picked) {
		const bool bit = place->table <= 2;
		const quint32 limit = bit ? 2000U : 125U, span = place->span;
		(bit ? bits : registers) += span;
		if (place->table == table && place->address == end && used + span <= limit) {
			used += span;
		} else {
			// A value wider than a request is read in several.
			requests += (span + limit - 1) / limit;
			used = span - (span - 1) / limit * limit;
		}
		table = place->table;
		end = quint32(place->address) + span;
	}
	const QLocale locale;
	QStringList words;
	if (registers > 0)
		words << (registers == 1 ? tr("1 register") : tr("%1 registers").arg(locale.toString(registers)));
	if (bits > 0)
		words << (bits == 1 ? tr("1 bit") : tr("%1 bits").arg(locale.toString(bits)));
	words << (requests == 1 ? tr("1 read request") : tr("%1 read requests").arg(locale.toString(requests)));
	return words.join(QStringLiteral(" · "));
}

QString ModbusMapContent::addressWords(int row) const
{
	if (row < 0 || row >= static_cast<int>(places_.size()))
		return {};
	const auto& place = places_[static_cast<std::size_t>(row)];
	const quint32 last = quint32(place.address) + place.span - 1;
	const auto hexWords = [](quint32 address) { return modbus_rows::hexAddress(static_cast<std::uint16_t>(address)); };
	const QString modicon = QString::number(place.modicon);
	if (place.span <= 1)
		return tr("%1 · %2 in decimal · %3 Modicon").arg(hexWords(place.address), QString::number(place.address), modicon);
	return tr("%1 to %2 · %3 to %4 in decimal · %5 to %6 Modicon")
	    .arg(hexWords(place.address), hexWords(last), QString::number(place.address), QString::number(last), modicon,
	         QString::number(place.modicon + place.span - 1));
}

QVariantMap ModbusMapContent::endpointOf(int row) const
{
	if (row < 0 || row >= static_cast<int>(places_.size()) || places_[static_cast<std::size_t>(row)].endpoint.isEmpty())
		return {};
	const auto& place = places_[static_cast<std::size_t>(row)];
	QVariantMap result{{QStringLiteral("endpoint"), place.endpoint}};
	if (!place.value.isEmpty())
		result.insert(QStringLiteral("value"), place.value);
	return result;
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
