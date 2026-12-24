/* Actual installed Qt-only view: provider strings must not become rich text. MIT. */
#include "DetailsFake.hpp"
#include "TreeFake.hpp"
#include "WatchFake.hpp"
#include <Telemetry/UX/QmlTypes.hpp>
#include <QAbstractItemModel>
#include <QColor>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSet>
#include <QTimer>

#include <cstdio>
#include <cstring>
#include <initializer_list>

namespace {
void drain()
{
	QEventLoop events;
	QTimer::singleShot(150, &events, &QEventLoop::quit);
	events.exec();
}

void collect(QQuickItem& item, QList<QQuickItem*>& items)
{
	items.append(&item);
	for (auto* child : item.childItems())
		collect(*child, items);
}
} // namespace

int main(int argc, char** argv)
{
	QGuiApplication app(argc, argv);
	// The Device tree (in Configurator) shows its rows through the module's C++ types.
	telemetry::ux::registerQmlTypes();
	TreeFake::registerQml();
	DetailsFake::registerQml();
	WatchFake::registerQml();
	if (argc != 3 && argc != 4)
		return 1;
	const bool unsafe = argc == 4 && std::strcmp(argv[3], "--unsafe-control") == 0;
	if (argc == 4 && !unsafe)
		return 1;
	unsigned checks = 0;
	bool passed = true, warnings = false;
	const auto check = [&](bool condition, int line = __builtin_LINE()) {
		++checks;
		if (!condition) {
			passed = false;
			std::fprintf(stderr, "Literal view failed check=%u line=%d\n", checks, line);
		}
		return condition;
	};
	QQmlApplicationEngine engine;
	QObject::connect(&engine, &QQmlEngine::warnings, &app, [&](const QList<QQmlError>&) {
		warnings = true;
	});
	engine.setInitialProperties(
	    {{"imageBase", QString::fromUtf8(argv[2])}, {"unsafeControl", unsafe}});
	engine.load(QUrl::fromLocalFile(QString::fromUtf8(argv[1])));
	if (!check(engine.rootObjects().size() == 1))
		return 2;
	auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
	if (!check(window != nullptr))
		return 2;
	drain();
	if (unsafe) {
		auto* label = window->findChild<QObject*>("unsafeLabel");
		check(label && label->property("textFormat").toInt() == Qt::AutoText);
	} else {
        // Resolve and instantiate the new independent components through the
        // relocated installed resource module, using the same host provider.
        auto* owner = window->findChild<QObject*>("literalOwner");
        QQmlComponent independent(&engine);
        independent.setData(R"qml(import QtQuick
import Telemetry.UX
Item {
    required property var provider
    EndpointTreePanel { objectName: "installedTreePanel"; provider: parent.provider }
    WatchlistPanel { objectName: "installedWatchPanel"; provider: parent.provider }
})qml", QUrl());
        auto* views = independent.createWithInitialProperties({{"provider", QVariant::fromValue(owner)}});
        check(owner && views);
        if (views) {
            auto* treePanel = views->findChild<QObject*>("installedTreePanel");
            auto* watchPanel = views->findChild<QObject*>("installedWatchPanel");
            check(treePanel && watchPanel);
            check(treePanel && treePanel->property("provider").value<QObject*>() == owner);
            check(watchPanel && watchPanel->property("provider").value<QObject*>() == owner);
            delete views;
        }
        // The design singletons resolve through the relocated installed module.
        QQmlComponent design(&engine);
        design.setData(R"qml(import QtQuick
import Telemetry.UX
QtObject {
    readonly property color accent: Theme.accent
    readonly property real body: Type.body
    readonly property real heading: Type.heading
})qml", QUrl());
        auto* tokens = design.create();
        check(tokens && tokens->property("accent").value<QColor>() == QColor(QStringLiteral("#6fd4bf")));
        check(tokens && tokens->property("body").toDouble() > 0 &&
              tokens->property("heading").toDouble() > tokens->property("body").toDouble());
        delete tokens;
		auto* expanded = window->findChild<QObject*>("watchlistExpanded");
		check(expanded && expanded->setProperty("checked", true));
		drain();
		// Every literal marker on screen, each checked to be shown as plain text.
		const auto shownMarkers = [&](QList<QQuickItem*>& items) {
			items.clear();
			collect(*window->contentItem(), items);
			QSet<QString> names;
			for (auto* item : items) {
				const auto text = item->property("text").toString();
				if (!text.contains(QStringLiteral("marker-")) ||
				    !item->property("textFormat").isValid())
					continue;
				check(item->property("textFormat").toInt() == Qt::PlainText);
				const auto begin = text.indexOf(QStringLiteral("marker-")) + 7;
				names.insert(text.mid(begin, text.indexOf(QStringLiteral("</b>"), begin) - begin));
			}
			return names;
		};
		const auto expectMarkers = [&](const QSet<QString>& names, std::initializer_list<const char*> tags) {
			for (const auto* tag : tags) {
				if (!names.contains(QString::fromLatin1(tag)))
					std::fprintf(stderr, "No plain-text marker for %s\n", tag);
				check(names.contains(QString::fromLatin1(tag)));
			}
		};
		// A row's tooltip on screen opens with its literal text.
		const auto expectToolTip = [&](const QList<QQuickItem*>& items, const char* name) {
			// A row on screen: a pooled, hidden delegate's tooltip does not open.
			QObject* tip = nullptr;
			for (auto* item : items) {
				if (!item->isVisible())
					continue;
				tip = item->findChild<QObject*>(QString::fromLatin1(name), Qt::FindDirectChildrenOnly);
				if (tip)
					break;
			}
			if (!check(tip != nullptr)) {
				std::fprintf(stderr, "Literal view: no %s on a visible row\n", name);
				return;
			}
			check(tip->property("text").toString().contains(QStringLiteral("<img")));
			check(QMetaObject::invokeMethod(tip, "open"));
			drain();
			// A tooltip opens after its delay (the tree's waits 700 ms).
			QElapsedTimer waited;
			waited.start();
			while (!tip->property("visible").toBool() && waited.elapsed() < 2000) {
				QEventLoop pause;
				QTimer::singleShot(20, &pause, &QEventLoop::quit);
				pause.exec();
			}
			auto* content = tip->property("contentItem").value<QObject*>();
			if (!check(tip->property("visible").toBool()))
				std::fprintf(stderr, "Literal view: %s did not open within 2 s\n", name);
			check(content && content->property("textFormat").toInt() == Qt::PlainText);
			check(content &&
			      content->property("text").toString() == tip->property("text").toString());
			check(QMetaObject::invokeMethod(tip, "close"));
		};

		// Disconnected with a Field selected: the tree, the values, the
		// Watchlist and the Field's own outcome, on Details' status line
		// (family spec C: the outcomes of a Command and a Service show on
		// theirs).
		QList<QQuickItem*> items;
		// The Watchlist's name and Details' title are paths: the label may drop a
		// step of it for room, so the marker is found in the label's own path and
		// every piece it draws from it - whichever steps are shown - is plain text.
		const auto expectPath = [&](const QList<QQuickItem*>& shown, const char* name, const char* tag) {
			bool found = false;
			for (auto* item : shown) {
				if (!item->isVisible() || item->objectName() != QString::fromLatin1(name) ||
				    !item->property("path").toString().contains(QStringLiteral("marker-") + QString::fromLatin1(tag)))
					continue;
				found = true;
				QList<QQuickItem*> pieces;
				collect(*item, pieces);
				for (auto* piece : pieces)
					if (piece->isVisible() && piece->property("textFormat").isValid())
						check(piece->property("textFormat").toInt() == Qt::PlainText);
			}
			if (!found)
				std::fprintf(stderr, "No %s with the %s marker\n", name, tag);
			check(found);
		};
		// The rows as the facet's own WatchRows shows them (its default), then as a plain list.
		auto* ownerWatch = window->findChild<QObject*>("literalWatch");
		check(ownerWatch);
		for (const bool plain : {false, true}) {
			check(ownerWatch->setProperty("plain", plain));
			drain();
			expectMarkers(shownMarkers(items), {"watchStatus", "watchValue", "watchSummary"});
			expectPath(items, "watchRowPath", "watchName");
		}
		expectMarkers(shownMarkers(items),
		              {"selection", "endpoint", "member", "enum", "watchStatus", "watchValue",
		               "watchSummary", "writeOutcome", "status"});
		// A Device tree row's name tooltip opens only under the pointer: what it
		// would say is the row's own toolTipText, carrying the literal marker.
		bool rowTip = false;
		for (auto* item : items)
			rowTip = rowTip || (item->isVisible() && item->objectName() == QStringLiteral("endpointRow") &&
			                    item->property("toolTipText").toString().contains(QStringLiteral("<img")));
		check(rowTip);
		expectToolTip(items, "valueToolTip");

		// A Service's response belongs to that Service's Details: connected,
		// with the Service that answered selected.
		if (owner) {
			const auto selection = owner->property("selection");
			check(owner->setProperty("connected", true) && owner->setProperty("serviceSelected", true) &&
			      owner->setProperty("selection", owner->property("serviceResponseEndpoint")));
			drain();
			expectMarkers(shownMarkers(items), {"responseMember", "responseEnum"});
			// Beside Call the title has less room than on a line of its own.
			expectPath(items, "endpointSelectionTitle", "responseHeader");
			expectToolTip(items, "responseToolTip");
			check(owner->setProperty("serviceSelected", false) && owner->setProperty("connected", false) &&
			      owner->setProperty("selection", selection));
			drain();
		}
	}
	drain();
	check(!warnings);
	std::printf("Literal Configurator checks=%u warnings=%u mode=%s Qt=%s\n", checks,
	            warnings ? 1u : 0u, unsafe ? "unsafe-control" : "literal", qVersion());
	return passed ? 0 : 3;
}
