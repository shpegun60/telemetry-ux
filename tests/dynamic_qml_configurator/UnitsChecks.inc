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
