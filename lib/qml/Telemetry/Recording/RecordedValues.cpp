#include "RecordedValues.hpp"
#include <Telemetry/UX/WatchKey.hpp>
#include <Telemetry/UX/WatchSample.hpp>
#include <client/ClientResult.hpp>
#include <QtCore/QSet>
#include <algorithm>
#include <span>

namespace telemetry::ux {
using recording::RecordedScalar;
// A recording takes everything a Watchlist holds.
static_assert(recording::recordingValues >= watchlistRowLimit);
namespace {
QString text(std::string_view value)
{
    return QString::fromUtf8(value.data(), qsizetype(value.size()));
}

// The file's own values, never casts of the SDK's ordinals.
std::optional<RecordedScalar> scalar(ScalarCode value)
{
    switch (value) {
    case ScalarCode::Bool: return RecordedScalar::Boolean;
    case ScalarCode::U8: return RecordedScalar::U8;
    case ScalarCode::S8: return RecordedScalar::S8;
    case ScalarCode::U16: return RecordedScalar::U16;
    case ScalarCode::S16: return RecordedScalar::S16;
    case ScalarCode::U32: return RecordedScalar::U32;
    case ScalarCode::S32: return RecordedScalar::S32;
    case ScalarCode::U64: return RecordedScalar::U64;
    case ScalarCode::S64: return RecordedScalar::S64;
    case ScalarCode::F32: return RecordedScalar::F32;
    case ScalarCode::F64: return RecordedScalar::F64;
    }
    return {};
}
} // namespace

RecordedValues::RecordedValues(const integration::qt::ConnectionStorage& device) : device_(device)
{
    // A value inside a struct or array Field records its own type, found by its
    // leaf ordinal in the Field's type.
    leaves_.reset(device.schema);
}

std::optional<RecordedValue> RecordedValues::describe(quint64 series, const QString& path)
{
    const auto& schema = device_.schema;
    if (!schema.valid() || path.isEmpty() || watch_key::isUnresolved(series)) return std::nullopt;
    const auto id = watch_key::field(series);
    const auto binding = device_.inspector.bindField(id);
    const auto* type = binding ? schema.type(binding.endpoint.responseType()) : nullptr;
    if (type && !watch_key::isWhole(series)) {
        const auto leaf = leaves_.locate(type->id, watch_key::ordinal(series));
        type = leaf ? schema.type(leaf->type) : nullptr;
    }
    if (!type || (type->kind != TypeKind::Scalar && type->kind != TypeKind::Enum)) return std::nullopt;
    const bool enumeration = type->kind == TypeKind::Enum;
    const auto* base = enumeration ? schema.type(type->relatedTypeId) : type;
    const auto code = base && base->kind == TypeKind::Scalar ? scalar(base->scalarCode) : std::nullopt;
    if (!code) return std::nullopt;
    RecordedValue out;
    out.type = {type->id, WatchScalar(quint8(*code)), quint8(type->wireBytes), enumeration};
    if (!out.type.valid()) return std::nullopt;
    auto& field = out.field;
    field.id = series;
    field.path = path;
    field.scalar = *code;
    field.enumeration = enumeration;
    field.endpoint = id;
    // The device's unit and range, as it declares them now (CL-3).
    if (!enumeration && *code != RecordedScalar::Boolean) {
        const auto name = path.toUtf8();
        if (const auto declared = schema.limits(std::string_view(name.constData(), std::size_t(name.size())))) {
            const auto bytes = [](std::span<const std::byte> from) {
                return QByteArray(reinterpret_cast<const char*>(from.data()), qsizetype(from.size()));
            };
            field.unit = text(declared.value.unit);
            if (declared.value.hasRange() && declared.value.low.size() == type->wireBytes &&
                declared.value.high.size() == type->wireBytes) {
                field.low = bytes(declared.value.low);
                field.high = bytes(declared.value.high);
            }
        }
    }
    if (!enumeration) return out;
    const auto entries = schema.enumEntries(type->id);
    field.labelsComplete = entries.size() <= 256;
    QSet<QByteArray> seen;
    for (const auto& entry : entries.first(std::min<std::size_t>(entries.size(), 256))) {
        if (entry.name.size() > 1024) { field.labelsComplete = false; continue; }
        const auto name = text(entry.name);
        if (name.isEmpty() || name.size() > 256) { field.labelsComplete = false; continue; }
        QByteArray raw(int(type->wireBytes), Qt::Uninitialized);
        for (int byte = 0; byte < raw.size(); ++byte) raw[byte] = char(entry.codeBits >> (8 * byte));
        if (seen.contains(raw)) continue; // aliases retain the first declared name
        const auto cost = qsizetype(2 * (sizeof(recording::RecordedEnumLabel) + raw.size() + name.size() * sizeof(QChar)));
        if (cost > enumBudget_) { field.labelsComplete = false; continue; }
        enumBudget_ -= cost;
        seen.insert(raw);
        field.labels.push_back({raw, name});
    }
    return out;
}

recording::RecordedFrame recordedFrame(const WatchFrame& frame, qint64 session)
{
    recording::RecordedFrame out;
    out.sequence = frame.sequence; out.session = session; out.cycle = frame.cycle; out.portion = frame.portion;
    out.startedNs = frame.startedNs; out.completedNs = frame.completed.monotonicNs; out.utcMs = frame.completed.utcMs;
    out.status = frame.native.client; out.dispatch = frame.native.dispatch; out.endpointStatus = frame.native.endpoint;
    out.codec = frame.native.codec; out.valueStatus = frame.native.value;
    out.operation = frame.operation == WatchOperation::FieldRead ? recording::RecordedOperation::FieldRead
                  : frame.operation == WatchOperation::Batch   ? recording::RecordedOperation::Batch
                                                               : recording::RecordedOperation::ReadMany;
    out.disposition = frame.phase == WatchCompletionPhase::Current ? recording::FrameDisposition::Applied :
        frame.phase == WatchCompletionPhase::Drained ? recording::FrameDisposition::Drained : recording::FrameDisposition::Failed;
    out.count = quint8(std::clamp(frame.count, 0, int(frame.rows.size())));
    for (std::size_t i = 0; i < out.count; ++i) {
        const auto& row = frame.rows[i];
        auto& target = out.rows[i];
        target.field = quint64(row.id) | quint64(row.leaf) << 32;
        target.status = row.itemStatus; target.valueStatus = row.valueStatus;
        target.width = row.value.size;
        for (std::size_t b = 0; b < target.raw.size(); ++b) target.raw[b] = std::to_integer<quint8>(row.value.bytes[b]);
        // A reply that came and could not be read as the value (a member the reply
        // lacks, bytes that do not fit its type, a reading with no view) has no value
        // and no status of the device's: it is a gap of the file's own kind, the
        // reply that cannot be read as it. A row with neither is no row the store takes.
        if (!target.width && !target.status && !target.valueStatus && !out.status && !out.dispatch &&
            !out.endpointStatus && !out.codec && !out.valueStatus)
            target.valueStatus = qint32(client::ValueStatus::InvalidPayload);
    }
    return out;
}
} // namespace telemetry::ux
