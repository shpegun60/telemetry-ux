// Writes what the device of Kinds.hpp and the training thermostat say of themselves into two files. MIT.
#include "../../../examples/training_device/Device.hpp"
#include "Kinds.hpp"
#include <integration/tcp/DeviceServer.hpp>
#include <cstdio>

template<const auto& served>
bool describe(const char* path)
{
	const auto& bytes = telemetry::integration::tcp::DeviceServer<served>::packedDescriptor;
	auto* file = std::fopen(path, "wb");
	if (!file)
		return false;
	const bool whole = std::fwrite(bytes.data(), 1, bytes.size(), file) == bytes.size();
	return std::fclose(file) == 0 && whole;
}

int main(int count, char** arguments)
{
	return count == 3 && describe<kinds::device>(arguments[1]) && describe<model>(arguments[2]) ? 0 : 1;
}
