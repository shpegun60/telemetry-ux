// A Watchlist source built over an object that has the Dynamic provider's flat
// watch members (watchlist, watchActive, startWatch, writeWatch ...) - a QML
// QtObject or a C++ test fake - so the panel checks that drive a scripted
// fixture keep their fixture as it is, and the panel reads it through the
// facets as it reads any backend (UX-4d). A QML QtObject cannot be assigned to
// a typed property (doc/AC1H_API_DESIGN.md of the client, 3.8); this is the
// adapter that does. Members the fixture does not have are what the old probes
// made of them: not offered. Creatable from QML as Telemetry.Fakes ScriptedWatch.
// The independent check (IndependentWatch.cpp) uses none of this. MIT.
#ifndef TELEMETRY_TESTS_SCRIPTED_WATCH_HPP
#define TELEMETRY_TESTS_SCRIPTED_WATCH_HPP
#pragma once
#include <Telemetry/UX/WatchValues.hpp>
#include <QtCore/QMetaMethod>
#include <QtCore/QMetaObject>
#include <QtCore/QMetaProperty>
#include <QtCore/QPointer>
#include <QtQml/QQmlParserStatus>
#include <QtQml/qqml.h>

namespace telemetry::ux::fakes {

// The reading and calling of an object by member name, for the three adapters.
class Scripted {
public:
	QObject* source() const { return source_; }
	void bind(QObject* source) { source_ = source; }
	bool has(const char* name) const { return source_ && source_->metaObject()->indexOfProperty(name) >= 0; }
	QVariant get(const char* name, const QVariant& otherwise = {}) const
	{
		return has(name) ? source_->property(name) : otherwise;
	}
	void set(const char* name, const QVariant& value) const
	{
		if (has(name))
			source_->setProperty(name, value);
	}
	bool hasMethod(const char* name) const
	{
		if (!source_)
			return false;
		const auto* meta = source_->metaObject();
		for (int i = 0; i < meta->methodCount(); ++i)
			if (meta->method(i).name() == name && meta->method(i).methodType() != QMetaMethod::Signal)
				return true;
		return false;
	}
	// Calls the method of that name taking as many arguments as given; the
	// arguments are converted to its parameter types (a QML function takes
	// QVariant). `otherwise` is what no such method answers.
	QVariant call(const char* name, const QVariantList& args = {}, const QVariant& otherwise = {}) const
	{
		if (!source_)
			return otherwise;
		const auto* meta = source_->metaObject();
		for (int i = meta->methodCount() - 1; i >= 0; --i) {
			const QMetaMethod method = meta->method(i);
			if (method.name() != name || method.methodType() == QMetaMethod::Signal
			    || method.parameterCount() != args.size() || args.size() > 3)
				continue;
			QVariantList given = args;
			QGenericArgument arg[3];
			for (int at = 0; at < args.size(); ++at) {
				const QMetaType type = method.parameterMetaType(at);
				if (type.id() == QMetaType::QVariant) {
					arg[at] = QGenericArgument("QVariant", &given[at]);
				} else {
					given[at].convert(type);
					arg[at] = QGenericArgument(type.name(), given[at].constData());
				}
			}
			const QMetaType ret = method.returnMetaType();
			QVariant out;
			bool done = false;
			if (ret.id() == QMetaType::Void) {
				done = method.invoke(source_, Qt::DirectConnection, arg[0], arg[1], arg[2]);
				return done ? QVariant{} : otherwise;
			}
			if (ret.id() == QMetaType::QVariant) {
				done = method.invoke(source_, Qt::DirectConnection, QGenericReturnArgument("QVariant", &out), arg[0],
				                     arg[1], arg[2]);
			} else {
				out = QVariant(ret);
				done = method.invoke(source_, Qt::DirectConnection, QGenericReturnArgument(ret.name(), out.data()),
				                     arg[0], arg[1], arg[2]);
			}
			return done ? out : otherwise;
		}
		return otherwise;
	}
	// Every notify signal of the object, to a slot of the facet.
	void follow(QObject* facet, const char* slot) const
	{
		if (!source_)
			return;
		const auto* meta = source_->metaObject();
		const int target = facet->metaObject()->indexOfSlot(slot);
		for (int i = 0; i < meta->propertyCount(); ++i) {
			const QMetaMethod signal = meta->property(i).notifySignal();
			if (signal.isValid())
				QMetaObject::connect(source_, signal.methodIndex(), facet, target);
		}
	}

private:
	QPointer<QObject> source_;
};

class ScriptedFormats final : public WatchFormats {
	Q_OBJECT
public:
	explicit ScriptedFormats(QObject* source, QObject* parent = nullptr) : WatchFormats(parent)
	{
		own_.bind(source);
		own_.follow(this, "sourceMoved()");
	}
	QString format() const override { return own_.get("watchFormat", QStringLiteral("original")).toString(); }
	// A fixture that cannot count or reset was shown with neither before.
	int ownCount() const override
	{
		return own_.has("watchOwnFormatCount") && own_.hasMethod("resetWatchFormats") && own_.hasMethod("watchFormatsDiffer")
		           ? own_.get("watchOwnFormatCount").toInt() : -1;
	}
	bool choose(const QString& format) override
	{
		if (own_.hasMethod("chooseWatchFormat"))
			return own_.call("chooseWatchFormat", {format}, false).toBool();
		own_.set("watchFormat", format);
		return true;
	}
	bool setRowFormat(const QVariantList& rows, const QString& format) override
	{
		return own_.call("setWatchRowFormat", {QVariant(rows), format}, false).toBool();
	}
	QVariantMap reset() override { return own_.call("resetWatchFormats").toMap(); }
	bool differ() const override { return own_.call("watchFormatsDiffer", {}, false).toBool(); }
	bool connected() const override { return own_.get("connected", true).toBool(); }

private Q_SLOTS:
	void sourceMoved() { Q_EMIT changed(); }

private:
	Scripted own_;
};

class ScriptedLimits final : public WatchLimits {
	Q_OBJECT
public:
	explicit ScriptedLimits(QObject* source, QObject* parent = nullptr) : WatchLimits(parent)
	{
		own_.bind(source);
		own_.follow(this, "sourceMoved()");
	}
	QVariantMap limits() const override { return own_.get("watchLimits").toMap(); }
	QStringList rangeBeyond() const override { return own_.get("watchRangeBeyond").toStringList(); }
	QVariantMap setLimits(const QVariantList& rows, const QVariant& low, const QVariant& high) override
	{
		return own_.call("setWatchLimits", {QVariant(rows), low, high}).toMap();
	}
	QStringList defaultLines(const QVariantList& rows) const override
	{
		return own_.call("watchDefaultLines", {QVariant(rows)}).toStringList();
	}

private Q_SLOTS:
	void sourceMoved() { Q_EMIT changed(); }

private:
	Scripted own_;
};

class ScriptedSets final : public WatchSets {
	Q_OBJECT
public:
	explicit ScriptedSets(QObject* source, QObject* parent = nullptr) : WatchSets(parent)
	{
		own_.bind(source);
		own_.follow(this, "sourceMoved()");
	}
	QVariantMap set() const override { return own_.get("watchSet").toMap(); }
	QString name() const override { return own_.get("watchSetName").toString(); }
	QVariantMap save(const QUrl& file, const QVariantList& rows) override
	{
		return own_.call("saveWatchSet", {file, QVariant(rows)}).toMap();
	}
	QVariantMap load(const QUrl& file) override { return own_.call("loadWatchSet", {file}).toMap(); }
	void clear() override { own_.call("clearWatchSet"); }
	QVariantMap entry(int row) const override { return own_.call("watchSetEntry", {row}).toMap(); }
	QStringList missing() const override { return own_.call("watchSetMissing").toStringList(); }

private Q_SLOTS:
	void sourceMoved() { Q_EMIT changed(); }

private:
	Scripted own_;
};

// Declared as a QML property's value inside the fixture - `property var watch:
// ScriptedWatch {}` - it is made over that fixture, its parent, before any
// panel reads it: the sub-facets are CONSTANT, so they must be known by then. A
// C++ fixture hands itself to the constructor.
class ScriptedWatch : public WatchValues, public QQmlParserStatus {
	Q_OBJECT
	Q_INTERFACES(QQmlParserStatus)
	Q_PROPERTY(QObject* source READ source WRITE setSource NOTIFY sourceSet)
public:
	void classBegin() override
	{
		if (!source() && parent())
			setSource(parent());
	}
	void componentComplete() override {}
	explicit ScriptedWatch(QObject* source = nullptr, QObject* parent = nullptr) : WatchValues(parent)
	{
		setSource(source);
	}
	QObject* source() const { return own_.source(); }
	void setSource(QObject* source)
	{
		if (source == own_.source())
			return;
		own_.bind(source);
		delete formats_;
		delete limits_;
		delete sets_;
		formats_ = own_.has("watchFormat") ? new ScriptedFormats(source, this) : nullptr;
		limits_ = own_.hasMethod("setWatchLimits") ? new ScriptedLimits(source, this) : nullptr;
		sets_ = own_.hasMethod("loadWatchSet") ? new ScriptedSets(source, this) : nullptr;
		own_.follow(this, "sourceMoved()");
		Q_EMIT sourceSet();
		Q_EMIT changed();
	}

	bool connected() const override { return own_.get("connected", false).toBool(); }
	bool busy() const override { return own_.get("busy", false).toBool(); }
	bool allowMutations() const override { return own_.get("allowMutations", true).toBool(); }
	void setAllowMutations(bool allowed) override { own_.set("allowMutations", allowed); }
	UndoHistory* history() const override { return qobject_cast<UndoHistory*>(own_.get("history").value<QObject*>()); }

	QAbstractItemModel* rows() const override
	{
		return qobject_cast<QAbstractItemModel*>(own_.get("watchlist").value<QObject*>());
	}
	// The fixture's own rows object, when it has one; none otherwise, as the
	// fixtures without one were shown before: a plain list, with no selection.
	QObject* shown() const override { return own_.get("watchRows").value<QObject*>(); }
	bool active() const override { return own_.get("watchActive", false).toBool(); }
	int interval() const override { return own_.get("watchIntervalMs", 1000).toInt(); }
	void setInterval(int milliseconds) override { own_.set("watchIntervalMs", milliseconds); }
	void start() override { own_.call("startWatch"); }
	void stop() override { own_.call("stopWatch"); }
	int count() const override
	{
		return own_.has("watchCount") ? own_.get("watchCount").toInt() : WatchValues::count();
	}
	int limit() const override { return own_.get("watchLimit", INT_MAX).toInt(); }
	bool readable() const override { return own_.get("watchReadable", true).toBool(); }
	bool pending() const override { return own_.get("watchPending", false).toBool(); }
	QString status() const override { return own_.get("watchStatus").toString(); }
	QVariantMap pace() const override { return own_.get("watchPace").toMap(); }
	int intervalMinimum() const override { return own_.get("watchIntervalMinimumMs", 1).toInt(); }
	bool individual() const override { return own_.get("watchIndividual", false).toBool(); }
	void setIndividual(bool individual) override { own_.set("watchIndividual", individual); }
	bool requiresExplicitIndividual() const override
	{
		return own_.get("watchRequiresExplicitIndividual", false).toBool();
	}
	bool readManySupported() const override { return own_.get("watchReadManySupported", true).toBool(); }
	bool pushAllowed() const override { return own_.get("watchPushAllowed", true).toBool(); }
	void setPushAllowed(bool allowed) override { own_.set("watchPushAllowed", allowed); }
	bool pushOffered() const override { return own_.get("watchPushOffered", false).toBool(); }
	// A fixture that does not say locks the list while polling.
	bool changesWhilePolling() const override { return own_.get("watchChangesWhilePolling", false).toBool(); }
	int revision() const override { return own_.get("watchRevision", 0).toInt(); }
	void refresh() override { own_.call("refreshWatch"); }
	bool canAdd() const override { return own_.get("canAddWatch", false).toBool(); }
	bool addSelection() override { return own_.call("addWatch", {}, false).toBool(); }
	bool canAddPaths() const override { return own_.hasMethod("addWatchPaths"); }
	bool treeBoxes() const override { return own_.hasMethod("watchState") && own_.hasMethod("setWatchMany"); }
	QVariantMap checkPath(const QString& text) const override
	{
		return own_.hasMethod("checkWatchPath") ? own_.call("checkWatchPath", {text}).toMap() : WatchValues::checkPath(text);
	}
	QVariantMap addPaths(const QStringList& lines) override
	{
		return own_.hasMethod("addWatchPaths") ? own_.call("addWatchPaths", {QVariant(lines)}).toMap()
		                                        : WatchValues::addPaths(lines);
	}
	// A fixture without removeWatchRows removes one row at a time, last first.
	QVariantMap removeRows(const QVariantList& rows) override
	{
		if (own_.hasMethod("removeWatchRows"))
			return own_.call("removeWatchRows", {QVariant(rows)}).toMap();
		QList<int> sorted;
		for (const auto& row : rows)
			sorted << row.toInt();
		std::sort(sorted.rbegin(), sorted.rend());
		for (int row : std::as_const(sorted))
			own_.call("removeWatch", {row});
		// Said nothing by the old fallback either: changed 0 keeps the panel quiet.
		return {{QStringLiteral("status"), QStringLiteral("ok")}, {QStringLiteral("changed"), 0}};
	}
	void clear() override { own_.call("clearWatch"); }
	QStringList paths() const override
	{
		return own_.hasMethod("watchPaths") ? own_.call("watchPaths").toStringList() : WatchValues::paths();
	}
	int rowOf(const QString& path) const override
	{
		return own_.hasMethod("watchRowOf") ? own_.call("watchRowOf", {path}, -1).toInt() : WatchValues::rowOf(path);
	}

	bool canWrite() const override { return own_.get("canWriteWatch", false).toBool(); }
	bool writing() const override
	{
		return own_.get("watchWriting", false).toBool() || own_.get("watchWriteKind").toString() == QLatin1String("writing");
	}
	states::Outcome writeOutcome() const override
	{
		const QString kind = own_.get("watchWriteKind").toString();
		if (kind == QLatin1String("confirmed"))
			return states::Outcome::Done;
		if (kind == QLatin1String("differs"))
			return states::Outcome::Differs;
		if (kind == QLatin1String("unconfirmed"))
			return states::Outcome::Unknown;
		if (kind == QLatin1String("refused"))
			return states::Outcome::Refused;
		return states::Outcome::None;
	}
	QString writeOutcomeText() const override { return own_.get("watchWriteOutcome").toString(); }
	double writeOutcomeAt() const override { return own_.get("watchWriteAt", 0.0).toDouble(); }
	bool write(int row, const QString& text) override { return own_.call("writeWatch", {row, text}, false).toBool(); }
	bool hold(int row, const QString& text, const QString& reason) override
	{
		return own_.call("holdWatchText", {row, text, reason}, false).toBool();
	}
	bool dropHeld(int row) override { return own_.call("dropWatchHeld", {row}, false).toBool(); }
	QVariantMap editPreview(int row, const QString& text) const override
	{
		return own_.call("watchEditPreview", {row, text}).toMap();
	}
	QString editStep(int row, const QString& text, int direction) const override
	{
		return own_.call("watchEditStep", {row, text, direction}).toString();
	}
	QString rangeRefusal(int row, const QString& text) const override
	{
		return own_.call("watchRangeRefusal", {row, text}).toString();
	}
	int treeState(const QModelIndex& index) const override
	{
		return own_.call("watchState", {QVariant::fromValue(index)}, -1).toInt();
	}
	QString treeRefusal(const QModelIndex& index) const override
	{
		return own_.call("watchRefusal", {QVariant::fromValue(index)}).toString();
	}
	QVariantMap treeTally(const QModelIndex& index) const override
	{
		return own_.call("watchTally", {QVariant::fromValue(index)}).toMap();
	}
	bool treeCandidate(const QModelIndex& index) const override
	{
		return own_.call("watchCandidate", {QVariant::fromValue(index)}, false).toBool();
	}
	QVariantMap setTreeWatched(const QVariantList& indexes, bool watched) override
	{
		return own_.call("setWatchMany", {QVariant(indexes), watched}).toMap();
	}
	QVariantMap addTreeRows(const QVariantList& indexes) override
	{
		return own_.call("addWatchMany", {QVariant(indexes)}).toMap();
	}
	WatchFormats* formats() const override { return formats_; }
	WatchLimits* limits() const override { return limits_; }
	WatchSets* sets() const override { return sets_; }

	static void registerQml() { qmlRegisterType<ScriptedWatch>("Telemetry.Fakes", 1, 0, "ScriptedWatch"); }

Q_SIGNALS:
	void sourceSet();

private Q_SLOTS:
	void sourceMoved() { Q_EMIT changed(); }

private:
	Scripted own_;
	WatchFormats* formats_ = nullptr;
	WatchLimits* limits_ = nullptr;
	WatchSets* sets_ = nullptr;
};

} // namespace telemetry::ux::fakes
#endif
