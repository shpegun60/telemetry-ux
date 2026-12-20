// Native view lifetime and host progress boundary. Ruslan Kovtun, codexAi. MIT.
#pragma once
#include "DynamicModels.hpp"
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <cstdint>
#include <functional>
#include <memory>

namespace telemetry::ux {
class DynamicConfiguratorProvider;
class DynamicViewState;

// One binding borrows one admitted Workbench. It creates no client, transport,
// timer or execution queue. The host calls poll() AFTER progressing the owner,
// and starts the owner's progress on submitted() when it runs only on demand.
// ownerStorage retains the Workbench, Descriptor and caller-owned buffers.
// Retire this binding before closing the owner. Destroy only after drained().
class DynamicConfiguratorBinding final : public QObject {
	Q_OBJECT
public:
	DynamicConfiguratorBinding(Workbench& owner, std::shared_ptr<void> ownerStorage,
	                           QObject* parent = nullptr, QString fingerprint = {});
	~DynamicConfiguratorBinding() override;
	bool current() const;
	QString fingerprint() const;
	bool drained() const;
	bool mutationsAllowed() const;
	void setMutationsAllowed(bool allowed);
	void poll();
	void retire();
	// Direct/headless owner mutations must call this after accepted submission.
	// This invalidates presentation data, without revoking core admission.
	void invalidateData();
	// The admitted schema, for the tables' structure before anything is read
	// or called (a Field's members, a Service's response, "–" in every
	// value). A host gives it when its providers have neither a Batch source
	// nor previews (QtConnectionBinding's have both); without any, a Field
	// shows its definition and a response nothing until its call. Called on
	// the owner thread while the binding is current; an invalid schema means
	// none.
	void setSchemaSource(std::function<runtime::RuntimeSchema()> source);
	[[nodiscard]] runtime::RuntimeSchema schema() const;

	// While alive, the mutations this binding is told of are one write of this
	// Field: only what shows that Field is marked stale, and - when drafts are
	// kept, as for a write made from a Watchlist row - a view's unsent draft
	// and a prepared request's typed arguments stay (the view that made the
	// write, origin, is invalidated as it always was). Without one, a
	// mutation may have changed anything.
	class WriteScope {
	public:
		WriteScope(DynamicConfiguratorBinding* binding, std::uint32_t field, const DynamicViewState* origin,
		           bool keepDrafts);
		~WriteScope();
		WriteScope(const WriteScope&) = delete;
		WriteScope& operator=(const WriteScope&) = delete;

	private:
		QPointer<DynamicConfiguratorBinding> binding_;
		bool had_ = false;
		std::uint32_t field_ = 0;
		const DynamicViewState* origin_ = nullptr;
		bool keep_ = false;
	};

Q_SIGNALS:
	void changed();
	void managedMutationAccepted();
	// A provider's view put a request in the owner's queue: a Refresh, Apply,
	// Command, Service, or either step of a Watchlist row write. Once per
	// accepted submission, never for a refused one, synchronously inside the
	// provider's call. A host whose owner runs only when it has work starts a
	// pass here - QtConnectionBinding connects it to ConnectionSession::wake().
	// A receiver queues that work; it must not progress the owner or destroy a
	// provider or this binding from inside the signal.
	void submitted();
	// Delivered once after native progress, including panels removed in flight.
	// Owns operation facts only; values remain in each view's guarded snapshot.
	void operationFinished(QVariantMap facts);

private:
	friend class DynamicConfiguratorProvider;
	struct Impl;
	std::unique_ptr<Impl> d;
	std::shared_ptr<DynamicViewState> acquire();
	void mutationAccepted(const std::shared_ptr<DynamicViewState>& origin);
	void requestSubmitted();
};
} // namespace telemetry::ux
