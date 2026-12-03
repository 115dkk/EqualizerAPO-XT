// SPDX-License-Identifier: GPL-2.0-or-later
#include "VstSelfTest.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <thread>

#include "text/WideString.h"
#ifdef EAPO_VST_ISOLATED
#include "engine/FilterEngine.h"
#include "filters/IsolatedVstFilter.h"
#endif

namespace eapo::session
{
namespace
{
// ASCII JSON also avoids passing ordinary UTF-8 to JNI's Modified UTF-8 API.
void writeString(std::ostream& json, const std::string& value)
{
	json << '"';
	for (const wchar_t character : text::fromUtf8(value))
	{
		const auto code = static_cast<uint32_t>(character);
		if (code == '"' || code == '\\')
			json << '\\' << static_cast<char>(code);
		else if (code >= 0x20 && code < 0x7f)
			json << static_cast<char>(code);
		else
		{
			const auto unit = [&](uint32_t part) {
				json << "\\u" << std::hex << std::setw(4) << std::setfill('0') << part << std::dec;
			};
			if (code <= 0xffff)
				unit(code);
			else
			{
				unit(0xd800 + ((code - 0x10000) >> 10));
				unit(0xdc00 + ((code - 0x10000) & 0x3ff));
			}
		}
	}
	json << '"';
}

struct Result
{
	bool loaded = false;
	unsigned latency = 0;
	int64_t first = -1;
	double peak = 0;
	// Blocks the worker answered and blocks that fell back to the delayed dry
	// signal during this run. The fixture passes audio through, so the output
	// alone cannot tell a working plug-in from a worker that died.
	uint64_t delivered = 0;
	uint64_t missed = 0;
	std::string error;

	bool impulseAtLatency() const { return loaded && first == static_cast<int64_t>(latency); }
	// A cold worker may miss a block or two; one in ten is far beyond that.
	bool processed() const { return impulseAtLatency() && delivered > 0 && missed <= delivered / 10; }

	std::string json(const std::string& plugin) const
	{
		std::ostringstream output;
		output.imbue(std::locale::classic());
		output << std::boolalpha << std::setprecision(17) << "{\"plugin\":";
		writeString(output, plugin);
		output << ",\"loaded\":" << loaded << ",\"latencyFrames\":" << latency
			<< ",\"firstNonZeroFrame\":" << first
			<< ",\"impulseAtLatency\":" << impulseAtLatency()
			<< ",\"deliveredBlocks\":" << delivered << ",\"missedBlocks\":" << missed
			<< ",\"processed\":" << processed()
			<< ",\"peak\":" << peak << ",\"error\":";
		writeString(output, error);
		output << '}';
		return output.str();
	}
};

#ifdef EAPO_VST_ISOLATED
void run(const std::string& pluginPath, const std::string& scratchDirectory, Result& result)
{
	// Quotes are doubled by the config grammar. Line breaks/NUL cannot be tokens.
	if (pluginPath.empty() || pluginPath.find_first_of(std::string("\r\n\0", 3)) != std::string::npos)
		throw std::invalid_argument("Invalid plug-in path");
	std::string pattern = (std::filesystem::path(scratchDirectory) / "vst-selftest-XXXXXX").string();
	if (scratchDirectory.empty() || scratchDirectory.find('\0') != std::string::npos || !mkdtemp(pattern.data()))
		throw std::runtime_error("Cannot create self-test directory");
	// Retain only this run's config for diagnosis; never edit the user's config.
	const auto configPath = std::filesystem::path(pattern) / "config.txt";
	std::ofstream config(configPath);
	config << "VSTPlugin: Library \"";
	for (const char character : pluginPath)
	{
		if (character == '"') config << '"';
		config << character;
	}
	config << "\"\n";
	config.close();
	if (!config) throw std::runtime_error("Cannot write self-test configuration");

	constexpr unsigned frames = 480;
	constexpr unsigned sampleRate = 48000;
	FilterEngine engine;
	EngineSetup setup{
		.host = EngineHost::Test,
		.sampleRate = sampleRate,
		.inputChannelCount = 2,
		.realChannelCount = 2,
		.outputChannelCount = 2,
		.maxFrameCount = frames,
		.customPath = text::fromUtf8(configPath.string()),
		.deviceName = L"VST self-test",
		.connectionName = L"File",
		.deviceGuid = {}};
	const auto before = IsolatedVstFilter::blockTotals();
	engine.initialize(setup);
	std::array<std::array<double, frames>, 2> input{};
	std::array<std::array<double, frames>, 2> output{};
	double* inputs[] = {input[0].data(), input[1].data()};
	double* outputs[] = {output[0].data(), output[1].data()};
	inputs[0][0] = 1;
	uint64_t length = sampleRate;
	for (uint64_t offset = 0; offset < length; offset += frames)
	{
		engine.process(outputs, inputs, frames);
		if (offset == 0)
		{
			// The first callback commits the configuration and publishes its latency.
			result.latency = engine.getRealLatency();
			result.loaded = result.latency >= 2 * IsolatedVstFilter::quantumFor(sampleRate, frames);
			if (!result.loaded)
				result.error = "VST initialization failed; engine passed audio through";
			if (result.latency > 2 * sampleRate)
				throw std::runtime_error("Reported latency exceeds the self-test duration limit");
			length += result.latency;
		}
		for (unsigned frame = 0; frame < frames; ++frame)
			for (unsigned channel = 0; channel < 2; ++channel)
			{
				const double sample = output[channel][frame];
				if (!std::isfinite(sample)) throw std::runtime_error("Non-finite self-test output");
				if (sample != 0 && result.first < 0)
					result.first = static_cast<int64_t>(offset + frame);
				result.peak = (std::max)(result.peak, std::abs(sample));
			}
		inputs[0][0] = 0;
		// Functional check, not a deadline benchmark: let the asynchronous worker run.
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}
	const auto after = IsolatedVstFilter::blockTotals();
	result.delivered = after.delivered - before.delivered;
	result.missed = after.missed - before.missed;
	if (result.loaded && result.first != result.latency)
		result.error = "Output impulse did not occur at the reported latency";
	else if (result.loaded && !result.processed())
		result.error = "The worker answered " + std::to_string(result.delivered) + " blocks and missed "
			+ std::to_string(result.missed) + "; missed blocks pass the delayed input through";
}
#endif
}

std::string runVstSelfTest(const std::string& pluginPath, const std::string& scratchDirectory)
{
	try
	{
		Result result;
#ifdef EAPO_VST_ISOLATED
		try { run(pluginPath, scratchDirectory, result); }
		catch (const std::exception& error) { result.error = error.what(); }
		catch (...) { result.error = "Unexpected VST self-test failure"; }
#else
		(void)scratchDirectory;
		result.error = "VST host not built into this engine";
#endif
		return result.json(pluginPath);
	}
	catch (...) { return "{\"loaded\":false,\"error\":\"Cannot produce VST self-test result\"}"; }
}
}
