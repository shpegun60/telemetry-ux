// The Device tree's source (UX-4b; doc/AC1H_API_DESIGN.md of the client,
// section 3): the endpoints as a tree model, the selection, and what the tree
// needs to know about the model that a plain QAbstractItemModel cannot say.
// EndpointTreePanel and Details read the device through this facet alone; a
// backend of anyone's own (no provider, session or protocol) derives from it
// and hands the panel `tree: myTree`. MIT.
//
// THE CONTRACT OF `endpoints`
//
// `endpoints` is any QAbstractItemModel: one column, rows nested to any depth
// (a group holds groups and Fields, a Field may hold its members and
// elements), rows that may come in batches through canFetchMore/fetchMore.
// The tree makes no assumption about the class. It reads rows through roles
// found by their names (roleNames()), so a QStandardItemModel with
// setItemRoleNames, a QML ListModel or a class of your own all serve. A role a
// model does not name reads as its default below, the row then looks like a
// plain row; the tree never fails for a missing optional role.
//
// Required roles (the row's delegate declares them required):
//   name        QString  the row's label; a group's, a Field's, a value's.
//   detail      QString  a second label; may be empty.
//   isEndpoint  bool     true for a Field, Command or Service; false for a
//                        group. (A value inside a Field is a row of the Field
//                        with previewChild true and isEndpoint false.)
//
// Optional roles, with the default a missing one takes:
//   path             QString  the row's path in the one grammar ("device/Config.Gain",
//                             "data/Samples[3]"; a group's "metrology/harmonics",
//                             segments escaped with "\"). Default: the names from
//                             the root joined with "/" (pathOf()).
//   kind             QString  the row's glyph: "group", "struct", "array", "value",
//                             "command" or "service". Default: worked out from
//                             isEndpoint, previewChild, category and typeText.
//   category         int      1 Field, 2 Command, 3 Service. Default 0 (a group).
//   previewChild     bool     a value inside a Field (a member or an element).
//   readable, writable bool   the Field's access; "r", "w" marks and the
//                             watch rules. Default: no mark.
//   typeText         QString  the Type column ("f32", "struct (3)", "f32[256]").
//   typeSpoken       QString  the same for a screen reader; default: from typeText.
//   typeNames        QString  an enum's names for the tooltip ("Off, Low, High").
//   typeName         QString  the named type ("adc::Config"), what find matches.
//   accessText       QString  "rw", "r-"; default: from readable and writable.
//   unit             QString  the Value column's unit.
//   limitsHint       QString  the range line for the tooltip; rangeBeyond (int,
//                             0 inside the range or none, else beyond it) and
//                             rangeWords (QString) say where the preview value
//                             falls against it.
//   idText, idWire   QString  an endpoint's ID ("1:0", "0x00010000"); columnId
//                             (QString) is what the ID column shows.
//   fieldCount, commandCount, serviceCount, groupCount (int) on a group: what is
//                             under it, for its words ("7 Fields · 1 Command").
//                             Default: `count` (int) counted by category.
//   previewEligible, previewAggregate (bool), previewValue, previewState,
//   previewReason (QString), previewAgeMs (int, -1 unknown): the values the rows
//                             show while TreePreviews is on; absent = none.
//
// The model's own signals are the standard ones: modelAboutToBeReset/modelReset
// when the tree is replaced (a reconnect), rowsInserted and rowsRemoved, and
// dataChanged for roles that change (previews). The tree forgets its watch marks
// and previews at every structural change and reads the rows again.
//
// WHAT A PLAIN MODEL CANNOT SAY: members of this class that take an index of
// `endpoints`. They have defaults computed from the roles above, so a plain
// model needs none of them; a backend that knows better (the Dynamic
// provider's model, which answers from its descriptor) overrides. The choice
// of putting these here and not on the model: a model of yours stays a plain
// model - a QStandardItemModel, a proxy, a ListModel - and a one-class
// DeviceTree beside it carries the rest; the alternative, an abstract model
// class every backend must derive from, would rule those out.
//   pathOf(index), isGroup(index), indexOfPath(names), indexOfGroupPath(path),
//   endpoint(index), requestHex(index) and the properties widestFieldType,
//   widestShortFieldType, fieldTotal, commandTotal, serviceTotal, deepestGroup,
//   fingerprint.
#ifndef TELEMETRY_UX_DEVICE_TREE_HPP
#define TELEMETRY_UX_DEVICE_TREE_HPP
#pragma once
#include <Telemetry/UX/PanelFacet.hpp>
#include <Telemetry/UX/TreePreviews.hpp>
#include <QtCore/QAbstractItemModel>
#include <QtCore/QModelIndex>
#include <QtCore/QString>
#include <QtCore/QVariantMap>

namespace telemetry::ux {

class DeviceTree : public PanelFacet {
	Q_OBJECT
	QML_ELEMENT
	QML_UNCREATABLE("A backend provides it.")
	// The endpoints as a tree; the contract is in this file's header.
	Q_PROPERTY(QAbstractItemModel* endpoints READ endpoints NOTIFY changed)
	// The row the backend has selected (an index of `endpoints`), or invalid.
	// The tree shows it as current and never sets it itself: a click asks
	// selectEndpoint() and the backend may refuse.
	Q_PROPERTY(QModelIndex selectedEndpointIndex READ selectedEndpointIndex NOTIFY changed)
	// Values in the rows; null where the backend offers none.
	Q_PROPERTY(telemetry::ux::TreePreviews* previews READ previews CONSTANT)
	// The longest type of a Field ("struct (3)", "f32[256]"): the Type column is
	// as wide as it. Empty: the tree measures the types its rows show.
	Q_PROPERTY(QString widestFieldType READ widestFieldType NOTIFY changed)
	// The same with every scope cut to "…::"; default: widestFieldType.
	Q_PROPERTY(QString widestShortFieldType READ widestShortFieldType NOTIFY changed)
	// The device's Fields, Commands and Services, for the kinds filter's menu;
	// -1: not known, the menu says no number.
	Q_PROPERTY(int fieldTotal READ fieldTotal NOTIFY changed)
	Q_PROPERTY(int commandTotal READ commandTotal NOTIFY changed)
	Q_PROPERTY(int serviceTotal READ serviceTotal NOTIFY changed)
	// How deep the deepest group lies, the top level 0, -1 for a tree with no
	// groups; -2 (the default): not known, the tree measures it from the rows.
	Q_PROPERTY(int deepestGroup READ deepestGroup NOTIFY changed)
	// What the IDs are for ("0x3F2A..."); they change when the model does.
	Q_PROPERTY(QString fingerprint READ fingerprint NOTIFY changed)
public:
	explicit DeviceTree(QObject* parent = nullptr) : PanelFacet(parent) {}

	virtual QAbstractItemModel* endpoints() const = 0;
	virtual QModelIndex selectedEndpointIndex() const { return {}; }
	virtual TreePreviews* previews() const { return nullptr; }
	virtual QString widestFieldType() const { return {}; }
	virtual QString widestShortFieldType() const { return widestFieldType(); }
	virtual int fieldTotal() const { return -1; }
	virtual int commandTotal() const { return -1; }
	virtual int serviceTotal() const { return -1; }
	virtual int deepestGroup() const { return -2; }
	virtual QString fingerprint() const { return {}; }

	// Asks the backend to select the row (a click, Enter, a find step); true
	// when it did. The backend may refuse (busy, an edit to discard); the tree
	// then shows no change.
	Q_INVOKABLE virtual bool selectEndpoint(const QModelIndex& index)
	{
		Q_UNUSED(index)
		return false;
	}
	// Asks every tree on this backend to show a group and make it current:
	// its path in the one grammar. The default tells the trees through
	// revealGroupRequested(); no I/O.
	Q_INVOKABLE virtual void revealGroup(const QString& path)
	{
		if (!path.isEmpty())
			Q_EMIT revealGroupRequested(path);
	}

	// The row's path in the one grammar; the `path` role, else the names from
	// the root joined with "/".
	Q_INVOKABLE virtual QString pathOf(const QModelIndex& index) const;
	// Whether the row is a group: it has rows under it and is neither an
	// endpoint nor a value inside a Field.
	Q_INVOKABLE virtual bool isGroup(const QModelIndex& index) const;
	// The row at a path of names from the root joined with "/", rows fetched on
	// the way; invalid when there is none. What the tree keeps of its open
	// branches across a reset.
	Q_INVOKABLE virtual QModelIndex indexOfPath(const QString& names);
	// The group at a path in the one grammar (segments escaped with "\"), or
	// invalid: what a breadcrumb's segment reveals.
	Q_INVOKABLE virtual QModelIndex indexOfGroupPath(const QString& path);
	// An endpoint's {idText, idWire, category, readable, writable, fingerprint}
	// for its ID, copy-as-code and the code's verb; empty where there is none.
	Q_INVOKABLE virtual QVariantMap endpoint(const QModelIndex& index) const
	{
		Q_UNUSED(index)
		return {};
	}
	// The endpoint's request in hex for a client written by hand, or "".
	Q_INVOKABLE virtual QString requestHex(const QModelIndex& index) const
	{
		Q_UNUSED(index)
		return {};
	}

Q_SIGNALS:
	// Asked for by revealGroup().
	void revealGroupRequested(const QString& path);

protected:
	// The value of a role of the row by its name; invalid without one.
	QVariant roleValue(const QModelIndex& index, const char* role) const;

private:
	QModelIndex walk(const QStringList& names, bool groupOnly);
};

} // namespace telemetry::ux
#endif
