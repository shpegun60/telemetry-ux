// What Details does to the selected Command or Service (UX-4c;
// doc/AC1H_API_DESIGN.md of the client, section 3): execute it, call it, say
// how the last one ended. Reached as EndpointDetails::calls(); null there means
// no Execute and no Call. All four of the verbs are pure: a backend that
// offers a Command or a Service offers both questions and both actions. MIT.
#ifndef TELEMETRY_UX_CALL_ACTIONS_HPP
#define TELEMETRY_UX_CALL_ACTIONS_HPP
#pragma once
#include <Telemetry/UX/PanelFacet.hpp>
#include <QtCore/QString>
#include <QtCore/QVariantMap>

namespace telemetry::ux {

class CallActions : public PanelFacet {
	Q_OBJECT
	QML_ELEMENT
	QML_UNCREATABLE("A backend provides it.")
	// Execute is offered now: a Command is selected, changes are allowed and
	// nothing is in flight.
	Q_PROPERTY(bool canExecute READ canExecute NOTIFY changed)
	// Call is offered now: the same for a Service.
	Q_PROPERTY(bool canCallService READ canCallService NOTIFY changed)
	// How the last Execute and the last Call ended, each in a sentence
	// ("Executed 12:05:10 · accepted · took 4 ms"); empty before any.
	Q_PROPERTY(QString commandOutcomeText READ commandOutcomeText NOTIFY changed)
	Q_PROPERTY(QString serviceOutcomeText READ serviceOutcomeText NOTIFY changed)
	// The sentence is a failure or a doubt, to be shown as one.
	Q_PROPERTY(bool commandOutcomeNeedsAttention READ commandOutcomeNeedsAttention NOTIFY changed)
	Q_PROPERTY(bool serviceOutcomeNeedsAttention READ serviceOutcomeNeedsAttention NOTIFY changed)
public:
	explicit CallActions(QObject* parent = nullptr) : PanelFacet(parent) {}

	virtual bool canExecute() const = 0;
	virtual bool canCallService() const = 0;
	virtual QString commandOutcomeText() const { return {}; }
	virtual QString serviceOutcomeText() const { return {}; }
	virtual bool commandOutcomeNeedsAttention() const { return false; }
	virtual bool serviceOutcomeNeedsAttention() const { return false; }

	// Sends the selected Command once with the arguments in the panel's
	// values; true when it was started.
	Q_INVOKABLE virtual bool executeCommand() = 0;
	// Sends the selected Service one request; true when it was started.
	Q_INVOKABLE virtual bool callService() = 0;
	// Whether sending it now sends again what may have run already, its answer lost with
	// the connection or one that leaves it open: words that end in the question to ask first; empty when not, and the
	// panel then sends at once. As BatchList::repeatWords(). May still change.
	Q_INVOKABLE virtual QString repeatWords() const { return {}; }
	// The one question before it is sent now, for whatever there is to ask: the device wants a person asked, or it may have
	// run already. Empty when nothing: the panel then sends at once. Otherwise
	//   title   "Run Reset on Pump 3?"
	//   text    the device's own sentence; "" where only the reason asks
	//   reason  why it may have run already; "" for none
	// and what it is held to, for after Run exactly what was asked about goes, or nothing: the panel asks once more then and
	// sends only when all of it is the same still.
	//   device  the device that title names
	//   on      over which connection, in any text that is another one for each
	//   goes    what would go, with its values, in any text that is another one for anything else
	// Where these are not said the panel goes by the words, and by what the facet says of itself.
	// executeCommand() and callService() ask nobody. A backend that has repeatWords() alone is asked with those.
	// May still change.
	Q_INVOKABLE virtual QVariantMap question() const
	{
		const auto words = repeatWords();
		return words.isEmpty() ? QVariantMap{} : QVariantMap{{QStringLiteral("reason"), words}};
	}

Q_SIGNALS:
	// An Execute ended: it ran (`executed`), the device took it (`accepted`).
	void commandFinished(bool executed, bool accepted);
	// A Call ended: it succeeded, and its response was published.
	void serviceFinished(bool succeeded, bool published);
};

} // namespace telemetry::ux
#endif
