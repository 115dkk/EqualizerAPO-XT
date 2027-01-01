/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
#include <fcntl.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

#include "Tests/TestHarness.h"
#include "Tests/PluginFolderTests/PluginFolderFixtures.h"
#include "engine/FilterEngine.h"
#include "filters/ConfigReaders.h"
#include "filters/WineHostVstFilter.h"
#include "services/logging/Logging.h"
#include "text/WideString.h"
#include "vst/winehost/Runtime.h"

namespace allocation_gate
{
void begin() noexcept;
size_t end() noexcept;
}

namespace
{
using Clock = std::chrono::steady_clock;
namespace fs = std::filesystem;
constexpr unsigned sampleRate = 48000;
constexpr unsigned quantum = 480;
constexpr unsigned channels = 2;
constexpr double pi = 3.14159265358979323846;

class EnvironmentValue
{
public:
	EnvironmentValue(const char* key, const char* value) : name(key)
	{
		if (const char* old = std::getenv(key))
		{
			previous = old;
			wasPresent = true;
		}
		const int result = value == nullptr ? unsetenv(key) : setenv(key, value, 1);
		if (result != 0)
			throw std::runtime_error("cannot set test environment");
	}

	~EnvironmentValue()
	{
		if (wasPresent)
			setenv(name.c_str(), previous.c_str(), 1);
		else
			unsetenv(name.c_str());
	}

	EnvironmentValue(const EnvironmentValue&) = delete;
	EnvironmentValue& operator=(const EnvironmentValue&) = delete;

private:
	std::string name;
	std::string previous;
	bool wasPresent = false;
};

struct Control
{
	double gain = 1.0;
	int latency = 0;
	unsigned periods = 1;
	unsigned costUs = 0;
	long exitBlock = -1;
	long stallBlock = -1;
	unsigned stallUs = 0;
	int status = 0;
	int badMagic = 0;
	unsigned version = 2;
	long replyLatencyBlock = -1;
	int replyLatency = 0;
};

std::set<pid_t> childProcesses()
{
	std::set<pid_t> children;
	for (const auto& entry : fs::directory_iterator("/proc"))
	{
		const std::string name = entry.path().filename().string();
		if (name.empty() || name.find_first_not_of("0123456789") != std::string::npos)
			continue;
		std::ifstream status(entry.path() / "status");
		std::string line;
		while (std::getline(status, line))
		{
			if (!line.starts_with("PPid:"))
				continue;
			if (std::stol(line.substr(5)) == getpid())
				children.insert(static_cast<pid_t>(std::stol(name)));
			break;
		}
	}
	return children;
}

bool waitForChildren(const std::set<pid_t>& expected, std::chrono::milliseconds timeout = std::chrono::seconds(3))
{
	const auto deadline = Clock::now() + timeout;
	while (childProcesses() != expected && Clock::now() < deadline)
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	return childProcesses() == expected;
}

pid_t readPid(const fs::path& path)
{
	std::ifstream file(path);
	long pid = -1;
	file >> pid;
	return static_cast<pid_t>(pid);
}

pid_t waitForPidFile(const fs::path& path)
{
	const auto deadline = Clock::now() + std::chrono::seconds(2);
	while (!fs::exists(path) && Clock::now() < deadline)
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
	return fs::exists(path) ? readPid(path) : -1;
}

size_t lineCount(const fs::path& path)
{
	std::ifstream file(path);
	return static_cast<size_t>(std::count(std::istreambuf_iterator<char>(file),
		std::istreambuf_iterator<char>(), '\n'));
}

class Fixture
{
public:
	Fixture()
	{
		const fs::path temporary = fs::temp_directory_path();
		std::string pattern = (temporary / "eapo-winehost-test-XXXXXX").string();
		char* made = mkdtemp(pattern.data());
		if (made == nullptr)
			throw std::runtime_error("cannot create Wine host test directory");
		root = made;
		native = root / "native";
		payload = root / "payload";
		drive = payload / "wine-prefix/drive_c";
		plugin = drive / "plugins/test.dll";
		fs::create_directories(native);
		fs::create_directories(payload / "wine-prefix/dosdevices");
		fs::create_directories(drive / "app");
		fs::create_directories(drive / "plugins");
		fs::create_directories(drive / "config");
		fs::create_directories(payload / "home");
		fs::create_directories(payload / "tmp");
		fs::create_directories(payload / "runtime-win/files/share/wine/nls");
		fs::create_symlink("../drive_c", payload / "wine-prefix/dosdevices/c:");
		fs::copy_file(EAPO_WINEHOST_TEST_SERVER, native / "libvst_wineserver.so");
		fs::copy_file(EAPO_WINEHOST_TEST_LAUNCHER, native / "libvst_wine.so");
		fs::permissions(native / "libvst_wineserver.so", fs::perms::owner_all);
		fs::permissions(native / "libvst_wine.so", fs::perms::owner_all);
		writeFile(drive / "app/H.exe", "MZ host stand-in\n");
		writeFile(drive / "relay2.exe", "MZ relay stand-in\n");
		writeFile(plugin, "MZ test plug-in\n");
		writeControl({});
		nativeEnvironment = std::make_unique<EnvironmentValue>("EAPO_XT_WINE_HOST_NATIVE", native.c_str());
		payloadEnvironment = std::make_unique<EnvironmentValue>("EAPO_XT_WINE_HOST_PAYLOAD", payload.c_str());
		waitEnvironment = std::make_unique<EnvironmentValue>("EAPO_XT_WINE_HOST_WAIT_US", "1000");
	}

	~Fixture()
	{
		waitEnvironment.reset();
		payloadEnvironment.reset();
		nativeEnvironment.reset();
		std::error_code error;
		fs::remove_all(root, error);
	}

	Fixture(const Fixture&) = delete;
	Fixture& operator=(const Fixture&) = delete;

	void writeControl(const Control& control) const
	{
		std::ofstream file(payload / "tmp/winehost-control", std::ios::trunc);
		file << "gain=" << control.gain << '\n'
			<< "latency=" << control.latency << '\n'
			<< "periods=" << control.periods << '\n'
			<< "cost_us=" << control.costUs << '\n'
			<< "exit_block=" << control.exitBlock << '\n'
			<< "stall_block=" << control.stallBlock << '\n'
			<< "stall_us=" << control.stallUs << '\n'
			<< "status=" << control.status << '\n'
			<< "bad_magic=" << control.badMagic << '\n'
			<< "version=" << control.version << '\n'
			<< "reply_latency_block=" << control.replyLatencyBlock << '\n'
			<< "reply_latency=" << control.replyLatency << '\n';
		if (!file)
			throw std::runtime_error("cannot write Wine host test control");
	}

	static void writeFile(const fs::path& path, const std::string& contents)
	{
		std::ofstream file(path, std::ios::binary | std::ios::trunc);
		file.write(contents.data(), static_cast<std::streamsize>(contents.size()));
		if (!file)
			throw std::runtime_error("cannot write Wine host fixture file");
	}

	fs::path hostPidPath() const
	{
		return payload / "tmp" / ("host-Eapo" + std::to_string(getpid()) + ".pid");
	}

	pid_t relayPid() const
	{
		const auto deadline = Clock::now() + std::chrono::seconds(2);
		while (Clock::now() < deadline)
		{
			for (const auto& entry : fs::directory_iterator(payload / "tmp"))
				if (entry.path().filename().string().starts_with("relay-") && entry.path().extension() == ".pid")
					return readPid(entry.path());
			std::this_thread::sleep_for(std::chrono::milliseconds(5));
		}
		return -1;
	}

	fs::path root;
	fs::path native;
	fs::path payload;
	fs::path drive;
	fs::path plugin;

private:
	std::unique_ptr<EnvironmentValue> nativeEnvironment;
	std::unique_ptr<EnvironmentValue> payloadEnvironment;
	std::unique_ptr<EnvironmentValue> waitEnvironment;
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

std::vector<std::wstring> channelNames(unsigned count = channels)
{
	std::vector<std::wstring> result;
	for (unsigned channel = 0; channel < count; ++channel)
		result.push_back(std::to_wstring(channel + 1));
	return result;
}

VSTPluginCommand commandFor(const fs::path& plugin)
{
	return VSTPluginCommand::parse(L"Library \"" + text::fromUtf8(plugin.string()) + L"\"");
}

unsigned initialize(test::Harness& harness, WineHostVstFilter& filter, unsigned count = channels)
{
	const auto names = channelNames(count);
	harness.require(filter.initialize(sampleRate, 192, names) == names, "Wine host keeps the channel selection");
	std::vector<unsigned> input(count, 0);
	std::vector<unsigned> output(count, 0);
	filter.reportLatency(input, output);
	for (const unsigned latency : output)
		harness.requireEqual(latency, output.front(), "Wine host reports one latency on every channel");
	return output.front();
}

double signalSample(unsigned channel, size_t frame)
{
	const int value = static_cast<int>((frame * 17 + channel * 31) % 127) - 63;
	return static_cast<double>(value) / 128.0;
}

void fillSignal(Planes& input, size_t position)
{
	for (unsigned channel = 0; channel < input.samples.size(); ++channel)
		for (unsigned frame = 0; frame < input.samples[channel].size(); ++frame)
			input.samples[channel][frame] = signalSample(channel, position + frame);
}

unsigned reportedLatency(WineHostVstFilter& filter, unsigned count = channels)
{
	std::vector<unsigned> input(count, 0);
	std::vector<unsigned> output(count, 0);
	filter.reportLatency(input, output);
	return output.empty() ? 0 : output.front();
}

void processPaced(WineHostVstFilter& filter, Planes& input, Planes& output,
	unsigned frames = quantum, unsigned sleepMilliseconds = 11)
{
	filter.process(output.pointers.data(), input.pointers.data(), frames);
	if (sleepMilliseconds != 0)
		std::this_thread::sleep_for(std::chrono::milliseconds(sleepMilliseconds));
}

void requirePassThrough(test::Harness& harness, WineHostVstFilter& filter, unsigned count)
{
	const auto names = channelNames(count);
	harness.require(filter.initialize(sampleRate, 192, names) == names, "refused filter keeps the channel selection");
	harness.expectEqual(reportedLatency(filter, count), 0u, "refused filter reports no latency");
	Planes input(count, 192);
	Planes output(count, 192);
	fillSignal(input, 0);
	filter.process(output.pointers.data(), input.pointers.data(), 192);
	harness.expect(input.samples == output.samples, "refused filter passes audio through bit-exactly");
}

bool exactBits(double left, double right)
{
	return std::bit_cast<uint64_t>(left) == std::bit_cast<uint64_t>(right);
}

std::pair<fs::path, fs::path> serverPaths(const Fixture& fixture)
{
	struct stat status{};
	if (stat((fixture.payload / "wine-prefix").c_str(), &status) != 0)
		throw std::runtime_error("cannot stat test Wine prefix");
	char name[128];
	std::snprintf(name, sizeof(name), "server-%llx-%llx",
		static_cast<unsigned long long>(status.st_dev), static_cast<unsigned long long>(status.st_ino));
	const fs::path directory = fixture.payload / "wine-prefix/.wineserver" / name;
	return {directory, directory / "socket"};
}

void createStaleSocket(const Fixture& fixture)
{
	const auto [directory, path] = serverPaths(fixture);
	fs::create_directories(directory);
	const int saved = open(".", O_RDONLY | O_CLOEXEC);
	if (saved < 0 || chdir(directory.c_str()) != 0)
		throw std::runtime_error("cannot enter stale socket directory");
	const int descriptor = socket(AF_UNIX, SOCK_STREAM, 0);
	if (descriptor < 0)
		throw std::runtime_error("cannot make stale socket");
	struct sockaddr_un address{};
	address.sun_family = AF_UNIX;
	std::copy_n("socket", 7, address.sun_path);
	unlink("socket");
	const bool ok = bind(descriptor, reinterpret_cast<sockaddr*>(&address),
		offsetof(sockaddr_un, sun_path) + 7) == 0;
	close(descriptor);
	if (fchdir(saved) != 0)
		throw std::runtime_error("cannot restore test directory");
	close(saved);
	if (!ok || !fs::exists(path))
		throw std::runtime_error("cannot leave stale socket");
}

pid_t startExternalServer(const Fixture& fixture)
{
	const pid_t pid = fork();
	if (pid == 0)
	{
		const std::string prefix = (fixture.payload / "wine-prefix").string();
		setenv("WINEPREFIX", prefix.c_str(), 1);
		setenv("VST_FOREIGN_PAYLOAD", fixture.payload.c_str(), 1);
		const std::string server = (fixture.native / "libvst_wineserver.so").string();
		execl(server.c_str(), server.c_str(), "-f", "-p0", static_cast<char*>(nullptr));
		_exit(126);
	}
	if (pid < 0)
		throw std::runtime_error("cannot start external server");
	const auto [directory, socketPath] = serverPaths(fixture);
	const auto deadline = Clock::now() + std::chrono::seconds(2);
	while (!fs::exists(socketPath) && Clock::now() < deadline)
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
	if (!fs::exists(socketPath))
	{
		kill(pid, SIGKILL);
		waitpid(pid, nullptr, 0);
		throw std::runtime_error("external server did not start");
	}
	(void)directory;
	return pid;
}

void stopExternalServer(pid_t pid)
{
	kill(pid, SIGTERM);
	const auto deadline = Clock::now() + std::chrono::seconds(2);
	int status = 0;
	while (waitpid(pid, &status, WNOHANG) == 0 && Clock::now() < deadline)
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
	if (waitpid(pid, &status, WNOHANG) == 0)
	{
		kill(pid, SIGKILL);
		waitpid(pid, &status, 0);
	}
}
}

TEST_CASE(WineHostTests, factoryRejectsInvalidModulesBeforeStartingAHost)
{
	using namespace test::pluginFolder;
	Fixture fixture;
	FilterEngine engine;
	std::wstring command = L"VSTPlugin";
	std::wstring parameters = L"Library \"" + text::fromUtf8(fixture.plugin.string()) + L"\"";
	const auto reject = [&](const Bytes& bytes, const wchar_t* reason)
	{
		writeBytes(fixture.plugin, bytes);
		ConfigLine line{engine, L"", command, parameters};
		const auto outcome = config::readVSTPlugin(line);
		harness.expect(outcome.kind == LineOutcome::Kind::Malformed && outcome.reason == reason,
			"invalid plug-in line reports " + text::toUtf8(reason));
		harness.expect(outcome.filters.empty() && !fs::exists(fixture.hostPidPath()), "no filter or host for a rejected file");
	};
	reject(pe("VSTPluginMain", 0x14c), L"wrong machine for plugin");
	reject({'M', 'Z'}, L"not a module");
	reject(pe("OtherExport"), L"not a VST plugin");

	EnvironmentValue unavailable("EAPO_XT_WINE_HOST_NATIVE", nullptr);
	writeBytes(fixture.plugin, pe("GetPluginFactory"));
	ConfigLine line{engine, L"", command, parameters};
	const auto outcome = config::readVSTPlugin(line);
	harness.expect(outcome.filters.size() == 1 && dynamic_cast<WineHostVstFilter*>(outcome.filters.front().get()),
		"a Windows plug-in still belongs to Wine when the runtime is unconfigured");
}

TEST_CASE(WineHostTests, relativeLibraryIsTakenFromThePluginFolder)
{
	using namespace test::pluginFolder;
	Fixture fixture;
	writeBytes(fixture.plugin, pe("GetPluginFactory"));
	fs::create_directories(fixture.root / "plugins");
	// What the card writes: relative to the plug-ins folder, which is not where
	// the Windows plug-ins are.
	const std::wstring written = L"Library \"../" + text::fromUtf8(
		fs::relative(fixture.plugin, fixture.root).generic_string()) + L"\"";
	const auto kindWith = [&](const char* folder)
	{
		EnvironmentValue pluginFolder("EAPO_XT_VST_PLUGIN_DIR", folder);
		FilterEngine engine;
		std::wstring command = L"VSTPlugin";
		std::wstring parameters = written;
		ConfigLine line{engine, L"", command, parameters};
		const auto outcome = config::readVSTPlugin(line);
		return outcome.filters.size() == 1 && dynamic_cast<WineHostVstFilter*>(outcome.filters.front().get());
	};
	harness.expect(kindWith((fixture.root / "plugins").c_str()), "the file is found from the plug-ins folder");
	harness.expect(!kindWith(nullptr), "and not from the working directory");
}

TEST_CASE(WineHostTests, gainPluginThroughFactory)
{
	const auto childrenBefore = childProcesses();
	Fixture fixture;
	test::pluginFolder::writeBytes(fixture.plugin, test::pluginFolder::pe("VSTPluginMain"));
	Control control;
	control.gain = 0.5;
	control.latency = 37;
	fixture.writeControl(control);
	{
		FilterEngine engine;
		std::wstring command = L"VSTPlugin";
		std::wstring parameters = L"Library \"" + text::fromUtf8(fixture.plugin.string()) + L"\"";
		ConfigLine line{engine, L"", command, parameters};
		LineOutcome outcome = config::readVSTPlugin(line);
		harness.require(outcome.kind == LineOutcome::Kind::Produced, "VST reader accepts the MZ library");
		harness.requireEqual(outcome.filters.size(), size_t{1}, "VST reader produces one filter");
		auto* filter = dynamic_cast<WineHostVstFilter*>(outcome.filters.front().get());
		harness.require(filter != nullptr, "VST reader selects WineHostVstFilter for an MZ library");
		const unsigned latency = initialize(harness, *filter);
		harness.requireEqual(latency, 2 * quantum + static_cast<unsigned>(control.latency),
			"Wine filter reports adapter, pipe and plug-in latency");
		const auto measuredBefore = WineHostVstFilter::blockTotals();
		Planes input(channels, quantum);
		Planes output(channels, quantum);
		bool exact = true;
		const unsigned blockCount = 20;
		for (unsigned block = 0; block < blockCount; ++block)
		{
			const size_t position = static_cast<size_t>(block) * quantum;
			fillSignal(input, position);
			processPaced(*filter, input, output);
			for (unsigned channel = 0; channel < channels; ++channel)
			{
				for (unsigned frame = 0; frame < quantum; ++frame)
				{
					const size_t absolute = position + frame;
					const double expected = absolute < latency ? 0.0
						: signalSample(channel, absolute - latency) * control.gain;
					exact = exact && exactBits(output.samples[channel][frame], expected);
				}
			}
		}
		harness.expect(exact, "gain output equals the input times gain at the exact reported latency");
		const auto totalsAfter = WineHostVstFilter::blockTotals();
		const uint64_t delivered = totalsAfter.delivered - measuredBefore.delivered;
		const uint64_t missed = totalsAfter.missed - measuredBefore.missed;
		harness.expectEqual(delivered + missed, static_cast<uint64_t>(blockCount), "delivered and missed account for every submitted quantum");
		harness.expectEqual(missed, uint64_t{1}, "only the one-period pipeline priming block is missed");
	}
	harness.expect(waitForChildren(childrenBefore), "gain test leaves no child process");
}

TEST_CASE(WineHostTests, impulseAlignmentWetAndDead)
{
	for (const int hostLatency : {0, 37})
	{
		for (const unsigned periods : {1u, 3u})
		{
			const auto childrenBefore = childProcesses();
			Fixture fixture;
			Control control;
			control.latency = hostLatency;
			control.periods = periods;
			fixture.writeControl(control);
			const uint64_t deadBefore = WineHostVstFilter::blockTotals().deadLinks;
			{
				WineHostVstFilter filter(commandFor(fixture.plugin));
				const unsigned latency = initialize(harness, filter);
				harness.requireEqual(latency, (1 + periods) * quantum + static_cast<unsigned>(hostLatency),
					"reported latency follows the handshake pipeline depth");
				Planes input(channels, quantum);
				Planes output(channels, quantum);
				const size_t wetInput = 2 * quantum + 17;
				size_t wetOutput = std::numeric_limits<size_t>::max();
				size_t position = 0;
				const unsigned wetBlocks = 4 + latency / quantum + 4;
				for (unsigned block = 0; block < wetBlocks; ++block)
				{
					for (unsigned channel = 0; channel < channels; ++channel)
						std::fill(input.samples[channel].begin(), input.samples[channel].end(), 0.0);
					if (wetInput >= position && wetInput < position + quantum)
						input.samples[0][wetInput - position] = 1.0;
					processPaced(filter, input, output);
					for (unsigned frame = 0; frame < quantum; ++frame)
						if (output.samples[0][frame] != 0.0)
							wetOutput = (std::min)(wetOutput, position + frame);
					position += quantum;
				}
				harness.expectEqual(wetOutput, wetInput + latency, "wet impulse lands at the reported sample");

				const pid_t relay = fixture.relayPid();
				harness.require(relay > 0 && kill(relay, SIGKILL) == 0, "test can kill the active relay");
				for (unsigned attempt = 0; attempt < 20
					&& WineHostVstFilter::blockTotals().deadLinks == deadBefore; ++attempt)
				{
					for (auto& plane : input.samples)
						std::fill(plane.begin(), plane.end(), 0.0);
					processPaced(filter, input, output, quantum, 2);
					position += quantum;
				}
				harness.requireEqual(WineHostVstFilter::blockTotals().deadLinks, deadBefore + 1,
					"relay death is counted once");
				const size_t dryInput = position + 23;
				size_t dryOutput = std::numeric_limits<size_t>::max();
				const unsigned dryBlocks = 3 + latency / quantum + 3;
				for (unsigned block = 0; block < dryBlocks; ++block)
				{
					for (auto& plane : input.samples)
						std::fill(plane.begin(), plane.end(), 0.0);
					if (dryInput >= position && dryInput < position + quantum)
						input.samples[0][dryInput - position] = 1.0;
					processPaced(filter, input, output, quantum, 0);
					for (unsigned frame = 0; frame < quantum; ++frame)
						if (output.samples[0][frame] != 0.0)
							dryOutput = (std::min)(dryOutput, position + frame);
					position += quantum;
				}
				harness.expectEqual(dryOutput, dryInput + latency,
					"dry impulse after relay death lands at the same reported delay");
			}
			harness.expect(waitForChildren(childrenBefore), "impulse case leaves no child process");
		}
	}
}

TEST_CASE(WineHostTests, relayExitFallsBackPermanently)
{
	const auto childrenBefore = childProcesses();
	Fixture fixture;
	Control control;
	control.latency = 37;
	control.exitBlock = 5;
	fixture.writeControl(control);
	const auto before = WineHostVstFilter::blockTotals();
	{
		WineHostVstFilter filter(commandFor(fixture.plugin));
		const unsigned latency = initialize(harness, filter);
		Planes input(channels, quantum);
		Planes output(channels, quantum);
		bool exactAfterDeath = true;
		size_t position = 0;
		size_t compareFrom = std::numeric_limits<size_t>::max();
		for (unsigned block = 0; block < 24; ++block)
		{
			fillSignal(input, position);
			processPaced(filter, input, output, quantum, 11);
			if (compareFrom != std::numeric_limits<size_t>::max())
			{
				for (unsigned channel = 0; channel < channels; ++channel)
					for (unsigned frame = 0; frame < quantum; ++frame)
					{
						const size_t absolute = position + frame;
						const double expected = absolute < latency ? 0.0 : signalSample(channel, absolute - latency);
						exactAfterDeath = exactAfterDeath && exactBits(output.samples[channel][frame], expected);
					}
			}
			if (WineHostVstFilter::blockTotals().deadLinks > before.deadLinks
				&& compareFrom == std::numeric_limits<size_t>::max())
				compareFrom = position + quantum;
			position += quantum;
		}
		harness.expect(compareFrom != std::numeric_limits<size_t>::max(), "mid-stream relay exit is observed");
		harness.expect(exactAfterDeath, "every later sample is the latency-aligned dry input");
		harness.expectEqual(WineHostVstFilter::blockTotals().deadLinks, before.deadLinks + 1,
			"mid-stream relay exit increments the dead-link counter once");
	}
	harness.expect(waitForChildren(childrenBefore), "relay exit test leaves no child process");
}

TEST_CASE(WineHostTests, killedHostRestartsForNewInstance)
{
	const auto childrenBefore = childProcesses();
	Fixture fixture;
	fixture.writeControl({});
	const auto before = WineHostVstFilter::blockTotals();
	{
		WineHostVstFilter first(commandFor(fixture.plugin));
		initialize(harness, first);
		Planes input(channels, quantum);
		Planes output(channels, quantum);
		for (unsigned block = 0; block < 6; ++block)
			processPaced(first, input, output);
		const pid_t oldHost = waitForPidFile(fixture.hostPidPath());
		harness.require(oldHost > 0 && kill(oldHost, SIGKILL) == 0, "test can kill the shared host");
		for (unsigned attempt = 0; attempt < 20
			&& WineHostVstFilter::blockTotals().deadLinks == before.deadLinks; ++attempt)
			processPaced(first, input, output, quantum, 2);
		harness.requireEqual(WineHostVstFilter::blockTotals().deadLinks, before.deadLinks + 1,
			"host death makes the existing instance dry");
		WineHostVstFilter second(commandFor(fixture.plugin));
		initialize(harness, second);
		const pid_t newHost = waitForPidFile(fixture.hostPidPath());
		harness.expect(newHost > 0 && newHost != oldHost, "a new instance starts a new host process");
		const uint64_t deliveredBefore = WineHostVstFilter::blockTotals().delivered;
		for (unsigned block = 0; block < 8; ++block)
			processPaced(second, input, output);
		harness.expect(WineHostVstFilter::blockTotals().delivered > deliveredBefore,
			"new instance delivers after host restart");
		harness.expectEqual(lineCount(fixture.payload / "tmp/host-starts"), size_t{2},
			"exactly two host processes were started");
	}
	harness.expect(waitForChildren(childrenBefore), "host restart test leaves no child process");
}

TEST_CASE(WineHostTests, twoInstancesShareOneHost)
{
	const auto childrenBefore = childProcesses();
	Fixture fixture;
	fixture.writeControl({});
	{
		auto first = std::make_unique<WineHostVstFilter>(commandFor(fixture.plugin));
		auto second = std::make_unique<WineHostVstFilter>(commandFor(fixture.plugin));
		initialize(harness, *first);
		initialize(harness, *second);
		harness.expectEqual(lineCount(fixture.payload / "tmp/host-starts"), size_t{1},
			"two simultaneous instances use one host process");
		harness.expectEqual(WineHostVstFilter::blockTotals().instances, uint64_t{2},
			"instance counter includes both filters");
		Planes input(channels, quantum);
		Planes output(channels, quantum);
		for (unsigned block = 0; block < 7; ++block)
		{
			first->process(output.pointers.data(), input.pointers.data(), quantum);
			second->process(output.pointers.data(), input.pointers.data(), quantum);
			std::this_thread::sleep_for(std::chrono::milliseconds(11));
		}
		first.reset();
		const uint64_t deliveredBefore = WineHostVstFilter::blockTotals().delivered;
		for (unsigned block = 0; block < 6; ++block)
			processPaced(*second, input, output);
		harness.expect(WineHostVstFilter::blockTotals().delivered > deliveredBefore,
			"destroying one instance leaves the other delivering");
		second.reset();
	}
	harness.expect(waitForChildren(childrenBefore), "destroying both instances reaps every suite process");
}

TEST_CASE(WineHostTests, deadlineMissAndStallRecovery)
{
	{
		const auto childrenBefore = childProcesses();
		Fixture fixture;
		Control control;
		control.costUs = 15000;
		control.replyLatencyBlock = 2;
		control.replyLatency = 19;
		fixture.writeControl(control);
		const auto before = WineHostVstFilter::blockTotals();
		{
			WineHostVstFilter filter(commandFor(fixture.plugin));
			initialize(harness, filter);
			Planes input(channels, quantum);
			Planes output(channels, quantum);
			double maximumMs = 0.0;
			const auto start = Clock::now();
			for (unsigned block = 0; block < 25; ++block)
			{
				const auto call = Clock::now();
				filter.process(output.pointers.data(), input.pointers.data(), quantum);
				maximumMs = (std::max)(maximumMs,
					std::chrono::duration<double, std::milli>(Clock::now() - call).count());
				std::this_thread::sleep_until(start + std::chrono::milliseconds((block + 1) * 10));
			}
			const auto after = WineHostVstFilter::blockTotals();
			harness.expect(after.missed > before.missed + 1, "relay slower than its period misses blocks");
			harness.expectEqual(after.deadLinks, before.deadLinks, "deadline misses do not kill the link");
			harness.expect(after.latencyChanges > before.latencyChanges, "changed reply latency is counted");
			harness.expect(maximumMs < 10.0, "each process call stays within a fixed short bound");
		}
		harness.expect(waitForChildren(childrenBefore), "deadline case leaves no child process");
	}
	{
		const auto childrenBefore = childProcesses();
		Fixture fixture;
		Control control;
		control.stallBlock = 4;
		control.stallUs = 300000;
		fixture.writeControl(control);
		const auto before = WineHostVstFilter::blockTotals();
		{
			WineHostVstFilter filter(commandFor(fixture.plugin));
			initialize(harness, filter);
			Planes input(channels, quantum);
			Planes output(channels, quantum);
			double maximumMs = 0.0;
			uint64_t deliveredAtForty = 0;
			const auto start = Clock::now();
			for (unsigned block = 0; block < 55; ++block)
			{
				const auto call = Clock::now();
				filter.process(output.pointers.data(), input.pointers.data(), quantum);
				maximumMs = (std::max)(maximumMs,
					std::chrono::duration<double, std::milli>(Clock::now() - call).count());
				if (block == 40)
					deliveredAtForty = WineHostVstFilter::blockTotals().delivered;
				std::this_thread::sleep_until(start + std::chrono::milliseconds((block + 1) * 10));
			}
			const auto after = WineHostVstFilter::blockTotals();
			const uint64_t misses = after.missed - before.missed;
			harness.expect(misses >= 20 && misses <= 42, "300 ms stall loses about thirty blocks");
			harness.expect(after.delivered > deliveredAtForty, "delivery resumes after the stall");
			harness.expectEqual(after.deadLinks, before.deadLinks, "a full pipe during a stall is not a dead link");
			harness.expect(maximumMs < 10.0, "stall never blocks a process call for the stall duration");
		}
		harness.expect(waitForChildren(childrenBefore), "stall case leaves no child process");
	}
}

TEST_CASE(WineHostTests, refusalsPassThroughWithoutLatency)
{
	for (unsigned scenario = 0; scenario < 8; ++scenario)
	{
		const auto childrenBefore = childProcesses();
		Fixture fixture;
		Control control;
		fs::path plugin = fixture.plugin;
		unsigned count = channels;
		std::unique_ptr<EnvironmentValue> missingLocation;
		if (scenario == 0)
			missingLocation = std::make_unique<EnvironmentValue>("EAPO_XT_WINE_HOST_NATIVE", nullptr);
		else if (scenario == 1)
		{
			plugin = fixture.payload / "outside-drive.dll";
			Fixture::writeFile(plugin, "MZ outside drive\n");
		}
		else if (scenario == 2)
			control.status = 1;
		else if (scenario == 3)
			control.badMagic = 1;
		else if (scenario == 4)
			control.version = 1;
		else if (scenario == 5)
			control.periods = 0;
		else if (scenario == 6)
			control.periods = 4;
		else
			count = 9;
		fixture.writeControl(control);
		{
			WineHostVstFilter filter(commandFor(plugin));
			requirePassThrough(harness, filter, count);
		}
		missingLocation.reset();
		harness.expect(waitForChildren(childrenBefore), "refusal case leaves no child process");
	}
}

TEST_CASE(WineHostTests, librarySymlinkContainment)
{
	{
		const auto childrenBefore = childProcesses();
		Fixture fixture;
		const fs::path shared = fixture.payload / "shared/plugin.dll";
		fs::create_directories(shared.parent_path());
		Fixture::writeFile(shared, "MZ shared plug-in\n");
		const fs::path link = fixture.drive / "plugins/inside-link.dll";
		fs::create_symlink(shared, link);
		{
			WineHostVstFilter filter(commandFor(link));
			harness.requireEqual(initialize(harness, filter), 2 * quantum,
				"symlink name inside the drive may target a regular file elsewhere in the payload");
			Planes input(channels, quantum);
			Planes output(channels, quantum);
			const uint64_t deliveredBefore = WineHostVstFilter::blockTotals().delivered;
			for (unsigned block = 0; block < 5; ++block)
				processPaced(filter, input, output);
			harness.expect(WineHostVstFilter::blockTotals().delivered > deliveredBefore,
				"accepted in-payload symlink delivers audio");
		}
		harness.expect(waitForChildren(childrenBefore), "accepted symlink case leaves no child process");
	}
	{
		const auto childrenBefore = childProcesses();
		Fixture fixture;
		const fs::path external = fixture.root / "external.dll";
		Fixture::writeFile(external, "MZ external plug-in\n");
		const fs::path link = fixture.drive / "plugins/outside-link.dll";
		fs::create_symlink(external, link);
		{
			WineHostVstFilter filter(commandFor(link));
			requirePassThrough(harness, filter, channels);
		}
		harness.expect(waitForChildren(childrenBefore), "rejected symlink case leaves no child process");
	}
}

TEST_CASE(WineHostTests, staleAndLiveServerOwnership)
{
	{
		const auto childrenBefore = childProcesses();
		Fixture fixture;
		createStaleSocket(fixture);
		{
			WineHostVstFilter filter(commandFor(fixture.plugin));
			harness.requireEqual(initialize(harness, filter), 2 * quantum,
				"unlocked stale socket does not prevent startup");
			Planes input(channels, quantum);
			Planes output(channels, quantum);
			for (unsigned block = 0; block < 4; ++block)
				processPaced(filter, input, output);
		}
		harness.expect(waitForChildren(childrenBefore), "stale socket case leaves no child process");
	}
	{
		const auto childrenBefore = childProcesses();
		Fixture fixture;
		const pid_t external = startExternalServer(fixture);
		bool refused = false;
		try
		{
			auto locations = eapo::vst::winehost::Locations::read();
			locations.serverWaitMs = 100;
			(void)eapo::vst::winehost::Runtime::acquire(locations, "live-server-test");
		}
		catch (const std::runtime_error&)
		{
			refused = true;
		}
		harness.expect(refused, "live server owned by another process makes initialization fail after the configured wait");
		harness.expect(kill(external, 0) == 0, "foreign live server is still alive after refusal");
		stopExternalServer(external);
		harness.expect(waitForChildren(childrenBefore), "live server case leaves no child process");
	}
}

// A process whose command line ends in the given arguments, in a session of its
// own like the ones Wine starts.
pid_t startNamedProcess(const std::string& library, const std::string& program)
{
	const pid_t started = fork();
	if (started < 0)
		throw std::runtime_error("cannot fork the test process");
	if (started == 0)
	{
		setsid();
		execl("/bin/sh", "sh", "-c", "sleep 60; exit 0", "loader", "--library-path", library.c_str(),
			program.c_str(), static_cast<char*>(nullptr));
		_exit(126);
	}
	const auto deadline = Clock::now() + std::chrono::seconds(5);
	const fs::path commandLine = "/proc/" + std::to_string(started) + "/cmdline";
	while (Clock::now() < deadline)
	{
		std::ifstream file(commandLine, std::ios::binary);
		const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
		if (text.find(program) != std::string::npos)
			return started;
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
	}
	throw std::runtime_error("the test process did not start");
}

bool endedWithin(pid_t child, std::chrono::milliseconds timeout)
{
	const auto deadline = Clock::now() + timeout;
	do
	{
		int status = 0;
		if (waitpid(child, &status, WNOHANG) == child)
			return true;
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
	}
	while (Clock::now() < deadline);
	return false;
}

TEST_CASE(WineHostTests, leftoverWindowsProgramsOfThePayloadAreStopped)
{
	const std::string explorer = "C:\\windows\\system32\\explorer.exe";
	Fixture fixture;
	const std::string library = fs::canonical(fixture.payload).string() + "/runtime/files/lib";
	const pid_t before = startNamedProcess(library, explorer);
	const pid_t otherPayload = startNamedProcess("/somewhere/else/runtime/files/lib", explorer);
	const pid_t linuxWorker = startNamedProcess(library, "/payload/plugin-worker");
	pid_t during = -1;
	{
		WineHostVstFilter filter(commandFor(fixture.plugin));
		initialize(harness, filter);
		harness.expect(endedWithin(before, std::chrono::seconds(5)), "a start stops what an earlier host left");
		during = startNamedProcess(library, explorer);
	}
	harness.expect(endedWithin(during, std::chrono::seconds(5)), "the last owner stops what its host left");
	harness.expect(!endedWithin(otherPayload, std::chrono::milliseconds(50)), "another payload's programs stay");
	harness.expect(!endedWithin(linuxWorker, std::chrono::milliseconds(50)), "a Linux program of the payload stays");
	for (const pid_t child : {before, during, otherPayload, linuxWorker})
	{
		kill(-child, SIGKILL);
		waitpid(child, nullptr, 0);
	}
}

TEST_CASE(WineHostTests, leftoverFoldersAndCleanDestruction)
{
	const auto childrenBefore = childProcesses();
	Fixture fixture;
	fs::create_directories(fixture.drive / "config/123-456");
	Fixture::writeFile(fixture.drive / "config/123-456/marker", "leftover\n");
	fs::create_directories(fixture.drive / "config/keep-me");
	Fixture::writeFile(fixture.drive / "config/7-8", "not a directory\n");
	std::string activeIdentity;
	{
		WineHostVstFilter filter(commandFor(fixture.plugin));
		initialize(harness, filter);
		harness.expect(!fs::exists(fixture.drive / "config/123-456"),
			"startup removes a leftover digits-digits directory");
		harness.expect(fs::is_directory(fixture.drive / "config/keep-me"),
			"startup preserves a non-instance directory");
		harness.expect(fs::is_regular_file(fixture.drive / "config/7-8"),
			"startup preserves a matching name that is not a directory");
		for (const auto& entry : fs::directory_iterator(fixture.drive / "config"))
		{
			const std::string name = entry.path().filename().string();
			if (entry.is_directory() && name.find_first_not_of("0123456789-") == std::string::npos)
				activeIdentity = name;
		}
		harness.require(!activeIdentity.empty(), "active instance has its own configuration directory");
		Planes input(channels, quantum);
		Planes output(channels, quantum);
		for (unsigned block = 0; block < 5; ++block)
			processPaced(filter, input, output);
	}
	harness.expect(!fs::exists(fixture.drive / "config" / activeIdentity),
		"clean destruction removes the active instance directory");
	bool foundLog = false;
	for (const auto& entry : fs::directory_iterator(fixture.payload / "tmp"))
		foundLog = foundLog || (entry.path().filename().string().starts_with("winehost-")
			&& entry.path().extension() == ".log");
	harness.expect(!foundLog, "clean destruction removes Wine host logs");
	harness.expect(waitForChildren(childrenBefore), "clean destruction reaps every suite process");
}

TEST_CASE(WineHostTests, processAllocationGate)
{
	const auto childrenBefore = childProcesses();
	Fixture fixture;
	{
		WineHostVstFilter filter(commandFor(fixture.plugin));
		initialize(harness, filter);
		Planes input(channels, quantum);
		Planes output(channels, quantum);
		processPaced(filter, input, output);
		uint32_t random = 0x56dbea50;
		allocation_gate::begin();
		for (unsigned call = 0; call < 2000; ++call)
		{
			random = random * 1664525u + 1013904223u;
			filter.process(output.pointers.data(), input.pointers.data(), 1 + random % quantum);
		}
		const size_t allocations = allocation_gate::end();
		harness.expectEqual(allocations, size_t{0}, "process allocates nothing after initialization");
	}
	harness.expect(waitForChildren(childrenBefore), "allocation case leaves no child process");
}

namespace
{
int realMode(int argc, char** argv)
{
	if (argc != 5 && argc != 6)
	{
		std::fprintf(stderr, "usage: WineHostTests --real <native> <payload> <plugin> [seconds]\n");
		return 2;
	}
	char* end = nullptr;
	double seconds = argc == 6 ? std::strtod(argv[5], &end) : 10.0;
	if ((argc == 6 && (end == argv[5] || *end != '\0')) || !std::isfinite(seconds) || seconds <= 0.0)
		return 2;
	setenv("EAPO_XT_WINE_HOST_NATIVE", argv[2], 1);
	setenv("EAPO_XT_WINE_HOST_PAYLOAD", argv[3], 1);
	setenv("EAPO_XT_WINE_HOST_WAIT_US", "1000", 1);
	const auto before = WineHostVstFilter::blockTotals();
	double maximumMs = 0.0;
	double wetDelta = 0.0;
	unsigned latency = 0;
	{
		WineHostVstFilter filter(commandFor(argv[4]));
		const auto names = channelNames();
		filter.initialize(sampleRate, 192, names);
		latency = reportedLatency(filter);
		const size_t totalFrames = static_cast<size_t>(std::llround(seconds * sampleRate));
		const unsigned callbackFrames = 192;
		const unsigned callbackCount = static_cast<unsigned>((totalFrames + callbackFrames - 1) / callbackFrames);
		Planes input(channels, callbackFrames);
		Planes output(channels, callbackFrames);
		const auto start = Clock::now();
		for (unsigned block = 0; block < callbackCount; ++block)
		{
			const size_t position = static_cast<size_t>(block) * callbackFrames;
			for (unsigned channel = 0; channel < channels; ++channel)
			{
				for (unsigned frame = 0; frame < callbackFrames; ++frame)
				{
					const double time = static_cast<double>(position + frame) / sampleRate;
					const double slope = 8000.0 / seconds;
					const double phase = 2.0 * pi * (80.0 * time + 0.5 * slope * time * time);
					input.samples[channel][frame] = 0.25 * std::sin(phase + channel * 0.37);
				}
			}
			const auto call = Clock::now();
			filter.process(output.pointers.data(), input.pointers.data(), callbackFrames);
			maximumMs = (std::max)(maximumMs,
				std::chrono::duration<double, std::milli>(Clock::now() - call).count());
			for (unsigned channel = 0; channel < channels; ++channel)
			{
				for (unsigned frame = 0; frame < callbackFrames; ++frame)
				{
					const size_t absolute = position + frame;
					double dry = 0.0;
					if (absolute >= latency)
					{
						const double time = static_cast<double>(absolute - latency) / sampleRate;
						const double slope = 8000.0 / seconds;
						const double phase = 2.0 * pi * (80.0 * time + 0.5 * slope * time * time);
						dry = 0.25 * std::sin(phase + channel * 0.37);
					}
					wetDelta = (std::max)(wetDelta, std::abs(output.samples[channel][frame] - dry));
				}
			}
			std::this_thread::sleep_until(start + std::chrono::nanoseconds(
				static_cast<int64_t>(block + 1) * callbackFrames * 1000000000LL / sampleRate));
		}
	}
	const auto after = WineHostVstFilter::blockTotals();
	const uint64_t delivered = after.delivered - before.delivered;
	const uint64_t missed = after.missed - before.missed;
	const uint64_t dead = after.deadLinks - before.deadLinks;
	std::printf("REAL blocks=%llu delivered=%llu missed=%llu dead=%llu latency_frames=%u process_ms_max=%.6f wet_delta=%.9f\n",
		static_cast<unsigned long long>(delivered + missed), static_cast<unsigned long long>(delivered),
		static_cast<unsigned long long>(missed), static_cast<unsigned long long>(dead), latency, maximumMs, wetDelta);
	return 0;
}
}

int main(int argc, char** argv)
{
	Logging::set(stderr, false, true, false);
	if (argc >= 2 && std::string(argv[1]) == "--real")
	{
		test::markSuiteExecuted("WineHostTests", "WineHostTests");
		return realMode(argc, argv);
	}
	return test::runAll("WineHostTests");
}
