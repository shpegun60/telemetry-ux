// The panels' facets as DynamicConfiguratorProvider provides them (UX-4b and
// later; doc/AC1H_API_DESIGN.md of the client, 3.5): small adapters, each
// member forwarding to the provider's method of the same meaning. No logic
// moves here. Internal to the provider's library; not installed. MIT.
#ifndef TELEMETRY_UX_PROVIDER_FACETS_HPP
#define TELEMETRY_UX_PROVIDER_FACETS_HPP
#pragma once
#include "BatchList.hpp"
#include "DynamicConfiguratorProvider.hpp"
#include "PlotFeed.hpp"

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

// ---- UX-4e: the Plot and the Batch ----

class ProviderPlotFeed final : public ProviderFacet<PlotFeed> {
public:
	explicit ProviderPlotFeed(DynamicConfiguratorProvider* provider) : ProviderFacet(provider) { prime(); }
	WatchTraces* traces() const override { return qobject_cast<WatchTraces*>(provider_->watchTraces()); }
	bool canAdd() const override { return true; }
	QVariantMap checkPath(const QString& text) const override { return provider_->checkPlotPath(text); }
	QVariantMap addPaths(const QStringList& lines) override { return provider_->plotPaths(lines); }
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
	QObject* item() const override { return provider_->batchItem(); }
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
