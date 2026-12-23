// Test backends for the typed panel contracts (doc/AC1H_API_DESIGN.md, 3.8):
// each derives from its facet alone - no provider, no session, no protocol -
// so a check proves a panel needs nothing else. One header the checks share;
// a facet's fake is added here with its PR. MIT.
#ifndef TELEMETRY_TESTS_PANEL_FAKES_HPP
#define TELEMETRY_TESTS_PANEL_FAKES_HPP
#pragma once
#include <Telemetry/UX/CallActions.hpp>
#include <Telemetry/UX/DeviceTree.hpp>
#include <Telemetry/UX/EndpointDetails.hpp>
#include <Telemetry/UX/FieldActions.hpp>
#include <Telemetry/UX/ModbusMap.hpp>
#include <Telemetry/UX/TreeDrops.hpp>
#include <Telemetry/UX/TreePreviews.hpp>
#include <Telemetry/UX/UndoHistory.hpp>
#include <Telemetry/UX/UndoStep.hpp>
#include <Telemetry/UX/ValueDeclarations.hpp>
#include <QtCore/QAbstractItemModel>
#include <QtCore/QMetaMethod>
#include <QtCore/QMetaObject>
#include <QtCore/QMetaProperty>
#include <QtCore/QStringList>
#include <QtCore/QVariantList>
#include <QtQml/qqml.h>
#include <array>
#include <functional>
#include <QtCore/QPair>

namespace telemetry::ux::fakes {

// A Modbus map of a program's own: a few values by path, a state a check moves,
// and an export that only records what it was asked.
class FakeModbusMap final : public ModbusMap {
	Q_OBJECT
public:
	explicit FakeModbusMap(QStringList paths = {}) : paths_(std::move(paths)) {}

	QString state() const override { return state_; }
	QString problem() const override { return problem_; }
	QString summary() const override { return state_ == QLatin1String("known") ? QStringLiteral("fake map") : QString{}; }
	QString line(const QString& path) const override
	{
		return paths_.contains(path) ? QStringLiteral("Holding ") + path : QString{};
	}
	int values(const QString& scope) const override
	{
		if (state_ != QLatin1String("known"))
			return 0;
		int count = 0;
		for (const auto& path : paths_)
			count += scope.isEmpty() || path == scope || path.startsWith(scope + QLatin1Char('/'));
		return count;
	}
	QString exportName(const QString& format) const override { return QStringLiteral("fake-modbus.") + format; }
	QVariantMap exportTo(const QString& scope, const QUrl& file, const QString& format) const override
	{
		asked_ = {scope, file.toString(), format};
		return {{QStringLiteral("saved"), true}, {QStringLiteral("values"), values(scope)},
		        {QStringLiteral("path"), file.toLocalFile()}};
	}

	void set(const QString& state, const QString& problem = {})
	{
		state_ = state;
		problem_ = problem;
		Q_EMIT changed();
	}
	// scope, file and format of the last exportTo().
	QStringList asked() const { return asked_; }

private:
	QStringList paths_;
	QString state_ = QStringLiteral("known"), problem_;
	mutable QStringList asked_;
};

// The values of a tree's rows, as a program of its own would offer them: it
// records what the tree asked (the demand, the reads) and answers nothing else.
class FakeTreePreviews final : public TreePreviews {
	Q_OBJECT
public:
	int interval() const override { return interval_; }
	void setInterval(int milliseconds) override
	{
		interval_ = milliseconds;
		Q_EMIT changed();
	}
	bool supported() const override { return supported_; }
	void setSupported(bool supported)
	{
		supported_ = supported;
		Q_EMIT changed();
	}
	void readNow() override { ++reads_; }
	bool setDemand(QObject* view, const QVariantList& indexes) override
	{
		demand_ = indexes;
		viewer_ = view;
		++demands_;
		return true;
	}
	void clearDemand(QObject* view) override
	{
		if (viewer_ == view) {
			viewer_ = nullptr;
			demand_.clear();
		}
		++clears_;
	}
	int reads() const { return reads_; }
	int demands() const { return demands_; }
	int clears() const { return clears_; }
	QVariantList demand() const { return demand_; }
	QObject* viewer() const { return viewer_; }

private:
	int interval_ = 2000, reads_ = 0, demands_ = 0, clears_ = 0;
	bool supported_ = true;
	QVariantList demand_;
	QObject* viewer_ = nullptr;
};

// A Device tree over any model, with no provider behind it: selection that
// the check can refuse and count, previews when one is set, and the groups it
// was asked to reveal. Everything else is the facet's own defaults, computed
// from the model's roles - which is what the written contract promises a
// backend of its own. Creatable from QML for the checks (registerQml()).
class FakeDeviceTree : public DeviceTree {
	Q_OBJECT
	Q_PROPERTY(QAbstractItemModel* model READ endpoints WRITE setModel NOTIFY changed)
	Q_PROPERTY(bool refuse MEMBER refuse_)
	Q_PROPERTY(int selections READ selections NOTIFY changed)
	Q_PROPERTY(QStringList revealed READ revealed NOTIFY changed)
public:
	explicit FakeDeviceTree(QAbstractItemModel* model = nullptr, QObject* parent = nullptr)
	    : DeviceTree(parent), model_(model)
	{
	}
	QAbstractItemModel* endpoints() const override { return model_; }
	void setModel(QAbstractItemModel* model)
	{
		model_ = model;
		Q_EMIT changed();
	}
	bool connected() const override { return connected_; }
	void setConnected(bool connected)
	{
		connected_ = connected;
		Q_EMIT changed();
	}
	QModelIndex selectedEndpointIndex() const override { return selected_; }
	TreePreviews* previews() const override { return previews_; }
	void setPreviews(TreePreviews* previews) { previews_ = previews; }
	bool selectEndpoint(const QModelIndex& index) override
	{
		if (refuse_)
			return false;
		selected_ = index;
		++selections_;
		Q_EMIT changed();
		return true;
	}
	void revealGroup(const QString& path) override
	{
		revealed_ << path;
		DeviceTree::revealGroup(path);
	}
	// What the checks read.
	int selections() const { return selections_; }
	QStringList revealed() const { return revealed_; }
	void setFingerprint(const QString& fingerprint)
	{
		fingerprint_ = fingerprint;
		Q_EMIT changed();
	}
	QString fingerprint() const override { return fingerprint_; }
	void setTotals(int fields, int commands, int services)
	{
		totals_ = {fields, commands, services};
		Q_EMIT changed();
	}
	int fieldTotal() const override { return totals_[0]; }
	int commandTotal() const override { return totals_[1]; }
	int serviceTotal() const override { return totals_[2]; }
	static void registerQml() { qmlRegisterType<FakeDeviceTree>("Telemetry.Fakes", 1, 0, "FakeDeviceTree"); }

private:
	QAbstractItemModel* model_ = nullptr;
	TreePreviews* previews_ = nullptr;
	QModelIndex selected_;
	QStringList revealed_;
	QString fingerprint_;
	std::array<int, 3> totals_{-1, -1, -1};
	bool connected_ = true;
	int selections_ = 0;
	bool refuse_ = false;
};

// Drops that plan and record: every item is a value. A drop keeps an Undo step
// in the facet's own history and answers its serial, as a backend that takes
// drops as steps does; `held` makes the plan say everything is in already.
class FakeTreeDrops final : public TreeDrops {
	Q_OBJECT
public:
	FakeTreeDrops()
	    : target_([](const QString&, const QVariantMap&, const QStringList&) { return UndoOutcome{}; },
	              [] { return QString{}; })
	{
	}
	QVariantMap plan(const QVariantList& items, const QString& target) const override
	{
		const int count = int(items.size());
		if (refuse_)
			return {{QStringLiteral("status"), QStringLiteral("refused")}, {QStringLiteral("refusal"), QStringLiteral("not here")}};
		const bool held = held_ && target == QLatin1String("watchlist");
		return {{QStringLiteral("status"), held ? QStringLiteral("held") : QStringLiteral("ok")}, {QStringLiteral("count"), count},
		        {QStringLiteral("from"), QStringLiteral("measure")},
		        {QStringLiteral("words"), QStringLiteral("%1 into %2").arg(count).arg(target)}};
	}
	QVariantMap drop(const QVariantList& items, const QString& target) override
	{
		dropped_.append({target, items});
		auto result = plan(items, target);
		if (!refuse_) {
			result.insert(QStringLiteral("added"), int(items.size()));
			result.insert(QStringLiteral("message"), QStringLiteral("Added %1 to %2").arg(items.size()).arg(target));
			UndoPart part{&target_, QStringLiteral("watch.rows"), {}, {{QStringLiteral("n"), int(dropped_.size())}}};
			result.insert(QStringLiteral("serial"), history_.record(QStringLiteral("Add to %1").arg(target), {part}));
		}
		return result;
	}
	UndoHistory* history() const override { return &history_; }
	void setRefuse(bool refuse) { refuse_ = refuse; }
	void setHeld(bool held) { held_ = held; }
	// target and items of each drop, in order.
	const QList<QPair<QString, QVariantList>>& dropped() const { return dropped_; }

private:
	bool refuse_ = false, held_ = false;
	mutable UndoHistory history_;
	UndoFunctions target_;
	QList<QPair<QString, QVariantList>> dropped_;
};

// Declarations for the paths given; others declare nothing.
class FakeValueDeclarations final : public ValueDeclarations {
	Q_OBJECT
public:
	explicit FakeValueDeclarations(QStringList paths = {}) : paths_(std::move(paths)) {}
	QVariantMap properties(const QString& path) const override
	{
		asked_ << path;
		const bool known = paths_.contains(path);
		return {{QStringLiteral("path"), path}, {QStringLiteral("unit"), known ? QStringLiteral("V") : QString{}},
		        {QStringLiteral("range"), known ? QStringLiteral("0 to 10") : QString{}}, {QStringLiteral("declared"), known}};
	}
	QStringList asked() const { return asked_; }

private:
	QStringList paths_;
	mutable QStringList asked_;
};

// Details over a QML object of the old hand-written kind (UX-4c): a QtObject
// whose properties and functions are what the panel used to read from its
// `provider` - selection, values, busy, canRefresh, refresh(), setScalarText()
// and so on - and the check script that drives them. This turns it into the
// facets: every getter reads the property of the same name when it has one and
// the facet's default when it has not; every action calls the function of the
// same name; changed() follows the object's own notify signals. It adds
// nothing the object does not say, so the checks keep their fakes as they
// were. A QML QtObject cannot be assigned to a typed property; this can.
// Creatable from QML for the checks (registerQml()).
class QmlObjectDetails : public EndpointDetails {
	Q_OBJECT
	Q_PROPERTY(QObject* source READ source WRITE setSource NOTIFY sourceChanged)
public:
	explicit QmlObjectDetails(QObject* parent = nullptr)
	    : EndpointDetails(parent), fields_(*this), calls_(*this)
	{
	}
	QObject* source() const { return source_; }
	void setSource(QObject* source)
	{
		if (source_ == source)
			return;
		source_ = source;
		if (source_) {
			const auto* meta = source_->metaObject();
			const auto relay = metaObject()->method(metaObject()->indexOfMethod("touch()"));
			for (int i = 0; i < meta->propertyCount(); ++i)
				if (meta->property(i).hasNotifySignal())
					connect(source_, meta->property(i).notifySignal(), this, relay);
			if (meta->indexOfSignal("readFinished(bool)") >= 0)
				connect(source_, SIGNAL(readFinished(bool)), this, SIGNAL(readFinished(bool)));
		}
		Q_EMIT sourceChanged();
		Q_EMIT changed();
	}
	QString selection() const override { return text("selection"); }
	QAbstractItemModel* values() const override { return model("values"); }
	QAbstractItemModel* responses() const override { return model("responses"); }
	bool commandSelected() const override { return flag("commandSelected"); }
	bool serviceSelected() const override { return flag("serviceSelected"); }
	QVariantMap selectionInfo() const override { return map("selectionInfo"); }
	QAbstractItemModel* definitions() const override { return model("definitions"); }
	QModelIndex definitionRootIndex() const override
	{
		return source_ ? source_->property("definitionRootIndex").toModelIndex() : QModelIndex{};
	}
	QString serviceResponseEndpoint() const override { return text("serviceResponseEndpoint"); }
	bool editing() const override { return flag("editing"); }
	bool canEdit() const override { return flag("canEdit"); }
	QVariantMap status() const override { return map("detailsStatus"); }
	QString valueNote() const override { return text("valueNote"); }
	bool switchable() const override { return flag("switchable"); }
	bool connected() const override { return !has("connected") || flag("connected"); }
	bool busy() const override { return flag("busy"); }
	bool allowMutations() const override { return !has("allowMutations") || flag("allowMutations"); }
	void setAllowMutations(bool allowed) override
	{
		if (has("allowMutations"))
			source_->setProperty("allowMutations", allowed);
	}
	FieldActions* fieldActions() const override { return &fields_; }
	CallActions* calls() const override { return &calls_; }
	bool setScalarText(const QModelIndex& index, const QString& text) override
	{
		QVariant taken;
		return call("setScalarText", {QVariant::fromValue(index), text}, &taken) && taken.toBool();
	}
	void closeValue() override { call("closeValue", {}); }
	QVariantMap defaultsUnder(const QString& row) const override
	{
		QVariant out;
		return call("defaultsUnder", {row}, &out) ? out.toMap() : EndpointDetails::defaultsUnder(row);
	}
	QVariantMap replyProperties(const QString& row) const override
	{
		QVariant out;
		return call("replyProperties", {row}, &out) ? out.toMap() : EndpointDetails::replyProperties(row);
	}
	static void registerQml() { qmlRegisterType<QmlObjectDetails>("Telemetry.Fakes", 1, 0, "QmlObjectDetails"); }

public Q_SLOTS:
	void touch()
	{
		Q_EMIT changed();
		fields_.relay();
		calls_.relay();
	}
Q_SIGNALS:
	void sourceChanged();

private:
	bool has(const char* name) const { return source_ && source_->metaObject()->indexOfProperty(name) >= 0; }
	bool flag(const char* name) const { return source_ && source_->property(name).toBool(); }
	QString text(const char* name) const { return source_ ? source_->property(name).toString() : QString{}; }
	QVariantMap map(const char* name) const
	{
		return source_ ? source_->property(name).toMap() : QVariantMap{};
	}
	QAbstractItemModel* model(const char* name) const
	{
		return source_ ? qobject_cast<QAbstractItemModel*>(source_->property(name).value<QObject*>()) : nullptr;
	}
	// Calls the object's function of this name; false when it has none.
	bool call(const char* name, const QVariantList& arguments, QVariant* out = nullptr) const
	{
		if (!source_)
			return false;
		const auto* meta = source_->metaObject();
		for (int i = 0; i < meta->methodCount(); ++i) {
			const auto method = meta->method(i);
			// A QML function is a slot of its object.
			if (method.methodType() == QMetaMethod::Signal || method.name() != name ||
			    method.parameterCount() != int(arguments.size()))
				continue;
			QVariant result;
			auto first = arguments.value(0), second = arguments.value(1);
			bool called = false;
			switch (arguments.size()) {
				case 0:
					called = QMetaObject::invokeMethod(source_, name, Qt::DirectConnection, Q_RETURN_ARG(QVariant, result));
					break;
				case 1:
					called = QMetaObject::invokeMethod(source_, name, Qt::DirectConnection, Q_RETURN_ARG(QVariant, result),
					                                   Q_ARG(QVariant, first));
					break;
				default:
					called = QMetaObject::invokeMethod(source_, name, Qt::DirectConnection, Q_RETURN_ARG(QVariant, result),
					                                   Q_ARG(QVariant, first), Q_ARG(QVariant, second));
					break;
			}
			if (out)
				*out = result;
			return called;
		}
		return false;
	}
	class Fields final : public FieldActions {
	public:
		explicit Fields(QmlObjectDetails& owner) : owner_(owner) {}
		bool canRefresh() const override { return owner_.flag("canRefresh"); }
		bool canApply() const override { return owner_.flag("canApply"); }
		bool selectionRequiresDiscard() const override { return owner_.flag("selectionRequiresDiscard"); }
		QString outcomeText() const override { return owner_.text("writeOutcome"); }
		bool outcomeNeedsAttention() const override { return owner_.flag("writeOutcomeNeedsAttention"); }
		bool refresh() override { return owner_.call("refresh", {}); }
		bool apply() override { return owner_.call("apply", {}); }
		bool beginEdit() override { return owner_.call("beginEdit", {}); }
		void cancelEdit() override { owner_.call("cancelEdit", {}); }
		void relay() { Q_EMIT changed(); }

	private:
		QmlObjectDetails& owner_;
	};
	class Calls final : public CallActions {
	public:
		explicit Calls(QmlObjectDetails& owner) : owner_(owner) {}
		bool canExecute() const override { return owner_.flag("canExecute"); }
		bool canCallService() const override { return owner_.flag("canCallService"); }
		QString commandOutcomeText() const override { return owner_.text("commandOutcome"); }
		QString serviceOutcomeText() const override { return owner_.text("serviceOutcome"); }
		bool commandOutcomeNeedsAttention() const override { return owner_.flag("commandOutcomeNeedsAttention"); }
		bool serviceOutcomeNeedsAttention() const override { return owner_.flag("serviceOutcomeNeedsAttention"); }
		bool executeCommand() override { return owner_.call("executeCommand", {}); }
		bool callService() override { return owner_.call("callService", {}); }
		void relay() { Q_EMIT changed(); }

	private:
		QmlObjectDetails& owner_;
	};
	QObject* source_ = nullptr;
	mutable Fields fields_;
	mutable Calls calls_;
};

// Read and Apply of a program's own: counts what it was asked and runs the
// hook the check gives it (which moves the details' state, as a device would).
class FakeFieldActions final : public FieldActions {
	Q_OBJECT
public:
	bool canRefresh() const override { return refreshable; }
	bool canApply() const override { return applicable; }
	QString outcomeText() const override { return outcome; }
	bool outcomeNeedsAttention() const override { return attention; }
	bool refresh() override
	{
		++refreshes;
		if (onRefresh)
			onRefresh();
		return true;
	}
	bool apply() override
	{
		++applies;
		if (onApply)
			onApply();
		return true;
	}
	void cancelEdit() override
	{
		++cancels;
		if (onCancel)
			onCancel();
	}
	bool refreshable = true, applicable = false, attention = false;
	QString outcome;
	int refreshes = 0, applies = 0, cancels = 0;
	std::function<void()> onRefresh, onApply, onCancel;
};

// Execute and Call of a program's own, the same way.
class FakeCallActions final : public CallActions {
	Q_OBJECT
public:
	bool canExecute() const override { return executable; }
	bool canCallService() const override { return callable; }
	QString commandOutcomeText() const override { return commandOutcome; }
	QString serviceOutcomeText() const override { return serviceOutcome; }
	bool commandOutcomeNeedsAttention() const override { return commandAttention; }
	bool serviceOutcomeNeedsAttention() const override { return serviceAttention; }
	bool executeCommand() override
	{
		++executes;
		if (onExecute)
			onExecute();
		return true;
	}
	bool callService() override
	{
		++calls;
		if (onCall)
			onCall();
		return true;
	}
	bool executable = true, callable = true, commandAttention = false, serviceAttention = false;
	QString commandOutcome, serviceOutcome;
	int executes = 0, calls = 0;
	std::function<void()> onExecute, onCall;
};

// The selected endpoint of a program's own: plain item models for the tables
// (the roles EndpointDetails.hpp lists) and what the check sets, with the
// facet's defaults for everything else. The actions are whichever the check
// attaches; none attached is a read-only panel.
class FakeEndpointDetails final : public EndpointDetails {
	Q_OBJECT
public:
	QString selection() const override { return path; }
	QAbstractItemModel* values() const override { return valueModel; }
	QAbstractItemModel* responses() const override { return responseModel; }
	bool commandSelected() const override { return command; }
	bool serviceSelected() const override { return service; }
	QVariantMap selectionInfo() const override { return info; }
	bool editing() const override { return drafting; }
	bool canEdit() const override { return editable; }
	QVariantMap status() const override { return statusLine; }
	bool allowMutations() const override { return allowed; }
	void setAllowMutations(bool allowed_) override
	{
		allowed = allowed_;
		touch();
	}
	bool busy() const override { return working; }
	QVariantMap replyProperties(const QString& row) const override
	{
		return {{QStringLiteral("path"), row}, {QStringLiteral("declared"), replies}};
	}
	FieldActions* fieldActions() const override { return field; }
	CallActions* calls() const override { return callActions; }
	bool setScalarText(const QModelIndex& index, const QString& text) override
	{
		typed << text;
		return onText ? onText(index, text) : false;
	}
	// Everything the panel shows moves with one notice, as the provider's does.
	void touch()
	{
		Q_EMIT changed();
		if (field)
			Q_EMIT field->changed();
		if (callActions)
			Q_EMIT callActions->changed();
	}

	QString path;
	QAbstractItemModel *valueModel = nullptr, *responseModel = nullptr;
	bool command = false, service = false, drafting = false, editable = false, allowed = true, working = false, replies = false;
	QVariantMap info, statusLine;
	FieldActions* field = nullptr;
	CallActions* callActions = nullptr;
	QStringList typed;
	std::function<bool(const QModelIndex&, const QString&)> onText;
};

} // namespace telemetry::ux::fakes
#endif
