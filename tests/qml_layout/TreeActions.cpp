// A real QQuickWindow drives the endpoint tree's row actions: the context menu
// (Watch, Watch this group, Show details, Copy path) by mouse and keyboard,
// Enter and the arrows in the search, and the find() entry for a host's Ctrl+K.
// No network or device I/O. MIT.
#include "../support/ScriptedWatch.hpp"
#include "../support/PanelFakes.hpp"
#include <Telemetry/UX/QmlTypes.hpp>
#include <QClipboard>
#include <QDir>
#include <QQmlComponent>
#include <QFileInfo>
#include <QProcess>
#include <memory>
#include <QGuiApplication>
#include <QItemSelectionModel>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlExpression>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QStandardItemModel>
#include <QTranslator>
#include <QTest>
#include <cstdio>
#include <stdexcept>

static int checks = 0, warnings = 0;
static void check(bool condition, const char* expression) {
    ++checks;
    if (!condition) throw std::runtime_error(expression);
}
#define CHECK(x) check(bool(x), #x)

enum Role { NameRole = 333, DetailRole = 444, EndpointRole = 487, CandidateRole = 500 };

// Puts a mark before every text it is asked to translate.
class MarkingTranslator final : public QTranslator {
public:
    QString translate(const char*, const char* source, const char*, int) const override
    {
        return QLatin1Char('~') + QString::fromUtf8(source);
    }
    bool isEmpty() const override { return false; }
};

class Fixture final : public QStandardItemModel {
    Q_OBJECT
public:
    QHash<int, QByteArray> roleNames() const override {
        return {{NameRole, "name"}, {DetailRole, "detail"}, {EndpointRole, "isEndpoint"}};
    }
    static QStandardItem* node(const QString& name, bool endpoint, bool candidate) {
        auto* row = new QStandardItem;
        row->setData(name, NameRole);
        row->setData(QString(), DetailRole);
        row->setData(endpoint, EndpointRole);
        row->setData(candidate, CandidateRole);
        return row;
    }
    // measure {Voltage, Current, Reset()}, device {config {Gain, Offset}, Name}, control {Start()}
    void populate() {
        auto* measure = node(QStringLiteral("measure"), false, false);
        measure->appendRow(node(QStringLiteral("Voltage"), true, true));
        measure->appendRow(node(QStringLiteral("Current"), true, true));
        measure->appendRow(node(QStringLiteral("Reset"), true, false));
        auto* device = node(QStringLiteral("device"), false, false);
        auto* config = node(QStringLiteral("config"), false, false);
        config->appendRow(node(QStringLiteral("Gain"), true, true));
        config->appendRow(node(QStringLiteral("Offset"), true, true));
        device->appendRow(config);
        device->appendRow(node(QStringLiteral("Name"), true, true));
        auto* control = node(QStringLiteral("control"), false, false);
        control->appendRow(node(QStringLiteral("Start"), true, false));
        appendRow(measure);
        appendRow(device);
        appendRow(control);
    }
    Q_INVOKABLE bool candidate(const QModelIndex& index) const {
        return index.isValid() && index.model() == this && index.data(CandidateRole).toBool();
    }
    Q_INVOKABLE QString pathOf(const QModelIndex& index) const {
        QStringList parts;
        for (auto i = index; i.isValid(); i = i.parent())
            parts.prepend(i.data(NameRole).toString());
        return parts.join(QLatin1Char('/'));
    }
};

static QQuickItem* named(QQuickItem* root, const char* name) {
    if (root->objectName() == QLatin1String(name)) return root;
    for (auto* child : root->childItems()) if (auto* found = named(child, name)) return found;
    return nullptr;
}
static QQuickItem* rowNamed(QQuickItem* root, const QString& name) {
    if (root->objectName() == QLatin1String("endpointRow") && root->property("name").toString() == name && root->isVisible())
        return root;
    for (auto* child : root->childItems()) if (auto* found = rowNamed(child, name)) return found;
    return nullptr;
}
// The tree a fake provider hands the panel.
static QObject* treeOf(QObject* provider) { return provider->property("tree").value<QObject*>(); }
static void settle() { QCoreApplication::processEvents(); QTest::qWait(100); }
static QPoint centre(QQuickItem* target) {
    return target->mapToScene(QPointF(target->width() / 2, target->height() / 2)).toPoint();
}
static void click(QQuickWindow* window, QQuickItem* target, Qt::MouseButton button = Qt::LeftButton) {
    CHECK(target && target->isVisible());
    QTest::mouseClick(window, button, Qt::NoModifier, centre(target));
    settle();
}
static QVariant evaluate(QObject* object, const QString& expression) {
    QQmlExpression e(qmlContext(object), object, expression);
    const auto value = e.evaluate();
    if (e.hasError()) throw std::runtime_error(e.error().toString().toStdString());
    return value;
}
static QStringList watched(QObject* provider) {
    return provider->property("watched").toStringList();
}
// The tree shows the model through its find filter: the tree's index of a row.
static QModelIndex shown(QObject* panel, const QModelIndex& source) {
    QVariant result;
    if (!QMetaObject::invokeMethod(panel, "shownOf", Q_RETURN_ARG(QVariant, result), Q_ARG(QVariant, QVariant::fromValue(source))))
        throw std::runtime_error("shownOf");
    return result.value<QModelIndex>();
}

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    QQuickStyle::setStyle(QStringLiteral("Basic"));
    // The Device tree shows its rows through the module's C++ types.
    telemetry::ux::registerQmlTypes();
    // Child of the drag-folder check: makes the process's folder, prints it, exits.
    if (argc > 1 && QByteArray(argv[1]) == "--drag-folder") {
        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData("import QtQml\nimport Telemetry.UX\nQtObject { property string p: DragImages.nextPath() }", QUrl());
        std::unique_ptr<QObject> made(component.create());
        if (!made) return 1;
        std::printf("%s\n", qPrintable(QFileInfo(made->property("p").toString()).absolutePath()));
        return 0;
    }
    telemetry::ux::fakes::FakeDeviceTree::registerQml();
    telemetry::ux::fakes::ScriptedWatch::registerQml();
    qInstallMessageHandler([](QtMsgType type, const QMessageLogContext&, const QString& message) {
        if (type == QtWarningMsg || type == QtCriticalMsg || type == QtFatalMsg) ++warnings;
        std::fprintf(stderr, "%s\n", qPrintable(message));
    });
    try {
        Fixture model;
        model.populate();
        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("treeActionsModel"), &model);
        engine.load(QUrl(QStringLiteral("qrc:/TreeActions.qml")));
        CHECK(!engine.rootObjects().isEmpty());
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().last());
        CHECK(window);
        settle();
        auto* panel = named(window->contentItem(), "actionsTree");
        auto* tree = named(panel, "endpointTree");
        auto* provider = panel->property("provider").value<QObject*>();
        auto* menu = panel->findChild<QObject*>(QStringLiteral("endpointContextMenu"));
        auto* status = named(panel, "endpointWatchSelectionStatus");
        CHECK(panel && tree && provider && menu && status);
        CHECK(QMetaObject::invokeMethod(tree, "expandRecursively", Q_ARG(int, -1), Q_ARG(int, -1)));
        settle();
        // What the last action said outlives rows arriving in the tree (a struct
        // opened for the first time fetches its members): its line and its Undo
        // are not about those rows.
        {
            evaluate(panel, QStringLiteral("say('Added device/config/Gain', '', 0)"));
            settle();
            CHECK(status->property("message").toString() == QStringLiteral("Added device/config/Gain"));
            model.itemFromIndex(model.index(0, 0))->appendRow(Fixture::node(QStringLiteral("Late"), true, true));
            settle();
            CHECK(status->property("message").toString() == QStringLiteral("Added device/config/Gain"));
            model.itemFromIndex(model.index(0, 0))->removeRow(model.itemFromIndex(model.index(0, 0))->rowCount() - 1);
            settle();
        }
        const auto voltage = model.index(0, 0, model.index(0, 0));
        const auto reset = model.index(2, 0, model.index(0, 0));
        const auto offset = model.index(1, 0, model.index(0, 0, model.index(1, 0)));

        // The path is read through the named role, root first, dotted.
        CHECK(evaluate(panel, QStringLiteral("rowPath(searchSource.index(1, 0, searchSource.index(0, 0, searchSource.index(1, 0))))")).toString()
              == QStringLiteral("device/config/Offset"));
        CHECK(model.pathOf(offset) == QStringLiteral("device/config/Offset"));

        const auto openOn = [&](const QString& name) {
            auto* row = rowNamed(window->contentItem(), name);
            CHECK(row);
            click(window, row, Qt::RightButton);
            CHECK(menu->property("opened").toBool() || menu->property("visible").toBool());
        };
        const auto menuItem = [&](const char* name) {
            auto* entry = named(window->contentItem(), name);
            CHECK(entry);
            return entry;
        };

        // A Field: Watch and Show details, not Watch this group.
        openOn(QStringLiteral("Voltage"));
        CHECK(menuItem("endpointMenuWatch")->isEnabled());
        CHECK(!menuItem("endpointMenuWatchGroup")->isEnabled());
        CHECK(menuItem("endpointMenuDetails")->isEnabled());
        click(window, menuItem("endpointMenuWatch"));
        CHECK(!menu->property("visible").toBool());
        CHECK(watched(provider) == QStringList{QStringLiteral("measure/Voltage")});
        CHECK(status->property("text").toString() == QStringLiteral("Watching measure/Voltage."));
        CHECK(treeOf(provider)->property("selections").toInt() == 0);
        // The ticked marks are a separate selection and stay untouched.
        CHECK(evaluate(panel, QStringLiteral("watchMarks.length")).toInt() == 0);
        openOn(QStringLiteral("Voltage"));
        click(window, menuItem("endpointMenuWatch"));
        CHECK(watched(provider).size() == 1);
        CHECK(status->property("text").toString() == QStringLiteral("measure/Voltage is already watched."));

        // A group: Watch this group adds every Field under it, nested, in tree order.
        openOn(QStringLiteral("device"));
        CHECK(!menuItem("endpointMenuWatch")->isEnabled());
        CHECK(menuItem("endpointMenuWatchGroup")->isEnabled());
        CHECK(!menuItem("endpointMenuDetails")->isEnabled());
        click(window, menuItem("endpointMenuWatchGroup"));
        CHECK(watched(provider) == (QStringList{QStringLiteral("measure/Voltage"), QStringLiteral("device/config/Gain"),
                                                QStringLiteral("device/config/Offset"), QStringLiteral("device/Name")}));
        CHECK(status->property("text").toString().startsWith(QStringLiteral("Watching 3 from device;")));
        // A group with only a Command offers the action and says why nothing happened.
        const int before = provider->property("submissions").toInt();
        openOn(QStringLiteral("control"));
        click(window, menuItem("endpointMenuWatchGroup"));
        CHECK(provider->property("submissions").toInt() == before);
        CHECK(status->property("text").toString() == QStringLiteral("Nothing in control can be watched."));

        // A Command: no Watch; Show details selects it.
        openOn(QStringLiteral("Reset"));
        CHECK(!menuItem("endpointMenuWatch")->isEnabled());
        click(window, menuItem("endpointMenuDetails"));
        CHECK(treeOf(provider)->property("selections").toInt() == 1);
        CHECK(treeOf(provider)->property("selectedEndpointIndex").value<QModelIndex>() == reset);

        // Copy path puts the dotted path on the clipboard.
        QGuiApplication::clipboard()->clear();
        openOn(QStringLiteral("Current"));
        click(window, menuItem("endpointMenuCopyPath"));
        CHECK(QGuiApplication::clipboard()->text() == QStringLiteral("measure/Current"));
        CHECK(status->property("text").toString() == QStringLiteral("Copied measure/Current."));
        // Every line the tree says goes through a translation (a provider
        // without watch boxes said these in English only): a translator that
        // marks what it is asked to translate marks them all.
        {
            MarkingTranslator marking;
            QCoreApplication::installTranslator(&marking);
            settle();
            openOn(QStringLiteral("Current"));
            click(window, menuItem("endpointMenuCopyPath"));
            CHECK(status->property("text").toString() == QStringLiteral("~Copied measure/Current."));
            openOn(QStringLiteral("control"));
            click(window, menuItem("endpointMenuWatchGroup"));
            CHECK(status->property("text").toString() == QStringLiteral("~Nothing in control can be watched."));
            openOn(QStringLiteral("Voltage"));
            click(window, menuItem("endpointMenuWatch"));
            CHECK(status->property("text").toString() == QStringLiteral("~measure/Voltage is already watched."));
            QCoreApplication::removeTranslator(&marking);
            settle();
        }
        // ...and so do Ctrl+C and Alt+Shift+C on the keyboard's current row.
        {
            auto* keys = qobject_cast<QItemSelectionModel*>(tree->property("selectionModel").value<QObject*>());
            CHECK(keys);
            keys->setCurrentIndex(shown(panel, voltage), QItemSelectionModel::NoUpdate);
            tree->forceActiveFocus();
            settle();
            QGuiApplication::clipboard()->clear();
            QTest::keyClick(window, Qt::Key_C, Qt::ControlModifier);
            settle();
            CHECK(QGuiApplication::clipboard()->text() == QStringLiteral("measure/Voltage"));
            QGuiApplication::clipboard()->clear();
            QTest::keyClick(window, Qt::Key_C, Qt::AltModifier | Qt::ShiftModifier);
            settle();
            CHECK(QGuiApplication::clipboard()->text() == QStringLiteral("measure/Voltage"));
        }

        // The Menu key and Shift+F10 open the menu on the keyboard's current row.
        auto* selection = qobject_cast<QItemSelectionModel*>(tree->property("selectionModel").value<QObject*>());
        CHECK(selection);
        selection->setCurrentIndex(shown(panel, voltage), QItemSelectionModel::NoUpdate);
        tree->forceActiveFocus();
        settle();
        QTest::keyClick(window, Qt::Key_Menu);
        settle();
        CHECK(menu->property("visible").toBool());
        CHECK(evaluate(menu, QStringLiteral("target === treeActionsModel.index(0, 0, treeActionsModel.index(0, 0))")).toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        settle();
        CHECK(!menu->property("visible").toBool());
        tree->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_F10, Qt::ShiftModifier);
        settle();
        CHECK(menu->property("visible").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        settle();
        // A current row scrolled out of view still gets its menu: the tree
        // brings the row into view first.
        window->resize(600, 260);
        settle();
        tree->setProperty("contentY", tree->property("originY"));
        settle();
        const auto start = model.index(0, 0, model.index(2, 0));
        // Fully expanded, "Start" is row 10: below the short tree's last row.
        CHECK(tree->property("bottomRow").toInt() < 10);
        selection->setCurrentIndex(shown(panel, start), QItemSelectionModel::NoUpdate);
        tree->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Menu);
        settle();
        CHECK(menu->property("visible").toBool());
        CHECK(tree->property("bottomRow").toInt() >= 10);
        CHECK(evaluate(menu, QStringLiteral("target === treeActionsModel.index(0, 0, treeActionsModel.index(2, 0))")).toBool());
        CHECK(!menuItem("endpointMenuWatch")->isEnabled() && menuItem("endpointMenuDetails")->isEnabled());
        QTest::keyClick(window, Qt::Key_Escape);
        settle();
        window->resize(600, 700);
        settle();

        // While polling the Watchlist cannot change: the actions say so.
        CHECK(provider->setProperty("watchActive", true));
        openOn(QStringLiteral("Current"));
        CHECK(!menuItem("endpointMenuWatch")->isEnabled());
        QTest::keyClick(window, Qt::Key_Escape);
        settle();
        CHECK(!evaluate(panel, QStringLiteral("watchIndex(searchSource.index(1, 0, searchSource.index(0, 0)))")).toBool());
        CHECK(status->property("text").toString() == QStringLiteral("Stop polling to change the Watchlist."));
        CHECK(provider->setProperty("watchActive", false));

        // find(): the host's Ctrl+K focuses the search with a query, and the
        // tree is filtered in place (the Device tree design, G1): Enter makes
        // the next match current and selected, Details showing it; Space in
        // the tree watches it, as its box does.
        auto* search = named(panel, "endpointSearch");
        auto* searchStatus = named(panel, "endpointSearchStatus");
        CHECK(search && searchStatus);
        const auto current = [&] { return selection->currentIndex(); };
        CHECK(QMetaObject::invokeMethod(panel, "find", Q_ARG(QVariant, QStringLiteral("Current"))));
        QTest::qWait(250);
        CHECK(search->hasActiveFocus() && search->property("text").toString() == QStringLiteral("Current"));
        CHECK(searchStatus->property("text").toString() == QStringLiteral("1 match"));
        CHECK(tree->property("rows").toInt() == 2);
        const int findSelections = treeOf(provider)->property("selections").toInt();
        QTest::keyClick(window, Qt::Key_Return);
        settle();
        const auto currentField = model.index(1, 0, model.index(0, 0));
        CHECK(treeOf(provider)->property("selections").toInt() == findSelections + 1);
        CHECK(treeOf(provider)->property("selectedEndpointIndex").value<QModelIndex>() == currentField);
        CHECK(current() == shown(panel, currentField));
        CHECK(searchStatus->property("text").toString() == QStringLiteral("1 of 1 matches"));
        CHECK(!watched(provider).contains(QStringLiteral("measure/Current")));
        // Down enters the tree at the match; Space watches it there.
        QTest::keyClick(window, Qt::Key_Down);
        settle();
        CHECK(tree->hasActiveFocus() && current() == shown(panel, currentField));
        // This provider marks Fields for "Add N": Space marks the match, as its box.
        QTest::keyClick(window, Qt::Key_Space);
        settle();
        CHECK(evaluate(panel, QStringLiteral("watchMarks.length")).toInt() == 1);
        QTest::keyClick(window, Qt::Key_Space);
        settle();
        CHECK(evaluate(panel, QStringLiteral("watchMarks.length")).toInt() == 0);
        // A Command is found and opened the same way.
        const int selections = treeOf(provider)->property("selections").toInt();
        CHECK(QMetaObject::invokeMethod(panel, "find", Q_ARG(QVariant, QStringLiteral("Start"))));
        QTest::qWait(250);
        CHECK(searchStatus->property("text").toString() == QStringLiteral("1 match"));
        QTest::keyClick(window, Qt::Key_Enter);
        settle();
        CHECK(treeOf(provider)->property("selections").toInt() == selections + 1);
        CHECK(treeOf(provider)->property("selectedEndpointIndex").value<QModelIndex>() == model.index(0, 0, model.index(2, 0)));
        // An Enter pressed before the filter has settled acts on the text typed.
        CHECK(QMetaObject::invokeMethod(panel, "find", Q_ARG(QVariant, QStringLiteral("Offset"))));
        QTest::keyClick(window, Qt::Key_Return);
        settle();
        CHECK(treeOf(provider)->property("selectedEndpointIndex").value<QModelIndex>() == offset);
        CHECK(searchStatus->property("text").toString() == QStringLiteral("1 of 1 matches"));
        // With nothing to step to, Enter goes on to the host; with a match
        // the panel keeps it.
        auto* host = named(window->contentItem(), "treeActionsHost");
        CHECK(host);
        CHECK(QMetaObject::invokeMethod(panel, "find", Q_ARG(QVariant, QStringLiteral("no-such-endpoint"))));
        QTest::qWait(250);
        CHECK(searchStatus->property("text").toString() == QStringLiteral("Nothing matches “no-such-endpoint”."));
        CHECK(tree->property("rows").toInt() == 0);
        const int returns = host->property("returns").toInt();
        QTest::keyClick(window, Qt::Key_Return);
        settle();
        CHECK(host->property("returns").toInt() == returns + 1);
        CHECK(QMetaObject::invokeMethod(panel, "find", Q_ARG(QVariant, QStringLiteral("Voltage"))));
        QTest::qWait(250);
        QTest::keyClick(window, Qt::Key_Return);
        settle();
        CHECK(host->property("returns").toInt() == returns + 1);
        // A group is found by its name and stays folded, everything under it
        // kept; a match below it is not counted again. Enter makes it current
        // and asks the provider nothing.
        CHECK(QMetaObject::invokeMethod(panel, "find", Q_ARG(QVariant, QStringLiteral("config"))));
        QTest::qWait(250);
        CHECK(searchStatus->property("text").toString() == QStringLiteral("1 match"));
        const int groupSelections = treeOf(provider)->property("selections").toInt();
        QTest::keyClick(window, Qt::Key_Return);
        settle();
        CHECK(treeOf(provider)->property("selections").toInt() == groupSelections);
        const auto configGroup = model.index(0, 0, model.index(1, 0));
        CHECK(current() == shown(panel, configGroup));
        // The menu opens on the current match, as on any row.
        tree->forceActiveFocus();
        settle();
        QTest::keyClick(window, Qt::Key_Menu);
        settle();
        CHECK(menu->property("visible").toBool());
        CHECK(evaluate(menu, QStringLiteral("target === treeActionsModel.index(0, 0, treeActionsModel.index(1, 0))")).toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        settle();
        // Enter on the group in the tree folds and unfolds it.
        tree->forceActiveFocus();
        settle();
        CHECK(tree->property("rows").toInt() == 2);
        QTest::keyClick(window, Qt::Key_Return);
        settle();
        CHECK(tree->property("rows").toInt() == 4);
        QTest::keyClick(window, Qt::Key_Return);
        settle();
        CHECK(tree->property("rows").toInt() == 2);
        // Ctrl+F from the tree goes back to the field.
        QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
        settle();
        CHECK(search->hasActiveFocus());
        // Without a query, find() only focuses the field and keeps its text.
        CHECK(QMetaObject::invokeMethod(panel, "find", Q_ARG(QVariant, QVariant())));
        CHECK(search->property("text").toString() == QStringLiteral("config"));
        CHECK(QMetaObject::invokeMethod(panel, "find", Q_ARG(QVariant, QString())));
        QTest::qWait(250);
        settle();
        // A model without a kind role: its rows are worked out - a row that
        // is not an endpoint a group, at the top too (one tree of groups, the
        // designer's review of 20 November 2026), an endpoint a value.
        const auto glyph = [&](const QString& name) {
            auto* row = rowNamed(window->contentItem(), name);
            auto* icon = row ? named(row, "kindIcon") : nullptr;
            return icon ? icon->property("name").toString() : QString();
        };
        CHECK(glyph(QStringLiteral("measure")) == QStringLiteral("group"));
        CHECK(rowNamed(window->contentItem(), QStringLiteral("measure"))->property("shownKind").toString() == QStringLiteral("group"));
        CHECK(rowNamed(window->contentItem(), QStringLiteral("config"))->property("shownKind").toString() == QStringLiteral("group"));
        CHECK(glyph(QStringLiteral("Voltage")) == QStringLiteral("value"));
        // A structural change closes an open menu and drops its index: no
        // action can reach the provider with an index from before the change.
        openOn(QStringLiteral("Name"));
        CHECK(evaluate(menu, QStringLiteral("target !== undefined")).toBool());
        model.removeRow(2);
        settle();
        CHECK(!menu->property("visible").toBool());
        CHECK(evaluate(menu, QStringLiteral("target === undefined")).toBool());
        const int submissionsBefore = provider->property("submissions").toInt();
        // A closed menu's items are out of the scene; reach them through the menu.
        auto* staleWatch = menu->findChild<QQuickItem*>(QStringLiteral("endpointMenuWatch"));
        CHECK(staleWatch && !staleWatch->isEnabled());
        CHECK(QMetaObject::invokeMethod(staleWatch, "triggered"));
        settle();
        CHECK(provider->property("submissions").toInt() == submissionsBefore);
        auto* staleDetails = menu->findChild<QQuickItem*>(QStringLiteral("endpointMenuDetails"));
        CHECK(staleDetails && !staleDetails->isEnabled());
        const int selectionsBefore = treeOf(provider)->property("selections").toInt();
        CHECK(QMetaObject::invokeMethod(staleDetails, "triggered"));
        settle();
        CHECK(treeOf(provider)->property("selections").toInt() == selectionsBefore);
        // Watch all Fields: every Field of the tree in tree order, Commands left
        // out, from any row's menu.
        CHECK(provider->setProperty("watched", QVariant(QStringList())));
        openOn(QStringLiteral("Voltage"));
        CHECK(menuItem("endpointMenuWatchAll")->isEnabled());
        click(window, menuItem("endpointMenuWatchAll"));
        CHECK(watched(provider) == (QStringList{QStringLiteral("measure/Voltage"), QStringLiteral("measure/Current"),
                                                QStringLiteral("device/config/Gain"), QStringLiteral("device/config/Offset"),
                                                QStringLiteral("device/Name")}));
        CHECK(status->property("text").toString().startsWith(QStringLiteral("Watching 5 from the device;")));
        CHECK(provider->setProperty("watchActive", true));
        openOn(QStringLiteral("Voltage"));
        CHECK(!menuItem("endpointMenuWatchAll")->isEnabled());
        QTest::keyClick(window, Qt::Key_Escape);
        settle();
        CHECK(provider->setProperty("watchActive", false));
        // The drag badges of three panels, eight images made in each: all
        // written inside one folder made for this process that only its owner
        // can use - never a guessable name in the shared temporary folder.
        {
            QQmlComponent component(&engine);
            component.setData("import QtQuick\nimport Telemetry.UX\nWindow { width: 300; height: 200; visible: true\n"
                              "property string folder: DragImages.directory()\n"
                              "DragBadge { objectName: \"b1\" }\nDragBadge { objectName: \"b2\" }\nDragBadge { objectName: \"b3\" } }",
                              QUrl());
            std::unique_ptr<QObject> badges(component.create());
            CHECK(badges);
            const QString folder = badges->property("folder").toString();
            CHECK(!folder.isEmpty() && QDir(folder).exists());
            CHECK(folder.startsWith(QDir::tempPath()) && QFileInfo(folder).dir().path() == QDir::tempPath());
#if !defined(Q_OS_WIN)
            // Only its owner: no group or other bit (Linux reports the owner's
            // rights twice, as Owner and as User, so the owner's are not compared whole).
            const auto rights = QFileInfo(folder).permissions();
            CHECK((rights & QFileDevice::WriteOwner) && !(rights & (QFileDevice::ReadGroup | QFileDevice::WriteGroup |
                                                                    QFileDevice::ExeGroup | QFileDevice::ReadOther |
                                                                    QFileDevice::WriteOther | QFileDevice::ExeOther)));
#endif
            for (const char* name : {"b1", "b2", "b3"}) {
                auto* badge = badges->findChild<QObject*>(QString::fromLatin1(name));
                CHECK(badge);
                for (int i = 0; i < 8; ++i) {
                    const auto last = badge->property("image").toUrl();
                    CHECK(QMetaObject::invokeMethod(badge, "make", Q_ARG(QVariant, QStringLiteral("field")),
                                                    Q_ARG(QVariant, QStringLiteral("a/b")), Q_ARG(QVariant, QString())));
                    for (int waited = 0; badge->property("image").toUrl() == last && waited < 100; ++waited)
                        QTest::qWait(50);
                    const auto image = badge->property("image").toUrl();
                    CHECK(image != last && image.isLocalFile() && QFileInfo(image.toLocalFile()).exists() &&
                          QFileInfo(image.toLocalFile()).absolutePath() == QFileInfo(folder).absoluteFilePath());
                }
            }
            CHECK(QDir(folder).entryList(QDir::Files).size() <= 8);
            // The folder goes with the process: a child makes one and exits.
            QProcess child;
            child.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--drag-folder")});
            CHECK(child.waitForFinished(60000) && child.exitCode() == 0);
            const QString gone = QString::fromLocal8Bit(child.readAllStandardOutput()).trimmed();
            CHECK(!gone.isEmpty() && gone != folder && !QDir(gone).exists());
        }
        CHECK(warnings == 0);
        std::printf("QML tree-actions checks=%d warnings=0\n", checks);
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "QML tree-actions check %d failed: %s\n", checks, e.what());
        return 1;
    }
}
#include "TreeActions.moc"
