// The Details layout spec's checks (§11, 1-16) and the action feedback's,
// in a real QQuickWindow: Details and the Batch over host-owned fake
// providers whose tables are real ValueModels made from a real descriptor -
// a structure-only state (resetShape) for a Field's values and a Service's
// response, a request editor's draft for a Command's arguments and a
// Service's request - and a Field's definition as Details' provider gives
// it. MIT.
#include <Telemetry/UX/BatchList.hpp>
#include "../support/PanelFakes.hpp"
#include <Telemetry/UX/ColumnArrangement.hpp>
#include <Telemetry/UX/QmlTypes.hpp>
#include <Telemetry/UX/DynamicModels.hpp>
#include "PathLabelChecks.hpp"
#include "../support/ColumnSizingChecks.hpp"
#include <integration/inspector/SnapshotStore.hpp>
#include <integration/workbench/RequestEditor.hpp>
#include <telemetry/Telemetry.hpp>
#include <telemetry/descriptor/Descriptor.hpp>
#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QItemSelectionModel>
#include <QtCore/QPersistentModelIndex>
#include <QtCore/QSortFilterProxyModel>
#include <QtCore/QTranslator>
#include <QtGui/QFont>
#include <QtGui/QGuiApplication>
#include <QtGui/QStandardItemModel>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlContext>
#include <QtQml/QQmlExpression>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtQuickControls2/QQuickStyle>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <stdexcept>

namespace {
int checks = 0, warnings = 0;
void check(bool condition, const char* expression, int line)
{
	++checks;
	if (!condition)
		throw std::runtime_error(std::string(expression) + " (line " + std::to_string(line) + ")");
}
#define CHECK(x) check(bool(x), #x, __LINE__)

namespace ux = telemetry::ux;
namespace rt = telemetry::runtime;
namespace ins = telemetry::integration::inspector;
namespace wb = telemetry::integration::workbench;
using Category = telemetry::descriptor::Category;

// The demo device of the spec's mocks: device.Config, control.Reset,
// control.SetEnabled and control.Scale; and device.Table, a Field of about
// 2,000 rows for the cost of "*".
namespace demo {
struct Config {
	float Gain = 1.0f;
	bool Enabled = false;
	std::uint32_t SamplePeriodMs = 100;
};
struct SetEnabledArguments {
	bool enabled = false;
};
struct ScaleRequest {
	float value = 0;
	float factor = 0;
};
struct ScaleResult {
	float result = 0;
};
struct Device {
	Config config{};
	std::array<Config, 500> table{};
	Config read() const noexcept { return config; }
	telemetry::WriteResult write(const Config& value) noexcept
	{
		config = value;
		return telemetry::WriteResult::Applied;
	}
	std::array<Config, 500> readTable() const noexcept { return table; }
	telemetry::CommandResult reset() noexcept { return telemetry::CommandResult::Executed; }
	telemetry::CommandResult setEnabled(const SetEnabledArguments&) noexcept { return telemetry::CommandResult::Executed; }
	telemetry::ServiceResult<ScaleResult> scale(const ScaleRequest& request) noexcept
	{
		return telemetry::ServiceResult<ScaleResult>::success({request.value * request.factor});
	}
};
inline Device device;
inline constexpr telemetry::Model model{
    telemetry::group("device",
        telemetry::field<&Device::read, &Device::write>("Config", device),
        telemetry::field<&Device::readTable>("Table", device)),
    telemetry::group("control",
        telemetry::command<&Device::reset>("Reset", device),
        telemetry::command<&Device::setEnabled>("SetEnabled", device),
        telemetry::service<&Device::scale>("Scale", device))};
inline constexpr telemetry::descriptor::Descriptor descriptor{model};
inline constexpr auto descriptorBytes = telemetry::descriptor::packDescriptor<descriptor>();
} // namespace demo

// The descriptor parsed once: the schema the tables are made from.
struct Schema {
	std::array<std::byte, demo::descriptorBytes.size()> bytes = demo::descriptorBytes;
	std::array<rt::RuntimeType, 32> types{};
	std::array<rt::RuntimeMember, 32> members{};
	std::array<rt::RuntimeEnumEntry, 4> enums{};
	std::array<rt::RuntimeCatalog, 8> catalogs{};
	std::array<rt::RuntimeEndpoint, 8> endpoints{};
	rt::RuntimeSchemaWorkspace workspace{types, members, enums, catalogs, endpoints};
	rt::RuntimeSchema schema;
	Schema()
	{
		const auto parsed = rt::RuntimeSchema::parse(bytes, workspace);
		CHECK(parsed);
		schema = parsed.schema;
	}
	const rt::RuntimeEndpoint& endpoint(Category category, const char* name) const
	{
		for (const auto& item : schema.endpoints(category))
			if (item.name == std::string_view{name})
				return item;
		throw std::runtime_error(std::string("no endpoint ") + name);
	}
};

// A Field's definition as Details' provider has it: the endpoint tree's
// rows with their types, filtered to the selected Field (the twin of
// EndpointDefinitionModel, as MetadataTree.cpp's).
class Definitions final : public QSortFilterProxyModel {
public:
	QPersistentModelIndex selected;
	void select(const QModelIndex& index)
	{
		beginFilterChange();
		selected = index;
		endFilterChange(Direction::Rows);
	}
	QModelIndex rootIndex() const { return selected.isValid() ? mapFromSource(selected.parent()) : QModelIndex{}; }
protected:
	bool filterAcceptsRow(int row, const QModelIndex& parent) const override
	{
		if (!selected.isValid() || !sourceModel())
			return false;
		const auto index = sourceModel()->index(row, 0, parent);
		for (QModelIndex p = selected; p.isValid(); p = p.parent())
			if (p == index)
				return true;
		for (QModelIndex p = index.parent(); p.isValid(); p = p.parent())
			if (p == selected)
				return true;
		return false;
	}
};
class EndpointTree final : public QStandardItemModel {
public:
	enum Role { Name = Qt::UserRole + 1, Detail, IsEndpoint, TypeText };
	QStandardItem* config = nullptr;
	EndpointTree()
	{
		setItemRoleNames({{Name, "name"}, {Detail, "detail"}, {IsEndpoint, "isEndpoint"}, {TypeText, "typeText"}});
		auto* group = add(nullptr, QStringLiteral("device"), QStringLiteral("1 Field"), false);
		config = add(group, QStringLiteral("Config"), QStringLiteral("struct (3)"), true);
		add(config, QStringLiteral("Gain"), QStringLiteral("f32"), false);
		add(config, QStringLiteral("Enabled"), QStringLiteral("bool"), false);
		add(config, QStringLiteral("SamplePeriodMs"), QStringLiteral("u32"), false);
	}
	QStandardItem* add(QStandardItem* parent, const QString& name, const QString& type, bool endpoint)
	{
		auto* item = new QStandardItem;
		item->setData(name, Name);
		item->setData(type, Detail);
		item->setData(endpoint, IsEndpoint);
		item->setData(type, TypeText);
		(parent ? parent->appendRow(item) : appendRow(item));
		return item;
	}
};

// Details' facet as the panel reads it; every value a fixture sets. It
// derives from EndpointDetails alone, and so is also the Batch's item (which
// offers no actions). The fields carry a trailing underscore where a facet
// member has the name.
class Provider final : public ux::EndpointDetails {
	Q_OBJECT
	// The Batch item's own.
	Q_PROPERTY(int item MEMBER item NOTIFY changed)
	Q_PROPERTY(QString operation MEMBER operation NOTIFY changed)
	Q_PROPERTY(bool historical MEMBER historical NOTIFY changed)
	Q_PROPERTY(telemetry::ux::DeviceTree* tree READ treeFacet CONSTANT)
public:
	explicit Provider(Definitions* shared) : definitionRows(shared), fields(*this), callers(*this) {}
	QString selection() const override { return selection_; }
	QAbstractItemModel* values() const override { return const_cast<ux::ValueModel*>(&valueRows); }
	QAbstractItemModel* responses() const override { return const_cast<ux::ValueModel*>(&responseRows); }
	bool commandSelected() const override { return commandSelected_; }
	bool serviceSelected() const override { return serviceSelected_; }
	QVariantMap selectionInfo() const override { return selectionInfo_; }
	QAbstractItemModel* definitions() const override { return definitionRows; }
	QModelIndex definitionRootIndex() const override { return definitionRows ? definitionRows->rootIndex() : QModelIndex{}; }
	QString serviceResponseEndpoint() const override { return responseEndpoint; }
	bool editing() const override { return editing_; }
	bool canEdit() const override { return canEdit_; }
	QVariantMap status() const override { return detailsStatus; }
	QString valueNote() const override { return valueNote_; }
	bool switchable() const override { return switchable_; }
	bool connected() const override { return connected_; }
	bool busy() const override { return busy_; }
	bool allowMutations() const override { return allowMutations_; }
	void setAllowMutations(bool allowed) override { allowMutations_ = allowed; Q_EMIT changed(); }
	ux::FieldActions* fieldActions() const override { return offerActions ? const_cast<Fields*>(&fields) : nullptr; }
	ux::CallActions* calls() const override { return offerActions ? const_cast<Callers*>(&callers) : nullptr; }
	bool setScalarText(const QModelIndex&, const QString&) override { return true; }
	bool setOperation(const QString&) override { return true; }

	ux::ValueModel valueRows, responseRows;
	Definitions* definitionRows = nullptr;
	QString selection_, responseEndpoint, valueNote_, operation;
	QVariantMap selectionInfo_, detailsStatus;
	bool connected_ = true, busy_ = false, editing_ = false, commandSelected_ = false, serviceSelected_ = false;
	bool allowMutations_ = true, canRefresh = true, canApply = false, canExecute = true, canCallService = true, canEdit_ = true;
	bool historical = false, switchable_ = false, offerActions = true;
	int item = 0, refreshes = 0, executes = 0, calls_ = 0;
	// The Device tree a breadcrumb asks to show a group; it records them.
	telemetry::ux::fakes::FakeDeviceTree* treeFacet() { return &tree; }
	telemetry::ux::fakes::FakeDeviceTree tree;
	void touch() { Q_EMIT changed(); }

private:
	class Fields final : public ux::FieldActions {
	public:
		explicit Fields(Provider& owner) : owner_(owner) {}
		bool canRefresh() const override { return owner_.canRefresh; }
		bool canApply() const override { return owner_.canApply; }
		bool refresh() override { ++owner_.refreshes; return true; }
		bool apply() override { return true; }
		void cancelEdit() override {}
	private:
		Provider& owner_;
	};
	class Callers final : public ux::CallActions {
	public:
		explicit Callers(Provider& owner) : owner_(owner) {}
		bool canExecute() const override { return owner_.canExecute; }
		bool canCallService() const override { return owner_.canCallService; }
		bool executeCommand() override { ++owner_.executes; return true; }
		bool callService() override { ++owner_.calls_; return true; }
	private:
		Provider& owner_;
	};
	Fields fields;
	Callers callers;
};

// The Batch: a BatchList of the check's own (UX-4e) - a list of items and the
// selected item as Details shows it (another Provider).
class Batch final : public telemetry::ux::BatchList {
	Q_OBJECT
public:
	enum Role { Name = Qt::UserRole + 1, Operation, Status, HasValue, Historical, Line, Changed, Failed, Uid, Outcome, Transfer, Value, ValueUnit, Old, At };
	explicit Batch(Provider* shown) : shownItem(shown)
	{
		items_.setItemRoleNames({{Name, "name"}, {Operation, "operation"}, {Status, "status"}, {HasValue, "hasValue"},
		                        {Historical, "historical"}, {Line, "line"}, {Changed, "changed"}, {Failed, "failed"},
		                        {Uid, "uid"}, {Outcome, "outcome"}, {Transfer, "transfer"},
		                        {Value, "value"}, {ValueUnit, "valueUnit"}, {Old, "old"}, {At, "at"}});
	}
	QAbstractItemModel* items() const override { return &items_; }
	ux::EndpointDetails* item() const override { return shownItem; }
	int count() const override { return total; }
	int selection() const override { return selected; }
	bool pending() const override { return running; }
	bool canExecute() const override { return canRun; }
	bool supported() const override { return true; }
	bool canAdd() const override { return true; }
	QString status() const override { return words; }
	bool attention() const override { return attend; }
	bool busy() const override { return isBusy; }
	bool allowMutations() const override { return allowed; }
	void setAllowMutations(bool allow) override
	{
		allowed = allow;
		Q_EMIT changed();
	}
	mutable QStandardItemModel items_;
	Provider* shownItem = nullptr;
	QString words;
	int total = 0, selected = -1;
	bool running = false, attend = false, canRun = true, isBusy = false, allowed = true;
	std::function<void(int)> onSelect;
	void add(const QString& name, const QString& operation, const QString& line, const QString& outcome, bool failed = false)
	{
		auto* row = new QStandardItem;
		row->setData(name, Name);
		row->setData(operation, Operation);
		row->setData(outcome == QStringLiteral("–") ? QStringLiteral("Draft") : QStringLiteral("Completed"), Status);
		row->setData(false, HasValue);
		row->setData(false, Historical);
		row->setData(line, Line);
		row->setData(false, Changed);
		row->setData(failed, Failed);
		row->setData(QString::number(items_.rowCount() + 1), Uid);
		row->setData(outcome, Outcome);
		items_.appendRow(row);
		total = items_.rowCount();
	}
	bool select(int row) override
	{
		selected = row;
		if (onSelect)
			onSelect(row);
		Q_EMIT changed();
		return true;
	}
	bool execute() override { return true; }
	int resume = 0;
	QString repeat;
	QList<int> executedFrom;
	int resumeFrom() const override { return resume; }
	bool canExecuteFrom(int) const override { return true; }
	bool executeFrom(int row) override { executedFrom << row; return true; }
	// The transfers of a stopped run, when a check gives them; nothing from the
	// first unsent item on has run, so nothing is asked there.
	QVariantList moved;
	QVariantList transfers() const override { return moved; }
	QString repeatWords(int row) const override { return !moved.isEmpty() && row >= 64 ? QString{} : repeat; }
	bool clear() override { return true; }
	bool remove(int) override { return true; }
	bool move(int, int) override { return true; }
	void touch() { Q_EMIT changed(); }
};

// The fixtures: what each kind of endpoint shows in each state, with the
// mocks' words and values.
struct Fixtures {
	Schema schema;
	EndpointTree tree;
	Definitions definitions;
	std::array<std::byte, 4096> requestMemory{}, draftMemory{}, commitMemory{};
	ins::SnapshotStore requestStore{requestMemory};
	wb::RequestEditor editor{draftMemory, commitMemory};
	Fixtures() { definitions.setSourceModel(&tree); }

	static QVariantMap status(const QString& text, bool failed = false)
	{
		return {{QStringLiteral("text"), text}, {QStringLiteral("failed"), failed}, {QStringLiteral("tip"), QString{}}};
	}
	telemetry::TypeId fieldType(const char* name) const { return schema.endpoint(Category::Field, name).typeId; }
	// A request's draft: the bytes given, editable as Details' request is.
	void draft(ux::ValueModel& values, Category category, const char* name, const QByteArray& bytes)
	{
		const auto& endpoint = schema.endpoint(category, name);
		CHECK(requestStore.admit(schema.schema, 17) == ins::ModelStatus::Ok);
		CHECK(requestStore.selectEndpoint(endpoint.id, endpoint.typeId, category) == ins::ModelStatus::Ok);
		const auto identity = requestStore.snapshotInfo();
		CHECK(requestStore.publish(rt::Input{reinterpret_cast<const std::byte*>(bytes.constData()), std::size_t(bytes.size())},
		                           identity.admission, identity.revision) == ins::ModelStatus::Ok);
		CHECK(editor.begin(requestStore) == rt::Status::Ok);
		values.setSchemaMetadata(schema.schema);
		values.setSection(ux::ValueModel::Section::Request);
		values.resetDraft(editor);
	}
	static QByteArray floats(float a, float b)
	{
		QByteArray out(8, '\0');
		std::memcpy(out.data(), &a, 4);
		std::memcpy(out.data() + 4, &b, 4);
		return out;
	}
	void reset(Provider& p)
	{
		p.busy_ = p.editing_ = p.commandSelected_ = p.serviceSelected_ = false;
		p.allowMutations_ = true;
		p.valueNote_.clear();
		p.responseEndpoint.clear();
		p.responseRows.clear();
		p.definitionRows->select({});
	}
	void field(Provider& p, bool read, const QString& status = {})
	{
		reset(p);
		p.selection_ = QStringLiteral("device/Config");
		p.selectionInfo_ = {{QStringLiteral("detail"), QStringLiteral("Field · struct (3) · 9 bytes · read and write")},
		                   {QStringLiteral("typeText"), QStringLiteral("struct (3)")}, {QStringLiteral("wireBytes"), 9},
		                   {QStringLiteral("readable"), true}, {QStringLiteral("writable"), true}};
		p.detailsStatus = Fixtures::status(status.isEmpty() ? (read ? QStringLiteral("Read 22:35:47") : QStringLiteral("Not read yet"))
		                                                      : status);
		if (read) {
			p.valueRows.resetShape(schema.schema, fieldType("Config"), ux::ValueModel::Section::Value,
			                    {{QStringLiteral("Gain"), QStringLiteral("1")}, {QStringLiteral("Enabled"), QStringLiteral("false")},
			                     {QStringLiteral("SamplePeriodMs"), QStringLiteral("100")}});
		} else {
			p.valueRows.clear();
			p.definitionRows->select(tree.config->index());
		}
		p.touch();
	}
	void table(Provider& p)
	{
		reset(p);
		p.selection_ = QStringLiteral("device/Table");
		p.selectionInfo_ = {{QStringLiteral("detail"), QStringLiteral("Field · Config[500] · 4,500 bytes · read only")},
		                   {QStringLiteral("typeText"), QStringLiteral("struct (3)[500]")}, {QStringLiteral("wireBytes"), 4500},
		                   {QStringLiteral("readable"), true}, {QStringLiteral("writable"), false}};
		p.detailsStatus = Fixtures::status(QStringLiteral("Read 22:35:47"));
		QHash<QString, QString> shown;
		for (int at = 0; at < 500; ++at)
			shown.insert(QStringLiteral("[%1].Gain").arg(at), QString::number(at));
		p.valueRows.resetShape(schema.schema, fieldType("Table"), ux::ValueModel::Section::Value, shown);
		p.touch();
	}
	void commandNone(Provider& p)
	{
		reset(p);
		p.selection_ = QStringLiteral("control/Reset");
		p.commandSelected_ = true;
		p.selectionInfo_ = {{QStringLiteral("detail"), QStringLiteral("Command · ()")}, {QStringLiteral("typeText"), QStringLiteral("()")},
		                   {QStringLiteral("wireBytes"), 0}};
		p.detailsStatus = Fixtures::status(QStringLiteral("Not executed yet"));
		p.valueRows.clear();
		p.touch();
	}
	void commandArguments(Provider& p)
	{
		reset(p);
		p.selection_ = QStringLiteral("control/SetEnabled");
		p.commandSelected_ = true;
		p.selectionInfo_ = {{QStringLiteral("detail"), QStringLiteral("Command · (bool) · 1-byte argument")},
		                   {QStringLiteral("typeText"), QStringLiteral("(bool)")}, {QStringLiteral("wireBytes"), 1}};
		p.detailsStatus = Fixtures::status(QStringLiteral("Executed 22:40:01 · accepted"));
		draft(p.valueRows, Category::Command, "SetEnabled", QByteArray(1, '\1'));
		p.touch();
	}
	// before, after or failed (an earlier response kept, stale).
	void service(Provider& p, const QString& state)
	{
		reset(p);
		p.selection_ = QStringLiteral("control/Scale");
		p.serviceSelected_ = true;
		p.selectionInfo_ = {{QStringLiteral("detail"), QStringLiteral("Service · (f32, f32) -> (f32) · 8-byte request")},
		                   {QStringLiteral("typeText"), QStringLiteral("(f32, f32) -> (f32)")}, {QStringLiteral("wireBytes"), 8},
		                   {QStringLiteral("responseTypeText"), QStringLiteral("(f32)")}, {QStringLiteral("responseWireBytes"), 4}};
		const bool before = state == QLatin1String("before");
		p.detailsStatus = before ? Fixtures::status(QStringLiteral("Not called yet"))
		                  : state == QLatin1String("after") ? Fixtures::status(QStringLiteral("Called 22:36:19 · took 19 ms"))
		                                                    : Fixtures::status(QStringLiteral("Call failed 22:41:07 · no reply in 1 s"), true);
		draft(p.valueRows, Category::Service, "Scale", before ? floats(0, 0) : floats(2, 0.5f));
		const auto& scale = schema.endpoint(Category::Service, "Scale");
		p.responseRows.resetShape(schema.schema, scale.responseTypeId, ux::ValueModel::Section::Response,
		                       before ? QHash<QString, QString>{} : QHash<QString, QString>{{QStringLiteral("result"), QStringLiteral("1")}});
		if (state == QLatin1String("failed"))
			p.responseRows.setStale(true, QStringLiteral("From the call at 22:36:19."));
		p.touch();
	}
};

void settle(int rounds = 10)
{
	for (int i = 0; i < rounds; ++i) {
		QCoreApplication::processEvents();
		QTest::qWait(25);
	}
}
QQuickItem* find(QQuickItem* root, const QString& name, bool visibleOnly = true)
{
	if (!root || (visibleOnly && !root->isVisible()))
		return nullptr;
	if (root->objectName() == name)
		return root;
	for (auto* child : root->childItems())
		if (auto* found = find(child, name, visibleOnly))
			return found;
	return nullptr;
}
void collect(QQuickItem* root, const QString& name, QList<QQuickItem*>& out, bool visibleOnly = true)
{
	if (!root || (visibleOnly && !root->isVisible()))
		return;
	if (root->objectName() == name && (!visibleOnly || (root->width() > 0 && root->height() > 0)))
		out.append(root);
	for (auto* child : root->childItems())
		collect(child, name, out, visibleOnly);
}
QList<QQuickItem*> all(QQuickItem* root, const QString& name)
{
	QList<QQuickItem*> out;
	collect(root, name, out);
	std::sort(out.begin(), out.end(), [](QQuickItem* a, QQuickItem* b) {
		return a->mapToScene(QPointF{}).y() < b->mapToScene(QPointF{}).y();
	});
	return out;
}
QQuickItem* need(QQuickItem* root, const char* name)
{
	auto* found = find(root, QString::fromLatin1(name));
	if (!found)
		throw std::runtime_error(std::string("no visible ") + name);
	return found;
}
QRectF in(QQuickItem* item, QQuickItem* reference)
{
	return item->mapRectToItem(reference, QRectF{0, 0, item->width(), item->height()});
}
bool near(qreal a, qreal b, qreal tolerance = 0.75) { return std::abs(a - b) <= tolerance; }
QColor color(QQuickItem* item, const char* name = "color") { return item->property(name).value<QColor>(); }
QColor fillOf(QQuickItem* row)
{
	auto* background = qvariant_cast<QQuickItem*>(row->property("background"));
	return background ? background->property("color").value<QColor>() : QColor{};
}
QQuickItem* rowNamed(QQuickItem* root, const char* rows, const QString& name)
{
	for (auto* row : all(root, QString::fromLatin1(rows)))
		if (row->property("cellName").toString() == name)
			return row;
	return nullptr;
}
void click(QQuickWindow* window, QQuickItem* item)
{
	const auto point = item->mapToScene(QPointF{item->width() / 2, item->height() / 2}).toPoint();
	QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, point);
	settle(4);
}
void shot(QQuickWindow* window, const QString& directory, const QString& name)
{
	CHECK(window->grabWindow().save(QDir(directory).filePath(name + QStringLiteral(".png"))));
}

// Every string 40 % longer, as a translation into a longer language would be.
class LongerWords final : public QTranslator {
public:
	QString translate(const char*, const char* source, const char*, int) const override
	{
		const auto text = QString::fromUtf8(source);
		if (text.isEmpty())
			return {};
		return text + QString(int(std::ceil(text.size() * 0.4)), QChar(0x00e5));
	}
	bool isEmpty() const override { return false; }
};
} // namespace

int main(int argc, char** argv)
{
	QGuiApplication app(argc, argv);
	QQuickStyle::setStyle(QStringLiteral("Basic"));
	// Details shows each row's kind with KindIcon (a ToolIcon).
	telemetry::ux::registerQmlTypes();
	qInstallMessageHandler([](QtMsgType type, const QMessageLogContext&, const QString& message) {
		if (type == QtWarningMsg || type == QtCriticalMsg || type == QtFatalMsg)
			++warnings;
		std::fprintf(stderr, "%s\n", qPrintable(message));
	});
	const auto output = argc > 1 ? QString::fromLocal8Bit(argv[1]) : QDir::currentPath();
	try {
		Fixtures fixtures;
		Provider details{&fixtures.definitions};
		Definitions itemDefinitions;
		itemDefinitions.setSourceModel(&fixtures.tree);
		Provider itemProvider{&itemDefinitions};
		Batch batch{&itemProvider};
		QQmlApplicationEngine engine;
		engine.rootContext()->setContextProperty(QStringLiteral("detailsProvider"), &details);
		engine.rootContext()->setContextProperty(QStringLiteral("batchFacet"), &batch);
		fixtures.field(details, true);
		engine.load(QUrl(QStringLiteral("qrc:/DetailsLayout.qml")));
		CHECK(!engine.rootObjects().isEmpty());
		auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
		CHECK(window && QTest::qWaitForWindowExposed(window));
		settle();
		auto* theme = window->property("theme").value<QObject*>();
		auto* type = window->property("type").value<QObject*>();
		CHECK(theme && type);
		const auto token = [&](const char* name) { return theme->property(name).value<QColor>(); };
		const auto size = [&](const char* name) { return type->property(name).toReal(); };
		auto* panel = need(window->contentItem(), "details");
		const qreal baseBody = size("body");

		// The blocks of the panel as the checks see them, mapped to its body column.
		struct Block {
			QString name;
			QRectF rect;
		};
		const auto blocks = [&](QQuickItem* scope) {
			auto* column = need(scope, "endpointBodyColumn");
			QList<Block> out;
			const auto add = [&](const char* name, QQuickItem* item) {
				if (item && item->isVisible() && item->height() > 0)
					out.append({QString::fromLatin1(name), in(item, column)});
			};
			add("title", find(scope, QStringLiteral("endpointSelectionTitle")));
			add("line2", find(scope, QStringLiteral("endpointSelectionInfo")));
			add("status", find(scope, QStringLiteral("endpointStatusLine")));
			add("strip", find(scope, QStringLiteral("endpointRefusal")));
			add("valueHeading", find(scope, QStringLiteral("valueTableHeader")));
			add("quiet", find(scope, QStringLiteral("noArgumentsLabel")));
			add("valueTree", find(scope, QStringLiteral("valueTableSlot")));
			add("metadataTree", find(scope, QStringLiteral("metadataTableSlot")));
			add("valueNote", find(scope, QStringLiteral("valueSectionCaption")));
			add("responseHeading", find(scope, QStringLiteral("responseTableHeader")));
			add("responseQuiet", find(scope, QStringLiteral("noResponseLabel")));
			add("responseTree", find(scope, QStringLiteral("responseTableSlot")));
			add("responseNote", find(scope, QStringLiteral("responseStaleNote")));
			return out;
		};
		struct Named {
			const char* name;
			std::function<void()> show;
		};
		const QList<Named> kinds{
		    {"field", [&] { fixtures.field(details, true); }},
		    {"field-unread", [&] { fixtures.field(details, false); }},
		    {"command-none", [&] { fixtures.commandNone(details); }},
		    {"command-args", [&] { fixtures.commandArguments(details); }},
		    {"service-before", [&] { fixtures.service(details, QStringLiteral("before")); }},
		    {"service-after", [&] { fixtures.service(details, QStringLiteral("after")); }},
		    {"service-failed", [&] { fixtures.service(details, QStringLiteral("failed")); }}};
		const auto showKind = [&](const Named& kind) {
			kind.show();
			settle();
		};

		const auto layoutChecks = [&](bool exact) {
			// 1. Height does not matter; 2. fixed gaps, consecutive tops.
			for (const auto& kind : kinds) {
				window->setWidth(560);
				QList<QList<Block>> seen;
				for (const int height : {300, 700, 1400}) {
					window->setHeight(height);
					showKind(kind);
					seen.append(blocks(panel));
				}
				CHECK(seen[0].size() >= 4);
				for (int at = 1; at < seen.size(); ++at) {
					CHECK(seen[at].size() == seen[0].size());
					for (int b = 0; b < seen[0].size(); ++b)
						CHECK(seen[at][b].name == seen[0][b].name && near(seen[at][b].rect.top(), seen[0][b].rect.top()));
				}
				const auto& shown = seen[1];
				const auto top = [&](const QString& name) {
					for (const auto& block : shown)
						if (block.name == name)
							return block.rect;
					return QRectF{};
				};
				CHECK(near(top(QStringLiteral("title")).top(), size("groupSpacing")));
				CHECK(near(top(QStringLiteral("status")).top(), top(QStringLiteral("title")).bottom() + size("tight")));
				CHECK(near(top(QStringLiteral("line2")).top(), top(QStringLiteral("status")).bottom() + size("tight")));
				const auto above = top(QStringLiteral("strip")).isNull() ? top(QStringLiteral("line2")) : top(QStringLiteral("strip"));
				CHECK(near(top(QStringLiteral("valueHeading")).top(), above.bottom() + size("groupSpacing")));
				// No gap between two consecutive blocks exceeds sectionSpacing;
				// blocks never overlap.
				QList<QRectF> ordered;
				for (const auto& block : shown)
					ordered.append(block.rect);
				std::sort(ordered.begin(), ordered.end(), [](const QRectF& a, const QRectF& b) { return a.top() < b.top(); });
				for (int at = 1; at < ordered.size(); ++at) {
					CHECK(ordered[at].top() >= ordered[at - 1].bottom() - 0.75);
					CHECK(ordered[at].top() - ordered[at - 1].bottom() <= size("sectionSpacing") + 0.75);
				}
				if (!top(QStringLiteral("responseHeading")).isNull()) {
					const auto last = !top(QStringLiteral("valueNote")).isNull() ? top(QStringLiteral("valueNote"))
					                  : !top(QStringLiteral("valueTree")).isNull() ? top(QStringLiteral("valueTree"))
					                                                               : top(QStringLiteral("quiet"));
					CHECK(near(top(QStringLiteral("responseHeading")).top(), last.bottom() + size("sectionSpacing")));
				}
				// The pane's content ends at the last block and the bottom padding.
				auto* body = need(panel, "endpointBodyScroll");
				CHECK(near(body->property("contentHeight").toReal(), ordered.last().bottom() + size("groupSpacing")));
				if (exact && QString::fromLatin1(kind.name) == QStringLiteral("service-after")) {
					std::printf("Details layout service-after tops: title %g line2 %g status %g request %g rows %g note %g response %g "
					            "row %g content %g (caption line %g)\n",
					            top(QStringLiteral("title")).top(), top(QStringLiteral("line2")).top(), top(QStringLiteral("status")).top(),
					            top(QStringLiteral("valueHeading")).top(), top(QStringLiteral("valueTree")).top(),
					            top(QStringLiteral("valueNote")).top(), top(QStringLiteral("responseHeading")).top(),
					            top(QStringLiteral("responseTree")).top(), body->property("contentHeight").toReal(),
					            top(QStringLiteral("line2")).height());
					std::fflush(stdout);
					// At 100 % with Segoe UI's 16 px caption line: 8, 35, 54, 78,
					// 100, 160, 182, content 212; with another caption line c the
					// same sums.
					const auto c = top(QStringLiteral("line2")).height();
					CHECK(c >= 12 && c <= 18);
					// What happened stands under the title, what it is under that.
					CHECK(near(top(QStringLiteral("title")).top(), 8) && near(top(QStringLiteral("status")).top(), 35));
					CHECK(near(top(QStringLiteral("line2")).top(), 38 + c) && near(top(QStringLiteral("valueHeading")).top(), 46 + 2 * c));
					// No standing words under the request: the place is for news.
					CHECK(near(top(QStringLiteral("valueTree")).top(), 68 + 2 * c) && top(QStringLiteral("valueNote")).isNull());
					CHECK(near(top(QStringLiteral("responseHeading")).top(), 128 + 2 * c) &&
					      near(top(QStringLiteral("responseTree")).top(), 150 + 2 * c));
					CHECK(near(body->property("contentHeight").toReal(), 180 + 2 * c));
				}
			}
			// 4. One arrangement: Request above Response at every width, the
			// heading rows on the pane's full width, Value and Type at one x.
			fixtures.service(details, QStringLiteral("after"));
			window->setHeight(700);
			for (const int width : {360, 560, 900, 1200}) {
				window->setWidth(width);
				settle();
				auto* column = need(panel, "endpointBodyColumn");
				auto* request = need(panel, "valueTableHeader");
				auto* response = need(panel, "responseTableHeader");
				const auto requestRect = in(request, column), responseRect = in(response, column);
				CHECK(near(requestRect.left(), 0) && near(responseRect.left(), 0));
				CHECK(near(requestRect.width(), responseRect.width()) && near(requestRect.width(), column->width()));
				CHECK(responseRect.top() > in(need(panel, "valueTree"), column).bottom());
				const auto labelX = [&](QQuickItem* heading, const char* name) {
					return in(need(heading, name), column).left();
				};
				CHECK(near(labelX(request, "tableHeadingValue"), labelX(response, "tableHeadingValue")));
				// The reply's room is the request's: at the narrowest, Type may give
				// way, in both at once (DE-2).
				const bool typed = find(request, QStringLiteral("tableHeadingType"));
				CHECK(typed == bool(find(response, QStringLiteral("tableHeadingType"))) && (typed || width < 560));
				CHECK(!typed || near(labelX(request, "tableHeadingType"), labelX(response, "tableHeadingType")));
				// 7. Grid lines: everything on L and R.
				const auto left = size("padding");
				CHECK(near(in(need(panel, "endpointSelectionTitle"), column).left(), left));
				CHECK(near(in(need(panel, "endpointSelectionInfo"), column).left(), left));
				CHECK(near(in(need(panel, "endpointStatusLine"), column).left(), left));
				CHECK(near(in(need(request, "tableHeadingName"), column).left(), left));
				const auto right = column->width() - size("padding");
				CHECK(near(in(need(panel, "callServiceButton"), column).right(), right));
				CHECK(near(in(need(request, typed ? "tableHeadingType" : "tableHeadingValue"), column).right(), right));
				auto* row = all(panel, QStringLiteral("valueRow")).value(0);
				CHECK(row);
				auto* fill = qvariant_cast<QQuickItem*>(row->property("background"));
				CHECK(fill && near(in(fill, column).left(), 0) && near(in(fill, column).width(), column->width()));
				CHECK(near(column->width(), panel->width()));
			}
			// 6. No arguments.
			fixtures.commandNone(details);
			window->setWidth(560);
			settle();
			{
				auto* column = need(panel, "endpointBodyColumn");
				CHECK(need(panel, "endpointSelectionInfo")->property("text").toString() == QStringLiteral("Command · ()"));
				auto* heading = need(panel, "valueTableHeader");
				CHECK(need(heading, "tableHeadingName")->property("text").toString() == QStringLiteral("Arguments"));
				CHECK(!find(heading, QStringLiteral("tableHeadingValue")) && !find(heading, QStringLiteral("tableHeadingType")));
				CHECK(!find(heading, QStringLiteral("tableHeadingRule")));
				auto* quiet = need(panel, "noArgumentsLabel");
				CHECK(quiet->property("text").toString() == QStringLiteral("No arguments."));
				CHECK(near(in(quiet, column).top(), in(heading, column).bottom()));
				CHECK(near(quiet->height(), size("rowHeight")));
				CHECK(near(in(quiet, column).left(), size("padding") + size("indent")));
			}
		};
		// DE-3: the status has a line of its own, so its length moves no button,
		// and a second line of it is all that ever moves the rows.
		window->setHeight(700);
		for (const int width : {700, 1100}) {
			window->setWidth(width);
			fixtures.field(details, true);
			const QVariantMap widest{{QStringLiteral("compactForm"), true}, {QStringLiteral("widestValue"), QStringLiteral("-1.17549435e-38")},
			                         {QStringLiteral("widestType"), QStringLiteral("struct (3)")}, {QStringLiteral("widestUnit"), QString{}},
			                         {QStringLiteral("widestNames"), QVariantList{QStringList{QStringLiteral("Config")},
			                                                                      QStringList{QStringLiteral("SamplePeriodMs")}}}};
			details.selectionInfo_.insert(widest);
			QRectF read, firstRow, facts;
			for (const int length : {0, 60, 200, 600}) {
				const auto words = QStringLiteral("The device says what it did and why, one word more. ").repeated(12).left(length);
				details.detailsStatus = Fixtures::status(words, length > 60);
				details.touch();
				settle();
				auto* column = need(panel, "endpointBodyColumn");
				auto* line = need(panel, "endpointStatusLine");
				const auto button = in(need(panel, "refreshButton"), column);
				const auto row = in(all(panel, QStringLiteral("valueRow")).value(0), column);
				const auto beside = find(panel, QStringLiteral("endpointFacts"));
				const auto lines = length == 0 ? 1 : line->property("lineCount").toInt();
				if (length == 0) {
					read = button;
					firstRow = row;
					facts = beside ? in(beside, column) : QRectF{};
				}
				CHECK(near(button.left(), read.left()) && near(button.top(), read.top()) && near(button.width(), read.width()));
				CHECK(in(line, column).top() >= button.bottom() - 0.75);
				CHECK(lines <= 2 && near(row.top(), firstRow.top() + (lines - 1) * line->height() / lines));
				CHECK(beside && near(in(beside, column).left(), facts.left()));
				// Past two lines the tooltip has the whole, and a screen reader hears it.
				CHECK(line->property("truncated").toBool() == (length == 600));
				CHECK(line->property("text").toString() == words);
			}
		}

		layoutChecks(true);

		// 3. Tables at full height - each table's slot as tall as all its
		// rows, the table a window over it no taller than the pane (the
		// fallback check 15 chose) - and only the pane scrolls.
		fixtures.service(details, QStringLiteral("after"));
		window->setWidth(560);
		window->setHeight(700);
		settle();
		for (const char* name : {"valueTree", "responseTree"}) {
			auto* tree = need(panel, name);
			auto* slot = tree->parentItem();
			auto* body = need(panel, "endpointBodyScroll");
			CHECK(slot && near(slot->height(), tree->property("contentHeight").toReal()));
			CHECK(near(tree->height(), std::min(tree->property("contentHeight").toReal(), body->height())));
			CHECK(!tree->property("interactive").toBool());
			for (auto* child : tree->findChildren<QQuickItem*>())
				CHECK(QString::fromLatin1(child->metaObject()->className()).indexOf(QStringLiteral("ScrollBar")) < 0);
		}
		{
			// Down through every row of a long table in a 200 px pane: the
			// current row stays in view.
			fixtures.table(details);
			window->setHeight(200);
			settle();
			auto* tree = need(panel, "valueTree");
			auto* body = need(panel, "endpointBodyScroll");
			CHECK(body->property("interactive").toBool());
			tree->forceActiveFocus(Qt::TabFocusReason);
			settle(4);
			for (int step = 0; step < 12; ++step) {
				QTest::keyClick(window, Qt::Key_Down);
				settle(2);
				const int row = tree->property("currentRow").toInt();
				QQuickItem* current = nullptr;
				CHECK(QMetaObject::invokeMethod(tree, "itemAtCell", Q_RETURN_ARG(QQuickItem*, current), Q_ARG(QPoint, QPoint(0, row))));
				CHECK(current);
				const auto rect = in(current, body);
				CHECK(rect.top() >= -0.75 && rect.bottom() <= body->height() + 0.75);
			}
			// An editor opened below the fold scrolls into view.
			fixtures.service(details, QStringLiteral("after"));
			window->setHeight(130);
			settle();
			body->setProperty("contentY", 0);
			settle(2);
			auto* factor = rowNamed(panel, "valueRow", QStringLiteral("factor"));
			CHECK(factor);
			CHECK(in(factor, body).bottom() > body->height());
			auto* cell = qvariant_cast<QQuickItem*>(factor->property("valueItem"));
			CHECK(cell && cell->property("canOpen").toBool());
			QVariant opened;
			CHECK(QMetaObject::invokeMethod(cell, "begin", Q_RETURN_ARG(QVariant, opened)) && opened.toBool());
			settle(4);
			CHECK(body->property("contentY").toReal() > 0);
			CHECK(in(factor, body).bottom() <= body->height() + 0.75 && in(factor, body).top() >= -0.75);
			QMetaObject::invokeMethod(cell, "revert");
			settle(2);
		}

		// 5. Structure, never a placeholder. The keyboard leaves the table: one
		// that has it shows a current row in every endpoint (DE-3).
		need(panel, "valueTree")->setFocus(false);
		window->setHeight(700);
		window->setWidth(560);
		for (const auto& kind : kinds) {
			showKind(kind);
			CHECK(!find(window->contentItem(), QStringLiteral("emptyValueLabel"), false));
			CHECK(!find(window->contentItem(), QStringLiteral("emptyResponseLabel"), false));
			int said = 0;
			for (const auto& words : {QStringLiteral("Not read yet"), QStringLiteral("Not called yet"), QStringLiteral("Not executed yet")}) {
				QVariant count;
				CHECK(QMetaObject::invokeMethod(window, "countLabels", Q_RETURN_ARG(QVariant, count), Q_ARG(QVariant, words)));
				CHECK(count.toInt() <= 1);
				said += count.toInt();
			}
			const auto status = need(panel, "endpointStatusLine")->property("text").toString();
			CHECK(said == (status.startsWith(QStringLiteral("Not ")) ? 1 : 0));
			QVariant callToSee;
			CHECK(QMetaObject::invokeMethod(window, "countLabels", Q_RETURN_ARG(QVariant, callToSee), Q_ARG(QVariant, QStringLiteral("Call to see"))));
			CHECK(callToSee.toInt() == 0);
		}
		fixtures.field(details, false);
		settle();
		{
			auto* tree = need(panel, "metadataTree");
			CHECK(tree->property("rows").toInt() == 4);
			const auto rows = all(panel, QStringLiteral("endpointRow"));
			CHECK(rows.size() == 4 && rows[0]->property("cellType").toString() == QStringLiteral("struct (3)"));
			for (int at = 1; at < rows.size(); ++at) {
				auto* value = need(rows[at], "metadataValueLabel");
				CHECK(value->property("text").toString() == QStringLiteral("–") && color(value) == token("textMuted"));
			}
		}
		fixtures.service(details, QStringLiteral("before"));
		settle();
		{
			auto* tree = need(panel, "responseTree");
			CHECK(tree->property("rows").toInt() == 1);
			auto* row = all(panel, QStringLiteral("responseRow")).value(0);
			CHECK(row && row->property("cellName").toString() == QStringLiteral("result"));
			CHECK(row->property("cellValue").toString() == QStringLiteral("–") &&
			      row->property("cellType").toString() == QStringLiteral("f32"));
			auto* value = need(row, "valueText");
			CHECK(color(value) == token("textMuted"));
		}

		// 9. Failure: the glyph, the words in the primary colour, the stale
		// footnote under the response, the value italic and muted.
		fixtures.service(details, QStringLiteral("failed"));
		settle();
		{
			CHECK(need(panel, "endpointStatusGlyph"));
			CHECK(color(need(panel, "endpointStatusLine")) == token("textPrimary"));
			auto* note = need(panel, "responseStaleNote");
			CHECK(note->property("text").toString() == QStringLiteral("From the call at 22:36:19."));
			auto* slot = need(panel, "responseTableSlot");
			auto* column = need(panel, "endpointBodyColumn");
			CHECK(near(in(note, column).top(), in(slot, column).bottom() + size("tight")));
			auto* value = need(all(panel, QStringLiteral("responseRow")).value(0), "valueText");
			CHECK(value->property("font").value<QFont>().italic() && color(value) == token("textMuted"));
		}

		// 8. Selection: none until the user makes one.
		fixtures.field(details, true);
		settle();
		{
			auto* tree = need(panel, "valueTree");
			auto* selection = tree->property("selectionModel").value<QItemSelectionModel*>();
			CHECK(selection && !selection->currentIndex().isValid());
			for (auto* row : all(panel, QStringLiteral("valueRow"))) {
				CHECK(fillOf(row) != token("stateSelected") && fillOf(row) != token("stateSelectedInactive"));
				QList<QQuickItem*> guides;
				collect(row, QStringLiteral("indentGuide"), guides);
				for (auto* guide : guides)
					CHECK(color(guide) == token("outlineVariant"));
			}
			// Tab from Read: the table's column header first (CO-1, one stop),
			// then the tree, its first row current, with the ring.
			auto* read = need(panel, "refreshButton");
			read->forceActiveFocus(Qt::TabFocusReason);
			settle(2);
			QTest::keyClick(window, Qt::Key_Tab);
			settle(4);
			auto* columns = need(panel, "detailColumnHeader");
			CHECK(columns->hasActiveFocus());
			QTest::keyClick(window, Qt::Key_Tab);
			settle(4);
			CHECK(tree->hasActiveFocus() && selection->currentIndex().isValid());
			auto* first = all(panel, QStringLiteral("valueRow")).value(0);
			CHECK(first && fillOf(first) == token("stateSelected") && need(first, "detailFocusRing")->isVisible());
			// A click on Gain: its fill and the ring.
			auto* gain = rowNamed(panel, "valueRow", QStringLiteral("Gain"));
			click(window, need(gain, "detailCellName"));
			CHECK(gain->property("current").toBool() && fillOf(gain) == token("stateSelected"));
			CHECK(need(gain, "detailFocusRing")->isVisible());
			// The focus elsewhere: the inactive fill, no ring, text on it.
			read->forceActiveFocus(Qt::TabFocusReason);
			settle(2);
			CHECK(fillOf(gain) == token("stateSelectedInactive") && !find(gain, QStringLiteral("detailFocusRing")));
			CHECK(color(need(gain, "detailCellName")) == token("selectedForeground"));
			// A Read (a model reset) keeps Gain current.
			fixtures.field(details, true);
			settle();
			CHECK(rowNamed(panel, "valueRow", QStringLiteral("Gain"))->property("current").toBool());
			// Another Field and back, the keyboard elsewhere: none current.
			read->setFocus(false);
			fixtures.commandNone(details);
			settle();
			details.selection_ = QStringLiteral("device/Other");
			details.touch();
			settle(2);
			fixtures.field(details, true);
			settle();
			for (auto* row : all(panel, QStringLiteral("valueRow")))
				CHECK(!row->property("current").toBool());
		}

		// CO-1b: Details' columns, hung from the right edge, one arrangement
		// for every section: Type moved before Value on the heading and every
		// row from the keys, Value sized by an em, Type hidden from the menu,
		// Reset; kept under Details' key, apart from the Batch pane's.
		{
			fixtures.field(details, true);
			settle();
			auto* header = need(panel, "detailColumnHeader");
			auto* layout = panel->findChild<QObject*>(QStringLiteral("detailColumnLayout"));
			CHECK(layout && header->property("fromRight").toBool());
			CHECK(column_sizing::passes(window, header, QStringLiteral("details")));
			// And in an endpoint without arrays, laid out from the left over the
			// whole pane (DE-3).
			{
				const auto width = window->width();
				window->setWidth(1000);
				details.selectionInfo_.insert(QStringLiteral("compactForm"), true);
				details.touch();
				settle();
				CHECK(near(header->width(), panel->width()) && !header->property("fromRight").toBool());
				CHECK(!find(panel, QStringLiteral("endpointFacts"))); // it does not say how wide its texts get
				CHECK(column_sizing::passes(window, header, QStringLiteral("details-compact")));
				details.selectionInfo_.remove(QStringLiteral("compactForm"));
				fixtures.field(details, true);
				window->setWidth(width);
				settle();
			}
			const auto order = [&] { return layout->property("order").toStringList(); };
			const auto cellIndex = [&](const char* id) {
				const auto cells = header->property("cells").toList();
				for (int i = 0; i < cells.size(); ++i)
					if (cells.at(i).toMap().value(QStringLiteral("id")) == QLatin1String(id))
						return i;
				return -1;
			};
			header->forceActiveFocus(Qt::TabFocusReason);
			settle(2);
			header->setProperty("focusIndex", cellIndex("type"));
			QTest::keyClick(window, Qt::Key_Left, Qt::ControlModifier | Qt::ShiftModifier);
			settle(4);
			CHECK(order().indexOf(QStringLiteral("type")) < order().indexOf(QStringLiteral("value")));
			CHECK(need(panel, "tableHeadingType")->x() < need(panel, "tableHeadingValue")->x());
			auto* gain = rowNamed(panel, "valueRow", QStringLiteral("Gain"));
			auto* gainType = need(gain, "detailCellType");
			auto* gainValue = find(gain, QStringLiteral("valueCell"));
			CHECK(gainValue && gainType->mapToScene(QPointF(gainType->width(), 0)).x() <= gainValue->mapToScene(QPointF(0, 0)).x() + 0.5);
			shot(window, output, QStringLiteral("details-columns-moved.png"));
			header->setProperty("focusIndex", cellIndex("value"));
			QTest::keyClick(window, Qt::Key_Right, Qt::AltModifier);
			settle(4);
			double valueEms = -1;
			QMetaObject::invokeMethod(layout, "widthEms", Q_RETURN_ARG(double, valueEms), Q_ARG(QString, QStringLiteral("value")));
			CHECK(valueEms > 0);
			QMetaObject::invokeMethod(header, "openMenu", Q_ARG(QVariant, 1));
			settle(4);
			QObject* hideType = find(window->contentItem(), QStringLiteral("columnMenuShow_type"));
			CHECK(hideType && hideType->property("checked").toBool());
			QMetaObject::invokeMethod(hideType, "triggered");
			settle(4);
			CHECK(!find(panel, QStringLiteral("tableHeadingType")));
			auto* store = telemetry::ux::ColumnStore::instance();
			CHECK(!store->layout(QStringLiteral("details")).isEmpty() && store->layout(QStringLiteral("batch.item")).isEmpty());
			QMetaObject::invokeMethod(header, "openMenu", Q_ARG(QVariant, 1));
			settle(4);
			QObject* reset = find(window->contentItem(), QStringLiteral("columnMenuReset"));
			CHECK(reset && reset->property("enabled").toBool());
			QMetaObject::invokeMethod(reset, "triggered");
			settle(4);
			CHECK(!layout->property("touched").toBool() && store->layout(QStringLiteral("details")).isEmpty() &&
			      find(panel, QStringLiteral("tableHeadingType")) &&
			      need(panel, "tableHeadingValue")->x() < need(panel, "tableHeadingType")->x());
		}

		// The action's result seen (the addendum): busy words, the time and
		// a changed value flashing once, an unchanged value not.
		{
			fixtures.field(details, true, QStringLiteral("Read 22:35:47 · took 9 ms"));
			settle();
			auto* read = need(panel, "refreshButton");
			const int flashes = panel->property("statusFlashes").toInt();
			click(window, read);
			CHECK(details.refreshes >= 1);
			details.busy_ = true;
			details.detailsStatus = Fixtures::status(QStringLiteral("Reading…"));
			details.touch();
			settle(2);
			CHECK(read->property("text").toString() == QStringLiteral("Reading…") && !read->isEnabled());
			CHECK(need(panel, "endpointStatusLine")->property("text").toString() == QStringLiteral("Reading…"));
			// Done at the same values: the new time flashes, no cell does.
			details.valueRows.noteUpdate();
			fixtures.field(details, true, QStringLiteral("Read 22:35:48 · took 7 ms"));
			details.busy_ = false;
			details.touch();
			settle(2);
			CHECK(panel->property("statusFlashes").toInt() == flashes + 1 && panel->property("statusFlashing").toBool());
			CHECK(read->property("text").toString() == QStringLiteral("Read") && read->isEnabled());
			for (auto* cell : all(panel, QStringLiteral("valueCell")))
				CHECK(cell->property("flashes").toInt() == 0);
			// Gain changed on the device: Gain flashes, Enabled does not.
			details.busy_ = true;
			details.touch();
			settle(2);
			details.valueRows.noteUpdate();
			details.valueRows.resetShape(fixtures.schema.schema, fixtures.fieldType("Config"), ux::ValueModel::Section::Value,
			                          {{QStringLiteral("Gain"), QStringLiteral("2.5")}, {QStringLiteral("Enabled"), QStringLiteral("false")},
			                           {QStringLiteral("SamplePeriodMs"), QStringLiteral("100")}});
			details.detailsStatus = Fixtures::status(QStringLiteral("Read 22:35:49 · took 8 ms"));
			details.busy_ = false;
			details.touch();
			settle(4);
			const auto cellOf = [&](const QString& name) {
				for (auto* cell : all(panel, QStringLiteral("valueCell")))
					if (cell->property("scalarName").toString() == name)
						return cell;
				return static_cast<QQuickItem*>(nullptr);
			};
			CHECK(cellOf(QStringLiteral("Gain")) && cellOf(QStringLiteral("Gain"))->property("flashes").toInt() == 1);
			CHECK(cellOf(QStringLiteral("Enabled"))->property("flashes").toInt() == 0);
			CHECK(panel->property("statusFlashes").toInt() == flashes + 2);
			// Reduced motion: the status line changes, nothing flashes.
			panel->setProperty("reducedMotion", true);
			details.busy_ = true;
			details.touch();
			settle(2);
			details.valueRows.noteUpdate();
			details.valueRows.resetShape(fixtures.schema.schema, fixtures.fieldType("Config"), ux::ValueModel::Section::Value,
			                          {{QStringLiteral("Gain"), QStringLiteral("3")}, {QStringLiteral("Enabled"), QStringLiteral("false")},
			                           {QStringLiteral("SamplePeriodMs"), QStringLiteral("100")}});
			details.detailsStatus = Fixtures::status(QStringLiteral("Read 22:35:50 · took 8 ms"));
			details.busy_ = false;
			details.touch();
			settle(4);
			CHECK(need(panel, "endpointStatusLine")->property("text").toString().startsWith(QStringLiteral("Read 22:35:50")));
			CHECK(panel->property("statusFlashes").toInt() == flashes + 2);
			CHECK(cellOf(QStringLiteral("Gain"))->property("flashes").toInt() == 0);
			panel->setProperty("reducedMotion", false);
			// A Command and a Service say what they are doing too.
			fixtures.commandArguments(details);
			details.busy_ = true;
			details.touch();
			settle(2);
			CHECK(need(panel, "executeButton")->property("text").toString() == QStringLiteral("Executing…"));
			CHECK(!need(panel, "executeButton")->isEnabled());
			fixtures.service(details, QStringLiteral("after"));
			details.busy_ = true;
			details.touch();
			settle(2);
			CHECK(need(panel, "callServiceButton")->property("text").toString() == QStringLiteral("Calling…"));
			details.busy_ = false;
			details.touch();
			settle(2);
		}

		// 15. The cost of "*" on a table of 2,000 rows: the next frame.
		{
			fixtures.table(details);
			window->setHeight(700);
			settle();
			auto* tree = need(panel, "valueTree");
			tree->forceActiveFocus(Qt::TabFocusReason);
			settle(4);
			QSignalSpy frames(window, &QQuickWindow::frameSwapped);
			QElapsedTimer clock;
			clock.start();
			QTest::keyClick(window, Qt::Key_Asterisk);
			const bool framed = frames.wait(2000);
			const auto elapsed = clock.elapsed();
			settle(4);
			const int rows = tree->property("rows").toInt();
			std::printf("Details layout cost of * rows=%d next frame=%lldms framed=%d\n", rows, static_cast<long long>(elapsed), framed);
			CHECK(rows >= 1900);
			// 200 ms on a workstation; a shared two-core CI runner measured
			// 139 and 203 ms on the same commit, so it gets twice that.
			CHECK(elapsed <= (qEnvironmentVariableIsSet("CI") ? 400 : 200));
		}

		// 16. Screenshots, and the same at 125 %.
		const auto shots = [&](const QString& suffix) {
			window->setHeight(520);
			for (const auto& kind : kinds) {
				for (const int width : {360, 560}) {
					window->setWidth(width);
					showKind(kind);
					shot(window, output, QStringLiteral("details-%1-%2%3").arg(QString::fromLatin1(kind.name)).arg(width).arg(suffix));
				}
			}
		};
		shots(QString{});

		// The Batch with its three items (10-13).
		const auto showItem = [&](int row) {
			itemProvider.item = row + 1;
			itemProvider.switchable_ = false;
			if (row == 2) {
				fixtures.reset(itemProvider);
				itemProvider.selection_ = QStringLiteral("device/Config");
				itemProvider.operation = QStringLiteral("read");
				itemProvider.switchable_ = true;
				itemProvider.selectionInfo_ = {{QStringLiteral("detail"), QStringLiteral("Field · struct (3) · 9 bytes · read and write")},
				                              {QStringLiteral("typeText"), QStringLiteral("struct (3)")}, {QStringLiteral("wireBytes"), 9},
				                              {QStringLiteral("writable"), false}};
				itemProvider.detailsStatus = Fixtures::status(batch.words.startsWith(QStringLiteral("Executed"))
				                                              ? QStringLiteral("Read 14:02:11 · in the Batch")
				                                              : QStringLiteral("Not read yet · Execute Batch reads it"));
				itemProvider.valueRows.clear();
				itemDefinitions.select(fixtures.tree.config->index());
			} else if (row == 1) {
				fixtures.commandNone(itemProvider);
				itemProvider.operation = QStringLiteral("command");
				itemProvider.detailsStatus = Fixtures::status(QStringLiteral("Not executed yet · Execute Batch runs it"));
			} else {
				fixtures.service(itemProvider, batch.words.startsWith(QStringLiteral("Executed")) ? QStringLiteral("after") : QStringLiteral("before"));
				itemProvider.operation = QStringLiteral("service");
				itemProvider.detailsStatus = Fixtures::status(batch.words.startsWith(QStringLiteral("Executed"))
				                                              ? QStringLiteral("Called 14:02:11 · in the Batch")
				                                              : QStringLiteral("Not called yet · Execute Batch calls it"));
			}
			itemProvider.touch();
		};
		batch.onSelect = showItem;
		batch.add(QStringLiteral("control/Scale"), QStringLiteral("service"), QStringLiteral("value=0 factor=0"), QStringLiteral("–"));
		batch.add(QStringLiteral("control/Reset"), QStringLiteral("command"), QString{}, QStringLiteral("–"));
		batch.add(QStringLiteral("device/Config"), QStringLiteral("read"), QString{}, QStringLiteral("–"));
		batch.words = QStringLiteral("Not executed yet");
		batch.touch();
		window->setProperty("mode", QStringLiteral("batch"));
		auto* batchPanel = need(window->contentItem(), "batch");
		need(batchPanel, "batchToggle")->setProperty("checked", true);
		const auto batchChecks = [&](bool exact) {
			window->setWidth(760);
			window->setHeight(600);
			settle();
			auto* list = need(batchPanel, "batchList");
			list->setProperty("currentIndex", 2);
			settle();
			// 10. The split.
			auto* split = need(batchPanel, "batchSplit");
			const auto sizes = [&](int width) {
				window->setWidth(width);
				settle();
				return std::pair{need(batchPanel, "batchListColumn")->width(), need(batchPanel, "batchItemPane")->width()};
			};
			if (exact) {
				const auto at760 = sizes(760);
				CHECK(near(at760.first, 456) && near(at760.second, 303));
				CHECK(split->property("orientation").toInt() == Qt::Horizontal);
				const auto at1200 = sizes(1200);
				CHECK(near(at1200.first, 720) && near(at1200.second, 479));
			}
			sizes(719);
			CHECK(split->property("orientation").toInt() == Qt::Vertical);
			window->setWidth(760);
			window->setHeight(600);
			settle();
			// 11. The list: its header row, its rows, the "+" under the last.
			auto* header = need(batchPanel, "batchListHeader");
			const QStringList labels{QStringLiteral("#"), QStringLiteral("Operation"), QStringLiteral("Item"), QStringLiteral("Outcome")};
			const char* names[] = {"batchListNumberLabel", "batchListOperationLabel", "batchListItemLabel", "batchListOutcomeLabel"};
			for (int at = 0; at < 4; ++at) {
				CHECK(need(header, names[at])->property("text").toString() == labels[at]);
				// Each column is as wide as its words, at every zoom.
				CHECK(!need(header, names[at])->property("truncated").toBool());
			}
			auto* rule = need(header, "batchListRule");
			CHECK(near(rule->height(), 1) && color(rule) == token("outlineVariant"));
			const auto rows = all(batchPanel, QStringLiteral("batchRow"));
			CHECK(rows.size() == 3);
			auto* outcomeLabel = need(header, "batchListOutcomeLabel");
			const auto outcomeRight = outcomeLabel->mapToScene(QPointF{outcomeLabel->width(), 0}).x();
			for (auto* row : rows) {
				CHECK(near(row->height(), size("rowHeight")));
				auto* kind = need(row, "batchRowKind");
				CHECK(kind->property("implicitWidth").toReal() <= kind->width() + 0.75);
				auto* outcome = need(row, "batchRowOutcome");
				CHECK(near(outcome->mapToScene(QPointF{outcome->width(), 0}).x(), outcomeRight));
				CHECK(outcome->property("text").toString() == QStringLiteral("–"));
			}
			auto* column = need(batchPanel, "batchListColumn");
			auto* plus = need(batchPanel, "batchAddRow");
			CHECK(near(in(plus, column).top(), header->height() + 3 * size("rowHeight")));
			if (exact)
				CHECK(near(in(plus, column).top(), 88));
			// CO-1c: the list's columns the user arranges. Outcome moved before
			// Item from the keys, Item narrowed by the keys, every row's cells
			// under the titles and the row's … × at the right end; the menu's
			// Reset puts the panel's own layout back.
			if (exact) {
				auto* columns = need(header, "batchListColumnHeader");
				auto* layout = batchPanel->findChild<QObject*>(QStringLiteral("batchListColumnLayout"));
				CHECK(layout && layout->property("key").toString() == QStringLiteral("batch.list"));
				const auto order = [&] { return layout->property("order").toStringList(); };
				const QStringList defaults{QStringLiteral("number"), QStringLiteral("operation"), QStringLiteral("item"),
				                           QStringLiteral("outcome"), QStringLiteral("actions")};
				CHECK(order() == defaults);
				CHECK(column_sizing::passes(window, columns, QStringLiteral("batch")));
				const auto left = [](QQuickItem* item) { return item->mapToScene(QPointF{0, 0}).x(); };
				const auto lined = [&] {
					for (auto* row : all(batchPanel, QStringLiteral("batchRow")))
						if (!near(left(need(row, "batchRowKind")), left(need(header, "batchListOperationLabel"))) ||
						    !near(left(need(row, "batchRowName")), left(need(header, "batchListItemLabel"))) ||
						    !near(left(need(row, "batchRowOutcomeCell")), left(need(header, "batchListOutcomeLabel"))))
							return false;
					return true;
				};
				CHECK(lined());
				const auto cellIndex = [&](const char* id) {
					const auto cells = columns->property("cells").toList();
					for (int i = 0; i < cells.size(); ++i)
						if (cells.at(i).toMap().value(QStringLiteral("id")) == QLatin1String(id))
							return i;
					return -1;
				};
				columns->forceActiveFocus(Qt::TabFocusReason);
				settle(2);
				columns->setProperty("focusIndex", cellIndex("outcome"));
				QTest::keyClick(window, Qt::Key_Left, Qt::ControlModifier | Qt::ShiftModifier);
				settle(4);
				CHECK(order().indexOf(QStringLiteral("outcome")) < order().indexOf(QStringLiteral("item")));
				CHECK(left(need(header, "batchListOutcomeLabel")) < left(need(header, "batchListItemLabel")) && lined());
				// Narrowed by four ems: the room it leaves stays before the … ×.
				const auto itemWidth = need(header, "batchListItemLabel")->width();
				columns->setProperty("focusIndex", cellIndex("item"));
				QTest::keyClick(window, Qt::Key_Left, Qt::AltModifier | Qt::ShiftModifier);
				settle(4);
				CHECK(need(header, "batchListItemLabel")->width() < itemWidth - 3 * size("bodyPixels") && lined());
				// (The … and × show on the hovered or current row; their place is kept.)
				for (auto* row : all(batchPanel, QStringLiteral("batchRow"))) {
					auto* remove = find(row, QStringLiteral("removeBatchButton"), false);
					auto* actions = remove ? remove->parentItem() : nullptr;
					CHECK(actions && near(actions->mapToScene(QPointF{actions->width(), 0}).x(),
					                      left(list) + list->width() - size("padding")));
				}
				shot(window, output, QStringLiteral("batch-list-columns-arranged.png"));
				QMetaObject::invokeMethod(columns, "openMenu", Q_ARG(QVariant, 1));
				settle(4);
				QObject* reset = find(window->contentItem(), QStringLiteral("columnMenuReset"));
				CHECK(reset && reset->property("enabled").toBool());
				QMetaObject::invokeMethod(reset, "triggered");
				settle(4);
				CHECK(order() == defaults && !layout->property("touched").toBool() && lined());
				CHECK(near(need(header, "batchListItemLabel")->width(), itemWidth));
				list->forceActiveFocus(Qt::TabFocusReason);
				settle(2);
			}
			// No highlight of the list's own (the radius one went): the row draws
			// its square fill; a ListView's stand-in item draws nothing.
			CHECK(!list->property("highlight").value<QObject*>());
			if (auto* highlight = list->property("highlightItem").value<QQuickItem*>())
				CHECK(QString::fromLatin1(highlight->metaObject()->className()) == QStringLiteral("QQuickItem") &&
				      highlight->childItems().isEmpty());
			auto* current = rows[2];
			auto* fill = need(current, "batchRowFill");
			CHECK(color(fill) == token("stateSelectedInactive") || color(fill) == token("stateSelected"));
			list->forceActiveFocus(Qt::TabFocusReason);
			settle(2);
			CHECK(color(fill) == token("stateSelected") && need(current, "batchRowFocusRing")->isVisible());
			need(batchPanel, "executeBatchButton")->forceActiveFocus(Qt::TabFocusReason);
			settle(2);
			CHECK(color(fill) == token("stateSelectedInactive") && !find(current, QStringLiteral("batchRowFocusRing")));
			// 13. The item pane: Item 3 before the run.
			auto* pane = need(batchPanel, "batchItemPane");
			CHECK(need(pane, "metadataTree")->property("rows").toInt() == 4);
			for (auto* label : all(pane, QStringLiteral("endpointRow")).mid(1))
				CHECK(need(label, "metadataValueLabel")->property("text").toString() == QStringLiteral("–"));
			CHECK(need(pane, "endpointStatusLine")->property("text").toString() ==
			      QStringLiteral("Not read yet · Execute Batch reads it"));
			QVariant notRead;
			CHECK(QMetaObject::invokeMethod(window, "countLabels", Q_RETURN_ARG(QVariant, notRead), Q_ARG(QVariant, QStringLiteral("Not read yet"))));
			CHECK(notRead.toInt() == 1);
			CHECK(need(pane, "endpointSelectionInfo")->property("text").toString().startsWith(QStringLiteral("Item 3 · Field")));
			// 12. The status line in every state; the run's line alone moves.
			auto* status = need(batchPanel, "batchOutcomeLabel");
			auto* progress = find(pane, QStringLiteral("endpointProgress"), false);
			CHECK(progress && !progress->isVisible());
			const auto stateOf = [&](const QString& text, bool pending, bool attention, int count) {
				batch.words = text;
				batch.running = pending;
				batch.attend = attention;
				batch.total = count;
				batch.touch();
				settle(2);
				CHECK(status->isVisible() && !status->property("text").toString().isEmpty());
				CHECK(color(status) != token("warning"));
				CHECK(color(status) == (attention ? token("textPrimary") : token("textSecondary")));
				CHECK(bool(find(batchPanel, QStringLiteral("batchStatusGlyph"))) == attention);
				CHECK(!progress->isVisible());
			};
			stateOf(QString{}, false, false, 0);
			CHECK(status->property("text").toString().startsWith(QStringLiteral("Add Fields, Commands and Services")));
			stateOf(QString{}, false, false, 3);
			CHECK(status->property("text").toString() == QStringLiteral("Not executed yet"));
			stateOf(QStringLiteral("Sending 3 items in one request…"), true, false, 3);
			CHECK(need(batchPanel, "executeBatchButton")->property("text").toString() == QStringLiteral("Sending…"));
			stateOf(QStringLiteral("Executed 14:02:11 · 3 of 3 done"), false, false, 3);
			stateOf(QStringLiteral("Executed 14:02:11 · 2 of 3 done · item 3 refused its arguments"), false, true, 3);
			stateOf(QStringLiteral("Not executed yet"), false, false, 3);
			// The resume link: with nothing to repeat it goes at once; with items
			// that may have run it asks first, naming them, and sends nothing on
			// Cancel.
			{
				batch.words = QStringLiteral("Stopped at transfer 1 of 2: the reply was lost");
				batch.attend = true;
				batch.resume = 2;
				batch.repeat.clear();
				batch.executedFrom.clear();
				batch.changed();
				settle(2);
				auto* link = need(batchPanel, "batchResume");
				CHECK(link->isVisible());
				click(window, link);
				CHECK(batch.executedFrom == QList<int>{1});
				batch.executedFrom.clear();
				batch.repeat = QStringLiteral("Items 2-3 may already have run on the device. Send them again?");
				batch.changed();
				settle(2);
				click(window, link);
				auto* dialog = batchPanel->findChild<QObject*>(QStringLiteral("batchRepeatDialog"));
				CHECK(batch.executedFrom.isEmpty());
				CHECK(dialog && dialog->property("visible").toBool());
				if (dialog) {
					auto* words = window->findChild<QObject*>(QStringLiteral("batchRepeatWords"));
					if (!words)
						words = dialog->findChild<QObject*>(QStringLiteral("batchRepeatWords"));
					CHECK(words && words->property("text").toString() == batch.repeat);
					shot(window, output, QStringLiteral("batch-repeat-dialog") + (exact ? QString{} : QStringLiteral("-125")));
					QMetaObject::invokeMethod(dialog, "reject");
					settle(4);
					CHECK(batch.executedFrom.isEmpty() && !dialog->property("visible").toBool());
					click(window, link);
					QMetaObject::invokeMethod(dialog, "accept");
					settle(4);
					CHECK(batch.executedFrom == QList<int>{1});
				}
				// "Execute from here" on an earlier row asks the same, and sends
				// nothing until it is answered.
				batch.executedFrom.clear();
				batch.repeat = QStringLiteral("Items 1-3 may already have run on the device. Send them again?");
				batch.changed();
				settle(2);
				auto* menu = batchPanel->findChild<QObject*>(QStringLiteral("batchRowMenu"));
				auto* here = batchPanel->findChild<QObject*>(QStringLiteral("batchMenuExecuteFrom"));
				CHECK(menu && here);
				if (menu && here && dialog) {
					menu->setProperty("row", 0);
					QMetaObject::invokeMethod(here, "triggered");
					settle(4);
					CHECK(batch.executedFrom.isEmpty() && dialog->property("visible").toBool());
					shot(window, output, QStringLiteral("batch-repeat-from-here") + (exact ? QString{} : QStringLiteral("-125")));
					QMetaObject::invokeMethod(dialog, "reject");
					settle(4);
					CHECK(batch.executedFrom.isEmpty());
					batch.repeat.clear();
					batch.changed();
					settle(2);
					QMetaObject::invokeMethod(here, "triggered");
					settle(4);
					CHECK(batch.executedFrom == QList<int>{0});
				}
				// A run stopped by no reply in transfer 2 of 6: what was not
				// sent goes at once; going again from item 33 asks.
				const auto transfer = [](int index, int first, int last, const char* state) {
					return QVariantMap{{QStringLiteral("index"), index}, {QStringLiteral("first"), first}, {QStringLiteral("last"), last},
					                   {QStringLiteral("state"), QLatin1String(state)}, {QStringLiteral("stateText"), QLatin1String(state)},
					                   {QStringLiteral("why"), QString{}}};
				};
				batch.total = 170;
				batch.resume = 33;
				batch.moved = {transfer(1, 1, 32, "done"), transfer(2, 33, 64, "stopped"), transfer(3, 65, 96, "notSent")};
				batch.repeat = QStringLiteral("Items 33-64 may already have run on the device. Send them again?");
				batch.executedFrom.clear();
				batch.changed();
				settle(4);
				auto* unsent = need(batchPanel, "batchExecuteUnsent");
				CHECK(unsent->isVisible() && unsent->property("text").toString() == QStringLiteral("Execute items 65-170"));
				CHECK(link->property("text").toString() == QStringLiteral("Execute again from item 33"));
				click(window, unsent);
				CHECK(batch.executedFrom == QList<int>{64} && !dialog->property("visible").toBool());
				batch.executedFrom.clear();
				click(window, link);
				CHECK(batch.executedFrom.isEmpty() && dialog->property("visible").toBool());
				QMetaObject::invokeMethod(dialog, "reject");
				settle(4);
				// A send that was never made: only what is unsent.
				batch.moved = {transfer(1, 1, 32, "done"), transfer(2, 33, 64, "notSent")};
				batch.resume = 33;
				batch.changed();
				settle(4);
				CHECK(!link->isVisible() && unsent->isVisible());
				// The current transfer's heading stays in sight while the list
				// scrolls, and Up never takes the row under it.
				{
					batch.items_.clear();
					for (int i = 0; i < 96; ++i) {
						batch.add(QStringLiteral("measure/Current"), QStringLiteral("read"), QString{}, QStringLiteral("Read"));
						batch.items_.item(i)->setData(QString::number(i / 32 + 1), Batch::Transfer);
					}
					batch.moved = {transfer(1, 1, 32, "done"), transfer(2, 33, 64, "done"), transfer(3, 65, 96, "done")};
					batch.total = 96;
					batch.changed();
					settle(4);
					const auto row = size("rowHeight");
					// The heading standing at the top of the list, if any.
					const auto pinned = [&] {
						QList<QQuickItem*> headings;
						collect(list, QStringLiteral("batchTransferHeader"), headings);
						for (auto* heading : headings)
							if (heading->isVisible() && near(heading->y() - list->property("contentY").toReal(), 0))
								return need(heading, "batchTransferTitle")->property("text").toString();
						return QString{};
					};
					QMetaObject::invokeMethod(list, "positionViewAtIndex", Q_ARG(int, 90), Q_ARG(int, 0));
					settle(4);
					CHECK(pinned().startsWith(QStringLiteral("Transfer 3 of 3")));
					list->setProperty("currentIndex", 95);
					QMetaObject::invokeMethod(list, "positionViewAtEnd");
					QMetaObject::invokeMethod(list, "forceActiveFocus");
					settle(4);
					for (int step = 0; step < 40; ++step) {
						QTest::keyClick(window, Qt::Key_Up);
						settle();
						auto* current = list->property("currentItem").value<QQuickItem*>();
						CHECK(current && current->y() - list->property("contentY").toReal() >= row - 0.75);
					}
					CHECK(list->property("currentIndex").toInt() == 55 && pinned().startsWith(QStringLiteral("Transfer 2 of 3")));
					shot(window, output, QStringLiteral("batch-heading") + (exact ? QString{} : QStringLiteral("-125")));
					// The value a read brought stands in its row, with its unit; an
					// old one muted, italic and said so. Without one, the word.
					batch.items_.clear();
					batch.moved.clear();
					batch.total = 0;
					batch.add(QStringLiteral("measure/Voltage"), QStringLiteral("read"), QString{}, QStringLiteral("Read"));
					batch.add(QStringLiteral("measure/Mode"), QStringLiteral("read"), QString{}, QStringLiteral("Read"));
					batch.add(QStringLiteral("measure/Current"), QStringLiteral("read"), QString{}, QStringLiteral("Read"));
					auto* first = batch.items_.item(0);
					first->setData(QStringLiteral("230.4"), Batch::Value);
					first->setData(QStringLiteral("V"), Batch::ValueUnit);
					first->setData(QStringLiteral("12:18:08"), Batch::At);
					batch.items_.item(1)->setData(QStringLiteral("Slow (0)"), Batch::Value);
					batch.items_.item(1)->setData(true, Batch::Old);
					list->setProperty("currentIndex", 2);
					batch.changed();
					settle(4);
					const auto cell = [&](int at, const char* name) {
						for (auto* shown : all(batchPanel, QStringLiteral("batchRow")))
							if (shown->property("index").toInt() == at)
								return need(shown, name);
						CHECK(false);
						return static_cast<QQuickItem*>(nullptr);
					};
					CHECK(cell(0, "batchRowOutcome")->property("text").toString() == QStringLiteral("230.4"));
					CHECK(!cell(0, "batchRowOutcome")->property("truncated").toBool());
					CHECK(cell(0, "batchRowUnit")->isVisible() &&
					      cell(0, "batchRowUnit")->property("text").toString() == QStringLiteral("V"));
					CHECK(!cell(0, "batchRowOutcome")->property("font").value<QFont>().italic());
					CHECK(cell(1, "batchRowOutcome")->property("text").toString() == QStringLiteral("Slow (0)"));
					CHECK(cell(1, "batchRowOutcome")->property("font").value<QFont>().italic() &&
					      [&] {
						      for (auto* shown : all(batchPanel, QStringLiteral("batchRow")))
							      if (shown->property("index").toInt() == 1)
								      return !find(shown, QStringLiteral("batchRowUnit"));
						      return false;
					      }());
					CHECK(cell(2, "batchRowOutcome")->property("text").toString() == QStringLiteral("Read"));
					shot(window, output, QStringLiteral("batch-values") + (exact ? QString{} : QStringLiteral("-125")));
					batch.items_.clear();
					batch.total = 0;
				}
				batch.add(QStringLiteral("control/Scale"), QStringLiteral("service"), QStringLiteral("value=0 factor=0"), QStringLiteral("–"));
				batch.add(QStringLiteral("control/Reset"), QStringLiteral("command"), QString{}, QStringLiteral("–"));
				batch.add(QStringLiteral("device/Config"), QStringLiteral("read"), QString{}, QStringLiteral("–"));
				batch.moved.clear();
				batch.resume = 0;
				batch.repeat.clear();
				batch.attend = false;
				batch.words = QStringLiteral("Not executed yet");
				batch.changed();
				settle(2);
			}
			list->setProperty("currentIndex", 2);
			settle();
			shot(window, output, QStringLiteral("batch-760") + (exact ? QString{} : QStringLiteral("-125")));
			// 1,200 px, after the run: item 1 in the pane.
			batch.words = QStringLiteral("Executed 14:02:11 · 3 of 3 done");
			const QStringList done{QStringLiteral("Done"), QStringLiteral("Executed"), QStringLiteral("Read")};
			for (int at = 0; at < 3; ++at)
				batch.items_.item(at)->setData(done[at], Batch::Outcome);
			batch.items_.item(0)->setData(QStringLiteral("value=2 factor=0.5"), Batch::Line);
			batch.touch();
			window->setWidth(1200);
			list->setProperty("currentIndex", 0);
			settle();
			showItem(0);
			settle();
			shot(window, output, QStringLiteral("batch-1200") + (exact ? QString{} : QStringLiteral("-125")));
			for (int at = 0; at < 3; ++at) {
				batch.items_.item(at)->setData(QStringLiteral("–"), Batch::Outcome);
			}
			batch.items_.item(0)->setData(QStringLiteral("value=0 factor=0"), Batch::Line);
			batch.words = QStringLiteral("Not executed yet");
			batch.touch();
		};
		// PL-1 (the owner's screenshots of 21 November 2026): in the Batch,
		// "measure/P…r" was cut with the Item column hundreds of pixels wide,
		// and with Details beside it "…/SetEnabled enabled=false" lost its
		// group while "control/Scale" cut its values. Every row's path takes
		// the room it has and is whole whenever it fits; the cell gives way
		// in the design's order (§5): the values elide down to Type.nameFloor,
		// then the path drops whole segments, then the values hide and the
		// path takes the cell back; the row's … and × keep their place, so a
		// row reads the same with the pointer on it and off. At every width,
		// after a resize both ways, the side by side split and the stacked.
		const auto pathChecks = [&](bool shots) {
			batch.items_.clear();
			batch.add(QStringLiteral("measure/Current"), QStringLiteral("read"), QString{}, QStringLiteral("–"));
			batch.add(QStringLiteral("control/SetEnabled"), QStringLiteral("command"), QStringLiteral("enabled=false"), QStringLiteral("–"));
			batch.add(QStringLiteral("control/Scale"), QStringLiteral("service"), QStringLiteral("value=0 factor=0"), QStringLiteral("–"));
			batch.add(QStringLiteral("measure/Power"), QStringLiteral("read"), QString{}, QStringLiteral("–"));
			batch.add(QStringLiteral("power/metrology/harmonics/phaseA/H3"), QStringLiteral("read"), QString{}, QStringLiteral("–"));
			batch.touch();
			window->setHeight(600);
			auto* list = need(batchPanel, "batchList");
			list->setProperty("currentIndex", 0);
			const auto away = QPoint(2, 2);
			// One row as it stands: the label's own rule, then the cell's order.
			const auto rowFault = [&](QQuickItem* row) {
				auto* label = need(row, "batchRowPath");
				const auto fault = path_label_checks::fault(label);
				if (!fault.isEmpty())
					return fault;
				auto* cell = need(row, "batchRowName");
				auto* values = find(row, QStringLiteral("batchRowValues"), false);
				const qreal room = cell->width(), gap = size("groupSpacing");
				const qreal whole = label->implicitWidth(), shortest = label->property("shortestWidth").toReal();
				const qreal wanted = values ? std::ceil(values->implicitWidth()) : 0;
				const qreal floor = std::min(wanted, size("nameFloor"));
				const bool shown = values && values->isVisible();
				const int drops = label->property("drops").toInt();
				const auto path = label->property("path").toString();
				const auto say = [&](const char* what) {
					return QStringLiteral("%1 in a %2 px cell: %3").arg(path).arg(room).arg(QString::fromLatin1(what));
				};
				if (!values || values->property("text").toString().isEmpty())
					return near(label->width(), room) ? QString{} : say("the path does not take the cell");
				if (whole + gap + wanted <= room + 1)
					return shown && drops == 0 && !values->property("truncated").toBool() ? QString{} : say("both fit, yet one is cut");
				if (whole + gap + floor <= room + 1)
					return shown && drops == 0 ? QString{} : say("a segment dropped before the values gave way");
				if (shortest + gap + floor <= room + 1)
					return shown && drops > 0 && values->width() >= floor - 1 ? QString{} : say("the values went under their floor");
				return !shown && near(label->width(), room) ? QString{} : say("the values stay where even the leaf does not fit");
			};
			const auto sweep = [&](int width, const char* shotName) {
				window->setWidth(width);
				QTest::mouseMove(window, away);
				settle();
				const auto rows = all(batchPanel, QStringLiteral("batchRow"));
				CHECK(rows.size() == 5);
				QList<qreal> cells;
				for (auto* row : rows) {
					const auto fault = rowFault(row);
					if (!fault.isEmpty())
						throw std::runtime_error(QStringLiteral("PL-1 Batch at %1 px: %2").arg(width).arg(fault).toStdString());
					CHECK(fault.isEmpty());
					cells << need(row, "batchRowName")->width();
				}
				// The pointer on each row: its … and × show, nothing moves.
				for (int at = 0; at < rows.size(); ++at) {
					QTest::mouseMove(window, rows[at]->mapToScene(QPointF(rows[at]->width() / 3, rows[at]->height() / 2)).toPoint());
					settle(3);
					CHECK(find(rows[at], QStringLiteral("removeBatchButton")));
					CHECK(near(need(rows[at], "batchRowName")->width(), cells[at], 0.01));
					const auto fault = rowFault(rows[at]);
					if (!fault.isEmpty())
						throw std::runtime_error(QStringLiteral("PL-1 Batch at %1 px, hovered: %2").arg(width).arg(fault).toStdString());
					CHECK(fault.isEmpty());
				}
				if (shotName && shots) {
					// Item 2 hovered, as in the owner's screenshot.
					QTest::mouseMove(window, rows[1]->mapToScene(QPointF(rows[1]->width() / 3, rows[1]->height() / 2)).toPoint());
					settle(3);
					shot(window, output, QString::fromLatin1(shotName));
				}
				QTest::mouseMove(window, away);
				settle(2);
			};
			sweep(760, "batch-paths-760-hover");
			// Whole at 760 px beside Details: the row the owner saw cut.
			QQuickItem* power = nullptr;
			for (auto* row : all(batchPanel, QStringLiteral("batchRow")))
				if (need(row, "batchRowPath")->property("path").toString() == QStringLiteral("measure/Power"))
					power = need(row, "batchRowPath");
			CHECK(power);
			if (shots)
				CHECK(!power->property("elided").toBool() && !need(power, "pathLabelLeaf")->property("truncated").toBool());
			sweep(1200, "batch-paths-1200-hover");
			// At 1,200 px the list is 720 px and every row is whole (the
			// design's 100 %; at 125 % the rules above hold).
			for (auto* row : shots ? all(batchPanel, QStringLiteral("batchRow")) : QList<QQuickItem*>{}) {
				CHECK(!need(row, "batchRowPath")->property("elided").toBool());
				auto* values = find(row, QStringLiteral("batchRowValues"));
				CHECK(!values || !values->property("truncated").toBool());
			}
			// Narrower and back: stacked under 720 px the list is the window's
			// width, down to 300 px, the narrowest the list gets beside Details
			// and below.
			for (const int width : {900, 760, 720, 719, 560, 420, 360, 320, 300, 340, 560, 719, 720, 1200, 760})
				sweep(width, nullptr);
			// Back to the three items the other checks use.
			batch.items_.clear();
			batch.add(QStringLiteral("control/Scale"), QStringLiteral("service"), QStringLiteral("value=0 factor=0"), QStringLiteral("–"));
			batch.add(QStringLiteral("control/Reset"), QStringLiteral("command"), QString{}, QStringLiteral("–"));
			batch.add(QStringLiteral("device/Config"), QStringLiteral("read"), QString{}, QStringLiteral("–"));
			batch.touch();
			window->setWidth(1200);
			settle();
			window->setWidth(760);
			settle();
		};
		batchChecks(true);
		pathChecks(true);

		// 14. Narrow and long words.
		window->setProperty("mode", QStringLiteral("details"));
		const auto narrowChecks = [&] {
			for (const auto& kind : kinds) {
				window->setWidth(240);
				window->setHeight(520);
				showKind(kind);
				auto* body = need(panel, "endpointBodyScroll");
				CHECK(near(body->property("contentWidth").toReal(), body->width()));
				for (const char* name : {"valueTree", "responseTree", "metadataTree"})
					if (auto* tree = find(panel, QString::fromLatin1(name)))
						CHECK(tree->property("contentWidth").toReal() <= tree->width() + 0.75);
				auto* title = need(panel, "endpointSelectionTitle");
				auto* row = need(panel, "endpointTitleRow");
				// The title elides before the actions take their own row.
				if (title->width() >= size("bodyPixels") * 6 - 0.75)
					CHECK(row->property("columns").toInt() == 2);
				auto* line2 = need(panel, "endpointSelectionInfo");
				if (line2->property("truncated").toBool()) {
					// A tooltip is a popup: a child object, not a child item.
					auto* tip = line2->findChild<QObject*>(QStringLiteral("endpointSelectionInfoToolTip"));
					// Line 2 whole, then the descriptor the ID is for when there is one (NT-1).
					CHECK(tip && tip->property("text").toString().startsWith(line2->property("text").toString()));
				}
				// Nothing overlaps: the title and the actions, the heading's labels.
				auto* actions = need(panel, "endpointSelectionActions");
				const auto titleRect = title->mapRectToScene(QRectF{0, 0, title->width(), title->height()});
				const auto actionsRect = actions->mapRectToScene(QRectF{0, 0, actions->width(), actions->height()});
				CHECK(!titleRect.adjusted(0.5, 0.5, -0.5, -0.5).intersects(actionsRect));
				CHECK(actionsRect.right() <= panel->mapToScene(QPointF{panel->width(), 0}).x() + 0.75);
				for (auto* heading : {find(panel, QStringLiteral("valueTableHeader")), find(panel, QStringLiteral("responseTableHeader"))}) {
					if (!heading)
						continue;
					auto* name = find(heading, QStringLiteral("tableHeadingName"));
					auto* value = find(heading, QStringLiteral("tableHeadingValue"));
					auto* typeLabel = find(heading, QStringLiteral("tableHeadingType"));
					if (name && value)
						CHECK(name->mapToScene(QPointF{name->width(), 0}).x() <= value->mapToScene(QPointF{}).x() + 0.75);
					if (value && typeLabel)
						CHECK(value->mapToScene(QPointF{value->width(), 0}).x() <= typeLabel->mapToScene(QPointF{}).x() + 0.75);
				}
			}
		};
		narrowChecks();
		{
			LongerWords longer;
			QCoreApplication::installTranslator(&longer);
			engine.retranslate();
			settle();
			CHECK(need(panel, "endpointSelectionTitle"));
			narrowChecks();
			window->setWidth(560);
			showKind(kinds[5]);
			CHECK(need(panel, "callServiceButton")->property("text").toString().size() > QStringLiteral("Call").size());
			QCoreApplication::removeTranslator(&longer);
			engine.retranslate();
			settle();
		}

		// The title is a breadcrumb (the designer's review of 20 November
		// 2026, 14.3): the one path label with its leaf DemiBold, prefix and
		// separators muted; each group before the leaf a link that shows the
		// group in the Device tree; one Tab stop, Left and Right between the
		// groups, Enter shows one; whole segments drop when narrow.
		{
			window->setProperty("mode", QStringLiteral("details"));
			// Wide enough for the whole path in any font: at 420 px Linux's
			// wider DejaVu Sans already dropped a segment.
			window->setWidth(560);
			window->setHeight(520);
			showKind(kinds[0]);
			const auto path = QStringLiteral("power/metrology/harmonics/phaseA/Spectrum");
			details.selection_ = path;
			details.touch();
			settle();
			auto* title = need(panel, "endpointSelectionTitle");
			CHECK(title->property("path").toString() == path && title->property("interactive").toBool());
			auto* leaf = need(title, "pathLabelLeaf");
			CHECK(leaf->property("text").toString() == QStringLiteral("Spectrum"));
			CHECK(leaf->property("font").value<QFont>().weight() == type->property("headingWeight").toInt());
			CHECK(color(leaf) == token("textPrimary"));
			const auto links = all(title, QStringLiteral("pathLabelLink"));
			CHECK(links.size() == 4);
			QStringList words;
			for (auto* link : links) {
				words << link->property("text").toString();
				CHECK(color(link) == token("textMuted"));
			}
			CHECK(words == (QStringList{QStringLiteral("power"), QStringLiteral("/metrology"), QStringLiteral("/harmonics"),
			                            QStringLiteral("/phaseA")}));
			CHECK(title->property("spokenName").toString() == QStringLiteral("Spectrum, in power, metrology, harmonics, phaseA"));
			CHECK(!title->property("elided").toBool());
			shot(window, output, QStringLiteral("details-breadcrumb-560"));
			// groupRevealRequested is the host's own way to follow a breadcrumb (a host
			// without a provider that reveals groups): heard once per chosen group.
			QSignalSpy reveals(panel, SIGNAL(groupRevealRequested(QString)));
			CHECK(reveals.isValid());
			// The keyboard: one stop, the arrows between the groups, Enter shows one.
			title->forceActiveFocus(Qt::TabFocusReason);
			settle();
			CHECK(title->hasActiveFocus() && title->property("currentLink").toInt() == 3);
			QTest::keyClick(window, Qt::Key_Left);
			settle();
			CHECK(title->property("currentLink").toInt() == 2);
			QTest::keyClick(window, Qt::Key_Return);
			settle();
			CHECK(details.tree.revealed().size() == 1 && details.tree.revealed().last() == QStringLiteral("power/metrology/harmonics"));
			CHECK(reveals.size() == 1 && reveals.last().at(0).toString() == QStringLiteral("power/metrology/harmonics"));
			// A click on a link shows that group.
			auto* metrology = links.at(1);
			QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
			                  metrology->mapToScene(QPointF(metrology->width() - 4, metrology->height() / 2)).toPoint());
			settle();
			CHECK(details.tree.revealed().size() == 2 && details.tree.revealed().last() == QStringLiteral("power/metrology"));
			CHECK(reveals.size() == 2 && reveals.last().at(0).toString() == QStringLiteral("power/metrology"));
			// Narrow: whole segments drop under one "…", the leaf stays whole.
			window->setWidth(280);
			settle();
			title = need(panel, "endpointSelectionTitle");
			CHECK(title->property("elided").toBool());
			CHECK(need(title, "pathLabelLeaf")->property("text").toString() == QStringLiteral("Spectrum"));
			CHECK(!need(title, "pathLabelLeaf")->property("truncated").toBool());
			bool cut = false;
			for (auto* part : all(title, QStringLiteral("pathLabelPart")))
				cut = cut || part->property("text").toString().endsWith(QStringLiteral("…"));
			CHECK(cut);
			CHECK(title->property("usedWidth").toReal() <= title->width() + 0.75);
			shot(window, output, QStringLiteral("details-breadcrumb-280"));
			// PL-1: the title takes the room it has at every width, after a
			// resize both ways, the pointer on it and off; "measure/Power" is
			// the path the Batch once cut by a fraction of a pixel.
			for (const auto* path : {"power/metrology/harmonics/phaseA/Spectrum", "measure/Power", "control/SetEnabled"}) {
				details.selection_ = QString::fromLatin1(path);
				details.touch();
				for (const int width : {420, 280, 360, 240, 560, 300, 420}) {
					window->setWidth(width);
					QTest::mouseMove(window, QPoint(2, window->height() - 2));
					settle();
					title = need(panel, "endpointSelectionTitle");
					auto fault = path_label_checks::fault(title);
					if (!fault.isEmpty())
						throw std::runtime_error("PL-1 Details title: " + fault.toStdString());
					CHECK(fault.isEmpty());
					QTest::mouseMove(window, title->mapToScene(QPointF(title->width() / 2, title->height() / 2)).toPoint());
					settle(3);
					fault = path_label_checks::fault(title);
					if (!fault.isEmpty())
						throw std::runtime_error("PL-1 Details title, hovered: " + fault.toStdString());
					CHECK(fault.isEmpty());
				}
			}
			QTest::mouseMove(window, QPoint(2, window->height() - 2));
			details.selection_ = path;
			details.touch();
			window->setWidth(560);
			showKind(kinds[0]);
		}

		// At 125 %: the same rules, and the screenshots.
		type->setProperty("body", baseBody * 1.25);
		settle();
		window->setProperty("mode", QStringLiteral("details"));
		CHECK(near(size("sectionSpacing"), size("groupSpacing") * 2));
		layoutChecks(false);
		shots(QStringLiteral("-125"));
		window->setProperty("mode", QStringLiteral("batch"));
		batchChecks(false);
		pathChecks(false);
		type->setProperty("body", baseBody);
		settle();

		std::printf("Details layout checks=%d warnings=%d\n", checks, warnings);
		return warnings == 0 ? 0 : 1;
	} catch (const std::exception& error) {
		std::fprintf(stderr, "Details layout check failed after %d checks: %s\n", checks, error.what());
		return 1;
	}
}

#include "DetailsLayout.moc"
