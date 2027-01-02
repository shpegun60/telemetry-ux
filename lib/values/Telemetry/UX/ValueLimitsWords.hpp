// The device's range, unit, default and step of a value, in the words every
// panel shows them (VL-1, the designer's spec of 12 December 2026; the step,
// VL-2). MIT.
#pragma once
#include "ScalarEditorMetadata.hpp"
#include "SchemaText.hpp"
#include <QtCore/QCoreApplication>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <span>
#include <string_view>

// One reading of RuntimeSchema::limits(path), so Details, the Batch, the
// Watchlist, the Device tree and the Plot say a range, a default and a refusal
// in the same words. The device decides: these are its declarations, shown
// and checked before sending, never invented. A unit stands in its own slot
// beside a value, so the words here carry it only where a sentence needs it.
namespace telemetry::ux::value_limits {
inline QString words(const char* text)
{
	return QCoreApplication::translate("ValueLimits", text);
}

// A scalar's bits as a number, for what compares readings as numbers (the
// Plot's chips): exact for every integer up to 2^53 and every float.
inline double numberOf(std::uint64_t bits, ScalarCode code)
{
	switch (code) {
		case ScalarCode::Bool: return bits ? 1.0 : 0.0;
		case ScalarCode::U8: return static_cast<std::uint8_t>(bits);
		case ScalarCode::S8: return std::bit_cast<std::int8_t>(static_cast<std::uint8_t>(bits));
		case ScalarCode::U16: return static_cast<std::uint16_t>(bits);
		case ScalarCode::S16: return std::bit_cast<std::int16_t>(static_cast<std::uint16_t>(bits));
		case ScalarCode::U32: return static_cast<std::uint32_t>(bits);
		case ScalarCode::S32: return std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(bits));
		case ScalarCode::U64: return static_cast<double>(bits);
		case ScalarCode::S64: return static_cast<double>(std::bit_cast<std::int64_t>(bits));
		case ScalarCode::F32: return std::bit_cast<float>(static_cast<std::uint32_t>(bits));
		case ScalarCode::F64: return std::bit_cast<double>(bits);
	}
	return 0.0;
}

// A scalar's bits as machine text, the way a user types it back: decimal
// integers, no grouping, "." and an ASCII minus; a float as the shortest text
// that reads back to the same number in its own width (f32 0.1 is "0.1").
inline QString numberText(std::uint64_t bits, ScalarCode code)
{
	std::array<char, 64> buffer{};
	const auto written = [&](auto value) {
		const auto result = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value);
		return result.ec == std::errc{} ? QString::fromLatin1(buffer.data(), result.ptr - buffer.data()) : QString{};
	};
	const auto floating = [&](auto value) {
		if (std::isnan(value))
			return QStringLiteral("NaN");
		if (std::isinf(value))
			return value < 0 ? QStringLiteral("-inf") : QStringLiteral("inf");
		return written(value);
	};
	switch (code) {
		case ScalarCode::Bool: return bits ? QStringLiteral("true") : QStringLiteral("false");
		case ScalarCode::U8: return written(static_cast<std::uint8_t>(bits));
		case ScalarCode::S8: return written(std::bit_cast<std::int8_t>(static_cast<std::uint8_t>(bits)));
		case ScalarCode::U16: return written(static_cast<std::uint16_t>(bits));
		case ScalarCode::S16: return written(std::bit_cast<std::int16_t>(static_cast<std::uint16_t>(bits)));
		case ScalarCode::U32: return written(static_cast<std::uint32_t>(bits));
		case ScalarCode::S32: return written(std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(bits)));
		case ScalarCode::U64: return written(bits);
		case ScalarCode::S64: return written(std::bit_cast<std::int64_t>(bits));
		case ScalarCode::F32: return floating(std::bit_cast<float>(static_cast<std::uint32_t>(bits)));
		case ScalarCode::F64: return floating(std::bit_cast<double>(bits));
	}
	return {};
}

inline bool floating(ScalarCode code)
{
	return code == ScalarCode::F32 || code == ScalarCode::F64;
}

// A number typed or shown as text, as the bits of its type: decimal, an
// integer's 0x hex, a float in any form from_chars reads and "inf", "-inf",
// "NaN". Nothing for a bool, a text that is no number of the type, or one
// past its width - the type's own refusal says that, not the range's.
inline std::optional<std::uint64_t> bitsOf(const QString& text, ScalarCode code)
{
	const QByteArray latin = text.trimmed().toLatin1();
	const char* first = latin.constData();
	const char* last = first + latin.size();
	if (first == last || code == ScalarCode::Bool)
		return std::nullopt;
	if (floating(code)) {
		const auto special = latin.toLower();
		double value = 0;
		if (special == "nan" || special == "-nan")
			value = std::numeric_limits<double>::quiet_NaN();
		else if (special == "inf" || special == "+inf" || special == "infinity")
			value = std::numeric_limits<double>::infinity();
		else if (special == "-inf" || special == "-infinity")
			value = -std::numeric_limits<double>::infinity();
		else if (code == ScalarCode::F32) {
			float narrow = 0;
			const auto read = std::from_chars(first, last, narrow);
			if (read.ec != std::errc{} || read.ptr != last)
				return std::nullopt;
			return std::uint64_t(std::bit_cast<std::uint32_t>(narrow));
		} else {
			const auto read = std::from_chars(first, last, value);
			if (read.ec != std::errc{} || read.ptr != last)
				return std::nullopt;
		}
		return code == ScalarCode::F32 ? std::uint64_t(std::bit_cast<std::uint32_t>(float(value)))
		                               : std::bit_cast<std::uint64_t>(value);
	}
	const bool isSigned =
	    code == ScalarCode::S8 || code == ScalarCode::S16 || code == ScalarCode::S32 || code == ScalarCode::S64;
	const int width = code == ScalarCode::U8 || code == ScalarCode::S8     ? 8
	                : code == ScalarCode::U16 || code == ScalarCode::S16   ? 16
	                : code == ScalarCode::U32 || code == ScalarCode::S32   ? 32
	                                                                       : 64;
	const std::uint64_t mask = width == 64 ? ~std::uint64_t{0} : (std::uint64_t{1} << width) - 1;
	if (last - first > 2 && first[0] == '0' && (first[1] == 'x' || first[1] == 'X')) {
		std::uint64_t value = 0;
		const auto read = std::from_chars(first + 2, last, value, 16);
		if (read.ec != std::errc{} || read.ptr != last || (value & ~mask) != 0)
			return std::nullopt;
		return value;
	}
	if (isSigned) {
		std::int64_t value = 0;
		const auto read = std::from_chars(first, last, value);
		if (read.ec != std::errc{} || read.ptr != last)
			return std::nullopt;
		const std::int64_t low =
		    width == 64 ? std::numeric_limits<std::int64_t>::min() : -(std::int64_t{1} << (width - 1));
		const std::int64_t high =
		    width == 64 ? std::numeric_limits<std::int64_t>::max() : (std::int64_t{1} << (width - 1)) - 1;
		if (value < low || value > high)
			return std::nullopt;
		return std::uint64_t(value) & mask;
	}
	std::uint64_t value = 0;
	const auto read = std::from_chars(first + (first[0] == '+' ? 1 : 0), last, value);
	if (read.ec != std::errc{} || read.ptr != last || (value & ~mask) != 0)
		return std::nullopt;
	return value;
}

// What a device declares for one value.
struct Facts {
	QString unit;
	bool range = false;
	ScalarCode number = ScalarCode::Bool;
	std::uint64_t low = 0, high = 0; // the bounds' bits, zero-extended
	bool hasDefault = false;
	QString defaultWords; // "1000 Hz", "Run (1)", "true", "[1, 1, 1, 1]"; empty for a struct
	QString defaultBare;  // the same without the unit, after a range that names it: "1000"
	QString defaultText;  // the default as an editor takes it: "1000", "1" (an enum's code), "true"
	bool hasStep = false;
	std::uint64_t step = 0; // the step's bits in the type of number, zero-extended
	int decimals = -1;      // how many digits after the point are enough for a person; -1 when the device does not say

	[[nodiscard]] bool empty() const noexcept
	{
		return unit.isEmpty() && !range && !hasDefault && !hasStep;
	}
	[[nodiscard]] QString stepText() const
	{
		return hasStep ? numberText(step, number) : QString{};
	}
	[[nodiscard]] QString lowText() const
	{
		return numberText(low, number);
	}
	[[nodiscard]] QString highText() const
	{
		return numberText(high, number);
	}
};

inline std::uint64_t littleEndian(std::span<const std::byte> bytes)
{
	std::uint64_t bits = 0;
	for (std::size_t i = 0; i < bytes.size() && i < 8; ++i)
		bits |= std::uint64_t(std::to_integer<std::uint8_t>(bytes[i])) << (8 * i);
	return bits;
}

// The value as the device declares it; empty facts when it declares nothing
// or names no value.
inline Facts factsOf(const runtime::RuntimeSchema& schema,
                     const runtime::Result<runtime::ValueLimits>& found)
{
	Facts facts;
	if (!found)
		return facts;
	const auto& limits = found.value;
	facts.unit = QString::fromUtf8(limits.unit.data(), qsizetype(limits.unit.size()));
	facts.decimals = limits.decimals;
	if (limits.hasRange()) {
		facts.range = true;
		facts.number = limits.number;
		facts.low = littleEndian(limits.low);
		facts.high = littleEndian(limits.high);
	}
	if (limits.hasStep()) {
		facts.hasStep = true;
		facts.number = limits.number;
		facts.step = littleEndian(limits.step);
	}
	if (!limits.defaultValue.empty()) {
		facts.hasDefault = true;
		const auto* type = schema.type(limits.type);
		if (const auto view = schema.view(limits.type, limits.defaultValue); view && type) {
			if (type->kind == TypeKind::Scalar)
				facts.defaultText = detail::scalarEditorBits(littleEndian(limits.defaultValue), type->scalarCode);
			else if (const auto* underlying = type->kind == TypeKind::Enum ? schema.type(type->relatedTypeId) : nullptr)
				facts.defaultText = detail::scalarEditorBits(littleEndian(limits.defaultValue), underlying->scalarCode);
			if (type->kind == TypeKind::Scalar && type->scalarCode != ScalarCode::Bool) {
				facts.defaultBare = numberText(littleEndian(limits.defaultValue), type->scalarCode);
			} else if (type->kind == TypeKind::Scalar || type->kind == TypeKind::Enum) {
				facts.defaultBare = schema_text::valueText(schema, view.value).text;
			} else if (type->kind == TypeKind::Array) {
				facts.defaultBare = schema_text::summaryText(schema, view.value);
			}
			const bool number = type->kind == TypeKind::Array || (type->kind == TypeKind::Scalar && type->scalarCode != ScalarCode::Bool);
			facts.defaultWords = number && !facts.unit.isEmpty() && !facts.defaultBare.isEmpty()
			                         ? words("%1 %2").arg(facts.defaultBare, facts.unit)
			                         : facts.defaultBare;
		}
	}
	return facts;
}

// The value at path.
inline Facts facts(const runtime::RuntimeSchema& schema, std::string_view path)
{
	return factsOf(schema, schema.limits(path));
}

// A value of a Service's reply, which no path names: a member or an element
// of the reply's type ("voltage", "phase[1].rms"). A reply is read and never
// written, so it has its unit and its range: a default or a step its type
// declares for a request or a Field says nothing here.
inline Facts replyFacts(const runtime::RuntimeSchema& schema, TypeId type, std::string_view member)
{
	auto facts = factsOf(schema, schema.limits(type, member));
	facts.hasDefault = facts.hasStep = false;
	facts.defaultWords.clear();
	facts.defaultBare.clear();
	facts.defaultText.clear();
	return facts;
}

// "100 to 10000 Hz", "0 to 1"; empty without a range.
inline QString rangeWords(const Facts& facts, bool withUnit = true)
{
	if (!facts.range)
		return {};
	return withUnit && !facts.unit.isEmpty() ? words("%1 to %2 %3").arg(facts.lowText(), facts.highText(), facts.unit)
	                                         : words("%1 to %2").arg(facts.lowText(), facts.highText());
}

// The range as a column says it, without the unit: "0 to 300"; one end where
// the other is the type's own ("\u2265 0", "\u2264 300"); nothing where both are.
inline QString rangeShort(const Facts& facts)
{
	if (!facts.range)
		return {};
	const auto code = facts.number;
	const bool isSigned = code == ScalarCode::S8 || code == ScalarCode::S16 ||
	                      code == ScalarCode::S32 || code == ScalarCode::S64;
	const int width = code == ScalarCode::U8 || code == ScalarCode::S8     ? 8
	                  : code == ScalarCode::U16 || code == ScalarCode::S16 ? 16
	                  : code == ScalarCode::U64 || code == ScalarCode::S64 ? 64
	                                                                       : 32;
	bool lowOwn = false, highOwn = false;
	if (code == ScalarCode::F32) {
		const auto most = std::numeric_limits<float>::max();
		lowOwn = std::bit_cast<float>(static_cast<std::uint32_t>(facts.low)) == -most;
		highOwn = std::bit_cast<float>(static_cast<std::uint32_t>(facts.high)) == most;
	} else if (code == ScalarCode::F64) {
		const auto most = std::numeric_limits<double>::max();
		lowOwn = std::bit_cast<double>(facts.low) == -most;
		highOwn = std::bit_cast<double>(facts.high) == most;
	} else {
		const std::uint64_t mask =
		    width == 64 ? ~std::uint64_t{0} : (std::uint64_t{1} << width) - 1;
		const std::uint64_t sign = std::uint64_t{1} << (width - 1);
		lowOwn = facts.low == (isSigned ? sign : 0);
		highOwn = facts.high == (isSigned ? sign - 1 : mask);
	}
	if (lowOwn && highOwn)
		return {};
	if (highOwn && !lowOwn)
		return words("\u2265 %1").arg(facts.lowText());
	// An unsigned type's zero is a limit of the value, not an open end.
	const bool unsignedType = code == ScalarCode::U8 || code == ScalarCode::U16 ||
	                          code == ScalarCode::U32 || code == ScalarCode::U64;
	if (lowOwn && !unsignedType)
		return words("\u2264 %1").arg(facts.highText());
	return words("%1 to %2").arg(facts.lowText(), facts.highText());
}

// Line 2 while the text is valid, tooltips and descriptions (H1-H5):
// "Range 100 to 10000 Hz · step 100 · default 1000"; empty when nothing is
// declared but a unit, which stands beside the value itself. The unit is said
// once, after the first number that needs it.
inline QString hint(const Facts& facts)
{
	QStringList parts;
	if (facts.range)
		parts << (facts.unit.isEmpty() ? words("Range %1 to %2").arg(facts.lowText(), facts.highText())
		                               : words("Range %1 to %2 %3").arg(facts.lowText(), facts.highText(), facts.unit));
	if (facts.hasStep) {
		if (!parts.isEmpty())
			parts << words("step %1").arg(facts.stepText());
		else
			parts << (facts.unit.isEmpty() ? words("Step %1").arg(facts.stepText())
			                               : words("Step %1 %2").arg(facts.stepText(), facts.unit));
	}
	const QString shown = facts.range || facts.hasStep ? facts.defaultBare : facts.defaultWords;
	if (facts.hasDefault && !shown.isEmpty())
		parts << (parts.isEmpty() ? words("Default %1") : words("default %1")).arg(shown);
	return parts.join(words(" · "));
}

// Details' header segments (D1-D4), joined by the caller with " · ".
inline QStringList headerSegments(const Facts& facts)
{
	QStringList segments;
	if (facts.range)
		segments << (facts.unit.isEmpty() ? words("range %1 to %2").arg(facts.lowText(), facts.highText())
		                                  : words("range %1 to %2 %3").arg(facts.lowText(), facts.highText(), facts.unit));
	else if (!facts.unit.isEmpty())
		segments << words("unit %1").arg(facts.unit);
	if (facts.hasStep)
		segments << words("step %1").arg(facts.stepText());
	if (facts.hasDefault && !facts.defaultWords.isEmpty())
		segments << words("default %1").arg(facts.range ? facts.defaultBare : facts.defaultWords);
	return segments;
}

// Where bits of the value's type fall against the range: -1 below, 0 within
// (or no range), 1 above, 2 outside (NaN). Compared in the value's own type:
// a u64 or an s64 never passes through a double.
enum class Beyond { Below = -1, Within = 0, Above = 1, Outside = 2 };

inline Beyond beyond(const Facts& facts, std::uint64_t bits)
{
	if (!facts.range)
		return Beyond::Within;
	const auto order = [](auto value, auto low, auto high) {
		return value < low ? Beyond::Below : value > high ? Beyond::Above : Beyond::Within;
	};
	const auto signedOf = [](std::uint64_t value, int width) {
		const int shift = 64 - width;
		return std::int64_t(value << shift) >> shift;
	};
	switch (facts.number) {
		case ScalarCode::Bool: return Beyond::Within;
		case ScalarCode::U8:
		case ScalarCode::U16:
		case ScalarCode::U32:
		case ScalarCode::U64: return order(bits, facts.low, facts.high);
		case ScalarCode::S8: return order(signedOf(bits, 8), signedOf(facts.low, 8), signedOf(facts.high, 8));
		case ScalarCode::S16: return order(signedOf(bits, 16), signedOf(facts.low, 16), signedOf(facts.high, 16));
		case ScalarCode::S32: return order(signedOf(bits, 32), signedOf(facts.low, 32), signedOf(facts.high, 32));
		case ScalarCode::S64: return order(std::int64_t(bits), std::int64_t(facts.low), std::int64_t(facts.high));
		case ScalarCode::F32: {
			const auto value = std::bit_cast<float>(static_cast<std::uint32_t>(bits));
			if (std::isnan(value))
				return Beyond::Outside;
			return order(value, std::bit_cast<float>(static_cast<std::uint32_t>(facts.low)),
			             std::bit_cast<float>(static_cast<std::uint32_t>(facts.high)));
		}
		case ScalarCode::F64: {
			const auto value = std::bit_cast<double>(bits);
			if (std::isnan(value))
				return Beyond::Outside;
			return order(value, std::bit_cast<double>(facts.low), std::bit_cast<double>(facts.high));
		}
	}
	return Beyond::Within;
}

// A number as it is drawn where its device says how many digits after the point are enough for a person:
// "230.1" of 230.1234, "12.00" of 12 with two. The one place that rounds, and for the eye alone: what is edited,
// sent, copied, compared, recorded or said in a sentence is the whole number, which stands in the tooltip too.
// Rounded as the whole number reads, its last digit up from 5. Empty where the whole number is shown:
//  - the device says nothing of decimals, or it is the same text;
//  - it is outside the device's range and would read as inside it: 30.04 of at most 30;
//  - it is NaN or an infinity, or so large that it is written with an exponent.
inline QString rounded(const Facts& facts, std::uint64_t bits, ScalarCode code)
{
	if (facts.decimals < 0 || !floating(code))
		return {};
	const auto whole = detail::scalarEditorBits(bits, code);
	const bool exponent = whole.contains(QLatin1Char('e'));
	if (const double value = numberOf(bits, code); !std::isfinite(value) || (exponent && std::abs(value) >= 1))
		return {};
	QString text = whole;
	if (exponent) {
		// Less than 0.0001, in digits: an f64's smallest has more than three hundred.
		std::array<char, 400> buffer{};
		const auto written = code == ScalarCode::F32
		                         ? std::to_chars(buffer.data(), buffer.data() + buffer.size(), std::bit_cast<float>(static_cast<std::uint32_t>(bits)), std::chars_format::fixed)
		                         : std::to_chars(buffer.data(), buffer.data() + buffer.size(), std::bit_cast<double>(bits), std::chars_format::fixed);
		if (written.ec != std::errc{})
			return {};
		text = QString::fromLatin1(buffer.data(), written.ptr - buffer.data());
	}
	const bool negative = text.startsWith(QLatin1Char('-'));
	if (negative)
		text.remove(0, 1);
	auto point = text.indexOf(QLatin1Char('.'));
	if (point < 0) {
		point = text.size();
		text += QLatin1Char('.');
	}
	const auto end = point + 1 + facts.decimals;
	if (text.size() < end) {
		text += QString(end - text.size(), QLatin1Char('0'));
	} else if (text.size() > end) {
		bool up = text.at(end) >= QLatin1Char('5');
		text.truncate(end);
		for (auto at = end - 1; up && at >= 0; --at) {
			if (at == point)
				continue;
			up = text.at(at) == QLatin1Char('9');
			text[at] = up ? QLatin1Char('0') : QChar(text.at(at).unicode() + 1);
		}
		if (up)
			text.prepend(QLatin1Char('1'));
	}
	if (facts.decimals == 0)
		text.chop(1);
	// Nothing is left of it: 0.0, and not -0.0.
	const bool nothing = std::all_of(text.cbegin(), text.cend(), [](QChar each) { return each == QLatin1Char('0') || each == QLatin1Char('.'); });
	if (negative && !nothing)
		text.prepend(QLatin1Char('-'));
	if (text == whole)
		return {};
	if (const auto where = beyond(facts, bits); where != Beyond::Within)
		if (const auto read = bitsOf(text, code); !read || beyond(facts, *read) != where)
			return {};
	return text;
}

// A value the device reported outside its own range (O4-O9), for line 2,
// tooltips and descriptions; empty within it.
inline QString beyondWords(const Facts& facts, Beyond where)
{
	if (where == Beyond::Within || !facts.range)
		return {};
	const bool unit = !facts.unit.isEmpty();
	const auto low = facts.lowText(), high = facts.highText();
	switch (where) {
		case Beyond::Above:
			return unit ? words("Above the device's range, %1 to %2 %3").arg(low, high, facts.unit)
			            : words("Above the device's range, %1 to %2").arg(low, high);
		case Beyond::Below:
			return unit ? words("Below the device's range, %1 to %2 %3").arg(low, high, facts.unit)
			            : words("Below the device's range, %1 to %2").arg(low, high);
		default:
			return unit ? words("Outside the device's range, %1 to %2 %3").arg(low, high, facts.unit)
			            : words("Outside the device's range, %1 to %2").arg(low, high);
	}
}

// The Watchlist's Status word for it (O1-O3).
inline QString beyondStatus(Beyond where)
{
	return where == Beyond::Above   ? words("Above range")
	     : where == Beyond::Below   ? words("Below range")
	     : where == Beyond::Outside ? words("Outside range")
	                                : QString{};
}

// A typed text moved by the declared step (VL-2): up when direction > 0,
// down otherwise, in the value's own type - an integer exactly, saturating at
// its width; a float rounded to the decimals the text and the step show, so
// 0.2 and a step of 0.1 make 0.3 - and held to the range when there is one,
// never against the key: a step up that would end above it stops at the high
// bound, one from below it that ends still below lands on the low bound, and
// a step up from above the range changes nothing (down likewise). Empty
// when no step is declared or the text is no number of the type: the editor
// then leaves its text alone. The step is no grid; nothing here snaps to it.
inline QString stepped(const Facts& facts, const QString& text, ScalarCode code, int direction)
{
	if (!facts.hasStep || code == ScalarCode::Bool || code != facts.number)
		return {};
	const auto bits = bitsOf(text, code);
	if (!bits)
		return {};
	const bool up = direction > 0;
	std::uint64_t next = *bits;
	const auto signedOf = [](std::uint64_t value, int width) {
		const int shift = 64 - width;
		return std::int64_t(value << shift) >> shift;
	};
	const int width = code == ScalarCode::U8 || code == ScalarCode::S8     ? 8
	                : code == ScalarCode::U16 || code == ScalarCode::S16   ? 16
	                : code == ScalarCode::U32 || code == ScalarCode::S32   ? 32
	                                                                       : 64;
	const std::uint64_t mask = width == 64 ? ~std::uint64_t{0} : (std::uint64_t{1} << width) - 1;
	switch (code) {
		case ScalarCode::U8:
		case ScalarCode::U16:
		case ScalarCode::U32:
		case ScalarCode::U64: {
			const auto value = *bits, step = facts.step;
			next = up ? (mask - value < step ? mask : value + step) : (value < step ? 0 : value - step);
			break;
		}
		case ScalarCode::S8:
		case ScalarCode::S16:
		case ScalarCode::S32:
		case ScalarCode::S64: {
			const std::int64_t value = signedOf(*bits, width), step = signedOf(facts.step, width);
			const std::int64_t high =
			    width == 64 ? std::numeric_limits<std::int64_t>::max() : (std::int64_t{1} << (width - 1)) - 1;
			const std::int64_t low = width == 64 ? std::numeric_limits<std::int64_t>::min() : -high - 1;
			// In unsigned arithmetic, for any step - a declared one may be negative,
			// or the width's own minimum, and a signed sum of those overflows. The
			// way is the step's magnitude up or down; the room is the distance to
			// the bound, which an unsigned difference holds exactly.
			const std::uint64_t magnitude = step < 0 ? std::uint64_t{0} - std::uint64_t(step) : std::uint64_t(step);
			const bool rising = step == 0 ? up : (step > 0) == up;
			std::int64_t moved = value;
			if (rising) {
				moved = magnitude > std::uint64_t(high) - std::uint64_t(value) ? high : std::int64_t(std::uint64_t(value) + magnitude);
			} else {
				moved = magnitude > std::uint64_t(value) - std::uint64_t(low) ? low : std::int64_t(std::uint64_t(value) - magnitude);
			}
			next = std::uint64_t(moved) & mask;
			break;
		}
		case ScalarCode::F32:
		case ScalarCode::F64: {
			const bool narrow = code == ScalarCode::F32;
			const double value = narrow ? double(std::bit_cast<float>(static_cast<std::uint32_t>(*bits)))
			                            : std::bit_cast<double>(*bits);
			const double step = narrow ? double(std::bit_cast<float>(static_cast<std::uint32_t>(facts.step)))
			                           : std::bit_cast<double>(facts.step);
			if (!std::isfinite(value))
				return {};
			// Decimals as shown: "0.25" has two; an exponent form keeps the
			// sum as it comes.
			const auto decimals = [](const QString& shown) {
				if (shown.contains(QLatin1Char('e')) || shown.contains(QLatin1Char('E')))
					return -1;
				const auto point = shown.indexOf(QLatin1Char('.'));
				return point < 0 ? 0 : int(shown.size() - point - 1);
			};
			const int a = decimals(text.trimmed()), b = decimals(facts.stepText());
			double moved = up ? value + step : value - step;
			QString shown;
			if (a >= 0 && b >= 0 && std::isfinite(moved))
				shown = QString::number(moved, 'f', std::min(17, std::max(a, b)));
			const auto rounded = shown.isEmpty() ? std::nullopt : bitsOf(shown, code);
			if (rounded)
				next = *rounded;
			else
				next = narrow ? std::uint64_t(std::bit_cast<std::uint32_t>(float(moved))) : std::bit_cast<std::uint64_t>(moved);
			break;
		}
		case ScalarCode::Bool: return {};
	}
	const auto ends = beyond(facts, next);
	if (up && ends == Beyond::Above)
		next = beyond(facts, *bits) == Beyond::Above ? *bits : facts.high;
	else if (up && ends == Beyond::Below)
		next = facts.low;
	else if (!up && ends == Beyond::Below)
		next = beyond(facts, *bits) == Beyond::Below ? *bits : facts.low;
	else if (!up && ends == Beyond::Above)
		next = facts.high;
	return detail::scalarEditorBits(next, code);
}

// The refusal of a typed value outside the range (E1, E2, E5-E8), said
// before anything is sent.
inline QString refusal(const Facts& facts)
{
	if (!facts.range)
		return {};
	const bool unit = !facts.unit.isEmpty();
	const auto low = facts.lowText(), high = facts.highText();
	if (facts.low == facts.high)
		return unit ? words("Enter %1 %2; no other value is allowed.").arg(low, facts.unit)
		            : words("Enter %1; no other value is allowed.").arg(low);
	if (floating(facts.number))
		return unit ? words("Enter a number from %1 to %2 %3.").arg(low, high, facts.unit)
		            : words("Enter a number from %1 to %2.").arg(low, high);
	return unit ? words("Enter a whole number from %1 to %2 %3.").arg(low, high, facts.unit)
	            : words("Enter a whole number from %1 to %2.").arg(low, high);
}

// A typed value, already parsed into the bits of its own type: empty when
// the device takes it, else the refusal. Outside means NaN too.
inline QString check(const Facts& facts, std::uint64_t bits)
{
	return beyond(facts, bits) == Beyond::Within ? QString{} : refusal(facts);
}

// An integer bound as the Watchlist's Hex form shows a value of its type
// (E3, E4): "0x", uppercase, zero-padded to the type's width, a signed
// type's two's complement; empty for a float or a bool.
inline QString hexText(std::uint64_t bits, ScalarCode code)
{
	int digits = 0;
	switch (code) {
		case ScalarCode::U8:
		case ScalarCode::S8: digits = 2; break;
		case ScalarCode::U16:
		case ScalarCode::S16: digits = 4; break;
		case ScalarCode::U32:
		case ScalarCode::S32: digits = 8; break;
		case ScalarCode::U64:
		case ScalarCode::S64: digits = 16; break;
		default: return {};
	}
	const std::uint64_t mask = digits == 16 ? ~std::uint64_t{0} : (std::uint64_t{1} << (4 * digits)) - 1;
	return QStringLiteral("0x") + QString::number(bits & mask, 16).toUpper().rightJustified(digits, QLatin1Char('0'));
}

// "0x00000064 to 0x00002710" for an integer range (E4); empty for a float's
// range or none.
inline QString rangeHex(const Facts& facts)
{
	if (!facts.range)
		return {};
	const auto low = hexText(facts.low, facts.number);
	return low.isEmpty() ? QString{} : words("%1 to %2").arg(low, hexText(facts.high, facts.number));
}

// The refusal with the bounds in hex as well, for an integer shown in Hex
// (E3): "Enter a whole number from 100 to 10000 Hz (0x00000064 to
// 0x00002710)."; without hex, or for a float, refusal(facts).
inline QString refusal(const Facts& facts, bool hex)
{
	const auto both = hex ? rangeHex(facts) : QString{};
	if (both.isEmpty())
		return refusal(facts);
	const bool unit = !facts.unit.isEmpty();
	const auto low = facts.lowText(), high = facts.highText();
	if (facts.low == facts.high) {
		const auto only = hexText(facts.low, facts.number);
		return unit ? words("Enter %1 %2 (%3); no other value is allowed.").arg(low, facts.unit, only)
		            : words("Enter %1 (%2); no other value is allowed.").arg(low, only);
	}
	return unit ? words("Enter a whole number from %1 to %2 %3 (%4).").arg(low, high, facts.unit, both)
	            : words("Enter a whole number from %1 to %2 (%3).").arg(low, high, both);
}

// A typed text checked against the range: empty when the device takes it or
// the text is no number of the type (the type's own words say that), else
// the refusal (E1, E2, E5-E8).
inline QString checkText(const Facts& facts, const QString& text, ScalarCode code)
{
	if (!facts.range)
		return {};
	const auto bits = bitsOf(text, code);
	return bits ? check(facts, *bits) : QString{};
}

// The same, its refusal with the bounds in hex too when hex (E3).
inline QString checkText(const Facts& facts, const QString& text, ScalarCode code, bool hex)
{
	if (!facts.range)
		return {};
	const auto bits = bitsOf(text, code);
	return bits && beyond(facts, *bits) != Beyond::Within ? refusal(facts, hex) : QString{};
}

// Every scalar or enum value inside a type, in the type's order, with what its
// device declares: visit(rowPath, facts, offset, leafType), rowPath as a table
// names its rows ("factor", "Calib.Phase[2]", "" for a scalar root) and offset
// where the value starts in the type's wire bytes. endpoint is the path the
// values hang from ("control/Scale"). At most budget values are looked at, so
// a request with a long array stays quick.
template<class Visit>
void forEachValue(const runtime::RuntimeSchema& schema, const QString& endpoint, TypeId root, Visit&& visit,
                  int budget = 4096)
{
	const std::function<void(TypeId, const QString&, std::uint32_t, int)> walk =
	    [&](TypeId id, const QString& row, std::uint32_t offset, int depth) {
		    if (budget <= 0 || depth > 32)
			    return;
		    const auto* type = schema.type(id);
		    if (!type)
			    return;
		    if (type->kind == TypeKind::Scalar || type->kind == TypeKind::Enum) {
			    --budget;
			    const QString full = row.isEmpty()                    ? endpoint
			                         : row.startsWith(QLatin1Char('[')) ? endpoint + row
			                                                            : endpoint + QLatin1Char('.') + row;
			    const auto utf8 = full.toUtf8();
			    visit(row, facts(schema, std::string_view(utf8.constData(), std::size_t(utf8.size()))), offset, id);
			    return;
		    }
		    if (type->kind == TypeKind::Struct) {
			    for (const auto& member : schema.members(id)) {
				    const auto name = QString::fromUtf8(member.name.data(), qsizetype(member.name.size()));
				    walk(member.typeId, row.isEmpty() ? name : row + QLatin1Char('.') + name, offset + member.wireOffset,
				         depth + 1);
			    }
			    return;
		    }
		    if (type->kind == TypeKind::Array) {
			    const auto* element = schema.type(type->relatedTypeId);
			    if (!element)
				    return;
			    for (std::uint32_t i = 0; i < type->elementCount && budget > 0; ++i)
				    walk(type->relatedTypeId, row + QStringLiteral("[%1]").arg(i), offset + i * element->wireBytes,
				         depth + 1);
		    }
	    };
	walk(root, QString{}, 0, 0);
}

// The values of forEachValue whose default the device declares.
template<class Visit>
void forEachDefault(const runtime::RuntimeSchema& schema, const QString& endpoint, TypeId root, Visit&& visit,
                    int budget = 4096)
{
	forEachValue(
	    schema, endpoint, root,
	    [&](const QString& row, const Facts& found, std::uint32_t offset, TypeId id) {
		    if (!found.defaultText.isEmpty())
			    visit(row, found, offset, id);
	    },
	    budget);
}

// The first value in bytes, a value of type root, outside its device's range
// (VL-3b): its row ("factor", "" for a scalar root), its text and the words
// that refuse it; found false when every value is inside, or declares none.
struct Outside {
	bool found = false;
	QString row, text, refusal;
};

inline Outside firstOutside(const runtime::RuntimeSchema& schema, const QString& endpoint, TypeId root,
                            std::span<const std::byte> bytes, int budget = 4096)
{
	Outside out;
	forEachValue(
	    schema, endpoint, root,
	    [&](const QString& row, const Facts& found, std::uint32_t offset, TypeId leaf) {
		    if (out.found || !found.range)
			    return;
		    const auto* type = schema.type(leaf);
		    if (!type || type->kind != TypeKind::Scalar || std::size_t(offset) + type->wireBytes > bytes.size())
			    return;
		    const auto bits = littleEndian(bytes.subspan(offset, type->wireBytes));
		    if (beyond(found, bits) != Beyond::Within)
			    out = {true, row, detail::scalarEditorBits(bits, type->scalarCode), refusal(found)};
	    },
	    budget);
	return out;
}

// The device's defaults written over a value's wire bytes (little-endian, as
// the wire carries them); every value it declares none for keeps its bytes.
inline void writeDefaults(const runtime::RuntimeSchema& schema, const QString& endpoint, TypeId root,
                          std::span<std::byte> out)
{
	forEachDefault(schema, endpoint, root, [&](const QString&, const Facts& found, std::uint32_t offset, TypeId leaf) {
		const auto* type = schema.type(leaf);
		const auto* scalar = type && type->kind == TypeKind::Enum ? schema.type(type->relatedTypeId) : type;
		if (!type || !scalar || scalar->kind != TypeKind::Scalar || type->wireBytes > 8 ||
		    std::size_t(offset) + type->wireBytes > out.size())
			return;
		const auto bits = scalar->scalarCode == ScalarCode::Bool
		                      ? std::optional<std::uint64_t>(found.defaultText == QLatin1String("true") ? 1 : 0)
		                      : bitsOf(found.defaultText, scalar->scalarCode);
		if (!bits)
			return;
		for (std::uint32_t i = 0; i < type->wireBytes; ++i)
			out[offset + i] = std::byte((*bits >> (8 * i)) & 0xffu);
	});
}

// A value and its unit, spoken (A1): "312.4 V"; the value alone without one.
// Q2 (VL-3): a number typed with the value's declared unit after it,
// "2500 Hz" or "2500Hz": the text without it - the exact unit, case and
// all, after at most one space, before it a digit, a hex digit or "." - or
// empty when the text does not end so. A caller tries the text as typed
// first, so a hex "0x1B" keeps its B. ValueCell.qml's withoutUnit says the
// same in QML.
inline QString withoutUnit(const QString& text, const QString& unit)
{
	if (unit.isEmpty() || text.size() <= unit.size() || !text.endsWith(unit))
		return {};
	auto bare = text.left(text.size() - unit.size());
	if (bare.endsWith(QLatin1Char(' ')))
		bare.chop(1);
	if (bare.isEmpty())
		return {};
	const auto last = bare.back();
	const bool digit = (last >= QLatin1Char('0') && last <= QLatin1Char('9')) ||
	                   (last >= QLatin1Char('a') && last <= QLatin1Char('f')) ||
	                   (last >= QLatin1Char('A') && last <= QLatin1Char('F')) || last == QLatin1Char('.');
	return digit ? bare : QString{};
}

inline QString spoken(const QString& value, const QString& unit)
{
	return unit.isEmpty() || value.isEmpty() ? value : words("%1 %2").arg(value, unit);
}
inline QString spoken(const QString& value, const Facts& facts)
{
	return spoken(value, facts.unit);
}
} // namespace telemetry::ux::value_limits
