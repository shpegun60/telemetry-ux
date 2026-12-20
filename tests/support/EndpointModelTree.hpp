// A Device tree facet over a real EndpointModel and nothing else (UX-4b): the
// model answers its own descriptions (widest type, totals, paths, IDs), the
// facet keeps the selection the way a provider does - it refuses a row that is
// no endpoint, counts what it took and finds its row again after a reset by
// the endpoint's category and ID. For the checks that drive the Device tree
// over a real model without a provider. MIT.
#ifndef TELEMETRY_TESTS_ENDPOINT_MODEL_TREE_HPP
#define TELEMETRY_TESTS_ENDPOINT_MODEL_TREE_HPP
#pragma once
#include <Telemetry/UX/DeviceTree.hpp>
#include <Telemetry/UX/DynamicModels.hpp>
#include <QtCore/QPersistentModelIndex>
#include <QtCore/QTimer>

namespace telemetry::ux::fakes {

class EndpointModelTree final : public DeviceTree {
	Q_OBJECT
public:
	explicit EndpointModelTree(EndpointModel* model, QObject* parent = nullptr) : DeviceTree(parent), model_(model)
	{
		connect(model_, &QAbstractItemModel::modelReset, this, [this] {
			QTimer::singleShot(0, this, [this] {
				selection_ = model_->endpointIndex(category_, id_);
				Q_EMIT changed();
			});
		});
		connect(model_, &EndpointModel::widestFieldTypeChanged, this, &DeviceTree::changed);
		connect(model_, &EndpointModel::totalsChanged, this, &DeviceTree::changed);
		connect(model_, &EndpointModel::fingerprintChanged, this, &DeviceTree::changed);
	}
	QAbstractItemModel* endpoints() const override { return model_; }
	QModelIndex selectedEndpointIndex() const override { return selection_; }
	TreePreviews* previews() const override { return previews_; }
	void setPreviews(TreePreviews* previews) { previews_ = previews; }
	bool selectEndpoint(const QModelIndex& index) override
	{
		const auto endpoint = model_->endpoint(index);
		if (endpoint.isEmpty())
			return false;
		category_ = endpoint.value(QStringLiteral("category")).toInt();
		id_ = endpoint.value(QStringLiteral("id")).toUInt();
		selection_ = index;
		++selections_;
		Q_EMIT changed();
		return true;
	}
	int selections() const { return selections_; }
	QString widestFieldType() const override { return model_->widestFieldType(); }
	QString widestShortFieldType() const override { return model_->widestShortFieldType(); }
	int fieldTotal() const override { return model_->fieldTotal(); }
	int commandTotal() const override { return model_->commandTotal(); }
	int serviceTotal() const override { return model_->serviceTotal(); }
	int deepestGroup() const override { return model_->deepestGroup(); }
	QString fingerprint() const override { return model_->fingerprint(); }
	QString pathOf(const QModelIndex& index) const override { return model_->pathOf(index); }
	bool isGroup(const QModelIndex& index) const override { return model_->isGroup(index); }
	QModelIndex indexOfPath(const QString& names) override { return model_->indexOfPath(names); }
	QModelIndex indexOfGroupPath(const QString& path) override { return model_->indexOfGroupPath(path); }
	QVariantMap endpoint(const QModelIndex& index) const override { return model_->endpoint(index); }
	QString requestHex(const QModelIndex& index) const override { return model_->requestHex(index); }

private:
	EndpointModel* model_;
	TreePreviews* previews_ = nullptr;
	QPersistentModelIndex selection_;
	int category_ = 0, selections_ = 0;
	quint32 id_ = 0;
};

} // namespace telemetry::ux::fakes
#endif
