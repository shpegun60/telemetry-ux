// VL-1, UX-1: the device's range, unit and default in words, over a real
// descriptor the SDK's producer writes from a Model that declares them; VL-2
// its step, in the words and in the editors' step up and down. Every
// sentence the panels will show is held here: the hint while typing, Details'
// header, a refusal before sending, a reported value outside the range, and
// the comparison in each value's own type (u64 and s64 never through a
// double, NaN outside). No window. MIT.
#include <Telemetry/UX/SchemaText.hpp>
#include <Telemetry/UX/ValueLimitsWords.hpp>
#include <telemetry/Telemetry.hpp>
#include <telemetry/descriptor/Descriptor.hpp>
#include <telemetry/runtime/RuntimeSchema.hpp>
#include <QtCore/QCoreApplication>
#include <array>
#include <bit>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace ts = telemetry;
namespace rt = telemetry::runtime;
namespace vl = telemetry::ux::value_limits;

namespace bench {
enum class Mode : std::uint8_t { Idle, Run, Fault };
struct Inner {
	std::int16_t trim = -3;
	bool armed = false;
};
struct Config {
	std::uint32_t rateHz = 1000;
	Mode mode = Mode::Run;
	bool enabled = true;
	std::array<float, 3> gains{1.0f, 2.0f, 3.0f};
	double setpoint = 0.5;
	std::uint64_t counter = 7;
	std::int64_t offset = -9;
	Inner inner{};
};
struct Plain {
	std::uint8_t level = 3;
};
inline Config config{};
inline Plain plain{};
inline float gain = 1.5f;
inline std::array<std::int16_t, 4> taps{};
inline Mode mode = Mode::Idle;
inline bool enabled = false;
inline std::uint64_t big = 0;
inline std::int8_t tiny = 0;
inline std::uint16_t fixed = 5;
// A Command's request with defaults on some of its members (UX-8).
struct Request {
	std::uint16_t delayMs = 10;
	float gain = 2.5f;
	bool armed = true;
	Mode mode = Mode::Fault;
	std::uint8_t spare = 0;
};
// Members with a step (VL-2): with a range, without one, with a unit.
struct Stepped {
	std::uint32_t rateHz = 1000;
	std::array<float, 2> gains{1.0f, 1.0f};
	std::int16_t trim = 0;
	std::uint8_t level = 250;
	double setpoint = 0.2;
};
inline Stepped stepped{};
inline float fine = 1.0f;
inline std::int32_t count = 0;
inline unsigned started = 0;
inline ts::CommandResult start(const Request&) noexcept
{
	++started;
	return ts::CommandResult::Executed;
}
} // namespace bench

template<>
struct telemetry::reflection::TypeReflection<bench::Config> {
	static constexpr auto limits = telemetry::memberLimits(
	    telemetry::range("rateHz", 100, 10000u), telemetry::unit("rateHz", "Hz"),
	    telemetry::range("gains", -1.5, 10), telemetry::unit("gains", "V/V"),
	    telemetry::range("setpoint", 0, 1.0), telemetry::unit("setpoint", "°C"),
	    telemetry::range("counter", 0u, std::numeric_limits<std::uint64_t>::max()),
	    telemetry::range("offset", std::numeric_limits<std::int64_t>::min(), 0), telemetry::defaults());
};
template<>
struct telemetry::reflection::TypeReflection<bench::Request> {
	static constexpr auto limits = telemetry::memberLimits(telemetry::range("delayMs", 1, 5000), telemetry::unit("delayMs", "ms"),
	                                                       telemetry::defaults("delayMs", "gain", "armed", "mode"));
};
template<>
struct telemetry::reflection::TypeReflection<bench::Stepped> {
	static constexpr auto limits = telemetry::memberLimits(
	    telemetry::range("rateHz", 100, 10000u), telemetry::unit("rateHz", "Hz"), telemetry::step("rateHz", 100u),
	    telemetry::range("gains", 0, 10), telemetry::unit("gains", "V/V"), telemetry::step("gains", 0.5),
	    telemetry::range("trim", -100, 100), telemetry::step("trim", 7), telemetry::step("level", 10u),
	    telemetry::unit("setpoint", "°C"), telemetry::step("setpoint", 0.1), telemetry::defaults());
};
template<>
struct telemetry::reflection::TypeReflection<bench::Inner> {
	static constexpr auto limits =
	    telemetry::memberLimits(telemetry::range("trim", -100, 100), telemetry::defaults("trim"));
};

namespace bench {
inline constexpr ts::Model model{ts::group(
    "bench", ts::field("Config", config), ts::field("Plain", plain),
    ts::field("Gain", gain).range(0, 10).unit("V/V").defaultValue(1),
    ts::field("Taps", taps).range(-512, 511).defaultValue(std::array<std::int16_t, 4>{1, 2, 3, 4}),
    ts::field("Mode", mode).defaultValue(Mode::Run), ts::field("Enabled", enabled).defaultValue(true),
    ts::field("Big", big).range(1u, std::numeric_limits<std::uint64_t>::max()).unit("counts"),
    ts::field("Tiny", std::cref(tiny)).unit("dB"), ts::field("Fixed", fixed).range(5u, 5u),
    ts::field("Stepped", stepped), ts::field("Fine", fine).range(0, 10).unit("V/V").step(0.25).defaultValue(1),
    ts::field("Count", count).step(5), ts::command<&start>("Start"))};
inline constexpr ts::descriptor::Descriptor descriptor{model};
inline constexpr auto bytes = ts::descriptor::packDescriptor<descriptor>();
} // namespace bench

namespace {
int checks = 0, failures = 0;
void same(const QString& got, const QString& want, int line)
{
	++checks;
	if (got != want) {
		++failures;
		std::printf("FAIL line %d: got \"%s\", want \"%s\"\n", line, qPrintable(got), qPrintable(want));
	}
}
void check(bool condition, const char* what, int line)
{
	++checks;
	if (!condition) {
		++failures;
		std::printf("FAIL line %d: %s\n", line, what);
	}
}
#define SAME(got, want) same((got), QStringLiteral(want), __LINE__)
#define CHECK(x) check(bool(x), #x, __LINE__)

std::uint64_t f32(float value)
{
	return std::bit_cast<std::uint32_t>(value);
}
std::uint64_t f64(double value)
{
	return std::bit_cast<std::uint64_t>(value);
}
std::uint64_t s64(std::int64_t value)
{
	return std::uint64_t(value);
}
} // namespace

int main(int argc, char** argv)
{
	QCoreApplication application(argc, argv);
	const std::span<const std::byte> input{bench::bytes};
	rt::RuntimeSchemaWorkspace sizing{{}, {}, {}, {}, {}};
	const auto required = rt::RuntimeSchema::parse(input, sizing);
	std::vector<rt::RuntimeType> types(required.requirements.types);
	std::vector<rt::RuntimeMember> members(required.requirements.members);
	std::vector<rt::RuntimeEnumEntry> enums(required.requirements.enumEntries);
	std::vector<rt::RuntimeCatalog> catalogs(required.requirements.catalogs);
	std::vector<rt::RuntimeEndpoint> endpoints(required.requirements.endpoints);
	rt::RuntimeSchemaWorkspace workspace{types, members, enums, catalogs, endpoints};
	const auto parsed = rt::RuntimeSchema::parse(input, workspace);
	CHECK(parsed);
	const auto& schema = parsed.schema;

	// A u32 with a range, a unit and a default: every sentence.
	const auto rate = vl::facts(schema, "bench/Config.rateHz");
	CHECK(!rate.empty() && rate.range && rate.hasDefault);
	SAME(rate.unit, "Hz");
	SAME(vl::rangeWords(rate), "100 to 10000 Hz");
	SAME(vl::rangeWords(rate, false), "100 to 10000");
	SAME(rate.defaultWords, "1000 Hz");
	SAME(vl::hint(rate), "Range 100 to 10000 Hz · default 1000");
	SAME(vl::headerSegments(rate).join(QStringLiteral(" · ")), "range 100 to 10000 Hz · default 1000");
	SAME(vl::refusal(rate), "Enter a whole number from 100 to 10000 Hz.");
	SAME(vl::check(rate, 20000), "Enter a whole number from 100 to 10000 Hz.");
	SAME(vl::check(rate, 100), "");
	SAME(vl::check(rate, 10000), "");
	CHECK(vl::beyond(rate, 99) == vl::Beyond::Below && vl::beyond(rate, 10001) == vl::Beyond::Above);
	SAME(vl::beyondWords(rate, vl::Beyond::Above), "Above the device's range, 100 to 10000 Hz");
	SAME(vl::beyondStatus(vl::Beyond::Below), "Below range");
	SAME(vl::spoken(QStringLiteral("2500"), rate), "2500 Hz");
	// U5: a number in a sentence with its unit - Details' "Not applied ·
	// device holds 1.5 V/V" - and nothing added to no number or no unit.
	SAME(vl::spoken(QStringLiteral("1.5"), QStringLiteral("V/V")), "1.5 V/V");
	SAME(vl::spoken(QString(), QStringLiteral("V/V")), "");
	SAME(vl::spoken(QStringLiteral("3"), QString()), "3");
	// Q2: the number before the exact declared unit, after one space or none.
	SAME(vl::withoutUnit(QStringLiteral("2500 Hz"), QStringLiteral("Hz")), "2500");
	SAME(vl::withoutUnit(QStringLiteral("2500Hz"), QStringLiteral("Hz")), "2500");
	SAME(vl::withoutUnit(QStringLiteral("0x1B B"), QStringLiteral("B")), "0x1B");
	SAME(vl::withoutUnit(QStringLiteral("2.5 kHz"), QStringLiteral("Hz")), "");
	SAME(vl::withoutUnit(QStringLiteral("2500 hz"), QStringLiteral("Hz")), "");
	SAME(vl::withoutUnit(QStringLiteral("2500  Hz"), QStringLiteral("Hz")), "");
	SAME(vl::withoutUnit(QStringLiteral("Hz"), QStringLiteral("Hz")), "");
	SAME(vl::withoutUnit(QStringLiteral("2500"), QString()), "");

	// E3 and E4 (VL-3): in the Hex form an integer's bounds are said in hex
	// too, padded to its type's width; a float's are not.
	SAME(vl::hexText(100, telemetry::ScalarCode::U32), "0x00000064");
	SAME(vl::hexText(0xFF9C, telemetry::ScalarCode::S16), "0xFF9C");
	SAME(vl::hexText(0x3F800000, telemetry::ScalarCode::F32), "");
	SAME(vl::rangeHex(rate), "0x00000064 to 0x00002710");
	SAME(vl::refusal(rate, true), "Enter a whole number from 100 to 10000 Hz (0x00000064 to 0x00002710).");
	SAME(vl::refusal(rate, false), "Enter a whole number from 100 to 10000 Hz.");
	SAME(vl::checkText(rate, QStringLiteral("0x4E20"), telemetry::ScalarCode::U32, true),
	     "Enter a whole number from 100 to 10000 Hz (0x00000064 to 0x00002710).");
	SAME(vl::checkText(rate, QStringLiteral("0x3E8"), telemetry::ScalarCode::U32, true), "");

	// A float element: its range and unit apply to every element, its
	// default is its part of the whole; floats in their shortest text.
	const auto gainOne = vl::facts(schema, "bench/Config.gains[1]");
	SAME(vl::hint(gainOne), "Range -1.5 to 10 V/V · default 2");
	SAME(vl::refusal(gainOne), "Enter a number from -1.5 to 10 V/V.");
	CHECK(vl::beyond(gainOne, f32(-1.5f)) == vl::Beyond::Within && vl::beyond(gainOne, f32(10.01f)) == vl::Beyond::Above);
	CHECK(vl::beyond(gainOne, f32(std::numeric_limits<float>::quiet_NaN())) == vl::Beyond::Outside);
	SAME(vl::beyondWords(gainOne, vl::Beyond::Outside), "Outside the device's range, -1.5 to 10 V/V");
	SAME(vl::beyondStatus(vl::Beyond::Outside), "Outside range");
	CHECK(vl::beyond(gainOne, f32(-std::numeric_limits<float>::infinity())) == vl::Beyond::Below);

	// A double with a unit that is not ASCII.
	const auto setpoint = vl::facts(schema, "bench/Config.setpoint");
	SAME(vl::hint(setpoint), "Range 0 to 1 °C · default 0.5");
	CHECK(vl::beyond(setpoint, f64(1.0000001)) == vl::Beyond::Above);

	// u64 at its top and s64 at its bottom, compared exactly.
	const auto counter = vl::facts(schema, "bench/Config.counter");
	SAME(vl::rangeWords(counter), "0 to 18446744073709551615");
	CHECK(vl::beyond(counter, std::numeric_limits<std::uint64_t>::max()) == vl::Beyond::Within);
	const auto offset = vl::facts(schema, "bench/Config.offset");
	SAME(vl::rangeWords(offset), "-9223372036854775808 to 0");
	CHECK(vl::beyond(offset, s64(std::numeric_limits<std::int64_t>::min())) == vl::Beyond::Within);
	CHECK(vl::beyond(offset, s64(1)) == vl::Beyond::Above);
	CHECK(vl::beyond(offset, s64(-1)) == vl::Beyond::Within);

	// A nested member with a signed range and a default that is negative.
	const auto trim = vl::facts(schema, "bench/Config.inner.trim");
	SAME(vl::hint(trim), "Range -100 to 100 · default -3");
	SAME(vl::refusal(trim), "Enter a whole number from -100 to 100.");
	SAME(vl::rangeHex(trim), "0xFF9C to 0x0064");
	SAME(vl::refusal(trim, true), "Enter a whole number from -100 to 100 (0xFF9C to 0x0064).");
	CHECK(vl::beyond(trim, std::uint16_t(std::int16_t(-101))) == vl::Beyond::Below);
	CHECK(vl::beyond(trim, std::uint16_t(std::int16_t(-100))) == vl::Beyond::Within);

	// A Field's own options: a float with a unit; NaN refused.
	const auto gain = vl::facts(schema, "bench/Gain");
	SAME(vl::hint(gain), "Range 0 to 10 V/V · default 1");
	SAME(vl::check(gain, f32(std::numeric_limits<float>::quiet_NaN())), "Enter a number from 0 to 10 V/V.");
	SAME(vl::check(gain, f32(10.0f)), "");

	// U4 (VL-3): a folded summary's numbers carry their units with the
	// value's path - a member's after it, an array's once after "]" - and
	// none without one; pathBelow finds a member by its offset.
	{
		const auto* config = schema.findEndpoint("bench/Config");
		const auto* configType = config ? schema.type(config->typeId) : nullptr;
		if (configType) {
			const std::vector<std::byte> zeros(configType->wireBytes, std::byte{0});
			const auto view = schema.view(config->typeId, telemetry::runtime::Input{zeros.data(), zeros.size()});
			if (view) {
				const auto withUnits = telemetry::ux::schema_text::summaryText(schema, view.value, QStringLiteral("bench/Config"));
				const auto without = telemetry::ux::schema_text::summaryText(schema, view.value);
				SAME(withUnits.left(15), "{rateHz 0 Hz, m");
				SAME(without.left(10), "{rateHz 0,");
				const auto gainsView = view.value.member(3);
				if (gainsView)
					SAME(telemetry::ux::schema_text::summaryText(schema, gainsView.value, QStringLiteral("bench/Config.gains"))
					         ,
					     "[0, 0, 0] V/V");
				else
					SAME(QStringLiteral("no gains member"), "");
			} else {
				SAME(QStringLiteral("no view of bench/Config"), "");
			}
			const auto members = schema.members(config->typeId);
			SAME(telemetry::ux::schema_text::pathBelow(schema, config->typeId, members[3].wireOffset, members[3].typeId)
			         ,
			     ".gains");
			SAME(telemetry::ux::schema_text::pathBelow(schema, config->typeId, 0, config->typeId), "");
		} else {
			SAME(QStringLiteral("no bench/Config"), "");
		}
	}

	// An array Field's default as its summary, an element's as its part.
	const auto taps = vl::facts(schema, "bench/Taps");
	SAME(taps.defaultWords, "[1, 2, 3, 4]");
	SAME(vl::hint(taps), "Range -512 to 511 · default [1, 2, 3, 4]");
	SAME(vl::hint(vl::facts(schema, "bench/Taps[2]")), "Range -512 to 511 · default 3");

	// An enum and a bool have no range; their defaults by their words.
	const auto mode = vl::facts(schema, "bench/Mode");
	CHECK(!mode.range && mode.hasDefault);
	SAME(mode.defaultWords, "Run (1)");
	SAME(vl::hint(mode), "Default Run (1)");
	SAME(vl::refusal(mode), "");
	SAME(vl::facts(schema, "bench/Enabled").defaultWords, "true");
	SAME(vl::facts(schema, "bench/Config.mode").defaultWords, "Run (1)");

	// u64 from 1 to its top, with a unit: the refusal names both bounds.
	const auto big = vl::facts(schema, "bench/Big");
	SAME(vl::refusal(big), "Enter a whole number from 1 to 18446744073709551615 counts.");
	CHECK(vl::beyond(big, 0) == vl::Beyond::Below);

	// A unit alone: no hint (the unit stands beside the value), a header
	// segment; nothing declared: nothing said.
	const auto tiny = vl::facts(schema, "bench/Tiny");
	SAME(tiny.unit, "dB");
	SAME(vl::hint(tiny), "");
	SAME(vl::headerSegments(tiny).join(QStringLiteral(" · ")), "unit dB");
	const auto level = vl::facts(schema, "bench/Plain.level");
	CHECK(level.empty());
	SAME(vl::hint(level), "");
	SAME(vl::refusal(level), "");
	SAME(vl::spoken(QStringLiteral("3"), level), "3");
	CHECK(vl::facts(schema, "bench/Nope").empty());

	// A range of one value.
	const auto fixed = vl::facts(schema, "bench/Fixed");
	SAME(vl::refusal(fixed), "Enter 5; no other value is allowed.");
	SAME(vl::refusal(fixed, true), "Enter 5 (0x0005); no other value is allowed.");
	SAME(vl::check(fixed, 5), "");

	// Text to bits in each type, as typed or shown: decimal, hex, floats and
	// their specials; nothing past the width or for text that is no number.
	using telemetry::ScalarCode;
	CHECK(vl::bitsOf(QStringLiteral("2500"), ScalarCode::U32) == std::optional<std::uint64_t>(2500));
	CHECK(vl::bitsOf(QStringLiteral(" 0x1F "), ScalarCode::U8) == std::optional<std::uint64_t>(0x1F));
	CHECK(!vl::bitsOf(QStringLiteral("256"), ScalarCode::U8));
	CHECK(!vl::bitsOf(QStringLiteral("-1"), ScalarCode::U16));
	CHECK(vl::bitsOf(QStringLiteral("-1"), ScalarCode::S16) == std::optional<std::uint64_t>(0xFFFF));
	CHECK(!vl::bitsOf(QStringLiteral("-129"), ScalarCode::S8));
	CHECK(vl::bitsOf(QStringLiteral("18446744073709551615"), ScalarCode::U64) ==
	      std::optional<std::uint64_t>(std::numeric_limits<std::uint64_t>::max()));
	CHECK(vl::bitsOf(QStringLiteral("-9223372036854775808"), ScalarCode::S64) ==
	      std::optional<std::uint64_t>(s64(std::numeric_limits<std::int64_t>::min())));
	CHECK(vl::bitsOf(QStringLiteral("0.1"), ScalarCode::F32) == std::optional<std::uint64_t>(f32(0.1f)));
	CHECK(vl::bitsOf(QStringLiteral("1e3"), ScalarCode::F64) == std::optional<std::uint64_t>(f64(1000.0)));
	CHECK(vl::bitsOf(QStringLiteral("-inf"), ScalarCode::F32) ==
	      std::optional<std::uint64_t>(f32(-std::numeric_limits<float>::infinity())));
	CHECK(vl::beyond(gain, *vl::bitsOf(QStringLiteral("NaN"), ScalarCode::F32)) == vl::Beyond::Outside);
	CHECK(!vl::bitsOf(QStringLiteral("abc"), ScalarCode::F64) && !vl::bitsOf(QStringLiteral(""), ScalarCode::U8));
	CHECK(!vl::bitsOf(QStringLiteral("1"), ScalarCode::Bool));
	SAME(vl::checkText(rate, QStringLiteral("20000"), ScalarCode::U32), "Enter a whole number from 100 to 10000 Hz.");
	SAME(vl::checkText(rate, QStringLiteral("0x3E8"), ScalarCode::U32), "");
	SAME(vl::checkText(rate, QStringLiteral("twelve"), ScalarCode::U32), "");
	SAME(vl::checkText(gain, QStringLiteral("10.5"), ScalarCode::F32), "Enter a number from 0 to 10 V/V.");
	SAME(vl::checkText(trim, QStringLiteral("-101"), ScalarCode::S16), "Enter a whole number from -100 to 100.");
	SAME(vl::checkText(level, QStringLiteral("999"), ScalarCode::U8), "");

	// UX-8: a request starts at the defaults its device declares, zero
	// elsewhere - every member visited in order, the bytes written in place.
	{
		const auto target = schema.resolvePath("bench/Start");
		CHECK(target && target.value.endpoint);
		const telemetry::TypeId request = target ? target.value.endpoint->typeId : 0;
		QStringList visited;
		vl::forEachDefault(schema, QStringLiteral("bench/Start"), request,
		                   [&](const QString& row, const vl::Facts& found, std::uint32_t, telemetry::TypeId) {
			                   visited << row + QLatin1Char('=') + found.defaultText;
		                   });
		SAME(visited.join(QStringLiteral(" ")), "delayMs=10 gain=2.5 armed=true mode=2");
		const auto* type = schema.type(request);
		std::vector<std::byte> bytes(type ? type->wireBytes : 0, std::byte{0});
		vl::writeDefaults(schema, QStringLiteral("bench/Start"), request, bytes);
		const auto view = schema.view(request, bytes);
		CHECK(view);
		const auto member = [&](const char* name) {
			const auto found = view ? view.value.member(name) : decltype(view.value.member(name)){};
			return found ? QString::fromStdString(std::string(telemetry::ux::schema_text::valueText(schema, found.value).text.toStdString()))
			             : QStringLiteral("?");
		};
		SAME(member("delayMs"), "10");
		SAME(member("gain"), "2.5");
		SAME(member("armed"), "true");
		SAME(member("mode"), "Fault (2)");
		SAME(member("spare"), "0");
	}

	// VL-2: the step said after the range, before the default, the unit once.
	const auto steppedRate = vl::facts(schema, "bench/Stepped.rateHz");
	CHECK(steppedRate.hasStep && !steppedRate.empty());
	SAME(steppedRate.stepText(), "100");
	SAME(vl::hint(steppedRate), "Range 100 to 10000 Hz · step 100 · default 1000");
	SAME(vl::headerSegments(steppedRate).join(QStringLiteral(" · ")), "range 100 to 10000 Hz · step 100 · default 1000");
	const auto steppedGain = vl::facts(schema, "bench/Stepped.gains[1]");
	SAME(vl::hint(steppedGain), "Range 0 to 10 V/V · step 0.5 · default 1");
	const auto steppedLevel = vl::facts(schema, "bench/Stepped.level");
	SAME(vl::hint(steppedLevel), "Step 10 · default 250");
	const auto steppedSetpoint = vl::facts(schema, "bench/Stepped.setpoint");
	SAME(vl::hint(steppedSetpoint), "Step 0.1 °C · default 0.2");
	SAME(vl::headerSegments(steppedSetpoint).join(QStringLiteral(" · ")), "unit °C · step 0.1 · default 0.2 °C");
	const auto fineGain = vl::facts(schema, "bench/Fine");
	SAME(vl::hint(fineGain), "Range 0 to 10 V/V · step 0.25 · default 1");
	const auto stepCount = vl::facts(schema, "bench/Count");
	SAME(vl::hint(stepCount), "Step 5");
	CHECK(!rate.hasStep);
	SAME(rate.stepText(), "");

	// The editors' step up and down, in each value's own type.
	SAME(vl::stepped(steppedRate, QStringLiteral("1000"), ScalarCode::U32, 1), "1100");
	SAME(vl::stepped(steppedRate, QStringLiteral("1000"), ScalarCode::U32, -1), "900");
	SAME(vl::stepped(steppedRate, QStringLiteral("0x3E8"), ScalarCode::U32, 1), "1100");
	// A step that would leave the range stops at its bound; one from outside
	// it that ends inside is taken as it is - the step is no grid - and none
	// ever moves against its key: down from below the range, or up from above
	// it, changes nothing; up from far below lands on the low bound.
	SAME(vl::stepped(steppedRate, QStringLiteral("9950"), ScalarCode::U32, 1), "10000");
	SAME(vl::stepped(steppedRate, QStringLiteral("150"), ScalarCode::U32, -1), "100");
	SAME(vl::stepped(steppedRate, QStringLiteral("50"), ScalarCode::U32, 1), "150");
	SAME(vl::stepped(steppedRate, QStringLiteral("50"), ScalarCode::U32, -1), "50");
	SAME(vl::stepped(steppedRate, QStringLiteral("20000"), ScalarCode::U32, 1), "20000");
	SAME(vl::stepped(steppedRate, QStringLiteral("20000"), ScalarCode::U32, -1), "10000");
	SAME(vl::stepped(steppedRate, QStringLiteral("1234"), ScalarCode::U32, 1), "1334");
	// Without a range an integer saturates at its width.
	SAME(vl::stepped(steppedLevel, QStringLiteral("250"), ScalarCode::U8, 1), "255");
	SAME(vl::stepped(steppedLevel, QStringLiteral("5"), ScalarCode::U8, -1), "0");
	const auto steppedTrim = vl::facts(schema, "bench/Stepped.trim");
	SAME(vl::stepped(steppedTrim, QStringLiteral("0"), ScalarCode::S16, 1), "7");
	SAME(vl::stepped(steppedTrim, QStringLiteral("-98"), ScalarCode::S16, -1), "-100");
	SAME(vl::stepped(steppedTrim, QStringLiteral("-120"), ScalarCode::S16, 1), "-100");
	SAME(vl::stepped(stepCount, QStringLiteral("2147483645"), ScalarCode::S32, 1), "2147483647");
	SAME(vl::stepped(stepCount, QStringLiteral("-2147483646"), ScalarCode::S32, -1), "-2147483648");
	// A step the SDK refuses to declare (zero or negative) and one at the width's own
	// minimum are still held in range with no signed overflow: up by a negative
	// step goes down, and the minimum's magnitude is taken in unsigned arithmetic.
	{
		vl::Facts wide;
		wide.hasStep = true;
		wide.number = ScalarCode::S64;
		wide.step = std::uint64_t(std::int64_t{-5});
		SAME(vl::stepped(wide, QStringLiteral("0"), ScalarCode::S64, 1), "-5");
		SAME(vl::stepped(wide, QStringLiteral("0"), ScalarCode::S64, -1), "5");
		SAME(vl::stepped(wide, QStringLiteral("9223372036854775805"), ScalarCode::S64, -1), "9223372036854775807");
		wide.step = std::uint64_t(std::numeric_limits<std::int64_t>::min());
		SAME(vl::stepped(wide, QStringLiteral("0"), ScalarCode::S64, 1), "-9223372036854775808");
		SAME(vl::stepped(wide, QStringLiteral("0"), ScalarCode::S64, -1), "9223372036854775807");
		SAME(vl::stepped(wide, QStringLiteral("-5"), ScalarCode::S64, -1), "9223372036854775803");
		wide.step = std::uint64_t(std::numeric_limits<std::int64_t>::max());
		SAME(vl::stepped(wide, QStringLiteral("-2"), ScalarCode::S64, 1), "9223372036854775805");
		SAME(vl::stepped(wide, QStringLiteral("2"), ScalarCode::S64, -1), "-9223372036854775805");
	}
	// Floats in the decimals the text and the step show, never 0.30000000000000004.
	SAME(vl::stepped(steppedGain, QStringLiteral("1"), ScalarCode::F32, 1), "1.5");
	SAME(vl::stepped(steppedGain, QStringLiteral("9.8"), ScalarCode::F32, 1), "10");
	SAME(vl::stepped(fineGain, QStringLiteral("0.1"), ScalarCode::F32, 1), "0.35");
	SAME(vl::stepped(steppedSetpoint, QStringLiteral("0.2"), ScalarCode::F64, 1), "0.3");
	SAME(vl::stepped(steppedSetpoint, QStringLiteral("0.3"), ScalarCode::F64, -1), "0.2");
	SAME(vl::stepped(steppedSetpoint, QStringLiteral("1e-3"), ScalarCode::F64, 1), "0.101");
	// Nothing to step: no step declared, a text that is no number, another type.
	SAME(vl::stepped(rate, QStringLiteral("1000"), ScalarCode::U32, 1), "");
	SAME(vl::stepped(stepCount, QStringLiteral("abc"), ScalarCode::S32, 1), "");
	SAME(vl::stepped(stepCount, QStringLiteral("1"), ScalarCode::U32, 1), "");
	SAME(vl::stepped(steppedSetpoint, QStringLiteral("inf"), ScalarCode::F64, 1), "");

	// VL-3b: the first value of a request outside its device's range.
	{
		const auto target = schema.resolvePath("bench/Start");
		const telemetry::TypeId request = target ? target.value.endpoint->typeId : 0;
		const auto* type = schema.type(request);
		std::vector<std::byte> bytes(type ? type->wireBytes : 0, std::byte{0});
		vl::writeDefaults(schema, QStringLiteral("bench/Start"), request, bytes);
		CHECK(!vl::firstOutside(schema, QStringLiteral("bench/Start"), request, bytes).found);
		bytes[0] = std::byte{0x70};
		bytes[1] = std::byte{0x17}; // delayMs 6000, past 1 to 5000 ms
		const auto outside = vl::firstOutside(schema, QStringLiteral("bench/Start"), request, bytes);
		CHECK(outside.found);
		SAME(outside.row, "delayMs");
		SAME(outside.text, "6000");
		SAME(outside.refusal, "Enter a whole number from 1 to 5000 ms.");
	}

	// DE-2: the Range column's words. An end at the type's own is left out,
	// compared in the value's own type; a zero lower end of an unsigned type
	// is a limit like any other.
	{
		using telemetry::ScalarCode;
		const auto shorter = [](ScalarCode code, std::uint64_t low, std::uint64_t high) {
			vl::Facts facts;
			facts.range = true;
			facts.number = code;
			facts.low = low;
			facts.high = high;
			facts.unit = QStringLiteral("V");
			return vl::rangeShort(facts);
		};
		SAME(vl::rangeShort(vl::Facts{}), "");
		SAME(shorter(ScalarCode::U8, 0, 255), "");
		SAME(shorter(ScalarCode::U8, 0, 254), "0 to 254");
		SAME(shorter(ScalarCode::U8, 1, 255), "\u2265 1");
		SAME(shorter(ScalarCode::U16, 0, 65535), "");
		SAME(shorter(ScalarCode::U16, 0, 300), "0 to 300");
		SAME(shorter(ScalarCode::U16, 5, 65535), "\u2265 5");
		SAME(shorter(ScalarCode::S16, 0x8000, 0x7FFF), "");
		SAME(shorter(ScalarCode::S16, 0x8000, 300), "\u2264 300");
		SAME(shorter(ScalarCode::S16, 0, 0x7FFF), "\u2265 0");
		SAME(shorter(ScalarCode::S32, 0x80000000u, 0x7FFFFFFFu), "");
		SAME(shorter(ScalarCode::S32, 0x80000000u, 0), "\u2264 0");
		SAME(shorter(ScalarCode::S32, 0x80000001u, 0x7FFFFFFFu), "\u2265 -2147483647");
		SAME(shorter(ScalarCode::U32, 0, 0xFFFFFFFFu), "");
		SAME(shorter(ScalarCode::U32, 0, 0xFFFFFFFEu), "0 to 4294967294");
		SAME(shorter(ScalarCode::U64, 0, ~std::uint64_t{0}), "");
		SAME(shorter(ScalarCode::U64, 0, ~std::uint64_t{0} - 1), "0 to 18446744073709551614");
		SAME(shorter(ScalarCode::U64, 1, ~std::uint64_t{0}), "\u2265 1");
		SAME(shorter(ScalarCode::S64, 0x8000000000000000u, 0x7FFFFFFFFFFFFFFFu), "");
		constexpr auto most = std::numeric_limits<float>::max();
		SAME(shorter(ScalarCode::F32, f32(-most), f32(most)), "");
		SAME(shorter(ScalarCode::F32, f32(-most), f32(100)), "\u2264 100");
		SAME(shorter(ScalarCode::F32, f32(0), f32(most)), "\u2265 0");
		SAME(shorter(ScalarCode::F32, f32(0), f32(100)), "0 to 100");
		constexpr auto wide = std::numeric_limits<double>::max();
		SAME(shorter(ScalarCode::F64, f64(-wide), f64(wide)), "");
		SAME(shorter(ScalarCode::F64, f64(-most), f64(most)), "-3.4028234663852886e+38 to 3.4028234663852886e+38");
	}

	std::printf("Value limits checks=%d failures=%d warnings=0\n", checks, failures);
	return failures == 0 ? 0 : 1;
}
