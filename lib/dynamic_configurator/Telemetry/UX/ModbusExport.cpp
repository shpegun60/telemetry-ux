/*
 * @file ModbusExport.cpp
 * @brief A device's Modbus map as CSV or an Excel workbook.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "ModbusExport.hpp"
#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QLocale>
#include <QtCore/QSaveFile>
#include <QtCore/QRegularExpression>
#include <array>

namespace telemetry::ux::modbus_export {
namespace wire = protocol::modbus_map;

namespace {
QString tr(const char* source)
{
	return QCoreApplication::translate("ModbusExport", source);
}

QString number(double value)
{
	return QString::number(value, 'g', QLocale::FloatingPointShortest);
}

// What the registers carry, without the scale: "u16", "bit".
QString servedType(const modbus_rows::Row& row)
{
	const auto at = row.served.indexOf(QStringLiteral(" × "));
	return at < 0 ? row.served : row.served.left(at);
}

QString csvField(const QString& text)
{
	if (!text.contains(QLatin1Char(',')) && !text.contains(QLatin1Char('"')) && !text.contains(QLatin1Char('\n')) &&
	    !text.contains(QLatin1Char('\r')))
		return text;
	auto quoted = text;
	quoted.replace(QLatin1String("\""), QLatin1String("\"\""));
	return QLatin1Char('"') + quoted + QLatin1Char('"');
}

// Text as XML character data: the five entities, and no character XML 1.0
// cannot hold.
QString xml(const QString& text)
{
	QString out;
	out.reserve(text.size());
	for (const auto c : text) {
		const auto code = c.unicode();
		if (code < 0x20 && code != 0x09 && code != 0x0a && code != 0x0d)
			continue;
		switch (code) {
			case '&': out += QLatin1String("&amp;"); break;
			case '<': out += QLatin1String("&lt;"); break;
			case '>': out += QLatin1String("&gt;"); break;
			case '"': out += QLatin1String("&quot;"); break;
			default: out += c;
		}
	}
	return out;
}

// A column's letters: 0 -> "A", 25 -> "Z", 26 -> "AA".
QString letters(int column)
{
	QString out;
	for (++column; column > 0; column = (column - 1) / 26)
		out.prepend(QChar(u'A' + (column - 1) % 26));
	return out;
}

// One cell: a number where the column holds numbers, else inline text; s="1"
// is the bold header style.
QString cell(int column, int row, const QString& text, bool numeric, bool header = false)
{
	const auto at = letters(column) + QString::number(row);
	if (numeric && !text.isEmpty())
		return QStringLiteral("<c r=\"%1\"><v>%2</v></c>").arg(at, text);
	return QStringLiteral("<c r=\"%1\" t=\"inlineStr\"%2><is><t xml:space=\"preserve\">%3</t></is></c>")
	    .arg(at, header ? QStringLiteral(" s=\"1\"") : QString{}, xml(text));
}

constexpr std::array<bool, 16> numericColumn{false, true, false, false, false, false, false, false,
                                             true,  true, false, false, false, false, false, false};
constexpr std::array<int, 16> columnWidth{10, 9, 16, 10, 40, 16, 14, 9, 8, 10, 14, 8, 22, 14, 11, 18};

QString sheet(const QStringList& header, const QVector<QStringList>& rows, const std::array<bool, 16>* numeric,
              const std::array<int, 16>* widths)
{
	QString out = QStringLiteral(
	    "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
	    "<worksheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\">"
	    "<sheetViews><sheetView workbookViewId=\"0\"><pane ySplit=\"1\" topLeftCell=\"A2\" activePane=\"bottomLeft\" "
	    "state=\"frozen\"/></sheetView></sheetViews>");
	if (widths) {
		out += QStringLiteral("<cols>");
		for (int c = 0; c < header.size() && c < int(widths->size()); ++c)
			out += QStringLiteral("<col min=\"%1\" max=\"%1\" width=\"%2\" customWidth=\"1\"/>").arg(c + 1).arg((*widths)[c]);
		out += QStringLiteral("</cols>");
	}
	out += QStringLiteral("<sheetData><row r=\"1\">");
	for (int c = 0; c < header.size(); ++c)
		out += cell(c, 1, header[c], false, true);
	out += QStringLiteral("</row>");
	for (int r = 0; r < rows.size(); ++r) {
		out += QStringLiteral("<row r=\"%1\">").arg(r + 2);
		for (int c = 0; c < rows[r].size(); ++c)
			out += cell(c, r + 2, rows[r][c], numeric && c < int(numeric->size()) && (*numeric)[c]);
		out += QStringLiteral("</row>");
	}
	out += QStringLiteral("</sheetData>");
	if (numeric)
		out += QStringLiteral("<autoFilter ref=\"A1:%1%2\"/>").arg(letters(int(header.size()) - 1)).arg(rows.size() + 1);
	out += QStringLiteral("</worksheet>");
	return out;
}

std::uint32_t crc32(const QByteArray& bytes)
{
	static const auto table = [] {
		std::array<std::uint32_t, 256> out{};
		for (std::uint32_t i = 0; i < 256; ++i) {
			auto c = i;
			for (int k = 0; k < 8; ++k)
				c = (c & 1) ? 0xedb88320u ^ (c >> 1) : c >> 1;
			out[i] = c;
		}
		return out;
	}();
	std::uint32_t c = 0xffffffffu;
	for (const auto byte : bytes)
		c = table[(c ^ std::uint8_t(byte)) & 0xff] ^ (c >> 8);
	return c ^ 0xffffffffu;
}

void put(QByteArray& out, std::uint32_t value, int size)
{
	for (int i = 0; i < size; ++i)
		out.append(char((value >> (8 * i)) & 0xff));
}

std::uint32_t little(const QByteArray& bytes, qsizetype at, int size)
{
	std::uint32_t value = 0;
	for (int i = 0; i < size; ++i)
		value |= std::uint32_t(std::uint8_t(bytes[at + i])) << (8 * i);
	return value;
}
} // namespace

QStringList columns()
{
	return {tr("Address"), tr("Modicon"), tr("Table"),     tr("Function codes"), tr("Path"),  tr("Name"),
	        tr("Type"),    tr("Served"),  tr("Scale"),     tr("Registers"),      tr("Access"), tr("Unit"),
	        tr("Range"),   tr("Default"), tr("Origin"),    tr("Note")};
}

QStringList cells(const modbus_rows::Row& row)
{
	return {modbus_rows::hexAddress(row.address),
	        QString::number(row.modicon),
	        modbus_rows::tableWords(row.table),
	        modbus_rows::functionCodes(row),
	        row.path,
	        row.name,
	        row.type,
	        servedType(row),
	        number(row.scale),
	        QString::number(row.registers),
	        modbus_rows::accessWords(row),
	        row.unit,
	        row.range,
	        row.defaultWords,
	        modbus_rows::originWords(row.origin),
	        row.wide ? tr("past one request") : row.note};
}

QByteArray csv(const QVector<modbus_rows::Row>& rows, const Facts& facts)
{
	const auto unit = facts.header.unitId == 0 ? tr("any") : QString::number(facts.header.unitId);
	const auto order = modbus_rows::wordOrderWords(facts.header.wordOrder);
	auto header = columns();
	header << tr("Unit id") << tr("Word order");
	QStringList lines;
	const auto line = [](const QStringList& fields) {
		QStringList quoted;
		for (const auto& field : fields)
			quoted << csvField(field);
		return quoted.join(QLatin1Char(','));
	};
	lines << line(header);
	for (const auto& row : rows)
		lines << line(cells(row) << unit << order);
	return QByteArray("\xEF\xBB\xBF") + lines.join(QStringLiteral("\r\n")).toUtf8() + "\r\n";
}

QByteArray xlsx(const QVector<modbus_rows::Row>& rows, const Facts& facts)
{
	struct Sheet {
		QString name;
		QString body;
		qsizetype rows = 0;
	};
	QVector<Sheet> sheets;
	// The map's facts first: what applies to every row.
	const QVector<QStringList> map{
	    {tr("Device"), facts.device.isEmpty() ? tr("not named") : facts.device},
	    {tr("Scope"), facts.scope.isEmpty() ? tr("the whole device") : facts.scope},
	    {tr("Exported"), facts.when.toString(Qt::ISODate)},
	    {tr("Unit id"), facts.header.unitId == 0 ? tr("any") : QString::number(facts.header.unitId)},
	    {tr("TCP port"), facts.header.tcpPort == 0 ? tr("not known") : QString::number(facts.header.tcpPort)},
	    {tr("Word order"), modbus_rows::wordOrderWords(facts.header.wordOrder)},
	    {tr("Map hash"), QStringLiteral("0x%1").arg(facts.header.mapHash, 16, 16, QLatin1Char('0'))},
	    {tr("Descriptor"), QStringLiteral("0x%1").arg(facts.header.fingerprint, 16, 16, QLatin1Char('0'))},
	    {tr("Values"), QString::number(rows.size())}};
	static constexpr std::array<int, 16> mapWidths{16, 40};
	sheets.append({tr("Map"), sheet({tr("Fact"), tr("Value")}, map, nullptr, &mapWidths), map.size()});
	const std::array<std::pair<wire::Table, QString>, 4> tables{
	    {{wire::Table::Coil, tr("Coils")},
	     {wire::Table::DiscreteInput, tr("Discrete inputs")},
	     {wire::Table::Input, tr("Input registers")},
	     {wire::Table::Holding, tr("Holding registers")}}};
	for (const auto& [table, name] : tables) {
		QVector<QStringList> body;
		for (const auto& row : rows)
			if (row.table == table)
				body.append(cells(row));
		if (!body.isEmpty())
			sheets.append({name, sheet(columns(), body, &numericColumn, &columnWidth), body.size()});
	}

	QString types = QStringLiteral(
	    "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
	    "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
	    "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
	    "<Default Extension=\"xml\" ContentType=\"application/xml\"/>"
	    "<Override PartName=\"/xl/workbook.xml\" "
	    "ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml\"/>"
	    "<Override PartName=\"/xl/styles.xml\" "
	    "ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.styles+xml\"/>");
	QString workbook = QStringLiteral(
	    "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
	    "<workbook xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\" "
	    "xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\"><sheets>");
	QString relations = QStringLiteral(
	    "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
	    "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">");
	QString filters;
	QVector<Entry> entries;
	for (int i = 0; i < sheets.size(); ++i) {
		const auto n = i + 1;
		types += QStringLiteral("<Override PartName=\"/xl/worksheets/sheet%1.xml\" "
		                        "ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml\"/>")
		             .arg(n);
		workbook += QStringLiteral("<sheet name=\"%1\" sheetId=\"%2\" r:id=\"rId%2\"/>").arg(xml(sheets[i].name)).arg(n);
		relations += QStringLiteral("<Relationship Id=\"rId%1\" "
		                            "Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet\" "
		                            "Target=\"worksheets/sheet%1.xml\"/>")
		                 .arg(n);
		// The table sheets' filters, as Excel records them.
		if (i > 0)
			filters += QStringLiteral("<definedName name=\"_xlnm._FilterDatabase\" localSheetId=\"%1\" "
			                          "hidden=\"1\">'%2'!$A$1:$%3$%4</definedName>")
			               .arg(i)
			               .arg(xml(sheets[i].name), letters(int(columns().size()) - 1))
			               .arg(sheets[i].rows + 1);
		entries.append({QStringLiteral("xl/worksheets/sheet%1.xml").arg(n), sheets[i].body.toUtf8()});
	}
	types += QStringLiteral("</Types>");
	workbook += QStringLiteral("</sheets>");
	if (!filters.isEmpty())
		workbook += QStringLiteral("<definedNames>") + filters + QStringLiteral("</definedNames>");
	workbook += QStringLiteral("</workbook>");
	relations += QStringLiteral("<Relationship Id=\"rId%1\" "
	                            "Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles\" "
	                            "Target=\"styles.xml\"/></Relationships>")
	                 .arg(sheets.size() + 1);
	const auto styles = QStringLiteral(
	    "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
	    "<styleSheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\">"
	    "<fonts count=\"2\"><font><sz val=\"11\"/><name val=\"Calibri\"/></font>"
	    "<font><b/><sz val=\"11\"/><name val=\"Calibri\"/></font></fonts>"
	    "<fills count=\"2\"><fill><patternFill patternType=\"none\"/></fill>"
	    "<fill><patternFill patternType=\"gray125\"/></fill></fills>"
	    "<borders count=\"1\"><border><left/><right/><top/><bottom/><diagonal/></border></borders>"
	    "<cellStyleXfs count=\"1\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\"/></cellStyleXfs>"
	    "<cellXfs count=\"2\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\" xfId=\"0\"/>"
	    "<xf numFmtId=\"0\" fontId=\"1\" fillId=\"0\" borderId=\"0\" xfId=\"0\" applyFont=\"1\"/></cellXfs>"
	    "<cellStyles count=\"1\"><cellStyle name=\"Normal\" xfId=\"0\" builtinId=\"0\"/></cellStyles>"
	    "</styleSheet>");
	const auto root = QStringLiteral(
	    "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
	    "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
	    "<Relationship Id=\"rId1\" "
	    "Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" "
	    "Target=\"xl/workbook.xml\"/></Relationships>");
	QVector<Entry> parts{{QStringLiteral("[Content_Types].xml"), types.toUtf8()},
	                     {QStringLiteral("_rels/.rels"), root.toUtf8()},
	                     {QStringLiteral("xl/workbook.xml"), workbook.toUtf8()},
	                     {QStringLiteral("xl/_rels/workbook.xml.rels"), relations.toUtf8()},
	                     {QStringLiteral("xl/styles.xml"), styles.toUtf8()}};
	parts += entries;
	return zip(parts, facts.when);
}

QVariantMap save(const modbus_rows::Map& map, const QString& device, const QString& scope, const QUrl& file,
                 const QString& format)
{
	QVariantMap out{{QStringLiteral("saved"), false}};
	if (!map.problem.isEmpty()) {
		out[QStringLiteral("error")] = tr("The Modbus map cannot be read: %1.").arg(map.problem);
		return out;
	}
	const auto rows = modbus_rows::under(map.rows, scope);
	if (rows.isEmpty()) {
		out[QStringLiteral("error")] = scope.isEmpty() ? tr("The Modbus map serves nothing.")
		                                               : tr("The Modbus map serves nothing under %1.").arg(scope);
		return out;
	}
	const auto path = file.isLocalFile() ? file.toLocalFile() : file.toString();
	if (path.isEmpty()) {
		out[QStringLiteral("error")] = tr("No file was chosen.");
		return out;
	}
	const Facts facts{device, scope, QDateTime::currentDateTime(), map.header};
	const auto bytes = format == QLatin1String("csv") ? csv(rows, facts) : xlsx(rows, facts);
	QSaveFile saved(path);
	if (!saved.open(QIODevice::WriteOnly) || saved.write(bytes) != bytes.size() || !saved.commit()) {
		out[QStringLiteral("error")] =
		    tr("%1 could not be written: %2.").arg(QDir::toNativeSeparators(path), saved.errorString());
		return out;
	}
	out[QStringLiteral("saved")] = true;
	out[QStringLiteral("values")] = int(rows.size());
	out[QStringLiteral("path")] = QDir::toNativeSeparators(path);
	return out;
}

QString fileName(const QString& device, const QDate& date, const QString& suffix)
{
	auto name = device.trimmed().toLower();
	// Letters and digits of every script stay. What a file system refuses, or an address would take for its own, goes, and so do spaces.
	static const QRegularExpression refused(QStringLiteral("[^\\p{L}\\p{M}\\p{N}._-]+")), edges(QStringLiteral("^[-.]+|[-.]+$"));
	name.replace(refused, QStringLiteral("-"));
	name.remove(edges);
	if (name.isEmpty())
		name = QStringLiteral("device");
	return QStringLiteral("%1-modbus-%2.%3").arg(name.left(64), date.toString(Qt::ISODate), suffix);
}

QByteArray zip(const QVector<Entry>& entries, const QDateTime& when)
{
	const auto local = when.isValid() ? when.toLocalTime() : QDateTime::currentDateTime();
	const auto date = local.date();
	const auto time = local.time();
	const std::uint32_t dosTime = std::uint32_t(time.hour() << 11 | time.minute() << 5 | time.second() / 2);
	const std::uint32_t dosDate = std::uint32_t(std::max(0, date.year() - 1980) << 9 | date.month() << 5 | date.day());
	QByteArray out, directory;
	for (const auto& entry : entries) {
		const auto name = entry.name.toUtf8();
		const auto crc = crc32(entry.bytes);
		const auto offset = std::uint32_t(out.size());
		put(out, 0x04034b50u, 4);
		put(out, 20, 2);     // version needed
		put(out, 0x0800, 2); // UTF-8 names
		put(out, 0, 2);      // stored
		put(out, dosTime, 2);
		put(out, dosDate, 2);
		put(out, crc, 4);
		put(out, std::uint32_t(entry.bytes.size()), 4);
		put(out, std::uint32_t(entry.bytes.size()), 4);
		put(out, std::uint32_t(name.size()), 2);
		put(out, 0, 2);
		out += name;
		out += entry.bytes;
		put(directory, 0x02014b50u, 4);
		put(directory, 20, 2);
		put(directory, 20, 2);
		put(directory, 0x0800, 2);
		put(directory, 0, 2);
		put(directory, dosTime, 2);
		put(directory, dosDate, 2);
		put(directory, crc, 4);
		put(directory, std::uint32_t(entry.bytes.size()), 4);
		put(directory, std::uint32_t(entry.bytes.size()), 4);
		put(directory, std::uint32_t(name.size()), 2);
		put(directory, 0, 2); // extra
		put(directory, 0, 2); // comment
		put(directory, 0, 2); // disk
		put(directory, 0, 2); // internal attributes
		put(directory, 0, 4); // external attributes
		put(directory, offset, 4);
		directory += name;
	}
	const auto start = std::uint32_t(out.size());
	out += directory;
	put(out, 0x06054b50u, 4);
	put(out, 0, 2);
	put(out, 0, 2);
	put(out, std::uint32_t(entries.size()), 2);
	put(out, std::uint32_t(entries.size()), 2);
	put(out, std::uint32_t(directory.size()), 4);
	put(out, start, 4);
	put(out, 0, 2);
	return out;
}

QVector<Entry> unzip(const QByteArray& bytes)
{
	QVector<Entry> out;
	qsizetype at = 0;
	while (at + 30 <= bytes.size() && little(bytes, at, 4) == 0x04034b50u) {
		if (little(bytes, at + 8, 2) != 0)
			return {};
		const auto crc = little(bytes, at + 14, 4);
		const auto size = qsizetype(little(bytes, at + 18, 4));
		const auto nameSize = qsizetype(little(bytes, at + 26, 2));
		const auto extra = qsizetype(little(bytes, at + 28, 2));
		const auto data = at + 30 + nameSize + extra;
		if (data + size > bytes.size())
			return {};
		Entry entry{QString::fromUtf8(bytes.mid(at + 30, nameSize)), bytes.mid(data, size)};
		if (crc32(entry.bytes) != crc)
			return {};
		out.append(std::move(entry));
		at = data + size;
	}
	return out;
}
} // namespace telemetry::ux::modbus_export
