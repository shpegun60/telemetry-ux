// The shared value cell alone (BA-4·0a), in a real QQuickWindow: a value until
// it is clicked or opened, one row tall with its editor; live text; the words
// for text that is no value, and only then; Escape puts back the value it had;
// leaving with no value puts back the last; Tab asks for the next cell; a
// choice is a combo as wide as its items; a locked or read-only cell never
// opens. No device, no provider. MIT.
#include <Telemetry/UX/QmlTypes.hpp>
#include <QtCore/QDir>
#include <QtGui/QGuiApplication>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlContext>
#include <QtQml/QQmlExpression>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtQuickControls2/QQuickStyle>
#include <QtTest/QTest>
#include <cmath>
#include <cstdio>
#include <functional>
#include <stdexcept>

namespace {
int checks = 0, warnings = 0;
void check(bool condition, const char* expression)
{
	++checks;
	if (!condition)
		throw std::runtime_error(expression);
}
#define CHECK(x) check(bool(x), #x)

QQuickItem* named(QQuickItem* root, const QString& name)
{
	if (root->objectName() == name)
		return root;
	for (auto* child : root->childItems())
		if (auto* found = named(child, name))
			return found;
	return nullptr;
}

void settle()
{
	QCoreApplication::processEvents();
	QTest::qWait(60);
}

QPoint centre(QQuickItem* item)
{
	return item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint();
}

// QTest has keyClicks for widgets only.
void typeText(QWindow* window, const QString& typed)
{
	for (const auto letter : typed.toLatin1())
		QTest::keyClick(window, letter);
}

// No choice cut: the closed box shows its whole text, and every row of its
// open list has room for its own.
bool choicesWhole(QQuickItem* combo)
{
	auto* shown = combo->property("contentItem").value<QQuickItem*>();
	if (!shown)
		return false;
	const qreal room = shown->width() - shown->property("leftPadding").toReal() - shown->property("rightPadding").toReal();
	if (shown->property("contentWidth").toReal() > room + 0.5)
		return false;
	auto* popup = combo->property("popup").value<QObject*>();
	auto* list = popup ? popup->property("contentItem").value<QQuickItem*>() : nullptr;
	auto* rows = list ? list->property("contentItem").value<QQuickItem*>() : nullptr;
	if (!rows)
		return false;
	int seen = 0;
	for (auto* row : rows->childItems()) {
		if (!row->property("availableWidth").isValid() || !row->isVisible())
			continue;
		++seen;
		if (row->property("implicitContentWidth").toReal() > row->property("availableWidth").toReal() + 0.5)
			return false;
	}
	return seen == combo->property("count").toInt();
}

QString text(QObject* object, const char* property = "text")
{
	return object->property(property).toString();
}
} // namespace

int main(int argc, char** argv)
{
	QGuiApplication app(argc, argv);
	QQuickStyle::setStyle(QStringLiteral("Basic"));
	// The C++ types (ToolIcon for the Viewer row's kind icon) as a host registers them.
	telemetry::ux::registerQmlTypes();
	qInstallMessageHandler([](QtMsgType type, const QMessageLogContext&, const QString& message) {
		if (type == QtWarningMsg || type == QtCriticalMsg || type == QtFatalMsg)
			++warnings;
		std::fprintf(stderr, "%s\n", qPrintable(message));
	});
	try {
		CHECK(argc > 1);
		QQmlApplicationEngine engine;
		engine.load(QUrl(QStringLiteral("qrc:/ValueCellStates.qml")));
		CHECK(!engine.rootObjects().isEmpty());
		auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
		CHECK(window && QTest::qWaitForWindowExposed(window));
		settle();
		auto* content = window->contentItem();
		auto* gain = named(content, QStringLiteral("gainCell"));
		auto* enabled = named(content, QStringLiteral("enabledCell"));
		auto* mode = named(content, QStringLiteral("modeCell"));
		auto* factor = named(content, QStringLiteral("factorCell"));
		auto* locked = named(content, QStringLiteral("lockedCell"));
		auto* readOnly = named(content, QStringLiteral("readOnlyCell"));
		auto* gainRow = window->findChild<QObject*>(QStringLiteral("gainRow"));
		auto* factorRow = window->findChild<QObject*>(QStringLiteral("factorRow"));
		auto* enabledRow = window->findChild<QObject*>(QStringLiteral("enabledRow"));
		auto* modeRow = window->findChild<QObject*>(QStringLiteral("modeRow"));
		CHECK(gain && enabled && mode && factor && locked && readOnly && gainRow && factorRow && enabledRow && modeRow);
		const int rowHeight = qRound(gain->height());
		// Every cell is one row tall, value or editor (spec C: 22 px at 100 %).
		for (auto* cell : {gain, enabled, mode, factor, locked, readOnly})
			CHECK(qAbs(cell->height() - rowHeight) < 1);
		CHECK(rowHeight >= 20 && rowHeight <= 24);
		// A value until opened: the text shows, no editor.
		auto* gainText = named(gain, QStringLiteral("valueText"));
		auto* gainEditor = named(gain, QStringLiteral("scalarEditor"));
		auto* gainCaption = named(gain, QStringLiteral("valueCaption"));
		CHECK(gainText && gainEditor && gainCaption);
		CHECK(gainText->isVisible() && text(gainText) == QStringLiteral("3") && !gainEditor->isVisible());
		// Numbers stand right; their glyph-free cell keeps the digits in place.
		CHECK(gainText->property("horizontalAlignment").toInt() == Qt::AlignRight);
		// Hover shows the pencil, in the gap after the value.
		auto* pencil = named(gain, QStringLiteral("valueEditGlyph"));
		QTest::mouseMove(window, QPoint(window->width() - 4, window->height() - 4));
		settle();
		CHECK(pencil && !pencil->isVisible());
		QTest::mouseMove(window, centre(gainText));
		settle();
		CHECK(pencil->isVisible());
		CHECK(pencil->mapToScene(QPointF(0, 0)).x() >= gain->mapToScene(QPointF(gain->width(), 0)).x() - 0.5);
		// A click opens it, one row tall, the text selected.
		QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(gainText));
		settle();
		CHECK(gain->property("open").toBool() && gainEditor->isVisible() && gainEditor->hasActiveFocus());
		CHECK(qAbs(gain->height() - rowHeight) < 1 && qAbs(gainEditor->height() - rowHeight) < 1);
		CHECK(text(gainEditor) == QStringLiteral("3"));
		CHECK(window->grabWindow().save(QDir(QString::fromLocal8Bit(argv[1])).filePath(QStringLiteral("value-cell-open.png"))));
		// Typing is live: a value goes into the row at once, no words.
		QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
		typeText(window, QStringLiteral("12"));
		settle();
		CHECK(text(gainRow) == QStringLiteral("12") && !gainCaption->isVisible());
		// Text that is no value: the row has the value from before the edit, not
		// the 12 of 12x; the caption says what the cell takes, in the error
		// colour, and the row grows for it.
		typeText(window, QStringLiteral("x"));
		settle();
		CHECK(text(gainRow) == QStringLiteral("3"));
		CHECK(gain->property("invalid").toBool() && gainCaption->isVisible());
		CHECK(text(gainCaption) == QStringLiteral("Enter a number from 0 to 255."));
		CHECK(gain->height() > rowHeight + 4);
		CHECK(window->grabWindow().save(QDir(QString::fromLocal8Bit(argv[1])).filePath(QStringLiteral("value-cell-invalid.png"))));
		// Enter on text that is no value is refused (WL-9 C2): the cell stays
		// open with its words, its border in the error colour, the row keeps the
		// value from before, and the refusal is said once; Ctrl+Enter too, never
		// going on to the owner.
		QTest::keyClick(window, Qt::Key_Return);
		settle();
		CHECK(gain->property("open").toBool() && gain->property("invalid").toBool() && gainCaption->isVisible());
		CHECK(gain->property("announced").toInt() == 1 &&
		      gain->property("lastAnnounced").toString() == QStringLiteral("Enter a number from 0 to 255."));
		QTest::keyClick(window, Qt::Key_Return, Qt::ControlModifier);
		settle();
		CHECK(gain->property("open").toBool() && gain->property("announced").toInt() == 2);
		CHECK(text(gainRow) == QStringLiteral("3") && gainRow->property("finishedByKey").toInt() == 0);
		// The text made a value again, Enter keeps it and closes.
		QTest::keyClick(window, Qt::Key_Backspace);
		settle();
		QTest::keyClick(window, Qt::Key_Return);
		settle();
		CHECK(!gain->property("open").toBool() && !gain->property("invalid").toBool());
		CHECK(text(gainRow) == QStringLiteral("12") && text(gainText) == QStringLiteral("12"));
		CHECK(gainRow->property("finishedByKey").toInt() == 1 && !gainCaption->isVisible());
		// Leaving with text that is no value puts the last value back and says
		// so, echoing the text, which is nowhere else then.
		CHECK(QMetaObject::invokeMethod(gain, "begin"));
		settle();
		typeText(window, QStringLiteral("12x"));
		settle();
		QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(named(content, QStringLiteral("elsewhere"))));
		settle();
		CHECK(!gain->property("open").toBool() && text(gainRow) == QStringLiteral("12"));
		CHECK(gainCaption->isVisible() && text(gainCaption) == QStringLiteral("Not changed: “12x” · Enter a number from 0 to 255."));
		// Opened again, the words go.
		CHECK(QMetaObject::invokeMethod(gain, "begin"));
		settle();
		CHECK(!gainCaption->isVisible());
		QTest::keyClick(window, Qt::Key_Escape);
		settle();
		CHECK(qAbs(gain->height() - rowHeight) < 1);
		// Escape puts back the value the cell had when it was opened.
		CHECK(QMetaObject::invokeMethod(gain, "begin"));
		settle();
		QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
		typeText(window, QStringLiteral("200"));
		settle();
		CHECK(text(gainRow) == QStringLiteral("200"));
		QTest::keyClick(window, Qt::Key_Escape);
		settle();
		CHECK(!gain->property("open").toBool() && text(gainRow) == QStringLiteral("12"));
		// Tab keeps the value and asks for the next cell; Shift+Tab the previous.
		CHECK(QMetaObject::invokeMethod(gain, "begin"));
		settle();
		QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
		typeText(window, QStringLiteral("9"));
		QTest::keyClick(window, Qt::Key_Tab);
		settle();
		CHECK(!gain->property("open").toBool() && text(gainRow) == QStringLiteral("9"));
		CHECK(gainRow->property("tabbedForward").toInt() == 1);
		CHECK(QMetaObject::invokeMethod(gain, "begin"));
		settle();
		QTest::keyClick(window, Qt::Key_Backtab, Qt::ShiftModifier);
		settle();
		CHECK(gainRow->property("tabbedBack").toInt() == 1 && text(gainRow) == QStringLiteral("9"));
		// Leaving with text that is no value also puts the last value back.
		CHECK(QMetaObject::invokeMethod(gain, "begin"));
		settle();
		typeText(window, QStringLiteral("-"));
		settle();
		CHECK(gain->property("invalid").toBool());
		QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(named(content, QStringLiteral("elsewhere"))));
		settle();
		CHECK(!gain->property("open").toBool() && text(gainRow) == QStringLiteral("9"));
		// Never in silence: the caption says why the value stayed.
		CHECK(gainCaption->isVisible() && text(gainCaption) == QStringLiteral("Not changed: “-” · Enter a number from 0 to 255."));
		// Enter and Escape gave the keys back; Tab and a click elsewhere did not.
		CHECK(gainRow->property("finishedByKey").toInt() == 3);
		// A click elsewhere keeps a valid value, as Enter does.
		CHECK(QMetaObject::invokeMethod(gain, "begin"));
		settle();
		QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
		typeText(window, QStringLiteral("33"));
		QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(named(content, QStringLiteral("elsewhere"))));
		settle();
		CHECK(!gain->property("open").toBool() && text(gainRow) == QStringLiteral("33") && !gainCaption->isVisible());
		// Unchanged text writes nothing: opened and left by Enter or a click away.
		const int gainWrites = gainRow->property("written").toList().size();
		CHECK(QMetaObject::invokeMethod(gain, "begin"));
		settle();
		QTest::keyClick(window, Qt::Key_Return);
		settle();
		CHECK(QMetaObject::invokeMethod(gain, "begin"));
		settle();
		QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(named(content, QStringLiteral("elsewhere"))));
		settle();
		CHECK(!gain->property("open").toBool() && text(gainRow) == QStringLiteral("33"));
		CHECK(gainRow->property("written").toList().size() == gainWrites && !gainCaption->isVisible());
		// 300 of a u8 is 30 on the way: refused, the row has its 3 again at
		// once, whatever becomes of the cell, and the text stays to be put right.
		{
			const auto last = [&] { return gainRow->property("written").toList().last().toString(); };
			CHECK(gainRow->setProperty("text", QStringLiteral("3")) && QMetaObject::invokeMethod(gain, "begin"));
			settle();
			typeText(window, QStringLiteral("30"));
			CHECK(text(gainRow) == QStringLiteral("30") && !gain->property("invalid").toBool());
			typeText(window, QStringLiteral("0"));
			settle();
			CHECK(gain->property("open").toBool() && gain->property("invalid").toBool() && text(gainEditor) == QStringLiteral("300"));
			CHECK(text(gainRow) == QStringLiteral("3") && last() == QStringLiteral("3"));
			// A key more is one text more to refuse, and nothing to put back.
			const auto writes = gainRow->property("written").toList().size();
			typeText(window, QStringLiteral("0"));
			CHECK(text(gainRow) == QStringLiteral("3") && gainRow->property("written").toList().size() <= writes + 2);
			QTest::keyClick(window, Qt::Key_Backspace);
			QTest::keyClick(window, Qt::Key_Backspace);
			settle();
			CHECK(text(gainRow) == QStringLiteral("30") && !gain->property("invalid").toBool());
			typeText(window, QStringLiteral("0"));
			// The value changes under the open editor: that one stands, and Esc
			// writes no old one over it.
			CHECK(gainRow->setProperty("text", QStringLiteral("5")));
			typeText(window, QStringLiteral("0"));
			CHECK(text(gainRow) == QStringLiteral("5"));
			QTest::keyClick(window, Qt::Key_Escape);
			settle();
			CHECK(!gain->property("open").toBool() && text(gainRow) == QStringLiteral("5"));
			// Taken, and left with Esc: the value the editor opened on.
			CHECK(QMetaObject::invokeMethod(gain, "begin"));
			settle();
			typeText(window, QStringLiteral("44"));
			CHECK(text(gainRow) == QStringLiteral("44"));
			QTest::keyClick(window, Qt::Key_Escape);
			settle();
			CHECK(text(gainRow) == QStringLiteral("5"));
			// While its owner's device is at work it takes no text and no value
			// back. When that is over the text typed meanwhile is judged, in an
			// editor still open, and a cell left by then has its value again.
			const auto atWork = [&](bool now) {
				CHECK(gainRow->setProperty("atWork", now) && gain->setProperty("locked", now));
				settle();
			};
			CHECK(QMetaObject::invokeMethod(gain, "begin"));
			settle();
			typeText(window, QStringLiteral("30"));
			atWork(true);
			typeText(window, QStringLiteral("0"));
			CHECK(text(gainRow) == QStringLiteral("30") && gain->property("invalid").toBool());
			atWork(false);
			CHECK(text(gainRow) == QStringLiteral("5") && gain->property("open").toBool() && text(gainEditor) == QStringLiteral("300"));
			atWork(true);
			QTest::keyClick(window, Qt::Key_Backspace);
			settle();
			CHECK(gain->property("invalid").toBool() && text(gainRow) == QStringLiteral("5") &&
			      text(gainCaption) == QStringLiteral("The value takes no text now."));
			// ... the value has changed meanwhile: that one is what Esc leaves.
			CHECK(gainRow->setProperty("text", QStringLiteral("6")));
			atWork(false);
			CHECK(text(gainRow) == QStringLiteral("30") && !gain->property("invalid").toBool());
			QTest::keyClick(window, Qt::Key_Escape);
			settle();
			CHECK(text(gainRow) == QStringLiteral("6"));
			// ... and a refused text puts no older value over it.
			CHECK(QMetaObject::invokeMethod(gain, "begin"));
			settle();
			atWork(true);
			typeText(window, QStringLiteral("300"));
			CHECK(gainRow->setProperty("text", QStringLiteral("7")));
			atWork(false);
			CHECK(text(gainRow) == QStringLiteral("7") && gain->property("invalid").toBool());
			QTest::keyClick(window, Qt::Key_Escape);
			settle();
			CHECK(text(gainRow) == QStringLiteral("7"));
			for (const bool byKey : {true, false}) {
				CHECK(QMetaObject::invokeMethod(gain, "begin"));
				settle();
				typeText(window, QStringLiteral("30"));
				atWork(true);
				typeText(window, QStringLiteral("0"));
				if (byKey)
					QTest::keyClick(window, Qt::Key_Escape);
				else
					QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(named(content, QStringLiteral("elsewhere"))));
				settle();
				CHECK(!gain->property("open").toBool() && text(gainRow) == QStringLiteral("30"));
				atWork(false);
				CHECK(text(gainRow) == QStringLiteral("7"));
			}
			// A value kept is not taken back by the end of any work.
			CHECK(QMetaObject::invokeMethod(gain, "begin"));
			settle();
			typeText(window, QStringLiteral("8"));
			QTest::keyClick(window, Qt::Key_Return);
			atWork(true);
			atWork(false);
			CHECK(text(gainRow) == QStringLiteral("8"));
			CHECK(gainRow->setProperty("text", QStringLiteral("33")));
			settle();
		}
		// A long value shows whole while edited: the editor grows leftwards
		// over the owner's room, its right edge on the cell's, its start in sight.
		auto* pi = named(content, QStringLiteral("piCell"));
		auto* piRow = window->findChild<QObject*>(QStringLiteral("piRow"));
		auto* piEditor = named(pi, QStringLiteral("scalarEditor"));
		auto* piText = named(pi, QStringLiteral("valueText"));
		CHECK(pi && piRow && piEditor && piText);
		CHECK(piText->property("truncated").toBool());
		QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(piText));
		settle();
		CHECK(pi->property("open").toBool() && piEditor->isVisible() && piEditor->hasActiveFocus());
		CHECK(text(piEditor) == QStringLiteral("3.14159274"));
		const auto rightEdge = [](QQuickItem* item) { return item->mapToScene(QPointF(item->width(), 0)).x(); };
		const auto shownWhole = [&]() {
			QRectF first, last;
			const int length = text(piEditor).size();
			const bool asked = QMetaObject::invokeMethod(piEditor, "positionToRectangle", Q_RETURN_ARG(QRectF, first), Q_ARG(int, 0)) &&
			                   QMetaObject::invokeMethod(piEditor, "positionToRectangle", Q_RETURN_ARG(QRectF, last), Q_ARG(int, length));
			return asked && first.x() >= 0 && last.x() + 1 <= piEditor->width();
		};
		CHECK(piEditor->width() > pi->width() && qAbs(rightEdge(piEditor) - rightEdge(pi)) < 0.5);
		CHECK(piEditor->property("contentWidth").toReal() + piEditor->property("leftPadding").toReal() +
		      piEditor->property("rightPadding").toReal() <= piEditor->width());
		CHECK(shownWhole());
		CHECK(window->grabWindow().save(QDir(QString::fromLocal8Bit(argv[1])).filePath(QStringLiteral("value-cell-long.png"))));
		// Typed longer, it grows with the text up to the owner's room, and no further.
		QTest::keyClick(window, Qt::Key_End);
		typeText(window, QStringLiteral("12"));
		settle();
		CHECK(shownWhole() && qAbs(rightEdge(piEditor) - rightEdge(pi)) < 0.5);
		typeText(window, QStringLiteral("123456789012345678901234567890"));
		settle();
		const qreal room = pi->property("editorRoom").toReal();
		CHECK(room > 0 && qAbs(piEditor->width() - (pi->width() + room)) < 0.5);
		// The name's first characters stay in sight.
		auto* piName = named(content, QStringLiteral("piName"));
		CHECK(piName && piEditor->mapToScene(QPointF(0, 0)).x() >= piName->mapToScene(QPointF(0, 0)).x() + 8);
		QTest::keyClick(window, Qt::Key_Escape);
		settle();
		CHECK(!pi->property("open").toBool() && text(piRow) == QStringLiteral("3.14159274"));
		// A choice in a narrow Value column: the box grows leftwards over the
		// owner's room, its right edge on the cell's, no choice cut, closed
		// or in its list.
		auto* state = named(content, QStringLiteral("stateCell"));
		auto* stateChoice = named(state, QStringLiteral("valueChoice"));
		CHECK(state && stateChoice);
		QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(named(state, QStringLiteral("valueText"))));
		settle();
		CHECK(state->property("open").toBool() && stateChoice->isVisible());
		CHECK(stateChoice->property("displayText").toString() == QStringLiteral("Active (0x02)"));
		CHECK(stateChoice->width() > state->width() && qAbs(rightEdge(stateChoice) - rightEdge(state)) < 0.5);
		auto* statePopup = stateChoice->property("popup").value<QObject*>();
		CHECK(statePopup && statePopup->property("visible").toBool());
		CHECK(choicesWhole(stateChoice));
		CHECK(window->grabWindow().save(QDir(QString::fromLocal8Bit(argv[1])).filePath(QStringLiteral("value-cell-choice-narrow.png"))));
		QTest::keyClick(window, Qt::Key_Escape);
		settle();
		if (state->property("open").toBool()) {
			QTest::keyClick(window, Qt::Key_Escape);
			settle();
		}
		CHECK(!state->property("open").toBool());
		// A float says what it encodes while the text differs from it.
		auto* factorText = named(factor, QStringLiteral("valueText"));
		auto* factorCaption = named(factor, QStringLiteral("valueCaption"));
		QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(factorText));
		settle();
		CHECK(factor->property("open").toBool() && factorCaption->isVisible());
		CHECK(text(factorCaption) == QStringLiteral("Encoded: 0.100000001 (f32)"));
		QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
		typeText(window, QStringLiteral("abc"));
		settle();
		CHECK(text(factorCaption) == QStringLiteral("Enter a number.") && text(factorRow) == QStringLiteral("0.1"));
		QTest::keyClick(window, Qt::Key_Escape);
		settle();
		CHECK(!factor->property("open").toBool() && !factorCaption->isVisible());
		// A bool is a choice: false and true, as wide as its items, no words.
		auto* enabledText = named(enabled, QStringLiteral("valueText"));
		auto* enabledChoice = named(enabled, QStringLiteral("valueChoice"));
		CHECK(enabledText && enabledChoice && !enabledChoice->isVisible());
		CHECK(QMetaObject::invokeMethod(enabled, "begin"));
		settle();
		CHECK(enabledChoice->isVisible() && enabledChoice->width() < enabled->width());
		CHECK(qAbs(enabledChoice->height() - rowHeight) < 1);
		CHECK(enabledChoice->property("count").toInt() == 2);
		// Each name with its code, in the list and in the closed box.
		QString first, second;
		CHECK(QMetaObject::invokeMethod(enabledChoice, "textAt", Q_RETURN_ARG(QString, first), Q_ARG(int, 0)));
		CHECK(QMetaObject::invokeMethod(enabledChoice, "textAt", Q_RETURN_ARG(QString, second), Q_ARG(int, 1)));
		CHECK(first == QStringLiteral("false (0)") && second == QStringLiteral("true (1)"));
		CHECK(enabledChoice->property("displayText").toString().endsWith(QStringLiteral(" (0)")) ||
		      enabledChoice->property("displayText").toString().endsWith(QStringLiteral(" (1)")));
		CHECK(window->grabWindow().save(QDir(QString::fromLocal8Bit(argv[1])).filePath(QStringLiteral("value-cell-choice.png"))));
		CHECK(choicesWhole(enabledChoice));
		CHECK(QMetaObject::invokeMethod(enabledChoice, "activated", Q_ARG(int, 1)));
		settle();
		CHECK(text(enabledRow) == QStringLiteral("true") && !enabled->property("open").toBool());
		CHECK(!named(enabled, QStringLiteral("valueCaption"))->isVisible());
		// An enum: its names, and a code typed when chosen so.
		CHECK(QMetaObject::invokeMethod(mode, "begin"));
		settle();
		auto* modeChoice = named(mode, QStringLiteral("valueChoice"));
		CHECK(modeChoice->isVisible() && modeChoice->property("count").toInt() == 4);
		QString idle;
		CHECK(QMetaObject::invokeMethod(modeChoice, "textAt", Q_RETURN_ARG(QString, idle), Q_ARG(int, 0)));
		CHECK(idle == QStringLiteral("Idle (0)") && modeChoice->property("displayText").toString().endsWith(QLatin1Char(')')));
		// R7: the device's default says "default" in its entry, and in its
		// spoken name; the others say nothing more.
		{
			QVariant popupVariant = modeChoice->property("popup");
			auto* popup = popupVariant.value<QObject*>();
			CHECK(popup && QMetaObject::invokeMethod(popup, "open"));
			settle();
			QList<QQuickItem*> entries;
			std::function<void(QQuickItem*)> collect = [&](QQuickItem* item) {
				if (item->objectName() == QStringLiteral("valueChoiceItem"))
					entries << item;
				for (auto* child : item->childItems())
					collect(child);
			};
			if (auto* list = popup->property("contentItem").value<QQuickItem*>())
				collect(list);
			QQuickItem* run = nullptr;
			int marked = 0;
			for (auto* entry : entries) {
				auto* tag = named(entry, QStringLiteral("valueChoiceDefault"));
				if (tag && tag->isVisible()) {
					++marked;
					run = entry;
				}
			}
			CHECK(marked == 1 && run && run->property("modelData").toMap().value(QStringLiteral("text")).toString() == QStringLiteral("1"));
			// Closing the list closes the cell (keep); it is opened again.
			QMetaObject::invokeMethod(popup, "close");
			settle();
			CHECK(QMetaObject::invokeMethod(mode, "begin"));
			settle();
		}
		// In hex, as the Watchlist's hex form: "Idle (0x00)".
		CHECK(mode->setProperty("hexCodes", true));
		settle();
		CHECK(QMetaObject::invokeMethod(modeChoice, "textAt", Q_RETURN_ARG(QString, idle), Q_ARG(int, 0)));
		CHECK(idle == QStringLiteral("Idle (0x00)"));
		CHECK(mode->setProperty("hexCodes", false));
		settle();
		CHECK(QMetaObject::invokeMethod(modeChoice, "activated", Q_ARG(int, 3)));
		settle();
		auto* modeEditor = named(mode, QStringLiteral("scalarEditor"));
		CHECK(mode->property("manualCode").toBool() && modeEditor->isVisible() && modeEditor->hasActiveFocus());
		typeText(window, QStringLiteral("7"));
		// The same for a code: refused, the choice from before stands again.
		typeText(window, QStringLiteral("x"));
		settle();
		CHECK(mode->property("invalid").toBool() && text(modeRow) == QStringLiteral("1"));
		QTest::keyClick(window, Qt::Key_Backspace);
		QTest::keyClick(window, Qt::Key_Return);
		settle();
		CHECK(text(modeRow) == QStringLiteral("7") && !mode->property("open").toBool());
		// Locked (changes off, or busy) and read-only cells never open.
		CHECK(!locked->property("canOpen").toBool() && !readOnly->property("canOpen").toBool());
		QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(named(locked, QStringLiteral("valueText"))));
		settle();
		QVariant opened = true;
		CHECK(QMetaObject::invokeMethod(locked, "begin", Q_RETURN_ARG(QVariant, opened)) && !opened.toBool());
		CHECK(!locked->property("open").toBool() && !named(locked, QStringLiteral("scalarEditor"))->isVisible());
		CHECK(!named(locked, QStringLiteral("valueCaption"))->isVisible());
		// The caption is one line across the row (room to the left of a 60 px
		// cell), its right edge on the cell's.
		CHECK(QMetaObject::invokeMethod(pi, "begin"));
		settle();
		QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
		typeText(window, QStringLiteral("0.1"));
		settle();
		auto* piCaption = named(pi, QStringLiteral("valueCaption"));
		CHECK(piCaption && piCaption->isVisible());
		CHECK(text(piCaption) == QStringLiteral("Encoded: 0.100000001 (f32)"));
		CHECK(piCaption->property("lineCount").toInt() == 1);
		CHECK(qAbs(piCaption->mapToScene(QPointF(piCaption->width(), 0)).x() - pi->mapToScene(QPointF(pi->width(), 0)).x()) < 1.5);
		// One line 2: the line, `tight`, the caption's laid-out height and `spacing` below (WL-9 C3).
		CHECK(qAbs(pi->height() - (rowHeight + 3 + std::ceil(piCaption->property("contentHeight").toDouble()) + 4)) < 1.01);
		// Enter closes the editor: nothing selected, the editor gone.
		QTest::keyClick(window, Qt::Key_Return);
		settle();
		CHECK(!pi->property("open").toBool() && !named(pi, QStringLiteral("scalarEditor"))->isVisible());
		CHECK(named(pi, QStringLiteral("scalarEditor"))->property("selectedText").toString().isEmpty());
		// The caption's tooltip gives the exact value and its bits.
		auto* exactCell = named(content, QStringLiteral("exactCell"));
		CHECK(QMetaObject::invokeMethod(exactCell, "begin"));
		settle();
		QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
		typeText(window, QStringLiteral("3.1415927"));
		settle();
		auto* exactTip = named(exactCell, QStringLiteral("valueCaption"))->findChild<QObject*>(QStringLiteral("valueCaptionToolTip"));
		CHECK(exactTip && exactTip->property("tip").toString() == QStringLiteral("3.1415927410125732 · 0x40490FDB"));
		QTest::keyClick(window, Qt::Key_Escape);
		settle();
		// Draft mode: typing asks, never commits; Enter commits once; unchanged
		// text and Escape commit nothing; an invalid text leaves its words.
		auto* draft = named(content, QStringLiteral("draftCell"));
		auto* draftLog = window->findChild<QObject*>(QStringLiteral("draftLog"));
		CHECK(draft && draftLog);
		auto committed = [&] { return draftLog->property("committed").toList().size(); };
		CHECK(QMetaObject::invokeMethod(draft, "begin"));
		settle();
		auto* draftCaption = named(draft, QStringLiteral("valueCaption"));
		CHECK(text(draftCaption) == QStringLiteral("Writes all 3 members of Config."));
		QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
		typeText(window, QStringLiteral("42"));
		settle();
		CHECK(draftLog->property("checked").toInt() >= 2 && committed() == 0);
		QTest::keyClick(window, Qt::Key_Return);
		settle();
		CHECK(committed() == 1 && draftLog->property("committed").toList().first().toString() == QStringLiteral("42"));
		CHECK(!draft->property("open").toBool());
		CHECK(QMetaObject::invokeMethod(draft, "begin"));
		settle();
		QTest::keyClick(window, Qt::Key_Return);
		settle();
		CHECK(committed() == 1);
		CHECK(QMetaObject::invokeMethod(draft, "begin"));
		settle();
		QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
		typeText(window, QStringLiteral("7"));
		QTest::keyClick(window, Qt::Key_Escape);
		settle();
		CHECK(committed() == 1 && !draft->property("open").toBool());
		CHECK(QMetaObject::invokeMethod(draft, "begin"));
		settle();
		QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
		typeText(window, QStringLiteral("300"));
		settle();
		CHECK(draft->property("invalid").toBool() && draftCaption->property("lineCount").toInt() <= 2);
		// Enter is refused and the cell stays open; Tab leaves it, nothing
		// written, the text held by the owner with why (WL-9 C4).
		QTest::keyClick(window, Qt::Key_Return);
		settle();
		CHECK(committed() == 1 && draft->property("open").toBool());
		QTest::keyClick(window, Qt::Key_Tab);
		settle();
		CHECK(committed() == 1 && !draft->property("open").toBool());
		CHECK(draftLog->property("held").toString() == QStringLiteral("300") &&
		      draftLog->property("heldReason").toString() == QStringLiteral("Not written: Enter a number from 0 to 255."));
		// Held, it shows struck with its reason under it, and opens with it.
		CHECK(text(named(draft, QStringLiteral("valueHeldText"))) == QStringLiteral("300"));
		CHECK(text(draftCaption) == QStringLiteral("Not written: Enter a number from 0 to 255."));
		CHECK(QMetaObject::invokeMethod(draft, "begin"));
		settle();
		CHECK(text(named(draft, QStringLiteral("scalarEditor"))) == QStringLiteral("300") && draft->property("invalid").toBool());
		QTest::keyClick(window, Qt::Key_Escape);
		settle();
		draftLog->setProperty("held", QString());
		// Focus going elsewhere commits once.
		CHECK(QMetaObject::invokeMethod(draft, "begin"));
		settle();
		QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
		typeText(window, QStringLiteral("9"));
		named(content, QStringLiteral("elsewhere"))->forceActiveFocus();
		settle();
		CHECK(committed() == 2 && !draft->property("open").toBool());
		// "Enter code..." in a draft, left with nothing typed, writes nothing:
		// "" is no value, whatever Enter, Tab or a click away says.
		{
			auto* coded = named(content, QStringLiteral("draftCodeCell"));
			auto* codeLog = window->findChild<QObject*>(QStringLiteral("codeLog"));
			CHECK(coded && codeLog);
			auto* codeChoice = named(coded, QStringLiteral("valueChoice"));
			CHECK(codeChoice);
			for (const Qt::Key leave : {Qt::Key_Return, Qt::Key_Tab}) {
				CHECK(QMetaObject::invokeMethod(coded, "begin"));
				settle();
				CHECK(QMetaObject::invokeMethod(codeChoice, "activated", Q_ARG(int, 3)));
				settle();
				CHECK(coded->property("manualCode").toBool());
				QTest::keyClick(window, leave);
				settle();
				if (coded->property("open").toBool()) {
					QTest::keyClick(window, Qt::Key_Escape);
					settle();
				}
				CHECK(codeLog->property("committed").toList().isEmpty());
			}
		}
		// Q2 (VL-3): a number typed with its declared unit after it is the
		// number - after one space or none, the exact unit only - and a text
		// that is a value as typed keeps its last letter.
		{
			auto* sized = named(content, QStringLiteral("unitDraftCell"));
			auto* unitLog = window->findChild<QObject*>(QStringLiteral("unitLog"));
			CHECK(sized && unitLog);
			const auto last = [&] {
				const auto list = unitLog->property("committed").toList();
				return list.isEmpty() ? QString() : list.last().toString();
			};
			const auto typed = [&](const QString& words, bool enter) {
				CHECK(QMetaObject::invokeMethod(sized, "begin"));
				settle();
				QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
				typeText(window, words);
				settle();
				if (enter) {
					QTest::keyClick(window, Qt::Key_Return);
					settle();
				}
			};
			typed(QStringLiteral("27 B"), true);
			CHECK(last() == QStringLiteral("27") && !sized->property("open").toBool());
			typed(QStringLiteral("28B"), true);
			CHECK(last() == QStringLiteral("28"));
			typed(QStringLiteral("0x1B"), true);
			CHECK(last() == QStringLiteral("0x1B"));
			typed(QStringLiteral("29 b"), false);
			CHECK(sized->property("invalid").toBool() && sized->property("open").toBool());
			QTest::keyClick(window, Qt::Key_Escape);
			settle();
			typed(QStringLiteral("2 kB"), false);
			CHECK(sized->property("invalid").toBool());
			QTest::keyClick(window, Qt::Key_Escape);
			settle();
			typed(QStringLiteral("29  B"), false);
			CHECK(sized->property("invalid").toBool());
			QTest::keyClick(window, Qt::Key_Escape);
			settle();
			CHECK(unitLog->property("committed").toList().size() == 3);
			// A live cell writes the number: "2.5 V/V" into a V/V value.
			auto* limits = named(content, QStringLiteral("limitsCell"));
			auto* limitsRow = window->findChild<QObject*>(QStringLiteral("limitsRow"));
			CHECK(limits && limitsRow && QMetaObject::invokeMethod(limits, "begin"));
			settle();
			QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
			typeText(window, QStringLiteral("2.5 V/V"));
			settle();
			CHECK(!limits->property("invalid").toBool() && limitsRow->property("text").toString() == QStringLiteral("2.5"));
			QTest::keyClick(window, Qt::Key_Return);
			settle();
			CHECK(!limits->property("open").toBool() && limitsRow->property("text").toString() == QStringLiteral("2.5"));
			limitsRow->setProperty("text", QStringLiteral("1"));
			settle();
		}
		// VL-3a (the designer's spec of 12 December 2026): a closed cell tells
		// what its device declares - the range line in its tooltip and in what
		// it speaks, the value spoken with its unit - and its unit stands
		// beside a value and beside "-", never beside a held text, in one
		// place (DE-2).
		auto* limits = named(content, QStringLiteral("limitsCell"));
		auto* limitsRow = window->findChild<QObject*>(QStringLiteral("limitsRow"));
		CHECK(limits && limitsRow);
		auto* limitsText = named(limits, QStringLiteral("valueText"));
		auto* limitsUnit = named(limits, QStringLiteral("valueUnit"));
		CHECK(limitsText && limitsUnit && limitsUnit->isVisible());
		const auto hint = QStringLiteral("Range 0 to 10 V/V \u00b7 default 1");
		const auto attached = [&](QQuickItem* item, const char* property) {
			QQmlExpression expression(qmlContext(item), item, QString::fromLatin1(property));
			return expression.evaluate().toString();
		};
		QTest::mouseMove(window, centre(limitsText));
		settle();
		auto* limitsTip = limitsText->findChild<QObject*>(QStringLiteral("valueToolTip"));
		CHECK(limitsTip && limitsTip->property("visible").toBool() && limitsTip->property("text").toString().contains(hint));
		CHECK(attached(limitsText, "Accessible.name") == QStringLiteral("1 V/V"));
		CHECK(attached(limitsText, "Accessible.description").contains(hint));
		QTest::mouseMove(window, QPoint(window->width() - 4, window->height() - 4));
		const auto unitX = limitsUnit->mapToScene(QPointF(0, 0)).x();
		CHECK(QMetaObject::invokeMethod(limits, "begin"));
		settle();
		CHECK(limitsUnit->isVisible() && std::abs(limitsUnit->mapToScene(QPointF(0, 0)).x() - unitX) < 0.5);
		QTest::keyClick(window, Qt::Key_Escape);
		settle();
		limitsRow->setProperty("text", QStringLiteral("\u2013"));
		settle();
		CHECK(limitsUnit->isVisible() && std::abs(limitsUnit->mapToScene(QPointF(0, 0)).x() - unitX) < 0.5);
		CHECK(attached(limitsText, "Accessible.name") == QStringLiteral("not read, unit V/V"));
		limitsRow->setProperty("text", QStringLiteral("1"));
		limits->setProperty("heldText", QStringLiteral("300"));
		settle();
		CHECK(!limitsUnit->isVisible());
		limits->setProperty("heldText", QString());
		settle();
		CHECK(limitsUnit->isVisible());
		// The Viewer: the warning glyph at the Value column's left edge, which
		// no reading moves, and the row spoken with its unit and the words.
		auto* valuesRow = named(content, QStringLiteral("valuesRow"));
		CHECK(valuesRow);
		auto* beyondGlyph = named(valuesRow, QStringLiteral("valuesRowBeyond"));
		CHECK(beyondGlyph && beyondGlyph->isVisible());
		CHECK(attached(beyondGlyph, "String(color) === String(Theme.warning)") == QStringLiteral("true"));
		const auto spokenRow = attached(valuesRow, "Accessible.name");
		CHECK(spokenRow.contains(QStringLiteral("312.4 V")) &&
		      spokenRow.contains(QStringLiteral("above the device's range, 0 to 300 V")));
		CHECK(attached(valuesRow, "Accessible.description") == QStringLiteral("Range 0 to 300 V"));
		const auto glyphX = beyondGlyph->mapToScene(QPointF(0, 0)).x();
		auto* valuesModel = window->findChild<QObject*>(QStringLiteral("valuesLimitsModel"));
		CHECK(valuesModel && QMetaObject::invokeMethod(valuesModel, "setProperty", Q_ARG(int, 0), Q_ARG(QString, QStringLiteral("value")),
		                                               Q_ARG(QVariant, QStringLiteral("3999.5"))));
		settle();
		valuesRow = named(content, QStringLiteral("valuesRow"));
		beyondGlyph = named(valuesRow, QStringLiteral("valuesRowBeyond"));
		CHECK(beyondGlyph && std::abs(beyondGlyph->mapToScene(QPointF(0, 0)).x() - glyphX) < 0.5);
		// VL-3c: the unit in its own slot, right of the digits, never glued to them.
		auto* rowValue = named(valuesRow, QStringLiteral("valuesRowValue"));
		auto* rowUnit = named(valuesRow, QStringLiteral("valuesRowUnit"));
		CHECK(rowValue && rowUnit && rowUnit->isVisible());
		CHECK(rowValue->property("text").toString() == QStringLiteral("3999.5") &&
		      rowUnit->property("text").toString() == QStringLiteral("V"));
		CHECK(rowUnit->mapToScene(QPointF(0, 0)).x() >= rowValue->mapToScene(QPointF(rowValue->width(), 0)).x());
		std::printf("Value cell checks=%d warnings=%d\n", checks, warnings);
		return warnings == 0 ? 0 : 1;
	} catch (const std::exception& error) {
		std::fprintf(stderr, "Value cell check failed after %d checks: %s\n", checks, error.what());
		return 1;
	}
}
