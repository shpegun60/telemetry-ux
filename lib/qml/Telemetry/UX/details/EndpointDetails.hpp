// The selected endpoint as Details shows it (UX-4c; doc/AC1H_API_DESIGN.md of
// the client, section 3): its path, its values or request, a Service's
// response, the line of words about what it is, the status line. EndpointPanel
// (and FieldEditor, CommandPanel, ServicePanel, Configurator) read the
// selection through this facet alone; a backend of anyone's own (no provider,
// session or protocol) derives from it and hands the panel `details: mine`.
// The Batch's item pane (BatchItemDetails) is one such backend. MIT.
//
// What it offers beyond showing is two sub-facets, null when not offered:
// `fieldActions` (Read, Apply, how a write ended) and `calls` (Execute, Call,
// how they ended). A panel whose facet has neither is read-only and shows no
// Read, Cancel, Apply, Execute or Call; a backend that shows values it does
// not send (the Batch's item) is exactly that.
//
// THE CONTRACT OF THE MODELS THIS FACET HANDS OUT
//
// `values`, `responses` and `definitions` are any QAbstractItemModel: a tree
// with one column, rows nested to any depth, rows that may come in batches
// through canFetchMore()/fetchMore(). The panel reads rows through roles found
// by their names (roleNames()), so a QStandardItemModel with
// setItemRoleNames, a QML ListModel or a class of your own all serve. A role a
// model does not name reads as its default below; the panel never fails for a
// missing optional role or a missing optional method (it asks before it calls
// one, which is how a ListModel serves).
//
// Roles of `values` (a Field's value rows, a Command's arguments, a Service's
// request) and of `responses` (a Service's response); the delegate declares
// the first group required, so a model without one of them is an error:
//   name        QString  the row's label ("Gain", "phase[1]", "[0]").
//   detail      QString  its hint, for the tooltip; may be empty.
//   value       QString  the value as text ("1.5", "true", "8 children"; a
//                        value not read yet is shown as "-" by the panel).
//   isAggregate bool     the row has members or elements (a struct, an array).
//   childCount  int      how many rows are under it; loadedCount how many of
//                        them the model has made so far (fetchMore makes more).
//   editable    bool     (`values` only) the row takes text now; editorText
//                        (QString) is what the editor starts from. Required
//                        for `values`; `responses` rows are never editable.
// Optional roles of both, with the default a missing one takes:
//   path             QString  the row's path in the value tree ("Config.Gain",
//                             "phase[1].rms"); default "".
//   typeText         QString  the Type column ("f32", "struct (3)"); default
//                             "". `kind` (QString: "value", "struct", "array",
//                             "command", "service") is the glyph; default:
//                             worked out from isAggregate and the summary.
//   rounded          QString  value as it is drawn, with as many digits after the point as the
//                             device says; "" where that is value, which the tooltip has.
//                             summaryRounded (list): summaryParts so. Both may still change.
//   summaryKind      QString  "struct" or "array" for an aggregate; summaryParts
//                             (list) the words of a collapsed row; itemCount
//                             (int, -1 unknown) its elements.
//   unit, limitsHint, beyond (int, 0 inside the range), beyondWords,
//   defaultWords, defaultText, takes (the words for "enter ..."),
//   canonicalText, editorKind ("text", "choice", ...), editorChoices (list),
//   editorChoicesTruncated (bool): what the value cell shows and offers.
//   stale (bool), staleNote (QString): the row holds a value from before
//                             the last read; updated (bool): it just changed.
//   unsent (bool), unsentCount (int): the row holds an edit not sent yet.
//   note             QString  "Not applied - device holds 3".
//   deviceText       QString  (`values` only) what the device holds of it, as it was
//                             read last and as the editor takes it, also under a
//                             draft: said under an open cell once it has changed.
//                             May still change.
//   grid, gridCells, gridParent: a row drawn as a grid of cells (an array of
//                             scalars); default none.
// Roles of `definitions` (a Field's structure before it has been read, shown
// with "-" for the values): name, detail, isEndpoint (bool) required; typeText
// and kind optional as above.
//
// Methods the panel asks of `values` and `responses` when it finds them (QML
// reads them through the model object, so each must be Q_INVOKABLE or a
// property; none is required):
//   contentRoot()         the index of the row the tables start under: a
//                         section's heading for a Command's or Service's
//                         tables, the Field's root row otherwise. Default:
//                         the model's own root (an invalid index).
//   sectioned() -> bool   the model holds a section (arguments, request), so
//                         the table has a heading; default: the selection is a
//                         Command or a Service.
//   shape (property bool) the rows are the structure only, not read yet.
//   deepest (property int) how deep the deepest row lies, the top level 1;
//                         default: the panel measures what it has seen.
//   pathOf(index) -> QString, indexOfPath(path) -> QModelIndex   the folds the
//                         user left open are remembered by path across a read,
//                         and a value a refused cell could not give back while
//                         the provider was busy finds its row, on show or not.
//   isGrid(index) -> bool a row that never opens, its elements being cells.
//   limitsRefusal(index, text) -> QString, limitsStepped(index, text,
//                         direction) -> QString   the device's range for the
//                         cell, as words and as the value one step on.
//   stale, staleNote      as roles above, on the model as a whole.
//   signal refreshing()   the same Field is read again: its rows stay and take
//                         the new values in place.
// and, as every model, the standard signals: modelReset when the selection
// changes, rowsInserted/rowsRemoved while a read fills the table.
#ifndef TELEMETRY_UX_ENDPOINT_DETAILS_HPP
#define TELEMETRY_UX_ENDPOINT_DETAILS_HPP
#pragma once
#include <Telemetry/UX/CallActions.hpp>
#include <Telemetry/UX/FieldActions.hpp>
#include <Telemetry/UX/PanelFacet.hpp>
#include <QtCore/QAbstractItemModel>
#include <QtCore/QModelIndex>
#include <QtCore/QString>
#include <QtCore/QVariantMap>

namespace telemetry::ux {

class EndpointDetails : public PanelFacet {
	Q_OBJECT
	QML_ELEMENT
	QML_UNCREATABLE("A backend provides it.")
	// The selected endpoint's path in the one grammar ("device/Config.Gain");
	// empty with nothing selected, which is the panel's empty state.
	Q_PROPERTY(QString selection READ selection NOTIFY changed)
	// The tables, see THE CONTRACT above: a Field's value rows, a Command's
	// arguments or a Service's request (`values`), a Service's response
	// (`responses`).
	Q_PROPERTY(QAbstractItemModel* values READ values NOTIFY changed)
	Q_PROPERTY(QAbstractItemModel* responses READ responses NOTIFY changed)
	// What kind the selection is. Neither: a Field.
	Q_PROPERTY(bool commandSelected READ commandSelected NOTIFY changed)
	Q_PROPERTY(bool serviceSelected READ serviceSelected NOTIFY changed)
	// What line 2 is made of: {detail: "Service - (f32, f32) -> struct - 8-byte
	// request", typeText, wireBytes (int), responseTypeText, responseWireBytes,
	// readable, writable (bool), idText, fingerprint}. Every key is optional;
	// the panel composes line 2 from the ones it finds. Default {}.
	// For the layout (DE-3), all from the types, so that no read changes them:
	// compactForm (bool): no array inside; the last column takes the free room.
	// widestRange: the longest range text, which gives the table its column.
	// widestNames: a list by depth, each the longest names there; widestValue,
	// widestUnit, widestType: the longest text any value, unit and type can
	// have. Without these four the facts stand above the table, never beside.
	// kindText: the kind and the access ("Field, read and write") for the facts
	// beside; detailBrief: `detail` less what the table's Type column says.
	Q_PROPERTY(QVariantMap selectionInfo READ selectionInfo NOTIFY changed)
	// A Field's structure before it has been read: the rows to show with "-"
	// for the values, and the index of the Field's row (the tables' root).
	// Null: no structure to show before a read.
	Q_PROPERTY(QAbstractItemModel* definitions READ definitions NOTIFY changed)
	Q_PROPERTY(QModelIndex definitionRootIndex READ definitionRootIndex NOTIFY changed)
	// The path of the Service whose response `responses` holds; empty: it
	// always belongs to the selection.
	Q_PROPERTY(QString serviceResponseEndpoint READ serviceResponseEndpoint NOTIFY changed)
	// A draft is open (the cells were edited and not applied). Default false.
	Q_PROPERTY(bool editing READ editing NOTIFY changed)
	// The values take text now; false shows them without a way to edit.
	Q_PROPERTY(bool canEdit READ canEdit NOTIFY changed)
	// The selection is what was kept when the connection dropped (DE-5): its
	// tables, facts and status are shown with nothing to press that needs a
	// device. Default false: with no connection a backend has nothing to show.
	Q_PROPERTY(bool retained READ retained NOTIFY changed)
	// The status line: {text, failed (bool), tip}. An empty map, or one with
	// no text, has the panel compose it from the actions' outcome sentences
	// ("Read", "Not called yet", "Executing..."). Optional: warning (bool), an
	// unknown result; unanswered (bool), what is typed was sent and no answer
	// came, so Cancel says that it clears the value and undoes nothing; working
	// (bool), `busy` is this endpoint's own Read, Apply, Execute or Call, which
	// its button then says ("Reading..."): false while something else, a Batch,
	// runs. Without it every `busy` is taken for its own; typedBefore (bool), the line
	// speaks of what was typed before a break, or before something else changed the device,
	// and useTyped() puts it in; typedWaits (bool), dropTyped() leaves it out.
	Q_PROPERTY(QVariantMap status READ status NOTIFY changed)
	// `busy`, and by nothing but a read under an open cell (stayOpen()): the values take text
	// all the same, and the panel says nothing of it. Default false. May still change.
	Q_PROPERTY(bool rereads READ rereads NOTIFY changed)
	// Words under a write's table ("Starts from the last value read."); empty
	// on other kinds.
	Q_PROPERTY(QString valueNote READ valueNote NOTIFY changed)
	// A Field that can be read and written: the Batch item's Read | Write
	// switch; setOperation() flips it.
	Q_PROPERTY(bool switchable READ switchable NOTIFY changed)
	// Read, Apply, and how a write ended; null: the panel offers none.
	Q_PROPERTY(telemetry::ux::FieldActions* fieldActions READ fieldActions CONSTANT)
	// Execute, Call, and how they ended; null: the panel offers none.
	Q_PROPERTY(telemetry::ux::CallActions* calls READ calls CONSTANT)
public:
	explicit EndpointDetails(QObject* parent = nullptr) : PanelFacet(parent) {}

	virtual QString selection() const = 0;
	virtual QAbstractItemModel* values() const = 0;
	virtual QAbstractItemModel* responses() const = 0;
	virtual bool commandSelected() const = 0;
	virtual bool serviceSelected() const = 0;
	virtual QVariantMap selectionInfo() const { return {}; }
	virtual QAbstractItemModel* definitions() const { return nullptr; }
	virtual QModelIndex definitionRootIndex() const { return {}; }
	virtual QString serviceResponseEndpoint() const { return {}; }
	virtual bool editing() const { return false; }
	virtual bool canEdit() const { return false; }
	virtual bool retained() const { return false; }
	virtual QVariantMap status() const { return {}; }
	virtual bool rereads() const { return false; }
	virtual QString valueNote() const { return {}; }
	virtual bool switchable() const { return false; }
	virtual FieldActions* fieldActions() const { return nullptr; }
	virtual CallActions* calls() const { return nullptr; }

	// A cell's text into the draft (the index is an index of `values`); true
	// when it took it, false for text that is no value. Without it the cells
	// show but do not edit.
	Q_INVOKABLE virtual bool setScalarText(const QModelIndex& index, const QString& text)
	{
		Q_UNUSED(index)
		Q_UNUSED(text)
		return false;
	}
	// The value from before goes back into a row: nothing that was typed stands in it any more.
	// Default: as any other text. May still change.
	Q_INVOKABLE virtual bool takeBackText(const QModelIndex& index, const QString& text) { return setScalarText(index, text); }
	// A cell was left: the next change of it is a new step. Default: nothing.
	Q_INVOKABLE virtual void closeValue() {}
	// "read" or "write" for a `switchable` Field; true when it is now so.
	Q_INVOKABLE virtual bool setOperation(const QString& operation)
	{
		Q_UNUSED(operation)
		return false;
	}
	// The values at or under the `values` row at path ("" for all of them) that
	// declare a default: {declared, differing} (counts); default {declared: 0,
	// differing: 0}. With `declared` above 0 and values that take text the panel
	// has a line under its table: a button that puts them back. Three more keys,
	// each optional, make that line say more. May still change.
	//   known     bool  false while there is no value to compare (not read yet, or
	//                   none takes text now); `differing` is 0 then. Default true.
	//   away      list  the values that differ, each {path, value, unit,
	//                   defaultWords}: ("Kp", "4", "V", "2.5 V"). Without it the
	//                   button has its count and no names beside it.
	//   replaced  int   how many values the last resetDefaultsUnder() replaced
	//                   and takeBackDefaults() can still put back: 0 after the
	//                   next change. Above 0 the line offers Undo.
	Q_INVOKABLE virtual QVariantMap defaultsUnder(const QString& row) const
	{
		Q_UNUSED(row)
		return {{QStringLiteral("declared"), 0}, {QStringLiteral("differing"), 0}};
	}
	// Puts every value under the row that differs back to its default as one
	// step, in the draft or the request, nothing sent; the count put back.
	// Default 0.
	Q_INVOKABLE virtual int resetDefaultsUnder(const QString& row)
	{
		Q_UNUSED(row)
		return 0;
	}
	// Puts back what the last resetDefaultsUnder() replaced, typed text too, and
	// leaves every other edit; how many values. Default 0. May still change.
	Q_INVOKABLE virtual int takeBackDefaults() { return 0; }
	// What was typed before the connection broke, on a device that does not say whether it
	// is the same one, put into the values as if typed now: nothing is sent. Default false.
	// May still change.
	Q_INVOKABLE virtual bool useTyped() { return false; }
	// May still change.
	Q_INVOKABLE virtual bool dropTyped() { return false; }
	// The panel's answer to overtaken(), there and then: the cell of this row (its path) is open in
	// it, and text stands there, typed by a person; "" where nothing is typed, or what is no value.
	// That text is offered again once the values have been read. May still change.
	Q_INVOKABLE virtual void stayOpen(const QString& row, const QString& text)
	{
		Q_UNUSED(row)
		Q_UNUSED(text)
	}
	// The path of a `values` row in the one grammar, from the model's own
	// pathOf(): the key ValueDeclarations::properties() takes. Default: the
	// row's, unchanged.
	Q_INVOKABLE virtual QString path(const QString& row) const { return row; }
	// What the device declares of a `responses` value, by the row's path:
	// {path, unit, range, step, defaultWords, declared}; the response row's
	// Properties item is offered only where `declared` is true. The default is
	// {declared: false}: no Properties item.
	Q_INVOKABLE virtual QVariantMap replyProperties(const QString& row) const
	{
		Q_UNUSED(row)
		return {{QStringLiteral("declared"), false}};
	}

Q_SIGNALS:
	// A Read ended; `published` when its values are in the tables.
	void readFinished(bool published);
	// Something else changes the device: a panel with an open cell calls stayOpen(), and the rows
	// stay, their values the new ones once they are read. closing() follows where none does. May
	// still change.
	void overtaken();
	// The connection is about to go, or what is shown because something else has
	// changed the device, and the draft still takes text: the panel
	// closes the cell being typed into, so what is kept is what stands there.
	void closing();
};

} // namespace telemetry::ux
#endif
