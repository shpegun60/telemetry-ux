/*
 * @file PathValue.cpp
 * @brief What a path is on one device, and its readings and writes by their bits.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "PathValue.hpp"
#include "WorkbenchTypes.hpp"
#include <Telemetry/UX/PathGrammar.hpp>
#include "SchemaText.hpp"
#include "WatchFormat.hpp"
#include <QtCore/QCoreApplication>
#include <QtCore/QLocale>
#include <cmath>

namespace telemetry::ux {
namespace {
// A double holds every whole number to here.
constexpr double exact = 9007199254740991.0;

QString said(const char* text)
{
	return QCoreApplication::translate("TelemetryField", text);
}

std::uint64_t bitsOf(const WatchValueBits& value)
{
	std::uint64_t bits = 0;
	for (unsigned at = 0; at < value.size; ++at)
		bits |= std::uint64_t(std::to_integer<std::uint8_t>(value.bytes[at])) << (8 * at);
	return bits;
}

// As a person would type it.
QString typed(const PathValue& of, const QVariant& value)
{
	if (value.typeId() == QMetaType::Bool)
		return value.toBool() ? QStringLiteral("true") : QStringLiteral("false");
	if (value.typeId() == QMetaType::Double || value.typeId() == QMetaType::Float) {
		// QML's numbers are doubles: a whole one is written as an integer is.
		const double number = value.toDouble();
		return std::isfinite(number) && number == std::floor(number) && std::abs(number) <= exact
		           ? QString::number(static_cast<qint64>(number))
		           : QString::number(number, 'g', QLocale::FloatingPointShortest);
	}
	const auto text = value.toString().trimmed();
	for (auto name = of.names.cbegin(); name != of.names.cend(); ++name)
		if (name.value() == text)
			return value_limits::numberText(name.key(), of.scalar);
	return text;
}
} // namespace

WatchValueType watchType(const runtime::RuntimeSchema& schema, TypeId id)
{
	const auto* type = schema.type(id);
	if (!type || (type->kind != TypeKind::Scalar && type->kind != TypeKind::Enum) ||
	    type->wireBytes == 0 || type->wireBytes > 8) return {};
	const auto* scalar = type->kind == TypeKind::Enum ? schema.type(type->relatedTypeId) : type;
	if (!scalar || scalar->kind != TypeKind::Scalar) return {};
	WatchScalar code = WatchScalar::Unknown;
	switch (scalar->scalarCode) {
		case ScalarCode::Bool: code = WatchScalar::Boolean; break;
		case ScalarCode::U8: code = WatchScalar::U8; break;
		case ScalarCode::S8: code = WatchScalar::S8; break;
		case ScalarCode::U16: code = WatchScalar::U16; break;
		case ScalarCode::S16: code = WatchScalar::S16; break;
		case ScalarCode::U32: code = WatchScalar::U32; break;
		case ScalarCode::S32: code = WatchScalar::S32; break;
		case ScalarCode::U64: code = WatchScalar::U64; break;
		case ScalarCode::S64: code = WatchScalar::S64; break;
		case ScalarCode::F32: code = WatchScalar::F32; break;
		case ScalarCode::F64: code = WatchScalar::F64; break;
	}
	WatchValueType result{type->id, code, quint8(type->wireBytes), type->kind == TypeKind::Enum};
	return result.valid() ? result : WatchValueType{};
}

PathValue pathValue(const runtime::RuntimeSchema& schema, WatchLeaves& leaves, const QString& path)
{
	PathValue out;
	out.path = path;
	const auto utf8 = path.toUtf8();
	const std::string_view whole(utf8.constData(), std::size_t(utf8.size()));
	// The endpoint is named without what is inside it (".gain", "[3]").
	const auto parts = path_grammar::parse(path);
	const auto inside = parts ? std::size_t(parts->member.toUtf8().size()) : 0;
	const auto* endpoint = parts && schema.valid() ? schema.findEndpoint(whole.substr(0, whole.size() - inside)) : nullptr;
	const auto found = schema.valid() ? schema.limits(whole) : runtime::Result<runtime::ValueLimits>{};
	const auto refuse = [&out, &path](const char* text) {
		out.refusal = said(text).arg(path);
		return out;
	};
	if (!endpoint || !found)
		return refuse("This device has no %1.");
	if (endpoint->category != descriptor::Category::Field)
		return refuse("%1 is called, not read.");
	out.type = watchType(schema, found.value.type);
	const auto* type = schema.type(found.value.type);
	if (!out.type.valid() || !type)
		return refuse("%1 holds several values: name one of them.");
	const auto* number = type->kind == TypeKind::Enum ? schema.type(type->relatedTypeId) : type;
	out.scalar = number->scalarCode;
	const auto* root = schema.type(endpoint->typeId);
	out.fieldBytes = root ? root->wireBytes : 0;
	const auto member = parts->member.startsWith(QLatin1Char('.')) ? parts->member.mid(1) : parts->member;
	// The Watchlist reads a Field's values from one snapshot of it, at most this large:
	// a value in a larger one would be waited for and never read.
	if (!member.isEmpty() && out.fieldBytes > workbenchSnapshotBytes) {
		out.refusal = said("%1 is larger than the Watchlist reads at once (64 KiB), so it can't be watched.")
		                  .arg(path.left(path.size() - parts->member.size()));
		return out;
	}
	if (member.isEmpty()) {
		out.entry = WatchEntry::of(watch_key::whole(endpoint->id), path);
	} else {
		if (!leaves.matches(schema))
			leaves.reset(schema);
		const auto ordinal = leaves.ordinal(endpoint->typeId, member);
		const auto leaf = ordinal ? leaves.locate(endpoint->typeId, *ordinal) : std::nullopt;
		if (!leaf)
			return refuse("This device has no %1.");
		out.offset = leaf->offset;
		out.entry = WatchEntry::of(watch_key::member(endpoint->id, *ordinal), path, member, leaf->type);
	}
	out.writable = endpoint->capabilities & std::uint8_t(descriptor::Capability::Writable);
	// A value inside a Field is written with all of it.
	if (out.writable && !member.isEmpty() && out.fieldBytes > workbenchPayloadBytes) {
		out.writable = false;
		out.writeRefusal = said("%1 is larger than one write, so a value in it can't be written on its own.")
		                       .arg(path.left(path.size() - parts->member.size()));
	}
	out.facts = value_limits::factsOf(schema, found);
	if (out.type.enumeration)
		out.enumName = schema_text::typeName(schema, found.value.type);
	if (out.type.enumeration)
		for (const auto& entry : schema.enumEntries(found.value.type))
			// Of two names of one code the first declared.
			if (!out.names.contains(entry.codeBits))
				out.names.insert(entry.codeBits, schema_text::text(entry.name));
	return out;
}

ShownValue shown(const PathValue& of, const WatchValueBits& value)
{
	ShownValue out;
	const auto parts = watch_format::parts(value, WatchNumberFormat::Original, &of.names);
	out.text = parts.word.isEmpty() ? parts.code : parts.word;
	if (!value.size)
		return out;
	const auto bits = bitsOf(value);
	if (of.scalar == ScalarCode::Bool) {
		out.value = bits != 0;
		return out;
	}
	const double number = value_limits::numberOf(bits, of.scalar);
	const bool holds = value_limits::floating(of.scalar) ? std::isfinite(number) : std::abs(number) <= exact;
	if (holds)
		out.value = number;
	if (!of.type.enumeration)
		out.rounded = value_limits::rounded(of.facts, bits, of.scalar);
	out.outOfRange = !of.type.enumeration && of.facts.range &&
	                 value_limits::beyond(of.facts, bits) != value_limits::Beyond::Within;
	return out;
}

AskedValue asked(const PathValue& of, const QVariant& value)
{
	AskedValue out;
	const auto text = typed(of, value);
	// A name that is none of an enum's (typed() made a number of each that is), written
	// as the docs invite, is said in its words, not as a number that failed to parse.
	if (of.type.enumeration && !text.isEmpty() && (text.front().isLetter() || text.front() == QLatin1Char('_'))) {
		out.refusal = of.enumName.isEmpty() ? said("“%1” is not one of this value's names.").arg(text)
		                                   : said("“%1” is not one of the names of %2.").arg(text, of.enumName);
		return out;
	}
	const auto encoded = watch_format::encode(text, of.type);
	if (!encoded.error.isEmpty() || !encoded.value.size) {
		out.refusal = encoded.error.isEmpty() ? said("%1 is no value of %2.").arg(text, of.path) : encoded.error;
		return out;
	}
	if (!of.type.enumeration && of.scalar != ScalarCode::Bool)
		out.refusal = value_limits::check(of.facts, bitsOf(encoded.value));
	if (out.refusal.isEmpty())
		out.bits = encoded.value;
	return out;
}

} // namespace telemetry::ux
