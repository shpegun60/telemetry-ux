// A device's descriptor parsed again into memory of this program's own (DE-5):
// a session's schema borrows the session's bytes and goes with it, while what
// Details and the Batch keep past the link's end still needs its names, units
// and ranges. Internal to the provider's library; not installed. MIT.
#ifndef TELEMETRY_UX_OWN_SCHEMA_HPP
#define TELEMETRY_UX_OWN_SCHEMA_HPP
#pragma once
#include <cstddef>
#include <memory>
#include <span>
#include <telemetry/runtime/RuntimeSchema.hpp>
#include <vector>

namespace telemetry::ux {

struct OwnSchema {
	std::vector<std::byte> bytes;
	std::vector<runtime::RuntimeType> types;
	std::vector<runtime::RuntimeMember> members;
	std::vector<runtime::RuntimeEnumEntry> enums;
	std::vector<runtime::RuntimeCatalog> catalogs;
	std::vector<runtime::RuntimeEndpoint> endpoints;
	std::unique_ptr<runtime::RuntimeSchemaWorkspace> workspace;
	runtime::RuntimeSchema schema;

	// Null for a schema that is not valid. The copy never moves: its schema
	// points into it.
	[[nodiscard]] static std::shared_ptr<const OwnSchema> of(const runtime::RuntimeSchema& source)
	{
		const auto from = source.descriptor();
		if (from.empty())
			return {};
		auto own = std::make_shared<OwnSchema>();
		own->bytes.assign(from.begin(), from.end());
		runtime::RuntimeSchemaWorkspace sizing{{}, {}, {}, {}, {}};
		const auto needed = runtime::RuntimeSchema::parse(own->bytes, sizing);
		if (!needed && needed.status != runtime::Status::Capacity)
			return {};
		own->types.resize(needed.requirements.types);
		own->members.resize(needed.requirements.members);
		own->enums.resize(needed.requirements.enumEntries);
		own->catalogs.resize(needed.requirements.catalogs);
		own->endpoints.resize(needed.requirements.endpoints);
		own->workspace = std::make_unique<runtime::RuntimeSchemaWorkspace>(own->types, own->members, own->enums,
		                                                                   own->catalogs, own->endpoints);
		const auto parsed = runtime::RuntimeSchema::parse(own->bytes, *own->workspace);
		if (!parsed)
			return {};
		own->schema = parsed.schema;
		return own;
	}
};

} // namespace telemetry::ux
#endif // TELEMETRY_UX_OWN_SCHEMA_HPP
