/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include <algorithm>
#include <bit>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <unistd.h>
#include <vector>

#include "Tests/TestHarness.h"
#include "engine/FilterEngine.h"
#include "filters/IsolatedVstFilter.h"
#include "services/logging/Logging.h"
#include "text/WideString.h"
#include "vst/isolated/IsolatedVstHost.h"
#include "vst/isolated/EditSession.h"
#include "vst/isolated/StateCodec.h"

namespace allocation_gate
{
void begin() noexcept;
size_t end() noexcept;
}

namespace
{
using namespace eapo::vst::isolated;
using Clock = std::chrono::steady_clock;
constexpr unsigned quantum = 240;
constexpr unsigned channels = 6;

// The callers pass std::getenv("NAME") with the name written out, which is
// the form Test-SourceSync.ps1 matches against docs/EnvironmentVariables.md.
std::string configuredPath(const char* value, const std::string& fallback)
{
	return value && *value ? value : fallback;
}

std::string workerPath()
{
	return configuredPath(std::getenv("EAPO_XT_VST_WORKER"), EAPO_VST_TEST_PREFIX "/libexec/vst-audio-worker");
}

std::string fixturePath(bool vst3)
{
	return vst3 ? configuredPath(std::getenv("EAPO_XT_VST_TEST_VST3"), EAPO_VST_TEST_PREFIX "/share/vst-audio/fixtures/Matrix.vst3")
		: configuredPath(std::getenv("EAPO_XT_VST_TEST_VST2"), EAPO_VST_TEST_PREFIX "/share/vst-audio/fixtures/libvst_audio_testplugin.so");
}

RuntimeLocations locations()
{
	return {workerPath(), {}, {}, {}};
}

void configureRuntime()
{
	setRuntimeLocations(locations());
}

VSTPluginCommand commandFor(bool vst3, const std::wstring& extra = {})
{
	return VSTPluginCommand::parse(L"Library \"" + text::fromUtf8(fixturePath(vst3)) + L"\" " + extra);
}

class TemporaryFile
{
public:
	TemporaryFile()
	{
		const char* directory = std::getenv("TMPDIR");
		if (!directory || !*directory)
			throw std::runtime_error("set TMPDIR to a writable test scratch directory");
		std::string pattern = std::string(directory) + "/eapo-vst-test-XXXXXX";
		const int descriptor = mkstemp(pattern.data());
		if (descriptor < 0)
			throw std::runtime_error("cannot create temporary test file");
		close(descriptor);
		path = std::move(pattern);
	}
	~TemporaryFile() { std::remove(path.c_str()); }
	TemporaryFile(const TemporaryFile&) = delete;
	TemporaryFile& operator=(const TemporaryFile&) = delete;
	std::string path;
};

class LogCapture
{
public:
	LogCapture()
	{
		stream = std::fopen(file.path.c_str(), "w");
		if (!stream)
			throw std::runtime_error("cannot open test log");
		Logging::set(stream, false, true, false);
	}
	~LogCapture()
	{
		Logging::set(stderr, false, true, false);
		std::fclose(stream);
	}
	LogCapture(const LogCapture&) = delete;
	LogCapture& operator=(const LogCapture&) = delete;
	std::string contents() const
	{
		std::fflush(stream);
		std::ifstream input(file.path);
		return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
	}

private:
	TemporaryFile file;
	FILE* stream = nullptr;
};

class EnvironmentValue
{
public:
	EnvironmentValue(const char* key, const char* value) : name(key)
	{
		if (const char* old = std::getenv(key))
		{
			previous = old;
			present = true;
		}
		setenv(key, value, 1);
	}
	~EnvironmentValue()
	{
		if (present)
			setenv(name.c_str(), previous.c_str(), 1);
		else
			unsetenv(name.c_str());
	}
	EnvironmentValue(const EnvironmentValue&) = delete;
	EnvironmentValue& operator=(const EnvironmentValue&) = delete;

private:
	std::string name;
	std::string previous;
	bool present = false;
};

struct Planes
{
	Planes(unsigned count, unsigned frames) : samples(count, std::vector<double>(frames)), pointers(count)
	{
		for (unsigned channel = 0; channel < count; ++channel)
			pointers[channel] = samples[channel].data();
	}
	std::vector<std::vector<double>> samples;
	std::vector<double*> pointers;
};

std::vector<std::wstring> channelNames(unsigned count)
{
	std::vector<std::wstring> result;
	for (unsigned channel = 0; channel < count; ++channel)
		result.push_back(std::to_wstring(channel + 1));
	return result;
}

unsigned initialize(test::Harness& harness, IsolatedVstFilter& filter, unsigned count = channels)
{
	const auto names = channelNames(count);
	harness.require(filter.initialize(48000, quantum, names) == names, "channel selection stays unchanged");
	std::vector<unsigned> input(count, 0);
	std::vector<unsigned> output(count, 0);
	filter.reportLatency(input, output);
	for (unsigned latency : output)
		harness.requireEqual(latency, 2 * quantum + 64, "adapter, depth and fixture latency are reported");
	return output.front();
}

// Binary fractions keep the fixture's f32 arithmetic exact.
double signal(unsigned channel, size_t frame, bool impulse)
{
	if (impulse)
		return frame == 3 * quantum && channel % 6 == 0 ? 1.0 : 0.0;
	return static_cast<double>(1 + (frame * 17 + channel * 29) % 101) / 256.0;
}

double matrix(unsigned channel, size_t frame, double width, bool impulse, unsigned count)
{
	const unsigned first = channel / 6 * 6;
	const double left = signal(first, frame, impulse);
	const double right = first + 1 < count ? signal(first + 1, frame, impulse) : 0.0;
	switch (channel % 6)
	{
	case 0: return left;
	case 1: return right;
	case 2:
	case 3: return (left + right) * 0.5;
	case 4: return left * 0.5 * width;
	default: return right * 0.5 * width;
	}
}

void checkSignal(test::Harness& harness, IsolatedVstFilter& filter, unsigned latency,
	bool randomCallbacks, double width = 1.0, bool impulse = false, unsigned count = channels)
{
	const unsigned length = 14 * quantum;
	Planes input(count, quantum);
	Planes output(count, quantum);
	bool exact = true;
	size_t firstImpulse = length;
	uint32_t random = 0x56dbea50;
	unsigned offset = 0;
	while (offset < length)
	{
		random = random * 1664525u + 1013904223u;
		const unsigned frames = (std::min)(randomCallbacks ? 1 + random % quantum : quantum, length - offset);
		for (unsigned channel = 0; channel < count; ++channel)
			for (unsigned frame = 0; frame < frames; ++frame)
				input.samples[channel][frame] = signal(channel, offset + frame, impulse);
		filter.process(output.pointers.data(), input.pointers.data(), frames);
		for (unsigned channel = 0; channel < count; ++channel)
		{
			for (unsigned frame = 0; frame < frames; ++frame)
			{
				const size_t absolute = offset + frame;
				const double expected = absolute < latency ? 0.0 : matrix(channel, absolute - latency, width, impulse, count);
				exact &= std::bit_cast<uint64_t>(output.samples[channel][frame]) == std::bit_cast<uint64_t>(expected);
				if (impulse && channel == 0 && output.samples[channel][frame] != 0.0)
					firstImpulse = (std::min)(firstImpulse, absolute);
			}
		}
		offset += frames;
		// Functional checks deliberately give the worker time between callbacks.
		// Case 9 measures actual real-time deadlines separately.
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}
	harness.expect(exact, "fixture matrix output matches every sample at the reported latency");
	if (impulse)
		harness.expectEqual(firstImpulse, size_t{3 * quantum + latency}, "impulse lands at reported latency");
}

std::wstring base64(const std::vector<uint8_t>& bytes)
{
	constexpr wchar_t alphabet[] = L"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	std::wstring result;
	for (size_t offset = 0; offset < bytes.size(); offset += 3)
	{
		const size_t remaining = bytes.size() - offset;
		const uint32_t value = static_cast<uint32_t>(bytes[offset]) << 16
			| (remaining > 1 ? static_cast<uint32_t>(bytes[offset + 1]) << 8 : 0)
			| (remaining > 2 ? bytes[offset + 2] : 0);
		result.push_back(alphabet[(value >> 18) & 63]);
		result.push_back(alphabet[(value >> 12) & 63]);
		result.push_back(remaining > 1 ? alphabet[(value >> 6) & 63] : L'=');
		result.push_back(remaining > 2 ? alphabet[value & 63] : L'=');
	}
	return result;
}

std::set<pid_t> workerChildren()
{
	std::set<pid_t> result;
	// This Android kernel does not expose task/<tid>/children. Read PPid from
	// visible process status files instead, and only select our own worker.
	for (const auto& entry : std::filesystem::directory_iterator("/proc"))
	{
		const std::string name = entry.path().filename().string();
		if (name.empty() || name.find_first_not_of("0123456789") != std::string::npos)
			continue;
		std::ifstream status(entry.path() / "status");
		std::string line;
		pid_t parent = 0;
		while (std::getline(status, line))
		{
			if (line.starts_with("PPid:"))
			{
				parent = static_cast<pid_t>(std::stol(line.substr(5)));
				break;
			}
		}
		if (parent != getpid())
			continue;
		std::ifstream command(entry.path() / "cmdline");
		std::string executable;
		std::getline(command, executable, '\0');
		std::error_code error;
		if (!executable.empty() && std::filesystem::equivalent(executable, workerPath(), error))
			result.insert(static_cast<pid_t>(std::stol(name)));
	}
	return result;
}

std::set<pid_t> childProcesses()
{
	std::set<pid_t> children;
	// Include zombies, whose cmdline is empty; do not depend on the worker name.
	for (const auto& entry : std::filesystem::directory_iterator("/proc"))
	{
		const std::string name = entry.path().filename().string();
		if (name.empty() || name.find_first_not_of("0123456789") != std::string::npos)
			continue;
		std::ifstream status(entry.path() / "status");
		std::string line;
		while (std::getline(status, line))
		{
			if (line.starts_with("PPid:"))
			{
				if (std::stol(line.substr(5)) == getpid())
					children.insert(static_cast<pid_t>(std::stol(name)));
				break;
			}
		}
	}
	return children;
}

void requireChildrenReaped(test::Harness& harness, const std::set<pid_t>& before)
{
	// vst-audio reaps asynchronously. Observe for two seconds without waitpid.
	const auto deadline = Clock::now() + std::chrono::seconds(2);
	while (childProcesses() != before && Clock::now() < deadline)
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	const auto after = childProcesses();
	for (const pid_t child : after)
	{
		if (before.contains(child))
			continue;
		std::ifstream status("/proc/" + std::to_string(child) + "/status");
		std::string line;
		while (std::getline(status, line))
			if (line.starts_with("Name:") || line.starts_with("State:") || line.starts_with("PPid:"))
				std::printf("EDIT_REMAINING_CHILD %d %s\n", child, line.c_str());
	}
	harness.require(after == before, "edit session leaves no child after the two-second reap deadline");
}

std::wstring latencyState(bool vst3, uint8_t mode)
{
	if (!vst3)
		return base64({1, mode});
	// vst-audio's version-1 state envelope: "SSV3", version byte, then
	// little-endian u32 length + bytes for the component and controller.
	// Both Matrix states are {1, mode}; modes 7/8 report 128 instead of 64.
	return base64({'S', 'S', 'V', '3', 1, 2, 0, 0, 0, 1, mode, 2, 0, 0, 0, 1, mode});
}

void checkConfiguredLatencyAndDryImpulse(test::Harness& harness, const VSTPluginCommand& command,
	unsigned callbackFrames, unsigned pluginLatency, const char* label)
{
	IsolatedVstFilter filter(command);
	const auto names = channelNames(channels);
	harness.require(filter.initialize(48000, callbackFrames, names) == names, "latency fixture keeps the channel selection");
	const unsigned blockQuantum = IsolatedVstFilter::quantumFor(48000, callbackFrames);
	// The C ABI's default block geometry has depth 1. Do not process a warm-up
	// block: initialize must see restore/set-parameter latency before any audio.
	const unsigned expectedLatency = blockQuantum + blockQuantum + pluginLatency;
	const std::vector<unsigned> inputLatency(channels, 0);
	std::vector<unsigned> outputLatency(channels, 0);
	filter.reportLatency(inputLatency, outputLatency);
	for (const unsigned latency : outputLatency)
		harness.requireEqual(latency, expectedLatency, "control-thread latency includes the final plugin report on every output");
	harness.expectEqual(filter.missedBlocks(), uint64_t{0}, "initialization submits no audio blocks");

	const auto children = workerChildren();
	harness.requireEqual(children.size(), size_t{1}, "latency fixture has exactly one child worker");
	harness.requireEqual(kill(*children.begin(), SIGKILL), 0, "kill the latency fixture before submitting audio");

	// The fixture's test modes change its advertised latency, not its DSP
	// delay. Only dry fallback is tested here; each channel has its own impulse
	// position and exact binary amplitude to catch both timing and mapping bugs.
	const unsigned impulseFrame = 5 * blockQuantum + 17;
	const unsigned length = impulseFrame + channels * 3 + expectedLatency + 2 * blockQuantum;
	Planes input(channels, callbackFrames);
	Planes output(channels, callbackFrames);
	std::vector<unsigned> firstImpulse(channels, length);
	bool exact = true;
	for (unsigned offset = 0; offset < length;)
	{
		const unsigned frames = (std::min)(callbackFrames, length - offset);
		for (unsigned channel = 0; channel < channels; ++channel)
			for (unsigned frame = 0; frame < frames; ++frame)
				input.samples[channel][frame] = offset + frame == impulseFrame + channel * 3
					? (channel + 1) / 8.0 : 0.0;
		filter.process(output.pointers.data(), input.pointers.data(), frames);
		for (unsigned channel = 0; channel < channels; ++channel)
		{
			for (unsigned frame = 0; frame < frames; ++frame)
			{
				const unsigned absolute = offset + frame;
				const double expected = absolute == impulseFrame + channel * 3 + expectedLatency
					? (channel + 1) / 8.0 : 0.0;
				const double actual = output.samples[channel][frame];
				exact &= std::bit_cast<uint64_t>(actual) == std::bit_cast<uint64_t>(expected);
				if (actual != 0.0)
					firstImpulse[channel] = (std::min)(firstImpulse[channel], absolute);
			}
		}
		offset += frames;
	}
	harness.expectEqual(filter.missedBlocks(), static_cast<uint64_t>(length / blockQuantum), "every submitted quantum misses after worker death");
	harness.expect(exact, "dry fallback preserves every impulse and zero sample bit-exactly at the reported delay");
	for (unsigned channel = 0; channel < channels; ++channel)
		harness.expectEqual(firstImpulse[channel], impulseFrame + channel * 3 + outputLatency[channel], "dry impulse position matches reportLatency exactly");
	std::printf("ISOLATED_VST_LATENCY case=%s callback=%u quantum=%u depth=1 plugin=%u reported=%u impulseIn=%u impulseOut=%u missed=%llu\n",
		label, callbackFrames, blockQuantum, pluginLatency, outputLatency.front(), impulseFrame, firstImpulse.front(),
		static_cast<unsigned long long>(filter.missedBlocks()));
}
}

TEST_CASE(IsolatedVstTests, case2FixturesAndImpulse)
{
	configureRuntime();
	for (const bool vst3 : {false, true})
	{
		for (const bool random : {false, true})
		{
			IsolatedVstFilter filter(commandFor(vst3));
			const unsigned latency = initialize(harness, filter);
			checkSignal(harness, filter, latency, random);
			IsolatedVstFilter impulseFilter(commandFor(vst3));
			const unsigned impulseLatency = initialize(harness, impulseFilter);
			checkSignal(harness, impulseFilter, impulseLatency, random, 1.0, true);
		}
	}
}

TEST_CASE(IsolatedVstTests, case2RoundUpAndPadding)
{
	configureRuntime();
	IsolatedVstFilter filter(commandFor(true));
	const unsigned latency = initialize(harness, filter, 7);
	checkSignal(harness, filter, latency, true, 1.0, false, 7);
	std::vector<unsigned> input{10, 30, 500, 600, 700, 800, 90};
	std::vector<unsigned> output(7, 0);
	filter.reportLatency(input, output);
	for (unsigned channel = 0; channel < 6; ++channel)
		harness.expectEqual(output[channel], latency + 30, "matrix output derives from its two inputs only");
	harness.expectEqual(output[6], latency + 90, "rounded-up instance derives from its unpadded input");
}

TEST_CASE(IsolatedVstTests, case3ChunkDataRoundTrip)
{
	configureRuntime();
	// The stock fixture omits Width from its chunk unless this test switch is set.
	const EnvironmentValue stateWidth("VST_AUDIO_TEST_STATE_WIDTH", "1");
	Host host(locations());
	auto plugin = host.load(fixturePath(true), 48000, quantum, 10000);
	const auto parameters = plugin.parameters();
	const auto width = std::find_if(parameters.begin(), parameters.end(), [](const Parameter& value) { return value.name == "Width"; });
	harness.require(width != parameters.end(), "fixture exposes Width");
	plugin.setParameter(width->id, 0.25);
	const auto state = plugin.saveState();
	harness.require(!state.empty(), "state is nonempty");
	IsolatedVstFilter named(commandFor(true, L"Width 0.25"));
	checkSignal(harness, named, initialize(harness, named), false, 0.25);
	IsolatedVstFilter restored(commandFor(true, L"ChunkData \"" + base64(state) + L"\""));
	checkSignal(harness, restored, initialize(harness, restored), true, 0.25);
}

TEST_CASE(IsolatedVstTests, case3Vst2RestoredLatencyAndDryImpulse)
{
	configureRuntime();
	for (const unsigned frames : {96u, 480u})
	{
		checkConfiguredLatencyAndDryImpulse(harness, commandFor(false), frames, 64, "VST2-default");
		checkConfiguredLatencyAndDryImpulse(harness,
			commandFor(false, L"ChunkData \"" + latencyState(false, 8) + L"\""), frames, 128, "VST2-state8");
	}
}

TEST_CASE(IsolatedVstTests, case3Vst3RestoredLatencyAndDryImpulse)
{
	configureRuntime();
	const EnvironmentValue stateLatency("VST_AUDIO_TEST_STATE_LATENCY", "1");
	for (const unsigned frames : {96u, 480u})
	{
		checkConfiguredLatencyAndDryImpulse(harness, commandFor(true), frames, 64, "VST3-default");
		// Restoring mode 0 is an additional control: a restore operation alone
		// must not force 128. Mode 7 notifies; mode 8 changes latency silently.
		for (const uint8_t mode : {uint8_t{0}, uint8_t{7}, uint8_t{8}})
		{
			const char* label = mode == 0 ? "VST3-state0" : mode == 7 ? "VST3-state7" : "VST3-state8";
			checkConfiguredLatencyAndDryImpulse(harness,
				commandFor(true, L"ChunkData \"" + latencyState(true, mode) + L"\""),
				frames, mode == 0 ? 64 : 128, label);
		}
	}
}

TEST_CASE(IsolatedVstTests, case4Vst2ParameterLatencyAndDryImpulse)
{
	configureRuntime();
	const EnvironmentValue parameterLatency("VST_AUDIO_TEST_PARAMETER_LATENCY", "1");
	for (const unsigned frames : {96u, 480u})
	{
		checkConfiguredLatencyAndDryImpulse(harness, commandFor(false, L"Width 0.25"), frames, 64, "VST2-parameterLow");
		checkConfiguredLatencyAndDryImpulse(harness, commandFor(false, L"Width 0.75"), frames, 128, "VST2-parameterHigh");
		// Parameters are applied after state, so the setter's 64-frame report
		// must replace the state's 128-frame report before block info is read.
		checkConfiguredLatencyAndDryImpulse(harness,
			commandFor(false, L"ChunkData \"" + latencyState(false, 8) + L"\" Width 0.25"),
			frames, 64, "VST2-stateThenParameter");
	}
}

TEST_CASE(IsolatedVstTests, case4NamedAndUnknownParameters)
{
	configureRuntime();
	for (const bool vst3 : {false, true})
	{
		const LogCapture log;
		IsolatedVstFilter filter(commandFor(vst3, L"Width 0.5 NotAParameter 0.75"));
		const unsigned latency = initialize(harness, filter);
		const std::string message = log.contents();
		harness.expectEqual(std::count(message.begin(), message.end(), '\n'), 1, "unknown parameter logs once");
		harness.expect(message.find("NotAParameter") != std::string::npos, "unknown parameter is named");
		checkSignal(harness, filter, latency, true, 0.5);
	}
}

TEST_CASE(IsolatedVstTests, case5WorkerDeath)
{
	configureRuntime();
	IsolatedVstFilter filter(commandFor(true, L"Width 0.25"));
	const unsigned latency = initialize(harness, filter);
	Planes input(channels, quantum);
	Planes output(channels, quantum);
	size_t framePosition = 0;
	auto process = [&] {
		for (unsigned channel = 0; channel < channels; ++channel)
			for (unsigned frame = 0; frame < quantum; ++frame)
				input.samples[channel][frame] = signal(channel, framePosition + frame, false);
		filter.process(output.pointers.data(), input.pointers.data(), quantum);
		framePosition += quantum;
	};
	for (unsigned block = 0; block < 10; ++block)
	{
		process();
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}
	const auto children = workerChildren();
	harness.requireEqual(children.size(), size_t{1}, "one active worker is a child of this test process");
	harness.requireEqual(kill(*children.begin(), SIGKILL), 0, "worker is killed");
	const uint64_t before = filter.missedBlocks();
	const auto started = Clock::now();
	double worstUs = 0.0;
	double recoverySeconds = -1.0;
	bool previousMiss = false;
	bool dryExact = true;
	unsigned dryBlocks = 0;
	for (unsigned block = 0; block < 1200; ++block)
	{
		const uint64_t oldMisses = filter.missedBlocks();
		const auto callStart = Clock::now();
		process();
		worstUs = (std::max)(worstUs, std::chrono::duration<double, std::micro>(Clock::now() - callStart).count());
		if (previousMiss)
		{
			++dryBlocks;
			for (unsigned channel = 0; channel < channels; ++channel)
				for (unsigned frame = 0; frame < quantum; ++frame)
				{
					const double expected = signal(channel, framePosition - quantum + frame - latency, false);
					dryExact &= std::bit_cast<uint64_t>(output.samples[channel][frame]) == std::bit_cast<uint64_t>(expected);
				}
		}
		else if (block > 4 && recoverySeconds < 0.0)
			recoverySeconds = std::chrono::duration<double>(Clock::now() - started).count();
		previousMiss = filter.missedBlocks() != oldMisses;
		std::this_thread::sleep_until(started + std::chrono::milliseconds((block + 1) * 5));
	}
	harness.expect(dryExact && dryBlocks > 100, "every missed output block is bit-exact latency-aligned dry input");
	harness.expect(filter.missedBlocks() > before + 100, "worker outage increments missedBlocks");
	harness.expect(worstUs < 100000.0, "processing does not wait for the dead worker");
	std::printf("ISOLATED_VST_DEATH observedSeconds=6 recovered=%s recoverySeconds=%.3f dryBlocks=%u worstCallUs=%.3f\n",
		recoverySeconds < 0.0 ? "no" : "yes", recoverySeconds, dryBlocks, worstUs);
}

TEST_CASE(IsolatedVstTests, case6PassThroughFailures)
{
	for (unsigned scenario = 0; scenario < 5; ++scenario)
	{
		configureRuntime();
		auto command = commandFor(true);
		if (scenario == 0)
			setRuntimeLocations({});
		else if (scenario == 1)
			command.libraryPath += L"/missing-plugin.so";
		else if (scenario == 2)
			command = commandFor(true, L"Input stereo Output 5.1");
		else if (scenario == 3)
			command.inputChannels = {L"L", L"R"};
		else
			command.stereoInput = true;
		const LogCapture log;
		IsolatedVstFilter filter(command);
		filter.initialize(48000, quantum, channelNames(channels));
		std::vector<unsigned> latency(channels, 0);
		filter.reportLatency(latency, latency);
		harness.expect(std::all_of(latency.begin(), latency.end(), [](unsigned value) { return value == 0; }), "failed initialization adds no latency");
		Planes input(channels, quantum);
		Planes output(channels, quantum);
		for (unsigned channel = 0; channel < channels; ++channel)
			for (unsigned frame = 0; frame < quantum; ++frame)
				input.samples[channel][frame] = signal(channel, frame, false);
		filter.process(output.pointers.data(), input.pointers.data(), quantum);
		harness.expect(input.samples == output.samples, "failed initialization passes through bit-exactly");
		const auto message = log.contents();
		harness.expectEqual(std::count(message.begin(), message.end(), '\n'), 1, "one failure log line");
		harness.expect(message.find(text::toUtf8(command.libraryPath)) != std::string::npos, "failure names the plugin");
		harness.expect(message.ends_with("; passing audio through.\n"), "failure ends with pass-through policy");
	}
	configureRuntime();
}

TEST_CASE(IsolatedVstTests, case7ProcessAllocationGate)
{
	configureRuntime();
	IsolatedVstFilter filter(commandFor(true));
	initialize(harness, filter);
	Planes input(channels, quantum);
	Planes output(channels, quantum);
	filter.process(output.pointers.data(), input.pointers.data(), quantum);
	uint32_t random = 0x56dbea50;
	allocation_gate::begin();
	for (unsigned call = 0; call < 2000; ++call)
	{
		random = random * 1664525u + 1013904223u;
		filter.process(output.pointers.data(), input.pointers.data(), 1 + random % quantum);
	}
	const size_t allocations = allocation_gate::end();
	harness.expectEqual(allocations, size_t{0}, "2000 mixed callbacks allocate nothing on the calling thread");
}

TEST_CASE(IsolatedVstTests, case8EngineConfigurationAndLatency)
{
	configureRuntime();
	const TemporaryFile config;
	{
		std::ofstream file(config.path);
		file << "VSTPlugin: Library \"" << fixturePath(true) << "\"\n";
	}
	FilterEngine engine;
	EngineSetup setup{.host = EngineHost::Test};
	setup.sampleRate = 48000;
	setup.inputChannelCount = channels;
	setup.realChannelCount = channels;
	setup.outputChannelCount = channels;
	setup.maxFrameCount = quantum;
	setup.customPath = text::fromUtf8(config.path);
	setup.deviceName = L"IsolatedVstTests";
	setup.connectionName = L"File";
	engine.initialize(setup);
	Planes input(channels, quantum);
	Planes output(channels, quantum);
	for (unsigned block = 0; block < 8; ++block)
	{
		engine.process(output.pointers.data(), input.pointers.data(), quantum);
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}
	const unsigned latency = 2 * quantum + 64;
	harness.requireEqual(engine.getRealLatency(), latency, "engine maximum latency includes the isolated filter");
	const auto byChannel = engine.getRealLatencyByChannel();
	harness.requireEqual(byChannel.size(), size_t{channels}, "engine exposes all channel latencies");
	for (const unsigned value : byChannel)
		harness.expectEqual(value, latency, "engine channel latency matches filter");
	bool exact = true;
	for (unsigned block = 0; block < 14; ++block)
	{
		for (unsigned channel = 0; channel < channels; ++channel)
			for (unsigned frame = 0; frame < quantum; ++frame)
				input.samples[channel][frame] = signal(channel, block * quantum + frame, true);
		engine.process(output.pointers.data(), input.pointers.data(), quantum);
		for (unsigned channel = 0; channel < channels; ++channel)
			for (unsigned frame = 0; frame < quantum; ++frame)
			{
				const unsigned absolute = block * quantum + frame;
				const double expected = absolute < latency ? 0.0 : matrix(channel, absolute - latency, 1.0, true, channels);
				exact &= output.samples[channel][frame] == expected;
			}
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}
	harness.expect(exact, "engine produces the fixture impulse at the queried latency");
}

TEST_CASE(IsolatedVstTests, case9RealtimeMeasurements)
{
	// 96 frames is below quantumFor(48000, maxFrames)'s 240-frame minimum.
	// Measure the actual C ABI endpoint at all three requested quanta, not a
	// mislabeled 240-frame filter. The fixtures accept only f32.
	for (const unsigned size : {96u, 240u, 480u})
	{
		Host host(locations());
		auto plugin = host.load(fixturePath(true), 48000, size, 10000);
		auto blocks = plugin.takeBlocks();
		const auto info = blocks.info();
		harness.requireEqual(info.quantum, size, "measurement quantum is the requested quantum");
		harness.requireEqual(info.sample_format, VSTA_SAMPLE_FORMAT_F32, "fixture requires f32 conversion");
		std::vector<float> input(static_cast<size_t>(info.input_channels) * size, 0.25f);
		std::vector<float> output(static_cast<size_t>(info.output_channels) * size, 0.0f);
		const unsigned count = 48000 * 30 / size;
		std::vector<double> times(count);
		uint64_t missed = 0;
		const auto start = Clock::now();
		for (unsigned block = 0; block < count; ++block)
		{
			const auto before = Clock::now();
			const int32_t status = blocks.processF32(input.data(), input.size(), output.data(), output.size());
			times[block] = std::chrono::duration<double, std::micro>(Clock::now() - before).count();
			if (status != VSTA_BLOCK_DELIVERED)
				++missed;
			std::this_thread::sleep_until(start + std::chrono::nanoseconds(static_cast<int64_t>(block + 1) * size * 1000000000 / 48000));
		}
		std::sort(times.begin(), times.end());
		std::printf("ISOLATED_VST quantum=%u blocks=%u missed=%llu worstCallUs=%.3f medianCallUs=%.3f\n",
			size, count, static_cast<unsigned long long>(missed), times.back(), times[times.size() / 2]);
	}
}

TEST_CASE(IsolatedVstTests, editStateCodec)
{
	harness.expect(encodeState({}).empty(), "empty bytes encode to an empty chunk");
	std::vector<uint8_t> bytes;
	for (unsigned value = 0; value < 258; ++value)
	{
		harness.expect(decodeState(encodeState(bytes)) == bytes, "all byte values and padding lengths round-trip");
		bytes.push_back(static_cast<uint8_t>(value));
	}
	harness.expect(encodeState(std::vector<uint8_t>{0, 255, 128}) == L"AP+A", "standard base64 alphabet");
	harness.expect(decodeState(L"A\nAA") == std::vector<uint8_t>{0, 0}, "wrapped, unpadded chunk");
	harness.expect(decodeState(L"AA==AAAA") == std::vector<uint8_t>{0}, "trailing text after padding");
	harness.expect(decodeState(L"AA-_") == std::vector<uint8_t>{0, 15, 191}, "URL-safe alphabet");
	harness.expect(decodeState(L"AB==") == std::vector<uint8_t>{0}, "unused bits in two digits");
	harness.expect(decodeState(L"AAB=") == std::vector<uint8_t>{0, 0}, "unused bits in three digits");
	for (const auto* invalid : {L"A", L"====", L"=AAA", L"A===", L"AA=A", L"AA\n=", L"AA\u0100="})
	{
		bool rejected = false;
		try
		{
			decodeState(invalid);
		}
		catch (const std::runtime_error& error)
		{
			rejected = std::string(error.what()) == "invalid base64 ChunkData";
		}
		harness.expect(rejected, "invalid base64 retains the decoder's original error");
	}
}

TEST_CASE(IsolatedVstTests, editSessionRoundTripAndLifetime)
{
	const EnvironmentValue stateWidth("VST_AUDIO_TEST_STATE_WIDTH", "1");
	requireChildrenReaped(harness, {});
	const auto childrenBefore = childProcesses();
	for (unsigned scenario = 0; scenario < 3; ++scenario)
	{
		const bool vst3 = scenario == 2;
		std::unique_ptr<EnvironmentValue> noChunks;
		if (scenario == 1)
			noChunks = std::make_unique<EnvironmentValue>("VST_AUDIO_TEST_NO_CHUNKS", "1");
		{
			EditSession session(locations(), fixturePath(vst3));
			const auto initial = session.load({}, {{"Width", 0.5}, {"NotAParameter", 0.75}});
			harness.require(initial.loaded, "edit session loads the fixture");
			harness.expect(initial.error.empty(), "successful edit load has no error");
			harness.expectEqual(initial.inputChannels, uint32_t{2}, "edit snapshot reports fixture inputs");
			harness.expectEqual(initial.outputChannels, uint32_t{6}, "edit snapshot reports fixture outputs");
			harness.expectEqual(initial.latency, uint32_t{64}, "edit snapshot reports only plug-in latency");
			harness.expect(initial.unknownNames == std::vector<std::string>{"NotAParameter"}, "edit load reports unmatched names");
			const auto width = std::find_if(initial.parameters.begin(), initial.parameters.end(),
				[](const EditParameter& parameter) { return parameter.name == "Width"; });
			harness.require(width != initial.parameters.end(), "edit snapshot includes Width");
			harness.expectEqual(width->value, 0.5, "edit load applies named values");
			const auto changed = session.setParameter(width->id, 0.25);
			harness.require(changed.loaded, "edit parameter change succeeds");
			harness.expect(changed.unknownNames.empty(), "unknown names belong only to load");
			const auto changedWidth = std::find_if(changed.parameters.begin(), changed.parameters.end(),
				[&](const EditParameter& parameter) { return parameter.id == width->id; });
			harness.require(changedWidth != changed.parameters.end(), "changed snapshot keeps Width");
			harness.expectEqual(changedWidth->value, 0.25, "setter reads back the new value");
			harness.require(!changed.state.empty(), "edit snapshot saves opaque state");
			session.close();
			requireChildrenReaped(harness, childrenBefore);
			const auto closed = session.setParameter(width->id, 0.75);
			harness.expect(!closed.loaded && !closed.error.empty(), "closed session reports not loaded");
			session.close();
			EditSession restored(locations(), fixturePath(vst3));
			const auto loaded = restored.load(changed.state, {});
			harness.require(loaded.loaded, "second edit session restores saved state");
			harness.expect(loaded.state == changed.state, "opaque state bytes survive the session round trip");
			harness.requireEqual(loaded.parameters.size(), changed.parameters.size(), "restored parameter count");
			for (size_t index = 0; index < loaded.parameters.size(); ++index)
			{
				harness.expectEqual(loaded.parameters[index].id, changed.parameters[index].id, "restore keeps parameter order");
				// The stock VST2 chunk stores mode, not Width. NO_CHUNKS exercises
				// the host's parameter state; VST3 uses its Width test switch.
				if (scenario != 0)
					harness.expectEqual(loaded.parameters[index].value, changed.parameters[index].value, "restore reproduces parameter values");
			}
			const auto overridden = restored.load(changed.state, {{"Width", 0.75}});
			harness.require(overridden.loaded, "load replaces a live edit instance");
			const auto overriddenWidth = std::find_if(overridden.parameters.begin(), overridden.parameters.end(),
				[](const EditParameter& parameter) { return parameter.name == "Width"; });
			harness.require(overriddenWidth != overridden.parameters.end(), "reloaded session includes Width");
			harness.expectEqual(overriddenWidth->value, 0.75, "named values override restored state");
			const auto deadline = Clock::now() + std::chrono::seconds(2);
			while (childProcesses().size() != childrenBefore.size() + 1 && Clock::now() < deadline)
				std::this_thread::sleep_for(std::chrono::milliseconds(10));
			harness.requireEqual(childProcesses().size(), childrenBefore.size() + 1, "reload reaps the old child and keeps only the new worker");
		}
		requireChildrenReaped(harness, childrenBefore);
	}
}

TEST_CASE(IsolatedVstTests, editSessionFailures)
{
	requireChildrenReaped(harness, {});
	const auto childrenBefore = childProcesses();
	for (const bool vst3 : {false, true})
	{
		// VST2 chunk rejection is not observable. Test the host's parameter-state
		// framing and value validation instead, plus VST3 envelope validation.
		std::unique_ptr<EnvironmentValue> noChunks;
		if (!vst3)
			noChunks = std::make_unique<EnvironmentValue>("VST_AUDIO_TEST_NO_CHUNKS", "1");
		std::vector<std::vector<uint8_t>> invalidStates{{0xff, 0xff, 0xff}};
		if (vst3)
		{
			invalidStates.push_back({'S', 'S', 'V', '3', 2, 0, 0, 0, 0, 0, 0, 0, 0});
			invalidStates.push_back({'S', 'S', 'V', '3', 1, 2, 0, 0, 0, 1});
			invalidStates.push_back({'S', 'S', 'V', '3', 1, 0, 0, 0, 0, 0, 0, 0, 0, 9});
		}
		else
		{
			// One parameter: i32 program followed by f32 Width, little-endian.
			invalidStates.push_back({0, 0, 0, 0, 0, 0, 0xc0, 0x7f}); // NaN
			invalidStates.push_back({0, 0, 0, 0, 0, 0, 0x80, 0x7f}); // infinity
			invalidStates.push_back({0, 0, 0, 0, 0, 0, 0, 0x40}); // 2.0
		}
		for (const auto& invalid : invalidStates)
		{
			EditSession session(locations(), fixturePath(vst3));
			const auto result = session.load(invalid, {});
			harness.expect(!result.loaded, "invalid host state fails the edit load");
			harness.expect(result.error.starts_with("The saved plug-in state could not be restored."), "restore failure is explicit");
			requireChildrenReaped(harness, childrenBefore);
		}
	}
	EditSession missing(locations(), fixturePath(false) + ".missing");
	const auto result = missing.load({}, {});
	harness.expect(!result.loaded && !result.error.empty(), "missing library returns a load error");
	requireChildrenReaped(harness, childrenBefore);
}

int main()
{
	Logging::set(stderr, false, true, false);
	return test::runAll("IsolatedVstTests");
}
