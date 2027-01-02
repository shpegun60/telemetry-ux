// The facets of DynamicConfiguratorProvider (UX-4b, UX-4c; doc/AC1H_API_DESIGN.md of the client, 3.5): small adapters, each
// member forwarding to the provider's method of the same meaning. No logic
// moves here. Internal to the provider's library; not installed. MIT.
#ifndef TELEMETRY_UX_PROVIDER_FACETS_HPP
#define TELEMETRY_UX_PROVIDER_FACETS_HPP
#pragma once
#include <Telemetry/UX/BatchList.hpp>
#include <Telemetry/UX/DeviceTree.hpp>
#include "DynamicConfiguratorProvider.hpp"
#include "DynamicModels.hpp"
#include <Telemetry/UX/EndpointDetails.hpp>
#include <Telemetry/UX/PlotFeed.hpp>
#include <Telemetry/UX/TreeDrops.hpp>
#include <Telemetry/UX/TreePreviews.hpp>
#include <Telemetry/UX/ValueDeclarations.hpp>
#include <Telemetry/UX/WatchValues.hpp>
#include <QtCore/QPointer>

namespace telemetry::ux {

// What every adapter says of its source (the base PanelFacet members) and when
// it says changed(): the provider's stateChanged() is one notification for
// everything, so an adapter passes it on only when something it carries
// moved - connected, busy, allowMutations, or what stateKey() adds - and
// always passes historyChanged(). A class template with no Q_OBJECT: it adds
// no signal or slot, and the facet it derives from is what QML sees.
template <class Facet>
class ProviderFacet : public Facet {
public:
	explicit ProviderFacet(DynamicConfiguratorProvider* provider) : Facet(provider), provider_(provider)
	{
		QObject::connect(provider, &DynamicConfiguratorProvider::historyChanged, this, &Facet::changed);
		QObject::connect(provider, &DynamicConfiguratorProvider::stateChanged, this, [this] {
			auto key = stateKey();
			if (key == key_)
				return;
			key_ = std::move(key);
			Q_EMIT this->changed();
		});
	}
	bool connected() const override { return provider_->connected(); }
	bool busy() const override { return provider_->busy(); }
	bool allowMutations() const override { return provider_->allowMutations(); }
	void setAllowMutations(bool allowed) override { provider_->setAllowMutations(allowed); }
	UndoHistory* history() const override { return provider_->history(); }

protected:
	// What else moves this facet's changed(); a derived constructor calls
	// prime() once its own state can be read.
	virtual QVariantList stateKey() const
	{
		return {provider_->connected(), provider_->busy(), provider_->allowMutations()};
	}
	void prime() { key_ = stateKey(); }
	DynamicConfiguratorProvider* provider_;

private:
	QVariantList key_;
};

class ProviderTreePreviews final : public ProviderFacet<TreePreviews> {
public:
	explicit ProviderTreePreviews(DynamicConfiguratorProvider* provider) : ProviderFacet(provider) { prime(); }
	bool supported() const override { return provider_->previewsSupported(); }
	int interval() const override { return provider_->previewIntervalMs(); }
	void setInterval(int milliseconds) override { provider_->setPreviewIntervalMs(milliseconds); }
	void readNow() override { provider_->readPreviewsNow(); }
	bool setDemand(QObject* view, const QVariantList& indexes) override
	{
		return provider_->setPreviewDemand(view, indexes);
	}
	void clearDemand(QObject* view) override { provider_->clearPreviewDemand(view); }

protected:
	QVariantList stateKey() const override
	{
		return ProviderFacet::stateKey() << provider_->previewsSupported() << provider_->previewIntervalMs();
	}
};

class ProviderDeviceTree final : public ProviderFacet<DeviceTree> {
public:
	explicit ProviderDeviceTree(DynamicConfiguratorProvider* provider)
	    : ProviderFacet(provider), previews_(new ProviderTreePreviews(provider)),
	      model_(qobject_cast<EndpointModel*>(provider->endpoints()))
	{
		connect(provider, &DynamicConfiguratorProvider::revealGroupRequested, this, &DeviceTree::revealGroupRequested);
		// The model's own descriptions moved: the Type column's width, the
		// totals, the descriptor the IDs are for.
		if (model_) {
			connect(model_, &EndpointModel::widestFieldTypeChanged, this, &DeviceTree::changed);
			connect(model_, &EndpointModel::totalsChanged, this, &DeviceTree::changed);
			connect(model_, &EndpointModel::fingerprintChanged, this, &DeviceTree::changed);
		}
		prime();
	}
	QAbstractItemModel* endpoints() const override { return provider_->endpoints(); }
	QModelIndex selectedEndpointIndex() const override { return provider_->selectedEndpointIndex(); }
	TreePreviews* previews() const override { return previews_; }
	QString widestFieldType() const override { return model_ ? model_->widestFieldType() : QString{}; }
	QString widestShortFieldType() const override { return model_ ? model_->widestShortFieldType() : QString{}; }
	int fieldTotal() const override { return model_ ? model_->fieldTotal() : -1; }
	int commandTotal() const override { return model_ ? model_->commandTotal() : -1; }
	int serviceTotal() const override { return model_ ? model_->serviceTotal() : -1; }
	int deepestGroup() const override { return model_ ? model_->deepestGroup() : -2; }
	QString fingerprint() const override { return model_ ? model_->fingerprint() : QString{}; }
	bool selectEndpoint(const QModelIndex& index) override { return provider_->selectEndpoint(index); }
	void revealGroup(const QString& path) override { provider_->revealGroup(path); }
	QString pathOf(const QModelIndex& index) const override { return model_ ? model_->pathOf(index) : QString{}; }
	bool isGroup(const QModelIndex& index) const override { return model_ && model_->isGroup(index); }
	QModelIndex indexOfPath(const QString& names) override { return model_ ? model_->indexOfPath(names) : QModelIndex{}; }
	QModelIndex indexOfGroupPath(const QString& path) override
	{
		return model_ ? model_->indexOfGroupPath(path) : QModelIndex{};
	}
	QVariantMap endpoint(const QModelIndex& index) const override
	{
		return model_ ? model_->endpoint(index) : QVariantMap{};
	}
	QString requestHex(const QModelIndex& index) const override
	{
		return model_ ? model_->requestHex(index) : QString{};
	}

protected:
	QVariantList stateKey() const override
	{
		return ProviderFacet::stateKey() << QVariant::fromValue(provider_->selectedEndpointIndex());
	}

private:
	TreePreviews* previews_;
	EndpointModel* model_;
};

// "plot" is the Plot its traces are of: the provider's own, or another of those
// on its readings (forPlot). Those traces are their host's; once gone, nothing
// is taken for them, and never by the provider's own Plot in their place.
class ProviderTreeDrops final : public ProviderFacet<TreeDrops> {
public:
	ProviderTreeDrops(DynamicConfiguratorProvider* provider, WatchTraces* plot) : ProviderFacet(provider), plot_(plot)
	{
		prime();
	}
	QVariantMap plan(const QVariantList& items, const QString& target) const override
	{
		return plot_ ? provider_->dropPlan(items, target, plot_) : gone();
	}
	QVariantMap drop(const QVariantList& items, const QString& target) override
	{
		return plot_ ? provider_->dropOn(items, target, plot_) : gone();
	}
	TreeDrops* forPlot(WatchTraces* traces) override { return provider_->dropsOf(traces); }

private:
	static QVariantMap gone()
	{
		return {{QStringLiteral("status"), QStringLiteral("empty")}, {QStringLiteral("count"), 0},
		        {QStringLiteral("refusal"), QString{}}, {QStringLiteral("message"), QString{}}};
	}
	QPointer<WatchTraces> plot_;
};

class ProviderValueDeclarations final : public ProviderFacet<ValueDeclarations> {
public:
	explicit ProviderValueDeclarations(DynamicConfiguratorProvider* provider) : ProviderFacet(provider) { prime(); }
	QVariantMap properties(const QString& path) const override { return provider_->valueProperties(path); }
};

// ---- Details (UX-4c) ---------------------------------------------------------
// Each member forwards to the provider's method of the same meaning. The
// provider's stateChanged() is one notification for everything the selection
// shows, so these three pass every one of them on (their stateKey() never
// repeats) and the finished-signals as they come.

template <class Facet>
class ProviderDetailsFacet : public ProviderFacet<Facet> {
public:
	using ProviderFacet<Facet>::ProviderFacet;

protected:
	QVariantList stateKey() const override { return {++tick_}; }

private:
	mutable quint64 tick_ = 0;
};

class ProviderFieldActions final : public ProviderDetailsFacet<FieldActions> {
public:
	explicit ProviderFieldActions(DynamicConfiguratorProvider* provider) : ProviderDetailsFacet(provider)
	{
		connect(provider, &DynamicConfiguratorProvider::applyFinished, this, &FieldActions::applyFinished);
		prime();
	}
	bool canRefresh() const override { return provider_->canRefresh(); }
	bool canApply() const override { return provider_->canApply(); }
	bool reading() const override { return provider_->reading(); }
	bool selectionRequiresDiscard() const override { return provider_->selectionRequiresDiscard(); }
	QString outcomeText() const override { return provider_->writeOutcome(); }
	bool outcomeNeedsAttention() const override { return provider_->writeOutcomeNeedsAttention(); }
	bool refresh() override { return provider_->refresh(); }
	bool apply() override { return provider_->apply(); }
	bool beginEdit() override { return provider_->beginEdit(); }
	void cancelEdit() override { provider_->cancelEdit(); }
};

class ProviderCallActions final : public ProviderDetailsFacet<CallActions> {
public:
	explicit ProviderCallActions(DynamicConfiguratorProvider* provider) : ProviderDetailsFacet(provider)
	{
		connect(provider, &DynamicConfiguratorProvider::commandFinished, this, &CallActions::commandFinished);
		connect(provider, &DynamicConfiguratorProvider::serviceFinished, this, &CallActions::serviceFinished);
		prime();
	}
	bool canExecute() const override { return provider_->canExecute(); }
	bool canCallService() const override { return provider_->canCallService(); }
	QString commandOutcomeText() const override { return provider_->commandOutcome(); }
	QString serviceOutcomeText() const override { return provider_->serviceOutcome(); }
	bool commandOutcomeNeedsAttention() const override { return provider_->commandOutcomeNeedsAttention(); }
	bool serviceOutcomeNeedsAttention() const override { return provider_->serviceOutcomeNeedsAttention(); }
	bool executeCommand() override { return provider_->executeCommand(); }
	bool callService() override { return provider_->callService(); }
	QString repeatWords() const override { return provider_->callRepeatWords(); }
	QVariantMap question() const override { return provider_->callQuestion(); }
};

class ProviderEndpointDetails final : public ProviderDetailsFacet<EndpointDetails> {
public:
	explicit ProviderEndpointDetails(DynamicConfiguratorProvider* provider)
	    : ProviderDetailsFacet(provider), fields_(new ProviderFieldActions(provider)),
	      calls_(new ProviderCallActions(provider))
	{
		connect(provider, &DynamicConfiguratorProvider::readFinished, this, &EndpointDetails::readFinished);
		connect(provider, &DynamicConfiguratorProvider::detailsClosing, this, &EndpointDetails::closing);
		connect(provider, &DynamicConfiguratorProvider::detailsOvertaken, this, &EndpointDetails::overtaken);
		prime();
	}
	QString selection() const override { return provider_->selection(); }
	bool retained() const override { return provider_->detailsRetained(); }
	QAbstractItemModel* values() const override { return provider_->values(); }
	QAbstractItemModel* responses() const override { return provider_->responses(); }
	bool commandSelected() const override { return provider_->commandSelected(); }
	bool serviceSelected() const override { return provider_->serviceSelected(); }
	QVariantMap selectionInfo() const override { return provider_->selectionInfo(); }
	QAbstractItemModel* definitions() const override { return provider_->definitions(); }
	QModelIndex definitionRootIndex() const override { return provider_->definitionRootIndex(); }
	QString serviceResponseEndpoint() const override { return provider_->serviceResponseEndpoint(); }
	bool editing() const override { return provider_->editing(); }
	bool canEdit() const override { return provider_->canEdit(); }
	QVariantMap status() const override { return provider_->detailsStatus(); }
	FieldActions* fieldActions() const override { return fields_; }
	CallActions* calls() const override { return calls_; }
	bool setScalarText(const QModelIndex& index, const QString& text) override
	{
		return provider_->setScalarText(index, text);
	}
	QVariantMap defaultsUnder(const QString& row) const override { return provider_->defaultsUnder(row); }
	int resetDefaultsUnder(const QString& row) override { return provider_->resetDefaultsUnder(row); }
	int takeBackDefaults() override { return provider_->takeBackDefaults(); }
	bool useTyped() override { return provider_->useTyped(); }
	bool dropTyped() override { return provider_->dropTyped(); }
	void stayOpen(const QString& row, const QString& text) override { provider_->stayOpen(row, text); }
	bool takeBackText(const QModelIndex& index, const QString& text) override { return provider_->takeBackText(index, text); }
	bool rereads() const override { return provider_->rereads(); }
	QString path(const QString& row) const override { return provider_->detailsPath(row); }
	QVariantMap replyProperties(const QString& row) const override { return provider_->replyProperties(row); }

private:
	FieldActions* fields_;
	CallActions* calls_;
};

// ---- UX-4d: the Watchlist's facets ----
// Kept in a block of their own: the Details facets (UX-4c) add theirs beside it.

class ProviderWatchFormats final : public ProviderFacet<WatchFormats> {
public:
	explicit ProviderWatchFormats(DynamicConfiguratorProvider* provider) : ProviderFacet(provider) { prime(); }
	QString format() const override { return provider_->watchFormat(); }
	int ownCount() const override { return provider_->watchOwnFormatCount(); }
	bool choose(const QString& format) override { return provider_->chooseWatchFormat(format); }
	bool setRowFormat(const QVariantList& rows, const QString& format) override
	{
		return provider_->setWatchRowFormat(rows, format);
	}
	QVariantMap reset() override { return provider_->resetWatchFormats(); }
	bool differ() const override { return provider_->watchFormatsDiffer(); }

protected:
	QVariantList stateKey() const override
	{
		return ProviderFacet::stateKey() << provider_->watchFormat() << provider_->watchOwnFormatCount();
	}
};

class ProviderWatchLimits final : public ProviderFacet<WatchLimits> {
public:
	explicit ProviderWatchLimits(DynamicConfiguratorProvider* provider) : ProviderFacet(provider) { prime(); }
	QVariantMap limits() const override { return provider_->watchLimits(); }
	QStringList rangeBeyond() const override { return provider_->watchRangeBeyond(); }
	QVariantMap setLimits(const QVariantList& rows, const QVariant& low, const QVariant& high) override
	{
		return provider_->setWatchLimits(rows, low, high);
	}
	QStringList defaultLines(const QVariantList& rows) const override { return provider_->watchDefaultLines(rows); }
	QString defaultsRefusal(const QVariantList& rows) const override { return provider_->watchDefaultsRefusal(rows); }

protected:
	QVariantList stateKey() const override
	{
		return ProviderFacet::stateKey() << provider_->watchLimits() << provider_->watchRangeBeyond();
	}
};

class ProviderWatchSets final : public ProviderFacet<WatchSets> {
public:
	explicit ProviderWatchSets(DynamicConfiguratorProvider* provider) : ProviderFacet(provider) { prime(); }
	QVariantMap set() const override { return provider_->watchSet(); }
	QString name() const override { return provider_->watchSetName(); }
	QVariantMap save(const QUrl& file, const QVariantList& rows) override { return provider_->saveWatchSet(file, rows); }
	QVariantMap load(const QUrl& file) override { return provider_->loadWatchSet(file); }
	void clear() override { provider_->clearWatchSet(); }
	QVariantMap entry(int row) const override { return provider_->watchSetEntry(row); }
	QStringList missing() const override { return provider_->watchSetMissing(); }
	QString savedRefusal(const QVariantList& rows) const override { return provider_->watchSetRefusal(rows); }

protected:
	QVariantList stateKey() const override
	{
		return ProviderFacet::stateKey() << provider_->watchSet() << provider_->watchSetName();
	}
};

class ProviderWatchValues final : public ProviderFacet<WatchValues> {
public:
	explicit ProviderWatchValues(DynamicConfiguratorProvider* provider)
	    : ProviderFacet(provider), formats_(new ProviderWatchFormats(provider)),
	      limits_(new ProviderWatchLimits(provider)), sets_(new ProviderWatchSets(provider))
	{
		connect(provider, &DynamicConfiguratorProvider::watchWriteFinished, this, &WatchValues::writeFinished);
		prime();
	}
	QAbstractItemModel* rows() const override { return provider_->watchlist(); }
	QObject* shown() const override { return provider_->watchRows(); }
	bool active() const override { return provider_->watchActive(); }
	int interval() const override { return provider_->watchIntervalMs(); }
	void setInterval(int milliseconds) override { provider_->setWatchIntervalMs(milliseconds); }
	void start() override { provider_->startWatch(); }
	void stop() override { provider_->stopWatch(); }
	int count() const override { return provider_->watchCount(); }
	int limit() const override { return provider_->watchLimit(); }
	bool readable() const override { return provider_->watchReadable(); }
	bool pending() const override { return provider_->watchPending(); }
	QString status() const override { return provider_->watchStatus(); }
	QVariantMap pace() const override { return provider_->watchPace(); }
	int intervalMinimum() const override { return provider_->watchIntervalMinimumMs(); }
	bool individual() const override { return provider_->watchIndividual(); }
	void setIndividual(bool individual) override { provider_->setWatchIndividual(individual); }
	bool requiresExplicitIndividual() const override { return provider_->watchRequiresExplicitIndividual(); }
	bool readManySupported() const override { return provider_->watchReadManySupported(); }
	bool pushAllowed() const override { return provider_->watchPushAllowed(); }
	void setPushAllowed(bool allowed) override { provider_->setWatchPushAllowed(allowed); }
	bool pushOffered() const override { return provider_->watchPushOffered(); }
	bool changesWhilePolling() const override { return provider_->watchChangesWhilePolling(); }
	int revision() const override { return provider_->watchRevision(); }
	void refresh() override { provider_->refreshWatch(); }
	bool canAdd() const override { return provider_->canAddWatch(); }
	bool addSelection() override { return provider_->addWatch(); }
	bool canAddPaths() const override { return true; }
	bool treeBoxes() const override { return true; }
	QVariantMap checkPath(const QString& text) const override { return provider_->checkWatchPath(text); }
	QVariantMap addPaths(const QStringList& lines) override { return provider_->addWatchPaths(lines); }
	QVariantMap removeRows(const QVariantList& rows) override { return provider_->removeWatchRows(rows); }
	void clear() override { provider_->clearWatch(); }
	QStringList paths() const override { return provider_->watchPaths(); }
	int rowOf(const QString& path) const override { return provider_->watchRowOf(path); }
	bool canWrite() const override { return provider_->canWriteWatch(); }
	bool writing() const override { return provider_->watchWriting() || provider_->watchWriteKind() == QLatin1String("writing"); }
	// The provider's kind, a word, as the Outcome it is: "writing" and "" are
	// None (a write on its way is `writing`), "refused" Refused.
	states::Outcome writeOutcome() const override
	{
		const QString kind = provider_->watchWriteKind();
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
	QString writeOutcomeText() const override { return provider_->watchWriteOutcome(); }
	double writeOutcomeAt() const override { return provider_->watchWriteAt(); }
	bool write(int row, const QString& text) override { return provider_->writeWatch(row, text); }
	bool hold(int row, const QString& text, const QString& reason) override
	{
		return provider_->holdWatchText(row, text, reason);
	}
	bool dropHeld(int row) override { return provider_->dropWatchHeld(row); }
	QVariantMap editPreview(int row, const QString& text) const override { return provider_->watchEditPreview(row, text); }
	QString editStep(int row, const QString& text, int direction) const override
	{
		return provider_->watchEditStep(row, text, direction);
	}
	QString rangeRefusal(int row, const QString& text) const override { return provider_->watchRangeRefusal(row, text); }
	int treeState(const QModelIndex& index) const override { return provider_->watchState(index); }
	QString treeRefusal(const QModelIndex& index) const override { return provider_->watchRefusal(index); }
	QVariantMap treeTally(const QModelIndex& index) const override { return provider_->watchTally(index); }
	bool treeCandidate(const QModelIndex& index) const override { return provider_->watchCandidate(index); }
	QVariantMap setTreeWatched(const QVariantList& indexes, bool watched) override
	{
		return provider_->setWatchMany(indexes, watched);
	}
	QVariantMap addTreeRows(const QVariantList& indexes) override { return provider_->addWatchMany(indexes); }
	WatchFormats* formats() const override { return formats_; }
	WatchLimits* limits() const override { return limits_; }
	WatchSets* sets() const override { return sets_; }
	// The "+" row completes from the provider's own tree.
	[[nodiscard]] QVector<Endpoint> completionEndpoints() const override { return provider_->completionEndpoints(); }
	[[nodiscard]] QVector<Member> completionMembers(const QString& typed, int limit) const override
	{
		return provider_->completionMembers(typed, limit);
	}
	[[nodiscard]] Note completionNote(int target, const QString& path, int category) const override
	{
		return provider_->completionNote(target, path, category);
	}
	[[nodiscard]] QVariantMap completionCheck(int target, const QString& text) const override
	{
		return provider_->completionCheck(target, text);
	}

protected:
	// The provider's stateChanged() is the one notification for all of this and
	// the panel reads nearly every member, so each one is passed on: a counter
	// that always differs.
	QVariantList stateKey() const override { return {++serial_}; }

private:
	WatchFormats* formats_;
	WatchLimits* limits_;
	WatchSets* sets_;
	mutable quint64 serial_ = 0;
};

// ---- UX-4e: the Plot and the Batch ----

// The feed of one Plot: the provider's own, or another of those on its readings
// (forPlot), whose traces are its host's. It also lists the paths typed in that
// Plot's "+ Value", with what is on that Plot.
class ProviderPlotFeed final : public ProviderFacet<PlotFeed>, public PathCompletionSource {
	Q_OBJECT
	Q_INTERFACES(telemetry::ux::PathCompletionSource)
public:
	ProviderPlotFeed(DynamicConfiguratorProvider* provider, WatchTraces* plot)
	    : ProviderFacet(provider), plot_(plot), own_(plot == provider->watchTraces())
	{
		if (!own_)
			connect(plot, &WatchTraces::historyChanged, this, &PlotFeed::changed);
		prime();
	}
	WatchTraces* traces() const override { return plot_; }
	bool canAdd() const override { return !plot_.isNull(); }
	QVariantMap checkPath(const QString& text) const override
	{
		return plot_ ? provider_->checkPlotPath(text, plot_) : refused();
	}
	QVariantMap addPaths(const QStringList& lines) override
	{
		return plot_ ? provider_->plotPaths(lines, plot_) : refused();
	}
	PlotFeed* forPlot(WatchTraces* traces) override { return provider_->feedOf(traces); }
	UndoHistory* history() const override { return own_ || !plot_ ? provider_->history() : plot_->history(); }

	[[nodiscard]] QVector<Endpoint> completionEndpoints() const override { return provider_->completionEndpoints(); }
	[[nodiscard]] QVector<Member> completionMembers(const QString& typed, int limit) const override
	{
		return provider_->completionMembers(typed, limit);
	}
	[[nodiscard]] Note completionNote(int target, const QString& path, int category) const override
	{
		return plot_ ? provider_->completionNote(target, path, category, plot_) : Note{};
	}
	[[nodiscard]] QVariantMap completionCheck(int target, const QString& text) const override
	{
		return plot_ ? provider_->completionCheck(target, text, plot_) : refused();
	}

protected:
	// Another Plot's "+ Value" hears of the device through this feed alone, as the
	// first one's does through the provider: each change is passed on.
	QVariantList stateKey() const override
	{
		return own_ ? ProviderFacet::stateKey() : QVariantList{++serial_};
	}

private:
	QPointer<WatchTraces> plot_;
	bool own_;
	mutable quint64 serial_ = 0;
};

// The Batch: the provider's stateChanged() is every change of the list, the
// selection and the run, and the panel reads the Batch again at each, so this
// adapter passes every one on - as the panel heard it from the provider.
class ProviderBatchList final : public BatchList {
public:
	explicit ProviderBatchList(DynamicConfiguratorProvider* provider) : BatchList(provider), provider_(provider)
	{
		connect(provider, &DynamicConfiguratorProvider::stateChanged, this, &BatchList::changed);
		connect(provider, &DynamicConfiguratorProvider::historyChanged, this, &BatchList::changed);
		connect(provider, &DynamicConfiguratorProvider::batchFinished, this, &BatchList::finished);
	}
	bool connected() const override { return provider_->connected(); }
	bool busy() const override { return provider_->busy(); }
	bool allowMutations() const override { return provider_->allowMutations(); }
	void setAllowMutations(bool allowed) override { provider_->setAllowMutations(allowed); }
	UndoHistory* history() const override { return provider_->history(); }
	QAbstractItemModel* items() const override { return provider_->batchItems(); }
	int count() const override { return provider_->batchCount(); }
	int selection() const override { return provider_->batchSelection(); }
	bool pending() const override { return provider_->batchPending(); }
	bool canExecute() const override { return provider_->canExecuteBatch(); }
	EndpointDetails* item() const override { return qobject_cast<EndpointDetails*>(provider_->batchItem()); }
	bool supported() const override { return provider_->batchSupported(); }
	QString status() const override { return provider_->batchStatus(); }
	bool attention() const override { return provider_->batchAttention(); }
	QVariantMap kinds() const override { return provider_->batchKinds(); }
	QVariantMap limits() const override { return provider_->batchLimits(); }
	QVariantList transfers() const override { return provider_->batchTransfers(); }
	int resumeFrom() const override { return provider_->batchResumeFrom(); }
	bool canAdd() const override { return true; }
	bool select(int row) override { return provider_->selectBatch(row); }
	bool execute() override { return provider_->executeBatch(); }
	bool canExecuteFrom(int row) const override { return provider_->canExecuteBatchFrom(row); }
	bool executeFrom(int row) override { return provider_->executeBatchFrom(row); }
	QString repeatWords(int row) const override { return provider_->batchRepeatWords(row); }
	QVariantMap question(int row) const override { return provider_->batchQuestion(row); }
	bool remove(int row) override { return provider_->removeBatch(row); }
	bool move(int row, int delta) override { return provider_->moveBatch(row, delta); }
	bool moveTo(int row, int to) override { return provider_->moveBatchTo(row, to); }
	bool clear() override { return provider_->clearBatch(); }
	QVariantMap duplicate(int row) override { return provider_->duplicateBatch(row); }
	QVariantMap checkDuplicate(int row) const override { return provider_->checkDuplicateBatch(row); }
	QVariantMap checkPath(const QString& text) const override { return provider_->checkBatchPath(text); }
	QVariantMap addPaths(const QStringList& lines) override { return provider_->addBatchPaths(lines); }
	int itemCount(const QStringList& lines) const override { return provider_->batchItemCount(lines); }
	QVariantMap removeItems(const QVariantList& uids, const QString& words) override
	{
		return provider_->removeBatchItems(uids, words);
	}
	QStringList lines() const override { return provider_->batchLines(); }

private:
	DynamicConfiguratorProvider* provider_;
};

} // namespace telemetry::ux
#endif
