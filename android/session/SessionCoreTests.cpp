// SPDX-License-Identifier: GPL-2.0-or-later
#include "SessionCore.h"
#include "VstSelfTest.h"
#ifdef EAPO_VST_ISOLATED
#include "SubwooferRouting/Json.h"
#include <set>
#endif

#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <fcntl.h>
#include <time.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <numbers>
#include <stdexcept>
#include <thread>
#include <vector>

#include "text/WideString.h"

namespace allocation_gate { void begin() noexcept; size_t end() noexcept; }
using namespace eapo::session;
namespace
{
constexpr double amplitude = 0.4;
constexpr double pi = std::numbers::pi_v<double>;

void require(bool condition, const char* message)
{
	if (!condition) throw std::runtime_error(message);
}
void waitUntil(uint64_t ns)
{
	timespec deadline{static_cast<time_t>(ns / 1000000000), static_cast<long>(ns % 1000000000)};
	int result;
	do { result = clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &deadline, nullptr); }
	while (result == EINTR);
	require(result == 0, "clock_nanosleep failed");
}

struct Mapping
{
	int fd = -1;
	void* data = MAP_FAILED;
	size_t bytes;
	explicit Mapping(uint32_t capacity = 8192) : bytes(SharedRing::mappingBytes(capacity))
	{
		fd = static_cast<int>(syscall(SYS_memfd_create, "eapo-session-test", MFD_CLOEXEC | MFD_ALLOW_SEALING));
		require(fd >= 0, "memfd_create failed");
		require(ftruncate(fd, static_cast<off_t>(bytes)) == 0, "ftruncate failed");
		data = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
		require(data != MAP_FAILED, "mmap failed");
		require(SharedRing::initialize(data, bytes, capacity), "Ring initialization failed");
		require(fcntl(fd, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_SEAL) == 0, "memfd seals failed");
	}
	~Mapping() { if (data != MAP_FAILED) munmap(data, bytes); if (fd >= 0) close(fd); }
};

struct VirtualClock
{
	uint64_t now = 1000000000;
	static uint64_t read(void* context) noexcept
	{
		return static_cast<VirtualClock*>(context)->now;
	}
	SessionClock source() { return {read, this}; }
};

struct Fixture
{
	Mapping mapping;
	std::filesystem::path root, config, wisdom;
	SessionCore core;
	std::vector<float> output;
	uint32_t block;
	explicit Fixture(uint32_t burst, uint32_t rate = 48000,
		const char* contents = "Preamp: -6 dB\n", SessionClock clock = {}) : block(burst)
	{
		const char* temporary = std::getenv("TMPDIR");
		require(temporary != nullptr, "Set TMPDIR to a writable test directory");
		std::string pattern = std::string(temporary) + "/eapo-session-XXXXXX";
		char* directory = mkdtemp(pattern.data());
		require(directory != nullptr, "mkdtemp failed");
		root = directory;
		config = root / "config";
		wisdom = root / "wisdom";
		std::filesystem::create_directory(config);
		std::filesystem::create_directory(wisdom);
		if (contents != nullptr) writeConfig(contents);
		output.resize(burst * 2);
		core.prepare(mapping.data, mapping.bytes, rate, 2, burst,
			text::fromUtf8(config.string()), text::fromUtf8(wisdom.string()), 480, clock);
	}
	// Leave only uniquely named test inputs in TMPDIR; its owner may inspect or
	// remove them. Never delete a user-provided directory from this executable.
	void writeConfig(const char* value)
	{
		std::ofstream file(config / "config.txt", std::ios::trunc);
		file << value;
		file.close();
		require(!file.fail(), "Could not write config.txt");
	}
};

class Producer
{
public:
	Producer(Mapping& mapping, double ppm, uint64_t epoch)
	{
		require(ring_.attach(mapping.data, mapping.bytes), "Producer attach failed");
		worker_ = std::thread([this, ppm, epoch] {
			try
			{
				int16_t samples[480 * 2];
				uint64_t source = 0;
				const double period = 1.0e9 * 480 / (48000 * (1 + ppm * 1.0e-6));
				for (uint64_t tick = 1; !stop_.load(); ++tick)
				{
					for (uint32_t i = 0; i < 480; ++i, ++source)
					{
						const int16_t sample = static_cast<int16_t>(std::lround(amplitude * 32768
							* std::sin(2 * pi * (source % 48) / 48)));
						samples[i * 2] = samples[i * 2 + 1] = sample;
					}
					const uint64_t scheduled = epoch + static_cast<uint64_t>(tick * period);
					waitUntil(scheduled);
					const uint64_t now = SessionCore::monotonicNs();
					worstLateNs_.store((std::max)(worstLateNs_.load(), now - scheduled));
					if (!paused_.load() && !stop_.load())
						ring_.produce(samples, 480);
				}
			}
			catch (...) { failed_.store(true); }
		});
	}
	~Producer() { stop_.store(true); worker_.join(); }
	void pause(bool pause) { paused_.store(pause); }
	bool failed() const { return failed_.load(); }
	double worstLateMs() const { return worstLateNs_.load() / 1.0e6; }
private:
	SharedRing ring_;
	std::thread worker_;
	std::atomic<bool> stop_{false}, paused_{false}, failed_{false};
	std::atomic<uint64_t> worstLateNs_{0};
};

struct RunResult
{
	uint64_t gatedOperations = 0;
	double consumerWorstLateMs = 0;
	double worstRenderUs = 0;
};
RunResult renderFor(Fixture& f, double seconds, uint64_t epoch,
	const std::function<void(double)>& observe, uint32_t rate = 48000)
{
	RunResult result;
	const uint64_t blocks = static_cast<uint64_t>(seconds * rate / f.block);
	for (uint64_t i = 0; i < blocks; ++i)
	{
		const uint64_t deadline = epoch + static_cast<uint64_t>(i * f.block * (1.0e9 / rate));
		waitUntil(deadline);
		result.consumerWorstLateMs = (std::max)(result.consumerWorstLateMs,
			(SessionCore::monotonicNs() - deadline) / 1.0e6);
		allocation_gate::begin();
		f.core.render(f.output.data(), f.block);
		result.gatedOperations += allocation_gate::end();
		observe(double(i * f.block) / rate);
	}
	return result;
}

struct SimulationSample
{
	double time = 0;
	// Queue at the sample's playback time, in source frames. A raw FIFO count
	// sawtooths by one capture period, which is larger than the PI headroom.
	double occupancy = 0;
};

// pause: the producer makes nothing in that span (capture that was lost).
// stall: the consumer misses its deadlines in that span.
// late: the producer writes nothing in that span and then writes all of it at
// once, as a capture thread that was held up and reads its backlog does.
RunResult simulateFor(Fixture& f, VirtualClock& clock, double seconds, double ppm,
	uint32_t outputRate, const std::function<void(SimulationSample)>& observe,
	double pauseStart = -1, double pauseEnd = -1, double stallStart = -1, double stallEnd = -1,
	double lateStart = -1, double lateEnd = -1)
{
	SharedRing producer;
	require(producer.attach(f.mapping.data, f.mapping.bytes), "Simulated producer attach failed");
	int16_t samples[480 * 2];
	for (unsigned i = 0; i < 480; ++i)
	{
		const auto value = static_cast<int16_t>(std::lround(amplitude * 32768 * std::sin(2 * pi * (i % 48) / 48)));
		samples[i * 2] = samples[i * 2 + 1] = value;
	}
	const uint64_t epoch = clock.now;
	const double producerPeriodNs = 480 * 1.0e9 / (48000 * (1 + ppm * 1.0e-6));
	// Start the output clock at its requested delay. This tests drift around the
	// target, independently of the arbitrary phase of stream startup. There is
	// no prefilled FIFO: all capture periods are dispatched on the event timeline.
	const double outputStartNs = f.core.stats().targetFrames * (1.0e9 / 48000);
	uint64_t producerTick = 1;
	uint32_t heldPeriods = 0;
	RunResult result;
	const uint64_t blocks = static_cast<uint64_t>(seconds * outputRate / f.block);
	for (uint64_t tick = 0; tick < blocks; ++tick)
	{
		const double time = double(tick * f.block) / outputRate;
		clock.now = epoch + static_cast<uint64_t>(outputStartNs + time * 1.0e9);
		for (;; ++producerTick)
		{
			const uint64_t arrival = epoch + static_cast<uint64_t>(producerTick * producerPeriodNs);
			if (arrival > clock.now) break;
			const double sourceTime = (double(arrival - epoch) - outputStartNs) / 1.0e9;
			if (sourceTime >= lateStart && sourceTime < lateEnd)
			{
				++heldPeriods;
				continue;
			}
			for (; heldPeriods != 0; --heldPeriods)
				producer.produce(samples, 480, arrival);
			if (sourceTime < pauseStart || sourceTime >= pauseEnd)
				producer.produce(samples, 480, arrival);
		}
		if (time >= stallStart && time < stallEnd)
			continue; // The consumer misses these deadlines; it does not burst-catch-up.
		const uint64_t before = SessionCore::monotonicNs();
		allocation_gate::begin();
		f.core.render(f.output.data(), f.block);
		result.gatedOperations += allocation_gate::end();
		result.worstRenderUs = (std::max)(result.worstRenderUs, (SessionCore::monotonicNs() - before) / 1000.0);
		const uint64_t lastWrite = producer.lastWriteMonotonicNs();
		const double lead = lastWrite != 0 && clock.now > lastWrite
			? (std::min)((clock.now - lastWrite) * (48000.0 / 1.0e9), 480.0) : 0.0;
		const double sourceBlock = f.block * (48000.0 / outputRate);
		observe({time, f.core.stats().bufferedFrames + lead + sourceBlock});
	}
	return result;
}

#ifdef EAPO_VST_ISOLATED
std::set<pid_t> childProcesses()
{
	std::set<pid_t> children;
	// Android omits task/<tid>/children. PPid also finds unreaped zombies,
	// whose cmdline can be empty, so count every direct child, not just workers.
	for (const auto& entry : std::filesystem::directory_iterator("/proc"))
	{
		const std::string name = entry.path().filename().string();
		if (name.empty() || name.find_first_not_of("0123456789") != std::string::npos) continue;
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

void requireChildrenReaped(const std::set<pid_t>& before)
{
	// vst-audio can hand child ownership to its background reaper on drop.
	// Observe without waitpid: only the library may reap its worker.
	const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
	while (childProcesses() != before && std::chrono::steady_clock::now() < deadline)
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	const auto after = childProcesses();
	for (const pid_t child : after)
		if (!before.contains(child)) std::printf("VST_SELFTEST_REMAINING_CHILD %d\n", child);
	require(after == before, "Self-test left a child process after the two-second reap deadline");
}

void vstSelfTest()
{
	const char* temporary = std::getenv("TMPDIR");
	require(temporary != nullptr, "Set TMPDIR to a writable test directory");
	const char* previousWorker = std::getenv("EAPO_XT_VST_WORKER");
	if (!previousWorker)
		require(setenv("EAPO_XT_VST_WORKER", EAPO_VST_TEST_PREFIX "/libexec/vst-audio-worker", 1) == 0,
			"Could not configure the test worker");
	const auto children = childProcesses();
	const std::string fixture = EAPO_VST_TEST_PREFIX "/share/vst-audio/fixtures/libvst_audio_testplugin.so";
	const std::string stock = runVstSelfTest(fixture, temporary);
	std::printf("VST_SELFTEST_STOCK %s\n", stock.c_str());
	requireChildrenReaped(children);
	const auto parsed = subroute::parseJson(stock);
	require(parsed.succeeded(), "Self-test did not return valid JSON");
	const auto& result = *parsed.value;
	require(result.at("plugin").asString() == fixture, "Self-test lost the plug-in path");
	require(result.at("loaded").asBoolean(), "Stock self-test did not load");
	require(result.at("latencyFrames").asNumber() == 1024, "Stock self-test latency is not 1024");
	require(result.at("firstNonZeroFrame").asNumber() == 1024, "Stock impulse is at the wrong frame");
	require(result.at("impulseAtLatency").asBoolean(), "Stock impulse does not match latency");
	require(result.at("processed").asBoolean() && result.at("deliveredBlocks").asNumber() > 0,
		"Stock self-test did not report blocks answered by the worker");
	require(result.at("peak").asNumber() > 0 && result.at("error").asString().empty(), "Stock self-test reported an error");

	const std::string missing = runVstSelfTest(fixture + ".missing", temporary);
	std::printf("VST_SELFTEST_MISSING %s\n", missing.c_str());
	requireChildrenReaped(children);
	const auto failed = subroute::parseJson(missing);
	require(failed.succeeded(), "Failed self-test did not return valid JSON");
	require(!failed.value->at("loaded").asBoolean() && !failed.value->at("error").asString().empty(),
		"Missing plug-in was not reported as a failure");
	require(!failed.value->at("impulseAtLatency").asBoolean(), "A plug-in that did not load reported an impulse at its latency");
	require(!failed.value->at("processed").asBoolean() && failed.value->at("deliveredBlocks").asNumber() == 0,
		"A plug-in that did not load reported processed audio");

	const std::string unusual = fixture + "\"\\\t\n\r\x01" + "\xf0\x9f\x8e\xb5";
	const auto escaped = subroute::parseJson(runVstSelfTest(unusual, temporary));
	require(escaped.succeeded() && escaped.value->at("plugin").asString() == unusual,
		"Self-test JSON failed to escape path characters");
	require(!escaped.value->at("loaded").asBoolean() && !escaped.value->at("error").asString().empty(),
		"Configuration line injection was accepted");
	require(childProcesses() == children, "Rejected self-test left a child process behind");
	if (!previousWorker) unsetenv("EAPO_XT_VST_WORKER");
	std::puts("PASS VST self-test: stock impulse, missing path, JSON escaping, no child processes");
}
#endif

void peakTest()
{
	VirtualClock clock;
	Fixture f(96, 48000, "Preamp: -6 dB\n", clock.source());
	simulateFor(f, clock, 1.5, 0, 48000, [](SimulationSample) {});
	const auto stats = f.core.stats();
	std::printf("PEAKS input=%.5f output=%.5f\n", stats.inputPeak, stats.outputPeak);
	require(std::abs(stats.inputPeak - amplitude) < 0.01, "The input peak is not the captured amplitude");
	require(std::abs(stats.outputPeak - amplitude * 0.5011872) < 0.01, "The output peak is not the amplitude after -6 dB");
	std::puts("PASS input and output peaks");
}

void configStatusTest()
{
	{
		Fixture missing(96, 48000, nullptr);
		require(!missing.core.stats().configLoaded, "Missing config reported as loaded");
	}
	{
		Fixture empty(96, 48000, "");
		require(empty.core.stats().configLoaded, "Readable empty config not reported as loaded");
	}
	std::puts("PASS config status: missing file distinguished from readable empty file");
}

void allocationGateTest()
{
	// A positive control in the engine DSO proves that symbol interposition is
	// active, rather than merely asserting zero from an unwired counter.
	eapo::ipc::send::SendResampler resampler;
	allocation_gate::begin();
	resampler.prepare(2, 48000, 48000, 4096, 736);
	const size_t operations = allocation_gate::end();
	require(operations > 0, "Allocation gate did not intercept engine allocations");
	std::printf("PASS allocation gate positive control: %zu engine allocation/free operations\n", operations);
}

void headerTests()
{
	Mapping mapping;
	SessionCore core;
	auto rejected = [&] {
		try { core.prepare(mapping.data, mapping.bytes, 48000, 2, 96, L"unused", L"unused"); }
		catch (const std::invalid_argument&) { return true; }
		return false;
	};
	auto put = [&](size_t offset, uint32_t value) {
		std::memcpy(static_cast<unsigned char*>(mapping.data) + offset, &value, sizeof(value));
	};
	put(0, 0);
	require(rejected(), "Bad magic accepted");
	put(0, SharedRing::magic);
	put(8, 16384);
	require(rejected(), "Capacity beyond mapping accepted");
	put(8, 8191);
	require(rejected(), "Non-power-of-two capacity accepted");
	put(8, 8192);
	SharedRing ring;
	require(!ring.attach(mapping.data, 24), "Truncated header accepted");
	require(!ring.attach(static_cast<char*>(mapping.data) + 1, mapping.bytes - 1), "Unaligned header accepted");
	put(12, UINT32_MAX);
	require(!ring.attach(mapping.data, mapping.bytes), "Hostile channel count accepted");
	std::puts("PASS headers: wrong magic, oversized/non-power-of-two capacity, truncated/unaligned mapping, channels");
}

void ringTests()
{
	Mapping mapping(8);
	SharedRing producer, consumer;
	require(producer.attach(mapping.data, mapping.bytes) && consumer.attach(mapping.data, mapping.bytes), "Ring attach failed");
	int16_t input[24];
	for (int i = 0; i < 24; ++i) input[i] = static_cast<int16_t>(i * 100 - 1200);
	require(producer.produce(input, 12, 123) == 8, "Full ring did not drop new frames");
	require(producer.droppedFrames() == 4 && producer.readFrames() == 0, "Producer changed read counter");
	float left[8], right[8];
	float* planes[] = {left, right};
	uint64_t timestamp;
	bool invalid;
	require(consumer.consume(planes, 5, timestamp, invalid) == 5 && !invalid, "Consumer copy failed");
	for (unsigned i = 0; i < 5; ++i)
		require(left[i] == input[2 * i] / 32768.0f && right[i] == input[2 * i + 1] / 32768.0f, "Ring data mismatch");
	require(producer.produce(input, 5, 456) == 5, "Wrapped write failed");
	require(consumer.consume(planes, 8, timestamp, invalid) == 8 && !invalid, "Wrapped read failed");
	for (unsigned i = 0; i < 8; ++i)
	{
		const unsigned expected = i < 3 ? i + 5 : i - 3;
		require(left[i] == input[2 * expected] / 32768.0f, "Wrapped data mismatch");
	}
	// Wrap the absolute counters themselves without overflow/underflow bugs.
	const uint64_t nearWrap = UINT64_MAX - 3;
	std::memcpy(static_cast<char*>(mapping.data) + 64, &nearWrap, 8);
	std::memcpy(static_cast<char*>(mapping.data) + 128, &nearWrap, 8);
	require(producer.produce(input, 8, 789) == 8, "Counter wrap write failed");
	require(consumer.consume(planes, 8, timestamp, invalid) == 8 && !invalid, "Counter wrap read failed");
	std::puts("PASS ring: drop-new policy, channel conversion, wrap, uint64 counter wrap");
}

void driftStress(uint32_t block, double ppm, double seconds)
{
	Fixture f(block);
	const uint64_t epoch = SessionCore::monotonicNs() + 30000000;
	Producer producer(f.mapping, ppm, epoch);
	double sum = 0, fillSum = 0;
	uint64_t observations = 0;
	uint32_t minFill = UINT32_MAX, maxFill = 0;
	const auto run = renderFor(f, seconds, epoch, [&](double time) {
		const auto stats = f.core.stats();
		if (time >= seconds - 5)
		{
			sum += stats.correctionPpm;
			fillSum += stats.bufferedFrames;
			++observations;
			minFill = (std::min)(minFill, stats.bufferedFrames);
			maxFill = (std::max)(maxFill, stats.bufferedFrames);
		}
	});
	const auto stats = f.core.stats();
	const double converged = sum / observations;
	std::printf("STRESS (non-gating) burst=%u source=%+.0fppm duration=%.0fs meanPpm=%.2f finalPpm=%.2f queue=%.1f[%u,%u] target=%u ring=%u underruns=%llu overruns=%llu maxRenderUs=%.2f alloc/free=%llu wakeLateMs=%.2f/%.2f\n",
		block, ppm, seconds, converged, stats.correctionPpm, fillSum / observations,
		minFill, maxFill, stats.targetFrames, stats.ringFillFrames,
		static_cast<unsigned long long>(stats.underruns), static_cast<unsigned long long>(stats.overruns),
		stats.worstRenderUs, static_cast<unsigned long long>(run.gatedOperations),
		producer.worstLateMs(), run.consumerWorstLateMs);
	std::printf("STRESS observation only: producerFailed=%s configLoaded=%s\n",
		producer.failed() ? "true" : "false", stats.configLoaded ? "true" : "false");
}

void deterministicDrift(uint32_t block, uint32_t rate, double ppm)
{
	VirtualClock clock;
	Fixture f(block, rate, "Preamp: -6 dB\n", clock.source());
	constexpr double duration = 120;
	double sum = 0, minimum = 1.0e30, maximum = 0, peakSlew = 0, previousCorrection = 0;
	uint64_t observations = 0;
	const double period = double(block) / rate;
	const auto run = simulateFor(f, clock, duration, ppm, rate, [&](SimulationSample sample) {
		const auto stats = f.core.stats();
		if (stats.primed)
		{
			minimum = (std::min)(minimum, sample.occupancy);
			maximum = (std::max)(maximum, sample.occupancy);
		}
		peakSlew = (std::max)(peakSlew, std::abs(stats.correctionPpm - previousCorrection) / period);
		previousCorrection = stats.correctionPpm;
		if (sample.time >= duration - 20)
		{
			sum += stats.correctionPpm;
			++observations;
		}
	});
	const auto stats = f.core.stats();
	const double mean = sum / observations;
	const double headroom = eapo::ipc::send::SendResampler::settlingHeadroomFrames(48000);
	std::printf("SIM rate=%u burst=%u injected=%+.0fppm seconds=%.0f meanPpm=%.5f occupancy=[%.3f,%.3f] target=%u peakSlew=%.6fppm/s underruns=%llu overruns=%llu alloc/free=%llu wallMaxRenderUs=%.2f\n",
		rate, block, ppm, duration, mean, minimum, maximum, stats.targetFrames, peakSlew,
		static_cast<unsigned long long>(stats.underruns), static_cast<unsigned long long>(stats.overruns),
		static_cast<unsigned long long>(run.gatedOperations), run.worstRenderUs);
	require(stats.primed && stats.underruns == 0 && stats.overruns == 0, "Simulated drift underrun/overrun");
	require(std::abs(mean - ppm) <= 10, "Simulated correction mean is outside 10 ppm");
	require(minimum >= stats.targetFrames - headroom && maximum <= stats.targetFrames + headroom,
		"Time-normalized queue left target +/- settling headroom");
	require(peakSlew <= eapo::ipc::send::SendResampler::maximumSlewPpmPerSecond + 1.0e-6,
		"Correction slew exceeded the resampler limit");
	require(run.gatedOperations == 0, "Simulated render allocated or freed memory");
	std::puts("PASS deterministic drift");
}

double blockPower(const Fixture& f);

// What a run looked like from a moment on: how far the time-normalized queue
// strayed from its target, and the weakest and strongest block it played.
struct Aftermath
{
	double worstDistance = 0;
	double minimumPower = 1.0e30, maximumPower = 0;
	void add(double occupancy, double target, double power)
	{
		worstDistance = (std::max)(worstDistance, std::abs(occupancy - target));
		minimumPower = (std::min)(minimumPower, power);
		maximumPower = (std::max)(maximumPower, power);
	}
};
// -6 dB of the 0.4 sine.
constexpr double steadyPower = amplitude * amplitude / 2 * 0.25118864315;

void consumerStallTest()
{
	// A 50 ms stall leaves the queue 2400 frames late, more than
	// resyncExcessFrames. The first block after it drops the excess and plays
	// from the target; before this policy the output stayed late and rate
	// correction took 49 s to bring it back.
	VirtualClock clock;
	Fixture f(96, 48000, "Preamp: -6 dB\n", clock.source());
	const double target = f.core.stats().targetFrames;
	const double headroom = eapo::ipc::send::SendResampler::settlingHeadroomFrames(48000);
	uint64_t droppedBefore = 0, resyncsBefore = 0;
	double peakCorrection = 0;
	Aftermath after, settled;
	const auto run = simulateFor(f, clock, 40, 0, 48000, [&](SimulationSample sample) {
		const auto stats = f.core.stats();
		peakCorrection = (std::max)(peakCorrection, std::abs(stats.correctionPpm));
		if (sample.time < 30)
		{
			droppedBefore = stats.staleFramesDropped;
			resyncsBefore = stats.resyncs;
		}
		else if (sample.time >= 30.05)
		{
			after.add(sample.occupancy, target, 0);
			// The reader's kernel is 2 ms long; past it the level is back.
			if (sample.time >= 30.06) settled.add(sample.occupancy, target, blockPower(f));
		}
	}, -1, -1, 30, 30.05);
	const auto stats = f.core.stats();
	const uint64_t dropped = stats.staleFramesDropped - droppedBefore;
	std::printf("STALL 50ms resyncs=%llu droppedFrames=%llu startDropped=%llu worstDistanceAfter=%.3f headroom=%.0f target=%.0f powerAfter=[%.6f,%.6f] steady=%.6f peakCorrection=%.3fppm underruns=%llu overruns=%llu alloc/free=%llu\n",
		static_cast<unsigned long long>(stats.resyncs), static_cast<unsigned long long>(dropped),
		static_cast<unsigned long long>(droppedBefore), after.worstDistance, headroom, target,
		settled.minimumPower, settled.maximumPower, steadyPower, peakCorrection,
		static_cast<unsigned long long>(stats.underruns), static_cast<unsigned long long>(stats.overruns),
		static_cast<unsigned long long>(run.gatedOperations));
	require(resyncsBefore == 0 && stats.resyncs == 1, "A 50 ms stall did not resynchronize exactly once");
	require(dropped >= 2400 - 2 && dropped <= 2400 + 2, "The resync did not drop the 50 ms the stall left queued");
	require(droppedBefore < 96, "Playback start dropped a block or more");
	require(after.worstDistance <= headroom, "The queue was not at its target right after the stall");
	require(settled.minimumPower > steadyPower * 0.99 && settled.maximumPower < steadyPower * 1.01,
		"The output level was wrong after the resync");
	require(stats.producerDroppedFrames == 0 && stats.underruns == 0 && stats.overruns == 0,
		"The stall caused an underrun or overrun");
	require(run.gatedOperations == 0, "The resync allocated or freed memory");
	std::puts("PASS deterministic consumer stall (one-step resync to the target)");
}

void shortStallTest()
{
	// A 10 ms stall leaves 480 frames, less than resyncExcessFrames: nothing is
	// dropped and bounded rate correction drains it, as before.
	VirtualClock clock;
	Fixture f(96, 48000, "Preamp: -6 dB\n", clock.source());
	const double target = f.core.stats().targetFrames;
	const double headroom = eapo::ipc::send::SendResampler::settlingHeadroomFrames(48000);
	uint64_t droppedBefore = 0;
	double maximum = 0, recoveredAt = -1, previousCorrection = 0, peakCorrection = 0, peakSlew = 0;
	Aftermath settled;
	const auto run = simulateFor(f, clock, 80, 0, 48000, [&](SimulationSample sample) {
		const auto stats = f.core.stats();
		maximum = (std::max)(maximum, sample.occupancy);
		peakCorrection = (std::max)(peakCorrection, std::abs(stats.correctionPpm));
		peakSlew = (std::max)(peakSlew, std::abs(stats.correctionPpm - previousCorrection) / (96.0 / 48000));
		previousCorrection = stats.correctionPpm;
		if (sample.time < 30) droppedBefore = stats.staleFramesDropped;
		if (sample.time >= 30.01)
		{
			if (std::abs(sample.occupancy - target) <= headroom)
			{
				if (recoveredAt < 0) recoveredAt = sample.time;
			}
			else recoveredAt = -1; // Require the queue to stay in the band thereafter.
			settled.add(sample.occupancy, target, blockPower(f));
		}
	}, -1, -1, 30, 30.01);
	const auto stats = f.core.stats();
	const double recovery = recoveredAt - 30.01;
	std::printf("STALL 10ms peakOccupancy=%.3f target=%.0f limit=%u recoverySeconds=%.3f resyncs=%llu dropped=%llu peakCorrection=%.3fppm peakSlew=%.3fppm/s power=[%.6f,%.6f] underruns=%llu alloc/free=%llu\n",
		maximum, target, SessionCore::resyncExcessFrames(480), recovery,
		static_cast<unsigned long long>(stats.resyncs),
		static_cast<unsigned long long>(stats.staleFramesDropped - droppedBefore),
		peakCorrection, peakSlew, settled.minimumPower, settled.maximumPower,
		static_cast<unsigned long long>(stats.underruns), static_cast<unsigned long long>(run.gatedOperations));
	require(maximum > target + 380 && maximum < target + 580, "The stall did not queue 10 ms of capture");
	require(stats.resyncs == 0 && stats.staleFramesDropped == droppedBefore,
		"A stall below the resync limit dropped audio");
	require(recovery >= 3 && recovery <= 30, "The queue did not settle through bounded rate correction");
	require(peakCorrection <= eapo::ipc::send::SendResampler::maximumCorrectionPpm
		&& peakSlew <= eapo::ipc::send::SendResampler::maximumSlewPpmPerSecond + 1.0e-6,
		"Stall recovery exceeded correction or slew limits");
	require(settled.minimumPower > steadyPower * 0.99 && settled.maximumPower < steadyPower * 1.01,
		"Rate correction after a short stall changed the level");
	require(stats.underruns == 0 && stats.overruns == 0 && run.gatedOperations == 0,
		"A short stall underran, overran or allocated");
	std::puts("PASS deterministic short stall (no drop; bounded-rate catch-up)");
}

void lateCaptureTest()
{
	// The producer is held up for 60 ms and then writes its backlog at once.
	// The queue runs dry meanwhile (one underrun, silence). When the backlog
	// lands, playback restarts from the target instead of from 60 ms of old
	// audio, which rate correction would have needed about 45 s to drain.
	VirtualClock clock;
	Fixture f(96, 48000, "Preamp: -6 dB\n", clock.source());
	const double target = f.core.stats().targetFrames;
	const double headroom = eapo::ipc::send::SendResampler::settlingHeadroomFrames(48000);
	uint64_t droppedBefore = 0;
	double silentPeak = 0, restartedAt = -1;
	Aftermath after, settled;
	const auto run = simulateFor(f, clock, 40, 0, 48000, [&](SimulationSample sample) {
		const auto stats = f.core.stats();
		if (sample.time < 30) droppedBefore = stats.staleFramesDropped;
		if (sample.time >= 30.03 && sample.time < 30.055)
			for (uint32_t i = 0; i < f.block * 2; ++i)
				silentPeak = (std::max)(silentPeak, std::abs(double(f.output[i])));
		if (sample.time >= 30.055 && restartedAt < 0 && stats.primed) restartedAt = sample.time;
		if (restartedAt >= 0)
		{
			after.add(sample.occupancy, target, 0);
			if (sample.time >= restartedAt + 0.01) settled.add(sample.occupancy, target, blockPower(f));
		}
	}, -1, -1, -1, -1, 30, 30.06);
	const auto stats = f.core.stats();
	const uint64_t dropped = stats.staleFramesDropped - droppedBefore;
	std::printf("LATE 60ms restartedAfter=%.4fs droppedFrames=%llu worstDistanceAfter=%.3f headroom=%.0f target=%.0f silentPeak=%.8f powerAfter=[%.6f,%.6f] resyncs=%llu underruns=%llu overruns=%llu ringDropped=%llu alloc/free=%llu\n",
		restartedAt - 30.06, static_cast<unsigned long long>(dropped), after.worstDistance, headroom, target,
		silentPeak, settled.minimumPower, settled.maximumPower,
		static_cast<unsigned long long>(stats.resyncs), static_cast<unsigned long long>(stats.underruns),
		static_cast<unsigned long long>(stats.overruns),
		static_cast<unsigned long long>(stats.producerDroppedFrames),
		static_cast<unsigned long long>(run.gatedOperations));
	require(stats.underruns == 1 && silentPeak == 0, "The capture gap did not play as one silent underrun");
	require(restartedAt >= 30.06 && restartedAt < 30.07, "Playback did not restart when the backlog arrived");
	// Six held periods and the one that arrived with them, less what stays
	// queued: the target less a lead of at most one capture period.
	require(dropped + 1 >= 7 * 480 - target && dropped <= 7 * 480 - target + 480,
		"The backlog was not dropped down to the target");
	require(after.worstDistance <= headroom, "Playback did not restart at the target");
	require(settled.minimumPower > steadyPower * 0.99 && settled.maximumPower < steadyPower * 1.01,
		"The output level was wrong after the restart");
	require(stats.overruns == 0 && stats.producerDroppedFrames == 0 && run.gatedOperations == 0,
		"The late capture overran or allocated");
	std::puts("PASS deterministic late capture (restart from the target)");
}

double blockPower(const Fixture& f)
{
	double power = 0;
	for (uint32_t i = 0; i < f.block; ++i)
	{
		require(std::isfinite(f.output[i * 2]), "Non-finite output");
		require(f.output[i * 2] == f.output[i * 2 + 1], "Stereo channels not aligned");
		power += double(f.output[i * 2]) * f.output[i * 2];
	}
	return power / f.block;
}

void functionalTest()
{
	VirtualClock clock;
	Fixture f(96, 48000, "Preamp: -6 dB\n", clock.source());
	bool rewritten = false;
	uint64_t reloadStart = 0;
	double initialEnergy = 0, reloadedEnergy = 0;
	uint64_t initialCount = 0, reloadedCount = 0;
	double reloadMs = -1, largestJump = 0, gapMaximum = 0;
	float previous = 0;
	uint64_t recoveredUnderruns = 0;
	bool recovered = true;
	double finalFill = 0;
	uint64_t finalCount = 0;
	const auto run = simulateFor(f, clock, 15, 0, 48000, [&](SimulationSample sample) {
		const double time = sample.time;
		const double power = blockPower(f);
		if (time > 1 && time < 2.5) { initialEnergy += power; ++initialCount; }
		if (time >= 3 && !rewritten)
		{
			const uint64_t generation = f.core.stats().configGeneration;
			reloadStart = SessionCore::monotonicNs();
			f.writeConfig("Preamp: -12 dB\n");
			// Only the actual filesystem watcher uses wall time. Pause the virtual
			// transport while waiting, so host CPU scheduling cannot starve audio.
			while (f.core.stats().configGeneration == generation
				&& SessionCore::monotonicNs() - reloadStart < 2000000000)
				std::this_thread::sleep_for(std::chrono::milliseconds(1));
			require(f.core.stats().configGeneration > generation, "Watcher did not reload within two seconds");
			rewritten = true;
		}
		const double db = 10 * std::log10((std::max)(power, 1.0e-30) / (amplitude * amplitude / 2));
		if (time > 3 && reloadMs < 0 && std::abs(db + 12) < 0.05)
			reloadMs = (SessionCore::monotonicNs() - reloadStart) / 1.0e6;
		if (time > 4.5 && time < 5.5) { reloadedEnergy += power; ++reloadedCount; }
		f.core.setBypass((time >= 6 && time < 6.25) || (time >= 6.5 && time < 6.75));
		for (uint32_t i = 0; i < f.block; ++i)
		{
			const float sample = f.output[i * 2];
			if (time >= 5.9 && time < 7)
				largestJump = (std::max)(largestJump, std::abs(double(sample - previous)));
			if (time >= 8.2 && time < 8.9)
				gapMaximum = (std::max)(gapMaximum, std::abs(double(sample)));
			previous = sample;
		}
		if (time > 10 && time < 10.1) recoveredUnderruns = f.core.stats().underruns;
		if (time > 13)
		{
			finalFill += f.core.stats().bufferedFrames;
			++finalCount;
			recovered = recovered && power > 0.001;
		}
	}, 8, 9);
	const auto stats = f.core.stats();
	const double initialDb = 10 * std::log10(initialEnergy / initialCount / (amplitude * amplitude / 2));
	const double reloadedDb = 10 * std::log10(reloadedEnergy / reloadedCount / (amplitude * amplitude / 2));
	// Maximum adjacent-sample change of the input sine, plus quantization and
	// the crossfade envelope's maximum one-sample change (not a discontinuity).
	const double slopeBound = 2 * amplitude * std::sin(pi * 1000 / 48000)
		+ amplitude / 480 + 2.0 / 32768;
	std::printf("FUNCTIONAL initialDb=%.5f reloadedDb=%.5f reloadMs=%.1f generations=%llu jump=%.7f bound=%.7f gapPeak=%.8f underruns=%llu finalQueue=%.1f target=%u maxRenderUs=%.2f alloc/free=%llu\n",
		initialDb, reloadedDb, reloadMs, static_cast<unsigned long long>(stats.configGeneration),
		largestJump, slopeBound, gapMaximum, static_cast<unsigned long long>(stats.underruns),
		finalFill / finalCount, stats.targetFrames, run.worstRenderUs,
		static_cast<unsigned long long>(run.gatedOperations));
	require(std::abs(initialDb + 6.020599913) < 0.05, "-6 dB config output level is wrong");
	require(std::abs(reloadedDb + 12) < 0.05 && reloadMs >= 0 && reloadMs <= 2000,
		"Config file edit did not change level within two seconds");
	require(stats.configGeneration >= 2 && stats.configLoaded, "Reload status not published");
	require(largestJump <= slopeBound, "Bypass caused a discontinuity");
	require(recovered, "No recovery after producer gap");
	require(gapMaximum == 0 && stats.underruns == 1 && stats.underruns == recoveredUnderruns,
		"Producer gap did not silence/recover cleanly");
	// At callback end the queue is target minus arrivalLead minus this burst;
	// with a 10 ms producer the mean lead is half a capture period.
	require(std::abs(finalFill / finalCount + 240 + 96 - stats.targetFrames) < 160,
		"Queue did not return to target after the gap");
	require(stats.overruns == 0 && run.gatedOperations == 0, "Overrun or RT allocation during reload/bypass/gap");
	std::puts("PASS gain, live reload, bypass, producer gap, reload allocation/free gate");
}

// The Editor saves the way QSaveFile does: a temporary file beside config.txt,
// written, synced and then renamed over it. The engine has to end up with the
// contents of every save, not with those of the save before it. The delay is
// what writing and syncing take on storage of different speeds.
void atomicSave(const std::filesystem::path& target, const std::string& contents, unsigned delayMs)
{
	const std::string temporary = target.string() + ".XXXXXX";
	std::string name = temporary;
	const int descriptor = mkstemp(name.data());
	require(descriptor >= 0, "Could not create the temporary config file");
	if (delayMs != 0)
		std::this_thread::sleep_for(std::chrono::milliseconds(delayMs));
	const bool written = write(descriptor, contents.data(), contents.size()) == static_cast<ssize_t>(contents.size())
		&& fsync(descriptor) == 0;
	close(descriptor);
	require(written, "Could not write the temporary config file");
	require(std::rename(name.c_str(), target.c_str()) == 0, "Could not rename the temporary config file");
}

void atomicSaveTest()
{
	VirtualClock clock;
	Fixture f(96, 48000, "Preamp: 0 dB\n", clock.source());
	// The last save comes at the end of a run of saves a few milliseconds apart,
	// as dragging a knob makes them.
	const double levels[] = {-6, -12, -18, -24, -9, -3, -15, -21, -27};
	const unsigned delays[] = {0, 1, 5, 20, 0, 2, 10, 50, 0};
	const size_t saves = std::size(levels);
	std::vector<double> measured;
	size_t saved = 0;
	double savedAt = 0, energy = 0;
	uint64_t count = 0;
	const auto level = [&] { return 10 * std::log10((std::max)(energy / (std::max)(count, uint64_t{1}), 1.0e-30) / (amplitude * amplitude / 2)); };
	// The watcher works in wall time and a reload is finished by the audio
	// thread, so after each save the simulated audio runs at its real pace for
	// a while. The level is taken from the last part of the two seconds each
	// save gets.
	const double spacing = 2.0;
	const uint64_t paced = 700000000;
	uint64_t paceUntil = 0;
	simulateFor(f, clock, 2.0 + spacing * static_cast<double>(saves), 0, 48000, [&](SimulationSample sample) {
		const size_t due = sample.time < 2 ? 0 : (std::min)(saves, static_cast<size_t>((sample.time - 2) / spacing) + 1);
		if (saved < due)
		{
			if (saved > 0)
				measured.push_back(level());
			energy = 0;
			count = 0;
			char line[32];
			if (saved + 1 == saves)
			{
				for (int step = 0; step < 24; ++step)
				{
					std::snprintf(line, sizeof line, "Preamp: %d dB\n", -(step % 5));
					atomicSave(f.config / "config.txt", line, 0);
					std::this_thread::sleep_for(std::chrono::milliseconds(3));
				}
			}
			std::snprintf(line, sizeof line, "Preamp: %.0f dB\n", levels[saved]);
			atomicSave(f.config / "config.txt", line, delays[saved]);
			paceUntil = SessionCore::monotonicNs() + paced;
			savedAt = sample.time;
			++saved;
		}
		if (SessionCore::monotonicNs() < paceUntil)
			std::this_thread::sleep_for(std::chrono::microseconds(1000000ull * f.block / 48000));
		if (saved > 0 && sample.time - savedAt > 1.2)
		{
			energy += blockPower(f);
			++count;
		}
	});
	measured.push_back(level());
	require(measured.size() == saves, "Not every save was measured");
	bool correct = true;
	for (size_t i = 0; i < saves; ++i)
	{
		std::printf("ATOMIC_SAVE save=%zu delayMs=%u wanted=%.0f dB measured=%.3f dB\n", i, delays[i], levels[i], measured[i]);
		correct = correct && std::abs(measured[i] - levels[i]) < 0.05;
	}
	require(correct, "The engine did not follow a save made by renaming a temporary file over config.txt");
	std::puts("PASS reload follows every save made by renaming a temporary file over config.txt");
}

void rateTest()
{
	VirtualClock clock;
	Fixture f(147, 44100, "Preamp: -6 dB\n", clock.source());
	double energy = 0;
	uint64_t count = 0;
	const auto run = simulateFor(f, clock, 3, 0, 44100, [&](SimulationSample sample) {
		if (sample.time > 1) { energy += blockPower(f); ++count; }
	});
	const double level = 10 * std::log10(energy / count / (amplitude * amplitude / 2));
	std::printf("RATE output=44100 burst=147 levelDb=%.5f underruns=%llu maxRenderUs=%.2f\n",
		level, static_cast<unsigned long long>(f.core.stats().underruns), run.worstRenderUs);
	require(std::abs(level + 6) < 0.05 && f.core.stats().underruns == 0 && run.gatedOperations == 0,
		"Non-48 kHz rendering failed");
	std::puts("PASS 48 kHz to 44.1 kHz output");
}
}

int main(int argc, char** argv)
try
{
	std::setvbuf(stdout, nullptr, _IOLBF, 0);
	double seconds = 40;
	double customPpm = 0;
	bool custom = false, quick = false, stress = false;
	for (int i = 1; i < argc; ++i)
	{
		if (std::strcmp(argv[i], "--quick") == 0) quick = true;
		else if (std::strcmp(argv[i], "--stress") == 0) stress = true;
		else if (std::strcmp(argv[i], "--seconds") == 0 && i + 1 < argc)
			seconds = std::strtod(argv[++i], nullptr);
		else if (std::strcmp(argv[i], "--ppm") == 0 && i + 1 < argc)
		{ customPpm = std::strtod(argv[++i], nullptr); custom = true; }
		else
		{
			std::fprintf(stderr, "Usage: session_core_tests [--quick] [--stress [--seconds 20..120] [--ppm value]]\n");
			return 2;
		}
	}
	if (!std::isfinite(seconds) || seconds < 20 || seconds > 120 || !std::isfinite(customPpm)
		|| std::abs(customPpm) > 1000) return 2;
	unsigned failures = 0;
	auto run = [&](const char* name, const auto& test) {
		try { test(); }
		catch (const std::exception& error) { ++failures; std::printf("FAIL %s: %s\n", name, error.what()); }
		catch (...) { ++failures; std::printf("FAIL %s: unknown exception\n", name); }
	};
#ifdef EAPO_VST_ISOLATED
	run("VST self-test", vstSelfTest);
#endif
	run("config status", configStatusTest);
	run("allocation gate", allocationGateTest);
	run("headers", headerTests);
	run("ring", ringTests);
	run("functional", functionalTest);
	run("peaks", peakTest);
	run("atomic save", atomicSaveTest);
	run("rate", rateTest);
	if (!quick)
	{
		for (uint32_t rate : {48000u, 44100u})
			for (uint32_t burst : {96u, 480u})
				for (double ppm : {200.0, -200.0, 50.0, -50.0})
					run("deterministic drift", [&] { deterministicDrift(burst, rate, ppm); });
		run("consumer stall", consumerStallTest);
		run("short stall", shortStallTest);
		run("late capture", lateCaptureTest);
	}
	if (stress)
	{
		// Scheduling failures are observations, not this deterministic gate.
		try
		{
			for (uint32_t burst : {96u, 480u})
			{
				if (custom) driftStress(burst, customPpm, seconds);
				else for (double ppm : {200.0, -200.0}) driftStress(burst, ppm, seconds);
			}
		}
		catch (const std::exception& error) { std::printf("STRESS could not complete: %s\n", error.what()); }
		catch (...) { std::puts("STRESS could not complete: unknown exception"); }
	}
	std::printf("RESULT %u failures%s\n", failures, quick ? " (simulation drift/stall skipped by --quick)" : "");
	return failures == 0 ? 0 : 1;
}
catch (const std::exception& error)
{
	std::fprintf(stderr, "FAIL test harness: %s\n", error.what());
	return 1;
}
catch (...)
{
	std::fputs("FAIL test harness: unknown exception\n", stderr);
	return 1;
}
