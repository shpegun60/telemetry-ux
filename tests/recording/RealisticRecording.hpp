// Recordings shaped like real ones, for the size check and the benchmark. MIT.
//
// Mixture (the default) is the shape measured in an emulator recording of 9 minutes:
// 2,098,866 samples in 137,809 batches (15.2 a batch), the batches of 3 samples
// (52 %), 32 (32 %), 21 (8 %), 22 (7 %) and 1 (0.4 %), the values 8 bytes (71 %),
// 4 (26 %), 1 (2 %) and 2 (1 %) wide, every status 0, 256 batches a second.
// Three is the worst case, only batches of 3. Wide is five frames of 15 or 16 rows
// for 78 values every 20 ms.
#ifndef TELEMETRY_RECORDING_REALISTIC_HPP
#define TELEMETRY_RECORDING_REALISTIC_HPP
#pragma once
#include <Telemetry/Recording/RecordingStore.hpp>
#include <QtCore/QFileInfo>
#include <QtCore/QUuid>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <vector>

namespace realistic {
using namespace telemetry::recording;
enum class Shape { Mixture, Three, Wide };

inline const char* nameOf(Shape shape)
{
    return shape == Shape::Mixture ? "mixture" : shape == Shape::Three ? "3-sample batches" : "78-sample ticks";
}
inline int fieldsOf(Shape shape) { return shape == Shape::Wide ? 78 : 100; }
// Of every 100 values 71 are 8 bytes wide (F64), 26 are 4 (F32), 2 are 1 (an enum)
// and 1 is 2.
inline RecordedScalar scalarOf(int index)
{
    const int at = index % 100;
    return at < 71 ? RecordedScalar::F64 : at < 97 ? RecordedScalar::F32 : at < 99 ? RecordedScalar::U8 : RecordedScalar::U16;
}
inline int widthOf(RecordedScalar scalar)
{
    return scalar == RecordedScalar::F64 ? 8 : scalar == RecordedScalar::F32 ? 4 : scalar == RecordedScalar::U16 ? 2 : 1;
}
// Values inside struct Fields: the endpoint in the low word, the leaf above 2^32.
inline quint64 keyOf(int index) { return quint64(index / 6 + 1) | (quint64(index % 6 + 1) << 32); }

inline RecordedSession session(Shape shape, qint64 key = 1)
{
    RecordedSession value;
    value.key = key;
    value.nativeSession = QStringLiteral("native-%1").arg(key);
    value.admission = QString::number(key);
    value.fingerprint = QByteArray::fromHex("0123456789abcdef");
    value.utcMs = 1'700'000'000'000;
    value.monotonicNs = 1'000'000'000;
    for (int i = 0; i != fieldsOf(shape); ++i) {
        const auto scalar = scalarOf(i);
        RecordedField field{keyOf(i), QStringLiteral("rich/group%1/Struct%2.Member%3").arg(i / 24).arg(i / 6).arg(i % 6),
                            scalar, scalar == RecordedScalar::U8};
        field.endpoint = quint32(keyOf(i));
        if (!field.enumeration && scalar == RecordedScalar::F32) field.unit = QStringLiteral("V");
        value.fields.push_back(field);
    }
    return value;
}
inline RecordingContext context(const QString& root, Shape shape = Shape::Mixture,
                                const QString& relative = QStringLiteral("devices/source_1/recordings/history.sqlite"))
{
    RecordingContext value;
    value.folder = QFileInfo(root).canonicalFilePath();
    value.file = relative;
    value.runId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    value.sourceId = QStringLiteral("source_1");
    value.sourceConfidence = QStringLiteral("device");
    value.startedUtcMs = 1'700'000'000'000;
    value.monotonicOriginNs = 1'000'000'000;
    value.initialSession = session(shape);
    return value;
}

// The frames of a recording, one after the other: sequence 1, 2, ... Each takes the
// next values in turn, so every value is read about as often as the others.
class Generator {
public:
    // gapEvery: every that many frames is delivered Drained, which the store records as a gap
    // event (0: none).
    explicit Generator(Shape shape, qint64 admission = 1, qint64 gapEvery = 0) : shape_(shape), admission_(admission), gapEvery_(gapEvery)
    {
        if (shape == Shape::Mixture) {
            // Per 100 frames, in a fixed scrambled order: 52 of 3, 32 of 32, 8 of 21, 7 of 22, 1 of 1.
            for (const auto [size, count] : {std::pair{3, 52}, {32, 32}, {21, 8}, {22, 7}, {1, 1}})
                sizes_.insert(sizes_.end(), count, size);
            quint32 state = 12345;
            for (size_t i = sizes_.size() - 1; i > 0; --i) {
                state = state * 1664525u + 1013904223u;
                std::swap(sizes_[i], sizes_[(state >> 8) % (i + 1)]);
            }
        } else if (shape == Shape::Three) {
            sizes_ = {3};
        } else {
            sizes_ = {15, 16, 16, 16, 15};
        }
    }
    qint64 sequence() const { return sequence_; }
    qint64 samples() const { return samples_; }
    RecordedFrame next()
    {
        const int size = sizes_[size_t(sequence_) % sizes_.size()];
        ++sequence_;
        RecordedFrame value;
        value.sequence = sequence_;
        value.session = admission_;
        value.operation = RecordedOperation::ReadMany;
        if (gapEvery_ && sequence_ % gapEvery_ == 0) value.disposition = FrameDisposition::Drained;
        // 256 frames a second for the first two shapes, five every 20 ms for the third.
        value.completedNs = shape_ == Shape::Wide ? 1'000'000'000 + (sequence_ - 1) * 4'000'000 : 1'000'000'000 + (sequence_ - 1) * 3'906'250;
        value.cycle = sequence_ / 5;
        value.portion = sequence_ % 5;
        value.startedNs = value.completedNs - 900'000;
        value.utcMs = 1'700'000'000'000 + value.completedNs / 1'000'000;
        value.count = quint8(size);
        for (int i = 0; i != size; ++i) {
            const int index = int((samples_ + i) % fieldsOf(shape_));
            auto& row = value.rows[i];
            row.field = keyOf(index);
            const auto scalar = scalarOf(index);
            row.width = quint8(widthOf(scalar));
            const double phase = double(samples_ + i) * 0.0013 + index;
            if (scalar == RecordedScalar::F64) {
                const double number = 230.0 + 10.0 * std::sin(phase);
                std::memcpy(row.raw.data(), &number, 8);
            } else if (scalar == RecordedScalar::F32) {
                const float number = float(5.0 + std::sin(phase));
                std::memcpy(row.raw.data(), &number, 4);
            } else {
                const quint32 code = quint32((samples_ + i) / (fieldsOf(shape_) * 120)) % 7;
                std::memcpy(row.raw.data(), &code, row.width);
            }
        }
        samples_ += size;
        return value;
    }
private:
    Shape shape_;
    qint64 admission_, gapEvery_, sequence_ = 0, samples_ = 0;
    std::vector<int> sizes_;
};
} // namespace realistic
#endif
