// A Device tree facet over a model of the host's own, for a consumer that has
// only the installed headers (UX-4b): endpoints and nothing else - every other
// member is the facet's default. Creatable from QML for the check. MIT.
#ifndef TELEMETRY_UX_PACKAGE_TREE_FAKE_HPP
#define TELEMETRY_UX_PACKAGE_TREE_FAKE_HPP
#pragma once
#include <Telemetry/UX/DeviceTree.hpp>
#include <QtQml/qqml.h>

class TreeFake : public telemetry::ux::DeviceTree {
	Q_OBJECT
	Q_PROPERTY(QAbstractItemModel* model READ endpoints WRITE setModel NOTIFY changed)
public:
	explicit TreeFake(QObject* parent = nullptr) : DeviceTree(parent) {}
	QAbstractItemModel* endpoints() const override { return model_; }
	void setModel(QAbstractItemModel* model)
	{
		model_ = model;
		Q_EMIT changed();
	}
	static void registerQml() { qmlRegisterType<TreeFake>("Telemetry.Fakes", 1, 0, "FakeDeviceTree"); }

private:
	QAbstractItemModel* model_ = nullptr;
};
#endif
