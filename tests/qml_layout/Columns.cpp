// Columns the user arranges (CO-1, the client's doc/COLUMNS_IN_EVERY_VIEW.md):
// the model - order past no anchor, widths to a 64th of an em, shown and hidden,
// Reset as one undo step - kept by key in the store and read back by the next
// panel of the key, a column the panel no longer has dropped and a new one
// put at its default place. MIT.
#include <Telemetry/UX/ColumnArrangement.hpp>
#include <Telemetry/UX/UndoHistory.hpp>
#include <QtCore/QCoreApplication>
#include <QtGui/QGuiApplication>
#include <cstdio>
#include <stdexcept>
#include <string>

namespace {
unsigned checks = 0;
#define CHECK(condition)                                                                                               \
	do {                                                                                                               \
		++checks;                                                                                                      \
		if (!(condition))                                                                                              \
			throw std::runtime_error(std::string("line ") + std::to_string(__LINE__) + ": " #condition);                \
	} while (false)

namespace ux = telemetry::ux;

QVariantMap column(const char* id, const char* kind, const char* anchor = "", bool optional = false,
                   bool shown = true)
{
	return {{QStringLiteral("id"), QString::fromLatin1(id)},       {QStringLiteral("title"), QString::fromLatin1(id)},
	        {QStringLiteral("kind"), QString::fromLatin1(kind)},   {QStringLiteral("anchor"), QString::fromLatin1(anchor)},
	        {QStringLiteral("optional"), optional},                {QStringLiteral("shown"), shown}};
}

// A Watchlist's columns: the tree's Name first, the remove button last.
QVariantList watchColumns()
{
	return {column("name", "name", "start"),       column("value", "number"),
	        column("type", "text", "", true),       column("access", "glyph", "", true),
	        column("status", "text", "", true),     column("minimum", "number", "", true, false),
	        column("remove", "action", "end")};
}

QStringList ids(std::initializer_list<const char*> list)
{
	QStringList out;
	for (const auto* id : list)
		out << QString::fromLatin1(id);
	return out;
}

void model()
{
	ux::ColumnArrangement layout;
	layout.setColumns(watchColumns());
	CHECK(layout.order() == ids({"name", "value", "type", "access", "status", "minimum", "remove"}));
	CHECK(!layout.touched() && layout.widthEms(QStringLiteral("value")) < 0);
	// Moves: never past an anchor, an anchor never moves.
	CHECK(layout.move(QStringLiteral("value"), 3));
	CHECK(layout.order() == ids({"name", "type", "access", "value", "status", "minimum", "remove"}) && layout.touched());
	CHECK(layout.move(QStringLiteral("status"), 0));
	CHECK(layout.order().first() == QStringLiteral("name") && layout.order().at(1) == QStringLiteral("status"));
	CHECK(layout.move(QStringLiteral("type"), 99) &&
	      layout.order() == ids({"name", "status", "access", "value", "minimum", "type", "remove"}));
	CHECK(!layout.move(QStringLiteral("name"), 3) && !layout.move(QStringLiteral("remove"), 1) &&
	      !layout.canMove(QStringLiteral("name")) && layout.canMove(QStringLiteral("type")));
	CHECK(layout.moveBy(QStringLiteral("type"), -1) && !layout.moveBy(QStringLiteral("status"), -1));
	CHECK(layout.order() == ids({"name", "status", "access", "value", "type", "minimum", "remove"}));
	// Widths: to a 64th of an em, so a dragged line stays under the pointer,
	// and a glyph's too (CO-2); never for an action; fit gives it back.
	CHECK(layout.setWidthEms(QStringLiteral("type"), 7.38) && layout.widthEms(QStringLiteral("type")) == 472.0 / 64);
	CHECK(layout.setWidthEms(QStringLiteral("access"), 4) && layout.widthEms(QStringLiteral("access")) == 4 &&
	      layout.fit(QStringLiteral("access")));
	CHECK(!layout.setWidthEms(QStringLiteral("remove"), 4) &&
	      !layout.setWidthEms(QStringLiteral("value"), 0) && !layout.setWidthEms(QStringLiteral("nope"), 4));
	CHECK(layout.setWidthEms(QStringLiteral("name"), 900) && layout.widthEms(QStringLiteral("name")) == 200);
	CHECK(layout.fit(QStringLiteral("name")) && layout.widthEms(QStringLiteral("name")) < 0 &&
	      !layout.fit(QStringLiteral("name")));
	// Shown and hidden: only an optional column; the user's word over the panel's.
	CHECK(!layout.setShown(QStringLiteral("value"), false) && !layout.setShown(QStringLiteral("name"), false));
	CHECK(layout.setShown(QStringLiteral("minimum"), true) && layout.visibility(QStringLiteral("minimum")) == QStringLiteral("shown") &&
	      layout.shownWhen(QStringLiteral("minimum"), false));
	CHECK(layout.setShown(QStringLiteral("access"), false) && !layout.shownWhen(QStringLiteral("access"), true) &&
	      layout.shownWhen(QStringLiteral("type"), true) && !layout.shownWhen(QStringLiteral("type"), false));
	const auto optional = layout.optionalColumns({{QStringLiteral("status"), false}});
	CHECK(optional.size() == 4 && optional.at(0).toMap().value(QStringLiteral("id")) == QStringLiteral("type") &&
	      optional.at(0).toMap().value(QStringLiteral("shown")).toBool() &&
	      !optional.at(1).toMap().value(QStringLiteral("shown")).toBool() &&
	      !optional.at(2).toMap().value(QStringLiteral("shown")).toBool() &&
	      optional.at(3).toMap().value(QStringLiteral("shown")).toBool());
	// The state as a map and back, an unknown version as nothing.
	const auto state = layout.state();
	ux::ColumnArrangement copy;
	copy.setColumns(watchColumns());
	CHECK(copy.restore(state) && copy.state() == state);
	CHECK(copy.restore({{QStringLiteral("version"), 99}, {QStringLiteral("order"), ids({"value"})}}) && !copy.touched());
}

void undo()
{
	ux::UndoHistory history;
	ux::ColumnStore::instance()->setHistory(&history);
	ux::ColumnArrangement layout;
	layout.setColumns(watchColumns());
	CHECK(!layout.reset());
	CHECK(layout.move(QStringLiteral("value"), 4) && layout.setWidthEms(QStringLiteral("type"), 9) &&
	      layout.setShown(QStringLiteral("minimum"), true));
	const auto arranged = layout.state();
	CHECK(layout.reset() && !layout.touched() && history.canUndo());
	CHECK(history.undo() && layout.state() == arranged && layout.widthEms(QStringLiteral("type")) == 9);
	CHECK(history.redo() && !layout.touched());
	ux::ColumnStore::instance()->setHistory(nullptr);
}

void kept()
{
	auto* store = ux::ColumnStore::instance();
	store->setLayouts({});
	{
		ux::ColumnArrangement layout;
		layout.setKey(QStringLiteral("watchlist.list"));
		layout.setColumns(watchColumns());
		CHECK(store->layout(QStringLiteral("watchlist.list")).isEmpty());
		CHECK(layout.move(QStringLiteral("value"), 4) && layout.setWidthEms(QStringLiteral("type"), 6));
		CHECK(store->layout(QStringLiteral("watchlist.list")).value(QStringLiteral("order")).toStringList() == layout.order());
	}
	// The next panel of the key reads it back; another key starts as the panel's.
	ux::ColumnArrangement again;
	again.setColumns(watchColumns());
	again.setKey(QStringLiteral("watchlist.list"));
	CHECK(again.order().at(4) == QStringLiteral("value") && again.widthEms(QStringLiteral("type")) == 6);
	ux::ColumnArrangement other;
	other.setKey(QStringLiteral("watchlist.tree"));
	other.setColumns(watchColumns());
	CHECK(!other.touched());
	// The panel without its access column, with a new unit column after value.
	QVariantList changed = watchColumns();
	changed.removeAt(3);
	changed.insert(2, column("unit", "text", "", true));
	ux::ColumnArrangement changedPanel;
	changedPanel.setKey(QStringLiteral("watchlist.list"));
	changedPanel.setColumns(changed);
	CHECK(changedPanel.order() == ids({"name", "type", "status", "value", "unit", "minimum", "remove"}));
	// Back to the panel's: the key is forgotten. The host's layouts set anew
	// reach every layout of their key.
	CHECK(again.reset() && store->layout(QStringLiteral("watchlist.list")).isEmpty());
	store->setLayouts({{QStringLiteral("watchlist.tree"),
	                    QVariantMap{{QStringLiteral("version"), 1},
	                                {QStringLiteral("order"), ids({"name", "status", "value"})}}}});
	// The columns the kept order lacks come after their default predecessor.
	CHECK(other.order() == ids({"name", "status", "minimum", "value", "type", "access", "remove"}));
	store->setLayouts({});
	CHECK(!other.touched());
}
} // namespace

int main(int argc, char** argv)
{
	QGuiApplication app(argc, argv);
	try {
		model();
		undo();
		kept();
	} catch (const std::exception& error) {
		std::fprintf(stderr, "Columns check failed after %u checks: %s\n", checks, error.what());
		return 1;
	}
	std::printf("Columns checks=%u warnings=0\n", checks);
	return 0;
}
