// Paths, with nothing of a device or of a window. MIT.
#include <Telemetry/UX/PathGrammar.hpp>
#include <cstdio>

int main()
{
	const auto parts = telemetry::ux::path_grammar::parse(QStringLiteral("device/Config.gain"));
	const bool good = parts && parts->group == QStringLiteral("device") && parts->name == QStringLiteral("Config") &&
	                  parts->member == QStringLiteral(".gain");
	std::puts(good ? "core works" : "core does not work");
	return good ? 0 : 1;
}
