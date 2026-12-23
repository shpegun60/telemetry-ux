// DE-2: a value's unit and range in sight where it is typed, in Details and in
// the Batch, over a device that declares them (UnitsFixture). Included by
// main.cpp after its helpers. TELEMETRY_UNITS_SHOTS names a folder for
// pictures. MIT.

namespace {
struct UnitsBench {
	Harness h{units_fixture::model.view(), units_fixture::descriptorBytes};
	std::unique_ptr<Provider> p;
	QQmlEngine engine;
	std::unique_ptr<QObject> root;
	QQuickWindow* window = nullptr;

	explicit UnitsBench(const char* qml)
	{
		units_fixture::device = {};
		giveSchema(h);
		p = std::make_unique<Provider>(h.binding.get());
		p->setAllowMutations(true);
		engine.rootContext()->setContextProperty(QStringLiteral("fieldProvider"), p.get());
		QQmlComponent component{&engine};
		component.setData(qml, QUrl{QStringLiteral("qrc:/Units.qml")});
		if (component.isError())
			std::fprintf(stderr, "%s\n", qPrintable(component.errorString()));
		root.reset(component.create());
		window = qobject_cast<QQuickWindow*>(root.get());
		CHECK(window);
		settle();
	}
	static void settle()
	{
		for (int i = 0; i < 5; ++i) {
			events();
			QTest::qWait(30);
		}
	}
	void pick(const char* name)
	{
		select(*p, name);
		settle();
		h.pump();
		settle();
	}
	void shot(const QString& name)
	{
		const auto folder = qEnvironmentVariable("TELEMETRY_UNITS_SHOTS");
		if (!folder.isEmpty())
			CHECK(window->grabWindow().save(folder + QLatin1Char('/') + name + QStringLiteral(".png")));
	}
};

const char* const detailsWindow = R"qml(import QtQuick
import QtQuick.Window
import Telemetry.UX
Window { width: 690; height: 640; visible: true; color: Theme.surfaceWindow
    EndpointPanel { objectName: "panel"; anchors.fill: parent; provider: fieldProvider }
})qml";

double token(QQmlEngine& engine, const char* name)
{
	QQmlComponent component{&engine};
	component.setData(QByteArray("import QtQml\nimport Telemetry.UX\nQtObject { property real v: Type.") + name + " }",
	                  QUrl{QStringLiteral("qrc:/Token.qml")});
	std::unique_ptr<QObject> made{component.create()};
	CHECK(made);
	return made->property("v").toDouble();
}

// The row of a table whose name is given; a null when there is none.
QQuickItem* valueRowNamed(QQuickItem* panel, const char* rows, const QString& name)
{
	for (auto* row : allItems(panel, QString::fromLatin1(rows)))
		if (row->property("cellName").toString() == name)
			return row;
	return nullptr;
}

QQuickItem* needRow(QQuickItem* panel, const char* rows, const QString& name)
{
	auto* row = valueRowNamed(panel, rows, name);
	if (!row) {
		std::fprintf(stderr, "No row %s %s; there are:", rows, qPrintable(name));
		for (auto* each : allItems(panel, QString::fromLatin1(rows)))
			std::fprintf(stderr, " %s", qPrintable(each->property("cellName").toString()));
		std::fprintf(stderr, "\n");
	}
	CHECK(row);
	return row;
}

QQuickItem* cellOf(QQuickItem* row)
{
	auto* cell = qvariant_cast<QQuickItem*>(row->property("valueItem"));
	CHECK(cell);
	return cell;
}

QString attachedText(QQuickItem* item, const char* expression)
{
	QQmlExpression read(qmlContext(item), item, QString::fromLatin1(expression));
	return read.evaluate().toString();
}

// Every value's cell, frame, unit and column title: where each stands.
QStringList geometry(QQuickItem* panel)
{
	QStringList out;
	for (const char* name : {"tableHeadingValue", "tableHeadingRange", "tableHeadingType", "valueCell", "responseCell",
	                         "valueFrame", "valueUnit", "detailCellRange", "detailCellType"})
		for (auto* item : allItems(panel, QString::fromLatin1(name))) {
			const auto at = item->mapToItem(panel, QPointF{});
			out << QStringLiteral("%1 %2 %3").arg(QLatin1String(name)).arg(at.x()).arg(item->width());
		}
	out.sort();
	return out;
}

// "Copy value" from the row's menu: the text on the clipboard, or nothing
// when the row does not offer it.
std::optional<QString> copyValue(UnitsBench& bench, QQuickItem* panel, QQuickItem* row)
{
	if (!row)
		return std::nullopt;
	auto* table = row->property("tree").value<QObject*>();
	CHECK(table);
	const QVariant view = QVariant::fromValue(table);
	const QVariant at = row->property("row");
	CHECK(QMetaObject::invokeMethod(panel, "openMenu", Q_ARG(QVariant, view), Q_ARG(QVariant, at),
	                                Q_ARG(QVariant, QVariant(4)), Q_ARG(QVariant, QVariant(4))));
	UnitsBench::settle();
	auto* item = panel->findChild<QObject*>(QStringLiteral("detailsCopyValue"));
	CHECK(item);
	if (!item)
		return std::nullopt;
	QGuiApplication::clipboard()->setText(QStringLiteral("nothing copied"));
	std::optional<QString> out;
	if (item->property("offered").toBool()) {
		CHECK(item->property("text").toString() == QStringLiteral("Copy value"));
		CHECK(QMetaObject::invokeMethod(item, "triggered"));
		out = QGuiApplication::clipboard()->text();
	}
	auto* menu = panel->findChild<QObject*>(QStringLiteral("detailsRowMenu"));
	CHECK(menu && QMetaObject::invokeMethod(menu, "close"));
	UnitsBench::settle();
	Q_UNUSED(bench)
	return out;
}
} // namespace

// Slice 1: the unit beside the dash, rows that stand still, the frame with
// room on both sides, the Batch row's units and Copy value.
static void unitsInSight()
{
	{
		UnitsBench bench{detailsWindow};
		auto* panel = control(bench.window->contentItem(), "panel");
		const auto tight = token(bench.engine, "tight");
		bench.pick("Scale");
		auto* result = needRow(panel, "responseRow", QStringLiteral("result"));
		auto* answer = cellOf(result);
		auto* unit = visibleItem(answer, QStringLiteral("valueUnit"));
		CHECK(unit && unit->property("text").toString() == QStringLiteral("V"));
		auto* shown = visibleItem(answer, QStringLiteral("valueText"));
		CHECK(shown && shown->property("text").toString() == QStringLiteral("\u2013"));
		CHECK(attachedText(shown, "Accessible.name") == QStringLiteral("not read, unit V"));
		const auto before = geometry(panel);
		bench.shot(QStringLiteral("scale-before"));
		CHECK(bench.p->callService());
		bench.h.pump();
		bench.settle();
		CHECK(visibleItem(cellOf(needRow(panel, "responseRow", QStringLiteral("result"))), QStringLiteral("valueText"))
		          ->property("text").toString() == QStringLiteral("0"));
		const auto after = geometry(panel);
		if (before != after)
			std::fprintf(stderr, "Before: %s\nAfter: %s\n", qPrintable(before.join(QStringLiteral("; "))),
			             qPrintable(after.join(QStringLiteral("; "))));
		CHECK(before == after);
		bench.shot(QStringLiteral("scale-after"));

		// The frame keeps a gap to the figures and to an enum's words.
		bench.pick("Exact");
		for (const char* name : {"most", "least"}) {
			auto* cell = cellOf(needRow(panel, "valueRow", QString::fromLatin1(name)));
			auto* frame = visibleItem(cell, QStringLiteral("valueFrame"));
			auto* text = visibleItem(cell, QStringLiteral("valueText"));
			CHECK(frame && text);
			const auto frameLeft = frame->mapToItem(panel, QPointF{}).x();
			const auto frameRight = frameLeft + frame->width();
			const auto inkWidth = text->property("contentWidth").toDouble();
			const auto textRight = text->mapToItem(panel, QPointF{text->width(), 0}).x();
			CHECK(!text->property("truncated").toBool());
			CHECK(textRight - inkWidth - frameLeft > tight - 0.5 && frameRight - textRight > tight - 0.5);
		}

		// Copy value: the bare number, exact enough to come back to its bits.
		const auto copied = [&](const char* name) {
			return copyValue(bench, panel, needRow(panel, "valueRow", QString::fromLatin1(name)));
		};
		const auto sum = copied("sum"), tenth = copied("tenth"), big = copied("big"), nothing = copied("nothing");
		CHECK(sum && *sum == QStringLiteral("0.30000000000000004"));
		CHECK(tenth && *tenth == QStringLiteral("0.1"));
		CHECK(big && *big == QStringLiteral("9007199254740993"));
		CHECK(nothing && *nothing == QStringLiteral("NaN"));
		CHECK(!copyValue(bench, panel, valueRowNamed(panel, "valueRow", QStringLiteral("Exact"))));
		const auto exact = units_fixture::device.exact;
		units_fixture::device.exact = {1, 1, 1, 1};
		CHECK(bench.p->refresh());
		bench.h.pump();
		bench.settle();
		CHECK(bench.p->beginEdit());
		CHECK(edit(*bench.p, "sum", qPrintable(*sum)) && edit(*bench.p, "tenth", qPrintable(*tenth)));
		CHECK(edit(*bench.p, "big", qPrintable(*big)) && edit(*bench.p, "nothing", qPrintable(*nothing)));
		CHECK(bench.p->apply());
		bench.h.pump();
		bench.settle();
		const auto& now = units_fixture::device.exact;
		CHECK(std::bit_cast<std::uint64_t>(now.sum) == std::bit_cast<std::uint64_t>(exact.sum));
		CHECK(std::bit_cast<std::uint32_t>(now.tenth) == std::bit_cast<std::uint32_t>(exact.tenth));
		CHECK(now.big == exact.big && std::isnan(now.nothing));

		// Not on a dash; a reply has it after a call.
		bench.pick("Measure");
		CHECK(copyValue(bench, panel, needRow(panel, "valueRow", QStringLiteral("Samples"))) == QStringLiteral("0"));
		bench.pick("Edges");
		CHECK(copyValue(bench, panel, needRow(panel, "valueRow", QStringLiteral("from"))) == QStringLiteral("5"));
		bench.pick("Config");
		CHECK(copyValue(bench, panel, needRow(panel, "valueRow", QStringLiteral("Enabled"))) == QStringLiteral("true"));
		bench.p->endpoints();
		bench.pick("Calibration");
		// A grid row's: the current cell's, under its open array.
		auto* gains = needRow(panel, "valueRow", QStringLiteral("Gains"));
		CHECK(QMetaObject::invokeMethod(gains->property("tree").value<QObject*>(), "expand",
		                                Q_ARG(int, gains->property("row").toInt())));
		bench.settle();
		auto* grid = needRow(panel, "valueRow", QStringLiteral("[0]"));
		auto* table = grid->property("tree").value<QObject*>();
		CHECK(table->setProperty("gridColumn", 2));
		CHECK(copyValue(bench, panel, grid) == QStringLiteral("1.5"));
	}
	{
		UnitsBench bench{detailsWindow};
		auto* panel = control(bench.window->contentItem(), "panel");
		select(*bench.p, "Scale");
		bench.settle();
		CHECK(!copyValue(bench, panel, needRow(panel, "responseRow", QStringLiteral("result"))));
		CHECK(bench.p->callService());
		bench.h.pump();
		bench.settle();
		CHECK(copyValue(bench, panel, needRow(panel, "responseRow", QStringLiteral("result"))) == QStringLiteral("0"));
	}
	CHECK(warnings == 0);
}

namespace {
// The Range column's cells of the rows named, as shown: "name=text"; a row
// whose cell is not there says "-".
QString ranges(QQuickItem* panel, std::initializer_list<const char*> names, const char* rows = "valueRow")
{
	QStringList out;
	for (const char* name : names) {
		auto* cell = visibleItem(needRow(panel, rows, QString::fromLatin1(name)), QStringLiteral("detailCellRange"));
		out << QString::fromLatin1(name) + QLatin1Char('=') +
		           (cell ? cell->property("text").toString() : QStringLiteral("-"));
		CHECK(!cell || !cell->property("truncated").toBool());
	}
	return out.join(QLatin1Char('|'));
}

QQuickItem* valueHeader(QQuickItem* panel)
{
	auto* header = visibleItem(panel, QStringLiteral("valueTableHeader"));
	CHECK(header);
	return header;
}

// Which columns the value table shows.
QString headings(QQuickItem* panel)
{
	QStringList out;
	auto* header = valueHeader(panel);
	for (const char* name : {"Name", "Value", "Range", "Type"})
		if (header && visibleItem(header, QStringLiteral("tableHeading") + QLatin1String(name)))
			out << QString::fromLatin1(name);
	return out.join(QLatin1Char(','));
}

void toggleColumn(UnitsBench& bench, QQuickItem* panel, const char* column)
{
	auto* header = visibleItem(valueHeader(panel), QStringLiteral("detailColumnHeader"));
	CHECK(header);
	if (!header)
		return;
	CHECK(QMetaObject::invokeMethod(header, "openMenu", Q_ARG(QVariant, 1)));
	bench.settle();
	auto* item = bench.window->contentItem()->window()->findChild<QObject*>(QStringLiteral("columnMenuShow_") +
	                                                                       QLatin1String(column));
	if (!item)
		for (auto* each : allItems(bench.window->contentItem(), QStringLiteral("columnMenuShow_") + QLatin1String(column)))
			item = each;
	CHECK(item);
	if (item)
		CHECK(QMetaObject::invokeMethod(item, "triggered"));
	auto* menu = header->findChild<QObject*>(QStringLiteral("columnHeaderMenu"));
	CHECK(menu && QMetaObject::invokeMethod(menu, "close"));
	bench.settle();
}

QString tip(QQuickItem* row)
{
	auto* found = row->findChild<QObject*>(QStringLiteral("valueToolTip"));
	CHECK(found);
	return found ? found->property("text").toString() : QString{};
}
} // namespace

// Slice 2: the Range column, its words, when it gives way and what says it then.
static void rangeColumn()
{
	const auto width = [](UnitsBench& bench, int px) {
		bench.window->setWidth(px);
		bench.settle();
	};
	{
		UnitsBench bench{detailsWindow};
		auto* panel = control(bench.window->contentItem(), "panel");
		bench.pick("Edges");
		CHECK(headings(panel) == QStringLiteral("Name,Value,Range,Type"));
		CHECK(ranges(panel, {"below", "above", "plain", "from", "whole"}) ==
		      QString::fromUtf8("below=≤ 300|above=≥ 0|plain=0 to 300|from=≥ 5|whole="));
		auto* cell = visibleItem(needRow(panel, "valueRow", QStringLiteral("plain")), QStringLiteral("detailCellRange"));
		CHECK(cell && attachedText(cell, "String(color) === String(Theme.textSecondary)") == QStringLiteral("true"));
		CHECK(cell && attachedText(cell, "font.family === Type.fixedFamily") == QStringLiteral("true"));
		bench.shot(QStringLiteral("edges-690"));

		// No range anywhere: no column. A range as wide as the type: none either,
		// and the tooltip says it as declared.
		bench.pick("Exact");
		CHECK(headings(panel) == QStringLiteral("Name,Value,Type"));
		bench.pick("Whole");
		CHECK(headings(panel) == QStringLiteral("Name,Value,Type"));
		CHECK(tip(needRow(panel, "valueRow", QStringLiteral("any")))
		          .contains(QStringLiteral("Range -2147483648 to 2147483647")));

		// The widths of the design.
		bench.pick("Config");
		for (const int px : {1200, 690}) {
			width(bench, px);
			CHECK(headings(panel) == QStringLiteral("Name,Value,Range,Type"));
			CHECK(ranges(panel, {"Gain", "Enabled", "SamplePeriodMs"}) ==
			      QStringLiteral("Gain=0 to 10|Enabled=|SamplePeriodMs=1 to 60000"));
		}
		bench.shot(QStringLiteral("config-690"));
		// The form gives a long name its room while the pane has some.
		for (auto* name : allItems(panel, QStringLiteral("detailCellName")))
			CHECK(!name->property("truncated").toBool());
		width(bench, 420);
		CHECK(headings(panel) == QStringLiteral("Name,Value,Range"));
		CHECK(ranges(panel, {"Gain", "SamplePeriodMs"}) == QStringLiteral("Gain=0 to 10|SamplePeriodMs=1 to 60000"));
		bench.shot(QStringLiteral("config-420"));
		// What gave way is in the row's tooltip.
		auto said = tip(needRow(panel, "valueRow", QStringLiteral("Gain")));
		CHECK(said.contains(QStringLiteral("f32")) && said.contains(QStringLiteral("Range 0 to 10 V/V")));
		width(bench, 280);
		CHECK(headings(panel) == QStringLiteral("Name,Value"));
		said = tip(needRow(panel, "valueRow", QStringLiteral("Gain")));
		CHECK(said.contains(QStringLiteral("f32")) && said.contains(QStringLiteral("Range 0 to 10 V/V")));
		bench.shot(QStringLiteral("config-280"));
	}
	// A window of its own for each: a row the view keeps aside still tells the
	// Type column its width after another endpoint is picked.
	{
		UnitsBench bench{detailsWindow};
		auto* panel = control(bench.window->contentItem(), "panel");
		bench.pick("Scale");
		// All four stand from about here on; DejaVu needs 425 px for them.
		width(bench, 440);
		CHECK(headings(panel) == QStringLiteral("Name,Value,Range,Type"));
		bench.shot(QStringLiteral("scale-440"));
		width(bench, 690);
		// A reply has the column, before a call and after it.
		CHECK(ranges(panel, {"result"}, "responseRow") == QStringLiteral("result=0 to 300"));
		const auto before = geometry(panel);
		CHECK(bench.p->callService());
		bench.h.pump();
		bench.settle();
		CHECK(geometry(panel) == before);
		CHECK(!before.filter(QStringLiteral("detailCellRange")).isEmpty());
		bench.shot(QStringLiteral("scale-690"));

	}
	{
		UnitsBench bench{detailsWindow};
		auto* panel = control(bench.window->contentItem(), "panel");
		// An array: its range on a line under its name while open, in the
		// column folded; the column costs no cells.
		bench.pick("Calibration");
		auto* gains = needRow(panel, "valueRow", QStringLiteral("Gains"));
		CHECK(ranges(panel, {"Gains"}) == QStringLiteral("Gains=0 to 10"));
		CHECK(!visibleItem(gains, QStringLiteral("detailArrayRange")));
		auto* table = gains->property("tree").value<QObject*>();
		CHECK(QMetaObject::invokeMethod(table, "expand", Q_ARG(int, gains->property("row").toInt())));
		bench.settle();
		gains = needRow(panel, "valueRow", QStringLiteral("Gains"));
		auto* line = visibleItem(gains, QStringLiteral("detailArrayRange"));
		CHECK(line && line->property("text").toString() == QStringLiteral("Range 0 to 10 V/V · step 0.5"));
		CHECK(ranges(panel, {"Gains"}) == QStringLiteral("Gains="));
		const auto cells = [&] {
			QStringList out;
			for (auto* each : allItems(panel, QStringLiteral("gridCells")))
				out << QStringLiteral("%1x%2").arg(each->width()).arg(each->height());
			return out.join(QLatin1Char(' '));
		};
		const auto with = cells();
		bench.shot(QStringLiteral("calibration-690"));
		toggleColumn(bench, panel, "range");
		CHECK(headings(panel) == QStringLiteral("Name,Value,Type"));
		CHECK(!with.isEmpty() && cells() == with);
		// The open array's line is not the column's.
		CHECK(visibleItem(needRow(panel, "valueRow", QStringLiteral("Gains")), QStringLiteral("detailArrayRange")));

	}
	{
		// Hidden in Details, past the range is still said, the tooltip says
		// the range, and the Batch keeps its own choice.
		UnitsBench bench{detailsWindow};
		auto* panel = control(bench.window->contentItem(), "panel");
		auto* store = telemetry::ux::ColumnStore::instance();
		CHECK(!store->layout(QStringLiteral("details")).isEmpty() && store->layout(QStringLiteral("batch.item")).isEmpty());
		bench.pick("Config");
		units_fixture::device.config.SamplePeriodMs = 70000;
		CHECK(bench.p->refresh());
		bench.h.pump();
		bench.settle();
		auto* period = needRow(panel, "valueRow", QStringLiteral("SamplePeriodMs"));
		CHECK(period->property("valueBeyond").toString().contains(QStringLiteral("range")));
		CHECK(cellOf(period)->property("outOfRange").toBool());
		CHECK(tip(period).contains(QStringLiteral("Range 1 to 60000 ms")));
		bench.shot(QStringLiteral("config-past-hidden"));
		toggleColumn(bench, panel, "range");
		CHECK(headings(panel) == QStringLiteral("Name,Value,Range,Type"));
		// Chosen, it stays at any width.
		width(bench, 280);
		CHECK(headings(panel).contains(QStringLiteral("Range")));
		width(bench, 690);

		// A layout stored before there was a Range column.
		auto stored = store->layout(QStringLiteral("details"));
		auto order = stored.value(QStringLiteral("order")).toStringList();
		order.removeAll(QStringLiteral("range"));
		stored.insert(QStringLiteral("order"), order);
		stored.insert(QStringLiteral("shown"), QStringList{});
		stored.insert(QStringLiteral("hidden"), QStringList{QStringLiteral("type")});
		store->setLayouts({{QStringLiteral("details"), stored}});
		bench.settle();
		CHECK(headings(panel) == QStringLiteral("Name,Value,Range"));
		store->setLayouts({});
		bench.settle();
		CHECK(headings(panel) == QStringLiteral("Name,Value,Range,Type"));
	}
	CHECK(warnings == 0);
}
