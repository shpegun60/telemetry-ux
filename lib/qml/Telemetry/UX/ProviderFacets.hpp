// The facets of DynamicConfiguratorProvider (UX-4b, UX-4c; doc/AC1H_API_DESIGN.md of the client, 3.5): small adapters, each
// member forwarding to the provider's method of the same meaning. No logic
// moves here. Internal to the provider's library; not installed. MIT.
#ifndef TELEMETRY_UX_PROVIDER_FACETS_HPP
#define TELEMETRY_UX_PROVIDER_FACETS_HPP
#pragma once
#include "DeviceTree.hpp"
#include "DynamicConfiguratorProvider.hpp"
#include "DynamicModels.hpp"
#include "EndpointDetails.hpp"
#include "TreeDrops.hpp"
#include "TreePreviews.hpp"
#include "ValueDeclarations.hpp"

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

class ProviderTreeDrops final : public ProviderFacet<TreeDrops> {
public:
	explicit ProviderTreeDrops(DynamicConfiguratorProvider* provider) : ProviderFacet(provider) { prime(); }
	QVariantMap plan(const QVariantList& items, const QString& target) const override
	{
		return provider_->dropPlan(items, target);
	}
	QVariantMap drop(const QVariantList& items, const QString& target) override
	{
		return provider_->dropOn(items, target);
	}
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
};

class ProviderEndpointDetails final : public ProviderDetailsFacet<EndpointDetails> {
public:
	explicit ProviderEndpointDetails(DynamicConfiguratorProvider* provider)
	    : ProviderDetailsFacet(provider), fields_(new ProviderFieldActions(provider)),
	      calls_(new ProviderCallActions(provider))
	{
		connect(provider, &DynamicConfiguratorProvider::readFinished, this, &EndpointDetails::readFinished);
		prime();
	}
	QString selection() const override { return provider_->selection(); }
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
	bool repliesDeclare() const override { return true; }
	FieldActions* fieldActions() const override { return fields_; }
	CallActions* calls() const override { return calls_; }
	bool setScalarText(const QModelIndex& index, const QString& text) override
	{
		return provider_->setScalarText(index, text);
	}
	QVariantMap defaultsUnder(const QString& row) const override { return provider_->defaultsUnder(row); }
	int resetDefaultsUnder(const QString& row) override { return provider_->resetDefaultsUnder(row); }
	QString path(const QString& row) const override { return provider_->detailsPath(row); }
	QVariantMap replyProperties(const QString& row) const override { return provider_->replyProperties(row); }

private:
	FieldActions* fields_;
	CallActions* calls_;
};

} // namespace telemetry::ux
#endif
