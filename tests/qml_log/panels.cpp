// The panels of the log in windows. MIT.
#include "Checks.hpp"

const std::vector<std::pair<const char*, void (*)()>>& logs::panelScenarios()
{
	static const std::vector<std::pair<const char*, void (*)()>> all;
	return all;
}
