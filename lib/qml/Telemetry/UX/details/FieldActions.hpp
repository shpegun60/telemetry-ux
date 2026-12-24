// What Details does to the selected Field (UX-4c; doc/AC1H_API_DESIGN.md of
// the client, section 3): read it, apply the draft, say how the last write
// ended. Reached as EndpointDetails::fieldActions(); null there means the
// panel is read-only for Fields - no Read, Cancel or Apply, and nothing for
// Ctrl+Enter to do. A backend of anyone's own implements the two pure members
// and leaves the rest at "not offered". MIT.
#ifndef TELEMETRY_UX_FIELD_ACTIONS_HPP
#define TELEMETRY_UX_FIELD_ACTIONS_HPP
#pragma once
#include <Telemetry/UX/PanelFacet.hpp>
#include <QtCore/QString>

namespace telemetry::ux {

class FieldActions : public PanelFacet {
	Q_OBJECT
	QML_ELEMENT
	QML_UNCREATABLE("A backend provides it.")
	// Read is offered now: a Field is selected, readable and nothing is in
	// flight. The button is disabled, not hidden, when this is false.
	Q_PROPERTY(bool canRefresh READ canRefresh NOTIFY changed)
	// Apply is offered now: there is a draft that can be written.
	Q_PROPERTY(bool canApply READ canApply NOTIFY changed)
	// The selected Field's own read is on its way: started, not answered. Not
	// a write, nor the read back after one. The Device tree keeps an endpoint
	// picked meanwhile and selects it when the read has ended.
	Q_PROPERTY(bool reading READ reading NOTIFY changed)
	// Choosing another endpoint would throw away a draft, invalid text included;
	// a host may ask before it lets the selection move.
	Q_PROPERTY(bool selectionRequiresDiscard READ selectionRequiresDiscard NOTIFY changed)
	// How the last write of the selected Field ended, in a sentence ("Applied
	// 12:05:02 · read back"); empty before any. The Outcome rule R2 of the
	// API design: this is the sentence, the Outcome enum is the Log's.
	Q_PROPERTY(QString outcomeText READ outcomeText NOTIFY changed)
	// The sentence is a failure or a doubt, to be shown as one.
	Q_PROPERTY(bool outcomeNeedsAttention READ outcomeNeedsAttention NOTIFY changed)
public:
	explicit FieldActions(QObject* parent = nullptr) : PanelFacet(parent) {}

	virtual bool canRefresh() const = 0;
	virtual bool canApply() const { return false; }
	virtual bool reading() const { return false; }
	virtual bool selectionRequiresDiscard() const { return false; }
	virtual QString outcomeText() const { return {}; }
	virtual bool outcomeNeedsAttention() const { return false; }

	// Reads the selected Field; true when a read was started. The values
	// reach the panel through EndpointDetails::values().
	Q_INVOKABLE virtual bool refresh() = 0;
	// Writes the draft once and reads the Field again; true when it was
	// started. A refusal says why through outcomeText().
	Q_INVOKABLE virtual bool apply() { return false; }
	// Opens a draft explicitly (the cells open one by themselves from the
	// first change, so Details does not call this); true when one is open.
	Q_INVOKABLE virtual bool beginEdit() { return false; }
	// Puts back the values read; nothing is written, and a write already sent
	// is not undone.
	Q_INVOKABLE virtual void cancelEdit() {}

Q_SIGNALS:
	// An Apply ended; `confirmed` when the device took it and the read back
	// showed the value.
	void applyFinished(bool confirmed);
};

} // namespace telemetry::ux
#endif
